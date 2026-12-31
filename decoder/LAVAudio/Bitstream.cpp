/*
 *      Copyright (C) 2010-2021 Hendrik Leppkes
 *      http://www.1f0.de
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 2 of the License, or
 *  (at your option) any later version.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License along
 *  with this program; if not, write to the Free Software Foundation, Inc.,
 *  51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA.
 */

#include "stdafx.h"

#include "LAVAudio.h"
#include "moreuuids.h"

extern "C"
{
#include <libavformat/spdif.h>
}

#ifdef _WIN32
#include <MMReg.h>
#endif

#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <vector>


#define LAV_BITSTREAM_BUFFER_SIZE 4096
#define LAV_BITSTREAM_DTS_HD_HR_RATE 192000
#define LAV_BITSTREAM_DTS_HD_MA_RATE 768000

// Little-endian storage of the big-endian core sync 0x7FFE8001.
constexpr std::uint32_t kDTSSyncCoreLE{ 0xFE7F0180U };
// 176.4 kHz HDMI carrier. Master Audio transmits it as four stereo IEC 60958 frames.
constexpr int kDTSCarrier441{ 176400 };
constexpr int kDTSHDMasterRate441{ kDTSCarrier441 * 4 };
// ~128 ms of 512-sample / 48 kHz DTS periods for Altitude re-lock after pause/resume.
constexpr int kBitstreamPrimePeriods{ 12 };

[[nodiscard]] static bool CarrierIs441Family(DWORD sampleRate) noexcept
{
    return (sampleRate == 11025U) || (sampleRate == 22050U) || (sampleRate == 44100U) || (sampleRate == 88200U) ||
           (sampleRate == 176400U);
}

[[nodiscard]] static bool IsLegalDTSRepetitionPeriod(std::int64_t period) noexcept
{
    return (period == 512) || (period == 1024) || (period == 2048) || (period == 4096) || (period == 8192) ||
           (period == 16384);
}

// IEC 61937-5 type IV subtype from the repetition period in IEC 60958 frames.
[[nodiscard]] static int DTSHDTypeIVSubtype(int periodFrames) noexcept
{
    switch (periodFrames)
    {
    case 512: return 0x0;
    case 1024: return 0x1;
    case 2048: return 0x2;
    case 4096: return 0x3;
    case 8192: return 0x4;
    case 16384: return 0x5;
    default: return -1;
    }
}

[[nodiscard]] static int DTSCoreDataType(DWORD sampleCount) noexcept
{
    switch (sampleCount)
    {
    case 512U: return IEC61937_DTS1;
    case 1024U: return IEC61937_DTS2;
    case 2048U: return IEC61937_DTS3;
    default: return -1;
    }
}

// Byte length of one IEC 61937 type IV burst, or 0 when that rate cannot land on a legal period.
[[nodiscard]] static int LegalDTSHDPeriodBytes(int transmissionRate, DWORD sampleCount, DWORD sampleRate) noexcept
{
    if ((transmissionRate <= 0) || (sampleCount == 0U) || (sampleRate == 0U))
    {
        return 0;
    }

    const std::int64_t period{ (static_cast<std::int64_t>(transmissionRate) * static_cast<std::int64_t>(sampleCount)) /
                               static_cast<std::int64_t>(sampleRate) };
    if (!IsLegalDTSRepetitionPeriod(period))
    {
        return 0;
    }

    return static_cast<int>(period * 4);
}

// Core DTS packs blocks << 7 bytes. That is sampleCount * 4 on a carrier at or below 48 kHz.
[[nodiscard]] static int DTSCorePeriodBytes(DWORD sampleCount, DWORD sampleRate) noexcept
{
    if ((sampleCount == 0U) || (sampleRate == 0U) || (sampleRate > 48000U) || ((sampleCount % 32U) != 0U))
    {
        return 0;
    }

    return static_cast<int>(sampleCount * 4U);
}

// The repetition period is dtshd_rate * samples / sample_rate, and it has to be one of
// the IEC 61937-5 lengths. 768 kHz does not divide an 11.025, 22.05, or 44.1 kHz frame into one of those.
[[nodiscard]] static int DTSHDTransmissionRate(DWORD sampleRate, bool masterAudio) noexcept
{
    if (CarrierIs441Family(sampleRate))
    {
        return masterAudio ? kDTSHDMasterRate441 : kDTSCarrier441;
    }
    return masterAudio ? LAV_BITSTREAM_DTS_HD_MA_RATE : LAV_BITSTREAM_DTS_HD_HR_RATE;
}

struct LavfBitstreamConfigEntry
{
    AVCodecID codec;
    LAVBitstreamCodec config;
};

static std::array<LavfBitstreamConfigEntry, 4U> lavf_bitstream_config{{ 
    {AV_CODEC_ID_AC3, Bitstream_AC3},
    {AV_CODEC_ID_EAC3, Bitstream_EAC3},
    {AV_CODEC_ID_TRUEHD, Bitstream_TRUEHD},
    {AV_CODEC_ID_DTS, Bitstream_DTS} // DTS-HD is still DTS, and handled special below
}};

// Check whether a codec is bitstreaming eligible and enabled
BOOL CLAVAudio::IsBitstreaming(AVCodecID codec)
{
    for (int i{ 0 }; i < countof(lavf_bitstream_config); ++i)
    {
        if (lavf_bitstream_config[i].codec == codec)
        {
            return m_bBitstreamOverride[lavf_bitstream_config[i].config]
                       ? FALSE
                       : m_settings.bBitstream[lavf_bitstream_config[i].config];
        }
    }
    return FALSE;
}

HRESULT CLAVAudio::InitBitstreaming()
{
    // Alloc buffer for the AVIO context
    BYTE * buffer{ reinterpret_cast<BYTE *>(CoTaskMemAlloc(LAV_BITSTREAM_BUFFER_SIZE + AV_INPUT_BUFFER_PADDING_SIZE)) };
    if (!buffer) { return E_OUTOFMEMORY; }

    // Create AVIO context
    m_avioBitstream = avio_alloc_context(buffer, LAV_BITSTREAM_BUFFER_SIZE, 1, this, nullptr, BSWriteBuffer, nullptr);
    if (!m_avioBitstream)
    {
        SAFE_CO_FREE(buffer);
        return E_FAIL;
    }

    return S_OK;
}

HRESULT CLAVAudio::ShutdownBitstreaming()
{
    if (m_avioBitstream)
    {
        SAFE_CO_FREE(m_avioBitstream->buffer);
        av_freep(&m_avioBitstream);
    }
    return S_OK;
}

// Static function for the AVIO context that writes the buffer into our own output buffer
int CLAVAudio::BSWriteBuffer(void *opaque, const std::uint8_t *buf, int buf_size)
{
    CLAVAudio * filter{ reinterpret_cast<CLAVAudio *>(opaque) };
    if (FAILED(filter->m_bsOutput.Append(buf, static_cast<DWORD>(buf_size))))
    {
        return -1;
    }
    return buf_size;
}

HRESULT CLAVAudio::CreateBitstreamContext(AVCodecID codec, WAVEFORMATEX *wfe)
{
    int ret{ 0 };
    AVStream *st{ nullptr };

    if (m_avBSContext) {
        FreeBitstreamContext();
    }
    m_bsParser.Reset();

    DbgLog((LOG_TRACE, 20, "Creating Bistreaming Context..."));

    ret = avformat_alloc_output_context2(&m_avBSContext, nullptr, "spdif", nullptr);
    if ((ret < 0) || !m_avBSContext)
    {
        DbgLog((LOG_ERROR, 10, L"::CreateBitstreamContext() -- alloc of avformat spdif muxer failed (ret: %d)", ret));
        goto fail;
    }

    m_avBSContext->pb = m_avioBitstream;

    // flush IO after every packet, so we can send it to the audio renderer immediately
    m_avBSContext->flags |= AVFMT_FLAG_FLUSH_PACKETS;

    // DTS-HD is by default off, unless explicitly asked for
    if (m_settings.DTSHDFraming && m_settings.bBitstream[Bitstream_DTSHD] && !m_bForceDTSCore)
    {
        m_DTSBitstreamMode = DTS_HDMA;
        av_opt_set_int(m_avBSContext->priv_data, "dtshd_rate",
                       DTSHDTransmissionRate(wfe->nSamplesPerSec, true), 0);
    }
    else
    {
        m_DTSBitstreamMode = DTS_Core;
        av_opt_set_int(m_avBSContext->priv_data, "dtshd_rate", 0, 0);
    }
    // Strip one overflowing HD frame, then try HD again. -1 would keep sending core for the rest of the stream.
    av_opt_set_int(m_avBSContext->priv_data, "dtshd_fallback_time", 0, 0);

    st = avformat_new_stream(m_avBSContext, nullptr);
    if (!st)
    {
        DbgLog((LOG_ERROR, 10, L"::CreateBitstreamContext() -- alloc of output stream failed"));
        goto fail;
    }
    st->codecpar->codec_id = codec;
    st->codecpar->codec_type = AVMEDIA_TYPE_AUDIO;
    st->codecpar->ch_layout.order = AV_CHANNEL_ORDER_UNSPEC;
    st->codecpar->ch_layout.nb_channels = wfe->nChannels;
    st->codecpar->sample_rate = wfe->nSamplesPerSec;

    ret = avformat_write_header(m_avBSContext, nullptr);
    if (ret < 0)
    {
        DbgLog((LOG_ERROR, 10, L"::CreateBitstreamContext() -- av_write_header returned an error code (%d)", -ret));
        goto fail;
    }

    return S_OK;
fail:
    FreeBitstreamContext();
    return E_FAIL;
}

HRESULT CLAVAudio::UpdateBitstreamContext()
{
    if (!m_pInput || (!m_pInput->IsConnected())) {
        return E_UNEXPECTED;
    }

    const BOOL bBitstream{ IsBitstreaming(m_nCodecId) };
    if ((bBitstream && !m_avBSContext) || (!bBitstream && m_avBSContext))
    {
        const CMediaType mt{ m_pInput->CurrentMediaType() };

        const void * format{ mt.Format() };
        GUID format_type{ mt.formattype };
        DWORD formatlen{ mt.cbFormat };

        // Override the format type
        if ((mt.subtype == MEDIASUBTYPE_FFMPEG_AUDIO) && (format_type == FORMAT_WaveFormatExFFMPEG))
        {
            WAVEFORMATEXFFMPEG * wfexff{ reinterpret_cast<WAVEFORMATEXFFMPEG *>(mt.Format()) };
            format = &wfexff->wfex;
            format_type = FORMAT_WaveFormatEx;
            formatlen -= sizeof(WAVEFORMATEXFFMPEG) - sizeof(WAVEFORMATEX);
        }

        ffmpeg_init(m_nCodecId, format, format_type, formatlen);
        m_bQueueResync = TRUE;
    }

    // Configure DTS-HD setting
    if (m_avBSContext)
    {
        if (m_settings.bBitstream[Bitstream_DTSHD] && m_settings.DTSHDFraming && !m_bForceDTSCore)
        {
            m_DTSBitstreamMode = DTS_HDMA;
            const DWORD sampleRate{ (m_bsParser.m_dwSampleRate != 0U) ? m_bsParser.m_dwSampleRate : 48000U };
            av_opt_set_int(m_avBSContext->priv_data, "dtshd_rate", DTSHDTransmissionRate(sampleRate, true), 0);
        }
        else
        {
            m_DTSBitstreamMode = DTS_Core; // Force auto-detection
            av_opt_set_int(m_avBSContext->priv_data, "dtshd_rate", 0, 0);
        }
    }

    return S_OK;
}

HRESULT CLAVAudio::FreeBitstreamContext()
{
    if (m_avBSContext)
    {
        av_write_trailer(m_avBSContext); // For the SPDIF muxer that frees the buffers
        avformat_free_context(m_avBSContext);
    }
    m_avBSContext = nullptr;
    m_nBitstreamPrimeRemaining = 0;

    av_packet_free(&m_pBitstreamPacket);

    // Dump any remaining data
    ClearEAC3Group();
    if (FAILED(m_bsOutput.SetSize(0)))
    {
        return E_OUTOFMEMORY;
    }

    // reset TrueHD MAT state
    std::memset(&m_TrueHDMATState, 0, sizeof(m_TrueHDMATState));

    return S_OK;
}

void CLAVAudio::ResetBitstreamGap()
{
    ClearEAC3Group();
    if (FAILED(m_bsOutput.SetSize(0)))
    {
        DbgLog((LOG_ERROR, 10, L"::ResetBitstreamGap() -- failed to clear the bitstream buffer"));
    }
    std::memset(&m_TrueHDMATState, 0, sizeof(m_TrueHDMATState));
    m_rtBitstreamCache = AV_NOPTS_VALUE;

    if (m_avBSContext == nullptr)
    {
        m_nBitstreamPrimeRemaining = 0;
        return;
    }

    // A new muxer clears dtshd_skip. Put the current HD rate back so a chapter
    // does not drop to core and renegotiate the media type.
    std::int64_t rate{ 0 };
    std::int64_t fallback{ 0 };
    av_opt_get_int(m_avBSContext->priv_data, "dtshd_rate", 0, &rate);
    av_opt_get_int(m_avBSContext->priv_data, "dtshd_fallback_time", 0, &fallback);
    const DTSBitstreamMode mode{ m_DTSBitstreamMode };

    // CreateBitstreamContext resets the parser. Keep period sizing so silent holds
    // and resume primes stay on the same HDMI slot.
    const BOOL bDTSHD{ m_bsParser.m_bDTSHD };
    const DWORD dwSampleRate{ m_bsParser.m_dwSampleRate };
    const DWORD dwSamples{ m_bsParser.m_dwSamples };
    const DWORD dwBlocks{ m_bsParser.m_dwBlocks };
    const DWORD dwFrameSize{ m_bsParser.m_dwFrameSize };
    const DTSHeader dtsHeader{ m_bsParser.m_DTSHeader };

    WAVEFORMATEX wfe{};
    wfe.wFormatTag = WAVE_FORMAT_PCM;
    wfe.nChannels = 2;
    wfe.nSamplesPerSec = (dwSampleRate != 0U) ? dwSampleRate : 48000U;
    wfe.wBitsPerSample = 16;
    wfe.nBlockAlign = 4;
    if (FAILED(CreateBitstreamContext(m_nCodecId, &wfe)))
    {
        m_nBitstreamPrimeRemaining = 0;
        return;
    }

    m_bsParser.m_bDTSHD = bDTSHD;
    m_bsParser.m_dwSampleRate = dwSampleRate;
    m_bsParser.m_dwSamples = dwSamples;
    m_bsParser.m_dwBlocks = dwBlocks;
    m_bsParser.m_dwFrameSize = dwFrameSize;
    m_bsParser.m_DTSHeader = dtsHeader;

    m_DTSBitstreamMode = mode;
    av_opt_set_int(m_avBSContext->priv_data, "dtshd_rate", rate, 0);
    av_opt_set_int(m_avBSContext->priv_data, "dtshd_fallback_time", fallback, 0);

    // Resume after exclusive stop: give the Altitude Pa/format lock before real payload.
    m_nBitstreamPrimeRemaining = kBitstreamPrimePeriods;
}

CMediaType CLAVAudio::CreateBitstreamMediaType(AVCodecID codec, DWORD dwSampleRate, BOOL bDTSHDOverride)
{
    CMediaType mt;

    mt.majortype = MEDIATYPE_Audio;
    mt.subtype = MEDIASUBTYPE_PCM;
    mt.formattype = FORMAT_WaveFormatEx;

    WAVEFORMATEXTENSIBLE wfex;
    std::memset(&wfex, 0, sizeof(wfex));

    WAVEFORMATEX * wfe{ &wfex.Format };

    wfe->nChannels = 2;
    wfe->wBitsPerSample = 16;

    GUID subtype{ GUID_NULL };

    switch (codec)
    {
    case AV_CODEC_ID_AC3:
        wfe->wFormatTag = WAVE_FORMAT_DOLBY_AC3_SPDIF;
        wfe->nSamplesPerSec = min(dwSampleRate, 48000);
        break;
    case AV_CODEC_ID_EAC3:
        wfe->nSamplesPerSec = 192000;
        wfe->nChannels = 2;
        subtype = KSDATAFORMAT_SUBTYPE_IEC61937_DOLBY_DIGITAL_PLUS;
        break;
    case AV_CODEC_ID_TRUEHD:
        // 44.1 kHz family uses a 176.4 kHz carrier. An unknown rate stays on the 192 kHz carrier.
        if (CarrierIs441Family(dwSampleRate))
        {
            wfe->nSamplesPerSec = 176400U;
        }
        else
        {
            wfe->nSamplesPerSec = 192000U;
        }
        wfe->nChannels = 8;
        subtype = KSDATAFORMAT_SUBTYPE_IEC61937_DOLBY_MLP;
        break;
    case AV_CODEC_ID_DTS:
        if (m_settings.bBitstream[Bitstream_DTSHD] && !bDTSHDOverride && (m_DTSBitstreamMode != DTS_Core))
        {
            // Same carrier split as TrueHD. A 44.1 kHz frame on the 192 kHz carrier is not a legal
            // DTS type IV period, so the muxer drops it and the HDMI clock loses that burst.
            wfe->nSamplesPerSec = CarrierIs441Family(dwSampleRate) ? 176400U : 192000U;
            wfe->nChannels = (m_DTSBitstreamMode == DTS_HDHR) ? 2 : 8;
            subtype = KSDATAFORMAT_SUBTYPE_IEC61937_DTS_HD;
        }
        else
        {
            wfe->wFormatTag = WAVE_FORMAT_DOLBY_AC3_SPDIF; // huh? but it works.
            wfe->nSamplesPerSec = min(dwSampleRate, 48000);
        }
        break;
    default: ASSERT(0); break;
    }

    wfe->nBlockAlign = wfe->nChannels * wfe->wBitsPerSample / 8;
    wfe->nAvgBytesPerSec = wfe->nSamplesPerSec * wfe->nBlockAlign;

    if (subtype != GUID_NULL)
    {
        wfex.Format.wFormatTag = WAVE_FORMAT_EXTENSIBLE;
        wfex.Format.cbSize = sizeof(wfex) - sizeof(wfex.Format);
        wfex.dwChannelMask = get_channel_mask(wfe->nChannels);
        wfex.Samples.wValidBitsPerSample = wfex.Format.wBitsPerSample;
        wfex.SubFormat = subtype;
    }

    mt.SetSampleSize(1);
    mt.SetFormat(reinterpret_cast<BYTE *>(&wfex), sizeof(wfex.Format) + wfex.Format.cbSize);

    return mt;
}

CLAVAudio::DTSBitstreamMode CLAVAudio::GetDTSHDBitstreamMode()
{
    if (m_bForceDTSCore || !m_settings.bBitstream[Bitstream_DTSHD]) { return DTS_Core; }

    if (m_settings.DTSHDFraming) { return DTS_HDMA; }

    if (!m_bsParser.m_bDTSHD) { return DTS_Core; }

    if (m_pAVCtx->profile == AV_PROFILE_DTS_HD_HRA) { return DTS_HDHR; }

    return DTS_HDMA;
}

void CLAVAudio::ActivateDTSHDMuxing()
{
    DbgLog((LOG_TRACE, 20, L"::ActivateDTSHDMuxing(): Found DTS-HD marker - switching to DTS-HD muxing mode"));
    m_DTSBitstreamMode = GetDTSHDBitstreamMode();

    // Check if downstream actually accepts it..
    const CMediaType &mt = CreateBitstreamMediaType(m_nCodecId, m_bsParser.m_dwSampleRate);
    const HRESULT hr{ m_pOutput->GetConnected()->QueryAccept(&mt) };
    if (hr != S_OK)
    {
        DbgLog((LOG_TRACE, 20, L"-> But downstream doesn't want DTS-HD, sticking to DTS core"));
        m_DTSBitstreamMode = DTS_Core;
        m_bForceDTSCore = TRUE;
        av_opt_set_int(m_avBSContext->priv_data, "dtshd_rate", 0, 0);
    }
    else
    {
        av_opt_set_int(m_avBSContext->priv_data, "dtshd_rate",
                       DTSHDTransmissionRate(m_bsParser.m_dwSampleRate, m_DTSBitstreamMode == DTS_HDMA), 0);
    }
}

[[nodiscard]] static int EAC3RepeatCount(const BYTE *frame, int frameSize) noexcept
{
    if ((frame == nullptr) || (frameSize < 6))
    {
        return -1;
    }

    // fscod 0b11 is reserved and is sent as a single frame. Otherwise numblkscod
    // selects a repeat of 6, 3, 2, or 1 so the burst always covers 1536 samples.
    const int bsid{ frame[5U] >> 3 };
    if ((bsid > 10) && ((frame[4U] & 0xC0) != 0xC0))
    {
        static constexpr std::array<int, 4> kRepeat{ 6, 3, 2, 1 };
        return kRepeat[static_cast<std::size_t>((frame[4U] & 0x30) >> 4)];
    }
    return 1;
}

void CLAVAudio::ClearEAC3Group()
{
    m_eac3Frames = 0;
    if (FAILED(m_eac3Group.SetSize(0)))
    {
        DbgLog((LOG_ERROR, 10, L"::ClearEAC3Group() -- failed to clear the E-AC3 group"));
    }
}

HRESULT CLAVAudio::BufferEAC3Frame(const BYTE *frame, int frameSize)
{
    const int repeat{ EAC3RepeatCount(frame, frameSize) };
    if (repeat < 0)
    {
        return E_FAIL;
    }

    if (FAILED(m_eac3Group.Append(frame, static_cast<DWORD>(frameSize))))
    {
        return E_OUTOFMEMORY;
    }
    ++m_eac3Frames;
    if (m_eac3Frames < repeat)
    {
        return S_OK;
    }
    return EmitEAC3Group();
}

HRESULT CLAVAudio::EmitEAC3Group()
{
    if (m_eac3Frames <= 0)
    {
        return S_OK;
    }

    const int payload{ static_cast<int>(m_eac3Group.GetCount()) };
    constexpr int kEAC3PeriodBytes{ 24576 };
    const int padding{ (kEAC3PeriodBytes - BURST_HEADER_SIZE - payload) & ~1 };
    if ((payload <= 0) || (padding < 0))
    {
        ClearEAC3Group();
        return S_OK;
    }

    const int odd{ payload & 1 };
    const DWORD total{ static_cast<DWORD>(BURST_HEADER_SIZE + (payload - odd) + ((odd != 0) ? 2 : 0) + padding) };
    if (FAILED(m_bsOutput.SetSize(total)))
    {
        return E_OUTOFMEMORY;
    }

    BYTE *const p{ m_bsOutput.Ptr() };
    std::memset(p, 0, total);
    AV_WL16(p + 0, SYNCWORD1);
    AV_WL16(p + 2, SYNCWORD2);
    AV_WL16(p + 4, static_cast<unsigned>(IEC61937_EAC3));
    AV_WL16(p + 6, static_cast<unsigned>(payload));
    if ((payload - odd) > 0)
    {
        lav_spdif_bswap_buf16(reinterpret_cast<std::uint16_t *>(p + BURST_HEADER_SIZE),
                              reinterpret_cast<const std::uint16_t *>(m_eac3Group.Ptr()), (payload - odd) >> 1);
    }
    if (odd != 0)
    {
        AV_WL16(p + BURST_HEADER_SIZE + (payload - odd),
                static_cast<unsigned>(m_eac3Group.Ptr()[static_cast<DWORD>(payload - 1)]) << 8);
    }

    ClearEAC3Group();
    return S_OK;
}

[[nodiscard]] HRESULT CLAVAudio::EmitSilentBitstreamPeriod()
{
    if (m_nCodecId == AV_CODEC_ID_TRUEHD)
    {
        // One empty MAT burst on the current TrueHD carrier. 20 ms at 48 kHz if the parser
        // has not seen a frame yet (same slot as a base-rate TrueHD access unit).
        constexpr DWORD kMatBufferSize{ 61440U };
        constexpr DWORD kMatBufferLimit{ kMatBufferSize - 24U };
        static constexpr std::array<BYTE, 24U> kMatEndCode{
            0xC3, 0xC2, 0xC0, 0xC4, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0x00, 0x00, 0x97, 0x11, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};

        if (m_bsParser.m_dwSampleRate == 0U)
        {
            m_bsParser.m_dwSampleRate = 48000U;
        }
        if (m_bsParser.m_dwSamples == 0U)
        {
            m_bsParser.m_dwSamples = m_bsParser.m_dwSampleRate / 50U;
        }

        if (FAILED(m_bsOutput.SetSize(0)))
        {
            return E_OUTOFMEMORY;
        }
        std::memset(&m_TrueHDMATState, 0, sizeof(m_TrueHDMATState));
        MATWriteHeader();
        if ((m_bsOutput.GetCount() == 0U) || (m_bsOutput.GetCount() >= kMatBufferLimit))
        {
            return S_FALSE;
        }
        const int room{ static_cast<int>(kMatBufferLimit - m_bsOutput.GetCount()) };
        if (room > 0)
        {
            // MATFillDataBuffer inserts the middle marker when padding crosses it.
            MATFillDataBuffer(nullptr, room, true);
        }
        if ((m_bsOutput.GetCount() > 0U) && (m_bsOutput.GetCount() < kMatBufferSize) &&
            (m_bsOutput.GetCount() <= kMatBufferLimit))
        {
            const int tail{ static_cast<int>(kMatBufferLimit - m_bsOutput.GetCount()) };
            if (tail > 0)
            {
                MATAppendData(nullptr, tail);
            }
            if (m_bsOutput.GetCount() == kMatBufferLimit)
            {
                MATAppendData(kMatEndCode.data(), static_cast<int>(kMatEndCode.size()));
            }
        }
        if (m_bsOutput.GetCount() != kMatBufferSize)
        {
            if (FAILED(m_bsOutput.SetSize(0)))
            {
                return E_OUTOFMEMORY;
            }
            return S_FALSE;
        }
        DbgLog((LOG_TRACE, 10, L"::EmitSilentBitstreamPeriod(): silent TrueHD MAT burst for re-lock"));
        return S_OK;
    }

    if (m_nCodecId != AV_CODEC_ID_DTS)
    {
        return S_FALSE;
    }

    // A coreless DTS-HD frame has no core header to size the period. The last
    // delivered frame occupies the same HDMI slot, so reuse that length.
    DWORD sampleCount{ 0U };
    DWORD sampleRate{ 0U };
    if ((m_bsParser.m_DTSHeader.HasCore != 0U) && (m_bsParser.m_DTSHeader.Blocks != 0U) &&
        (m_bsParser.m_DTSHeader.SampleRate != 0U))
    {
        sampleCount = 32U * m_bsParser.m_DTSHeader.Blocks;
        sampleRate = m_bsParser.m_DTSHeader.SampleRate;
    }
    else
    {
        sampleCount = m_bsParser.m_dwSamples;
        sampleRate = m_bsParser.m_dwSampleRate;
    }
    const bool coreMode{ m_DTSBitstreamMode == DTS_Core };
    const int periodBytes{ coreMode
                               ? DTSCorePeriodBytes(sampleCount, sampleRate)
                               : LegalDTSHDPeriodBytes(DTSHDTransmissionRate(sampleRate, m_DTSBitstreamMode == DTS_HDMA),
                                                       sampleCount, sampleRate) };
    if ((periodBytes <= 0) || (periodBytes < BURST_HEADER_SIZE))
    {
        return S_FALSE;
    }

    int dataType{ -1 };
    int lengthCode{ 0 };
    if (coreMode)
    {
        dataType = DTSCoreDataType(sampleCount);
        // Types I-III store the payload length in bits. An empty hold keeps Pa on the period.
        lengthCode = 0;
    }
    else
    {
        const int periodFrames{ periodBytes / 4 };
        const int subtype{ DTSHDTypeIVSubtype(periodFrames) };
        if (subtype < 0)
        {
            return S_FALSE;
        }
        dataType = IEC61937_DTSHD | (subtype << 8);
        // Type IV stores length in bytes. Match ffmpeg's (out_bytes + 8) alignment with an empty payload.
        lengthCode = 8;
    }
    if (dataType < 0)
    {
        return S_FALSE;
    }

    if (FAILED(m_bsOutput.SetSize(static_cast<DWORD>(periodBytes))))
    {
        return E_OUTOFMEMORY;
    }

    // Raw zeros alone keep the byte clock but skip Pa for a full period. IEC 61937-5 wants the next
    // Pa one frame later, so write a LE burst header (same endianness as the spdif muxer) and pad.
    BYTE * const p{ m_bsOutput.Ptr() };
    std::memset(p, 0, static_cast<std::size_t>(periodBytes));
    AV_WL16(p + 0, SYNCWORD1);
    AV_WL16(p + 2, SYNCWORD2);
    AV_WL16(p + 4, static_cast<unsigned>(dataType));
    AV_WL16(p + 6, static_cast<unsigned>(lengthCode));

    m_bsParser.m_dwBlocks = m_bsParser.m_DTSHeader.Blocks;
    m_bsParser.m_dwSampleRate = sampleRate;
    m_bsParser.m_dwSamples = sampleCount;
    DbgLog((LOG_TRACE, 10, L"::EmitSilentBitstreamPeriod(): inserted %d silent IEC bytes", periodBytes));
    return S_OK;
}

[[nodiscard]] HRESULT CLAVAudio::HoldDroppedDTSPeriod()
{
    if (m_nCodecId != AV_CODEC_ID_DTS)
    {
        return S_FALSE;
    }
    return EmitSilentBitstreamPeriod();
}

[[nodiscard]] HRESULT CLAVAudio::DeliverBitstreamPrimes(HRESULT *hrDeliver)
{
    if ((hrDeliver == nullptr) || (m_nBitstreamPrimeRemaining <= 0))
    {
        return S_FALSE;
    }

    while (m_nBitstreamPrimeRemaining > 0)
    {
        const HRESULT hrPrime{ EmitSilentBitstreamPeriod() };
        if (FAILED(hrPrime))
        {
            m_nBitstreamPrimeRemaining = 0;
            return hrPrime;
        }
        if ((hrPrime != S_OK) || (m_bsOutput.GetCount() == 0U))
        {
            m_nBitstreamPrimeRemaining = 0;
            break;
        }

        m_bUpdateTimeCache = TRUE;
        if (m_rtBitstreamCache == AV_NOPTS_VALUE)
        {
            m_rtBitstreamCache = (m_rtStartInputCache != AV_NOPTS_VALUE) ? m_rtStartInputCache : m_rtStart;
        }

        const BOOL bSwap{ m_nCodecId == AV_CODEC_ID_TRUEHD };
        *hrDeliver = DeliverBitstream(m_nCodecId, m_bsOutput.Ptr(), m_bsOutput.GetCount(), m_rtStartInputCache,
                                      m_rtStopInputCache, bSwap);
        if (FAILED(m_bsOutput.SetSize(0)))
        {
            m_nBitstreamPrimeRemaining = 0;
            return E_OUTOFMEMORY;
        }
        --m_nBitstreamPrimeRemaining;

        if (FAILED(*hrDeliver) && (*hrDeliver != VFW_E_TYPE_NOT_ACCEPTED))
        {
            m_nBitstreamPrimeRemaining = 0;
            return *hrDeliver;
        }
        if (m_avBSContext == nullptr)
        {
            m_nBitstreamPrimeRemaining = 0;
            return S_FALSE;
        }
    }

    // Real TrueHD must start a fresh MAT frame after the empty re-lock bursts.
    if (m_nCodecId == AV_CODEC_ID_TRUEHD)
    {
        std::memset(&m_TrueHDMATState, 0, sizeof(m_TrueHDMATState));
    }

    return S_OK;
}

HRESULT CLAVAudio::Bitstream(const BYTE *pDataBuffer, int buffsize, int &consumed, HRESULT *hrDeliver)
{
    HRESULT hr{ S_OK };
    int ret{ 0 };
    const BOOL bFlush{ (pDataBuffer == nullptr) };

    if (m_pBitstreamPacket == nullptr) {
        m_pBitstreamPacket = av_packet_alloc();
    }

    m_pBitstreamPacket->duration = 1;

    consumed = 0;
    // End of stream passes a null buffer. The parser still holds the last
    // frame until it is asked to flush, same as Decode().
    while ((buffsize > 0) || bFlush)
    {
        if (bFlush)
        {
            buffsize = 0;
        }

        BYTE *pOut{ nullptr };
        int pOut_size{ 0 };
        const int used_bytes{ av_parser_parse2(m_pParser, m_pAVCtx, &pOut, &pOut_size, pDataBuffer, buffsize, AV_NOPTS_VALUE,
                                          AV_NOPTS_VALUE, 0) };
        if (used_bytes < 0)
        {
            DbgLog((LOG_TRACE, 50, L"::Bitstream() - audio parsing failed (ret: %d)", -used_bytes));
            return E_FAIL;
        }
        else if ((used_bytes == 0) && (pOut_size == 0))
        {
            DbgLog((LOG_TRACE, 50, L"::Bitstream() - could not process buffer, starving?"));
            break;
        }

        // Timestamp cache to compensate for one frame delay the parser might introduce, in case the frames were already
        // perfectly sliced apart If we used more (or equal) bytes then was output again, we encountered a new frame,
        // update timestamps
        if ((used_bytes >= pOut_size) && m_bUpdateTimeCache)
        {
            m_rtStartInputCache = m_rtStartInput;
            m_rtStopInputCache = m_rtStopInput;
            m_bUpdateTimeCache = FALSE;
        }

        if (!bFlush && (used_bytes > 0))
        {
            buffsize -= used_bytes;
            pDataBuffer += used_bytes;
            consumed += used_bytes;
        }

        if (pOut_size > 0)
        {
            BYTE *frame{ pOut };
            int frameSize{ pOut_size };
            // WAV and some Matroska files store DTS as little-endian 16-bit words. The IEC burst
            // and the HD muxer both want the native big-endian bitstream. Left as little-endian,
            // the muxer never reads the core size or sample rate and the frame is dropped.
            std::vector<BYTE> dtsBe;
            if ((m_nCodecId == AV_CODEC_ID_DTS) && (pOut != nullptr) && (pOut_size >= 4) &&
                (AV_RB32(pOut) == kDTSSyncCoreLE))
            {
                dtsBe.assign(static_cast<std::size_t>(pOut_size) + static_cast<std::size_t>(AV_INPUT_BUFFER_PADDING_SIZE),
                             BYTE{ 0U });
                for (int i{ 0 }; (i + 1) < pOut_size; i += 2)
                {
                    dtsBe[static_cast<std::size_t>(i)] = pOut[i + 1];
                    dtsBe[static_cast<std::size_t>(i) + 1U] = pOut[i];
                }
                if ((pOut_size & 1) != 0)
                {
                    dtsBe[static_cast<std::size_t>(pOut_size) - 1U] = pOut[pOut_size - 1];
                }
                frame = dtsBe.data();
            }

            hr = m_bsParser.Parse(m_nCodecId, frame, frameSize);
            BOOL skipMux{ FALSE };

            // After a gap, send silent IEC/MAT periods in the current media type before the first
            // real payload so the Altitude can re-lock without treating encoded data as PCM.
            if (m_nBitstreamPrimeRemaining > 0)
            {
                const HRESULT hrPrime{ DeliverBitstreamPrimes(hrDeliver) };
                if (FAILED(hrPrime))
                {
                    return hrPrime;
                }
                if (m_avBSContext == nullptr)
                {
                    return S_FALSE;
                }
            }

            if (FAILED(hr))
            {
                // Parse fails after a real core header when the buffer is short of FrameSize. That still
                // consumed one IEC period. Holding silence keeps the HDMI clock; skipping it sticks.
                hr = HoldDroppedDTSPeriod();
                if (FAILED(hr))
                {
                    return hr;
                }
                if (hr != S_OK)
                {
                    continue;
                }
                skipMux = TRUE;
            }

            if ((!skipMux) && (m_nCodecId == AV_CODEC_ID_TRUEHD))
            {
                m_bUpdateTimeCache = TRUE;

                // Set long-time cache to the first timestamp encountered, used by TrueHD and E-AC3 because the S/PDIF
                // muxer caches data internally If the current timestamp is not valid, use the last delivery timestamp
                // in m_rtStart
                if (m_rtBitstreamCache == AV_NOPTS_VALUE) {
                    m_rtBitstreamCache = m_rtStartInputCache != AV_NOPTS_VALUE ? m_rtStartInputCache : m_rtStart;
                }

                BitstreamTrueHD(pOut, pOut_size, hrDeliver);
            }
            else if ((!skipMux) && (m_nCodecId == AV_CODEC_ID_EAC3))
            {
                hr = BufferEAC3Frame(frame, frameSize);
                if (FAILED(hr))
                {
                    return hr;
                }
            }
            else if (!skipMux)
            {
                if (m_nCodecId == AV_CODEC_ID_DTS)
                {
                    const DTSBitstreamMode mode{ GetDTSHDBitstreamMode() };
                    if ((mode != DTS_Core) && (mode != m_DTSBitstreamMode)) {
                        ActivateDTSHDMuxing();
                    }
                    // Framing mode never calls ActivateDTSHDMuxing, and a 44.1 kHz stream is not
                    // known when the muxer is created at 768 kHz. Set the rate from this frame.
                    if (m_DTSBitstreamMode != DTS_Core)
                    {
                        av_opt_set_int(m_avBSContext->priv_data, "dtshd_rate",
                                       DTSHDTransmissionRate(m_bsParser.m_dwSampleRate, m_DTSBitstreamMode == DTS_HDMA),
                                       0);
                    }
                }

                m_pBitstreamPacket->data = frame;
                m_pBitstreamPacket->size = frameSize;

                // Write SPDIF muxed frame
                ret = av_write_frame(m_avBSContext, m_pBitstreamPacket);
                if (ret < 0)
                {
                    DbgLog((LOG_ERROR, 20, "::Bitstream(): av_write_frame returned error code (%d)", -ret));
                    if (FAILED(m_bsOutput.SetSize(0)))
                    {
                        return E_OUTOFMEMORY;
                    }
                    // Nothing was written. A missing period leaves every later burst early, and the
                    // DTS sync threshold will not correct a single frame.
                    hr = HoldDroppedDTSPeriod();
                    if (FAILED(hr))
                    {
                        return hr;
                    }
                    if (hr != S_OK)
                    {
                        continue;
                    }
                }
            }

            if (m_nCodecId != AV_CODEC_ID_TRUEHD)
            {
                m_bUpdateTimeCache = TRUE;

                // Set long-time cache to the first timestamp encountered, used by TrueHD and E-AC3 because the S/PDIF
                // muxer caches data internally If the current timestamp is not valid, use the last delivery timestamp
                // in m_rtStart
                if (m_rtBitstreamCache == AV_NOPTS_VALUE) {
                    m_rtBitstreamCache = m_rtStartInputCache != AV_NOPTS_VALUE ? m_rtStartInputCache : m_rtStart;
                }

                // Deliver frame
                if (m_bsOutput.GetCount() > 0)
                {
                    *hrDeliver = DeliverBitstream(m_nCodecId, m_bsOutput.Ptr(), m_bsOutput.GetCount(),
                                                  m_rtStartInputCache, m_rtStopInputCache);
                    if (FAILED(m_bsOutput.SetSize(0)))
                    {
                        return E_OUTOFMEMORY;
                    }
                    // Downstream rejected DTS-HD and the burst was not sent. Fill that period in core mode.
                    if ((*hrDeliver == VFW_E_TYPE_NOT_ACCEPTED) && (m_nCodecId == AV_CODEC_ID_DTS))
                    {
                        hr = HoldDroppedDTSPeriod();
                        if (FAILED(hr))
                        {
                            return hr;
                        }
                        if (hr == S_OK)
                        {
                            *hrDeliver = DeliverBitstream(m_nCodecId, m_bsOutput.Ptr(), m_bsOutput.GetCount(),
                                                          m_rtStartInputCache, m_rtStopInputCache);
                            if (FAILED(m_bsOutput.SetSize(0)))
                            {
                                return E_OUTOFMEMORY;
                            }
                        }
                    }
                }
            }

            /* if the bitstreaming context is lost at this point, then the deliver function caused a fallback to PCM */
            if (m_avBSContext == nullptr) { return S_FALSE; }
        }
    }

    if (bFlush && (m_nCodecId == AV_CODEC_ID_TRUEHD))
    {
        MATPadAndFlush(hrDeliver);
    }

    if (bFlush && (m_nCodecId == AV_CODEC_ID_EAC3))
    {
        hr = EmitEAC3Group();
        if (FAILED(hr))
        {
            return hr;
        }
        if (m_bsOutput.GetCount() > 0)
        {
            *hrDeliver = DeliverBitstream(m_nCodecId, m_bsOutput.Ptr(), m_bsOutput.GetCount(), m_rtStartInputCache,
                                          m_rtStopInputCache);
            if (FAILED(m_bsOutput.SetSize(0)))
            {
                return E_OUTOFMEMORY;
            }
        }
    }

    return S_OK;
}

HRESULT CLAVAudio::DeliverBitstream(AVCodecID codec, const BYTE *buffer, DWORD dwSize, REFERENCE_TIME rtStartInput,
                                    [[maybe_unused]] REFERENCE_TIME rtStopInput, BOOL bSwap, int nSamplesOffset)
{
    HRESULT hr{ S_OK };

    if (m_bFlushing) { return S_FALSE; }

    CMediaType mt{ CreateBitstreamMediaType(codec, m_bsParser.m_dwSampleRate) };

    // Decide DTS-HD acceptance before touching timestamps or flushing the allocator. A reject after
    // those updates used to advance one period here and again in the caller's core hold.
    if ((codec == AV_CODEC_ID_DTS) && (m_DTSBitstreamMode != DTS_Core) && (mt != m_pOutput->CurrentMediaType()))
    {
        if (m_pOutput->GetConnected()->QueryAccept(&mt) != S_OK)
        {
            DbgLog((LOG_TRACE, 1, L"DTS-HD Media Type rejected before delivery, falling back to DTS core"));
            m_bForceDTSCore = TRUE;
            UpdateBitstreamContext();
            return VFW_E_TYPE_NOT_ACCEPTED;
        }
    }

    if (FAILED(hr = ReconnectOutput(dwSize, mt)))
    {
        return hr;
    }

    IMediaSample *pOut;
    BYTE *pDataOut{ nullptr };
    if (FAILED(GetDeliveryBuffer(&pOut, &pDataOut)))
    {
        return E_FAIL;
    }

    // Snapshot timing state so a rejected burst can unwind without a double advance.
    const REFERENCE_TIME rtStartBefore{ m_rtStart };
    const double dStartOffsetBefore{ m_dStartOffset };
    const BOOL bDiscontinuityBefore{ m_bDiscontinuity };
    const BOOL bResyncBefore{ m_bResyncTimestamp };
    const REFERENCE_TIME rtBitstreamCacheBefore{ m_rtBitstreamCache };
    const auto restoreTiming{ [&]() {
        m_rtStart = rtStartBefore;
        m_dStartOffset = dStartOffsetBefore;
        m_bDiscontinuity = bDiscontinuityBefore;
        m_bResyncTimestamp = bResyncBefore;
        m_rtBitstreamCache = rtBitstreamCacheBefore;
    } };

    if (m_bResyncTimestamp && ((rtStartInput != AV_NOPTS_VALUE) || (m_rtBitstreamCache != AV_NOPTS_VALUE)))
    {
        if (m_rtBitstreamCache != AV_NOPTS_VALUE) {
            m_rtStart = m_rtBitstreamCache;
        } else {
            m_rtStart = rtStartInput;
        }
        m_bResyncTimestamp = FALSE;
    }

    REFERENCE_TIME rtStart{ m_rtStart };
    REFERENCE_TIME rtStop{ static_cast<REFERENCE_TIME>(AV_NOPTS_VALUE) };
    const REFERENCE_TIME rtOffset{ static_cast<REFERENCE_TIME>(std::round(DBL_SECOND_MULT * static_cast<double>(nSamplesOffset) / m_bsParser.m_dwSampleRate / m_dRate)) };
    const double dDuration{ DBL_SECOND_MULT * static_cast<double>(m_bsParser.m_dwSamples) / m_bsParser.m_dwSampleRate / m_dRate };
    m_dStartOffset += std::fmod(dDuration, 1.0);

    // Add rounded duration to rtStop
    rtStop = rtStart + static_cast<REFERENCE_TIME>((dDuration + 0.5));
    // and unrounded to m_rtStart..
    m_rtStart += static_cast<REFERENCE_TIME>(dDuration);
    // and accumulate error..
    if (m_dStartOffset > 0.5)
    {
        ++m_rtStart;
        m_dStartOffset -= 1.0;
    }

    REFERENCE_TIME rtJitter{ 0 };
    if (m_rtBitstreamCache != AV_NOPTS_VALUE) {
        rtJitter = rtStart - m_rtBitstreamCache + rtOffset;
    }
    m_faJitter.Sample(rtJitter);

    const REFERENCE_TIME rtJitterMin{ m_faJitter.AbsMinimum() };
    if (m_settings.AutoAVSync && ((std::abs)(rtJitterMin) > m_JitterLimit))
    {
        DbgLog((LOG_TRACE, 10, L"::Deliver(): corrected A/V sync by %I64d", rtJitterMin));
        m_rtStart -= rtJitterMin;
        rtStart -= rtJitterMin;
        m_faJitter.OffsetValues(-rtJitterMin);
        m_bDiscontinuity = TRUE;
    }

#ifdef DEBUG
    DbgLog((LOG_CUSTOM5, 20,
            L"Bitstream Delivery, rtStart(calc): %I64d, rtStart(input): %I64d, duration: %I64d, offset: %I64d, diff: %I64d", rtStart,
            m_rtBitstreamCache, rtStop - rtStart, rtOffset, rtJitter));

    if (m_faJitter.CurrentSample() == 0)
    {
        DbgLog((LOG_CUSTOM2, 20, L"Jitter Stats: min: %I64d - max: %I64d - avg: %I64d", rtJitterMin,
                m_faJitter.AbsMaximum(), m_faJitter.Average()));
    }
#endif
    m_rtBitstreamCache = AV_NOPTS_VALUE;

    if (m_settings.AudioDelayEnabled)
    {
        const REFERENCE_TIME rtDelay{ static_cast<REFERENCE_TIME>(((m_settings.AudioDelay * 10000i64) / m_dRate)) };
        rtStart += rtDelay;
        rtStop += rtDelay;
    }

    pOut->SetTime(&rtStart, &rtStop);
    pOut->SetMediaTime(nullptr, nullptr);

    pOut->SetPreroll(FALSE);
    pOut->SetDiscontinuity(m_bDiscontinuity);
    m_bDiscontinuity = FALSE;
    pOut->SetSyncPoint(TRUE);

    pOut->SetActualDataLength(dwSize);

    // byte-swap if needed
    if (bSwap)
    {
        lav_spdif_bswap_buf16(const_cast<std::uint16_t *>(reinterpret_cast<const std::uint16_t *>(pDataOut)),
                              const_cast<std::uint16_t *>(reinterpret_cast<const std::uint16_t *>(buffer)), dwSize >> 1);
    }
    else
    {
        std::memcpy(pDataOut, buffer, dwSize);
    }

    if (hr == S_OK)
    {
        hr = m_pOutput->GetConnected()->QueryAccept(&mt);
        if ((hr != S_OK) && (m_nCodecId == AV_CODEC_ID_DTS) && (m_DTSBitstreamMode != DTS_Core))
        {
            DbgLog((LOG_TRACE, 1, L"DTS-HD Media Type failed with %0#.8x, trying fallback to DTS core", hr));
            restoreTiming();
            m_bForceDTSCore = TRUE;
            UpdateBitstreamContext();
            SafeRelease(&pOut);
            // The HD burst was never sent. Caller will hold one silent period in core mode.
            return VFW_E_TYPE_NOT_ACCEPTED;
        }
        else if ((hr == S_FALSE) && m_settings.bBitstreamingFallback)
        {
            // The burst was not sent. Leave the HDMI clock where the PCM path will resync.
            restoreTiming();
            BitstreamFallbackToPCM();
            goto done;
        }
        DbgLog((LOG_TRACE, 1, L"Sending new Media Type (QueryAccept: %0#.8x)", hr));
        m_pOutput->SetMediaType(&mt);
        pOut->SetMediaType(&mt);
    }

    hr = m_pOutput->Deliver(pOut);
    if (FAILED(hr))
    {
        DbgLog((LOG_ERROR, 10, L"::DeliverBitstream failed with code: %0#.8x", hr));
        // The sample never reached the renderer. The next burst must reuse this period.
        restoreTiming();
    }

done:
    SafeRelease(&pOut);
    return hr;
}

HRESULT CLAVAudio::BitstreamFallbackToPCM()
{
    // fallback to decoding
    FreeBitstreamContext();

    for (int i{ 0 }; i < countof(lavf_bitstream_config); ++i)
    {
        if (lavf_bitstream_config[i].codec == m_nCodecId)
        {
            m_bBitstreamOverride[lavf_bitstream_config[i].config] = TRUE;
        }
    }

    m_bQueueResync = TRUE;

    return S_OK;
}
