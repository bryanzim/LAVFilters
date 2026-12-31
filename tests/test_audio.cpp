#include "harness.h"

#include "prefix.h"

extern "C"
{
#include <libswresample/swresample.h>
}

#include "BitWriter.h"
#include "UnitFixtures.h"
#include "growarray.h"
#include "../decoder/LAVAudio/LAVAudio.h"
#include "../decoder/LAVAudio/BitstreamParser.h"
#include "../decoder/LAVAudio/Media.h"
#include "IMediaSideDataFFmpeg.h"
#include "MediaSampleSideData.h"
#include "PostProcessor.h"
#include "moreuuids.h"

#ifdef _WIN32
#include <ks.h>
#include <ksmedia.h>
#endif

#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

AVCodecID LAVAudioFindCodecId(const CMediaType *mt);
const codec_config_t *LAVAudioGetCodecConfig(LAVAudioCodec codec);

LAV_TEST(tables, audio_media)
{
    CMediaType mt;
    mt.majortype = MEDIATYPE_Audio;
    mt.subtype = MEDIASUBTYPE_AAC;
    CHECK_EQ(LAVAudioFindCodecId(&mt), AV_CODEC_ID_AAC);
    mt.subtype = MEDIASUBTYPE_DOLBY_AC3;
    CHECK_EQ(LAVAudioFindCodecId(&mt), AV_CODEC_ID_AC3);
    mt.subtype = MEDIASUBTYPE_DOLBY_DDPLUS;
    CHECK_EQ(LAVAudioFindCodecId(&mt), AV_CODEC_ID_EAC3);
    mt.subtype = MEDIASUBTYPE_DOLBY_TRUEHD;
    CHECK_EQ(LAVAudioFindCodecId(&mt), AV_CODEC_ID_TRUEHD);
    mt.subtype = MEDIASUBTYPE_DTS;
    CHECK_EQ(LAVAudioFindCodecId(&mt), AV_CODEC_ID_DTS);
    mt.subtype = MEDIASUBTYPE_DTS_HD;
    CHECK_EQ(LAVAudioFindCodecId(&mt), AV_CODEC_ID_DTS);
    mt.subtype = MEDIASUBTYPE_FLAC;
    CHECK_EQ(LAVAudioFindCodecId(&mt), AV_CODEC_ID_FLAC);
    mt.subtype = MEDIASUBTYPE_PCM_SOWT;
    CHECK_EQ(LAVAudioFindCodecId(&mt), AV_CODEC_ID_PCM_SxxLE);
    mt.subtype = MEDIASUBTYPE_PCM_IN24_le;
    CHECK_EQ(LAVAudioFindCodecId(&mt), AV_CODEC_ID_PCM_S24LE);
    mt.subtype = MEDIASUBTYPE_PCM_IN32_le;
    CHECK_EQ(LAVAudioFindCodecId(&mt), AV_CODEC_ID_PCM_S32LE);
    mt.subtype = MEDIASUBTYPE_PCM_FL32_le;
    CHECK_EQ(LAVAudioFindCodecId(&mt), AV_CODEC_ID_PCM_F32LE);
    mt.subtype = MEDIASUBTYPE_PCM_TWOS;
    CHECK_EQ(LAVAudioFindCodecId(&mt), AV_CODEC_ID_PCM_SxxBE);
    mt.subtype = MEDIASUBTYPE_PCM_RAW;
    CHECK_EQ(LAVAudioFindCodecId(&mt), AV_CODEC_ID_PCM_QTRAW);
    mt.subtype = MEDIASUBTYPE_Vorbis2;
    CHECK_EQ(LAVAudioFindCodecId(&mt), AV_CODEC_ID_VORBIS);
    mt.subtype = MEDIASUBTYPE_TTA1;
    CHECK_EQ(LAVAudioFindCodecId(&mt), AV_CODEC_ID_TTA);
    mt.subtype = MEDIASUBTYPE_WAVPACK4;
    CHECK_EQ(LAVAudioFindCodecId(&mt), AV_CODEC_ID_WAVPACK);
    mt.subtype = MEDIASUBTYPE_WMAUDIO3;
    CHECK_EQ(LAVAudioFindCodecId(&mt), AV_CODEC_ID_WMAPRO);
    mt.subtype = MEDIASUBTYPE_MSAUDIO1;
    CHECK_EQ(LAVAudioFindCodecId(&mt), AV_CODEC_ID_WMAV1);
    mt.subtype = MEDIASUBTYPE_SPEEX;
    CHECK_EQ(LAVAudioFindCodecId(&mt), AV_CODEC_ID_SPEEX);
    mt.subtype = MEDIASUBTYPE_COOK;
    CHECK_EQ(LAVAudioFindCodecId(&mt), AV_CODEC_ID_COOK);
    mt.subtype = MEDIASUBTYPE_SIPR;
    CHECK_EQ(LAVAudioFindCodecId(&mt), AV_CODEC_ID_SIPR);
    mt.subtype = MEDIASUBTYPE_NULL;
    CHECK_EQ(LAVAudioFindCodecId(&mt), AV_CODEC_ID_NONE);

    const codec_config_t *cfg{ LAVAudioGetCodecConfig(Codec_AAC) };
    CHECK(cfg != nullptr);
    CHECK_EQ(cfg->codecs[0U], AV_CODEC_ID_AAC);

    CHECK(find_codec_override(AV_CODEC_ID_MP3) != nullptr);
    CHECK(find_codec_override(AV_CODEC_ID_AMR_WB) != nullptr);
    CHECK(find_codec_override(AV_CODEC_ID_AAC) == nullptr);

    for (int ch{ 1 }; ch <= 8; ++ch)
    {
        CHECK(get_channel_mask(ch) != 0U);
    }
    CHECK_EQ(get_channel_mask(0), 0U);
    CHECK_EQ(get_channel_mask(9), 0U);

    CHECK_EQ(get_byte_per_sample(SampleFormat_U8), 1);
    CHECK_EQ(get_byte_per_sample(SampleFormat_16), 2);
    CHECK_EQ(get_byte_per_sample(SampleFormat_24), 3);
    CHECK_EQ(get_byte_per_sample(SampleFormat_32), 4);
    CHECK_EQ(get_byte_per_sample(SampleFormat_FP32), 4);

    CHECK_EQ(get_lav_sample_fmt(AV_SAMPLE_FMT_S16, 0), SampleFormat_16);
    CHECK_EQ(get_lav_sample_fmt(AV_SAMPLE_FMT_S32, 24), SampleFormat_24);
    CHECK_EQ(get_lav_sample_fmt(AV_SAMPLE_FMT_S32, 32), SampleFormat_32);
    CHECK_EQ(get_lav_sample_fmt(AV_SAMPLE_FMT_S32, 0), SampleFormat_32);
    CHECK_EQ(get_lav_sample_fmt(AV_SAMPLE_FMT_S16P, 16), SampleFormat_16);
    CHECK_EQ(get_lav_sample_fmt(AV_SAMPLE_FMT_S32P, 20), SampleFormat_24);
    CHECK_EQ(get_lav_sample_fmt(AV_SAMPLE_FMT_FLT, 0), SampleFormat_FP32);
    CHECK_EQ(get_lav_sample_fmt(AV_SAMPLE_FMT_U8, 0), SampleFormat_U8);
    CHECK_EQ(get_ff_sample_fmt(SampleFormat_16), AV_SAMPLE_FMT_S16);
    CHECK_EQ(get_ff_sample_fmt(SampleFormat_FP32), AV_SAMPLE_FMT_FLT);

    const DWORD stereo{ KSAUDIO_SPEAKER_STEREO };
    CHECK_EQ(get_channel_from_flag(stereo, SPEAKER_FRONT_LEFT), 0);
    CHECK_EQ(get_channel_from_flag(stereo, SPEAKER_FRONT_RIGHT), 1);
    CHECK_EQ(get_flag_from_channel(stereo, 0), static_cast<DWORD>(SPEAKER_FRONT_LEFT));
    CHECK_EQ(get_flag_from_channel(stereo, 1), static_cast<DWORD>(SPEAKER_FRONT_RIGHT));
    CHECK(get_sample_format_desc(SampleFormat_16) != nullptr);
    CHECK(get_channel_desc(SPEAKER_FRONT_LEFT) != nullptr);

    const std::uint8_t u8{ 255 };
    CHECK(std::fabs(get_sample_from_buffer<float>(&u8, SampleFormat_U8)) > 0.0f);
    const std::int16_t s16{ 16384 };
    CHECK(get_sample_from_buffer<float>(reinterpret_cast<const BYTE *>(&s16), SampleFormat_16) > 0.4f);
    const BYTE s24[3U]{ 0x00, 0x00, 0x40 };
    CHECK(get_sample_from_buffer<double>(s24, SampleFormat_24) != 0.0);
    const std::int32_t s32{ 1 << 30 };
    CHECK(get_sample_from_buffer<float>(reinterpret_cast<const BYTE *>(&s32), SampleFormat_32) > 0.4f);
    const float fp{ 0.25f };
    CHECK(std::fabs(get_sample_from_buffer<float>(reinterpret_cast<const BYTE *>(&fp), SampleFormat_FP32) - 0.25f) < 0.001f);

    std::uint16_t src[9U]{ 0x0102, 0x0304, 0x0506, 0x0708, 0x090A, 0x0B0C, 0x0D0E, 0x0F10, 0x1112 };
    std::uint16_t dst[9U]{};
    lav_spdif_bswap_buf16(dst, src, 0);
    lav_spdif_bswap_buf16(dst, src, 1);
    CHECK_EQ(dst[0U], 0x0201);
    lav_spdif_bswap_buf16(dst, src, 2);
    CHECK_EQ(dst[1U], 0x0403);
    lav_spdif_bswap_buf16(dst, src, 3);
    CHECK_EQ(dst[2U], 0x0605);
    lav_spdif_bswap_buf16(dst, src, 4);
    CHECK_EQ(dst[3U], 0x0807);
    lav_spdif_bswap_buf16(dst, src, 5);
    CHECK_EQ(dst[4U], 0x0A09);
    lav_spdif_bswap_buf16(dst, src, 6);
    CHECK_EQ(dst[5U], 0x0C0B);
    lav_spdif_bswap_buf16(dst, src, 7);
    lav_spdif_bswap_buf16(dst, src, 8);
    CHECK_EQ(dst[7U], 0x100F);
    lav_spdif_bswap_buf16(dst, src, 9);
    CHECK_EQ(dst[8U], 0x1211);
}

LAV_TEST(channelmap, remap_and_scale)
{
    BufferDetails pcm;
    pcm.sfFormat = SampleFormat_16;
    pcm.nSamples = 2U;
    pcm.wBitsPerSample = 16;
    av_channel_layout_default(&pcm.layout, 2);
    const std::int16_t samples[]{ 1000, -2000, 3000, -4000 };
    CHECK(SUCCEEDED(pcm.bBuffer->SetSize(sizeof(samples))));
    std::memcpy(pcm.bBuffer->Ptr(), samples, sizeof(samples));

    ExtendedChannelMap map{};
    ExtChMapClear(&map);
    ExtChMapSet(&map, 0, 1, 0);
    ExtChMapSet(&map, 1, 0, 0);
    CHECK_EQ(ExtendedChannelMapping(&pcm, 2U, map), S_OK);
    CHECK_EQ(pcm.layout.nb_channels, 2);
    const std::int16_t *swapped{ reinterpret_cast<const std::int16_t *>(pcm.bBuffer->Ptr()) };
    CHECK_EQ(swapped[0U], -2000);
    CHECK_EQ(swapped[1U], 1000);
    CHECK_EQ(swapped[2U], -4000);
    CHECK_EQ(swapped[3U], 3000);

    ExtChMapClear(&map);
    ExtChMapSet(&map, 0, 0, 0);
    ExtChMapSet(&map, 1, -1, 0);
    CHECK_EQ(ExtendedChannelMapping(&pcm, 2U, map), S_OK);
    const std::int16_t *silenced{ reinterpret_cast<const std::int16_t *>(pcm.bBuffer->Ptr()) };
    CHECK_EQ(silenced[1U], 0);
    CHECK_EQ(silenced[3U], 0);

    BufferDetails scaled;
    scaled.sfFormat = SampleFormat_16;
    scaled.nSamples = 1U;
    av_channel_layout_default(&scaled.layout, 1);
    const std::int16_t loud{ 1000 };
    CHECK(SUCCEEDED(scaled.bBuffer->SetSize(sizeof(loud))));
    std::memcpy(scaled.bBuffer->Ptr(), &loud, sizeof(loud));
    ExtChMapClear(&map);
    ExtChMapSet(&map, 0, 0, -2);
    CHECK_EQ(ExtendedChannelMapping(&scaled, 1U, map), S_OK);
    const std::int16_t half{ *reinterpret_cast<const std::int16_t *>(scaled.bBuffer->Ptr()) };
    CHECK(half < 1000);
    CHECK(half > 0);

    BufferDetails u8;
    u8.sfFormat = SampleFormat_U8;
    u8.nSamples = 1U;
    av_channel_layout_default(&u8.layout, 1);
    const BYTE mid{ 128 };
    CHECK(SUCCEEDED(u8.bBuffer->SetSize(1)));
    u8.bBuffer->Ptr()[0U] = mid;
    ExtChMapClear(&map);
    ExtChMapSet(&map, 0, -1, 0);
    CHECK_EQ(ExtendedChannelMapping(&u8, 1U, map), S_OK);
    CHECK_EQ(u8.bBuffer->Ptr()[0U], 128);

    BufferDetails fp;
    fp.sfFormat = SampleFormat_FP32;
    fp.nSamples = 1U;
    av_channel_layout_default(&fp.layout, 1);
    const float sample{ 0.25f };
    CHECK(SUCCEEDED(fp.bBuffer->SetSize(sizeof(sample))));
    std::memcpy(fp.bBuffer->Ptr(), &sample, sizeof(sample));
    ExtChMapClear(&map);
    ExtChMapSet(&map, 0, 0, 2);
    CHECK_EQ(ExtendedChannelMapping(&fp, 1U, map), S_OK);
    const float boosted{ *reinterpret_cast<const float *>(fp.bBuffer->Ptr()) };
    CHECK(boosted > 0.25f);

    BufferDetails s24;
    s24.sfFormat = SampleFormat_24;
    s24.nSamples = 1U;
    av_channel_layout_default(&s24.layout, 2);
    const BYTE stereo24[]{ 0x11, 0x22, 0x33, 0x44, 0x55, 0x66 };
    CHECK(SUCCEEDED(s24.bBuffer->SetSize(sizeof(stereo24))));
    std::memcpy(s24.bBuffer->Ptr(), stereo24, sizeof(stereo24));
    ExtChMapClear(&map);
    ExtChMapSet(&map, 0, 1, 0);
    CHECK_EQ(ExtendedChannelMapping(&s24, 1U, map), S_OK);
    CHECK_EQ(s24.layout.nb_channels, 1);
    CHECK_EQ(s24.bBuffer->Ptr()[0U], 0x44);

    BufferDetails s32;
    s32.sfFormat = SampleFormat_32;
    s32.nSamples = 1U;
    av_channel_layout_default(&s32.layout, 1);
    const std::int32_t wide{ 1 << 20 };
    CHECK(SUCCEEDED(s32.bBuffer->SetSize(sizeof(wide))));
    std::memcpy(s32.bBuffer->Ptr(), &wide, sizeof(wide));
    ExtChMapClear(&map);
    ExtChMapSet(&map, 0, 0, 0);
    CHECK_EQ(ExtendedChannelMapping(&s32, 1U, map), S_OK);
    CHECK_EQ(*reinterpret_cast<const std::int32_t *>(s32.bBuffer->Ptr()), wide);
}

class StubAllocator : public CBaseAllocator
{
  public:
    explicit StubAllocator(HRESULT *phr)
        : CBaseAllocator(TEXT("lav_unit"), nullptr, phr, TRUE, TRUE)
    {
    }

  protected:
    void Free() override
    {
    }
};

class TestMediaSampleSideData : public CMediaSampleSideData
{
  public:
    TestMediaSampleSideData(CBaseAllocator *allocator, HRESULT *phr, BYTE *buffer, const LONG length)
        : CMediaSampleSideData(TEXT("unit"), allocator, phr, buffer, length)
    {
    }

    STDMETHODIMP_(ULONG) AddRef() override
    {
        return CMediaSample::AddRef();
    }
};

class LavUnitAudioAccess
{
  public:
    static HRESULT PadTo32(CLAVAudio &audio, BufferDetails *buffer)
    {
        return audio.PadTo32(buffer);
    }

    static HRESULT Truncate32Buffer(CLAVAudio &audio, BufferDetails *buffer)
    {
        return audio.Truncate32Buffer(buffer);
    }

    static HRESULT PostProcess(CLAVAudio &audio, BufferDetails *buffer)
    {
        return audio.PostProcess(buffer);
    }

    static HRESULT CheckChannelLayoutConformity(CLAVAudio &audio, AVChannelLayout *layout)
    {
        return audio.CheckChannelLayoutConformity(layout);
    }

    static HRESULT SetMediaType(CLAVAudio &audio, const CMediaType *mt)
    {
        return audio.m_pInput->SetMediaType(mt);
    }

    static HRESULT Decode(CLAVAudio &audio, const BYTE *data, const int size, int &consumed, HRESULT *hrDeliver)
    {
        return audio.Decode(data, size, consumed, hrDeliver, nullptr);
    }

    static HRESULT DecodeSample(CLAVAudio &audio, const BYTE *data, const int size, int &consumed, HRESULT *hrDeliver,
                                IMediaSample *sample)
    {
        return audio.Decode(data, size, consumed, hrDeliver, sample);
    }

    static void MATWriteHeader(CLAVAudio &audio)
    {
        audio.MATWriteHeader();
    }

    static HRESULT BufferEAC3Frame(CLAVAudio &audio, const BYTE *frame, const int size)
    {
        return audio.BufferEAC3Frame(frame, size);
    }

    static HRESULT EmitEAC3Group(CLAVAudio &audio)
    {
        return audio.EmitEAC3Group();
    }

    static GrowableArray<BYTE> &BitstreamOutput(CLAVAudio &audio)
    {
        return audio.m_bsOutput;
    }

    static BufferDetails &OutputQueue(CLAVAudio &audio)
    {
        return audio.m_OutputQueue;
    }

    static void SetStartInput(CLAVAudio &audio, const REFERENCE_TIME start)
    {
        audio.m_rtStartInput = start;
    }

    static HRESULT QueueOutput(CLAVAudio &audio, BufferDetails &buffer)
    {
        return audio.QueueOutput(buffer);
    }

    static void CreateBDLPCMHeader(const CLAVAudio &audio, BYTE *buf, const WAVEFORMATEX_HDMV_LPCM *wfex)
    {
        audio.CreateBDLPCMHeader(buf, wfex);
    }

    static void CreateDVDLPCMHeader(const CLAVAudio &audio, BYTE *buf, const WAVEFORMATEX *wfex)
    {
        audio.CreateDVDLPCMHeader(buf, wfex);
    }

    static HRESULT ParseRealAudioHeader(CLAVAudio &audio, const BYTE *extra, const std::size_t extraLen)
    {
        return audio.ParseRealAudioHeader(extra, extraLen);
    }

    static void SetCodecId(CLAVAudio &audio, const AVCodecID codec)
    {
        audio.m_nCodecId = codec;
    }

    static CBitstreamParser &BitstreamParser(CLAVAudio &audio)
    {
        return audio.m_bsParser;
    }

    static int RaFlavor(const CLAVAudio &audio)
    {
        return audio.m_raData.flavor;
    }

    static int RaCodedFrameSize(const CLAVAudio &audio)
    {
        return audio.m_raData.coded_frame_size;
    }

    static unsigned RaDeintId(const CLAVAudio &audio)
    {
        return audio.m_raData.deint_id;
    }

    static void SetAllowRawSpdif(CLAVAudio &audio, const BOOL allow)
    {
        audio.m_settings.AllowRawSPDIF = allow;
    }

    static void SetOutput51Legacy(CLAVAudio &audio, const BOOL legacy)
    {
        audio.m_settings.Output51Legacy = legacy;
    }

    static HRESULT EmitSilentBitstreamPeriod(CLAVAudio &audio)
    {
        return audio.EmitSilentBitstreamPeriod();
    }

    static void SetDtsHdMode(CLAVAudio &audio)
    {
        audio.m_DTSBitstreamMode = CLAVAudio::DTS_HDMA;
    }

    static void SetDtsHdHrMode(CLAVAudio &audio)
    {
        audio.m_DTSBitstreamMode = CLAVAudio::DTS_HDHR;
    }

    static HRESULT BitstreamFallbackToPCM(CLAVAudio &audio)
    {
        return audio.BitstreamFallbackToPCM();
    }

    static BOOL BitstreamOverride(const CLAVAudio &audio, const int index)
    {
        return audio.m_bBitstreamOverride[static_cast<std::size_t>(index)];
    }

    static float VolumeAverage(const CLAVAudio &audio, const std::size_t channel)
    {
        return audio.m_faVolume[channel].Average();
    }

    static LAVAudioSampleFormat BestAvailable(CLAVAudio &audio, const LAVAudioSampleFormat inFormat, int *bits = nullptr)
    {
        return audio.GetBestAvailableSampleFormat(inFormat, bits, TRUE);
    }

    static HRESULT SetInputType(CLAVAudio &audio, const CMediaType *mt)
    {
        return audio.SetMediaType(PINDIR_INPUT, mt);
    }

    static HRESULT ProcessBuffer(CLAVAudio &audio, IMediaSample *sample, const BOOL eof)
    {
        return audio.ProcessBuffer(sample, eof);
    }

    static GrowableArray<BYTE> &Buffer(CLAVAudio &audio)
    {
        return audio.m_buff;
    }

    static BOOL FindDTSInPCM(const CLAVAudio &audio)
    {
        return audio.m_bFindDTSInPCM;
    }

    static AVCodecID CodecId(const CLAVAudio &audio)
    {
        return audio.m_nCodecId;
    }

    static HRESULT BitstreamTrueHD(CLAVAudio &audio, const BYTE *data, const int size, HRESULT *hrDeliver)
    {
        return audio.BitstreamTrueHD(data, size, hrDeliver);
    }

    static int TrueHDPaddingDebt(const CLAVAudio &audio)
    {
        return audio.m_TrueHDMATState.paddingDebt;
    }

    static int TrueHDRatebits(const CLAVAudio &audio)
    {
        return audio.m_TrueHDMATState.ratebits;
    }

    static CMediaType CreateBitstreamMediaType(CLAVAudio &audio, const AVCodecID codec, const DWORD sampleRate)
    {
        return audio.CreateBitstreamMediaType(codec, sampleRate, FALSE);
    }

    static BOOL IsSampleFormatSupported(CLAVAudio &audio, const LAVAudioSampleFormat format)
    {
        return audio.IsSampleFormatSupported(format);
    }

    static HRESULT CheckTransform(CLAVAudio &audio, const CMediaType *inType, const CMediaType *outType)
    {
        return audio.CheckTransform(inType, outType);
    }

    static void ResetBitstreamGap(CLAVAudio &audio)
    {
        audio.ResetBitstreamGap();
    }

    static int PrimeRemaining(const CLAVAudio &audio)
    {
        return audio.m_nBitstreamPrimeRemaining;
    }

    static bool HasBitstreamContext(const CLAVAudio &audio)
    {
        return audio.m_avBSContext != nullptr;
    }

    static HRESULT PerformFlush(CLAVAudio &audio)
    {
        return audio.PerformFlush();
    }

    static HRESULT ResyncMPEGAudio(CLAVAudio &audio)
    {
        return audio.ResyncMPEGAudio();
    }

    static BOOL IsBitstreaming(CLAVAudio &audio, const AVCodecID codec)
    {
        return audio.IsBitstreaming(codec);
    }

    static CLAVAudio::DTSBitstreamMode GetDTSHDBitstreamMode(CLAVAudio &audio)
    {
        return audio.GetDTSHDBitstreamMode();
    }

    static HRESULT HoldDroppedDTSPeriod(CLAVAudio &audio)
    {
        return audio.HoldDroppedDTSPeriod();
    }

    static CMediaType CreateMediaType(CLAVAudio &audio, const LAVAudioSampleFormat format, const DWORD rate,
                                      const WORD channels, const DWORD mask, const WORD bits)
    {
        return audio.CreateMediaType(format, rate, channels, mask, bits);
    }

    static const AVCodecContext *CodecContext(const CLAVAudio &audio)
    {
        return audio.m_pAVCtx;
    }

    static AVCodecContext *MutableCodecContext(CLAVAudio &audio)
    {
        return audio.m_pAVCtx;
    }

    static bool HasParser(const CLAVAudio &audio)
    {
        return audio.m_pParser != nullptr;
    }
};

LAV_TEST(audiopost, process_decode_mat)
{
    HRESULT phr{ S_OK };
    CLAVAudio audio(nullptr, &phr);
    CHECK(SUCCEEDED(phr));

    BufferDetails pad;
    pad.sfFormat = SampleFormat_24;
    pad.nSamples = 1U;
    pad.wBitsPerSample = 24;
    av_channel_layout_default(&pad.layout, 1);
    const BYTE s24[3U]{ 0x11, 0x22, 0x33 };
    CHECK(SUCCEEDED(pad.bBuffer->SetSize(3)));
    std::memcpy(pad.bBuffer->Ptr(), s24, 3);
    CHECK_EQ(LavUnitAudioAccess::PadTo32(audio, &pad), S_OK);
    CHECK_EQ(pad.sfFormat, SampleFormat_32);
    CHECK_EQ(pad.bBuffer->GetCount(), 4U);
    CHECK_EQ(pad.bBuffer->Ptr()[0U], 0);
    CHECK_EQ(pad.bBuffer->Ptr()[1U], 0x11);
    CHECK_EQ(pad.bBuffer->Ptr()[3U], 0x33);

    CHECK_EQ(LavUnitAudioAccess::Truncate32Buffer(audio, &pad), S_OK);
    CHECK_EQ(pad.sfFormat, SampleFormat_24);
    CHECK_EQ(pad.bBuffer->GetCount(), 3U);
    CHECK_EQ(pad.bBuffer->Ptr()[0U], 0x11);
    CHECK_EQ(pad.bBuffer->Ptr()[2U], 0x33);

    AVChannelLayout stereo{};
    av_channel_layout_default(&stereo, 2);
    CHECK_EQ(LavUnitAudioAccess::CheckChannelLayoutConformity(audio, &stereo), S_FALSE);
    AVChannelLayout sixone{};
    av_channel_layout_from_mask(&sixone, AV_CH_LAYOUT_6POINT1);
    CHECK_EQ(LavUnitAudioAccess::CheckChannelLayoutConformity(audio, &sixone), S_OK);
    av_channel_layout_uninit(&sixone);

    BufferDetails pcm;
    pcm.sfFormat = SampleFormat_16;
    pcm.nSamples = 2U;
    pcm.wBitsPerSample = 16;
    pcm.dwSamplesPerSec = 48000;
    av_channel_layout_default(&pcm.layout, 2);
    const std::int16_t samples[]{ 1000, -1000, 2000, -2000 };
    CHECK(SUCCEEDED(pcm.bBuffer->SetSize(sizeof(samples))));
    std::memcpy(pcm.bBuffer->Ptr(), samples, sizeof(samples));
    CHECK_EQ(LavUnitAudioAccess::PostProcess(audio, &pcm), S_OK);
    CHECK_EQ(pcm.nSamples, 2U);
    CHECK_EQ(*reinterpret_cast<const std::int16_t *>(pcm.bBuffer->Ptr()), 1000);

    CHECK_EQ(audio.SetMixingEnabled(TRUE), S_OK);
    CHECK_EQ(audio.SetMixingLayout(static_cast<DWORD>(AV_CH_LAYOUT_STEREO)), S_OK);
    BufferDetails five{};
    five.sfFormat = SampleFormat_FP32;
    five.nSamples = 1U;
    five.wBitsPerSample = 32;
    five.dwSamplesPerSec = 48000;
    av_channel_layout_from_mask(&five.layout, AV_CH_LAYOUT_5POINT1);
    const float surround[6U]{ 0.1f, 0.2f, 0.0f, 0.0f, 0.0f, 0.0f };
    CHECK(SUCCEEDED(five.bBuffer->SetSize(sizeof(surround))));
    std::memcpy(five.bBuffer->Ptr(), surround, sizeof(surround));
    CHECK_EQ(LavUnitAudioAccess::PostProcess(audio, &five), S_OK);
    CHECK_EQ(five.layout.nb_channels, 2);

    CMediaType mt;
    mt.majortype = MEDIATYPE_Audio;
    mt.subtype = MEDIASUBTYPE_PCM_SOWT;
    mt.formattype = FORMAT_WaveFormatEx;
    WAVEFORMATEX wfex{};
    wfex.wFormatTag = WAVE_FORMAT_PCM;
    wfex.nChannels = 2;
    wfex.nSamplesPerSec = 48000;
    wfex.wBitsPerSample = 16;
    wfex.nBlockAlign = 4;
    wfex.nAvgBytesPerSec = 192000;
    mt.SetFormat(reinterpret_cast<BYTE *>(&wfex), sizeof(wfex));
    CHECK_EQ(LavUnitAudioAccess::SetMediaType(audio, &mt), S_OK);
    std::vector<BYTE> raw(64U, 0);
    raw[0U] = 0x34;
    raw[1U] = 0x12;
    int consumed{ 0 };
    HRESULT hrDeliver{ S_OK };
    CHECK(SUCCEEDED(LavUnitAudioAccess::Decode(audio, raw.data(), static_cast<int>(raw.size()), consumed, &hrDeliver)));
    CHECK(consumed > 0);
    CHECK(LavUnitAudioAccess::OutputQueue(audio).nSamples > 0U);

    LavUnitAudioAccess::MATWriteHeader(audio);
    GrowableArray<BYTE> &mat{ LavUnitAudioAccess::BitstreamOutput(audio) };
    CHECK(mat.GetCount() >= 8U);
    CHECK_EQ(mat.Ptr()[0U], 0xF8);
    CHECK_EQ(mat.Ptr()[1U], 0x72);
    CHECK_EQ(mat.Ptr()[8U], 0x07);
    CHECK_EQ(mat.Ptr()[9U], 0x9E);

    const BYTE eac3[]{ 0x0B, 0x77, 0x00, 0x3F, 0x00, 0x58 };
    for (int i{ 0 }; i < 6; ++i)
    {
        CHECK_EQ(LavUnitAudioAccess::BufferEAC3Frame(audio, eac3, 6), S_OK);
    }
    CHECK(LavUnitAudioAccess::BitstreamOutput(audio).GetCount() >= 8U);
    CHECK_EQ(LavUnitAudioAccess::BitstreamOutput(audio).Ptr()[0U], 0x72);
    CHECK_EQ(LavUnitAudioAccess::BitstreamOutput(audio).Ptr()[1U], 0xF8);

    av_channel_layout_uninit(&stereo);
}

LAV_TEST(audiopost, convert_expand_layout)
{
    HRESULT phr{ S_OK };
    CLAVAudio audio(nullptr, &phr);
    CHECK(SUCCEEDED(phr));

    CHECK_EQ(audio.SetSampleFormat(SampleFormat_16, FALSE), S_OK);
    BufferDetails conv;
    conv.sfFormat = SampleFormat_16;
    conv.nSamples = 2U;
    conv.wBitsPerSample = 16;
    conv.dwSamplesPerSec = 48000;
    av_channel_layout_default(&conv.layout, 2);
    const std::int16_t samples[]{ 1200, -800, 400, -200 };
    CHECK(SUCCEEDED(conv.bBuffer->SetSize(sizeof(samples))));
    std::memcpy(conv.bBuffer->Ptr(), samples, sizeof(samples));
    CHECK_EQ(LavUnitAudioAccess::PostProcess(audio, &conv), S_OK);
    CHECK(conv.sfFormat != SampleFormat_16);
    CHECK(conv.bBuffer->GetCount() > sizeof(samples));

    CHECK_EQ(audio.SetSampleFormat(SampleFormat_16, TRUE), S_OK);
    CHECK_EQ(audio.SetExpandMono(TRUE), S_OK);
    BufferDetails mono;
    mono.sfFormat = SampleFormat_16;
    mono.nSamples = 2U;
    mono.wBitsPerSample = 16;
    mono.dwSamplesPerSec = 48000;
    av_channel_layout_default(&mono.layout, 1);
    const std::int16_t monoSamples[]{ 1000, -500 };
    CHECK(SUCCEEDED(mono.bBuffer->SetSize(sizeof(monoSamples))));
    std::memcpy(mono.bBuffer->Ptr(), monoSamples, sizeof(monoSamples));
    CHECK_EQ(LavUnitAudioAccess::PostProcess(audio, &mono), S_OK);
    CHECK_EQ(mono.layout.nb_channels, 2);
    const std::int16_t *expanded{ reinterpret_cast<const std::int16_t *>(mono.bBuffer->Ptr()) };
    CHECK_EQ(expanded[0U], expanded[1U]);

    CHECK_EQ(audio.SetExpandMono(FALSE), S_OK);
    CHECK_EQ(audio.SetOutputStandardLayout(TRUE), S_OK);
    BufferDetails six;
    six.sfFormat = SampleFormat_16;
    six.nSamples = 1U;
    six.wBitsPerSample = 16;
    six.dwSamplesPerSec = 48000;
    av_channel_layout_from_mask(&six.layout, AV_CH_LAYOUT_6POINT1);
    const std::int16_t sixSamples[7U]{ 1, 2, 3, 4, 5, 6, 7 };
    CHECK(SUCCEEDED(six.bBuffer->SetSize(sizeof(sixSamples))));
    std::memcpy(six.bBuffer->Ptr(), sixSamples, sizeof(sixSamples));
    CHECK_EQ(LavUnitAudioAccess::PostProcess(audio, &six), S_OK);
    CHECK_EQ(six.layout.nb_channels, 7);
    CHECK_EQ(six.layout.u.mask, static_cast<std::uint64_t>(AV_CH_LAYOUT_6POINT1_BACK));
}

namespace
{
std::uint8_t flac_crc8(const BYTE *data, const std::size_t size)
{
    std::uint8_t crc{ 0 };
    for (std::size_t i{ 0U }; i < size; ++i)
    {
        crc ^= data[i];
        for (int bit{ 0 }; bit < 8; ++bit)
        {
            crc = (crc & 0x80U) ? static_cast<std::uint8_t>((crc << 1) ^ 0x07U) : static_cast<std::uint8_t>(crc << 1);
        }
    }
    return crc;
}

std::uint16_t flac_crc16(const BYTE *data, const std::size_t size)
{
    std::uint16_t crc{ 0 };
    for (std::size_t i{ 0U }; i < size; ++i)
    {
        crc ^= static_cast<std::uint16_t>(data[i]) << 8;
        for (int bit{ 0 }; bit < 8; ++bit)
        {
            crc = (crc & 0x8000U) ? static_cast<std::uint16_t>((crc << 1) ^ 0x8005U) : static_cast<std::uint16_t>(crc << 1);
        }
    }
    return crc;
}

std::vector<BYTE> make_flac_streaminfo()
{
    std::vector<BYTE> info(34U, 0);
    info[0U] = 0;
    info[1U] = 192;
    info[2U] = 0;
    info[3U] = 192;
    info[10U] = 0x0B;
    info[11U] = 0xB8;
    info[12U] = 0x02;
    info[13U] = 0xF0;
    info[17U] = 192;
    std::vector<BYTE> extra{ 'f', 'L', 'a', 'C', 0x80, 0x00, 0x00, 0x22 };
    extra.insert(extra.end(), info.begin(), info.end());
    return extra;
}

std::vector<BYTE> make_flac_silent_frame()
{
    BitWriter header;
    header.write(0x3FFE, 14);
    header.write(0, 1);
    header.write(0, 1);
    header.write(1, 4);
    header.write(0xA, 4);
    header.write(1, 4);
    header.write(4, 3);
    header.write(0, 1);
    header.write(0, 8);
    header.pad();
    std::vector<BYTE> frame{ header.bytes() };
    frame.push_back(flac_crc8(frame.data(), frame.size()));

    BitWriter body;
    for (int ch{ 0 }; ch < 2; ++ch)
    {
        body.write(0, 1);
        body.write(0, 6);
        body.write(0, 1);
        body.write(0, 16);
    }
    body.pad();
    frame.insert(frame.end(), body.bytes().begin(), body.bytes().end());
    const std::uint16_t crc{ flac_crc16(frame.data(), frame.size()) };
    frame.push_back(static_cast<BYTE>(crc >> 8));
    frame.push_back(static_cast<BYTE>(crc & 0xFFU));
    return padded(frame);
}
}

LAV_TEST(audiopost, flac_decode)
{
    HRESULT phr{ S_OK };
    CLAVAudio audio(nullptr, &phr);
    CHECK(SUCCEEDED(phr));

    const std::vector<BYTE> extra{ make_flac_streaminfo() };
    std::vector<BYTE> format(sizeof(WAVEFORMATEX) + extra.size(), 0);
    auto *wfex{ reinterpret_cast<WAVEFORMATEX *>(format.data()) };
    wfex->wFormatTag = WAVE_FORMAT_FLAC;
    wfex->nChannels = 2;
    wfex->nSamplesPerSec = 48000;
    wfex->wBitsPerSample = 16;
    wfex->nBlockAlign = 4;
    wfex->nAvgBytesPerSec = 192000;
    wfex->cbSize = static_cast<WORD>(extra.size());
    std::memcpy(format.data() + sizeof(WAVEFORMATEX), extra.data(), extra.size());

    CMediaType mt;
    mt.majortype = MEDIATYPE_Audio;
    mt.subtype = MEDIASUBTYPE_FLAC;
    mt.formattype = FORMAT_WaveFormatEx;
    mt.SetFormat(format.data(), static_cast<ULONG>(format.size()));
    CHECK_EQ(LavUnitAudioAccess::SetMediaType(audio, &mt), S_OK);

    const std::vector<BYTE> flac{ make_flac_silent_frame() };
    int consumed{ 0 };
    HRESULT hrDeliver{ S_OK };
    CHECK(SUCCEEDED(
        LavUnitAudioAccess::Decode(audio, flac.data(), static_cast<int>(flac.size() - kPad), consumed, &hrDeliver)));
    CHECK(consumed > 0);
    CHECK(LavUnitAudioAccess::OutputQueue(audio).nSamples > 0U);
}

LAV_TEST(audiopost, layout_conformity)
{
    HRESULT phr{ S_OK };
    CLAVAudio audio(nullptr, &phr);
    CHECK(SUCCEEDED(phr));

    CHECK_EQ(audio.SetOutputStandardLayout(TRUE), S_OK);
    BufferDetails five{};
    five.sfFormat = SampleFormat_16;
    five.nSamples = 1U;
    five.wBitsPerSample = 16;
    five.dwSamplesPerSec = 48000;
    av_channel_layout_from_mask(&five.layout, AV_CH_LAYOUT_QUAD);
    const std::array<std::int16_t, 4U> quad{ 1, 2, 3, 4 };
    CHECK(SUCCEEDED(five.bBuffer->SetSize(sizeof(quad))));
    std::memcpy(five.bBuffer->Ptr(), quad.data(), sizeof(quad));
    CHECK_EQ(LavUnitAudioAccess::PostProcess(audio, &five), S_OK);
    CHECK_EQ(five.layout.nb_channels, 6);
    CHECK_EQ(five.layout.u.mask, static_cast<std::uint64_t>(AV_CH_LAYOUT_5POINT1));

    BufferDetails seven{};
    seven.sfFormat = SampleFormat_16;
    seven.nSamples = 1U;
    seven.wBitsPerSample = 16;
    seven.dwSamplesPerSec = 48000;
    av_channel_layout_from_mask(&seven.layout, AV_CH_LAYOUT_7POINT0);
    const std::array<std::int16_t, 7U> sevenSamples{ 1, 2, 3, 4, 5, 6, 7 };
    CHECK(SUCCEEDED(seven.bBuffer->SetSize(sizeof(sevenSamples))));
    std::memcpy(seven.bBuffer->Ptr(), sevenSamples.data(), sizeof(sevenSamples));
    CHECK_EQ(LavUnitAudioAccess::PostProcess(audio, &seven), S_OK);
    CHECK_EQ(seven.layout.nb_channels, 8);
    CHECK_EQ(seven.layout.u.mask, static_cast<std::uint64_t>(AV_CH_LAYOUT_7POINT1));

    CHECK_EQ(audio.SetExpand61(TRUE), S_OK);
    BufferDetails six{};
    six.sfFormat = SampleFormat_16;
    six.nSamples = 1U;
    six.wBitsPerSample = 16;
    six.dwSamplesPerSec = 48000;
    av_channel_layout_from_mask(&six.layout, AV_CH_LAYOUT_6POINT1_BACK);
    const std::array<std::int16_t, 7U> sixSamples{ 1, 2, 3, 4, 5, 6, 7 };
    CHECK(SUCCEEDED(six.bBuffer->SetSize(sizeof(sixSamples))));
    std::memcpy(six.bBuffer->Ptr(), sixSamples.data(), sizeof(sixSamples));
    CHECK_EQ(LavUnitAudioAccess::PostProcess(audio, &six), S_OK);
    CHECK_EQ(six.layout.nb_channels, 8);
    CHECK_EQ(six.layout.u.mask, static_cast<std::uint64_t>(AV_CH_LAYOUT_7POINT1));
}

namespace
{
std::vector<BYTE> make_mpeg_audio_frame(const BYTE header1, const BYTE header2, const BYTE header3, const int size)
{
    std::vector<BYTE> frame(static_cast<std::size_t>(size), 0);
    frame[0U] = 0xFF;
    frame[1U] = header1;
    frame[2U] = header2;
    frame[3U] = header3;
    return frame;
}

std::vector<BYTE> make_aac_silent_adts()
{
    BitWriter adts;
    adts.write(0xFFF, 12);
    adts.write(0, 1);
    adts.write(0, 2);
    adts.write(1, 1);
    adts.write(1, 2);
    adts.write(3, 4);
    adts.write(0, 1);
    adts.write(2, 3);
    adts.write(0, 1);
    adts.write(0, 1);
    adts.write(0, 1);
    adts.write(0, 1);
    adts.write(13, 13);
    adts.write(0x7FF, 11);
    adts.write(0, 2);
    adts.pad();

    BitWriter payload;
    payload.write(1, 3);
    payload.write(0, 4);
    payload.write(1, 1);
    payload.write(0, 1);
    payload.write(0, 2);
    payload.write(0, 1);
    payload.write(0, 6);
    payload.write(0, 1);
    payload.write(0, 2);
    for (int ch{ 0 }; ch < 2; ++ch)
    {
        payload.write(100, 8);
        payload.write(0, 1);
        payload.write(0, 1);
        payload.write(0, 1);
    }
    payload.write(7, 3);
    payload.pad();

    std::vector<BYTE> frame{ adts.bytes() };
    frame.insert(frame.end(), payload.bytes().begin(), payload.bytes().end());
    return frame;
}

void decode_compressed(CLAVAudio &audio, const std::vector<BYTE> &frame, const int repeats)
{
    for (int i{ 0 }; i < repeats; ++i)
    {
        std::vector<BYTE> buf{ padded(frame) };
        int consumed{ 0 };
        HRESULT hrDeliver{ S_OK };
        CHECK(SUCCEEDED(LavUnitAudioAccess::Decode(audio, buf.data(), static_cast<int>(frame.size()), consumed,
                                                   &hrDeliver)));
        if (LavUnitAudioAccess::OutputQueue(audio).nSamples > 0U)
        {
            break;
        }
    }
    if (LavUnitAudioAccess::OutputQueue(audio).nSamples == 0U)
    {
        int consumed{ 0 };
        HRESULT hrDeliver{ S_OK };
        LavUnitAudioAccess::Decode(audio, nullptr, 0, consumed, &hrDeliver);
    }
    CHECK(LavUnitAudioAccess::OutputQueue(audio).nSamples > 0U);
}

CMediaType mpeg_audio_type(const GUID &subtype, const WORD tag, const int sampleRate)
{
    CMediaType mt;
    mt.majortype = MEDIATYPE_Audio;
    mt.subtype = subtype;
    mt.formattype = FORMAT_WaveFormatEx;
    WAVEFORMATEX wfex{};
    wfex.wFormatTag = tag;
    wfex.nChannels = 2;
    wfex.nSamplesPerSec = static_cast<DWORD>(sampleRate);
    wfex.wBitsPerSample = 16;
    wfex.nBlockAlign = 1;
    wfex.nAvgBytesPerSec = static_cast<DWORD>(sampleRate * 2);
    mt.SetFormat(reinterpret_cast<BYTE *>(&wfex), sizeof(wfex));
    return mt;
}
}

LAV_TEST(audiopost, compressed_decode)
{
    {
        HRESULT phr{ S_OK };
        CLAVAudio audio(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        const CMediaType mt{ mpeg_audio_type(MEDIASUBTYPE_MPEG2_AUDIO, WAVE_FORMAT_MPEG, 48000) };
        CHECK_EQ(LavUnitAudioAccess::SetMediaType(audio, &mt), S_OK);
        decode_compressed(audio, make_mpeg_audio_frame(0xFD, 0x84, 0x00, 384), 4);
    }
    {
        HRESULT phr{ S_OK };
        CLAVAudio audio(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        const CMediaType mt{ mpeg_audio_type(MEDIASUBTYPE_MP3, WAVE_FORMAT_MPEGLAYER3, 44100) };
        CHECK_EQ(LavUnitAudioAccess::SetMediaType(audio, &mt), S_OK);
        decode_compressed(audio, make_mpeg_audio_frame(0xFB, 0x90, 0x00, 417), 4);
    }
    {
        HRESULT phr{ S_OK };
        CLAVAudio audio(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        const CMediaType mt{ mpeg_audio_type(MEDIASUBTYPE_MPEG_ADTS_AAC, WAVE_FORMAT_AAC, 48000) };
        CHECK_EQ(LavUnitAudioAccess::SetMediaType(audio, &mt), S_OK);
        decode_compressed(audio, make_aac_silent_adts(), 4);
    }
}

namespace
{
CMediaType audio_wave_type(const GUID &subtype)
{
    CMediaType mt;
    mt.majortype = MEDIATYPE_Audio;
    mt.subtype = subtype;
    mt.formattype = FORMAT_WaveFormatEx;
    WAVEFORMATEX wfex{};
    wfex.wFormatTag = WAVE_FORMAT_PCM;
    wfex.nChannels = 2;
    wfex.nSamplesPerSec = 48000;
    wfex.wBitsPerSample = 16;
    wfex.nBlockAlign = 4;
    wfex.nAvgBytesPerSec = 192000;
    mt.SetFormat(reinterpret_cast<BYTE *>(&wfex), sizeof(wfex));
    return mt;
}

std::vector<BYTE> make_realaudio_v4()
{
    std::vector<BYTE> extra(80U, 0);
    extra[0U] = '.';
    extra[1U] = 'r';
    extra[2U] = 'a';
    extra[3U] = 0xFD;
    extra[4U] = 0;
    extra[5U] = 4;
    extra[22U] = 0;
    extra[23U] = 1;
    extra[24U] = 0;
    extra[25U] = 0;
    extra[26U] = 0;
    extra[27U] = 93;
    extra[40U] = 0;
    extra[41U] = 5;
    extra[42U] = 0;
    extra[43U] = 93;
    extra[44U] = 0;
    extra[45U] = 93;
    extra[56U] = 4;
    extra[57U] = 'g';
    extra[58U] = 'e';
    extra[59U] = 'n';
    extra[60U] = 'r';
    extra[61U] = 0;
    extra[65U] = 0;
    extra[66U] = 0;
    extra[67U] = 0;
    extra[68U] = 16;
    extra.resize(85U, 0);
    extra[69U] = 0x01;
    extra[70U] = 0x00;
    extra[71U] = 0x00;
    extra[72U] = 0x02;
    extra[73U] = 0x02;
    extra[74U] = 0x00;
    extra[75U] = 0x00;
    extra[76U] = 0x14;
    return extra;
}
}

LAV_TEST(audiopost, input_headers_and_silence)
{
    HRESULT phr{ S_OK };
    CLAVAudio audio(nullptr, &phr);
    CHECK(SUCCEEDED(phr));
    CHECK_EQ(audio.SetRuntimeConfig(TRUE), S_OK);

    const CMediaType aac{ audio_wave_type(MEDIASUBTYPE_AAC) };
    CHECK_EQ(audio.CheckInputType(&aac), S_OK);
    const CMediaType pcm{ audio_wave_type(MEDIASUBTYPE_PCM) };
    CHECK_EQ(audio.CheckInputType(&pcm), VFW_E_TYPE_NOT_ACCEPTED);
    LavUnitAudioAccess::SetAllowRawSpdif(audio, TRUE);
    CHECK_EQ(audio.CheckInputType(&pcm), S_OK);
    CMediaType video{ pcm };
    video.majortype = MEDIATYPE_Video;
    CHECK_EQ(audio.CheckInputType(&video), VFW_E_TYPE_NOT_ACCEPTED);

    CMediaType packAudio{ audio_wave_type(MEDIASUBTYPE_MPEG2_AUDIO) };
    packAudio.majortype = MEDIATYPE_MPEG2_PACK;
    CHECK_EQ(audio.CheckInputType(&packAudio), S_OK);
    CMediaType pesAudio{ audio_wave_type(MEDIASUBTYPE_MPEG2_AUDIO) };
    pesAudio.majortype = MEDIATYPE_MPEG2_PES;
    CHECK_EQ(audio.CheckInputType(&pesAudio), S_OK);
    CMediaType encAc3{ audio_wave_type(MEDIASUBTYPE_DOLBY_AC3) };
    encAc3.majortype = MEDIATYPE_DVD_ENCRYPTED_PACK;
    CHECK_EQ(audio.CheckInputType(&encAc3), S_OK);
    CMediaType packDts{ audio_wave_type(MEDIASUBTYPE_DTS) };
    packDts.majortype = MEDIATYPE_MPEG2_PACK;
    CHECK_EQ(audio.CheckInputType(&packDts), S_OK);
    CMediaType pesLpcm{ audio_wave_type(MEDIASUBTYPE_DVD_LPCM_AUDIO) };
    pesLpcm.majortype = MEDIATYPE_MPEG2_PES;
    CHECK_EQ(audio.CheckInputType(&pesLpcm), S_OK);

    WAVEFORMATEX_HDMV_LPCM bd;
    bd.nSamplesPerSec = 48000;
    bd.wBitsPerSample = 16;
    bd.channel_conf = 3;
    bd.cbSize = 1;
    BYTE bdHeader[4U]{};
    LavUnitAudioAccess::CreateBDLPCMHeader(audio, bdHeader, &bd);
    CHECK_EQ(bdHeader[2U], 0x31);
    CHECK_EQ(bdHeader[3U], 0x40);

    WAVEFORMATEX dvd{};
    dvd.nSamplesPerSec = 48000;
    dvd.wBitsPerSample = 16;
    dvd.nChannels = 2;
    BYTE dvdHeader[3U]{};
    LavUnitAudioAccess::CreateDVDLPCMHeader(audio, dvdHeader, &dvd);
    CHECK_EQ(dvdHeader[1U], 1);

    const CMediaType sowt{ audio_wave_type(MEDIASUBTYPE_PCM_SOWT) };
    CHECK_EQ(LavUnitAudioAccess::SetMediaType(audio, &sowt), S_OK);
    CHECK_EQ(LavUnitAudioAccess::ParseRealAudioHeader(audio, nullptr, 0U), VFW_E_UNSUPPORTED_AUDIO);
    const BYTE shortRa[4U]{ '.', 'r', 'a', 0xFD };
    CHECK_EQ(LavUnitAudioAccess::ParseRealAudioHeader(audio, shortRa, sizeof(shortRa)), VFW_E_UNSUPPORTED_AUDIO);
    std::vector<BYTE> raV3{ make_realaudio_v4() };
    raV3[5U] = 3;
    CHECK_EQ(LavUnitAudioAccess::ParseRealAudioHeader(audio, raV3.data(), raV3.size()), VFW_E_UNSUPPORTED_AUDIO);
    const std::vector<BYTE> raV4{ make_realaudio_v4() };
    CHECK_EQ(LavUnitAudioAccess::ParseRealAudioHeader(audio, raV4.data(), raV4.size()), S_OK);
    CHECK_EQ(LavUnitAudioAccess::RaFlavor(audio), 1);
    CHECK_EQ(LavUnitAudioAccess::RaCodedFrameSize(audio), 93);
    CHECK_EQ(LavUnitAudioAccess::RaDeintId(audio), 0x67656E72U);

    LavUnitAudioAccess::SetCodecId(audio, AV_CODEC_ID_DTS);
    LavUnitAudioAccess::BitstreamParser(audio).m_dwSamples = 512;
    LavUnitAudioAccess::BitstreamParser(audio).m_dwSampleRate = 48000;
    CHECK_EQ(LavUnitAudioAccess::EmitSilentBitstreamPeriod(audio), S_OK);
    GrowableArray<BYTE> &dts{ LavUnitAudioAccess::BitstreamOutput(audio) };
    CHECK_EQ(dts.GetCount(), 2048U);
    CHECK_EQ(dts.Ptr()[0U], 0x72);
    CHECK_EQ(dts.Ptr()[1U], 0xF8);

    LavUnitAudioAccess::SetCodecId(audio, AV_CODEC_ID_TRUEHD);
    LavUnitAudioAccess::BitstreamParser(audio).m_dwSampleRate = 0;
    LavUnitAudioAccess::BitstreamParser(audio).m_dwSamples = 0;
    CHECK_EQ(LavUnitAudioAccess::EmitSilentBitstreamPeriod(audio), S_OK);
    GrowableArray<BYTE> &thd{ LavUnitAudioAccess::BitstreamOutput(audio) };
    CHECK_EQ(thd.GetCount(), 61440U);
    CHECK_EQ(thd.Ptr()[0U], 0xF8);
    CHECK_EQ(thd.Ptr()[1U], 0x72);

    LavUnitAudioAccess::SetCodecId(audio, AV_CODEC_ID_PCM_S16LE);
    CHECK_EQ(LavUnitAudioAccess::EmitSilentBitstreamPeriod(audio), S_FALSE);
}

LAV_TEST(audiopost, layout_flags)
{
    HRESULT phr{ S_OK };
    CLAVAudio audio(nullptr, &phr);
    CHECK(SUCCEEDED(phr));
    CHECK_EQ(audio.SetRuntimeConfig(TRUE), S_OK);
    CHECK_EQ(audio.SetSampleFormat(SampleFormat_16, TRUE), S_OK);

    BufferDetails five{};
    five.sfFormat = SampleFormat_16;
    five.nSamples = 1U;
    five.wBitsPerSample = 16;
    five.dwSamplesPerSec = 48000;
    av_channel_layout_from_mask(&five.layout, AV_CH_LAYOUT_5POINT1);
    const std::int16_t samples[6U]{ 1, 2, 3, 4, 5, 6 };
    CHECK(SUCCEEDED(five.bBuffer->SetSize(sizeof(samples))));
    std::memcpy(five.bBuffer->Ptr(), samples, sizeof(samples));
    LavUnitAudioAccess::SetOutput51Legacy(audio, TRUE);
    CHECK_EQ(LavUnitAudioAccess::PostProcess(audio, &five), S_OK);
    CHECK_EQ(five.layout.u.mask, static_cast<std::uint64_t>(AV_CH_LAYOUT_5POINT1_BACK));

    CHECK_EQ(audio.SetSuppressFormatChanges(TRUE), S_OK);
    BufferDetails stereoHold;
    stereoHold.sfFormat = SampleFormat_16;
    stereoHold.nSamples = 1U;
    stereoHold.wBitsPerSample = 16;
    stereoHold.dwSamplesPerSec = 48000;
    av_channel_layout_default(&stereoHold.layout, 2);
    const std::int16_t stereoSamples[2U]{ 10, -10 };
    CHECK(SUCCEEDED(stereoHold.bBuffer->SetSize(sizeof(stereoSamples))));
    std::memcpy(stereoHold.bBuffer->Ptr(), stereoSamples, sizeof(stereoSamples));
    CHECK_EQ(LavUnitAudioAccess::PostProcess(audio, &stereoHold), S_OK);
    CHECK_EQ(stereoHold.layout.nb_channels, 2);

    BufferDetails monoDrop;
    monoDrop.sfFormat = SampleFormat_16;
    monoDrop.nSamples = 1U;
    monoDrop.wBitsPerSample = 16;
    monoDrop.dwSamplesPerSec = 48000;
    av_channel_layout_default(&monoDrop.layout, 1);
    const std::int16_t monoSample{ 20 };
    CHECK(SUCCEEDED(monoDrop.bBuffer->SetSize(sizeof(monoSample))));
    std::memcpy(monoDrop.bBuffer->Ptr(), &monoSample, sizeof(monoSample));
    CHECK_EQ(LavUnitAudioAccess::PostProcess(audio, &monoDrop), S_OK);
    CHECK_EQ(monoDrop.layout.nb_channels, 2);

    CHECK_EQ(audio.SetSuppressFormatChanges(FALSE), S_OK);
    CHECK_EQ(audio.SetMixingEnabled(TRUE), S_OK);
    CHECK_EQ(audio.SetMixingLayout(static_cast<DWORD>(AV_CH_LAYOUT_5POINT1)), S_OK);
    CHECK_EQ(audio.SetMixingFlags(LAV_MIXING_FLAG_UNTOUCHED_STEREO | LAV_MIXING_FLAG_CLIP_PROTECTION), S_OK);
    BufferDetails untouched;
    untouched.sfFormat = SampleFormat_16;
    untouched.nSamples = 1U;
    untouched.wBitsPerSample = 16;
    untouched.dwSamplesPerSec = 48000;
    av_channel_layout_default(&untouched.layout, 2);
    CHECK(SUCCEEDED(untouched.bBuffer->SetSize(sizeof(stereoSamples))));
    std::memcpy(untouched.bBuffer->Ptr(), stereoSamples, sizeof(stereoSamples));
    CHECK_EQ(LavUnitAudioAccess::PostProcess(audio, &untouched), S_OK);
    CHECK_EQ(untouched.layout.nb_channels, 2);
}

namespace
{
CMediaType compressed_wave_type(const GUID &subtype, const WORD tag, const int sampleRate, const BYTE *extra,
                                const std::size_t extraSize)
{
    CMediaType mt;
    mt.majortype = MEDIATYPE_Audio;
    mt.subtype = subtype;
    mt.formattype = FORMAT_WaveFormatEx;
    std::vector<BYTE> format(sizeof(WAVEFORMATEX) + extraSize, 0);
    WAVEFORMATEX *wfex{ reinterpret_cast<WAVEFORMATEX *>(format.data()) };
    wfex->wFormatTag = tag;
    wfex->nChannels = 2;
    wfex->nSamplesPerSec = static_cast<DWORD>(sampleRate);
    wfex->wBitsPerSample = 16;
    wfex->nBlockAlign = 1;
    wfex->nAvgBytesPerSec = static_cast<DWORD>(sampleRate * 2);
    wfex->cbSize = static_cast<WORD>(extraSize);
    if ((extra != nullptr) && (extraSize > 0U))
    {
        std::memcpy(format.data() + sizeof(WAVEFORMATEX), extra, extraSize);
    }
    mt.SetFormat(format.data(), static_cast<ULONG>(format.size()));
    return mt;
}

std::vector<BYTE> make_realaudio_v5()
{
    std::vector<BYTE> extra{ make_realaudio_v4() };
    extra[5U] = 5;
    extra.resize(96U, 0);
    extra[62U] = 'g';
    extra[63U] = 'e';
    extra[64U] = 'n';
    extra[65U] = 'r';
    return extra;
}

std::vector<BYTE> make_alac_extra()
{
    return { 0x00, 0x00, 0x00, 0x24, 'a',  'l',  'a',  'c',  0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x04,
             0x00, 0x18, 0x28, 0x0A, 0x0E, 0x02, 0x00, 0xFF, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
             0x00, 0x00, 0xAC, 0x44 };
}

std::vector<BYTE> make_alac_silent_frame()
{
    BitWriter frame;
    frame.write(1, 3);
    frame.write(0, 4);
    frame.write(0, 12);
    frame.write(0, 1);
    frame.write(0, 2);
    frame.write(1, 1);
    for (int i{ 0 }; i < 8; ++i)
    {
        frame.write(0, 24);
    }
    frame.write(7, 3);
    frame.pad();
    return frame.bytes();
}
}

LAV_TEST(audiopost, remaining_decode_and_mix)
{
    {
        HRESULT phr{ S_OK };
        CLAVAudio audio(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        CHECK_EQ(audio.SetRuntimeConfig(TRUE), S_OK);
        const CMediaType mt{ compressed_wave_type(MEDIASUBTYPE_DOLBY_AC3, WAVE_FORMAT_UNKNOWN, 48000, nullptr, 0U) };
        CHECK_EQ(LavUnitAudioAccess::SetMediaType(audio, &mt), S_OK);
        decode_compressed(audio, std::vector<BYTE>(kAc3Frame.begin(), kAc3Frame.end()), 4);
        CHECK_EQ(audio.SetDRC(TRUE, 100), S_OK);
        decode_compressed(audio, std::vector<BYTE>(kAc3Frame.begin(), kAc3Frame.end()), 2);
    }
    {
        HRESULT phr{ S_OK };
        CLAVAudio audio(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        const CMediaType mt{ compressed_wave_type(MEDIASUBTYPE_DOLBY_DDPLUS, WAVE_FORMAT_UNKNOWN, 48000, nullptr, 0U) };
        CHECK_EQ(LavUnitAudioAccess::SetMediaType(audio, &mt), S_OK);
        decode_compressed(audio, std::vector<BYTE>(kEac3Frame.begin(), kEac3Frame.end()), 4);
    }
    {
        HRESULT phr{ S_OK };
        CLAVAudio audio(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        const CMediaType mt{ compressed_wave_type(MEDIASUBTYPE_DTS, WAVE_FORMAT_UNKNOWN, 48000, nullptr, 0U) };
        CHECK_EQ(LavUnitAudioAccess::SetMediaType(audio, &mt), S_OK);
        decode_compressed(audio, std::vector<BYTE>(kDtsCoreFrame.begin(), kDtsCoreFrame.end()), 2);
    }
    {
        HRESULT phr{ S_OK };
        CLAVAudio audio(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        const CMediaType mt{
            compressed_wave_type(MEDIASUBTYPE_OPUS, WAVE_FORMAT_UNKNOWN, 48000, kOpusHead.data(), kOpusHead.size()) };
        CHECK_EQ(LavUnitAudioAccess::SetMediaType(audio, &mt), S_OK);
        decode_compressed(audio, std::vector<BYTE>(kOpusPacket.begin(), kOpusPacket.end()), 4);
    }
    {
        HRESULT phr{ S_OK };
        CLAVAudio audio(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        CMediaType mt;
        mt.majortype = MEDIATYPE_Audio;
        mt.subtype = MEDIASUBTYPE_Vorbis2;
        mt.formattype = FORMAT_VorbisFormat2;
        VORBISFORMAT2 vf2{};
        vf2.Channels = 2;
        vf2.SamplesPerSec = 44100;
        vf2.BitsPerSample = 16;
        vf2.HeaderSize[0U] = 30;
        vf2.HeaderSize[1U] = 61;
        vf2.HeaderSize[2U] = 3247;
        std::vector<BYTE> format(sizeof(VORBISFORMAT2) + kVorbisExtra.size() - 3U, 0);
        std::memcpy(format.data(), &vf2, sizeof(vf2));
        std::memcpy(format.data() + sizeof(VORBISFORMAT2), kVorbisExtra.data() + 3U, kVorbisExtra.size() - 3U);
        mt.SetFormat(format.data(), static_cast<ULONG>(format.size()));
        CHECK_EQ(LavUnitAudioAccess::SetMediaType(audio, &mt), S_OK);
        decode_compressed(audio, std::vector<BYTE>(kVorbisPacket.begin(), kVorbisPacket.end()), 8);
    }
    {
        HRESULT phr{ S_OK };
        CLAVAudio audio(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        const CMediaType mt{ compressed_wave_type(MEDIASUBTYPE_DOLBY_TRUEHD, WAVE_FORMAT_UNKNOWN, 48000, nullptr, 0U) };
        CHECK_EQ(LavUnitAudioAccess::SetMediaType(audio, &mt), S_OK);
        decode_compressed(audio, std::vector<BYTE>(kTrueHdFrames.begin(), kTrueHdFrames.end()), 2);
    }

    HRESULT phr{ S_OK };
    CLAVAudio audio(nullptr, &phr);
    CHECK(SUCCEEDED(phr));
    CHECK_EQ(audio.SetRuntimeConfig(TRUE), S_OK);
    CHECK_EQ(audio.SetSampleFormat(SampleFormat_16, TRUE), S_OK);
    CHECK_EQ(audio.SetMixingEnabled(TRUE), S_OK);
    CHECK_EQ(audio.SetMixingLayout(static_cast<DWORD>(AV_CH_LAYOUT_STEREO)), S_OK);
    CHECK_EQ(audio.SetMixingFlags(0), S_OK);
    CHECK_EQ(audio.SetMixingLevels(10000, 7071, 7071), S_OK);
    CHECK_EQ(audio.SetMixingMode(MatrixEncoding_None), S_OK);

    BufferDetails five{};
    five.sfFormat = SampleFormat_FP32;
    five.nSamples = 1U;
    five.wBitsPerSample = 32;
    five.dwSamplesPerSec = 48000;
    av_channel_layout_from_mask(&five.layout, AV_CH_LAYOUT_5POINT1);
    const float loud[6U]{ 0.1f, 0.1f, 1.0f, 0.0f, 0.0f, 0.0f };
    CHECK(SUCCEEDED(five.bBuffer->SetSize(sizeof(loud))));
    std::memcpy(five.bBuffer->Ptr(), loud, sizeof(loud));
    CHECK_EQ(LavUnitAudioAccess::PostProcess(audio, &five), S_OK);
    CHECK_EQ(five.layout.nb_channels, 2);
    const float leftHigh{ *reinterpret_cast<const float *>(five.bBuffer->Ptr()) };

    CHECK_EQ(audio.SetMixingLevels(0, 7071, 7071), S_OK);
    BufferDetails fiveLow{};
    fiveLow.sfFormat = SampleFormat_FP32;
    fiveLow.nSamples = 1U;
    fiveLow.wBitsPerSample = 32;
    fiveLow.dwSamplesPerSec = 48000;
    av_channel_layout_from_mask(&fiveLow.layout, AV_CH_LAYOUT_5POINT1);
    CHECK(SUCCEEDED(fiveLow.bBuffer->SetSize(sizeof(loud))));
    std::memcpy(fiveLow.bBuffer->Ptr(), loud, sizeof(loud));
    CHECK_EQ(LavUnitAudioAccess::PostProcess(audio, &fiveLow), S_OK);
    const float leftLow{ *reinterpret_cast<const float *>(fiveLow.bBuffer->Ptr()) };
    CHECK(leftHigh != leftLow);

    CHECK_EQ(audio.SetMixingFlags(LAV_MIXING_FLAG_NORMALIZE_MATRIX | LAV_MIXING_FLAG_CLIP_PROTECTION), S_OK);
    CHECK_EQ(audio.SetMixingMode(MatrixEncoding_Dolby), S_OK);
    BufferDetails fiveNorm{};
    fiveNorm.sfFormat = SampleFormat_FP32;
    fiveNorm.nSamples = 1U;
    fiveNorm.wBitsPerSample = 32;
    fiveNorm.dwSamplesPerSec = 48000;
    av_channel_layout_from_mask(&fiveNorm.layout, AV_CH_LAYOUT_5POINT1);
    const float clip[6U]{ 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f };
    CHECK(SUCCEEDED(fiveNorm.bBuffer->SetSize(sizeof(clip))));
    std::memcpy(fiveNorm.bBuffer->Ptr(), clip, sizeof(clip));
    CHECK_EQ(LavUnitAudioAccess::PostProcess(audio, &fiveNorm), S_OK);
    CHECK_EQ(fiveNorm.layout.nb_channels, 2);

    CHECK_EQ(audio.SetMixingMode(MatrixEncoding_DPLII), S_OK);
    BufferDetails fiveDplii{};
    fiveDplii.sfFormat = SampleFormat_FP32;
    fiveDplii.nSamples = 1U;
    fiveDplii.wBitsPerSample = 32;
    fiveDplii.dwSamplesPerSec = 48000;
    av_channel_layout_from_mask(&fiveDplii.layout, AV_CH_LAYOUT_5POINT1);
    const float surround[6U]{ 0.0f, 0.0f, 0.0f, 0.0f, 0.8f, -0.4f };
    CHECK(SUCCEEDED(fiveDplii.bBuffer->SetSize(sizeof(surround))));
    std::memcpy(fiveDplii.bBuffer->Ptr(), surround, sizeof(surround));
    CHECK_EQ(LavUnitAudioAccess::PostProcess(audio, &fiveDplii), S_OK);
    CHECK_EQ(fiveDplii.layout.nb_channels, 2);
    CHECK_EQ(audio.SetMixingMode(MatrixEncoding_None), S_OK);
    BufferDetails fiveNone{};
    fiveNone.sfFormat = SampleFormat_FP32;
    fiveNone.nSamples = 1U;
    fiveNone.wBitsPerSample = 32;
    fiveNone.dwSamplesPerSec = 48000;
    av_channel_layout_from_mask(&fiveNone.layout, AV_CH_LAYOUT_5POINT1);
    CHECK(SUCCEEDED(fiveNone.bBuffer->SetSize(sizeof(surround))));
    std::memcpy(fiveNone.bBuffer->Ptr(), surround, sizeof(surround));
    CHECK_EQ(LavUnitAudioAccess::PostProcess(audio, &fiveNone), S_OK);
    CHECK_EQ(fiveNone.layout.nb_channels, 2);
    CHECK(*reinterpret_cast<const float *>(fiveDplii.bBuffer->Ptr()) !=
          *reinterpret_cast<const float *>(fiveNone.bBuffer->Ptr()));

    CHECK_EQ(audio.SetSampleFormat(SampleFormat_16, FALSE), S_OK);
    CHECK_EQ(audio.SetSampleFormat(SampleFormat_24, TRUE), S_OK);
    CHECK_EQ(LavUnitAudioAccess::BestAvailable(audio, SampleFormat_16), SampleFormat_24);
    BufferDetails conv;
    conv.sfFormat = SampleFormat_16;
    conv.nSamples = 2U;
    conv.wBitsPerSample = 16;
    conv.dwSamplesPerSec = 48000;
    av_channel_layout_default(&conv.layout, 2);
    const std::int16_t samples[]{ 1200, -800, 400, -200 };
    CHECK(SUCCEEDED(conv.bBuffer->SetSize(sizeof(samples))));
    std::memcpy(conv.bBuffer->Ptr(), samples, sizeof(samples));
    CHECK_EQ(LavUnitAudioAccess::PostProcess(audio, &conv), S_OK);
    CHECK(conv.sfFormat != SampleFormat_16);

    CHECK_EQ(audio.SetSampleFormat(SampleFormat_16, TRUE), S_OK);
    BufferDetails trunc;
    trunc.sfFormat = SampleFormat_32;
    trunc.nSamples = 1U;
    trunc.wBitsPerSample = 16;
    trunc.dwSamplesPerSec = 48000;
    av_channel_layout_default(&trunc.layout, 2);
    const BYTE s32[8U]{ 0x34, 0x12, 0x00, 0x00, 0x78, 0x56, 0x00, 0x00 };
    CHECK(SUCCEEDED(trunc.bBuffer->SetSize(sizeof(s32))));
    std::memcpy(trunc.bBuffer->Ptr(), s32, sizeof(s32));
    CHECK_EQ(LavUnitAudioAccess::Truncate32Buffer(audio, &trunc), S_OK);
    CHECK_EQ(trunc.sfFormat, SampleFormat_16);
    CHECK_EQ(trunc.bBuffer->GetCount(), 4U);

    CHECK_EQ(audio.EnableVolumeStats(), S_OK);
    BufferDetails vol;
    vol.sfFormat = SampleFormat_16;
    vol.nSamples = 2U;
    vol.wBitsPerSample = 16;
    vol.dwSamplesPerSec = 48000;
    av_channel_layout_default(&vol.layout, 2);
    const std::int16_t volSamples[]{ 8000, -8000, 8000, -8000 };
    CHECK(SUCCEEDED(vol.bBuffer->SetSize(sizeof(volSamples))));
    std::memcpy(vol.bBuffer->Ptr(), volSamples, sizeof(volSamples));
    CHECK_EQ(LavUnitAudioAccess::PostProcess(audio, &vol), S_OK);
    CHECK(LavUnitAudioAccess::VolumeAverage(audio, 0U) > -40.0f);
    CHECK_EQ(audio.DisableVolumeStats(), S_OK);

    const CMediaType sowt{ audio_wave_type(MEDIASUBTYPE_PCM_SOWT) };
    CHECK_EQ(LavUnitAudioAccess::SetMediaType(audio, &sowt), S_OK);
    const std::vector<BYTE> raV5{ make_realaudio_v5() };
    CHECK_EQ(LavUnitAudioAccess::ParseRealAudioHeader(audio, raV5.data(), raV5.size()), S_OK);
    CHECK_EQ(LavUnitAudioAccess::RaDeintId(audio), 0x67656E72U);

    LavUnitAudioAccess::SetCodecId(audio, AV_CODEC_ID_DTS);
    LavUnitAudioAccess::SetDtsHdMode(audio);
    LavUnitAudioAccess::BitstreamParser(audio).m_dwSamples = 512;
    LavUnitAudioAccess::BitstreamParser(audio).m_dwSampleRate = 48000;
    CHECK_EQ(LavUnitAudioAccess::EmitSilentBitstreamPeriod(audio), S_OK);
    CHECK(LavUnitAudioAccess::BitstreamOutput(audio).GetCount() > 2048U);

    LavUnitAudioAccess::SetCodecId(audio, AV_CODEC_ID_AC3);
    CHECK_EQ(LavUnitAudioAccess::BitstreamFallbackToPCM(audio), S_OK);
    CHECK(LavUnitAudioAccess::BitstreamOverride(audio, Bitstream_AC3));

    BufferDetails wide{};
    wide.sfFormat = SampleFormat_16;
    wide.nSamples = 1U;
    wide.wBitsPerSample = 16;
    wide.dwSamplesPerSec = 48000;
    av_channel_layout_from_mask(&wide.layout, LAV_CH_LAYOUT_5POINT1_WIDE);
    const std::array<std::int16_t, 6U> wideSamples{ 1, 2, 3, 4, 5, 6 };
    CHECK(SUCCEEDED(wide.bBuffer->SetSize(sizeof(wideSamples))));
    std::memcpy(wide.bBuffer->Ptr(), wideSamples.data(), sizeof(wideSamples));
    CHECK_EQ(LavUnitAudioAccess::CheckChannelLayoutConformity(audio, &wide.layout), S_OK);

    BufferDetails backCenter{};
    backCenter.sfFormat = SampleFormat_16;
    backCenter.nSamples = 1U;
    backCenter.wBitsPerSample = 16;
    backCenter.dwSamplesPerSec = 48000;
    av_channel_layout_from_mask(&backCenter.layout, LAV_CH_LAYOUT_5POINT1_BC);
    CHECK_EQ(LavUnitAudioAccess::CheckChannelLayoutConformity(audio, &backCenter.layout), S_OK);

    BufferDetails sixWide{};
    sixWide.sfFormat = SampleFormat_16;
    sixWide.nSamples = 1U;
    sixWide.wBitsPerSample = 16;
    sixWide.dwSamplesPerSec = 48000;
    av_channel_layout_from_mask(&sixWide.layout, LAV_CH_LAYOUT_5POINT1_WIDE | AV_CH_BACK_CENTER);
    CHECK_EQ(LavUnitAudioAccess::CheckChannelLayoutConformity(audio, &sixWide.layout), S_OK);
}

LAV_TEST(audiopost, leftover_layouts_decode_and_process)
{
    CHECK(find_codec_override(AV_CODEC_ID_MP1) != nullptr);
    CHECK(find_codec_override(AV_CODEC_ID_MP2) != nullptr);
    CHECK(find_codec_override(AV_CODEC_ID_AMR_NB) != nullptr);
    CHECK_EQ(get_channel_from_flag(static_cast<DWORD>(AV_CH_LAYOUT_5POINT1), SPEAKER_LOW_FREQUENCY), 3);

    HRESULT phr{ S_OK };
    CLAVAudio audio(nullptr, &phr);
    CHECK(SUCCEEDED(phr));
    CHECK_EQ(audio.SetRuntimeConfig(TRUE), S_OK);

    CHECK_EQ(audio.GetFormatConfiguration(Codec_AC3), TRUE);
    CHECK_EQ(audio.SetFormatConfiguration(Codec_AC3, FALSE), S_OK);
    CHECK_EQ(audio.GetFormatConfiguration(Codec_AC3), FALSE);
    const CMediaType ac3{ compressed_wave_type(MEDIASUBTYPE_DOLBY_AC3, WAVE_FORMAT_UNKNOWN, 48000, nullptr, 0U) };
    CHECK(FAILED(LavUnitAudioAccess::SetMediaType(audio, &ac3)));
    CHECK_EQ(audio.SetFormatConfiguration(Codec_AC3, TRUE), S_OK);

    CHECK_EQ(audio.GetOutputStandardLayout(), TRUE);
    CHECK_EQ(audio.SetOutputStandardLayout(TRUE), S_OK);
    CHECK_EQ(audio.GetExpand61(), FALSE);
    CHECK_EQ(audio.SetExpand61(TRUE), S_OK);
    CHECK_EQ(audio.GetExpand61(), TRUE);
    CHECK_EQ(LavUnitAudioAccess::IsSampleFormatSupported(audio, SampleFormat_16), FALSE);
    BOOL drcOn{ FALSE };
    int drcLevel{ 0 };
    CHECK_EQ(audio.SetDRC(TRUE, 50), S_OK);
    CHECK_EQ(audio.GetDRC(&drcOn, &drcLevel), S_OK);
    CHECK_EQ(drcOn, TRUE);
    CHECK_EQ(drcLevel, 50);
    CHECK_EQ(audio.SetMixingEnabled(TRUE), S_OK);
    CHECK_EQ(audio.GetMixingEnabled(), TRUE);
    CHECK_EQ(audio.SetMixingLayout(AV_CH_LAYOUT_STEREO), S_OK);
    CHECK_EQ(audio.GetMixingLayout(), static_cast<DWORD>(AV_CH_LAYOUT_STEREO));
    CHECK_EQ(audio.SetMixingMode(MatrixEncoding_Dolby), S_OK);
    CHECK_EQ(audio.GetMixingMode(), MatrixEncoding_Dolby);
    CHECK_EQ(audio.SetMixingLevels(50, 50, 50), S_OK);
    DWORD center{ 0U };
    DWORD surround{ 0U };
    DWORD lfe{ 0U };
    CHECK_EQ(audio.GetMixingLevels(&center, &surround, &lfe), S_OK);
    CHECK_EQ(center, 50U);
    CHECK_EQ(audio.SetExpandMono(TRUE), S_OK);
    CHECK_EQ(audio.GetExpandMono(), TRUE);
    CHECK_EQ(audio.SetAllowRawSPDIFInput(TRUE), S_OK);
    CHECK_EQ(audio.GetAllowRawSPDIFInput(), TRUE);
    CHECK_EQ(audio.SetSampleFormat(SampleFormat_16, FALSE), S_OK);
    CHECK_EQ(audio.GetSampleFormat(SampleFormat_16), FALSE);
    CHECK_EQ(audio.SetSampleFormat(SampleFormat_16, TRUE), S_OK);
    CHECK_EQ(audio.SetAudioDelay(TRUE, 12), S_OK);
    BOOL delayOn{ FALSE };
    int delayMs{ 0 };
    CHECK_EQ(audio.GetAudioDelay(&delayOn, &delayMs), S_OK);
    CHECK_EQ(delayOn, TRUE);
    CHECK_EQ(delayMs, 12);
    CHECK_EQ(audio.SetBitstreamingFallback(TRUE), S_OK);
    CHECK_EQ(audio.GetBitstreamingFallback(), TRUE);
    CHECK_EQ(audio.SetAutoAVSync(FALSE), S_OK);
    CHECK_EQ(audio.GetAutoAVSync(), FALSE);
    CHECK_EQ(audio.SetDTSHDFraming(TRUE), S_OK);
    CHECK_EQ(audio.GetDTSHDFraming(), TRUE);
    CHECK_EQ(audio.SetSampleConvertDithering(TRUE), S_FALSE);
    CHECK_EQ(audio.GetSampleConvertDithering(), TRUE);
    CHECK_EQ(audio.SetSuppressFormatChanges(TRUE), S_OK);
    CHECK_EQ(audio.GetSuppressFormatChanges(), TRUE);
    CHECK_EQ(audio.SetOutput51LegacyLayout(TRUE), S_FALSE);
    CHECK_EQ(audio.GetOutput51LegacyLayout(), TRUE);
    CHECK_EQ(audio.SetMixingEnabled(FALSE), S_OK);
    CHECK_EQ(audio.SetAllowRawSPDIFInput(FALSE), S_OK);

    AVChannelLayout five0{};
    av_channel_layout_from_mask(&five0, AV_CH_LAYOUT_5POINT0);
    CHECK_EQ(LavUnitAudioAccess::CheckChannelLayoutConformity(audio, &five0), S_OK);
    AVChannelLayout twoone{};
    av_channel_layout_from_mask(&twoone, AV_CH_LAYOUT_2POINT1);
    CHECK_EQ(LavUnitAudioAccess::CheckChannelLayoutConformity(audio, &twoone), S_OK);
    AVChannelLayout three0{};
    av_channel_layout_from_mask(&three0, AV_CH_LAYOUT_SURROUND);
    CHECK_EQ(LavUnitAudioAccess::CheckChannelLayoutConformity(audio, &three0), S_OK);
    AVChannelLayout eight{};
    av_channel_layout_from_mask(&eight, AV_CH_LAYOUT_7POINT1);
    CHECK_EQ(LavUnitAudioAccess::CheckChannelLayoutConformity(audio, &eight), S_FALSE);
    AVChannelLayout sixoneBack{};
    av_channel_layout_from_mask(&sixoneBack, AV_CH_LAYOUT_6POINT1_BACK);
    CHECK_EQ(LavUnitAudioAccess::CheckChannelLayoutConformity(audio, &sixoneBack), S_FALSE);

    auto fill16 = [](BufferDetails &buf, const std::uint64_t mask, const int channels) {
        buf.sfFormat = SampleFormat_16;
        buf.nSamples = 1U;
        buf.wBitsPerSample = 16;
        buf.dwSamplesPerSec = 48000;
        av_channel_layout_from_mask(&buf.layout, mask);
        std::vector<std::int16_t> samples(static_cast<std::size_t>(channels), 8);
        CHECK(SUCCEEDED(buf.bBuffer->SetSize(static_cast<DWORD>(samples.size() * sizeof(std::int16_t)))));
        std::memcpy(buf.bBuffer->Ptr(), samples.data(), samples.size() * sizeof(std::int16_t));
    };

    BufferDetails five0Buf{};
    fill16(five0Buf, AV_CH_LAYOUT_5POINT0, 5);
    CHECK_EQ(LavUnitAudioAccess::PostProcess(audio, &five0Buf), S_OK);
    BufferDetails twooneBuf{};
    fill16(twooneBuf, AV_CH_LAYOUT_2POINT1, 3);
    CHECK_EQ(LavUnitAudioAccess::PostProcess(audio, &twooneBuf), S_OK);
    BufferDetails three0Buf{};
    fill16(three0Buf, AV_CH_LAYOUT_SURROUND, 3);
    CHECK_EQ(LavUnitAudioAccess::PostProcess(audio, &three0Buf), S_OK);

    BufferDetails wideBuf{};
    fill16(wideBuf, LAV_CH_LAYOUT_5POINT1_WIDE, 6);
    CHECK_EQ(LavUnitAudioAccess::PostProcess(audio, &wideBuf), S_OK);
    CHECK_EQ(wideBuf.layout.u.mask, static_cast<std::uint64_t>(AV_CH_LAYOUT_5POINT1_BACK));

    BufferDetails bcBuf{};
    fill16(bcBuf, LAV_CH_LAYOUT_5POINT1_BC, 6);
    CHECK_EQ(LavUnitAudioAccess::PostProcess(audio, &bcBuf), S_OK);

    BufferDetails sixBuf{};
    fill16(sixBuf, AV_CH_LAYOUT_6POINT1, 7);
    CHECK_EQ(LavUnitAudioAccess::PostProcess(audio, &sixBuf), S_OK);
    CHECK_EQ(sixBuf.layout.nb_channels, 8);

    CHECK_EQ(audio.SetExpand61(FALSE), S_OK);

    CMediaType ffmpegMt;
    ffmpegMt.majortype = MEDIATYPE_Audio;
    ffmpegMt.subtype = MEDIASUBTYPE_FFMPEG_AUDIO;
    ffmpegMt.formattype = FORMAT_WaveFormatExFFMPEG;
    WAVEFORMATEXFFMPEG wfexff{};
    wfexff.wfex.wFormatTag = WAVE_FORMAT_PCM;
    wfexff.wfex.nChannels = 2;
    wfexff.wfex.nSamplesPerSec = 48000;
    wfexff.wfex.wBitsPerSample = 16;
    wfexff.wfex.nBlockAlign = 4;
    wfexff.wfex.nAvgBytesPerSec = 192000;
    wfexff.nCodecId = AV_CODEC_ID_PCM_S16LE;
    ffmpegMt.SetFormat(reinterpret_cast<BYTE *>(&wfexff), sizeof(wfexff));
    CHECK_EQ(LavUnitAudioAccess::SetMediaType(audio, &ffmpegMt), S_OK);

    CMediaType outPcm{ audio_wave_type(MEDIASUBTYPE_PCM) };
    CMediaType outAc3{ compressed_wave_type(MEDIASUBTYPE_DOLBY_AC3, WAVE_FORMAT_UNKNOWN, 48000, nullptr, 0U) };
    CHECK(FAILED(LavUnitAudioAccess::CheckTransform(audio, &ac3, &outAc3)));
    CMediaType mismatch{ audio_wave_type(MEDIASUBTYPE_PCM) };
    WAVEFORMATEX *outWfex{ reinterpret_cast<WAVEFORMATEX *>(mismatch.Format()) };
    outWfex->nSamplesPerSec = 44100;
    CHECK(FAILED(LavUnitAudioAccess::CheckTransform(audio, &ffmpegMt, &mismatch)));
    CHECK_EQ(LavUnitAudioAccess::CheckTransform(audio, &ffmpegMt, &outPcm), S_OK);

    {
        CLAVAudio dtsAudio(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        CHECK_EQ(dtsAudio.SetRuntimeConfig(TRUE), S_OK);
        CHECK_EQ(dtsAudio.SetAllowRawSPDIFInput(TRUE), S_OK);
        const CMediaType pcm{ audio_wave_type(MEDIASUBTYPE_PCM) };
        CHECK_EQ(LavUnitAudioAccess::SetMediaType(dtsAudio, &pcm), S_OK);
        CHECK_EQ(LavUnitAudioAccess::FindDTSInPCM(dtsAudio), TRUE);
        GrowableArray<BYTE> &buf{ LavUnitAudioAccess::Buffer(dtsAudio) };
        const BYTE shortPcm[8U]{ 1, 2, 3, 4, 5, 6, 7, 8 };
        CHECK(SUCCEEDED(buf.Append(shortPcm, 8)));
        CHECK_EQ(LavUnitAudioAccess::ProcessBuffer(dtsAudio, nullptr, FALSE), S_FALSE);
        buf.Clear();
        for (int i{ 0 }; i < 4; ++i)
        {
            CHECK(SUCCEEDED(buf.Append(kDtsCoreFrame.data(), static_cast<DWORD>(kDtsCoreFrame.size()))));
        }
        LavUnitAudioAccess::ProcessBuffer(dtsAudio, nullptr, FALSE);
        CHECK_EQ(LavUnitAudioAccess::FindDTSInPCM(dtsAudio), FALSE);
        CHECK_EQ(LavUnitAudioAccess::CodecId(dtsAudio), AV_CODEC_ID_DTS);
    }

    {
        CLAVAudio spdif(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        CHECK_EQ(spdif.SetRuntimeConfig(TRUE), S_OK);
        CHECK_EQ(spdif.SetAllowRawSPDIFInput(TRUE), S_OK);
        CMediaType spdifMt{ compressed_wave_type(MEDIASUBTYPE_DOLBY_AC3_SPDIF, WAVE_FORMAT_DOLBY_AC3_SPDIF, 48000, nullptr, 0U) };
        CHECK_EQ(LavUnitAudioAccess::SetMediaType(spdif, &spdifMt), S_OK);
        GrowableArray<BYTE> &buf{ LavUnitAudioAccess::Buffer(spdif) };
        const BYTE tiny[4U]{ 0, 0, 0, 0 };
        CHECK(SUCCEEDED(buf.Append(tiny, 4)));
        CHECK_EQ(LavUnitAudioAccess::ProcessBuffer(spdif, nullptr, FALSE), S_FALSE);
        buf.Clear();
        std::vector<BYTE> burst(8U + kAc3Frame.size(), 0);
        burst[0U] = 0x72;
        burst[1U] = 0xF8;
        burst[2U] = 0x1F;
        burst[3U] = 0x4E;
        const unsigned payloadBits{ static_cast<unsigned>(kAc3Frame.size() * 8U) };
        burst[6U] = static_cast<BYTE>(payloadBits & 0xFFU);
        burst[7U] = static_cast<BYTE>((payloadBits >> 8) & 0xFFU);
        std::memcpy(burst.data() + 8, kAc3Frame.data(), kAc3Frame.size());
        for (std::size_t i{ 8U }; (i + 1U) < burst.size(); i += 2U)
        {
            const BYTE tmp{ burst[i] };
            burst[i] = burst[i + 1U];
            burst[i + 1U] = tmp;
        }
        CHECK(SUCCEEDED(buf.Append(burst.data(), static_cast<DWORD>(burst.size()))));
        LavUnitAudioAccess::ProcessBuffer(spdif, nullptr, FALSE);
        CHECK_EQ(LavUnitAudioAccess::CodecId(spdif), AV_CODEC_ID_AC3);
    }

    {
        CLAVAudio eac3(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        const std::array<BYTE, 4U> zeros{};
        CHECK_EQ(LavUnitAudioAccess::BufferEAC3Frame(eac3, zeros.data(), 4), E_FAIL);
        CHECK_EQ(LavUnitAudioAccess::BufferEAC3Frame(eac3, kEac3Frame.data(), static_cast<int>(kEac3Frame.size())), S_OK);
    }

    {
        CLAVAudio thd(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        HRESULT hrDeliver{ S_OK };
        LavUnitAudioAccess::BitstreamTrueHD(thd, kTrueHdFrames.data(), static_cast<int>(kTrueHdFrames.size()), &hrDeliver);
        CHECK(LavUnitAudioAccess::BitstreamOutput(thd).GetCount() > 0U);
        const CMediaType ac3Bs{ LavUnitAudioAccess::CreateBitstreamMediaType(thd, AV_CODEC_ID_AC3, 48000) };
        CHECK(ac3Bs.majortype == MEDIATYPE_Audio);
        const CMediaType eac3Bs{ LavUnitAudioAccess::CreateBitstreamMediaType(thd, AV_CODEC_ID_EAC3, 48000) };
        CHECK(eac3Bs.majortype == MEDIATYPE_Audio);
        const CMediaType thdBs{ LavUnitAudioAccess::CreateBitstreamMediaType(thd, AV_CODEC_ID_TRUEHD, 48000) };
        CHECK(thdBs.majortype == MEDIATYPE_Audio);
        const CMediaType dtsBs{ LavUnitAudioAccess::CreateBitstreamMediaType(thd, AV_CODEC_ID_DTS, 48000) };
        CHECK(dtsBs.majortype == MEDIATYPE_Audio);
    }

    CBitstreamParser emptyDtsParser;
    const std::array<BYTE, 8U> emptyDts{};
    CHECK_EQ(emptyDtsParser.Parse(AV_CODEC_ID_DTS, const_cast<BYTE *>(emptyDts.data()), 0), S_OK);
    CHECK_EQ(emptyDtsParser.Parse(AV_CODEC_ID_DTS, const_cast<BYTE *>(emptyDts.data()),
                                  static_cast<DWORD>(emptyDts.size())),
             S_OK);
    CBitstreamParser coreless;
    std::vector<BYTE> corePad(kDtsCoreFrame.begin(), kDtsCoreFrame.end());
    corePad.resize(kDtsCoreFrame.size() + kPad, 0);
    CHECK_EQ(coreless.Parse(AV_CODEC_ID_DTS, corePad.data(), static_cast<DWORD>(kDtsCoreFrame.size())), S_OK);
    CHECK_EQ(coreless.m_bDTSHD, FALSE);

    av_channel_layout_uninit(&five0);
    av_channel_layout_uninit(&twoone);
    av_channel_layout_uninit(&three0);
    av_channel_layout_uninit(&eight);
    av_channel_layout_uninit(&sixoneBack);
}

LAV_TEST(audiopost, remaining_bitstream_layout_and_codecs)
{
    HRESULT phr{ S_OK };
    CLAVAudio audio(nullptr, &phr);
    CHECK(SUCCEEDED(phr));
    CHECK_EQ(audio.SetRuntimeConfig(TRUE), S_OK);

    auto wave = [](const CMediaType &mt) {
        return reinterpret_cast<const WAVEFORMATEX *>(mt.Format());
    };

    const CMediaType ac3lo{ LavUnitAudioAccess::CreateBitstreamMediaType(audio, AV_CODEC_ID_AC3, 48000) };
    CHECK_EQ(wave(ac3lo)->wFormatTag, static_cast<WORD>(WAVE_FORMAT_DOLBY_AC3_SPDIF));
    CHECK_EQ(wave(ac3lo)->nSamplesPerSec, 48000U);
    const CMediaType ac3hi{ LavUnitAudioAccess::CreateBitstreamMediaType(audio, AV_CODEC_ID_AC3, 96000) };
    CHECK_EQ(wave(ac3hi)->nSamplesPerSec, 48000U);

    const CMediaType eac3{ LavUnitAudioAccess::CreateBitstreamMediaType(audio, AV_CODEC_ID_EAC3, 48000) };
    CHECK_EQ(wave(eac3)->wFormatTag, static_cast<WORD>(WAVE_FORMAT_EXTENSIBLE));
    CHECK_EQ(wave(eac3)->nSamplesPerSec, 192000U);
    CHECK_EQ(wave(eac3)->nChannels, 2);

    const CMediaType thd48{ LavUnitAudioAccess::CreateBitstreamMediaType(audio, AV_CODEC_ID_TRUEHD, 48000) };
    CHECK_EQ(wave(thd48)->nSamplesPerSec, 192000U);
    CHECK_EQ(wave(thd48)->nChannels, 8);
    const CMediaType thd44{ LavUnitAudioAccess::CreateBitstreamMediaType(audio, AV_CODEC_ID_TRUEHD, 44100) };
    CHECK_EQ(wave(thd44)->nSamplesPerSec, 176400U);
    CHECK_EQ(wave(thd44)->nChannels, 8);

    const CMediaType dtsCore{ LavUnitAudioAccess::CreateBitstreamMediaType(audio, AV_CODEC_ID_DTS, 48000) };
    CHECK_EQ(wave(dtsCore)->wFormatTag, static_cast<WORD>(WAVE_FORMAT_DOLBY_AC3_SPDIF));
    CHECK_EQ(wave(dtsCore)->nSamplesPerSec, 48000U);

    CHECK_EQ(audio.SetBitstreamConfig(Bitstream_DTSHD, TRUE), S_OK);
    LavUnitAudioAccess::SetDtsHdMode(audio);
    const CMediaType dtsHd48{ LavUnitAudioAccess::CreateBitstreamMediaType(audio, AV_CODEC_ID_DTS, 48000) };
    CHECK_EQ(wave(dtsHd48)->wFormatTag, static_cast<WORD>(WAVE_FORMAT_EXTENSIBLE));
    CHECK_EQ(wave(dtsHd48)->nSamplesPerSec, 192000U);
    CHECK_EQ(wave(dtsHd48)->nChannels, 8);
    const CMediaType dtsHd44{ LavUnitAudioAccess::CreateBitstreamMediaType(audio, AV_CODEC_ID_DTS, 44100) };
    CHECK_EQ(wave(dtsHd44)->nSamplesPerSec, 176400U);

    std::array<BYTE, 768U> eac3one{ kEac3Frame };
    eac3one[4U] = static_cast<BYTE>((kEac3Frame[4U] & 0xCFU) | 0x10U);
    CLAVAudio eac3audio(nullptr, &phr);
    CHECK(SUCCEEDED(phr));
    CHECK_EQ(LavUnitAudioAccess::BufferEAC3Frame(eac3audio, eac3one.data(), static_cast<int>(eac3one.size())), S_OK);
    CHECK_EQ(LavUnitAudioAccess::BitstreamOutput(eac3audio).GetCount(), 0U);
    CHECK_EQ(LavUnitAudioAccess::BufferEAC3Frame(eac3audio, eac3one.data(), static_cast<int>(eac3one.size())), S_OK);
    CHECK_EQ(LavUnitAudioAccess::BitstreamOutput(eac3audio).GetCount(), 0U);
    CHECK_EQ(LavUnitAudioAccess::BufferEAC3Frame(eac3audio, eac3one.data(), static_cast<int>(eac3one.size())), S_OK);
    CHECK(LavUnitAudioAccess::BitstreamOutput(eac3audio).GetCount() >= 8U);
    CHECK_EQ(LavUnitAudioAccess::BitstreamOutput(eac3audio).Ptr()[0U], 0x72);
    CHECK_EQ(LavUnitAudioAccess::BitstreamOutput(eac3audio).Ptr()[1U], 0xF8);

    std::array<BYTE, 768U> eac3two{ kEac3Frame };
    eac3two[4U] = static_cast<BYTE>((kEac3Frame[4U] & 0xCFU) | 0x20U);
    CLAVAudio eac3b(nullptr, &phr);
    CHECK(SUCCEEDED(phr));
    CHECK_EQ(LavUnitAudioAccess::BufferEAC3Frame(eac3b, eac3two.data(), static_cast<int>(eac3two.size())), S_OK);
    CHECK_EQ(LavUnitAudioAccess::BitstreamOutput(eac3b).GetCount(), 0U);
    CHECK_EQ(LavUnitAudioAccess::BufferEAC3Frame(eac3b, eac3two.data(), static_cast<int>(eac3two.size())), S_OK);
    CHECK(LavUnitAudioAccess::BitstreamOutput(eac3b).GetCount() >= 8U);

    CLAVAudio dts(nullptr, &phr);
    CHECK(SUCCEEDED(phr));
    LavUnitAudioAccess::SetCodecId(dts, AV_CODEC_ID_DTS);
    CBitstreamParser &dtsParser{ LavUnitAudioAccess::BitstreamParser(dts) };
    dtsParser.m_dwSampleRate = 48000U;
    dtsParser.m_dwSamples = 1024U;
    CHECK_EQ(LavUnitAudioAccess::EmitSilentBitstreamPeriod(dts), S_OK);
    CHECK_EQ(LavUnitAudioAccess::BitstreamOutput(dts).GetCount(), 4096U);
    dtsParser.m_dwSamples = 2048U;
    CHECK(SUCCEEDED(LavUnitAudioAccess::BitstreamOutput(dts).SetSize(0)));
    CHECK_EQ(LavUnitAudioAccess::EmitSilentBitstreamPeriod(dts), S_OK);
    CHECK_EQ(LavUnitAudioAccess::BitstreamOutput(dts).GetCount(), 8192U);

    CLAVAudio thd(nullptr, &phr);
    CHECK(SUCCEEDED(phr));
    HRESULT hrDeliver{ S_OK };
    std::array<BYTE, 64U> nonsync{};
    CHECK_EQ(LavUnitAudioAccess::BitstreamTrueHD(thd, nonsync.data(), static_cast<int>(nonsync.size()), &hrDeliver),
             S_FALSE);
    std::array<BYTE, 16U> shortSync{};
    shortSync[4U] = 0xF8;
    shortSync[5U] = 0x72;
    shortSync[6U] = 0x6F;
    shortSync[7U] = 0xBA;
    CHECK_EQ(LavUnitAudioAccess::BitstreamTrueHD(thd, shortSync.data(), static_cast<int>(shortSync.size()), &hrDeliver),
             E_FAIL);

    CHECK_EQ(audio.GetFormatConfiguration(Codec_WMA2), FALSE);
    CHECK_EQ(audio.GetFormatConfiguration(Codec_WMAPRO), FALSE);
    CHECK_EQ(audio.GetFormatConfiguration(Codec_WMALL), FALSE);
    const CMediaType wma{ compressed_wave_type(MEDIASUBTYPE_WMAUDIO2, WAVE_FORMAT_WMAUDIO2, 48000, nullptr, 0U) };
    CHECK(FAILED(LavUnitAudioAccess::SetMediaType(audio, &wma)));

    CMediaType ffmpegAac{ audio_wave_type(MEDIASUBTYPE_AAC) };
    ffmpegAac.formattype = FORMAT_WaveFormatExFFMPEG;
    CHECK_EQ(audio.CheckInputType(&ffmpegAac), S_OK);
    CMediaType vorbis;
    vorbis.majortype = MEDIATYPE_Audio;
    vorbis.subtype = MEDIASUBTYPE_Vorbis2;
    vorbis.formattype = FORMAT_VorbisFormat2;
    VORBISFORMAT2 vf2{};
    vf2.Channels = 2;
    vf2.SamplesPerSec = 44100;
    vorbis.SetFormat(reinterpret_cast<BYTE *>(&vf2), sizeof(vf2));
    CHECK_EQ(audio.CheckInputType(&vorbis), S_OK);
    const CMediaType flt{ audio_wave_type(MEDIASUBTYPE_IEEE_FLOAT) };
    CHECK_EQ(audio.CheckInputType(&flt), VFW_E_TYPE_NOT_ACCEPTED);
    LavUnitAudioAccess::SetAllowRawSpdif(audio, TRUE);
    CHECK_EQ(audio.CheckInputType(&flt), S_OK);
    const CMediaType spdif{ audio_wave_type(MEDIASUBTYPE_DOLBY_AC3_SPDIF) };
    CHECK_EQ(audio.CheckInputType(&spdif), S_OK);

    AVChannelLayout unpaired{};
    av_channel_layout_from_mask(&unpaired, AV_CH_LAYOUT_STEREO | AV_CH_BACK_LEFT);
    CHECK_EQ(LavUnitAudioAccess::CheckChannelLayoutConformity(audio, &unpaired), S_FALSE);
    AVChannelLayout top{};
    av_channel_layout_from_mask(&top, AV_CH_LAYOUT_STEREO | AV_CH_TOP_CENTER);
    CHECK_EQ(LavUnitAudioAccess::CheckChannelLayoutConformity(audio, &top), S_FALSE);
    AVChannelLayout fiveOne{};
    av_channel_layout_from_mask(&fiveOne, AV_CH_LAYOUT_5POINT1);
    CHECK_EQ(LavUnitAudioAccess::CheckChannelLayoutConformity(audio, &fiveOne), S_FALSE);
    av_channel_layout_uninit(&unpaired);
    av_channel_layout_uninit(&top);
    av_channel_layout_uninit(&fiveOne);

    CMediaType mt;
    mt.majortype = MEDIATYPE_Audio;
    mt.subtype = MEDIASUBTYPE_LATM_AAC;
    CHECK_EQ(LAVAudioFindCodecId(&mt), AV_CODEC_ID_AAC_LATM);
    mt.subtype = MEDIASUBTYPE_MP3;
    CHECK_EQ(LAVAudioFindCodecId(&mt), AV_CODEC_ID_MP3);
    mt.subtype = MEDIASUBTYPE_OPUS;
    CHECK_EQ(LAVAudioFindCodecId(&mt), AV_CODEC_ID_OPUS);
    mt.subtype = MEDIASUBTYPE_BD_LPCM_AUDIO;
    CHECK_EQ(LAVAudioFindCodecId(&mt), AV_CODEC_ID_PCM_BLURAY);
    mt.subtype = MEDIASUBTYPE_ALAW;
    CHECK_EQ(LAVAudioFindCodecId(&mt), AV_CODEC_ID_PCM_ALAW);
    mt.subtype = MEDIASUBTYPE_MULAW;
    CHECK_EQ(LAVAudioFindCodecId(&mt), AV_CODEC_ID_PCM_MULAW);
    mt.subtype = MEDIASUBTYPE_WMAUDIO2;
    CHECK_EQ(LAVAudioFindCodecId(&mt), AV_CODEC_ID_WMAV2);
    mt.subtype = MEDIASUBTYPE_PCM_IN24;
    CHECK_EQ(LAVAudioFindCodecId(&mt), AV_CODEC_ID_PCM_S24BE);
    mt.subtype = MEDIASUBTYPE_PCM_IN32;
    CHECK_EQ(LAVAudioFindCodecId(&mt), AV_CODEC_ID_PCM_S32BE);
    mt.subtype = MEDIASUBTYPE_PCM_FL32;
    CHECK_EQ(LAVAudioFindCodecId(&mt), AV_CODEC_ID_PCM_F32BE);
    mt.subtype = MEDIASUBTYPE_MLP;
    CHECK_EQ(LAVAudioFindCodecId(&mt), AV_CODEC_ID_MLP);
    mt.subtype = MEDIASUBTYPE_TAK;
    CHECK_EQ(LAVAudioFindCodecId(&mt), AV_CODEC_ID_TAK);
    mt.subtype = MEDIASUBTYPE_FLAC_FRAMED;
    CHECK_EQ(LAVAudioFindCodecId(&mt), AV_CODEC_ID_FLAC);
    mt.subtype = MEDIASUBTYPE_MPEG_LOAS;
    CHECK_EQ(LAVAudioFindCodecId(&mt), AV_CODEC_ID_AAC_LATM);
    mt.subtype = MEDIASUBTYPE_DVD_LPCM_AUDIO;
    CHECK_EQ(LAVAudioFindCodecId(&mt), AV_CODEC_ID_PCM_DVD);
    mt.subtype = MEDIASUBTYPE_WMAUDIO_LOSSLESS;
    CHECK_EQ(LAVAudioFindCodecId(&mt), AV_CODEC_ID_WMALOSSLESS);
    mt.subtype = MEDIASUBTYPE_AES3;
    CHECK_EQ(LAVAudioFindCodecId(&mt), AV_CODEC_ID_S302M);
    mt.subtype = MEDIASUBTYPE_PCM_FL64;
    CHECK_EQ(LAVAudioFindCodecId(&mt), AV_CODEC_ID_PCM_F64BE);
    mt.subtype = MEDIASUBTYPE_PCM_FL64_le;
    CHECK_EQ(LAVAudioFindCodecId(&mt), AV_CODEC_ID_PCM_F64LE);
    mt.subtype = MEDIASUBTYPE_ALS;
    CHECK_EQ(LAVAudioFindCodecId(&mt), AV_CODEC_ID_MP4ALS);
    mt.subtype = MEDIASUBTYPE_28_8;
    CHECK_EQ(LAVAudioFindCodecId(&mt), AV_CODEC_ID_RA_288);
    mt.subtype = MEDIASUBTYPE_14_4;
    CHECK_EQ(LAVAudioFindCodecId(&mt), AV_CODEC_ID_RA_144);
    mt.subtype = MEDIASUBTYPE_RALF;
    CHECK_EQ(LAVAudioFindCodecId(&mt), AV_CODEC_ID_RALF);
    mt.subtype = MEDIASUBTYPE_SAMR;
    CHECK_EQ(LAVAudioFindCodecId(&mt), AV_CODEC_ID_AMR_NB);
    mt.subtype = MEDIASUBTYPE_ATRAC3;
    CHECK_EQ(LAVAudioFindCodecId(&mt), AV_CODEC_ID_ATRAC3);
}

LAV_TEST(audiopost, leftover_pcm_spdif_dts_and_flush)
{
    HRESULT phr{ S_OK };
    CLAVAudio audio(nullptr, &phr);
    CHECK(SUCCEEDED(phr));
    CHECK_EQ(audio.SetRuntimeConfig(TRUE), S_OK);

    CHECK_EQ(audio.SetAllowRawSPDIFInput(TRUE), S_OK);
    const CMediaType pcm{ audio_wave_type(MEDIASUBTYPE_PCM) };
    CHECK_EQ(LavUnitAudioAccess::SetMediaType(audio, &pcm), S_OK);
    CHECK_EQ(LavUnitAudioAccess::CodecId(audio), AV_CODEC_ID_PCM_S16LE);

    CHECK_EQ(audio.SetFormatConfiguration(Codec_PCM, FALSE), S_OK);
    CHECK_EQ(LavUnitAudioAccess::SetMediaType(audio, &pcm), VFW_E_UNSUPPORTED_AUDIO);
    CHECK_EQ(audio.SetFormatConfiguration(Codec_PCM, TRUE), S_OK);

    {
        CLAVAudio spdif(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        CHECK_EQ(spdif.SetRuntimeConfig(TRUE), S_OK);
        CHECK_EQ(spdif.SetAllowRawSPDIFInput(TRUE), S_OK);
        CMediaType spdifMt{ compressed_wave_type(MEDIASUBTYPE_DOLBY_AC3_SPDIF, WAVE_FORMAT_DOLBY_AC3_SPDIF, 48000, nullptr, 0U) };
        CHECK_EQ(LavUnitAudioAccess::SetMediaType(spdif, &spdifMt), S_OK);
        GrowableArray<BYTE> &buf{ LavUnitAudioAccess::Buffer(spdif) };
        BYTE truncated[16U]{};
        truncated[0U] = 0x72;
        truncated[1U] = 0xF8;
        truncated[2U] = 0x1F;
        truncated[3U] = 0x4E;
        truncated[6U] = 0x00;
        truncated[7U] = 0x20;
        CHECK(SUCCEEDED(buf.Append(truncated, 16)));
        CHECK_EQ(LavUnitAudioAccess::ProcessBuffer(spdif, nullptr, FALSE), S_FALSE);
        CHECK_EQ(buf.GetCount(), 0U);
    }

    {
        CLAVAudio eac3(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        CHECK_EQ(LavUnitAudioAccess::BufferEAC3Frame(eac3, kEac3Frame.data(), static_cast<int>(kEac3Frame.size())), S_OK);
        CHECK_EQ(LavUnitAudioAccess::BitstreamOutput(eac3).GetCount(), 24576U);
    }

    {
        CLAVAudio ac3(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        CHECK_EQ(ac3.SetRuntimeConfig(TRUE), S_OK);
        CHECK_EQ(ac3.SetBitstreamConfig(Bitstream_AC3, TRUE), S_OK);
        const CMediaType ac3Mt{ compressed_wave_type(MEDIASUBTYPE_DOLBY_AC3, WAVE_FORMAT_UNKNOWN, 48000, nullptr, 0U) };
        CHECK_EQ(LavUnitAudioAccess::SetMediaType(ac3, &ac3Mt), S_OK);
        CHECK(LavUnitAudioAccess::IsBitstreaming(ac3, AV_CODEC_ID_AC3));
        CHECK(LavUnitAudioAccess::HasBitstreamContext(ac3));
        LavUnitAudioAccess::ResetBitstreamGap(ac3);
        CHECK_EQ(LavUnitAudioAccess::PrimeRemaining(ac3), 12);
        CHECK_EQ(LavUnitAudioAccess::HoldDroppedDTSPeriod(ac3), S_FALSE);
    }

    {
        CLAVAudio dts(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        CHECK_EQ(dts.SetRuntimeConfig(TRUE), S_OK);
        const CMediaType dtsMt{ compressed_wave_type(MEDIASUBTYPE_DTS, WAVE_FORMAT_UNKNOWN, 48000, nullptr, 0U) };
        CHECK_EQ(LavUnitAudioAccess::SetMediaType(dts, &dtsMt), S_OK);
        CHECK_EQ(static_cast<int>(LavUnitAudioAccess::GetDTSHDBitstreamMode(dts)), 0);
    }

    {
        CLAVAudio flush(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        CHECK_EQ(flush.SetRuntimeConfig(TRUE), S_OK);
        GrowableArray<BYTE> &buf{ LavUnitAudioAccess::Buffer(flush) };
        const BYTE bytes[4U]{ 1, 2, 3, 4 };
        CHECK(SUCCEEDED(buf.Append(bytes, 4)));
        CHECK_EQ(LavUnitAudioAccess::PerformFlush(flush), S_OK);
        CHECK_EQ(buf.GetCount(), 0U);
    }

    CBitstreamParser ac3p;
    std::vector<BYTE> ac3buf{ padded(std::vector<BYTE>(kAc3Frame.begin(), kAc3Frame.end())) };
    CHECK_EQ(ac3p.Parse(AV_CODEC_ID_AC3, ac3buf.data(), 32U), S_OK);
    const DWORD goodRate{ ac3p.m_dwSampleRate };
    CHECK(goodRate > 0U);
    BYTE bad[8U]{};
    CHECK_EQ(ac3p.Parse(AV_CODEC_ID_AC3, bad, 8U), S_OK);
    CHECK_EQ(ac3p.m_dwSampleRate, goodRate);
    CBitstreamParser never;
    CHECK_EQ(never.Parse(AV_CODEC_ID_AC3, bad, 8U), E_FAIL);

    CHECK_EQ(get_channel_mask(7), static_cast<DWORD>(KSAUDIO_SPEAKER_7POINT0));

    {
        CLAVAudio qt(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        CHECK_EQ(qt.SetRuntimeConfig(TRUE), S_OK);
        CMediaType raw{ audio_wave_type(MEDIASUBTYPE_PCM_RAW) };
        WAVEFORMATEX *wfex{ reinterpret_cast<WAVEFORMATEX *>(raw.Format()) };
        wfex->wBitsPerSample = 8;
        wfex->nBlockAlign = 2;
        wfex->nAvgBytesPerSec = 96000;
        CHECK_EQ(LavUnitAudioAccess::SetMediaType(qt, &raw), S_OK);
        CHECK_EQ(LavUnitAudioAccess::CodecId(qt), AV_CODEC_ID_PCM_U8);
    }

    {
        CLAVAudio qt(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        CHECK_EQ(qt.SetRuntimeConfig(TRUE), S_OK);
        CMediaType raw{ audio_wave_type(MEDIASUBTYPE_PCM_RAW) };
        CHECK_EQ(LavUnitAudioAccess::SetMediaType(qt, &raw), S_OK);
        CHECK_EQ(LavUnitAudioAccess::CodecId(qt), AV_CODEC_ID_PCM_S16BE);
        const BYTE samples[8U]{ 0x12, 0x34, 0x56, 0x78, 0x9A, 0xBC, 0xDE, 0xF0 };
        int consumed{ 0 };
        HRESULT hrDeliver{ S_OK };
        CHECK(SUCCEEDED(LavUnitAudioAccess::Decode(qt, samples, 8, consumed, &hrDeliver)));
        CHECK(LavUnitAudioAccess::OutputQueue(qt).nSamples > 0U);
        CHECK(LavUnitAudioAccess::OutputQueue(qt).bBuffer != nullptr);
        if (LavUnitAudioAccess::OutputQueue(qt).bBuffer)
        {
            CHECK_EQ(reinterpret_cast<const std::int16_t *>(LavUnitAudioAccess::OutputQueue(qt).bBuffer->Ptr())[0U],
                     0x1234);
        }
    }

    {
        CLAVAudio mpeg(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        CHECK_EQ(mpeg.SetRuntimeConfig(TRUE), S_OK);
        const CMediaType mt{ mpeg_audio_type(MEDIASUBTYPE_MPEG1AudioPayload, WAVE_FORMAT_MPEG, 48000) };
        CHECK_EQ(LavUnitAudioAccess::SetMediaType(mpeg, &mt), S_OK);
    }

    const CMediaType fltOut{ LavUnitAudioAccess::CreateMediaType(audio, SampleFormat_FP32, 48000, 2, 3, 32) };
    CHECK(fltOut.subtype == MEDIASUBTYPE_IEEE_FLOAT);

    {
        CLAVAudio fallback(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        CHECK_EQ(fallback.SetRuntimeConfig(TRUE), S_OK);
        CHECK_EQ(fallback.SetBitstreamConfig(Bitstream_AC3, TRUE), S_OK);
        const CMediaType ac3Mt{ compressed_wave_type(MEDIASUBTYPE_DOLBY_AC3, WAVE_FORMAT_UNKNOWN, 48000, nullptr, 0U) };
        CHECK_EQ(LavUnitAudioAccess::SetMediaType(fallback, &ac3Mt), S_OK);
        CHECK(LavUnitAudioAccess::IsBitstreaming(fallback, AV_CODEC_ID_AC3));
        CHECK_EQ(LavUnitAudioAccess::BitstreamFallbackToPCM(fallback), S_OK);
        CHECK(!LavUnitAudioAccess::IsBitstreaming(fallback, AV_CODEC_ID_AC3));
    }
}

LAV_TEST(audiopost, remaining_dts_flac_and_silent)
{
    HRESULT phr{ S_OK };

    {
        CLAVAudio dtsAudio(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        CHECK_EQ(dtsAudio.SetRuntimeConfig(TRUE), S_OK);
        CHECK_EQ(dtsAudio.SetAllowRawSPDIFInput(TRUE), S_OK);
        const CMediaType pcm{ audio_wave_type(MEDIASUBTYPE_PCM) };
        CHECK_EQ(LavUnitAudioAccess::SetMediaType(dtsAudio, &pcm), S_OK);
        CHECK_EQ(LavUnitAudioAccess::FindDTSInPCM(dtsAudio), TRUE);
        GrowableArray<BYTE> &buf{ LavUnitAudioAccess::Buffer(dtsAudio) };
        const BYTE sync14[6U]{ 0x1F, 0xFF, 0xE8, 0x00, 0x07, 0xF0 };
        for (int i{ 0 }; i < 4; ++i)
        {
            CHECK(SUCCEEDED(buf.Append(sync14, 6)));
        }
        LavUnitAudioAccess::ProcessBuffer(dtsAudio, nullptr, FALSE);
        CHECK_EQ(LavUnitAudioAccess::FindDTSInPCM(dtsAudio), FALSE);
        CHECK_EQ(LavUnitAudioAccess::CodecId(dtsAudio), AV_CODEC_ID_DTS);
    }

    {
        CLAVAudio dtsAudio(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        CHECK_EQ(dtsAudio.SetRuntimeConfig(TRUE), S_OK);
        CHECK_EQ(dtsAudio.SetAllowRawSPDIFInput(TRUE), S_OK);
        const CMediaType pcm{ audio_wave_type(MEDIASUBTYPE_PCM) };
        CHECK_EQ(LavUnitAudioAccess::SetMediaType(dtsAudio, &pcm), S_OK);
        CHECK_EQ(LavUnitAudioAccess::FindDTSInPCM(dtsAudio), TRUE);
        GrowableArray<BYTE> &buf{ LavUnitAudioAccess::Buffer(dtsAudio) };
        const BYTE sync14le[6U]{ 0xFF, 0x1F, 0x00, 0xE8, 0xF0, 0x07 };
        for (int i{ 0 }; i < 4; ++i)
        {
            CHECK(SUCCEEDED(buf.Append(sync14le, 6)));
        }
        LavUnitAudioAccess::ProcessBuffer(dtsAudio, nullptr, FALSE);
        CHECK_EQ(LavUnitAudioAccess::FindDTSInPCM(dtsAudio), FALSE);
        CHECK_EQ(LavUnitAudioAccess::CodecId(dtsAudio), AV_CODEC_ID_DTS);
    }

    {
        std::vector<BYTE> extra{ make_flac_streaminfo() };
        extra[4U] = 0x00;
        const char comment[]{ "WAVEFORMATEXTENSIBLE_CHANNEL_MASK=0x30" };
        const std::uint32_t vendorLen{ 4U };
        const std::uint32_t commentLen{ static_cast<std::uint32_t>(sizeof(comment) - 1U) };
        const std::uint32_t blockSize{ 4U + vendorLen + 4U + 4U + commentLen };
        extra.push_back(static_cast<BYTE>(0x80U | 4U));
        extra.push_back(static_cast<BYTE>((blockSize >> 16) & 0xFFU));
        extra.push_back(static_cast<BYTE>((blockSize >> 8) & 0xFFU));
        extra.push_back(static_cast<BYTE>(blockSize & 0xFFU));
        extra.push_back(static_cast<BYTE>(vendorLen & 0xFFU));
        extra.push_back(static_cast<BYTE>((vendorLen >> 8) & 0xFFU));
        extra.push_back(0);
        extra.push_back(0);
        extra.push_back('l');
        extra.push_back('a');
        extra.push_back('v');
        extra.push_back('u');
        extra.push_back(1);
        extra.push_back(0);
        extra.push_back(0);
        extra.push_back(0);
        extra.push_back(static_cast<BYTE>(commentLen & 0xFFU));
        extra.push_back(static_cast<BYTE>((commentLen >> 8) & 0xFFU));
        extra.push_back(0);
        extra.push_back(0);
        extra.insert(extra.end(), comment, comment + commentLen);

        std::vector<BYTE> format(sizeof(WAVEFORMATEX) + extra.size(), 0);
        auto *wfex{ reinterpret_cast<WAVEFORMATEX *>(format.data()) };
        wfex->wFormatTag = WAVE_FORMAT_FLAC;
        wfex->nChannels = 2;
        wfex->nSamplesPerSec = 48000;
        wfex->wBitsPerSample = 16;
        wfex->nBlockAlign = 4;
        wfex->nAvgBytesPerSec = 192000;
        wfex->cbSize = static_cast<WORD>(extra.size());
        std::memcpy(format.data() + sizeof(WAVEFORMATEX), extra.data(), extra.size());
        CMediaType mt;
        mt.majortype = MEDIATYPE_Audio;
        mt.subtype = MEDIASUBTYPE_FLAC;
        mt.formattype = FORMAT_WaveFormatEx;
        mt.SetFormat(format.data(), static_cast<ULONG>(format.size()));
        CLAVAudio flac(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        CHECK_EQ(LavUnitAudioAccess::SetMediaType(flac, &mt), S_OK);
        const AVCodecContext *ctx{ LavUnitAudioAccess::CodecContext(flac) };
        CHECK(ctx != nullptr);
        if (ctx)
        {
            CHECK_EQ(ctx->ch_layout.nb_channels, 2);
            CHECK_EQ(ctx->ch_layout.u.mask, 0x30ULL);
        }
    }

    {
        CLAVAudio dts(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        CHECK_EQ(dts.SetRuntimeConfig(TRUE), S_OK);
        LavUnitAudioAccess::SetCodecId(dts, AV_CODEC_ID_DTS);
        LavUnitAudioAccess::BitstreamParser(dts).m_dwSamples = 512;
        LavUnitAudioAccess::BitstreamParser(dts).m_dwSampleRate = 48000;
        CHECK_EQ(LavUnitAudioAccess::EmitSilentBitstreamPeriod(dts), S_OK);
        CHECK_EQ(LavUnitAudioAccess::BitstreamOutput(dts).GetCount(), 2048U);
        const BYTE *iec{ LavUnitAudioAccess::BitstreamOutput(dts).Ptr() };
        CHECK_EQ(iec[0U], 0x72);
        CHECK_EQ(iec[1U], 0xF8);
        CHECK_EQ(iec[2U], 0x1F);
        CHECK_EQ(iec[3U], 0x4E);
        CHECK_EQ(iec[4U], 0x0B);
        CHECK_EQ(iec[6U], 0);
        CHECK_EQ(iec[7U], 0);
    }

    {
        CLAVAudio thd(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        CHECK_EQ(thd.SetRuntimeConfig(TRUE), S_OK);
        LavUnitAudioAccess::SetCodecId(thd, AV_CODEC_ID_TRUEHD);
        CHECK_EQ(LavUnitAudioAccess::EmitSilentBitstreamPeriod(thd), S_OK);
        CHECK_EQ(LavUnitAudioAccess::BitstreamOutput(thd).GetCount(), 61440U);
        const BYTE *mat{ LavUnitAudioAccess::BitstreamOutput(thd).Ptr() };
        CHECK_EQ(mat[0U], 0xF8);
        CHECK_EQ(mat[1U], 0x72);
        CHECK_EQ(mat[8U], 0x07);
        CHECK_EQ(mat[9U], 0x9E);
    }
}

LAV_TEST(audiopost, remaining_pcm_depth_and_dtshd_silence)
{
    HRESULT phr{ S_OK };
    {
        CLAVAudio audio(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        CHECK_EQ(audio.SetRuntimeConfig(TRUE), S_OK);
        CHECK_EQ(audio.SetAllowRawSPDIFInput(TRUE), S_OK);
        CMediaType pcm24{ audio_wave_type(MEDIASUBTYPE_PCM) };
        WAVEFORMATEX *wfex{ reinterpret_cast<WAVEFORMATEX *>(pcm24.Format()) };
        wfex->wBitsPerSample = 24;
        wfex->nBlockAlign = 6;
        wfex->nAvgBytesPerSec = 288000;
        CHECK_EQ(LavUnitAudioAccess::SetMediaType(audio, &pcm24), S_OK);
        CHECK_EQ(LavUnitAudioAccess::CodecId(audio), AV_CODEC_ID_PCM_S24LE);
        const BYTE samples24[12U]{ 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88, 0x99, 0xAA, 0xBB, 0xCC };
        int consumed{ 0 };
        HRESULT hrDeliver{ S_OK };
        CHECK(SUCCEEDED(LavUnitAudioAccess::Decode(audio, samples24, 12, consumed, &hrDeliver)));
        CHECK(consumed > 0);
        CHECK(LavUnitAudioAccess::OutputQueue(audio).nSamples > 0U);
        CHECK_EQ(LavUnitAudioAccess::OutputQueue(audio).sfFormat, SampleFormat_24);
        CHECK(LavUnitAudioAccess::OutputQueue(audio).bBuffer != nullptr);
        if (LavUnitAudioAccess::OutputQueue(audio).bBuffer)
        {
            const BYTE *out{ LavUnitAudioAccess::OutputQueue(audio).bBuffer->Ptr() };
            CHECK_EQ(out[0U], 0x11);
            CHECK_EQ(out[1U], 0x22);
            CHECK_EQ(out[2U], 0x33);
        }
    }
    {
        CLAVAudio audio(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        CHECK_EQ(audio.SetRuntimeConfig(TRUE), S_OK);
        CHECK_EQ(audio.SetAllowRawSPDIFInput(TRUE), S_OK);
        CMediaType flt{ audio_wave_type(MEDIASUBTYPE_IEEE_FLOAT) };
        WAVEFORMATEX *wfex{ reinterpret_cast<WAVEFORMATEX *>(flt.Format()) };
        wfex->wFormatTag = WAVE_FORMAT_IEEE_FLOAT;
        wfex->wBitsPerSample = 32;
        wfex->nBlockAlign = 8;
        wfex->nAvgBytesPerSec = 384000;
        CHECK_EQ(LavUnitAudioAccess::SetMediaType(audio, &flt), S_OK);
        CHECK_EQ(LavUnitAudioAccess::CodecId(audio), AV_CODEC_ID_PCM_F32LE);
        const float samples[4U]{ 0.25f, -0.25f, 0.5f, -0.5f };
        int consumed{ 0 };
        HRESULT hrDeliver{ S_OK };
        CHECK(SUCCEEDED(LavUnitAudioAccess::Decode(audio, reinterpret_cast<const BYTE *>(samples), 16, consumed,
                                                   &hrDeliver)));
        CHECK(consumed > 0);
        CHECK(LavUnitAudioAccess::OutputQueue(audio).nSamples > 0U);
    }
    {
        CLAVAudio dts(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        CHECK_EQ(dts.SetRuntimeConfig(TRUE), S_OK);
        LavUnitAudioAccess::SetCodecId(dts, AV_CODEC_ID_DTS);
        LavUnitAudioAccess::SetDtsHdMode(dts);
        LavUnitAudioAccess::BitstreamParser(dts).m_dwSamples = 512;
        LavUnitAudioAccess::BitstreamParser(dts).m_dwSampleRate = 48000;
        CHECK_EQ(LavUnitAudioAccess::EmitSilentBitstreamPeriod(dts), S_OK);
        CHECK(LavUnitAudioAccess::BitstreamOutput(dts).GetCount() > 2048U);
        const BYTE *iec{ LavUnitAudioAccess::BitstreamOutput(dts).Ptr() };
        CHECK_EQ(iec[0U], 0x72);
        CHECK_EQ(iec[1U], 0xF8);
        CHECK_EQ(iec[2U], 0x1F);
        CHECK_EQ(iec[3U], 0x4E);
        CHECK_EQ(iec[6U], 8);
        CHECK_EQ(iec[7U], 0);
    }

    {
        CLAVAudio audio(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        CHECK_EQ(audio.SetRuntimeConfig(TRUE), S_OK);
        CHECK_EQ(audio.SetAllowRawSPDIFInput(TRUE), S_OK);
        CMediaType pcm32{ audio_wave_type(MEDIASUBTYPE_PCM) };
        WAVEFORMATEX *wfex{ reinterpret_cast<WAVEFORMATEX *>(pcm32.Format()) };
        wfex->wBitsPerSample = 32;
        wfex->nBlockAlign = 8;
        wfex->nAvgBytesPerSec = 384000;
        CHECK_EQ(LavUnitAudioAccess::SetMediaType(audio, &pcm32), S_OK);
        CHECK_EQ(LavUnitAudioAccess::CodecId(audio), AV_CODEC_ID_PCM_S32LE);
        const BYTE samples32[16U]{ 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88, 0x99, 0xAA, 0xBB, 0xCC, 0xDD, 0xEE,
                                   0xFF, 0x00 };
        int consumed{ 0 };
        HRESULT hrDeliver{ S_OK };
        CHECK(SUCCEEDED(LavUnitAudioAccess::Decode(audio, samples32, 16, consumed, &hrDeliver)));
        CHECK(consumed > 0);
        CHECK(LavUnitAudioAccess::OutputQueue(audio).nSamples > 0U);
    }

    {
        CLAVAudio audio(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        CHECK_EQ(audio.SetRuntimeConfig(TRUE), S_OK);
        CMediaType fl64{ audio_wave_type(MEDIASUBTYPE_PCM_FL64_le) };
        WAVEFORMATEX *wfex{ reinterpret_cast<WAVEFORMATEX *>(fl64.Format()) };
        wfex->wFormatTag = WAVE_FORMAT_IEEE_FLOAT;
        wfex->wBitsPerSample = 64;
        wfex->nBlockAlign = 16;
        wfex->nAvgBytesPerSec = 768000;
        CHECK_EQ(LavUnitAudioAccess::SetMediaType(audio, &fl64), S_OK);
        CHECK_EQ(LavUnitAudioAccess::CodecId(audio), AV_CODEC_ID_PCM_F64LE);
        const double samples[4U]{ 0.25, -0.25, 0.5, -0.5 };
        int consumed{ 0 };
        HRESULT hrDeliver{ S_OK };
        CHECK(SUCCEEDED(LavUnitAudioAccess::Decode(audio, reinterpret_cast<const BYTE *>(samples), 32, consumed,
                                                   &hrDeliver)));
        CHECK(consumed > 0);
        CHECK_EQ(LavUnitAudioAccess::OutputQueue(audio).sfFormat, SampleFormat_FP32);
        CHECK(LavUnitAudioAccess::OutputQueue(audio).nSamples > 0U);
        CHECK(LavUnitAudioAccess::OutputQueue(audio).bBuffer != nullptr);
        if (LavUnitAudioAccess::OutputQueue(audio).bBuffer)
        {
            const float *out{ reinterpret_cast<const float *>(LavUnitAudioAccess::OutputQueue(audio).bBuffer->Ptr()) };
            CHECK(std::fabs(out[0U] - 0.25f) < 0.001f);
            CHECK(std::fabs(out[1U] + 0.25f) < 0.001f);
        }
    }

    {
        CLAVAudio audio(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        CHECK_EQ(audio.SetRuntimeConfig(TRUE), S_OK);
        CMediaType fl64be{ audio_wave_type(MEDIASUBTYPE_PCM_FL64) };
        WAVEFORMATEX *wfex{ reinterpret_cast<WAVEFORMATEX *>(fl64be.Format()) };
        wfex->wFormatTag = WAVE_FORMAT_IEEE_FLOAT;
        wfex->wBitsPerSample = 64;
        wfex->nBlockAlign = 16;
        wfex->nAvgBytesPerSec = 768000;
        CHECK_EQ(LavUnitAudioAccess::SetMediaType(audio, &fl64be), S_OK);
        CHECK_EQ(LavUnitAudioAccess::CodecId(audio), AV_CODEC_ID_PCM_F64BE);
        const BYTE samplesBe[32U]{ 0x3F, 0xD0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xBF, 0xD0, 0x00, 0x00, 0x00, 0x00,
                                   0x00, 0x00, 0x3F, 0xE0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xBF, 0xE0, 0x00, 0x00,
                                   0x00, 0x00, 0x00, 0x00 };
        int consumedBe{ 0 };
        HRESULT hrDeliverBe{ S_OK };
        CHECK(SUCCEEDED(LavUnitAudioAccess::Decode(audio, samplesBe, 32, consumedBe, &hrDeliverBe)));
        CHECK_EQ(LavUnitAudioAccess::OutputQueue(audio).sfFormat, SampleFormat_FP32);
        CHECK(LavUnitAudioAccess::OutputQueue(audio).nSamples > 0U);
        CHECK(LavUnitAudioAccess::OutputQueue(audio).bBuffer != nullptr);
        if (LavUnitAudioAccess::OutputQueue(audio).bBuffer)
        {
            const float *out{ reinterpret_cast<const float *>(LavUnitAudioAccess::OutputQueue(audio).bBuffer->Ptr()) };
            CHECK(std::fabs(out[0U] - 0.25f) < 0.001f);
        }
    }

    {
        CLAVAudio audio(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        CHECK_EQ(audio.SetRuntimeConfig(TRUE), S_OK);
        CMediaType dtshd{ compressed_wave_type(MEDIASUBTYPE_DTS_HD, WAVE_FORMAT_UNKNOWN, 48000, nullptr, 0U) };
        WAVEFORMATEX *wfex{ reinterpret_cast<WAVEFORMATEX *>(dtshd.Format()) };
        wfex->wBitsPerSample = 24;
        CHECK_EQ(LavUnitAudioAccess::SetMediaType(audio, &dtshd), S_OK);
        const AVCodecContext *ctx{ LavUnitAudioAccess::CodecContext(audio) };
        CHECK(ctx != nullptr);
        if (ctx)
        {
            CHECK_EQ(ctx->bits_per_raw_sample, 24);
            CHECK_EQ(ctx->sample_fmt, AV_SAMPLE_FMT_S32P);
        }
        wfex->wBitsPerSample = 16;
        CHECK_EQ(LavUnitAudioAccess::SetMediaType(audio, &dtshd), S_OK);
        ctx = LavUnitAudioAccess::CodecContext(audio);
        CHECK(ctx != nullptr);
        if (ctx)
        {
            CHECK_EQ(ctx->bits_per_raw_sample, 16);
            CHECK_EQ(ctx->sample_fmt, AV_SAMPLE_FMT_S16P);
        }
        wfex->wBitsPerSample = 0;
        CHECK_EQ(LavUnitAudioAccess::SetMediaType(audio, &dtshd), S_OK);
        ctx = LavUnitAudioAccess::CodecContext(audio);
        CHECK(ctx != nullptr);
        if (ctx)
        {
            CHECK_EQ(ctx->sample_fmt, AV_SAMPLE_FMT_FLTP);
        }
    }

    {
        CLAVAudio audio(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        CHECK_EQ(audio.SetRuntimeConfig(TRUE), S_OK);
        const std::vector<BYTE> raV4{ make_realaudio_v4() };
        CMediaType cook{ compressed_wave_type(MEDIASUBTYPE_COOK, WAVE_FORMAT_UNKNOWN, 48000, raV4.data(), raV4.size()) };
        if (LavUnitAudioAccess::SetMediaType(audio, &cook) == S_OK)
        {
            CHECK_EQ(LavUnitAudioAccess::ParseRealAudioHeader(audio, raV4.data(), raV4.size()), S_OK);
            const BYTE shortRa[16U]{};
            int consumed{ 0 };
            HRESULT hrDeliver{ S_OK };
                CHECK_EQ(LavUnitAudioAccess::Decode(audio, shortRa, 16, consumed, &hrDeliver), S_FALSE);
        }
        else
        {
            CHECK_EQ(LavUnitAudioAccess::ParseRealAudioHeader(audio, raV4.data(), raV4.size()), S_OK);
            const BYTE shortRa[16U]{};
            int consumed{ 0 };
            HRESULT hrDeliver{ S_OK };
            CHECK_EQ(LavUnitAudioAccess::Decode(audio, shortRa, 16, consumed, &hrDeliver), S_FALSE);
        }
    }

    {
        CLAVAudio mpeg(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        CHECK_EQ(mpeg.SetRuntimeConfig(TRUE), S_OK);
        const CMediaType mt{ mpeg_audio_type(MEDIASUBTYPE_MPEG1AudioPayload, WAVE_FORMAT_MPEG, 48000) };
        CHECK_EQ(LavUnitAudioAccess::SetMediaType(mpeg, &mt), S_OK);
        GrowableArray<BYTE> &buf{ LavUnitAudioAccess::Buffer(mpeg) };
        const BYTE junk[3U]{ 0x11, 0x22, 0x33 };
        CHECK(SUCCEEDED(buf.Append(junk, 3)));
        const std::vector<BYTE> frame{ make_mpeg_audio_frame(0xFD, 0x84, 0x00, 384) };
        CHECK(SUCCEEDED(buf.Append(frame.data(), static_cast<DWORD>(frame.size()))));
        CHECK(SUCCEEDED(buf.Append(frame.data(), static_cast<DWORD>(frame.size()))));
        CHECK(SUCCEEDED(LavUnitAudioAccess::ProcessBuffer(mpeg, nullptr, FALSE)));
        CHECK(buf.GetCount() < (3U + (2U * static_cast<DWORD>(frame.size()))));
    }

    {
        CLAVAudio mpeg(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        CHECK_EQ(mpeg.SetRuntimeConfig(TRUE), S_OK);
        const CMediaType mt{ mpeg_audio_type(MEDIASUBTYPE_MPEG1AudioPayload, WAVE_FORMAT_MPEG, 48000) };
        CHECK_EQ(LavUnitAudioAccess::SetMediaType(mpeg, &mt), S_OK);
        GrowableArray<BYTE> &buf{ LavUnitAudioAccess::Buffer(mpeg) };
        const std::vector<BYTE> frame{ make_mpeg_audio_frame(0xFD, 0x84, 0x00, 384) };
        CHECK(SUCCEEDED(buf.Append(frame.data(), static_cast<DWORD>(frame.size()))));
        CHECK_EQ(LavUnitAudioAccess::ProcessBuffer(mpeg, nullptr, FALSE), S_FALSE);
        CHECK_EQ(buf.GetCount(), static_cast<DWORD>(frame.size()));
    }

    {
        CLAVAudio audio(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        CHECK_EQ(audio.SetRuntimeConfig(TRUE), S_OK);
        CHECK_EQ(audio.SetSampleFormat(SampleFormat_16, TRUE), S_OK);
        CHECK_EQ(audio.SetSampleFormat(SampleFormat_24, FALSE), S_OK);
        CHECK_EQ(audio.SetSampleFormat(SampleFormat_32, FALSE), S_OK);
        CHECK_EQ(audio.SetSampleFormat(SampleFormat_FP32, FALSE), S_OK);
        BufferDetails conv{};
        conv.sfFormat = SampleFormat_FP32;
        conv.nSamples = 2U;
        conv.wBitsPerSample = 32;
        conv.dwSamplesPerSec = 48000;
        av_channel_layout_default(&conv.layout, 2);
        const float samples[4U]{ 0.12345f, -0.23456f, 0.34567f, -0.45678f };
        CHECK(SUCCEEDED(conv.bBuffer->SetSize(sizeof(samples))));
        std::memcpy(conv.bBuffer->Ptr(), samples, sizeof(samples));
        CHECK_EQ(audio.SetSampleConvertDithering(FALSE), S_FALSE);
        CHECK_EQ(LavUnitAudioAccess::PostProcess(audio, &conv), S_OK);
        CHECK_EQ(conv.sfFormat, SampleFormat_16);
        const std::int16_t undithered[2U]{ *reinterpret_cast<const std::int16_t *>(conv.bBuffer->Ptr()),
                                           *(reinterpret_cast<const std::int16_t *>(conv.bBuffer->Ptr()) + 1) };

        BufferDetails dithered{};
        dithered.sfFormat = SampleFormat_FP32;
        dithered.nSamples = 2U;
        dithered.wBitsPerSample = 32;
        dithered.dwSamplesPerSec = 48000;
        av_channel_layout_default(&dithered.layout, 2);
        CHECK(SUCCEEDED(dithered.bBuffer->SetSize(sizeof(samples))));
        std::memcpy(dithered.bBuffer->Ptr(), samples, sizeof(samples));
        CHECK_EQ(audio.SetSampleConvertDithering(TRUE), S_FALSE);
        CHECK_EQ(LavUnitAudioAccess::PostProcess(audio, &dithered), S_OK);
        CHECK_EQ(dithered.sfFormat, SampleFormat_16);
        CHECK((*reinterpret_cast<const std::int16_t *>(dithered.bBuffer->Ptr()) != undithered[0U]) ||
              (*(reinterpret_cast<const std::int16_t *>(dithered.bBuffer->Ptr()) + 1) != undithered[1U]) ||
              (undithered[0U] != 0));
        CHECK_EQ(audio.SetSampleConvertDithering(FALSE), S_FALSE);
        CHECK_EQ(audio.SetSampleFormat(SampleFormat_24, TRUE), S_OK);
        CHECK_EQ(audio.SetSampleFormat(SampleFormat_32, TRUE), S_OK);
        CHECK_EQ(audio.SetSampleFormat(SampleFormat_FP32, TRUE), S_OK);
    }

    {
        CLAVAudio audio(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        CHECK_EQ(audio.SetRuntimeConfig(TRUE), S_OK);
        CHECK_EQ(audio.SetSampleFormat(SampleFormat_16, TRUE), S_OK);
        LavUnitAudioAccess::SetOutput51Legacy(audio, FALSE);
        BufferDetails back{};
        back.sfFormat = SampleFormat_16;
        back.nSamples = 1U;
        back.wBitsPerSample = 16;
        back.dwSamplesPerSec = 48000;
        av_channel_layout_from_mask(&back.layout, AV_CH_LAYOUT_5POINT1_BACK);
        const std::int16_t samples[6U]{ 1, 2, 3, 4, 5, 6 };
        CHECK(SUCCEEDED(back.bBuffer->SetSize(sizeof(samples))));
        std::memcpy(back.bBuffer->Ptr(), samples, sizeof(samples));
        CHECK_EQ(LavUnitAudioAccess::PostProcess(audio, &back), S_OK);
        CHECK_EQ(back.layout.u.mask, static_cast<std::uint64_t>(AV_CH_LAYOUT_5POINT1));
    }

    {
        CLAVAudio audio(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        CHECK_EQ(audio.SetRuntimeConfig(TRUE), S_OK);
        CHECK_EQ(audio.SetSampleFormat(SampleFormat_16, TRUE), S_OK);
        BufferDetails unspec{};
        unspec.sfFormat = SampleFormat_16;
        unspec.nSamples = 1U;
        unspec.wBitsPerSample = 16;
        unspec.dwSamplesPerSec = 48000;
        unspec.layout.order = AV_CHANNEL_ORDER_UNSPEC;
        unspec.layout.nb_channels = 6;
        const std::int16_t samples[6U]{ 1, 2, 3, 4, 5, 6 };
        CHECK(SUCCEEDED(unspec.bBuffer->SetSize(sizeof(samples))));
        std::memcpy(unspec.bBuffer->Ptr(), samples, sizeof(samples));
        CHECK_EQ(LavUnitAudioAccess::PostProcess(audio, &unspec), S_OK);
        CHECK_EQ(unspec.layout.u.mask, static_cast<std::uint64_t>(KSAUDIO_SPEAKER_5POINT1_SURROUND));
    }

    {
        CLAVAudio audio(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        CHECK_EQ(audio.SetRuntimeConfig(TRUE), S_OK);
        CHECK_EQ(audio.SetSampleFormat(SampleFormat_16, TRUE), S_OK);
        CHECK_EQ(audio.SetSuppressFormatChanges(TRUE), S_OK);
        BufferDetails stereo{};
        stereo.sfFormat = SampleFormat_16;
        stereo.nSamples = 1U;
        stereo.wBitsPerSample = 16;
        stereo.dwSamplesPerSec = 48000;
        av_channel_layout_default(&stereo.layout, 2);
        const std::int16_t stereoSamples[2U]{ 10, -10 };
        CHECK(SUCCEEDED(stereo.bBuffer->SetSize(sizeof(stereoSamples))));
        std::memcpy(stereo.bBuffer->Ptr(), stereoSamples, sizeof(stereoSamples));
        CHECK_EQ(LavUnitAudioAccess::PostProcess(audio, &stereo), S_OK);
        BufferDetails five{};
        five.sfFormat = SampleFormat_16;
        five.nSamples = 1U;
        five.wBitsPerSample = 16;
        five.dwSamplesPerSec = 48000;
        av_channel_layout_from_mask(&five.layout, AV_CH_LAYOUT_5POINT1);
        const std::int16_t fiveSamples[6U]{ 1, 2, 3, 4, 5, 6 };
        CHECK(SUCCEEDED(five.bBuffer->SetSize(sizeof(fiveSamples))));
        std::memcpy(five.bBuffer->Ptr(), fiveSamples, sizeof(fiveSamples));
        CHECK_EQ(LavUnitAudioAccess::PostProcess(audio, &five), S_OK);
        CHECK_EQ(five.layout.nb_channels, 6);
        CHECK_EQ(audio.SetSuppressFormatChanges(FALSE), S_OK);
    }

    {
        CLAVAudio audio(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        CHECK_EQ(audio.SetRuntimeConfig(TRUE), S_OK);
        CHECK_EQ(audio.SetSampleFormat(SampleFormat_16, FALSE), S_OK);
        CHECK_EQ(audio.SetSampleFormat(SampleFormat_24, TRUE), S_OK);
        BufferDetails trunc{};
        trunc.sfFormat = SampleFormat_32;
        trunc.nSamples = 1U;
        trunc.wBitsPerSample = 16;
        trunc.dwSamplesPerSec = 48000;
        av_channel_layout_default(&trunc.layout, 2);
        const BYTE s32[8U]{ 0x34, 0x12, 0x00, 0x00, 0x78, 0x56, 0x00, 0x00 };
        CHECK(SUCCEEDED(trunc.bBuffer->SetSize(sizeof(s32))));
        std::memcpy(trunc.bBuffer->Ptr(), s32, sizeof(s32));
        CHECK_EQ(LavUnitAudioAccess::Truncate32Buffer(audio, &trunc), S_OK);
        CHECK_EQ(trunc.sfFormat, SampleFormat_24);
        CHECK_EQ(trunc.bBuffer->GetCount(), 6U);
        CHECK_EQ(audio.SetSampleFormat(SampleFormat_16, TRUE), S_OK);
    }

    {
        CLAVAudio dts(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        CHECK_EQ(dts.SetRuntimeConfig(TRUE), S_OK);
        CHECK_EQ(dts.SetBitstreamConfig(Bitstream_DTSHD, TRUE), S_OK);
        CHECK_EQ(dts.SetDTSHDFraming(TRUE), S_OK);
        CHECK_EQ(static_cast<int>(LavUnitAudioAccess::GetDTSHDBitstreamMode(dts)), 1);
    }

    {
        CLAVAudio dts(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        CHECK_EQ(dts.SetRuntimeConfig(TRUE), S_OK);
        CHECK_EQ(dts.SetBitstreamConfig(Bitstream_DTS, TRUE), S_OK);
        const CMediaType mt{ compressed_wave_type(MEDIASUBTYPE_DTS, WAVE_FORMAT_UNKNOWN, 48000, nullptr, 0U) };
        CHECK_EQ(LavUnitAudioAccess::SetMediaType(dts, &mt), S_OK);
        CHECK(LavUnitAudioAccess::HasBitstreamContext(dts));
        LavUnitAudioAccess::BitstreamParser(dts).m_dwSamples = 512;
        LavUnitAudioAccess::BitstreamParser(dts).m_dwSampleRate = 48000;
        LavUnitAudioAccess::ResetBitstreamGap(dts);
        CHECK_EQ(LavUnitAudioAccess::BitstreamParser(dts).m_dwSamples, 512U);
        CHECK_EQ(LavUnitAudioAccess::BitstreamParser(dts).m_dwSampleRate, 48000U);
        CHECK_EQ(LavUnitAudioAccess::PrimeRemaining(dts), 12);
    }

    {
        std::array<BYTE, 768U> eac3one{ kEac3Frame };
        eac3one[4U] = static_cast<BYTE>((kEac3Frame[4U] & 0xCFU) | 0x00U);
        CLAVAudio eac3(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        CHECK_EQ(LavUnitAudioAccess::BufferEAC3Frame(eac3, eac3one.data(), static_cast<int>(eac3one.size())), S_OK);
        CHECK_EQ(LavUnitAudioAccess::BitstreamOutput(eac3).GetCount(), 0U);
        CHECK_EQ(LavUnitAudioAccess::BufferEAC3Frame(eac3, eac3one.data(), static_cast<int>(eac3one.size())), S_OK);
        CHECK_EQ(LavUnitAudioAccess::BitstreamOutput(eac3).GetCount(), 0U);
        CHECK_EQ(LavUnitAudioAccess::BufferEAC3Frame(eac3, eac3one.data(), static_cast<int>(eac3one.size())), S_OK);
        CHECK_EQ(LavUnitAudioAccess::BitstreamOutput(eac3).GetCount(), 0U);
        CHECK_EQ(LavUnitAudioAccess::EmitEAC3Group(eac3), S_OK);
        CHECK_EQ(LavUnitAudioAccess::BitstreamOutput(eac3).GetCount(), 24576U);
        CHECK_EQ(LavUnitAudioAccess::BitstreamOutput(eac3).Ptr()[0U], 0x72);
        CHECK_EQ(LavUnitAudioAccess::BitstreamOutput(eac3).Ptr()[1U], 0xF8);
    }
}

LAV_TEST(audiopost, remaining_mat_lpcm_and_flush)
{
    HRESULT phr{ S_OK };
    {
        CLAVAudio thd(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        HRESULT hrDeliver{ S_OK };
        constexpr int kFirstTrueHdAu{ 80 };
        CHECK(SUCCEEDED(LavUnitAudioAccess::BitstreamTrueHD(thd, kTrueHdFrames.data(), kFirstTrueHdAu, &hrDeliver)));
        CHECK(LavUnitAudioAccess::BitstreamOutput(thd).GetCount() >= 80U);
        CHECK_EQ(LavUnitAudioAccess::BitstreamOutput(thd).Ptr()[0U], 0xF8);
        CHECK_EQ(LavUnitAudioAccess::BitstreamOutput(thd).Ptr()[1U], 0x72);
        const DWORD afterFirst{ LavUnitAudioAccess::BitstreamOutput(thd).GetCount() };
        CHECK(SUCCEEDED(LavUnitAudioAccess::BitstreamTrueHD(
            thd, kTrueHdFrames.data() + kFirstTrueHdAu, static_cast<int>(kTrueHdFrames.size()) - kFirstTrueHdAu,
            &hrDeliver)));
        CHECK(LavUnitAudioAccess::BitstreamOutput(thd).GetCount() >= afterFirst);
    }

    {
        CLAVAudio dts(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        CHECK_EQ(dts.SetRuntimeConfig(TRUE), S_OK);
        CHECK_EQ(dts.SetBitstreamConfig(Bitstream_DTS, TRUE), S_OK);
        const CMediaType mt{ compressed_wave_type(MEDIASUBTYPE_DTS, WAVE_FORMAT_UNKNOWN, 48000, nullptr, 0U) };
        CHECK_EQ(LavUnitAudioAccess::SetMediaType(dts, &mt), S_OK);
        CHECK(LavUnitAudioAccess::HasBitstreamContext(dts));
        CHECK_EQ(LavUnitAudioAccess::PerformFlush(dts), S_OK);
        CHECK_EQ(LavUnitAudioAccess::PrimeRemaining(dts), 12);
    }

    {
        CLAVAudio dts(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        CHECK_EQ(dts.SetRuntimeConfig(TRUE), S_OK);
        LavUnitAudioAccess::SetCodecId(dts, AV_CODEC_ID_DTS);
        LavUnitAudioAccess::SetDtsHdMode(dts);
        LavUnitAudioAccess::BitstreamParser(dts).m_dwSamples = 512;
        LavUnitAudioAccess::BitstreamParser(dts).m_dwSampleRate = 44100;
        CHECK_EQ(LavUnitAudioAccess::EmitSilentBitstreamPeriod(dts), S_OK);
        CHECK_EQ(LavUnitAudioAccess::BitstreamOutput(dts).GetCount(), 32768U);
        CHECK_EQ(LavUnitAudioAccess::BitstreamOutput(dts).Ptr()[0U], 0x72);
        CHECK_EQ(LavUnitAudioAccess::BitstreamOutput(dts).Ptr()[1U], 0xF8);
        CHECK_EQ(LavUnitAudioAccess::BitstreamOutput(dts).Ptr()[6U], 8);
    }

    {
        CLAVAudio audio(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        CHECK_EQ(audio.SetRuntimeConfig(TRUE), S_OK);
        CMediaType bd;
        bd.majortype = MEDIATYPE_Audio;
        bd.subtype = MEDIASUBTYPE_HDMV_LPCM_AUDIO;
        bd.formattype = FORMAT_WaveFormatEx;
        WAVEFORMATEX_HDMV_LPCM lpcm;
        lpcm.wFormatTag = WAVE_FORMAT_PCM;
        lpcm.nChannels = 2;
        lpcm.nSamplesPerSec = 48000;
        lpcm.wBitsPerSample = 16;
        lpcm.nBlockAlign = 4;
        lpcm.nAvgBytesPerSec = 192000;
        lpcm.cbSize = 1;
        lpcm.channel_conf = 3;
        bd.SetFormat(reinterpret_cast<BYTE *>(&lpcm), sizeof(lpcm));
        CHECK_EQ(LavUnitAudioAccess::SetMediaType(audio, &bd), S_OK);
        CHECK_EQ(LavUnitAudioAccess::CodecId(audio), AV_CODEC_ID_PCM_BLURAY);
        const BYTE bdPayload[12U]{ 0x00, 0x00, 0x31, 0x40, 0x12, 0x34, 0x56, 0x78, 0x9A, 0xBC, 0xDE, 0xF0 };
        CHECK(SUCCEEDED(LavUnitAudioAccess::Buffer(audio).Append(bdPayload, 12)));
        CHECK(SUCCEEDED(LavUnitAudioAccess::ProcessBuffer(audio, nullptr, FALSE)));
        CHECK(LavUnitAudioAccess::OutputQueue(audio).nSamples > 0U);
        CHECK(LavUnitAudioAccess::OutputQueue(audio).bBuffer != nullptr);
        if (LavUnitAudioAccess::OutputQueue(audio).bBuffer)
        {
            CHECK_EQ(reinterpret_cast<const std::int16_t *>(LavUnitAudioAccess::OutputQueue(audio).bBuffer->Ptr())[0U],
                     0x1234);
        }
    }

    {
        CLAVAudio audio(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        CHECK_EQ(audio.SetRuntimeConfig(TRUE), S_OK);
        CMediaType dvd{ audio_wave_type(MEDIASUBTYPE_DVD_LPCM_AUDIO) };
        CHECK_EQ(LavUnitAudioAccess::SetMediaType(audio, &dvd), S_OK);
        CHECK_EQ(LavUnitAudioAccess::CodecId(audio), AV_CODEC_ID_PCM_DVD);
        const BYTE dvdPayload[11U]{ 0x00, 0x01, 0x00, 0x12, 0x34, 0x56, 0x78, 0x9A, 0xBC, 0xDE, 0xF0 };
        CHECK(SUCCEEDED(LavUnitAudioAccess::Buffer(audio).Append(dvdPayload, 11)));
        CHECK(SUCCEEDED(LavUnitAudioAccess::ProcessBuffer(audio, nullptr, FALSE)));
        CHECK(LavUnitAudioAccess::OutputQueue(audio).nSamples > 0U);
        CHECK(LavUnitAudioAccess::OutputQueue(audio).bBuffer != nullptr);
        if (LavUnitAudioAccess::OutputQueue(audio).bBuffer)
        {
            CHECK_EQ(reinterpret_cast<const std::int16_t *>(LavUnitAudioAccess::OutputQueue(audio).bBuffer->Ptr())[0U],
                     0x1234);
        }
    }

    {
        CLAVAudio dtsAudio(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        CHECK_EQ(dtsAudio.SetRuntimeConfig(TRUE), S_OK);
        CHECK_EQ(dtsAudio.SetAllowRawSPDIFInput(TRUE), S_OK);
        const CMediaType pcm{ audio_wave_type(MEDIASUBTYPE_PCM) };
        CHECK_EQ(LavUnitAudioAccess::SetMediaType(dtsAudio, &pcm), S_OK);
        CHECK_EQ(LavUnitAudioAccess::FindDTSInPCM(dtsAudio), TRUE);
        GrowableArray<BYTE> &buf{ LavUnitAudioAccess::Buffer(dtsAudio) };
        std::vector<BYTE> junk(65537U, 0);
        CHECK(SUCCEEDED(buf.Append(junk.data(), static_cast<DWORD>(junk.size()))));
        LavUnitAudioAccess::ProcessBuffer(dtsAudio, nullptr, FALSE);
        CHECK_EQ(LavUnitAudioAccess::FindDTSInPCM(dtsAudio), FALSE);
    }

    {
        CLAVAudio dtsAudio(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        CHECK_EQ(dtsAudio.SetRuntimeConfig(TRUE), S_OK);
        CHECK_EQ(dtsAudio.SetAllowRawSPDIFInput(TRUE), S_OK);
        const CMediaType pcm{ audio_wave_type(MEDIASUBTYPE_PCM) };
        CHECK_EQ(LavUnitAudioAccess::SetMediaType(dtsAudio, &pcm), S_OK);
        CHECK_EQ(LavUnitAudioAccess::FindDTSInPCM(dtsAudio), TRUE);
        GrowableArray<BYTE> &buf{ LavUnitAudioAccess::Buffer(dtsAudio) };
        std::vector<BYTE> leCore(kDtsCoreFrame.begin(), kDtsCoreFrame.end());
        for (std::size_t i{ 0U }; (i + 1U) < leCore.size(); i += 2U)
        {
            const BYTE tmp{ leCore[i] };
            leCore[i] = leCore[i + 1U];
            leCore[i + 1U] = tmp;
        }
        for (int i{ 0 }; i < 4; ++i)
        {
            CHECK(SUCCEEDED(buf.Append(leCore.data(), static_cast<DWORD>(leCore.size()))));
        }
        LavUnitAudioAccess::ProcessBuffer(dtsAudio, nullptr, FALSE);
        CHECK_EQ(LavUnitAudioAccess::FindDTSInPCM(dtsAudio), FALSE);
        CHECK_EQ(LavUnitAudioAccess::CodecId(dtsAudio), AV_CODEC_ID_DTS);
    }

    {
        CLAVAudio audio(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        CHECK_EQ(audio.SetRuntimeConfig(TRUE), S_OK);
        CHECK_EQ(audio.SetSampleFormat(SampleFormat_16, TRUE), S_OK);
        BufferDetails bc{};
        bc.sfFormat = SampleFormat_16;
        bc.nSamples = 1U;
        bc.wBitsPerSample = 16;
        bc.dwSamplesPerSec = 48000;
        av_channel_layout_from_mask(&bc.layout, LAV_CH_LAYOUT_5POINT1_BC);
        const std::int16_t samples[6U]{ 1, 2, 3, 4, 100, 0 };
        CHECK(SUCCEEDED(bc.bBuffer->SetSize(sizeof(samples))));
        std::memcpy(bc.bBuffer->Ptr(), samples, sizeof(samples));
        CHECK_EQ(LavUnitAudioAccess::PostProcess(audio, &bc), S_OK);
        CHECK_EQ(bc.layout.nb_channels, 6);
        const std::int16_t *out{ reinterpret_cast<const std::int16_t *>(bc.bBuffer->Ptr()) };
        CHECK(out[4U] != 0);
        CHECK(out[5U] != 0);
    }

    {
        CLAVAudio audio(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        CHECK_EQ(audio.SetRuntimeConfig(TRUE), S_OK);
        CHECK_EQ(audio.SetSampleFormat(SampleFormat_16, TRUE), S_OK);
        CHECK_EQ(audio.SetMixingEnabled(TRUE), S_OK);
        CHECK_EQ(audio.SetMixingLayout(static_cast<DWORD>(AV_CH_LAYOUT_STEREO)), S_OK);
        CHECK_EQ(audio.SetMixingFlags(0), S_OK);
        CHECK_EQ(audio.SetMixingLevels(0, 0, 10000), S_OK);
        BufferDetails loudLfe{};
        loudLfe.sfFormat = SampleFormat_FP32;
        loudLfe.nSamples = 1U;
        loudLfe.wBitsPerSample = 32;
        loudLfe.dwSamplesPerSec = 48000;
        av_channel_layout_from_mask(&loudLfe.layout, AV_CH_LAYOUT_5POINT1);
        const float lfeLoud[6U]{ 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f };
        CHECK(SUCCEEDED(loudLfe.bBuffer->SetSize(sizeof(lfeLoud))));
        std::memcpy(loudLfe.bBuffer->Ptr(), lfeLoud, sizeof(lfeLoud));
        CHECK_EQ(LavUnitAudioAccess::PostProcess(audio, &loudLfe), S_OK);
        const float leftHigh{ std::fabs(*reinterpret_cast<const float *>(loudLfe.bBuffer->Ptr())) };

        CHECK_EQ(audio.SetMixingLevels(0, 0, 0), S_OK);
        BufferDetails quietLfe{};
        quietLfe.sfFormat = SampleFormat_FP32;
        quietLfe.nSamples = 1U;
        quietLfe.wBitsPerSample = 32;
        quietLfe.dwSamplesPerSec = 48000;
        av_channel_layout_from_mask(&quietLfe.layout, AV_CH_LAYOUT_5POINT1);
        CHECK(SUCCEEDED(quietLfe.bBuffer->SetSize(sizeof(lfeLoud))));
        std::memcpy(quietLfe.bBuffer->Ptr(), lfeLoud, sizeof(lfeLoud));
        CHECK_EQ(LavUnitAudioAccess::PostProcess(audio, &quietLfe), S_OK);
        const float leftLow{ std::fabs(*reinterpret_cast<const float *>(quietLfe.bBuffer->Ptr())) };
        CHECK(leftHigh > leftLow);
    }

    {
        CLAVAudio audio(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        CHECK_EQ(audio.SetRuntimeConfig(TRUE), S_OK);
        CMediaType alaw{ audio_wave_type(MEDIASUBTYPE_ALAW) };
        WAVEFORMATEX *wfex{ reinterpret_cast<WAVEFORMATEX *>(alaw.Format()) };
        wfex->wFormatTag = WAVE_FORMAT_ALAW;
        wfex->wBitsPerSample = 8;
        wfex->nBlockAlign = 2;
        wfex->nAvgBytesPerSec = 96000;
        CHECK_EQ(LavUnitAudioAccess::SetMediaType(audio, &alaw), S_OK);
        CHECK_EQ(LavUnitAudioAccess::CodecId(audio), AV_CODEC_ID_PCM_ALAW);
        const BYTE samples[8U]{ 0xD5, 0x55, 0xD5, 0x55, 0xD5, 0x55, 0xD5, 0x55 };
        int consumed{ 0 };
        HRESULT hrDeliver{ S_OK };
        CHECK(SUCCEEDED(LavUnitAudioAccess::Decode(audio, samples, 8, consumed, &hrDeliver)));
        CHECK(LavUnitAudioAccess::OutputQueue(audio).nSamples > 0U);
        CHECK(LavUnitAudioAccess::OutputQueue(audio).bBuffer != nullptr);
        if (LavUnitAudioAccess::OutputQueue(audio).bBuffer)
        {
            CHECK_EQ(reinterpret_cast<const std::int16_t *>(LavUnitAudioAccess::OutputQueue(audio).bBuffer->Ptr())[0U], 8);
        }
    }

    {
        CLAVAudio audio(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        CHECK_EQ(audio.SetRuntimeConfig(TRUE), S_OK);
        CMediaType mulaw{ audio_wave_type(MEDIASUBTYPE_MULAW) };
        WAVEFORMATEX *wfex{ reinterpret_cast<WAVEFORMATEX *>(mulaw.Format()) };
        wfex->wFormatTag = WAVE_FORMAT_MULAW;
        wfex->wBitsPerSample = 8;
        wfex->nBlockAlign = 2;
        wfex->nAvgBytesPerSec = 96000;
        CHECK_EQ(LavUnitAudioAccess::SetMediaType(audio, &mulaw), S_OK);
        CHECK_EQ(LavUnitAudioAccess::CodecId(audio), AV_CODEC_ID_PCM_MULAW);
        const BYTE samples[8U]{ 0xFE, 0x7F, 0xFE, 0x7F, 0xFE, 0x7F, 0xFE, 0x7F };
        int consumed{ 0 };
        HRESULT hrDeliver{ S_OK };
        CHECK(SUCCEEDED(LavUnitAudioAccess::Decode(audio, samples, 8, consumed, &hrDeliver)));
        CHECK(LavUnitAudioAccess::OutputQueue(audio).nSamples > 0U);
        CHECK(LavUnitAudioAccess::OutputQueue(audio).bBuffer != nullptr);
        if (LavUnitAudioAccess::OutputQueue(audio).bBuffer)
        {
            CHECK_EQ(reinterpret_cast<const std::int16_t *>(LavUnitAudioAccess::OutputQueue(audio).bBuffer->Ptr())[0U], 8);
        }
    }

    {
        CLAVAudio audio(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        CHECK_EQ(audio.SetRuntimeConfig(TRUE), S_OK);
        CMediaType twos{ audio_wave_type(MEDIASUBTYPE_PCM_TWOS) };
        CHECK_EQ(LavUnitAudioAccess::SetMediaType(audio, &twos), S_OK);
        CHECK_EQ(LavUnitAudioAccess::CodecId(audio), AV_CODEC_ID_PCM_S16BE);
        const BYTE samples[8U]{ 0x12, 0x34, 0x56, 0x78, 0x9A, 0xBC, 0xDE, 0xF0 };
        int consumed{ 0 };
        HRESULT hrDeliver{ S_OK };
        CHECK(SUCCEEDED(LavUnitAudioAccess::Decode(audio, samples, 8, consumed, &hrDeliver)));
        CHECK(LavUnitAudioAccess::OutputQueue(audio).nSamples > 0U);
        CHECK(LavUnitAudioAccess::OutputQueue(audio).bBuffer != nullptr);
        if (LavUnitAudioAccess::OutputQueue(audio).bBuffer)
        {
            CHECK_EQ(reinterpret_cast<const std::int16_t *>(LavUnitAudioAccess::OutputQueue(audio).bBuffer->Ptr())[0U],
                     0x1234);
        }
    }

    {
        CLAVAudio audio(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        CHECK_EQ(audio.SetRuntimeConfig(TRUE), S_OK);
        CHECK_EQ(audio.SetAllowRawSPDIFInput(TRUE), S_OK);
        CMediaType u8{ audio_wave_type(MEDIASUBTYPE_PCM) };
        WAVEFORMATEX *wfex{ reinterpret_cast<WAVEFORMATEX *>(u8.Format()) };
        wfex->wBitsPerSample = 8;
        wfex->nBlockAlign = 2;
        wfex->nAvgBytesPerSec = 96000;
        CHECK_EQ(LavUnitAudioAccess::SetMediaType(audio, &u8), S_OK);
        CHECK_EQ(LavUnitAudioAccess::CodecId(audio), AV_CODEC_ID_PCM_U8);
        const BYTE samples[8U]{ 0x80, 0x90, 0xA0, 0xB0, 0x70, 0x60, 0x50, 0x40 };
        int consumed{ 0 };
        HRESULT hrDeliver{ S_OK };
        CHECK(SUCCEEDED(LavUnitAudioAccess::Decode(audio, samples, 8, consumed, &hrDeliver)));
        CHECK(LavUnitAudioAccess::OutputQueue(audio).nSamples > 0U);
        CHECK_EQ(LavUnitAudioAccess::OutputQueue(audio).sfFormat, SampleFormat_U8);
        CHECK(LavUnitAudioAccess::OutputQueue(audio).bBuffer != nullptr);
        if (LavUnitAudioAccess::OutputQueue(audio).bBuffer)
        {
            CHECK_EQ(LavUnitAudioAccess::OutputQueue(audio).bBuffer->Ptr()[0U], 0x80);
        }
    }

    {
        CLAVAudio audio(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        const CMediaType mt{ LavUnitAudioAccess::CreateMediaType(audio, SampleFormat_24, 48000, 6,
                                                                static_cast<DWORD>(AV_CH_LAYOUT_5POINT1), 24) };
        CHECK(mt.formattype == FORMAT_WaveFormatEx);
        const WAVEFORMATEXTENSIBLE *wfex{ reinterpret_cast<const WAVEFORMATEXTENSIBLE *>(mt.Format()) };
        CHECK(wfex != nullptr);
        if (wfex)
        {
            CHECK_EQ(wfex->Format.nChannels, 6);
            CHECK_EQ(wfex->Format.wBitsPerSample, 24);
            CHECK_EQ(wfex->Format.nBlockAlign, 18);
            CHECK_EQ(wfex->dwChannelMask, static_cast<DWORD>(AV_CH_LAYOUT_5POINT1));
        }
    }

    {
        CLAVAudio mpeg(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        CHECK_EQ(mpeg.SetRuntimeConfig(TRUE), S_OK);
        const CMediaType mt{ mpeg_audio_type(MEDIASUBTYPE_MPEG1AudioPayload, WAVE_FORMAT_MPEG, 48000) };
        CHECK_EQ(LavUnitAudioAccess::SetMediaType(mpeg, &mt), S_OK);
        GrowableArray<BYTE> &buf{ LavUnitAudioAccess::Buffer(mpeg) };
        std::vector<BYTE> junk(65540U, 0x11);
        CHECK(SUCCEEDED(buf.Append(junk.data(), static_cast<DWORD>(junk.size()))));
        CHECK_EQ(LavUnitAudioAccess::ResyncMPEGAudio(mpeg), S_OK);
        CHECK_EQ(buf.GetCount(), static_cast<DWORD>(junk.size()));
    }
}

LAV_TEST(audiopost, remaining_timestamps_pcm_and_layout)
{
    HRESULT phr{ S_OK };
    {
        CLAVAudio audio(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        CHECK_EQ(audio.SetRuntimeConfig(TRUE), S_OK);
        CHECK_EQ(audio.SetAllowRawSPDIFInput(TRUE), S_OK);
        const CMediaType pcm{ audio_wave_type(MEDIASUBTYPE_PCM) };
        CHECK_EQ(LavUnitAudioAccess::SetMediaType(audio, &pcm), S_OK);
        LavUnitAudioAccess::SetStartInput(audio, 1000000);
        const BYTE samples[8U]{ 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88 };
        int consumed{ 0 };
        HRESULT hrDeliver{ S_OK };
        CHECK(SUCCEEDED(LavUnitAudioAccess::Decode(audio, samples, 8, consumed, &hrDeliver)));
        CHECK(LavUnitAudioAccess::OutputQueue(audio).nSamples > 0U);
        CHECK(LavUnitAudioAccess::OutputQueue(audio).rtStart != AV_NOPTS_VALUE);
    }

    {
        CLAVAudio audio(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        CHECK_EQ(audio.SetRuntimeConfig(TRUE), S_OK);
        BufferDetails first{};
        first.sfFormat = SampleFormat_16;
        first.nSamples = 2U;
        first.wBitsPerSample = 16;
        first.dwSamplesPerSec = 48000;
        first.rtStart = AV_NOPTS_VALUE;
        av_channel_layout_default(&first.layout, 2);
        const std::int16_t firstSamples[4U]{ 1, 2, 3, 4 };
        CHECK(SUCCEEDED(first.bBuffer->SetSize(sizeof(firstSamples))));
        std::memcpy(first.bBuffer->Ptr(), firstSamples, sizeof(firstSamples));
        CHECK(SUCCEEDED(LavUnitAudioAccess::QueueOutput(audio, first)));
        CHECK_EQ(LavUnitAudioAccess::OutputQueue(audio).rtStart, static_cast<REFERENCE_TIME>(AV_NOPTS_VALUE));
        BufferDetails second{};
        second.sfFormat = SampleFormat_16;
        second.nSamples = 2U;
        second.wBitsPerSample = 16;
        second.dwSamplesPerSec = 48000;
        second.rtStart = 1000000;
        av_channel_layout_default(&second.layout, 2);
        const std::int16_t secondSamples[4U]{ 5, 6, 7, 8 };
        CHECK(SUCCEEDED(second.bBuffer->SetSize(sizeof(secondSamples))));
        std::memcpy(second.bBuffer->Ptr(), secondSamples, sizeof(secondSamples));
        CHECK(SUCCEEDED(LavUnitAudioAccess::QueueOutput(audio, second)));
        CHECK(LavUnitAudioAccess::OutputQueue(audio).rtStart < 1000000);
    }

    CHECK_EQ(get_lav_sample_fmt(AV_SAMPLE_FMT_FLTP, 0), SampleFormat_FP32);
    CHECK_EQ(get_lav_sample_fmt(AV_SAMPLE_FMT_DBL, 0), SampleFormat_FP32);
    CHECK_EQ(get_lav_sample_fmt(AV_SAMPLE_FMT_DBLP, 0), SampleFormat_FP32);

    {
        CLAVAudio audio(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        CHECK_EQ(audio.SetRuntimeConfig(TRUE), S_OK);
        const BYTE asc[]{ 0x11, 0x90 };
        const CMediaType mt{ compressed_wave_type(MEDIASUBTYPE_AAC, WAVE_FORMAT_AAC, 48000, asc, sizeof(asc)) };
        CHECK_EQ(LavUnitAudioAccess::SetMediaType(audio, &mt), S_OK);
        CHECK_EQ(LavUnitAudioAccess::CodecId(audio), AV_CODEC_ID_AAC);
        CHECK(!LavUnitAudioAccess::HasParser(audio));
        const std::vector<BYTE> adts{ make_aac_silent_adts() };
        CHECK(adts.size() > 7U);
        const std::vector<BYTE> raw(adts.begin() + 7, adts.end());
        decode_compressed(audio, raw, 4);
        CHECK(LavUnitAudioAccess::OutputQueue(audio).nSamples > 0U);
    }

    {
        CLAVAudio audio(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        CHECK_EQ(audio.SetRuntimeConfig(TRUE), S_OK);
        const std::vector<BYTE> extra{ make_alac_extra() };
        const CMediaType mt{ compressed_wave_type(MEDIASUBTYPE_ALAC, WAVE_FORMAT_UNKNOWN, 44100, extra.data(), extra.size()) };
        CHECK_EQ(LAVAudioFindCodecId(&mt), AV_CODEC_ID_ALAC);
        CHECK_EQ(LavUnitAudioAccess::SetMediaType(audio, &mt), S_OK);
        CHECK_EQ(LavUnitAudioAccess::CodecId(audio), AV_CODEC_ID_ALAC);
        decode_compressed(audio, make_alac_silent_frame(), 2);
        CHECK(LavUnitAudioAccess::CodecContext(audio) != nullptr);
        if (LavUnitAudioAccess::CodecContext(audio) != nullptr)
        {
            CHECK_EQ(LavUnitAudioAccess::CodecContext(audio)->sample_fmt, AV_SAMPLE_FMT_S32P);
            CHECK_EQ(LavUnitAudioAccess::CodecContext(audio)->bits_per_raw_sample, 24);
        }
        CHECK_EQ(LavUnitAudioAccess::OutputQueue(audio).nSamples, 4U);
        CHECK_EQ(LavUnitAudioAccess::OutputQueue(audio).sfFormat, SampleFormat_24);
        CHECK_EQ(LavUnitAudioAccess::OutputQueue(audio).wBitsPerSample, 24);
    }

    {
        CLAVAudio audio(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        CHECK_EQ(audio.SetRuntimeConfig(TRUE), S_OK);
        const std::vector<BYTE> raV4{ make_realaudio_v4() };
        const CMediaType cook{ compressed_wave_type(MEDIASUBTYPE_COOK, WAVE_FORMAT_UNKNOWN, 48000, raV4.data(), raV4.size()) };
        CHECK_EQ(LavUnitAudioAccess::SetMediaType(audio, &cook), S_OK);
        CHECK_EQ(LavUnitAudioAccess::CodecId(audio), AV_CODEC_ID_COOK);
        const std::vector<BYTE> superframe(465U, 0);
        std::vector<BYTE> paddedSuper{ padded(superframe) };
        int consumed{ 0 };
        HRESULT hrDeliver{ S_OK };
        LavUnitAudioAccess::Decode(audio, paddedSuper.data(), static_cast<int>(superframe.size()), consumed, &hrDeliver);
        CHECK_EQ(consumed, 465);
    }

    {
        CLAVAudio audio(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        const CMediaType mt{ mpeg_audio_type(MEDIASUBTYPE_MPEG1AudioPayload, WAVE_FORMAT_MPEG, 48000) };
        CHECK_EQ(LavUnitAudioAccess::SetMediaType(audio, &mt), S_OK);
        CHECK_EQ(LavUnitAudioAccess::CodecId(audio), AV_CODEC_ID_MP1);
    }

    {
        CLAVAudio audio(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        CHECK_EQ(audio.SetRuntimeConfig(TRUE), S_OK);
        CMediaType in24{ audio_wave_type(MEDIASUBTYPE_PCM_IN24) };
        WAVEFORMATEX *wfex{ reinterpret_cast<WAVEFORMATEX *>(in24.Format()) };
        wfex->wBitsPerSample = 24;
        wfex->nBlockAlign = 6;
        wfex->nAvgBytesPerSec = 288000;
        CHECK_EQ(LavUnitAudioAccess::SetMediaType(audio, &in24), S_OK);
        CHECK_EQ(LavUnitAudioAccess::CodecId(audio), AV_CODEC_ID_PCM_S24BE);
        const BYTE samples[12U]{ 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88, 0x99, 0xAA, 0xBB, 0xCC };
        int consumed{ 0 };
        HRESULT hrDeliver{ S_OK };
        CHECK(SUCCEEDED(LavUnitAudioAccess::Decode(audio, samples, 12, consumed, &hrDeliver)));
        CHECK(LavUnitAudioAccess::OutputQueue(audio).nSamples > 0U);
        CHECK_EQ(LavUnitAudioAccess::OutputQueue(audio).sfFormat, SampleFormat_24);
        CHECK(LavUnitAudioAccess::OutputQueue(audio).bBuffer != nullptr);
        if (LavUnitAudioAccess::OutputQueue(audio).bBuffer)
        {
            const BYTE *out{ LavUnitAudioAccess::OutputQueue(audio).bBuffer->Ptr() };
            CHECK_EQ(out[0U], 0x33);
            CHECK_EQ(out[1U], 0x22);
            CHECK_EQ(out[2U], 0x11);
        }
    }

    {
        CLAVAudio audio(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        CHECK_EQ(audio.SetRuntimeConfig(TRUE), S_OK);
        CMediaType fl32{ audio_wave_type(MEDIASUBTYPE_PCM_FL32) };
        WAVEFORMATEX *wfex{ reinterpret_cast<WAVEFORMATEX *>(fl32.Format()) };
        wfex->wFormatTag = WAVE_FORMAT_IEEE_FLOAT;
        wfex->wBitsPerSample = 32;
        wfex->nBlockAlign = 8;
        wfex->nAvgBytesPerSec = 384000;
        CHECK_EQ(LavUnitAudioAccess::SetMediaType(audio, &fl32), S_OK);
        CHECK_EQ(LavUnitAudioAccess::CodecId(audio), AV_CODEC_ID_PCM_F32BE);
        const BYTE samples[8U]{ 0x3E, 0x80, 0x00, 0x00, 0xBE, 0x80, 0x00, 0x00 };
        int consumed{ 0 };
        HRESULT hrDeliver{ S_OK };
        CHECK(SUCCEEDED(LavUnitAudioAccess::Decode(audio, samples, 8, consumed, &hrDeliver)));
        CHECK(LavUnitAudioAccess::OutputQueue(audio).nSamples > 0U);
        CHECK(LavUnitAudioAccess::OutputQueue(audio).bBuffer != nullptr);
        if (LavUnitAudioAccess::OutputQueue(audio).bBuffer)
        {
            CHECK(std::fabs(reinterpret_cast<const float *>(LavUnitAudioAccess::OutputQueue(audio).bBuffer->Ptr())[0U] -
                            0.25f) < 0.001f);
        }
    }

    {
        CLAVAudio audio(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        CHECK_EQ(audio.SetRuntimeConfig(TRUE), S_OK);
        CMediaType in32{ audio_wave_type(MEDIASUBTYPE_PCM_IN32) };
        WAVEFORMATEX *wfex{ reinterpret_cast<WAVEFORMATEX *>(in32.Format()) };
        wfex->wBitsPerSample = 32;
        wfex->nBlockAlign = 8;
        wfex->nAvgBytesPerSec = 384000;
        CHECK_EQ(LavUnitAudioAccess::SetMediaType(audio, &in32), S_OK);
        CHECK_EQ(LavUnitAudioAccess::CodecId(audio), AV_CODEC_ID_PCM_S32BE);
        const BYTE samples[16U]{ 0x12, 0x34, 0x56, 0x78, 0x9A, 0xBC, 0xDE, 0xF0, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66,
                                 0x77, 0x88 };
        int consumed{ 0 };
        HRESULT hrDeliver{ S_OK };
        CHECK(SUCCEEDED(LavUnitAudioAccess::Decode(audio, samples, 16, consumed, &hrDeliver)));
        CHECK(LavUnitAudioAccess::OutputQueue(audio).nSamples > 0U);
        CHECK(LavUnitAudioAccess::OutputQueue(audio).bBuffer != nullptr);
        if (LavUnitAudioAccess::OutputQueue(audio).bBuffer)
        {
            CHECK_EQ(reinterpret_cast<const std::int32_t *>(LavUnitAudioAccess::OutputQueue(audio).bBuffer->Ptr())[0U],
                     0x12345678);
        }
    }

    {
        CLAVAudio dts(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        CHECK_EQ(dts.SetRuntimeConfig(TRUE), S_OK);
        CHECK_EQ(dts.SetBitstreamConfig(Bitstream_DTS, TRUE), S_OK);
        const CMediaType mt{ compressed_wave_type(MEDIASUBTYPE_DTS, WAVE_FORMAT_UNKNOWN, 48000, nullptr, 0U) };
        CHECK_EQ(LavUnitAudioAccess::SetMediaType(dts, &mt), S_OK);
        decode_compressed(dts, std::vector<BYTE>(kDtsCoreFrame.begin(), kDtsCoreFrame.end()), 2);
        std::vector<BYTE> dtsPad{ padded(std::vector<BYTE>(kDtsCoreFrame.begin(), kDtsCoreFrame.end())) };
        CHECK_EQ(LavUnitAudioAccess::BitstreamParser(dts).Parse(AV_CODEC_ID_DTS, dtsPad.data(),
                                                                static_cast<DWORD>(kDtsCoreFrame.size())),
                 S_OK);
        CHECK_EQ(LavUnitAudioAccess::HoldDroppedDTSPeriod(dts), S_OK);
        CHECK(LavUnitAudioAccess::BitstreamOutput(dts).GetCount() > 0U);
    }

    {
        CLAVAudio audio(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        CHECK_EQ(audio.SetRuntimeConfig(TRUE), S_OK);
        CHECK_EQ(audio.SetAllowRawSPDIFInput(TRUE), S_OK);
        const CMediaType pcm{ audio_wave_type(MEDIASUBTYPE_PCM) };
        CHECK_EQ(LavUnitAudioAccess::SetMediaType(audio, &pcm), S_OK);
        CHECK_EQ(LavUnitAudioAccess::FindDTSInPCM(audio), TRUE);
        GrowableArray<BYTE> &buf{ LavUnitAudioAccess::Buffer(audio) };
        const BYTE junk[8U]{ 1, 2, 3, 4, 5, 6, 7, 8 };
        CHECK(SUCCEEDED(buf.Append(junk, 8)));
        CHECK(SUCCEEDED(LavUnitAudioAccess::ProcessBuffer(audio, nullptr, TRUE)));
    }

    {
        CLAVAudio audio(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        CHECK_EQ(audio.SetRuntimeConfig(TRUE), S_OK);
        const std::vector<BYTE> extra{ make_flac_streaminfo() };
        std::vector<BYTE> format(sizeof(WAVEFORMATEX) + extra.size(), 0);
        auto *wfex{ reinterpret_cast<WAVEFORMATEX *>(format.data()) };
        wfex->wFormatTag = WAVE_FORMAT_FLAC;
        wfex->nChannels = 2;
        wfex->nSamplesPerSec = 48000;
        wfex->wBitsPerSample = 24;
        wfex->nBlockAlign = 6;
        wfex->nAvgBytesPerSec = 288000;
        wfex->cbSize = static_cast<WORD>(extra.size());
        std::memcpy(format.data() + sizeof(WAVEFORMATEX), extra.data(), extra.size());
        CMediaType mt;
        mt.majortype = MEDIATYPE_Audio;
        mt.subtype = MEDIASUBTYPE_FLAC;
        mt.formattype = FORMAT_WaveFormatEx;
        mt.SetFormat(format.data(), static_cast<ULONG>(format.size()));
        CHECK_EQ(LavUnitAudioAccess::SetMediaType(audio, &mt), S_OK);
        CHECK_EQ(LavUnitAudioAccess::CodecId(audio), AV_CODEC_ID_FLAC);
        const AVCodecContext *flacCtx{ LavUnitAudioAccess::CodecContext(audio) };
        CHECK(flacCtx != nullptr);
        if (flacCtx)
        {
            CHECK((flacCtx->bits_per_coded_sample == 24) || (flacCtx->bits_per_raw_sample == 24));
        }
    }

    {
        CLAVAudio audio(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        CHECK_EQ(audio.SetRuntimeConfig(TRUE), S_OK);
        const CMediaType mt{ compressed_wave_type(MEDIASUBTYPE_LATM_AAC, WAVE_FORMAT_UNKNOWN, 48000, nullptr, 0U) };
        CHECK_EQ(LavUnitAudioAccess::SetMediaType(audio, &mt), S_OK);
        CHECK_EQ(LavUnitAudioAccess::CodecId(audio), AV_CODEC_ID_AAC_LATM);
        CHECK(LavUnitAudioAccess::HasParser(audio));
        const std::vector<BYTE> loas{ 0x56, 0xE0, 0x0D, 0x20, 0x00, 0x11, 0x90, 0x1F, 0xE0, 0x31, 0x08, 0x00, 0x19, 0x03,
                                      0x20, 0xE0 };
        decode_compressed(audio, loas, 4);
        CHECK(LavUnitAudioAccess::OutputQueue(audio).nSamples > 0U);
    }

    {
        CLAVAudio audio(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        CHECK_EQ(audio.SetRuntimeConfig(TRUE), S_OK);
        const std::array<BYTE, 5U> latmExtra{ 0x40, 0x00, 0x00, 0x00, 0x00 };
        const CMediaType mt{ compressed_wave_type(MEDIASUBTYPE_LATM_AAC, WAVE_FORMAT_UNKNOWN, 48000, latmExtra.data(),
                                                  latmExtra.size()) };
        CHECK_EQ(LavUnitAudioAccess::SetMediaType(audio, &mt), S_OK);
        const AVCodecContext *latmCtx{ LavUnitAudioAccess::CodecContext(audio) };
        CHECK(latmCtx != nullptr);
        if (latmCtx)
        {
            CHECK_EQ(latmCtx->extradata_size, 0);
        }
    }

    {
        CLAVAudio audio(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        CHECK_EQ(audio.SetRuntimeConfig(TRUE), S_OK);
        std::vector<BYTE> extra{ make_realaudio_v4() };
        extra[22U] = 0;
        extra[23U] = 4;
        CMediaType sipr{ compressed_wave_type(MEDIASUBTYPE_SIPR, WAVE_FORMAT_UNKNOWN, 8000, extra.data(), extra.size()) };
        CHECK_EQ(LavUnitAudioAccess::SetMediaType(audio, &sipr), VFW_E_UNSUPPORTED_AUDIO);
    }

    {
        CLAVAudio audio(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        CHECK_EQ(audio.SetRuntimeConfig(TRUE), S_OK);
        const std::array<BYTE, 14U> extra{ 0x01, 0x00, 0x00, 0x04, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00,
                                           0x00 };
        CMediaType mt{ compressed_wave_type(MEDIASUBTYPE_ATRAC3, static_cast<WORD>(WAVE_FORMAT_ATRC), 48000, extra.data(),
                                            extra.size()) };
        WAVEFORMATEX *wfex{ reinterpret_cast<WAVEFORMATEX *>(mt.pbFormat) };
        wfex->nBlockAlign = 384;
        wfex->nAvgBytesPerSec = 18000;
        CHECK_EQ(LavUnitAudioAccess::SetMediaType(audio, &mt), S_OK);
        CHECK_EQ(LavUnitAudioAccess::CodecId(audio), AV_CODEC_ID_ATRAC3);
    }

    {
        CLAVAudio audio(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        CHECK_EQ(audio.SetRuntimeConfig(TRUE), S_OK);
        CHECK_EQ(audio.SetAllowRawSPDIFInput(TRUE), S_OK);
        WAVEFORMATEXTENSIBLE wfex{};
        wfex.Format.wFormatTag = WAVE_FORMAT_EXTENSIBLE;
        wfex.Format.nChannels = 6;
        wfex.Format.nSamplesPerSec = 48000;
        wfex.Format.wBitsPerSample = 16;
        wfex.Format.nBlockAlign = 12;
        wfex.Format.nAvgBytesPerSec = 576000;
        wfex.Format.cbSize = 22;
        wfex.Samples.wValidBitsPerSample = 16;
        wfex.dwChannelMask = static_cast<DWORD>(AV_CH_LAYOUT_5POINT1);
        wfex.SubFormat = KSDATAFORMAT_SUBTYPE_PCM;
        CMediaType mt;
        mt.majortype = MEDIATYPE_Audio;
        mt.subtype = MEDIASUBTYPE_PCM;
        mt.formattype = FORMAT_WaveFormatEx;
        mt.SetFormat(reinterpret_cast<BYTE *>(&wfex), sizeof(wfex));
        CHECK_EQ(LavUnitAudioAccess::SetMediaType(audio, &mt), S_OK);
        CHECK(LavUnitAudioAccess::CodecContext(audio) != nullptr);
        if (LavUnitAudioAccess::CodecContext(audio))
        {
            CHECK_EQ(LavUnitAudioAccess::CodecContext(audio)->ch_layout.u.mask,
                     static_cast<std::uint64_t>(AV_CH_LAYOUT_5POINT1));
        }
        const BYTE samples[12U]{ 1, 0, 2, 0, 3, 0, 4, 0, 5, 0, 6, 0 };
        int consumed{ 0 };
        HRESULT hrDeliver{ S_OK };
        CHECK(SUCCEEDED(LavUnitAudioAccess::Decode(audio, samples, 12, consumed, &hrDeliver)));
        CHECK(LavUnitAudioAccess::OutputQueue(audio).nSamples > 0U);
    }

    {
        CLAVAudio audio(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        CHECK_EQ(audio.SetRuntimeConfig(TRUE), S_OK);
        const CMediaType mt{ mpeg_audio_type(MEDIASUBTYPE_MPEG2_AUDIO, WAVE_FORMAT_MPEG, 48000) };
        CHECK_EQ(LavUnitAudioAccess::SetMediaType(audio, &mt), S_OK);
        CHECK(LavUnitAudioAccess::HasParser(audio));
        LavUnitAudioAccess::SetStartInput(audio, 1000000);
        const std::vector<BYTE> frame{ make_mpeg_audio_frame(0xFD, 0x84, 0x00, 384) };
        decode_compressed(audio, frame, 4);
        CHECK(LavUnitAudioAccess::OutputQueue(audio).nSamples > 0U);
        CHECK_EQ(LavUnitAudioAccess::OutputQueue(audio).rtStart, static_cast<REFERENCE_TIME>(1000000));
    }

    {
        CLAVAudio audio(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        CHECK_EQ(audio.SetRuntimeConfig(TRUE), S_OK);
        const CMediaType mt{ mpeg_audio_type(MEDIASUBTYPE_MPEG1AudioPayload, WAVE_FORMAT_MPEG, 48000) };
        CHECK_EQ(LavUnitAudioAccess::SetMediaType(audio, &mt), S_OK);
        decode_compressed(audio, make_mpeg_audio_frame(0xFF, 0xE4, 0x00, 384), 4);
        CHECK(LavUnitAudioAccess::OutputQueue(audio).nSamples > 0U);
    }

    {
        CLAVAudio audio(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        CHECK_EQ(audio.SetRuntimeConfig(TRUE), S_OK);
        std::vector<BYTE> extra{ make_realaudio_v4() };
        extra[42U] = 0;
        extra[43U] = 192;
        extra[44U] = 0;
        extra[45U] = 192;
        extra[65U] = 0;
        extra[66U] = 0;
        extra[67U] = 0;
        extra[68U] = 12;
        extra.resize(81U, 0);
        extra[69U] = 0;
        extra[70U] = 0;
        extra[71U] = 0;
        extra[72U] = 4;
        extra[73U] = 0x08;
        extra[74U] = 0x00;
        extra[75U] = 0x08;
        extra[76U] = 0x8E;
        extra[77U] = 0;
        extra[78U] = 2;
        CMediaType atrac{ compressed_wave_type(MEDIASUBTYPE_ATRAC3, WAVE_FORMAT_UNKNOWN, 44100, extra.data(),
                                               extra.size()) };
        CHECK_EQ(LavUnitAudioAccess::SetMediaType(audio, &atrac), S_OK);
        CHECK_EQ(LavUnitAudioAccess::CodecId(audio), AV_CODEC_ID_ATRAC3);
        const BYTE shortRa[16U]{};
        int consumed{ 0 };
        HRESULT hrDeliver{ S_OK };
        CHECK_EQ(LavUnitAudioAccess::Decode(audio, shortRa, 16, consumed, &hrDeliver), S_FALSE);
    }

    {
        CLAVAudio audio(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        CHECK_EQ(audio.SetRuntimeConfig(TRUE), S_OK);
        std::vector<BYTE> extra{ make_realaudio_v4() };
        extra[22U] = 0;
        extra[23U] = 0;
        extra[42U] = 0;
        extra[43U] = 29;
        extra[44U] = 0;
        extra[45U] = 29;
        extra[57U] = 's';
        extra[58U] = 'i';
        extra[59U] = 'p';
        extra[60U] = 'r';
        CMediaType sipr{ compressed_wave_type(MEDIASUBTYPE_SIPR, WAVE_FORMAT_UNKNOWN, 8000, extra.data(), extra.size()) };
        CHECK_EQ(LavUnitAudioAccess::SetMediaType(audio, &sipr), S_OK);
        CHECK_EQ(LavUnitAudioAccess::CodecId(audio), AV_CODEC_ID_SIPR);
        const BYTE shortRa[16U]{};
        int consumed{ 0 };
        HRESULT hrDeliver{ S_OK };
        CHECK_EQ(LavUnitAudioAccess::Decode(audio, shortRa, 16, consumed, &hrDeliver), S_FALSE);
        std::vector<BYTE> superframe(145U, 0);
        const std::vector<BYTE> paddedSuper{ padded(superframe) };
        consumed = 0;
        hrDeliver = S_OK;
        const HRESULT siprHr{ LavUnitAudioAccess::Decode(audio, paddedSuper.data(), 145, consumed, &hrDeliver) };
        CHECK(siprHr != S_FALSE);
        if (SUCCEEDED(siprHr))
        {
            CHECK_EQ(consumed, 145);
        }
    }

    {
        CLAVAudio audio(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        AVChannelLayout wide{};
        av_channel_layout_from_mask(&wide, AV_CH_LAYOUT_7POINT1_WIDE);
        CHECK_EQ(LavUnitAudioAccess::CheckChannelLayoutConformity(audio, &wide), S_FALSE);
        av_channel_layout_uninit(&wide);
        AVChannelLayout extraWide{};
        av_channel_layout_from_mask(&extraWide, LAV_CH_LAYOUT_7POINT1_EXTRAWIDE);
        CHECK_EQ(LavUnitAudioAccess::CheckChannelLayoutConformity(audio, &extraWide), S_FALSE);
        av_channel_layout_uninit(&extraWide);
        AVChannelLayout native{};
        av_channel_layout_default(&native, 8);
        CHECK_EQ(LavUnitAudioAccess::CheckChannelLayoutConformity(audio, &native), S_FALSE);
        av_channel_layout_uninit(&native);
    }

    {
        CLAVAudio audio(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        CHECK_EQ(audio.SetRuntimeConfig(TRUE), S_OK);
        CHECK_EQ(audio.SetSampleFormat(SampleFormat_24, TRUE), S_OK);
        CHECK_EQ(audio.SetExpandMono(TRUE), S_OK);
        BufferDetails mono{};
        mono.sfFormat = SampleFormat_24;
        mono.nSamples = 1U;
        mono.wBitsPerSample = 24;
        mono.dwSamplesPerSec = 48000;
        av_channel_layout_default(&mono.layout, 1);
        const BYTE sample[3U]{ 0x11, 0x22, 0x33 };
        CHECK(SUCCEEDED(mono.bBuffer->SetSize(3)));
        std::memcpy(mono.bBuffer->Ptr(), sample, 3);
        CHECK_EQ(LavUnitAudioAccess::PostProcess(audio, &mono), S_OK);
        CHECK_EQ(mono.layout.nb_channels, 2);
    }

    {
        CLAVAudio audio(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        CHECK_EQ(audio.SetRuntimeConfig(TRUE), S_OK);
        CHECK_EQ(audio.SetMixingEnabled(TRUE), S_OK);
        CHECK_EQ(audio.SetMixingLayout(static_cast<DWORD>(AV_CH_LAYOUT_STEREO)), S_OK);
        BufferDetails five{};
        five.sfFormat = SampleFormat_24;
        five.nSamples = 1U;
        five.wBitsPerSample = 24;
        five.dwSamplesPerSec = 48000;
        av_channel_layout_from_mask(&five.layout, AV_CH_LAYOUT_5POINT1);
        const BYTE samples[18U]{ 1, 0, 0, 2, 0, 0, 3, 0, 0, 4, 0, 0, 5, 0, 0, 6, 0, 0 };
        CHECK(SUCCEEDED(five.bBuffer->SetSize(sizeof(samples))));
        std::memcpy(five.bBuffer->Ptr(), samples, sizeof(samples));
        CHECK_EQ(LavUnitAudioAccess::PostProcess(audio, &five), S_OK);
        CHECK_EQ(five.layout.nb_channels, 2);
    }

    {
        CLAVAudio audio(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        CHECK_EQ(audio.SetRuntimeConfig(TRUE), S_OK);
        CHECK_EQ(audio.SetOutputStandardLayout(TRUE), S_OK);
        BufferDetails unspec{};
        unspec.sfFormat = SampleFormat_16;
        unspec.nSamples = 1U;
        unspec.wBitsPerSample = 16;
        unspec.dwSamplesPerSec = 48000;
        unspec.layout.order = AV_CHANNEL_ORDER_UNSPEC;
        unspec.layout.nb_channels = 2;
        const std::int16_t samples[2U]{ 1, 2 };
        CHECK(SUCCEEDED(unspec.bBuffer->SetSize(sizeof(samples))));
        std::memcpy(unspec.bBuffer->Ptr(), samples, sizeof(samples));
        CHECK_EQ(LavUnitAudioAccess::PostProcess(audio, &unspec), S_OK);
    }

    {
        CLAVAudio thd(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        HRESULT hrDeliver{ S_OK };
        constexpr int kFirstTrueHdAu{ 80 };
        CHECK(SUCCEEDED(LavUnitAudioAccess::BitstreamTrueHD(thd, kTrueHdFrames.data(), kFirstTrueHdAu, &hrDeliver)));
        const DWORD afterFirst{ LavUnitAudioAccess::BitstreamOutput(thd).GetCount() };
        CHECK(afterFirst > 0U);
        if (kTrueHdFrames.size() > static_cast<std::size_t>(kFirstTrueHdAu + 8))
        {
            CHECK(SUCCEEDED(LavUnitAudioAccess::BitstreamTrueHD(thd, kTrueHdFrames.data() + kFirstTrueHdAu,
                                                                static_cast<int>(kTrueHdFrames.size()) - kFirstTrueHdAu,
                                                                &hrDeliver)));
            CHECK(LavUnitAudioAccess::BitstreamOutput(thd).GetCount() >= afterFirst);
        }
    }

    {
        std::array<BYTE, 769U> odd{};
        std::memcpy(odd.data(), kEac3Frame.data(), kEac3Frame.size());
        CLAVAudio eac3(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        CHECK_EQ(LavUnitAudioAccess::BufferEAC3Frame(eac3, odd.data(), 769), S_OK);
        CHECK_EQ(LavUnitAudioAccess::EmitEAC3Group(eac3), S_OK);
        CHECK(LavUnitAudioAccess::BitstreamOutput(eac3).GetCount() >= 8U);
    }

    {
        const std::array<BYTE, 84U> au0{{
            0x40, 0x28, 0xFF, 0xD8, 0xF8, 0x72, 0x6F, 0xBA, 0x00, 0x50, 0xA0, 0x01, 0xB7, 0x52, 0x00, 0x00, 0x00, 0x00,
            0x8C, 0x7F, 0x10, 0x14, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x34, 0x28, 0x20, 0x17, 0xF1, 0xEA,
            0x00, 0x00, 0x01, 0x10, 0x00, 0x00, 0x3C, 0x7A, 0x80, 0x00, 0x00, 0x02, 0x10, 0x80, 0x00, 0x00, 0x00, 0x06,
            0xD5, 0x04, 0x09, 0x00, 0x02, 0x06, 0x40, 0x00, 0x81, 0x00, 0x00, 0x48, 0x80, 0x63, 0xA8, 0xE8, 0x04, 0x00,
            0x00, 0x0C, 0x75, 0x1D, 0x00, 0x80, 0x00, 0x01, 0x00, 0x00, 0xC5, 0x9C }};
        std::array<BYTE, 84U> matched{ au0 };
        matched[2U] = 0x00;
        matched[3U] = 0x00;
        std::array<BYTE, 84U> jumped{ au0 };
        jumped[2U] = 0x00;
        jumped[3U] = 0x00;
        jumped[36U] = 0x02;
        jumped[37U] = 0x80;

        CLAVAudio matchedThd(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        HRESULT hrDeliver{ S_OK };
        CHECK(SUCCEEDED(LavUnitAudioAccess::BitstreamTrueHD(matchedThd, au0.data(), static_cast<int>(au0.size()),
                                                            &hrDeliver)));
        CHECK_EQ(LavUnitAudioAccess::TrueHDPaddingDebt(matchedThd), 0);
        CHECK(SUCCEEDED(LavUnitAudioAccess::BitstreamTrueHD(matchedThd, matched.data(), static_cast<int>(matched.size()),
                                                            &hrDeliver)));
        CHECK_EQ(LavUnitAudioAccess::TrueHDPaddingDebt(matchedThd), 0);

        CLAVAudio jumpedThd(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        CHECK(SUCCEEDED(LavUnitAudioAccess::BitstreamTrueHD(jumpedThd, au0.data(), static_cast<int>(au0.size()),
                                                            &hrDeliver)));
        CHECK(SUCCEEDED(LavUnitAudioAccess::BitstreamTrueHD(jumpedThd, jumped.data(), static_cast<int>(jumped.size()),
                                                            &hrDeliver)));
        CHECK(LavUnitAudioAccess::TrueHDPaddingDebt(jumpedThd) > 0);
    }

    {
        std::array<BYTE, 86U> extAu0{{
            0x40, 0x2B, 0xFF, 0xD8, 0xF8, 0x72, 0x6F, 0xBA, 0x00, 0x50, 0xA0, 0x01, 0xB7, 0x52, 0x00, 0x00, 0x00, 0x00,
            0x8C, 0x7F, 0x10, 0x14, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x00, 0x28, 0x00, 0x00, 0x20, 0x17,
            0xF1, 0xEA, 0x00, 0x00, 0x01, 0x10, 0x00, 0x00, 0x3C, 0x7A, 0x80, 0x00, 0x00, 0x02, 0x10, 0x80, 0x00, 0x00,
            0x00, 0x06, 0xD5, 0x04, 0x09, 0x00, 0x02, 0x06, 0x40, 0x00, 0x81, 0x00, 0x00, 0x48, 0x80, 0x63, 0xA8, 0xE8,
            0x04, 0x00, 0x00, 0x0C, 0x75, 0x1D, 0x00, 0x80, 0x00, 0x01, 0x00, 0x00, 0xC5, 0x9C }};
        std::array<BYTE, 86U> extJumped{ extAu0 };
        extJumped[2U] = 0x00;
        extJumped[3U] = 0x00;
        extJumped[38U] = 0x02;
        extJumped[39U] = 0x80;

        CLAVAudio extThd(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        HRESULT hrDeliver{ S_OK };
        CHECK(SUCCEEDED(LavUnitAudioAccess::BitstreamTrueHD(extThd, extAu0.data(), static_cast<int>(extAu0.size()),
                                                            &hrDeliver)));
        CHECK(SUCCEEDED(LavUnitAudioAccess::BitstreamTrueHD(extThd, extJumped.data(), static_cast<int>(extJumped.size()),
                                                            &hrDeliver)));
        CHECK(LavUnitAudioAccess::TrueHDPaddingDebt(extThd) > 0);
    }
}

LAV_TEST(audiopost, leftover_eac3_dts_mix_and_realaudio)
{
    HRESULT phr{ S_OK };

    {
        CLAVAudio audio(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        std::array<BYTE, 768U> reserved{ kEac3Frame };
        reserved[4U] = static_cast<BYTE>(reserved[4U] | 0xC0U);
        CHECK_EQ(LavUnitAudioAccess::BufferEAC3Frame(audio, reserved.data(), static_cast<int>(reserved.size())), S_OK);
        CHECK(LavUnitAudioAccess::BitstreamOutput(audio).GetCount() >= 24576U);
    }

    {
        CLAVAudio dts(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        LavUnitAudioAccess::SetCodecId(dts, AV_CODEC_ID_DTS);
        LavUnitAudioAccess::BitstreamParser(dts).m_dwSamples = 512;
        LavUnitAudioAccess::BitstreamParser(dts).m_dwSampleRate = 96000;
        CHECK_EQ(LavUnitAudioAccess::EmitSilentBitstreamPeriod(dts), S_FALSE);
        CHECK_EQ(LavUnitAudioAccess::BitstreamOutput(dts).GetCount(), 0U);
    }

    {
        CLAVAudio dts(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        CHECK_EQ(dts.SetRuntimeConfig(TRUE), S_OK);
        const CMediaType dtsMt{ compressed_wave_type(MEDIASUBTYPE_DTS, WAVE_FORMAT_UNKNOWN, 48000, nullptr, 0U) };
        CHECK_EQ(LavUnitAudioAccess::SetMediaType(dts, &dtsMt), S_OK);
        CHECK_EQ(dts.SetBitstreamConfig(Bitstream_DTSHD, TRUE), S_OK);
        CHECK_EQ(dts.SetDTSHDFraming(FALSE), S_OK);
        BitWriter hdWriter;
        hdWriter.write(0x64, 8);
        hdWriter.write(0x58, 8);
        hdWriter.write(0x20, 8);
        hdWriter.write(0x25, 8);
        hdWriter.write(0, 8);
        hdWriter.write(0, 2);
        hdWriter.write(0, 1);
        hdWriter.write(16, 8);
        hdWriter.write(64, 16);
        hdWriter.write(1, 1);
        hdWriter.write(0, 2);
        hdWriter.write(0, 3);
        hdWriter.write(0, 1);
        hdWriter.write(0, 3);
        hdWriter.write(0, 3);
        hdWriter.write(0, 1);
        hdWriter.write(0, 1);
        hdWriter.write(64, 16);
        hdWriter.write(0, 9);
        hdWriter.write(0, 3);
        hdWriter.write(0, 1);
        hdWriter.write(0, 1);
        hdWriter.write(0, 1);
        hdWriter.write(16, 5);
        hdWriter.write(12, 4);
        hdWriter.write(1, 8);
        hdWriter.write(0, 1);
        hdWriter.rbsp_trailing();
        std::vector<BYTE> hd{ 0x00, 0x00 };
        hd.insert(hd.end(), hdWriter.bytes().begin(), hdWriter.bytes().end());
        hd.resize(hd.size() + 64U, 0);
        const std::vector<BYTE> hdPad{ padded(hd) };
        CHECK_EQ(LavUnitAudioAccess::BitstreamParser(dts).Parse(AV_CODEC_ID_DTS, const_cast<BYTE *>(hdPad.data()),
                                                                static_cast<DWORD>(hd.size())),
                 S_OK);
        CHECK_EQ(static_cast<int>(LavUnitAudioAccess::GetDTSHDBitstreamMode(dts)), 1);
        AVCodecContext *ctx{ LavUnitAudioAccess::MutableCodecContext(dts) };
        CHECK(ctx != nullptr);
        if (ctx)
        {
            ctx->profile = AV_PROFILE_DTS_HD_HRA;
        }
        CHECK_EQ(static_cast<int>(LavUnitAudioAccess::GetDTSHDBitstreamMode(dts)), 2);
    }

    {
        CLAVAudio audio(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        CHECK_EQ(audio.SetRuntimeConfig(TRUE), S_OK);
        CHECK_EQ(audio.SetSampleFormat(SampleFormat_16, TRUE), S_OK);
        CHECK_EQ(audio.SetSampleFormat(SampleFormat_32, TRUE), S_OK);
        CHECK_EQ(audio.SetSampleFormat(SampleFormat_24, FALSE), S_OK);
        BufferDetails trunc{};
        trunc.sfFormat = SampleFormat_32;
        trunc.nSamples = 1U;
        trunc.wBitsPerSample = 24;
        trunc.dwSamplesPerSec = 48000;
        av_channel_layout_default(&trunc.layout, 2);
        const BYTE s32[8U]{ 0x00, 0x34, 0x12, 0x00, 0x00, 0x78, 0x56, 0x00 };
        CHECK(SUCCEEDED(trunc.bBuffer->SetSize(sizeof(s32))));
        std::memcpy(trunc.bBuffer->Ptr(), s32, sizeof(s32));
        CHECK_EQ(LavUnitAudioAccess::Truncate32Buffer(audio, &trunc), S_FALSE);
        CHECK_EQ(trunc.sfFormat, SampleFormat_32);
        CHECK_EQ(trunc.bBuffer->GetCount(), 8U);
    }

    {
        CLAVAudio audio(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        CHECK_EQ(audio.SetRuntimeConfig(TRUE), S_OK);
        CHECK_EQ(audio.SetSampleFormat(SampleFormat_FP32, TRUE), S_OK);
        CHECK_EQ(audio.SetMixingEnabled(TRUE), S_OK);
        CHECK_EQ(audio.SetMixingFlags(0), S_OK);
        CHECK_EQ(audio.SetMixingLevels(0, 0, 10000), S_OK);
        const float lfeLoud[6U]{ 0.0f, 0.0f, 0.0f, 0.25f, 0.0f, 0.0f };

        CHECK_EQ(audio.SetMixingLayout(static_cast<DWORD>(AV_CH_LAYOUT_STEREO)), S_OK);
        BufferDetails stereoLfe{};
        stereoLfe.sfFormat = SampleFormat_FP32;
        stereoLfe.nSamples = 1U;
        stereoLfe.wBitsPerSample = 32;
        stereoLfe.dwSamplesPerSec = 48000;
        av_channel_layout_from_mask(&stereoLfe.layout, AV_CH_LAYOUT_5POINT1);
        CHECK(SUCCEEDED(stereoLfe.bBuffer->SetSize(sizeof(lfeLoud))));
        std::memcpy(stereoLfe.bBuffer->Ptr(), lfeLoud, sizeof(lfeLoud));
        CHECK_EQ(LavUnitAudioAccess::PostProcess(audio, &stereoLfe), S_OK);
        const float stereoLeft{ std::fabs(*reinterpret_cast<const float *>(stereoLfe.bBuffer->Ptr())) };
        CHECK_EQ(stereoLfe.layout.nb_channels, 2);
        CHECK(std::fabs(stereoLeft - 0.25f) < 0.02f);

        CHECK_EQ(audio.SetMixingLayout(static_cast<DWORD>(AV_CH_LAYOUT_MONO)), S_OK);
        BufferDetails monoLfe{};
        monoLfe.sfFormat = SampleFormat_FP32;
        monoLfe.nSamples = 1U;
        monoLfe.wBitsPerSample = 32;
        monoLfe.dwSamplesPerSec = 48000;
        av_channel_layout_from_mask(&monoLfe.layout, AV_CH_LAYOUT_5POINT1);
        CHECK(SUCCEEDED(monoLfe.bBuffer->SetSize(sizeof(lfeLoud))));
        std::memcpy(monoLfe.bBuffer->Ptr(), lfeLoud, sizeof(lfeLoud));
        CHECK_EQ(LavUnitAudioAccess::PostProcess(audio, &monoLfe), S_OK);
        const float monoSample{ std::fabs(*reinterpret_cast<const float *>(monoLfe.bBuffer->Ptr())) };
        CHECK_EQ(monoLfe.layout.nb_channels, 1);
        CHECK(std::fabs(monoSample - 0.25f) < 0.02f);
    }

    {
        CLAVAudio audio(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        CHECK_EQ(audio.SetRuntimeConfig(TRUE), S_OK);
        const CMediaType sowt{ audio_wave_type(MEDIASUBTYPE_PCM_SOWT) };
        CHECK_EQ(LavUnitAudioAccess::SetMediaType(audio, &sowt), S_OK);
        std::vector<BYTE> ra{ make_realaudio_v4() };
        ra[65U] = 0x00;
        ra[66U] = 0x00;
        ra[67U] = 0x00;
        ra[68U] = 0xFF;
        CHECK_EQ(LavUnitAudioAccess::ParseRealAudioHeader(audio, ra.data(), ra.size()), S_OK);
        const AVCodecContext *ctx{ LavUnitAudioAccess::CodecContext(audio) };
        CHECK(ctx != nullptr);
        if (ctx)
        {
            CHECK_EQ(ctx->extradata_size, static_cast<int>(ra.size() - 69U));
        }
    }

    {
        CLAVAudio dtsAudio(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        CHECK_EQ(dtsAudio.SetRuntimeConfig(TRUE), S_OK);
        CHECK_EQ(dtsAudio.SetFormatConfiguration(Codec_DTS, FALSE), S_OK);
        CHECK_EQ(dtsAudio.SetAllowRawSPDIFInput(TRUE), S_OK);
        const CMediaType pcm{ audio_wave_type(MEDIASUBTYPE_PCM) };
        CHECK_EQ(LavUnitAudioAccess::SetMediaType(dtsAudio, &pcm), S_OK);
        CHECK_EQ(LavUnitAudioAccess::FindDTSInPCM(dtsAudio), FALSE);
        GrowableArray<BYTE> &buf{ LavUnitAudioAccess::Buffer(dtsAudio) };
        for (int i{ 0 }; i < 4; ++i)
        {
            CHECK(SUCCEEDED(buf.Append(kDtsCoreFrame.data(), static_cast<DWORD>(kDtsCoreFrame.size()))));
        }
        LavUnitAudioAccess::ProcessBuffer(dtsAudio, nullptr, FALSE);
        CHECK_EQ(LavUnitAudioAccess::FindDTSInPCM(dtsAudio), FALSE);
        CHECK_EQ(LavUnitAudioAccess::CodecId(dtsAudio), AV_CODEC_ID_PCM_S16LE);
    }

    {
        CLAVAudio mpeg(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        CHECK_EQ(mpeg.SetRuntimeConfig(TRUE), S_OK);
        const CMediaType mt{ mpeg_audio_type(MEDIASUBTYPE_MPEG1AudioPayload, WAVE_FORMAT_MPEG, 48000) };
        CHECK_EQ(LavUnitAudioAccess::SetMediaType(mpeg, &mt), S_OK);
        GrowableArray<BYTE> &buf{ LavUnitAudioAccess::Buffer(mpeg) };
        std::vector<BYTE> junk(64U, 0x11);
        CHECK(SUCCEEDED(buf.Append(junk.data(), static_cast<DWORD>(junk.size()))));
        CHECK_EQ(LavUnitAudioAccess::ResyncMPEGAudio(mpeg), S_FALSE);
        CHECK_EQ(buf.GetCount(), static_cast<DWORD>(junk.size()));

        std::vector<BYTE> frame(384U, 0);
        frame[0U] = 0xFF;
        frame[1U] = 0xFD;
        frame[2U] = 0x84;
        frame[3U] = 0x00;
        CHECK(SUCCEEDED(buf.Append(frame.data(), static_cast<DWORD>(frame.size()))));
        CHECK(SUCCEEDED(buf.Append(frame.data(), static_cast<DWORD>(frame.size()))));
        CHECK_EQ(LavUnitAudioAccess::ResyncMPEGAudio(mpeg), S_OK);
        CHECK_EQ(buf.GetCount(), static_cast<DWORD>((frame.size() * 2U)));
        CHECK_EQ(buf.Ptr()[0U], 0xFF);
        CHECK_EQ(buf.Ptr()[1U], 0xFD);
    }
}

LAV_TEST(audiopost, leftover_expand_mix_mat_and_headers)
{
    HRESULT phr{ S_OK };

    {
        CLAVAudio audio(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        CHECK_EQ(audio.SetRuntimeConfig(TRUE), S_OK);
        CHECK_EQ(audio.SetSampleFormat(SampleFormat_16, TRUE), S_OK);
        CHECK_EQ(audio.SetExpandMono(TRUE), S_OK);
        BufferDetails mono{};
        mono.sfFormat = SampleFormat_16;
        mono.nSamples = 1U;
        mono.wBitsPerSample = 16;
        mono.dwSamplesPerSec = 48000;
        av_channel_layout_default(&mono.layout, 1);
        const std::int16_t sample{ 1000 };
        CHECK(SUCCEEDED(mono.bBuffer->SetSize(sizeof(sample))));
        std::memcpy(mono.bBuffer->Ptr(), &sample, sizeof(sample));
        CHECK_EQ(LavUnitAudioAccess::PostProcess(audio, &mono), S_OK);
        CHECK_EQ(mono.layout.nb_channels, 2);
        const std::int16_t *expanded{ reinterpret_cast<const std::int16_t *>(mono.bBuffer->Ptr()) };
        CHECK(expanded[0U] < 1000);
        CHECK(expanded[0U] > 600);
        CHECK_EQ(expanded[0U], expanded[1U]);
    }

    {
        CLAVAudio audio(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        CHECK_EQ(audio.SetRuntimeConfig(TRUE), S_OK);
        CHECK_EQ(audio.SetSampleFormat(SampleFormat_16, TRUE), S_OK);
        CHECK_EQ(audio.SetExpand61(TRUE), S_OK);
        BufferDetails six{};
        six.sfFormat = SampleFormat_16;
        six.nSamples = 1U;
        six.wBitsPerSample = 16;
        six.dwSamplesPerSec = 48000;
        av_channel_layout_from_mask(&six.layout, AV_CH_LAYOUT_6POINT1_BACK);
        const std::int16_t samples[7U]{ 1, 2, 3, 4, 5, 6, 1000 };
        CHECK(SUCCEEDED(six.bBuffer->SetSize(sizeof(samples))));
        std::memcpy(six.bBuffer->Ptr(), samples, sizeof(samples));
        CHECK_EQ(LavUnitAudioAccess::PostProcess(audio, &six), S_OK);
        CHECK_EQ(six.layout.nb_channels, 8);
        const std::int16_t *out{ reinterpret_cast<const std::int16_t *>(six.bBuffer->Ptr()) };
        CHECK(out[4U] < 1000);
        CHECK(out[4U] > 600);
        CHECK_EQ(out[4U], out[5U]);
        CHECK_EQ(out[6U], 5);
        CHECK_EQ(out[7U], 6);
    }

    {
        CLAVAudio audio(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        CHECK_EQ(audio.SetRuntimeConfig(TRUE), S_OK);
        CHECK_EQ(audio.SetSampleFormat(SampleFormat_16, TRUE), S_OK);
        CHECK_EQ(audio.SetOutputStandardLayout(TRUE), S_OK);
        BufferDetails bc{};
        bc.sfFormat = SampleFormat_16;
        bc.nSamples = 1U;
        bc.wBitsPerSample = 16;
        bc.dwSamplesPerSec = 48000;
        av_channel_layout_from_mask(&bc.layout, LAV_CH_LAYOUT_5POINT1_BC);
        const std::int16_t samples[6U]{ 1, 2, 3, 4, 1000, 0 };
        CHECK(SUCCEEDED(bc.bBuffer->SetSize(sizeof(samples))));
        std::memcpy(bc.bBuffer->Ptr(), samples, sizeof(samples));
        CHECK_EQ(LavUnitAudioAccess::PostProcess(audio, &bc), S_OK);
        CHECK_EQ(bc.layout.nb_channels, 6);
        const std::int16_t *out{ reinterpret_cast<const std::int16_t *>(bc.bBuffer->Ptr()) };
        CHECK(out[4U] < 1000);
        CHECK(out[4U] > 600);
        CHECK_EQ(out[4U], out[5U]);
    }

    {
        CLAVAudio audio(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        CHECK_EQ(audio.SetRuntimeConfig(TRUE), S_OK);
        CHECK_EQ(audio.SetSampleFormat(SampleFormat_16, TRUE), S_OK);
        CHECK_EQ(audio.SetOutputStandardLayout(TRUE), S_OK);
        BufferDetails quad{};
        quad.sfFormat = SampleFormat_16;
        quad.nSamples = 1U;
        quad.wBitsPerSample = 16;
        quad.dwSamplesPerSec = 48000;
        av_channel_layout_from_mask(&quad.layout, AV_CH_LAYOUT_QUAD);
        const std::int16_t samples[4U]{ 1, 2, 3, 4 };
        CHECK(SUCCEEDED(quad.bBuffer->SetSize(sizeof(samples))));
        std::memcpy(quad.bBuffer->Ptr(), samples, sizeof(samples));
        CHECK_EQ(LavUnitAudioAccess::PostProcess(audio, &quad), S_OK);
        CHECK_EQ(quad.layout.nb_channels, 6);
        const std::int16_t *out{ reinterpret_cast<const std::int16_t *>(quad.bBuffer->Ptr()) };
        CHECK_EQ(out[0U], 1);
        CHECK_EQ(out[1U], 2);
        CHECK_EQ(out[2U], 0);
        CHECK_EQ(out[3U], 0);
        CHECK_EQ(out[4U], 3);
        CHECK_EQ(out[5U], 4);

        BufferDetails twoone{};
        twoone.sfFormat = SampleFormat_16;
        twoone.nSamples = 1U;
        twoone.wBitsPerSample = 16;
        twoone.dwSamplesPerSec = 48000;
        av_channel_layout_from_mask(&twoone.layout, AV_CH_LAYOUT_2POINT1);
        const std::int16_t twooneSamples[3U]{ 10, 20, 30 };
        CHECK(SUCCEEDED(twoone.bBuffer->SetSize(sizeof(twooneSamples))));
        std::memcpy(twoone.bBuffer->Ptr(), twooneSamples, sizeof(twooneSamples));
        CHECK_EQ(LavUnitAudioAccess::PostProcess(audio, &twoone), S_OK);
        CHECK_EQ(twoone.layout.nb_channels, 6);
        const std::int16_t *twooneOut{ reinterpret_cast<const std::int16_t *>(twoone.bBuffer->Ptr()) };
        CHECK_EQ(twooneOut[0U], 10);
        CHECK_EQ(twooneOut[1U], 20);
        CHECK_EQ(twooneOut[3U], 30);

        BufferDetails five0{};
        five0.sfFormat = SampleFormat_16;
        five0.nSamples = 1U;
        five0.wBitsPerSample = 16;
        five0.dwSamplesPerSec = 48000;
        av_channel_layout_from_mask(&five0.layout, AV_CH_LAYOUT_5POINT0);
        const std::int16_t fiveSamples[5U]{ 1, 2, 3, 4, 5 };
        CHECK(SUCCEEDED(five0.bBuffer->SetSize(sizeof(fiveSamples))));
        std::memcpy(five0.bBuffer->Ptr(), fiveSamples, sizeof(fiveSamples));
        CHECK_EQ(LavUnitAudioAccess::PostProcess(audio, &five0), S_OK);
        CHECK_EQ(five0.layout.nb_channels, 6);
        const std::int16_t *fiveOut{ reinterpret_cast<const std::int16_t *>(five0.bBuffer->Ptr()) };
        CHECK_EQ(fiveOut[3U], 0);
        CHECK_EQ(fiveOut[4U], 4);
        CHECK_EQ(fiveOut[5U], 5);
    }

    {
        CLAVAudio audio(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        CHECK_EQ(audio.SetRuntimeConfig(TRUE), S_OK);
        CHECK_EQ(audio.SetSampleFormat(SampleFormat_FP32, TRUE), S_OK);
        CHECK_EQ(audio.SetMixingEnabled(TRUE), S_OK);
        CHECK_EQ(audio.SetMixingLayout(static_cast<DWORD>(AV_CH_LAYOUT_STEREO)), S_OK);
        CHECK_EQ(audio.SetMixingFlags(0), S_OK);
        const float surround[6U]{ 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f };

        CHECK_EQ(audio.SetMixingLevels(0, 10000, 0), S_OK);
        BufferDetails loud{};
        loud.sfFormat = SampleFormat_FP32;
        loud.nSamples = 1U;
        loud.wBitsPerSample = 32;
        loud.dwSamplesPerSec = 48000;
        av_channel_layout_from_mask(&loud.layout, AV_CH_LAYOUT_5POINT1);
        CHECK(SUCCEEDED(loud.bBuffer->SetSize(sizeof(surround))));
        std::memcpy(loud.bBuffer->Ptr(), surround, sizeof(surround));
        CHECK_EQ(LavUnitAudioAccess::PostProcess(audio, &loud), S_OK);
        const float loudLeft{ std::fabs(*reinterpret_cast<const float *>(loud.bBuffer->Ptr())) };

        CHECK_EQ(audio.SetMixingLevels(0, 0, 0), S_OK);
        BufferDetails quiet{};
        quiet.sfFormat = SampleFormat_FP32;
        quiet.nSamples = 1U;
        quiet.wBitsPerSample = 32;
        quiet.dwSamplesPerSec = 48000;
        av_channel_layout_from_mask(&quiet.layout, AV_CH_LAYOUT_5POINT1);
        CHECK(SUCCEEDED(quiet.bBuffer->SetSize(sizeof(surround))));
        std::memcpy(quiet.bBuffer->Ptr(), surround, sizeof(surround));
        CHECK_EQ(LavUnitAudioAccess::PostProcess(audio, &quiet), S_OK);
        const float quietLeft{ std::fabs(*reinterpret_cast<const float *>(quiet.bBuffer->Ptr())) };
        CHECK(loudLeft > quietLeft);
    }

    {
        CLAVAudio audio(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        CHECK_EQ(audio.SetRuntimeConfig(TRUE), S_OK);
        CHECK_EQ(audio.SetSampleFormat(SampleFormat_16, TRUE), S_OK);
        CHECK_EQ(audio.SetMixingEnabled(TRUE), S_OK);
        CHECK_EQ(audio.SetMixingLayout(static_cast<DWORD>(AV_CH_LAYOUT_5POINT1)), S_OK);
        CHECK_EQ(audio.SetMixingFlags(0), S_OK);
        BufferDetails stereo{};
        stereo.sfFormat = SampleFormat_16;
        stereo.nSamples = 1U;
        stereo.wBitsPerSample = 16;
        stereo.dwSamplesPerSec = 48000;
        av_channel_layout_default(&stereo.layout, 2);
        const std::int16_t samples[2U]{ 10, -10 };
        CHECK(SUCCEEDED(stereo.bBuffer->SetSize(sizeof(samples))));
        std::memcpy(stereo.bBuffer->Ptr(), samples, sizeof(samples));
        CHECK_EQ(LavUnitAudioAccess::PostProcess(audio, &stereo), S_OK);
        CHECK_EQ(stereo.layout.nb_channels, 6);
    }

    {
        CLAVAudio audio(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        CHECK_EQ(audio.SetRuntimeConfig(TRUE), S_OK);
        CHECK_EQ(audio.SetBitstreamConfig(Bitstream_DTSHD, TRUE), S_OK);
        LavUnitAudioAccess::SetDtsHdHrMode(audio);
        const CMediaType hr{ LavUnitAudioAccess::CreateBitstreamMediaType(audio, AV_CODEC_ID_DTS, 48000) };
        const WAVEFORMATEX *wfex{ reinterpret_cast<const WAVEFORMATEX *>(hr.Format()) };
        CHECK(wfex != nullptr);
        if (wfex)
        {
            CHECK_EQ(wfex->nSamplesPerSec, 192000U);
            CHECK_EQ(wfex->nChannels, 2);
        }
    }

    {
        CLAVAudio dts(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        CHECK_EQ(dts.SetRuntimeConfig(TRUE), S_OK);
        LavUnitAudioAccess::SetCodecId(dts, AV_CODEC_ID_DTS);
        LavUnitAudioAccess::SetDtsHdMode(dts);
        LavUnitAudioAccess::BitstreamParser(dts).m_dwSamples = 512;
        LavUnitAudioAccess::BitstreamParser(dts).m_dwSampleRate = 48000;
        CHECK_EQ(LavUnitAudioAccess::EmitSilentBitstreamPeriod(dts), S_OK);
        CHECK_EQ(LavUnitAudioAccess::BitstreamOutput(dts).GetCount(), 32768U);
        const BYTE *ma{ LavUnitAudioAccess::BitstreamOutput(dts).Ptr() };
        CHECK_EQ(ma[4U], 0x11);
        CHECK_EQ(ma[5U], 0x04);

        LavUnitAudioAccess::SetDtsHdHrMode(dts);
        LavUnitAudioAccess::BitstreamParser(dts).m_dwSamples = 512;
        LavUnitAudioAccess::BitstreamParser(dts).m_dwSampleRate = 48000;
        CHECK_EQ(LavUnitAudioAccess::EmitSilentBitstreamPeriod(dts), S_OK);
        CHECK_EQ(LavUnitAudioAccess::BitstreamOutput(dts).GetCount(), 8192U);
        const BYTE *hr{ LavUnitAudioAccess::BitstreamOutput(dts).Ptr() };
        CHECK_EQ(hr[4U], 0x11);
        CHECK_EQ(hr[5U], 0x02);
    }

    {
        CLAVAudio thd(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        CHECK_EQ(thd.SetRuntimeConfig(TRUE), S_OK);
        LavUnitAudioAccess::SetCodecId(thd, AV_CODEC_ID_TRUEHD);
        CHECK_EQ(LavUnitAudioAccess::EmitSilentBitstreamPeriod(thd), S_OK);
        const BYTE *mat{ LavUnitAudioAccess::BitstreamOutput(thd).Ptr() };
        CHECK_EQ(LavUnitAudioAccess::BitstreamOutput(thd).GetCount(), 61440U);
        CHECK_EQ(mat[30716U], 0xC3);
        CHECK_EQ(mat[30717U], 0xC1);
        CHECK_EQ(mat[30718U], 0x42);
        CHECK_EQ(mat[30719U], 0x49);
        CHECK_EQ(mat[61416U], 0xC3);
        CHECK_EQ(mat[61417U], 0xC2);
        CHECK_EQ(mat[61418U], 0xC0);
        CHECK_EQ(mat[61419U], 0xC4);
    }

    {
        CLAVAudio audio(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        CHECK_EQ(audio.SetRuntimeConfig(TRUE), S_OK);
        const CMediaType sowt{ audio_wave_type(MEDIASUBTYPE_PCM_SOWT) };
        CHECK_EQ(LavUnitAudioAccess::SetMediaType(audio, &sowt), S_OK);
        std::vector<BYTE> ra{ make_realaudio_v4() };
        ra.resize(30U);
        CHECK_EQ(LavUnitAudioAccess::ParseRealAudioHeader(audio, ra.data(), ra.size()), VFW_E_UNSUPPORTED_AUDIO);
    }

    {
        CLAVAudio audio(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        CHECK_EQ(audio.SetRuntimeConfig(TRUE), S_OK);
        std::vector<BYTE> ra{ make_realaudio_v4() };
        ra[44U] = 0;
        ra[45U] = 94;
        const CMediaType cook{ compressed_wave_type(MEDIASUBTYPE_COOK, WAVE_FORMAT_UNKNOWN, 48000, ra.data(), ra.size()) };
        CHECK_EQ(LavUnitAudioAccess::SetMediaType(audio, &cook), VFW_E_UNSUPPORTED_AUDIO);
    }

    {
        CLAVAudio audio(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        const CMediaType mt{ LavUnitAudioAccess::CreateMediaType(audio, SampleFormat_32, 48000, 2, 3, 24) };
        const WAVEFORMATEXTENSIBLE *wfex{ reinterpret_cast<const WAVEFORMATEXTENSIBLE *>(mt.Format()) };
        CHECK(wfex != nullptr);
        if (wfex)
        {
            CHECK_EQ(wfex->Format.wBitsPerSample, 32);
            CHECK_EQ(wfex->Samples.wValidBitsPerSample, 24);
        }
    }

    {
        std::vector<BYTE> huge(30000U, 0);
        std::memcpy(huge.data(), kEac3Frame.data(), kEac3Frame.size());
        CLAVAudio eac3(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        CHECK_EQ(LavUnitAudioAccess::BufferEAC3Frame(eac3, huge.data(), static_cast<int>(huge.size())), S_OK);
        CHECK_EQ(LavUnitAudioAccess::BitstreamOutput(eac3).GetCount(), 0U);
    }

    {
        CBitstreamParser parser;
        BitWriter hdWriter;
        hdWriter.write(0x64, 8);
        hdWriter.write(0x58, 8);
        hdWriter.write(0x20, 8);
        hdWriter.write(0x25, 8);
        hdWriter.write(0, 8);
        hdWriter.write(0, 2);
        hdWriter.write(0, 1);
        hdWriter.write(16, 8);
        hdWriter.write(64, 16);
        hdWriter.write(1, 1);
        hdWriter.write(0, 2);
        hdWriter.write(0, 3);
        hdWriter.write(0, 1);
        hdWriter.write(0, 3);
        hdWriter.write(0, 3);
        hdWriter.write(0, 1);
        hdWriter.write(0, 1);
        hdWriter.write(64, 16);
        hdWriter.write(0, 9);
        hdWriter.write(0, 3);
        hdWriter.write(0, 1);
        hdWriter.write(0, 1);
        hdWriter.write(0, 1);
        hdWriter.write(16, 5);
        hdWriter.write(12, 4);
        hdWriter.write(1, 8);
        hdWriter.write(0, 1);
        hdWriter.rbsp_trailing();
        std::vector<BYTE> hd{ 0x00, 0x00 };
        hd.insert(hd.end(), hdWriter.bytes().begin(), hdWriter.bytes().end());
        hd.resize(hd.size() + 64U, 0);
        const std::vector<BYTE> hdPad{ padded(hd) };
        CHECK_EQ(parser.Parse(AV_CODEC_ID_DTS, const_cast<BYTE *>(hdPad.data()), static_cast<DWORD>(hd.size())), S_OK);
        CHECK_EQ(parser.m_bDTSHD, TRUE);
        std::vector<BYTE> corePad(kDtsCoreFrame.begin(), kDtsCoreFrame.end());
        corePad.resize(kDtsCoreFrame.size() + kPad, 0);
        CHECK_EQ(parser.Parse(AV_CODEC_ID_DTS, corePad.data(), static_cast<DWORD>(kDtsCoreFrame.size())), S_OK);
        CHECK_EQ(parser.m_bDTSHD, TRUE);
    }

    {
        const std::array<BYTE, 84U> au0{{
            0x40, 0x28, 0xFF, 0xD8, 0xF8, 0x72, 0x6F, 0xBA, 0x00, 0x50, 0xA0, 0x01, 0xB7, 0x52, 0x00, 0x00, 0x00, 0x00,
            0x8C, 0x7F, 0x10, 0x14, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x34, 0x28, 0x20, 0x17, 0xF1, 0xEA,
            0x00, 0x00, 0x01, 0x10, 0x00, 0x00, 0x3C, 0x7A, 0x80, 0x00, 0x00, 0x02, 0x10, 0x80, 0x00, 0x00, 0x00, 0x06,
            0xD5, 0x04, 0x09, 0x00, 0x02, 0x06, 0x40, 0x00, 0x81, 0x00, 0x00, 0x48, 0x80, 0x63, 0xA8, 0xE8, 0x04, 0x00,
            0x00, 0x0C, 0x75, 0x1D, 0x00, 0x80, 0x00, 0x01, 0x00, 0x00, 0xC5, 0x9C }};
        std::array<BYTE, 84U> jumped{ au0 };
        jumped[2U] = 0x00;
        jumped[3U] = 0x00;
        jumped[36U] = 0x02;
        jumped[37U] = 0x80;
        std::array<BYTE, 84U> repay{ au0 };
        repay[2U] = 0x00;
        repay[3U] = 0x28;

        CLAVAudio thd(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        HRESULT hrDeliver{ S_OK };
        CHECK(SUCCEEDED(LavUnitAudioAccess::BitstreamTrueHD(thd, au0.data(), static_cast<int>(au0.size()), &hrDeliver)));
        CHECK(SUCCEEDED(
            LavUnitAudioAccess::BitstreamTrueHD(thd, jumped.data(), static_cast<int>(jumped.size()), &hrDeliver)));
        const int debtAfterJump{ LavUnitAudioAccess::TrueHDPaddingDebt(thd) };
        CHECK(debtAfterJump > 0);
        CHECK(SUCCEEDED(LavUnitAudioAccess::BitstreamTrueHD(thd, repay.data(), static_cast<int>(repay.size()), &hrDeliver)));
        CHECK(LavUnitAudioAccess::TrueHDPaddingDebt(thd) < debtAfterJump);
    }

    {
        CLAVAudio audio(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        CHECK_EQ(audio.SetRuntimeConfig(TRUE), S_OK);
        CHECK_EQ(audio.SetSampleFormat(SampleFormat_16, TRUE), S_OK);
        CHECK_EQ(audio.SetExpand61(TRUE), S_OK);
        BufferDetails six{};
        six.sfFormat = SampleFormat_16;
        six.nSamples = 1U;
        six.wBitsPerSample = 16;
        six.dwSamplesPerSec = 48000;
        av_channel_layout_from_mask(&six.layout, AV_CH_LAYOUT_6POINT1);
        const std::int16_t samples[7U]{ 1, 2, 3, 4, 1000, 6, 7 };
        CHECK(SUCCEEDED(six.bBuffer->SetSize(sizeof(samples))));
        std::memcpy(six.bBuffer->Ptr(), samples, sizeof(samples));
        CHECK_EQ(LavUnitAudioAccess::PostProcess(audio, &six), S_OK);
        CHECK_EQ(six.layout.nb_channels, 8);
        const std::int16_t *out{ reinterpret_cast<const std::int16_t *>(six.bBuffer->Ptr()) };
        CHECK(out[4U] < 1000);
        CHECK(out[4U] > 600);
        CHECK_EQ(out[4U], out[5U]);
        CHECK_EQ(out[6U], 6);
        CHECK_EQ(out[7U], 7);
    }

    {
        const std::array<BYTE, 84U> au0{{
            0x40, 0x28, 0xFF, 0xD8, 0xF8, 0x72, 0x6F, 0xBA, 0x00, 0x50, 0xA0, 0x01, 0xB7, 0x52, 0x00, 0x00, 0x00, 0x00,
            0x8C, 0x7F, 0x10, 0x14, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x34, 0x28, 0x20, 0x17, 0xF1, 0xEA,
            0x00, 0x00, 0x01, 0x10, 0x00, 0x00, 0x3C, 0x7A, 0x80, 0x00, 0x00, 0x02, 0x10, 0x80, 0x00, 0x00, 0x00, 0x06,
            0xD5, 0x04, 0x09, 0x00, 0x02, 0x06, 0x40, 0x00, 0x81, 0x00, 0x00, 0x48, 0x80, 0x63, 0xA8, 0xE8, 0x04, 0x00,
            0x00, 0x0C, 0x75, 0x1D, 0x00, 0x80, 0x00, 0x01, 0x00, 0x00, 0xC5, 0x9C }};
        std::array<BYTE, 84U> matched{ au0 };
        matched[2U] = 0x00;
        matched[3U] = 0x00;

        CLAVAudio thd(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        HRESULT hrDeliver{ S_OK };
        CHECK(SUCCEEDED(LavUnitAudioAccess::BitstreamTrueHD(thd, au0.data(), static_cast<int>(au0.size()), &hrDeliver)));
        const DWORD afterFirst{ LavUnitAudioAccess::BitstreamOutput(thd).GetCount() };
        CHECK(SUCCEEDED(LavUnitAudioAccess::BitstreamTrueHD(thd, matched.data(), static_cast<int>(matched.size()),
                                                            &hrDeliver)));
        CHECK((LavUnitAudioAccess::BitstreamOutput(thd).GetCount() - afterFirst) > static_cast<DWORD>(matched.size()));
        CHECK_EQ(LavUnitAudioAccess::TrueHDPaddingDebt(thd), 0);

        std::array<BYTE, 84U> au96{ au0 };
        au96[8U] = 0x10;
        CLAVAudio thd96(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        CHECK(SUCCEEDED(LavUnitAudioAccess::BitstreamTrueHD(thd96, au96.data(), static_cast<int>(au96.size()), &hrDeliver)));
        CHECK_EQ(LavUnitAudioAccess::TrueHDRatebits(thd96), 1);
    }

    {
        CLAVAudio sowt8(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        CHECK_EQ(sowt8.SetRuntimeConfig(TRUE), S_OK);
        CMediaType sowt{ audio_wave_type(MEDIASUBTYPE_PCM_SOWT) };
        WAVEFORMATEX *wfex{ reinterpret_cast<WAVEFORMATEX *>(sowt.Format()) };
        wfex->wBitsPerSample = 8;
        wfex->nBlockAlign = 2;
        wfex->nAvgBytesPerSec = 96000;
        CHECK_EQ(LavUnitAudioAccess::SetMediaType(sowt8, &sowt), S_OK);
        CHECK_EQ(LavUnitAudioAccess::CodecId(sowt8), AV_CODEC_ID_PCM_S8);
        const BYTE samples[8U]{ 0x80, 0x90, 0x10, 0x20, 0x7F, 0x00, 0xFF, 0x01 };
        int consumed{ 0 };
        HRESULT hrDeliver{ S_OK };
        CHECK(SUCCEEDED(LavUnitAudioAccess::Decode(sowt8, samples, 8, consumed, &hrDeliver)));
        CHECK(LavUnitAudioAccess::OutputQueue(sowt8).nSamples > 0U);
    }

    {
        CLAVAudio twos8(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        CHECK_EQ(twos8.SetRuntimeConfig(TRUE), S_OK);
        CMediaType twos{ audio_wave_type(MEDIASUBTYPE_PCM_TWOS) };
        WAVEFORMATEX *wfex{ reinterpret_cast<WAVEFORMATEX *>(twos.Format()) };
        wfex->wBitsPerSample = 8;
        wfex->nBlockAlign = 2;
        wfex->nAvgBytesPerSec = 96000;
        CHECK_EQ(LavUnitAudioAccess::SetMediaType(twos8, &twos), S_OK);
        CHECK_EQ(LavUnitAudioAccess::CodecId(twos8), AV_CODEC_ID_PCM_S8);
    }

    {
        CLAVAudio audio(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        CHECK_EQ(audio.SetRuntimeConfig(TRUE), S_OK);
        CHECK_EQ(audio.SetSampleFormat(SampleFormat_16, TRUE), S_OK);
        CHECK_EQ(audio.SetOutputStandardLayout(TRUE), S_OK);
        CHECK_EQ(audio.SetExpand61(FALSE), S_OK);
        BufferDetails sixWide{};
        sixWide.sfFormat = SampleFormat_16;
        sixWide.nSamples = 1U;
        sixWide.wBitsPerSample = 16;
        sixWide.dwSamplesPerSec = 48000;
        av_channel_layout_from_mask(&sixWide.layout, LAV_CH_LAYOUT_5POINT1_WIDE | AV_CH_BACK_CENTER);
        const std::int16_t samples[7U]{ 1, 2, 3, 4, 5, 6, 7 };
        CHECK(SUCCEEDED(sixWide.bBuffer->SetSize(sizeof(samples))));
        std::memcpy(sixWide.bBuffer->Ptr(), samples, sizeof(samples));
        CHECK_EQ(LavUnitAudioAccess::PostProcess(audio, &sixWide), S_OK);
        CHECK_EQ(sixWide.layout.nb_channels, 7);
        CHECK_EQ(sixWide.layout.u.mask, static_cast<std::uint64_t>(AV_CH_LAYOUT_6POINT1_BACK));
        const std::int16_t *out{ reinterpret_cast<const std::int16_t *>(sixWide.bBuffer->Ptr()) };
        CHECK_EQ(out[0U], 1);
        CHECK_EQ(out[1U], 2);
        CHECK_EQ(out[2U], 3);
        CHECK_EQ(out[3U], 4);
        CHECK_EQ(out[4U], 5);
        CHECK_EQ(out[5U], 6);
        CHECK_EQ(out[6U], 7);
    }

    {
        CLAVAudio audio(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        CHECK_EQ(audio.SetRuntimeConfig(TRUE), S_OK);
        CHECK_EQ(audio.SetSampleFormat(SampleFormat_16, TRUE), S_OK);
        BufferDetails blank{};
        blank.sfFormat = SampleFormat_16;
        blank.nSamples = 1U;
        blank.wBitsPerSample = 16;
        blank.dwSamplesPerSec = 48000;
        blank.layout.order = AV_CHANNEL_ORDER_NATIVE;
        blank.layout.nb_channels = 2;
        blank.layout.u.mask = 0;
        const std::int16_t samples[2U]{ 11, -11 };
        CHECK(SUCCEEDED(blank.bBuffer->SetSize(sizeof(samples))));
        std::memcpy(blank.bBuffer->Ptr(), samples, sizeof(samples));
        CHECK_EQ(LavUnitAudioAccess::PostProcess(audio, &blank), S_OK);
        CHECK_EQ(blank.layout.nb_channels, 2);
        CHECK_EQ(blank.layout.u.mask, static_cast<std::uint64_t>(AV_CH_LAYOUT_STEREO));
        const std::int16_t *out{ reinterpret_cast<const std::int16_t *>(blank.bBuffer->Ptr()) };
        CHECK_EQ(out[0U], 11);
        CHECK_EQ(out[1U], -11);
    }

    {
        CLAVAudio audio(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        CHECK_EQ(audio.SetRuntimeConfig(TRUE), S_OK);
        CHECK_EQ(audio.SetSampleFormat(SampleFormat_16, TRUE), S_OK);
        BufferDetails custom{};
        custom.sfFormat = SampleFormat_16;
        custom.nSamples = 1U;
        custom.wBitsPerSample = 16;
        custom.dwSamplesPerSec = 48000;
        custom.layout.order = AV_CHANNEL_ORDER_CUSTOM;
        custom.layout.nb_channels = 2;
        const std::int16_t samples[2U]{ 7, -7 };
        CHECK(SUCCEEDED(custom.bBuffer->SetSize(sizeof(samples))));
        std::memcpy(custom.bBuffer->Ptr(), samples, sizeof(samples));
        CHECK_EQ(LavUnitAudioAccess::PostProcess(audio, &custom), S_OK);
        CHECK_EQ(custom.layout.nb_channels, 2);
        CHECK_EQ(custom.layout.u.mask, static_cast<std::uint64_t>(AV_CH_LAYOUT_STEREO));
        const std::int16_t *out{ reinterpret_cast<const std::int16_t *>(custom.bBuffer->Ptr()) };
        CHECK_EQ(out[0U], 7);
        CHECK_EQ(out[1U], -7);
    }

    {
        CLAVAudio audio(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        AVChannelLayout high{};
        av_channel_layout_from_mask(&high, AV_CH_LAYOUT_STEREO | AV_CH_TOP_SIDE_LEFT);
        CHECK_EQ(LavUnitAudioAccess::CheckChannelLayoutConformity(audio, &high), S_FALSE);
        av_channel_layout_uninit(&high);
    }

    {
        CLAVAudio audio(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        CHECK_EQ(audio.SetRuntimeConfig(TRUE), S_OK);
        CHECK_EQ(audio.SetSampleFormat(SampleFormat_16, TRUE), S_OK);
        CHECK_EQ(audio.SetOutputStandardLayout(TRUE), S_OK);
        BufferDetails twoone{};
        twoone.sfFormat = SampleFormat_16;
        twoone.nSamples = 1U;
        twoone.wBitsPerSample = 16;
        twoone.dwSamplesPerSec = 48000;
        av_channel_layout_from_mask(&twoone.layout, AV_CH_LAYOUT_2_1);
        const std::int16_t samples[3U]{ 1, 2, 1000 };
        CHECK(SUCCEEDED(twoone.bBuffer->SetSize(sizeof(samples))));
        std::memcpy(twoone.bBuffer->Ptr(), samples, sizeof(samples));
        CHECK_EQ(LavUnitAudioAccess::PostProcess(audio, &twoone), S_OK);
        CHECK_EQ(twoone.layout.nb_channels, 6);
        CHECK_EQ(twoone.layout.u.mask, static_cast<std::uint64_t>(AV_CH_LAYOUT_5POINT1));
        const std::int16_t *out{ reinterpret_cast<const std::int16_t *>(twoone.bBuffer->Ptr()) };
        CHECK_EQ(out[0U], 1);
        CHECK_EQ(out[1U], 2);
        CHECK_EQ(out[2U], 0);
        CHECK_EQ(out[3U], 0);
        CHECK(out[4U] < 1000);
        CHECK(out[4U] > 600);
        CHECK_EQ(out[4U], out[5U]);
    }

    {
        CLAVAudio audio(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        CHECK_EQ(audio.SetRuntimeConfig(TRUE), S_OK);
        CHECK_EQ(audio.SetAllowRawSPDIFInput(TRUE), S_OK);
        CMediaType many{ audio_wave_type(MEDIASUBTYPE_PCM) };
        WAVEFORMATEX *wfex{ reinterpret_cast<WAVEFORMATEX *>(many.Format()) };
        wfex->nChannels = 65;
        wfex->nBlockAlign = 130;
        wfex->nAvgBytesPerSec = 48000 * 130;
        CHECK_EQ(LavUnitAudioAccess::SetMediaType(audio, &many), VFW_E_UNSUPPORTED_AUDIO);
    }

    {
        std::vector<BYTE> extra{ make_flac_streaminfo() };
        extra[4U] = 0x00;
        const char comment[]{ "WAVEFORMATEXTENSIBLE_CHANNEL_MASK=0x4" };
        const std::uint32_t vendorLen{ 4U };
        const std::uint32_t commentLen{ static_cast<std::uint32_t>(sizeof(comment) - 1U) };
        const std::uint32_t blockSize{ 4U + vendorLen + 4U + 4U + commentLen };
        extra.push_back(static_cast<BYTE>(0x80U | 4U));
        extra.push_back(static_cast<BYTE>((blockSize >> 16) & 0xFFU));
        extra.push_back(static_cast<BYTE>((blockSize >> 8) & 0xFFU));
        extra.push_back(static_cast<BYTE>(blockSize & 0xFFU));
        extra.push_back(static_cast<BYTE>(vendorLen & 0xFFU));
        extra.push_back(static_cast<BYTE>((vendorLen >> 8) & 0xFFU));
        extra.push_back(0);
        extra.push_back(0);
        extra.push_back('l');
        extra.push_back('a');
        extra.push_back('v');
        extra.push_back('u');
        extra.push_back(1);
        extra.push_back(0);
        extra.push_back(0);
        extra.push_back(0);
        extra.push_back(static_cast<BYTE>(commentLen & 0xFFU));
        extra.push_back(static_cast<BYTE>((commentLen >> 8) & 0xFFU));
        extra.push_back(static_cast<BYTE>((commentLen >> 16) & 0xFFU));
        extra.push_back(0);
        extra.insert(extra.end(), comment, comment + commentLen);

        std::vector<BYTE> format(sizeof(WAVEFORMATEX) + extra.size(), 0);
        auto *wfex{ reinterpret_cast<WAVEFORMATEX *>(format.data()) };
        wfex->wFormatTag = WAVE_FORMAT_FLAC;
        wfex->nChannels = 2;
        wfex->nSamplesPerSec = 48000;
        wfex->wBitsPerSample = 16;
        wfex->nBlockAlign = 4;
        wfex->nAvgBytesPerSec = 192000;
        wfex->cbSize = static_cast<WORD>(extra.size());
        std::memcpy(format.data() + sizeof(WAVEFORMATEX), extra.data(), extra.size());
        CMediaType mt;
        mt.majortype = MEDIATYPE_Audio;
        mt.subtype = MEDIASUBTYPE_FLAC;
        mt.formattype = FORMAT_WaveFormatEx;
        mt.SetFormat(format.data(), static_cast<ULONG>(format.size()));
        CLAVAudio flac(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        CHECK_EQ(LavUnitAudioAccess::SetMediaType(flac, &mt), S_OK);
        const AVCodecContext *ctx{ LavUnitAudioAccess::CodecContext(flac) };
        CHECK(ctx != nullptr);
        if (ctx)
        {
            CHECK_EQ(ctx->ch_layout.nb_channels, 2);
            CHECK(ctx->ch_layout.u.mask != 0x4ULL);
        }
    }

    {
        CLAVAudio audio(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        CHECK_EQ(audio.SetRuntimeConfig(TRUE), S_OK);
        CHECK_EQ(audio.SetSampleFormat(SampleFormat_16, FALSE), S_OK);
        CHECK_EQ(audio.SetSampleFormat(SampleFormat_24, FALSE), S_OK);
        CHECK_EQ(audio.SetSampleFormat(SampleFormat_32, TRUE), S_OK);
        CHECK_EQ(audio.SetSampleFormat(SampleFormat_FP32, FALSE), S_OK);
        BufferDetails pad{};
        pad.sfFormat = SampleFormat_24;
        pad.nSamples = 1U;
        pad.wBitsPerSample = 24;
        pad.dwSamplesPerSec = 48000;
        av_channel_layout_default(&pad.layout, 2);
        const BYTE s24[6U]{ 0x11, 0x22, 0x33, 0x44, 0x55, 0x66 };
        CHECK(SUCCEEDED(pad.bBuffer->SetSize(sizeof(s24))));
        std::memcpy(pad.bBuffer->Ptr(), s24, sizeof(s24));
        CHECK_EQ(LavUnitAudioAccess::PostProcess(audio, &pad), S_OK);
        CHECK_EQ(pad.sfFormat, SampleFormat_32);
        CHECK_EQ(pad.bBuffer->GetCount(), 8U);
        CHECK_EQ(pad.bBuffer->Ptr()[0U], 0);
        CHECK_EQ(pad.bBuffer->Ptr()[1U], 0x11);
        CHECK_EQ(pad.bBuffer->Ptr()[3U], 0x33);
    }

    {
        CLAVAudio audio(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        CHECK_EQ(audio.SetRuntimeConfig(TRUE), S_OK);
        CHECK_EQ(audio.SetAllowRawSPDIFInput(TRUE), S_OK);
        WAVEFORMATEXTENSIBLE wfex{};
        wfex.Format.wFormatTag = WAVE_FORMAT_EXTENSIBLE;
        wfex.Format.nChannels = 2;
        wfex.Format.nSamplesPerSec = 48000;
        wfex.Format.wBitsPerSample = 16;
        wfex.Format.nBlockAlign = 4;
        wfex.Format.nAvgBytesPerSec = 192000;
        wfex.Format.cbSize = 22;
        wfex.Samples.wValidBitsPerSample = 16;
        wfex.dwChannelMask = 0x7U;
        wfex.SubFormat = KSDATAFORMAT_SUBTYPE_PCM;
        CMediaType mt;
        mt.majortype = MEDIATYPE_Audio;
        mt.subtype = MEDIASUBTYPE_PCM;
        mt.formattype = FORMAT_WaveFormatEx;
        mt.SetFormat(reinterpret_cast<BYTE *>(&wfex), sizeof(wfex));
        CHECK_EQ(LavUnitAudioAccess::SetMediaType(audio, &mt), S_OK);
        const AVCodecContext *ctx{ LavUnitAudioAccess::CodecContext(audio) };
        CHECK(ctx != nullptr);
        if (ctx)
        {
            CHECK_EQ(ctx->ch_layout.nb_channels, 2);
            CHECK(ctx->ch_layout.u.mask != 0x7ULL);
        }
    }

    {
        CLAVAudio audio(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        CHECK_EQ(audio.SetRuntimeConfig(TRUE), S_OK);
        CHECK_EQ(audio.SetSampleFormat(SampleFormat_U8, TRUE), S_OK);
        CHECK_EQ(audio.SetExpandMono(TRUE), S_OK);
        BufferDetails mono{};
        mono.sfFormat = SampleFormat_U8;
        mono.nSamples = 1U;
        mono.wBitsPerSample = 8;
        mono.dwSamplesPerSec = 48000;
        av_channel_layout_default(&mono.layout, 1);
        const BYTE sample{ 200 };
        CHECK(SUCCEEDED(mono.bBuffer->SetSize(1)));
        mono.bBuffer->Ptr()[0U] = sample;
        CHECK_EQ(LavUnitAudioAccess::PostProcess(audio, &mono), S_OK);
        CHECK_EQ(mono.layout.nb_channels, 2);
        CHECK_EQ(mono.bBuffer->GetCount(), 2U);
        CHECK_EQ(mono.bBuffer->Ptr()[0U], mono.bBuffer->Ptr()[1U]);
        CHECK(mono.bBuffer->Ptr()[0U] < 200);
        CHECK(mono.bBuffer->Ptr()[0U] > 128);
    }

    {
        CLAVAudio audio(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        CHECK_EQ(audio.SetRuntimeConfig(TRUE), S_OK);
        CMediaType in24{ audio_wave_type(MEDIASUBTYPE_PCM_IN24_le) };
        WAVEFORMATEX *wfex{ reinterpret_cast<WAVEFORMATEX *>(in24.Format()) };
        wfex->wBitsPerSample = 24;
        wfex->nBlockAlign = 6;
        wfex->nAvgBytesPerSec = 288000;
        CHECK_EQ(LavUnitAudioAccess::SetMediaType(audio, &in24), S_OK);
        CHECK_EQ(LavUnitAudioAccess::CodecId(audio), AV_CODEC_ID_PCM_S24LE);
        const BYTE samples[12U]{ 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88, 0x99, 0xAA, 0xBB, 0xCC };
        int consumed{ 0 };
        HRESULT hrDeliver{ S_OK };
        CHECK(SUCCEEDED(LavUnitAudioAccess::Decode(audio, samples, 12, consumed, &hrDeliver)));
        CHECK(LavUnitAudioAccess::OutputQueue(audio).nSamples > 0U);
        CHECK_EQ(LavUnitAudioAccess::OutputQueue(audio).sfFormat, SampleFormat_24);
        CHECK(LavUnitAudioAccess::OutputQueue(audio).bBuffer != nullptr);
        if (LavUnitAudioAccess::OutputQueue(audio).bBuffer)
        {
            const BYTE *out{ LavUnitAudioAccess::OutputQueue(audio).bBuffer->Ptr() };
            CHECK_EQ(out[0U], 0x11);
            CHECK_EQ(out[1U], 0x22);
            CHECK_EQ(out[2U], 0x33);
        }
    }

    {
        CLAVAudio audio(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        CHECK_EQ(audio.SetRuntimeConfig(TRUE), S_OK);
        CMediaType in32{ audio_wave_type(MEDIASUBTYPE_PCM_IN32_le) };
        WAVEFORMATEX *wfex{ reinterpret_cast<WAVEFORMATEX *>(in32.Format()) };
        wfex->wBitsPerSample = 32;
        wfex->nBlockAlign = 8;
        wfex->nAvgBytesPerSec = 384000;
        CHECK_EQ(LavUnitAudioAccess::SetMediaType(audio, &in32), S_OK);
        CHECK_EQ(LavUnitAudioAccess::CodecId(audio), AV_CODEC_ID_PCM_S32LE);
        const BYTE samples[16U]{ 0x78, 0x56, 0x34, 0x12, 0xF0, 0xDE, 0xBC, 0x9A, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66,
                                 0x77, 0x88 };
        int consumed{ 0 };
        HRESULT hrDeliver{ S_OK };
        CHECK(SUCCEEDED(LavUnitAudioAccess::Decode(audio, samples, 16, consumed, &hrDeliver)));
        CHECK(LavUnitAudioAccess::OutputQueue(audio).nSamples > 0U);
        CHECK(LavUnitAudioAccess::OutputQueue(audio).bBuffer != nullptr);
        if (LavUnitAudioAccess::OutputQueue(audio).bBuffer)
        {
            CHECK_EQ(reinterpret_cast<const std::int32_t *>(LavUnitAudioAccess::OutputQueue(audio).bBuffer->Ptr())[0U],
                     0x12345678);
        }
    }

    {
        CLAVAudio audio(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        CHECK_EQ(audio.SetRuntimeConfig(TRUE), S_OK);
        CMediaType fl32{ audio_wave_type(MEDIASUBTYPE_PCM_FL32_le) };
        WAVEFORMATEX *wfex{ reinterpret_cast<WAVEFORMATEX *>(fl32.Format()) };
        wfex->wFormatTag = WAVE_FORMAT_IEEE_FLOAT;
        wfex->wBitsPerSample = 32;
        wfex->nBlockAlign = 8;
        wfex->nAvgBytesPerSec = 384000;
        CHECK_EQ(LavUnitAudioAccess::SetMediaType(audio, &fl32), S_OK);
        CHECK_EQ(LavUnitAudioAccess::CodecId(audio), AV_CODEC_ID_PCM_F32LE);
        const BYTE samples[8U]{ 0x00, 0x00, 0x80, 0x3E, 0x00, 0x00, 0x80, 0xBE };
        int consumed{ 0 };
        HRESULT hrDeliver{ S_OK };
        CHECK(SUCCEEDED(LavUnitAudioAccess::Decode(audio, samples, 8, consumed, &hrDeliver)));
        CHECK(LavUnitAudioAccess::OutputQueue(audio).nSamples > 0U);
        CHECK(LavUnitAudioAccess::OutputQueue(audio).bBuffer != nullptr);
        if (LavUnitAudioAccess::OutputQueue(audio).bBuffer)
        {
            CHECK(std::fabs(reinterpret_cast<const float *>(LavUnitAudioAccess::OutputQueue(audio).bBuffer->Ptr())[0U] -
                            0.25f) < 0.001f);
        }
    }

    {
        CLAVAudio audio(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        CHECK_EQ(audio.SetRuntimeConfig(TRUE), S_OK);
        CMediaType uxx;
        uxx.majortype = MEDIATYPE_Audio;
        uxx.subtype = MEDIASUBTYPE_FFMPEG_AUDIO;
        uxx.formattype = FORMAT_WaveFormatExFFMPEG;
        WAVEFORMATEXFFMPEG wfexff{};
        wfexff.wfex.wFormatTag = WAVE_FORMAT_PCM;
        wfexff.wfex.nChannels = 2;
        wfexff.wfex.nSamplesPerSec = 48000;
        wfexff.wfex.wBitsPerSample = 16;
        wfexff.wfex.nBlockAlign = 4;
        wfexff.wfex.nAvgBytesPerSec = 192000;
        wfexff.nCodecId = AV_CODEC_ID_PCM_UxxLE;
        uxx.SetFormat(reinterpret_cast<BYTE *>(&wfexff), sizeof(wfexff));
        CHECK_EQ(LavUnitAudioAccess::SetMediaType(audio, &uxx), S_OK);
        CHECK_EQ(LavUnitAudioAccess::CodecId(audio), AV_CODEC_ID_PCM_U16LE);
        wfexff.wfex.wBitsPerSample = 8;
        wfexff.wfex.nBlockAlign = 2;
        wfexff.wfex.nAvgBytesPerSec = 96000;
        wfexff.nCodecId = AV_CODEC_ID_PCM_UxxBE;
        uxx.SetFormat(reinterpret_cast<BYTE *>(&wfexff), sizeof(wfexff));
        CHECK_EQ(LavUnitAudioAccess::SetMediaType(audio, &uxx), S_OK);
        CHECK_EQ(LavUnitAudioAccess::CodecId(audio), AV_CODEC_ID_PCM_U8);
        wfexff.wfex.wBitsPerSample = 16;
        wfexff.wfex.nBlockAlign = 4;
        wfexff.wfex.nAvgBytesPerSec = 192000;
        wfexff.nCodecId = AV_CODEC_ID_PCM_UxxBE;
        uxx.SetFormat(reinterpret_cast<BYTE *>(&wfexff), sizeof(wfexff));
        CHECK_EQ(LavUnitAudioAccess::SetMediaType(audio, &uxx), S_OK);
        CHECK_EQ(LavUnitAudioAccess::CodecId(audio), AV_CODEC_ID_PCM_U16BE);
    }

    {
        CLAVAudio audio(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        CHECK_EQ(audio.SetRuntimeConfig(TRUE), S_OK);
        const CMediaType hiRate{ LavUnitAudioAccess::CreateMediaType(audio, SampleFormat_16, 96000, 2, 3, 16) };
        CHECK(hiRate.pbFormat != nullptr);
        if (hiRate.pbFormat)
        {
            const WAVEFORMATEX *wfex{ reinterpret_cast<const WAVEFORMATEX *>(hiRate.pbFormat) };
            CHECK_EQ(wfex->wFormatTag, WAVE_FORMAT_EXTENSIBLE);
            CHECK_EQ(wfex->nSamplesPerSec, 96000U);
        }
        const CMediaType customStereo{ LavUnitAudioAccess::CreateMediaType(audio, SampleFormat_16, 48000, 2, 0x30, 16) };
        CHECK(customStereo.pbFormat != nullptr);
        if (customStereo.pbFormat)
        {
            const WAVEFORMATEXTENSIBLE *wfex{ reinterpret_cast<const WAVEFORMATEXTENSIBLE *>(customStereo.pbFormat) };
            CHECK_EQ(wfex->Format.wFormatTag, WAVE_FORMAT_EXTENSIBLE);
            CHECK_EQ(wfex->dwChannelMask, 0x30U);
        }
        const CMediaType bits24{ LavUnitAudioAccess::CreateMediaType(audio, SampleFormat_24, 48000, 2, 3, 24) };
        CHECK(bits24.pbFormat != nullptr);
        if (bits24.pbFormat)
        {
            const WAVEFORMATEXTENSIBLE *wfex{ reinterpret_cast<const WAVEFORMATEXTENSIBLE *>(bits24.pbFormat) };
            CHECK_EQ(wfex->Format.wFormatTag, WAVE_FORMAT_EXTENSIBLE);
            CHECK_EQ(wfex->Samples.wValidBitsPerSample, 24);
        }
        const CMediaType customMono{ LavUnitAudioAccess::CreateMediaType(audio, SampleFormat_16, 48000, 1,
                                                                        SPEAKER_FRONT_LEFT, 16) };
        CHECK(customMono.pbFormat != nullptr);
        if (customMono.pbFormat)
        {
            const WAVEFORMATEXTENSIBLE *wfex{ reinterpret_cast<const WAVEFORMATEXTENSIBLE *>(customMono.pbFormat) };
            CHECK_EQ(wfex->Format.wFormatTag, WAVE_FORMAT_EXTENSIBLE);
            CHECK_EQ(wfex->dwChannelMask, static_cast<DWORD>(SPEAKER_FRONT_LEFT));
        }
        const CMediaType clamped24{ LavUnitAudioAccess::CreateMediaType(audio, SampleFormat_24, 48000, 2, 3, 16) };
        CHECK(clamped24.pbFormat != nullptr);
        if (clamped24.pbFormat)
        {
            const WAVEFORMATEXTENSIBLE *wfex{ reinterpret_cast<const WAVEFORMATEXTENSIBLE *>(clamped24.pbFormat) };
            CHECK_EQ(wfex->Format.wFormatTag, WAVE_FORMAT_EXTENSIBLE);
            CHECK_EQ(wfex->Samples.wValidBitsPerSample, 24);
        }
        const CMediaType promoted{ LavUnitAudioAccess::CreateMediaType(audio, SampleFormat_16, 48000, 2, 3, 24) };
        CHECK(promoted.pbFormat != nullptr);
        if (promoted.pbFormat)
        {
            const WAVEFORMATEX *wfex{ reinterpret_cast<const WAVEFORMATEX *>(promoted.pbFormat) };
            CHECK_EQ(wfex->wBitsPerSample, 24);
        }
        const CMediaType stdPcm{ LavUnitAudioAccess::CreateMediaType(audio, SampleFormat_16, 48000, 2,
                                                                    static_cast<DWORD>(KSAUDIO_SPEAKER_STEREO), 16) };
        CHECK(stdPcm.pbFormat != nullptr);
        if (stdPcm.pbFormat)
        {
            const WAVEFORMATEX *wfex{ reinterpret_cast<const WAVEFORMATEX *>(stdPcm.pbFormat) };
            CHECK_EQ(wfex->wFormatTag, static_cast<WORD>(WAVE_FORMAT_PCM));
            CHECK_EQ(wfex->nChannels, 2);
            CHECK_EQ(wfex->wBitsPerSample, 16);
        }
        const CMediaType stdMono{ LavUnitAudioAccess::CreateMediaType(audio, SampleFormat_16, 48000, 1,
                                                                     static_cast<DWORD>(KSAUDIO_SPEAKER_MONO), 16) };
        CHECK(stdMono.pbFormat != nullptr);
        if (stdMono.pbFormat)
        {
            const WAVEFORMATEX *wfex{ reinterpret_cast<const WAVEFORMATEX *>(stdMono.pbFormat) };
            CHECK_EQ(wfex->wFormatTag, static_cast<WORD>(WAVE_FORMAT_PCM));
            CHECK_EQ(wfex->nChannels, 1);
        }
        const CMediaType stdFloat{ LavUnitAudioAccess::CreateMediaType(audio, SampleFormat_FP32, 48000, 2,
                                                                      static_cast<DWORD>(KSAUDIO_SPEAKER_STEREO), 32) };
        CHECK(stdFloat.pbFormat != nullptr);
        if (stdFloat.pbFormat)
        {
            const WAVEFORMATEX *wfex{ reinterpret_cast<const WAVEFORMATEX *>(stdFloat.pbFormat) };
            CHECK_EQ(wfex->wFormatTag, static_cast<WORD>(WAVE_FORMAT_IEEE_FLOAT));
            CHECK_EQ(wfex->wBitsPerSample, 32);
        }
        const CMediaType clamped32{ LavUnitAudioAccess::CreateMediaType(audio, SampleFormat_32, 48000, 2, 3, 16) };
        CHECK(clamped32.pbFormat != nullptr);
        if (clamped32.pbFormat)
        {
            const WAVEFORMATEXTENSIBLE *wfex{ reinterpret_cast<const WAVEFORMATEXTENSIBLE *>(clamped32.pbFormat) };
            CHECK_EQ(wfex->Format.wFormatTag, WAVE_FORMAT_EXTENSIBLE);
            CHECK_EQ(wfex->Format.wBitsPerSample, 32);
            CHECK_EQ(wfex->Samples.wValidBitsPerSample, 24);
        }
        WAVEFORMATEX_HDMV_LPCM bd96{};
        bd96.nSamplesPerSec = 96000;
        bd96.wBitsPerSample = 24;
        bd96.channel_conf = 9;
        bd96.cbSize = 1;
        BYTE bd96Header[4U]{};
        LavUnitAudioAccess::CreateBDLPCMHeader(audio, bd96Header, &bd96);
        CHECK_EQ(bd96Header[2U], 0x94);
        CHECK_EQ(bd96Header[3U], 0xC0);
        WAVEFORMATEX_HDMV_LPCM bd192{};
        bd192.nSamplesPerSec = 192000;
        bd192.wBitsPerSample = 20;
        bd192.channel_conf = 3;
        bd192.cbSize = 1;
        BYTE bd192Header[4U]{};
        LavUnitAudioAccess::CreateBDLPCMHeader(audio, bd192Header, &bd192);
        CHECK_EQ(bd192Header[2U], 0x35);
        CHECK_EQ(bd192Header[3U], 0x80);
        WAVEFORMATEX dvd44{};
        dvd44.nSamplesPerSec = 44100;
        dvd44.wBitsPerSample = 20;
        dvd44.nChannels = 2;
        BYTE dvd44Header[3U]{};
        LavUnitAudioAccess::CreateDVDLPCMHeader(audio, dvd44Header, &dvd44);
        CHECK_EQ(dvd44Header[1U], 0x61);
        WAVEFORMATEX dvd32{};
        dvd32.nSamplesPerSec = 32000;
        dvd32.wBitsPerSample = 24;
        dvd32.nChannels = 1;
        BYTE dvd32Header[3U]{};
        LavUnitAudioAccess::CreateDVDLPCMHeader(audio, dvd32Header, &dvd32);
        CHECK_EQ(dvd32Header[1U], 0xB0);
        CHECK_EQ(audio.SetSampleFormat(static_cast<LAVAudioSampleFormat>(-1), TRUE), E_FAIL);
        CHECK_EQ(audio.SetSampleFormat(SampleFormat_NB, TRUE), E_FAIL);
        CHECK_EQ(audio.SetSampleFormat(SampleFormat_24, FALSE), S_OK);
        CHECK_EQ(audio.SetSampleFormat(SampleFormat_FP32, TRUE), S_OK);
        int fallbackBits{ 24 };
        CHECK_EQ(LavUnitAudioAccess::BestAvailable(audio, SampleFormat_24, &fallbackBits), SampleFormat_FP32);
        CHECK_EQ(fallbackBits, 32);
        CHECK_EQ(audio.SetSampleFormat(SampleFormat_24, TRUE), S_OK);
        CHECK_EQ(audio.SetSampleFormat(SampleFormat_32, FALSE), S_OK);
        CHECK_EQ(LavUnitAudioAccess::BestAvailable(audio, SampleFormat_32), SampleFormat_FP32);
        CHECK_EQ(audio.SetSampleFormat(SampleFormat_32, TRUE), S_OK);
        CHECK_EQ(audio.SetSampleFormat(SampleFormat_U8, FALSE), S_OK);
        CHECK_EQ(LavUnitAudioAccess::BestAvailable(audio, SampleFormat_U8), SampleFormat_16);
        CHECK_EQ(audio.SetSampleFormat(SampleFormat_U8, TRUE), S_OK);
        std::vector<BYTE> raV6{ make_realaudio_v4() };
        raV6[5U] = 6;
        CHECK_EQ(LavUnitAudioAccess::ParseRealAudioHeader(audio, raV6.data(), raV6.size()), VFW_E_UNSUPPORTED_AUDIO);
    }

    {
        CLAVAudio audio(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        CHECK_EQ(audio.SetRuntimeConfig(TRUE), S_OK);
        CHECK_EQ(audio.EnableVolumeStats(), S_OK);
        BufferDetails silent;
        silent.sfFormat = SampleFormat_16;
        silent.nSamples = 2U;
        silent.wBitsPerSample = 16;
        silent.dwSamplesPerSec = 48000;
        av_channel_layout_default(&silent.layout, 2);
        const std::int16_t silentSamples[]{ 0, 0, 0, 0 };
        CHECK(SUCCEEDED(silent.bBuffer->SetSize(sizeof(silentSamples))));
        std::memcpy(silent.bBuffer->Ptr(), silentSamples, sizeof(silentSamples));
        for (int sample{ 0 }; sample < 10; ++sample)
        {
            CHECK_EQ(LavUnitAudioAccess::PostProcess(audio, &silent), S_OK);
        }
        CHECK(LavUnitAudioAccess::VolumeAverage(audio, 0U) < -90.0f);
        CHECK_EQ(audio.DisableVolumeStats(), S_OK);
    }

    {
        CLAVAudio audio(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        CHECK_EQ(audio.SetRuntimeConfig(TRUE), S_OK);
        CHECK_EQ(audio.SetSampleFormat(SampleFormat_32, TRUE), S_OK);
        CHECK_EQ(audio.SetExpandMono(TRUE), S_OK);
        BufferDetails mono{};
        mono.sfFormat = SampleFormat_32;
        mono.nSamples = 1U;
        mono.wBitsPerSample = 32;
        mono.dwSamplesPerSec = 48000;
        av_channel_layout_default(&mono.layout, 1);
        const std::int32_t sample{ 0x40000000 };
        CHECK(SUCCEEDED(mono.bBuffer->SetSize(sizeof(sample))));
        std::memcpy(mono.bBuffer->Ptr(), &sample, sizeof(sample));
        CHECK_EQ(LavUnitAudioAccess::PostProcess(audio, &mono), S_OK);
        CHECK_EQ(mono.layout.nb_channels, 2);
        const std::int32_t *expanded{ reinterpret_cast<const std::int32_t *>(mono.bBuffer->Ptr()) };
        CHECK_EQ(expanded[0U], expanded[1U]);
        CHECK(expanded[0U] > 0);
        CHECK(expanded[0U] < sample);
    }

    {
        CLAVAudio audio(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        CHECK_EQ(audio.SetRuntimeConfig(TRUE), S_OK);
        CHECK_EQ(audio.SetSampleFormat(SampleFormat_16, TRUE), S_OK);
        BufferDetails nativeZero{};
        nativeZero.sfFormat = SampleFormat_16;
        nativeZero.nSamples = 1U;
        nativeZero.wBitsPerSample = 16;
        nativeZero.dwSamplesPerSec = 48000;
        nativeZero.layout.order = AV_CHANNEL_ORDER_NATIVE;
        nativeZero.layout.nb_channels = 2;
        nativeZero.layout.u.mask = 0;
        const std::int16_t stereoSamples[2U]{ 11, -11 };
        CHECK(SUCCEEDED(nativeZero.bBuffer->SetSize(sizeof(stereoSamples))));
        std::memcpy(nativeZero.bBuffer->Ptr(), stereoSamples, sizeof(stereoSamples));
        CHECK_EQ(LavUnitAudioAccess::PostProcess(audio, &nativeZero), S_OK);
        CHECK_EQ(nativeZero.layout.u.mask, static_cast<std::uint64_t>(AV_CH_LAYOUT_STEREO));

        BufferDetails nine{};
        nine.sfFormat = SampleFormat_16;
        nine.nSamples = 1U;
        nine.wBitsPerSample = 16;
        nine.dwSamplesPerSec = 48000;
        nine.layout.order = AV_CHANNEL_ORDER_UNSPEC;
        nine.layout.nb_channels = 9;
        const std::int16_t nineSamples[9U]{ 1, 2, 3, 4, 5, 6, 7, 8, 9 };
        CHECK(SUCCEEDED(nine.bBuffer->SetSize(sizeof(nineSamples))));
        std::memcpy(nine.bBuffer->Ptr(), nineSamples, sizeof(nineSamples));
        CHECK_EQ(LavUnitAudioAccess::PostProcess(audio, &nine), S_OK);
        CHECK_EQ(nine.layout.order, AV_CHANNEL_ORDER_UNSPEC);
        CHECK_EQ(nine.layout.nb_channels, 9);

        AVChannelLayout highMask{};
        highMask.order = AV_CHANNEL_ORDER_NATIVE;
        highMask.nb_channels = 6;
        highMask.u.mask = (1ULL << 32) | AV_CH_LAYOUT_5POINT1;
        CHECK_EQ(LavUnitAudioAccess::CheckChannelLayoutConformity(audio, &highMask), S_FALSE);
        av_channel_layout_uninit(&highMask);
    }

    {
        CLAVAudio audio(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        CHECK_EQ(audio.SetRuntimeConfig(TRUE), S_OK);
        CHECK_EQ(audio.SetSampleFormat(SampleFormat_16, TRUE), S_OK);
        CHECK_EQ(audio.SetSuppressFormatChanges(TRUE), S_OK);
        BufferDetails first{};
        first.sfFormat = SampleFormat_16;
        first.nSamples = 1U;
        first.wBitsPerSample = 16;
        first.dwSamplesPerSec = 48000;
        av_channel_layout_from_mask(&first.layout, AV_CH_LAYOUT_5POINT1);
        const std::int16_t firstSamples[6U]{ 1, 2, 3, 4, 5, 6 };
        CHECK(SUCCEEDED(first.bBuffer->SetSize(sizeof(firstSamples))));
        std::memcpy(first.bBuffer->Ptr(), firstSamples, sizeof(firstSamples));
        CHECK_EQ(LavUnitAudioAccess::PostProcess(audio, &first), S_OK);
        BufferDetails changed{};
        changed.sfFormat = SampleFormat_16;
        changed.nSamples = 1U;
        changed.wBitsPerSample = 16;
        changed.dwSamplesPerSec = 48000;
        av_channel_layout_from_mask(&changed.layout, AV_CH_LAYOUT_5POINT1_BACK);
        const std::int16_t changedSamples[6U]{ 1, 2, 3, 4, 5, 6 };
        CHECK(SUCCEEDED(changed.bBuffer->SetSize(sizeof(changedSamples))));
        std::memcpy(changed.bBuffer->Ptr(), changedSamples, sizeof(changedSamples));
        CHECK_EQ(LavUnitAudioAccess::PostProcess(audio, &changed), S_OK);
        CHECK_EQ(changed.layout.u.mask, static_cast<std::uint64_t>(AV_CH_LAYOUT_5POINT1));
        CHECK_EQ(audio.SetSuppressFormatChanges(FALSE), S_OK);
    }
}

LAV_TEST(audiopost, remaining_gap_u8p_and_side_data)
{
    HRESULT phr{ S_OK };
    {
        CLAVAudio audio(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        CHECK_EQ(audio.SetRuntimeConfig(TRUE), S_OK);
        CMediaType planar;
        planar.majortype = MEDIATYPE_Audio;
        planar.subtype = MEDIASUBTYPE_FFMPEG_AUDIO;
        planar.formattype = FORMAT_WaveFormatExFFMPEG;
        WAVEFORMATEXFFMPEG wfexff{};
        wfexff.wfex.wFormatTag = WAVE_FORMAT_PCM;
        wfexff.wfex.nChannels = 2;
        wfexff.wfex.nSamplesPerSec = 48000;
        wfexff.wfex.wBitsPerSample = 8;
        wfexff.wfex.nBlockAlign = 2;
        wfexff.wfex.nAvgBytesPerSec = 96000;
        wfexff.nCodecId = AV_CODEC_ID_PCM_S8_PLANAR;
        planar.SetFormat(reinterpret_cast<BYTE *>(&wfexff), sizeof(wfexff));
        CHECK_EQ(LavUnitAudioAccess::SetMediaType(audio, &planar), S_OK);
        CHECK_EQ(LavUnitAudioAccess::CodecId(audio), AV_CODEC_ID_PCM_S8_PLANAR);
        const BYTE samples[4U]{ 0x00, 0x10, 0x20, 0x30 };
        int consumed{ 0 };
        HRESULT hrDeliver{ S_OK };
        CHECK(SUCCEEDED(LavUnitAudioAccess::Decode(audio, samples, 4, consumed, &hrDeliver)));
        CHECK(LavUnitAudioAccess::OutputQueue(audio).nSamples > 0U);
        CHECK_EQ(LavUnitAudioAccess::OutputQueue(audio).sfFormat, SampleFormat_U8);
        CHECK(LavUnitAudioAccess::OutputQueue(audio).bBuffer != nullptr);
        if (LavUnitAudioAccess::OutputQueue(audio).bBuffer)
        {
            const BYTE *out{ LavUnitAudioAccess::OutputQueue(audio).bBuffer->Ptr() };
            CHECK_EQ(out[0U], 0x80);
            CHECK_EQ(out[1U], 0xA0);
            CHECK_EQ(out[2U], 0x90);
            CHECK_EQ(out[3U], 0xB0);
        }
    }

    {
        CLAVAudio audio(nullptr, &phr);
        CHECK(SUCCEEDED(phr));
        CHECK_EQ(audio.SetRuntimeConfig(TRUE), S_OK);
        const CMediaType pcm{ audio_wave_type(MEDIASUBTYPE_PCM_SOWT) };
        CHECK_EQ(LavUnitAudioAccess::SetMediaType(audio, &pcm), S_OK);
        const BYTE samples[8U]{ 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88 };
        StubAllocator alloc(&phr);
        BYTE sampleBuf[8U]{};
        TestMediaSampleSideData sample(&alloc, &phr, sampleBuf, 8);
        AVPacketSideData side{};
        std::array<BYTE, 10U> skip{};
        side.type = AV_PKT_DATA_SKIP_SAMPLES;
        side.data = skip.data();
        side.size = 10;
        MediaSideDataFFMpeg ff{};
        ff.side_data = &side;
        ff.side_data_elems = 1;
        CHECK_EQ(sample.SetSideData(IID_MediaSideDataFFMpeg, reinterpret_cast<const BYTE *>(&ff), sizeof(ff)), S_OK);
        int consumed{ 0 };
        HRESULT hrDeliver{ S_OK };
        CHECK(SUCCEEDED(
            LavUnitAudioAccess::DecodeSample(audio, samples, 8, consumed, &hrDeliver, &sample)));
        CHECK(LavUnitAudioAccess::OutputQueue(audio).nSamples > 0U);

        TestMediaSampleSideData badSample(&alloc, &phr, sampleBuf, 8);
        const BYTE tiny[2U]{ 1, 2 };
        CHECK_EQ(badSample.SetSideData(IID_MediaSideDataFFMpeg, tiny, 2), S_OK);
        consumed = 0;
        hrDeliver = S_OK;
        CHECK(SUCCEEDED(
            LavUnitAudioAccess::DecodeSample(audio, samples, 8, consumed, &hrDeliver, &badSample)));
        CHECK(LavUnitAudioAccess::OutputQueue(audio).nSamples > 0U);
    }
}

