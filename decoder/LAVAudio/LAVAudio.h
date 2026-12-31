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

#pragma once

#include "BaseTrayIcon.h"
#include "BitstreamParser.h"
#include "FloatingAverage.h"
#include "ISpecifyPropertyPages2.h"
#include "LAVAudioSettings.h"
#include "Media.h"
#include "PostProcessor.h"

#include <array>
#include <cstddef>
#include <cstdint>


//////////////////// Configuration //////////////////////////

// Buffer Size for decoded PCM: 1s of 192kHz 32-bit with 8 channels
// 192000 (Samples) * 4 (Bytes per Sample) * 8 (channels)
#define LAV_AUDIO_BUFFER_SIZE 6144000

// Maximum Durations (in reference time)
// 10ms (DTS has 10.6667 ms samples, don't want to queue them up)
#define PCM_BUFFER_MAX_DURATION 100000
// 6ms
#define PCM_BUFFER_MIN_DURATION 60000

// Maximum desync that we attribute to jitter before re-syncing (10ms)
#define MAX_JITTER_DESYNC 100000i64

#define MAX_VOLUME_STAT_CHANNEL 8

//////////////////// End Configuration //////////////////////

#define AV_CODEC_ID_PCM_SxxBE static_cast<AVCodecID>(0x19001)
#define AV_CODEC_ID_PCM_SxxLE static_cast<AVCodecID>(0x19002)
#define AV_CODEC_ID_PCM_UxxBE static_cast<AVCodecID>(0x19003)
#define AV_CODEC_ID_PCM_UxxLE static_cast<AVCodecID>(0x19004)
#define AV_CODEC_ID_PCM_QTRAW static_cast<AVCodecID>(0x19005)

#define LAVC_AUDIO_REGISTRY_KEY L"Software\\LAV\\Audio"
#define LAVC_AUDIO_REGISTRY_KEY_FORMATS L"Software\\LAV\\Audio\\Formats"
#define LAVC_AUDIO_LOG_FILE L"LAVAudio.txt"

struct WAVEFORMATEX_HDMV_LPCM;

struct BufferDetails
{
    GrowableArray<BYTE> *bBuffer{ nullptr };          // PCM Buffer
    LAVAudioSampleFormat sfFormat{ SampleFormat_16 }; // Sample Format
    WORD wBitsPerSample{ 0U };                         // Bits per sample
    DWORD dwSamplesPerSec{ 0U };                       // Samples per second
    unsigned nSamples{ 0U };   // Samples in the buffer (every sample is sizeof(sfFormat) * nChannels in the buffer)
    AVChannelLayout layout{};
    REFERENCE_TIME rtStart{ static_cast<REFERENCE_TIME>(AV_NOPTS_VALUE) }; // Start Time of the buffer
    BOOL bPlanar{ FALSE };                    // Planar (not used)

    explicit BufferDetails() { bBuffer = new GrowableArray<BYTE>(); };
    ~BufferDetails()
    {
        delete bBuffer;
        av_channel_layout_uninit(&layout);
    }
};

class __declspec(uuid("E8E73B6B-4CB3-44A4-BE99-4F7BCB96E491")) CLAVAudio
    : public CTransformFilter
    , public ISpecifyPropertyPages2
    , public ILAVAudioSettings
    , public ILAVAudioStatus
{
  public:
    CLAVAudio(LPUNKNOWN pUnk, HRESULT *phr);
    ~CLAVAudio();

    friend class LavUnitAudioAccess;

    // IUnknown
    DECLARE_IUNKNOWN;
    STDMETHODIMP NonDelegatingQueryInterface(REFIID riid, void **ppv);

    // ISpecifyPropertyPages2
    STDMETHODIMP GetPages(CAUUID *pPages);
    STDMETHODIMP CreatePage(const GUID &guid, IPropertyPage **ppPage);

    // ILAVAudioSettings
    STDMETHODIMP SetRuntimeConfig(BOOL bRuntimeConfig);
    STDMETHODIMP GetDRC(BOOL *pbDRCEnabled, int *piDRCLevel);
    STDMETHODIMP SetDRC(BOOL bDRCEnabled, int iDRCLevel);
    STDMETHODIMP_(BOOL) GetFormatConfiguration(LAVAudioCodec aCodec);
    STDMETHODIMP SetFormatConfiguration(LAVAudioCodec aCodec, BOOL bEnabled);
    STDMETHODIMP_(BOOL) GetBitstreamConfig(LAVBitstreamCodec bsCodec);
    STDMETHODIMP SetBitstreamConfig(LAVBitstreamCodec bsCodec, BOOL bEnabled);
    STDMETHODIMP_(BOOL) GetDTSHDFraming();
    STDMETHODIMP SetDTSHDFraming(BOOL bHDFraming);
    STDMETHODIMP_(BOOL) GetBitstreamingFallback();
    STDMETHODIMP SetBitstreamingFallback(BOOL bBitstreamingFallback);
    STDMETHODIMP_(BOOL) GetAutoAVSync();
    STDMETHODIMP SetAutoAVSync(BOOL bAutoSync);
    STDMETHODIMP_(BOOL) GetOutputStandardLayout();
    STDMETHODIMP SetOutputStandardLayout(BOOL bStdLayout);
    STDMETHODIMP_(BOOL) GetExpandMono();
    STDMETHODIMP SetExpandMono(BOOL bExpandMono);
    STDMETHODIMP_(BOOL) GetExpand61();
    STDMETHODIMP SetExpand61(BOOL bExpand61);
    STDMETHODIMP_(BOOL) GetAllowRawSPDIFInput();
    STDMETHODIMP SetAllowRawSPDIFInput(BOOL bAllow);
    STDMETHODIMP_(BOOL) GetSampleFormat(LAVAudioSampleFormat format);
    STDMETHODIMP SetSampleFormat(LAVAudioSampleFormat format, BOOL bEnabled);
    STDMETHODIMP GetAudioDelay(BOOL *pbEnabled, int *pDelay);
    STDMETHODIMP SetAudioDelay(BOOL bEnabled, int delay);
    STDMETHODIMP SetMixingEnabled(BOOL bEnabled);
    STDMETHODIMP_(BOOL) GetMixingEnabled();
    STDMETHODIMP SetMixingLayout(DWORD dwLayout);
    STDMETHODIMP_(DWORD) GetMixingLayout();
    STDMETHODIMP SetMixingFlags(DWORD dwFlags);
    STDMETHODIMP_(DWORD) GetMixingFlags();
    STDMETHODIMP SetMixingMode(LAVAudioMixingMode mixingMode);
    STDMETHODIMP_(LAVAudioMixingMode) GetMixingMode();
    STDMETHODIMP SetMixingLevels(DWORD dwCenterLevel, DWORD dwSurroundLevel, DWORD dwLFELevel);
    STDMETHODIMP GetMixingLevels(DWORD *dwCenterLevel, DWORD *dwSurroundLevel, DWORD *dwLFELevel);
    STDMETHODIMP SetTrayIcon(BOOL bEnabled);
    STDMETHODIMP_(BOOL) GetTrayIcon();
    STDMETHODIMP SetSampleConvertDithering(BOOL bEnabled);
    STDMETHODIMP_(BOOL) GetSampleConvertDithering();
    STDMETHODIMP SetSuppressFormatChanges(BOOL bEnabled);
    STDMETHODIMP_(BOOL) GetSuppressFormatChanges();
    STDMETHODIMP SetOutput51LegacyLayout(BOOL b51Legacy);
    STDMETHODIMP_(BOOL) GetOutput51LegacyLayout();

    // ILAVAudioStatus
    STDMETHODIMP_(BOOL) IsSampleFormatSupported(LAVAudioSampleFormat sfCheck);
    STDMETHODIMP GetDecodeDetails(const char **pCodec, const char **pDecodeFormat, int *pnChannels, int *pSampleRate,
                                  DWORD *pChannelMask);
    STDMETHODIMP GetOutputDetails(const char **pOutputFormat, int *pnChannels, int *pSampleRate, DWORD *pChannelMask);
    STDMETHODIMP EnableVolumeStats();
    STDMETHODIMP DisableVolumeStats();
    STDMETHODIMP GetChannelVolumeAverage(WORD nChannel, float *pfDb);

    // CTransformFilter
    HRESULT CheckInputType(const CMediaType *mtIn);
    HRESULT CheckTransform(const CMediaType *mtIn, const CMediaType *mtOut);
    HRESULT DecideBufferSize(IMemAllocator *pAllocator, ALLOCATOR_PROPERTIES *pprop);
    HRESULT GetMediaType(int iPosition, CMediaType *pMediaType);

    HRESULT Receive(IMediaSample *pIn);

    STDMETHODIMP JoinFilterGraph(IFilterGraph *pGraph, LPCWSTR pName);

    // Optional Overrides
    HRESULT CheckConnect(PIN_DIRECTION dir, IPin *pPin);
    HRESULT CompleteConnect(PIN_DIRECTION dir, IPin *pReceivePin);
    HRESULT SetMediaType(PIN_DIRECTION dir, const CMediaType *pmt);

    HRESULT EndOfStream();
    HRESULT BeginFlush();
    HRESULT EndFlush();
    HRESULT NewSegment(REFERENCE_TIME tStart, REFERENCE_TIME tStop, double dRate);

    HRESULT BreakConnect(PIN_DIRECTION Dir);

  public:
    // Pin Configuration
    static const AMOVIESETUP_MEDIATYPE sudPinTypesIn[];
    static const UINT sudPinTypesInCount;
    static const AMOVIESETUP_MEDIATYPE sudPinTypesOut[];
    static const UINT sudPinTypesOutCount;

  private:
    enum DTSBitstreamMode
    {
        DTS_Core,
        DTS_HDMA,
        DTS_HDHR
    };

    HRESULT LoadDefaults();
    HRESULT ReadSettings(HKEY rootKey);
    HRESULT LoadSettings();
    HRESULT SaveSettings();

    STDMETHODIMP CreateTrayIcon();

    HRESULT ffmpeg_init(AVCodecID codec, const void *format, GUID format_type, DWORD formatlen);
    void ffmpeg_shutdown();

    CMediaType CreateMediaType(LAVAudioSampleFormat outputFormat, DWORD nSamplesPerSec, WORD nChannels,
                               DWORD dwChannelMask, WORD wBitsPerSample = 0U) const;
    HRESULT ReconnectOutput(long cbBuffer, CMediaType &mt);
    HRESULT ProcessBuffer(IMediaSample *pMediaSample, BOOL bEOF = FALSE);
    HRESULT Decode(const BYTE *p, int buffsize, int &consumed, HRESULT *hrDeliver, IMediaSample *pMediaSample);
    HRESULT DecodeReceive(HRESULT *hrDeliver);
    HRESULT PostProcess(BufferDetails *buffer);
    HRESULT GetDeliveryBuffer(IMediaSample **pSample, BYTE **pData);

    HRESULT QueueOutput(BufferDetails &buffer);
    HRESULT FlushOutput(BOOL bDeliver = TRUE);
    HRESULT FlushDecoder();

    HRESULT PerformFlush();
    HRESULT Deliver(BufferDetails &buffer);

    void CreateBDLPCMHeader(BYTE *pBuf, const WAVEFORMATEX_HDMV_LPCM *wfex_lpcm) const;
    void CreateDVDLPCMHeader(BYTE *pBuf, const WAVEFORMATEX *wfex) const;
    HRESULT ParseRealAudioHeader(const BYTE *extra, const std::size_t extralen);
    HRESULT ResyncMPEGAudio();

    void UpdateVolumeStats(const BufferDetails &buffer);

    BOOL IsBitstreaming(AVCodecID codec);
    HRESULT InitBitstreaming();
    HRESULT ShutdownBitstreaming();
    static int BSWriteBuffer(void *opaque, const std::uint8_t *buf, int buf_size);

    HRESULT CreateBitstreamContext(AVCodecID codec, WAVEFORMATEX *wfe);
    HRESULT UpdateBitstreamContext();
    HRESULT FreeBitstreamContext();
    // Drop a partial MAT frame and the DTS-HD overflow skip. The next burst starts clean.
    void ResetBitstreamGap();
    HRESULT BitstreamFallbackToPCM();

    HRESULT Bitstream(const BYTE *p, int buffsize, int &consumed, HRESULT *hrDeliver);
    // One silent IEC/MAT period in the current bitstream media type (Pa present, empty payload).
    [[nodiscard]] HRESULT EmitSilentBitstreamPeriod();
    // The muxer dropped a real DTS frame. Write one silent IEC period so the HDMI clock does not skip it.
    [[nodiscard]] HRESULT HoldDroppedDTSPeriod();
    // Drain m_nBitstreamPrimeRemaining silent periods before the first real post-gap burst.
    [[nodiscard]] HRESULT DeliverBitstreamPrimes(HRESULT *hrDeliver);
    HRESULT DeliverBitstream(AVCodecID codec, const BYTE *buffer, DWORD dwSize, REFERENCE_TIME rtStartInput,
                             REFERENCE_TIME rtStopInput, BOOL bSwap = false, int nSamplesOffset = 0);

    // E-AC3 bursts repeat every 2, 3, or 6 frames. The group is built here so a
    // short tail at end of stream is still sent, instead of sitting in the muxer.
    [[nodiscard]] HRESULT BufferEAC3Frame(const BYTE *frame, int frameSize);
    [[nodiscard]] HRESULT EmitEAC3Group();
    void ClearEAC3Group();

    HRESULT BitstreamTrueHD(const BYTE *p, int buffsize, HRESULT *hrDeliver);
    void MATWriteHeader();
    void MATWritePadding();
    void MATAppendData(const BYTE * const p, int size);
    int MATFillDataBuffer(const BYTE * const p, int size, bool padding = false);
    void MATFlushPacket(HRESULT *hrDeliver);
    // Pad a short MAT frame out to one HDMI burst and send it. End of stream
    // otherwise leaves the last TrueHD access units in the buffer.
    void MATPadAndFlush(HRESULT *hrDeliver);

    CMediaType CreateBitstreamMediaType(AVCodecID codec, DWORD dwSampleRate, BOOL bDTSHDOverride = FALSE);
    void ActivateDTSHDMuxing();
    DTSBitstreamMode GetDTSHDBitstreamMode();

    HRESULT CheckChannelLayoutConformity(AVChannelLayout *layout);
    HRESULT Create51Conformity(DWORD dwLayout);
    HRESULT Create61Conformity(DWORD dwLayout);
    HRESULT Create71Conformity(DWORD dwLayout);

    LAVAudioSampleFormat GetBestAvailableSampleFormat(LAVAudioSampleFormat inFormat, int *bits = nullptr,
                                                      BOOL bNoFallback = FALSE);
    HRESULT Truncate32Buffer(BufferDetails *buffer);
    HRESULT PadTo32(BufferDetails *buffer);

    HRESULT PerformAVRProcessing(BufferDetails *buffer);

  private:
    AVCodecID m_nCodecId{ AV_CODEC_ID_NONE };
    const AVCodec *m_pAVCodec{ nullptr };
    AVCodecContext *m_pAVCtx{ nullptr };
    AVCodecParserContext *m_pParser{ nullptr };
    AVFrame *m_pFrame{ nullptr };

    BOOL m_bFlushing{ FALSE };
    BOOL m_bDiscontinuity{ FALSE };
    REFERENCE_TIME m_rtStart{ 0 };
    double m_dStartOffset{ 0.0 };
    double m_dRate{ 1.0 };

    REFERENCE_TIME m_rtStartInput{ static_cast<REFERENCE_TIME>(AV_NOPTS_VALUE) };      // rtStart of the current input package
    REFERENCE_TIME m_rtStopInput{ static_cast<REFERENCE_TIME>(AV_NOPTS_VALUE) };       // rtStop of the current input package
    REFERENCE_TIME m_rtStartInputCache{ static_cast<REFERENCE_TIME>(AV_NOPTS_VALUE) }; // rtStart of the last input package
    REFERENCE_TIME m_rtStopInputCache{ static_cast<REFERENCE_TIME>(AV_NOPTS_VALUE) };  // rtStop of the last input package
    REFERENCE_TIME m_rtBitstreamCache{ static_cast<REFERENCE_TIME>(AV_NOPTS_VALUE) };  // Bitstreaming time cache
    BOOL m_bUpdateTimeCache{ TRUE };

    GrowableArray<BYTE> m_buff; // Input Buffer
    LAVAudioSampleFormat m_DecodeFormat{ SampleFormat_16 };
    LAVAudioSampleFormat m_MixingInputFormat{ SampleFormat_None };
    LAVAudioSampleFormat m_FallbackFormat{ SampleFormat_None };
    AVChannelLayout m_chOverrideMixer{};

    SwrContext *m_swrContext{ nullptr };
    LAVAudioSampleFormat m_sfRemixFormat{ SampleFormat_None };
    AVChannelLayout m_chRemixLayout{};
    BOOL m_bAVResampleFailed{ FALSE };
    BOOL m_bMixingSettingsChanged{ FALSE };

    // Settings
    struct AudioSettings
    {
        BOOL TrayIcon{ FALSE };
        BOOL DRCEnabled{ FALSE };
        int DRCLevel{ 0 };
        std::array<BOOL, Codec_AudioNB> bFormats{};
        std::array<BOOL, Bitstream_NB> bBitstream{};
        BOOL DTSHDFraming{ FALSE };
        BOOL bBitstreamingFallback{ FALSE };
        BOOL AutoAVSync{ FALSE };
        BOOL ExpandMono{ FALSE };
        BOOL Expand61{ FALSE };
        BOOL OutputStandardLayout{ FALSE };
        BOOL Output51Legacy{ FALSE };
        BOOL AllowRawSPDIF{ FALSE };
        std::array<BOOL, SampleFormat_NB> bSampleFormats{};
        BOOL SampleConvertDither{ FALSE };
        BOOL AudioDelayEnabled{ FALSE };
        int AudioDelay{ 0 };

        BOOL MixingEnabled{ FALSE };
        DWORD MixingLayout{ 0U };
        DWORD MixingFlags{ 0U };
        DWORD MixingMode{ 0U };
        DWORD MixingCenterLevel{ 0U };
        DWORD MixingSurroundLevel{ 0U };
        DWORD MixingLFELevel{ 0U };

        BOOL SuppressFormatChanges{ FALSE };
    } m_settings;
    BOOL m_bRuntimeConfig{ FALSE };

    BOOL m_bVolumeStats{ FALSE };          // Volume Stats gathering enabled
    std::array<FloatingAverage<float>, MAX_VOLUME_STAT_CHANNEL> m_faVolume; // Floating Average for volume (8 channels)

    BOOL m_bQueueResync{ FALSE };
    BOOL m_bResyncTimestamp{ FALSE };
    BOOL m_bNeedSyncpoint{ FALSE };
    BOOL m_bJustFlushed{ TRUE };
    BufferDetails m_OutputQueue;

    AVIOContext *m_avioBitstream{ nullptr };
    AVFormatContext *m_avBSContext{ nullptr };
    GrowableArray<BYTE> m_bsOutput;
    GrowableArray<BYTE> m_eac3Group;
    int m_eac3Frames{ 0 };
    BOOL m_bBitStreamingSettingsChanged{ FALSE };
    std::array<BOOL, Bitstream_NB> m_bBitstreamOverride{FALSE};

    DTSBitstreamMode m_DTSBitstreamMode{ DTS_Core };
    BOOL m_bForceDTSCore{ FALSE };
    // Silent IEC periods to send after a gap so the receiver can re-lock before real payload.
    int m_nBitstreamPrimeRemaining{ 0 };
    CBitstreamParser m_bsParser;
    BOOL m_bFindDTSInPCM{ FALSE };
    BOOL m_bDVDPlayback{ FALSE };
    BOOL m_bMPEGAudioResync{ FALSE };

    FloatingAverage<REFERENCE_TIME> m_faJitter{50};
    REFERENCE_TIME m_JitterLimit{ MAX_JITTER_DESYNC };

    AVChannelLayout m_DecodeLayout{};
    AVChannelLayout m_DecodeLayoutSanified{};
    AVChannelLayout m_MixingInputLayout{};
    BOOL m_bChannelMappingRequired{ FALSE };

    AVChannelLayout m_SuppressLayout{};

    ExtendedChannelMap m_ChannelMap;
    AVChannelLayout m_ChannelMapOutputLayout{};

    AVPacket *m_pDecodePacket{ nullptr };
    AVPacket *m_pBitstreamPacket{ nullptr };

    // TrueHD Bitstreaming
    struct
    {
        bool init{ false };
        int ratebits{ 0 };
        std::uint16_t output_timing{ 0U };
        BOOL output_timing_valid{ FALSE };

        std::uint16_t prev_frametime{ 0U };
        BOOL prev_frametime_valid{ FALSE };

        std::uint32_t mat_framesize{ 0U };
        std::uint32_t prev_mat_framesize{ 0U };

        DWORD padding{ 0U };

        // Bytes a previous access unit ran past its timing slot. Later spare padding repays this
        // so a tight Atmos frame does not leave the HDMI timeline permanently late.
        int paddingDebt{ 0 };

        int nOutputTimeOffset{ 0 };
    } m_TrueHDMATState;

    struct
    {
        int flavor{ 0 };
        int coded_frame_size{ 0 };
        int audio_framesize{ 0 };
        int sub_packet_h{ 0 };
        int sub_packet_size{ 0 };
        unsigned int deint_id{ 0U };
    } m_raData;

    CBaseTrayIcon *m_pTrayIcon{ nullptr };
};
