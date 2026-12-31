#pragma once

#include "prefix.h"

#include "ILAVDecoder.h"
#include "LAVSplitterSettings.h"
#include "LAVSplitterSettingsInternal.h"
#include "LAVVideoSettings.h"

#include <array>
#include <map>
#include <set>
#include <string>
#include <vector>

class StubVideoSettings : public ILAVVideoSettings
{
  public:
    LAVDitherMode ditherMode{ LAVDither_Ordered };
    LAVDeintMode deintMode{ DeintMode_Disable };
    LAVDeintFieldOrder fieldOrder{ DeintFieldOrder_Auto };
    std::array<BOOL, LAVOutPixFmt_NB> pixelFormats{};
    DWORD rgbOutputRange{ 0U };
    DWORD numThreads{ 1U };

    explicit StubVideoSettings()
    {
        pixelFormats.fill(TRUE);
    }

    STDMETHODIMP QueryInterface(REFIID riid, void **ppv) override
    {
        if (ppv == nullptr)
        {
            return E_POINTER;
        }
        *ppv = nullptr;
        if ((riid == IID_IUnknown) || (riid == IID_ILAVVideoSettings))
        {
            *ppv = static_cast<ILAVVideoSettings *>(this);
            return S_OK;
        }
        return E_NOINTERFACE;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return 1U; }
    STDMETHODIMP_(ULONG) Release() override { return 1U; }

    STDMETHODIMP SetRuntimeConfig(BOOL) override { return S_OK; }
    STDMETHODIMP_(BOOL) GetFormatConfiguration(LAVVideoCodec) override { return TRUE; }
    STDMETHODIMP SetFormatConfiguration(LAVVideoCodec, BOOL) override { return S_OK; }
    STDMETHODIMP SetNumThreads(DWORD) override { return S_OK; }
    STDMETHODIMP_(DWORD) GetNumThreads() override { return numThreads; }
    STDMETHODIMP SetStreamAR(DWORD) override { return S_OK; }
    STDMETHODIMP_(DWORD) GetStreamAR() override { return 0U; }
    STDMETHODIMP_(BOOL) GetPixelFormat(const LAVOutPixFmts fmt) override
    {
        if ((fmt < 0) || (fmt >= LAVOutPixFmt_NB))
        {
            return TRUE;
        }
        return pixelFormats[static_cast<std::size_t>(fmt)];
    }
    STDMETHODIMP SetPixelFormat(const LAVOutPixFmts fmt, const BOOL enabled) override
    {
        if ((fmt >= 0) && (fmt < LAVOutPixFmt_NB))
        {
            pixelFormats[static_cast<std::size_t>(fmt)] = enabled;
        }
        return S_OK;
    }
    STDMETHODIMP SetRGBOutputRange(const DWORD range) override
    {
        rgbOutputRange = range;
        return S_OK;
    }
    STDMETHODIMP_(DWORD) GetRGBOutputRange() override { return rgbOutputRange; }
    STDMETHODIMP SetDeintFieldOrder(const LAVDeintFieldOrder order) override
    {
        fieldOrder = order;
        return S_OK;
    }
    STDMETHODIMP_(LAVDeintFieldOrder) GetDeintFieldOrder() override { return fieldOrder; }
    STDMETHODIMP SetDeintAggressive(BOOL) override { return S_OK; }
    STDMETHODIMP_(BOOL) GetDeintAggressive() override { return FALSE; }
    STDMETHODIMP SetDeintForce(BOOL) override { return S_OK; }
    STDMETHODIMP_(BOOL) GetDeintForce() override { return FALSE; }
    STDMETHODIMP_(DWORD) CheckHWAccelSupport(LAVHWAccel) override { return 0U; }
    STDMETHODIMP SetHWAccel(LAVHWAccel) override { return S_OK; }
    STDMETHODIMP_(LAVHWAccel) GetHWAccel() override { return HWAccel_None; }
    STDMETHODIMP SetHWAccelCodec(LAVVideoHWCodec, BOOL) override { return S_OK; }
    STDMETHODIMP_(BOOL) GetHWAccelCodec(LAVVideoHWCodec) override { return FALSE; }
    STDMETHODIMP SetHWAccelDeintMode(LAVHWDeintModes) override { return S_OK; }
    STDMETHODIMP_(LAVHWDeintModes) GetHWAccelDeintMode() override { return HWDeintMode_Weave; }
    STDMETHODIMP SetHWAccelDeintOutput(LAVDeintOutput) override { return S_OK; }
    STDMETHODIMP_(LAVDeintOutput) GetHWAccelDeintOutput() override { return DeintOutput_FramePer2Field; }
    STDMETHODIMP SetHWAccelDeintHQ(BOOL) override { return S_OK; }
    STDMETHODIMP_(BOOL) GetHWAccelDeintHQ() override { return FALSE; }
    STDMETHODIMP SetSWDeintMode(LAVSWDeintModes) override { return S_OK; }
    STDMETHODIMP_(LAVSWDeintModes) GetSWDeintMode() override { return SWDeintMode_None; }
    STDMETHODIMP SetSWDeintOutput(LAVDeintOutput) override { return S_OK; }
    STDMETHODIMP_(LAVDeintOutput) GetSWDeintOutput() override { return DeintOutput_FramePer2Field; }
    STDMETHODIMP SetDeintTreatAsProgressive(BOOL) override { return S_OK; }
    STDMETHODIMP_(BOOL) GetDeintTreatAsProgressive() override { return FALSE; }
    STDMETHODIMP SetDitherMode(const LAVDitherMode mode) override
    {
        ditherMode = mode;
        return S_OK;
    }
    STDMETHODIMP_(LAVDitherMode) GetDitherMode() override { return ditherMode; }
    STDMETHODIMP SetUseMSWMV9Decoder(BOOL) override { return S_OK; }
    STDMETHODIMP_(BOOL) GetUseMSWMV9Decoder() override { return FALSE; }
    STDMETHODIMP SetDVDVideoSupport(BOOL) override { return S_OK; }
    STDMETHODIMP_(BOOL) GetDVDVideoSupport() override { return FALSE; }
    STDMETHODIMP SetHWAccelResolutionFlags(DWORD) override { return S_OK; }
    STDMETHODIMP_(DWORD) GetHWAccelResolutionFlags() override { return 0U; }
    STDMETHODIMP SetTrayIcon(BOOL) override { return S_OK; }
    STDMETHODIMP_(BOOL) GetTrayIcon() override { return FALSE; }
    STDMETHODIMP SetDeinterlacingMode(const LAVDeintMode mode) override
    {
        deintMode = mode;
        return S_OK;
    }
    STDMETHODIMP_(LAVDeintMode) GetDeinterlacingMode() override { return deintMode; }
    STDMETHODIMP SetGPUDeviceIndex(DWORD) override { return S_OK; }
    STDMETHODIMP_(DWORD) GetHWAccelNumDevices(LAVHWAccel) override { return 0U; }
    STDMETHODIMP GetHWAccelDeviceInfo(LAVHWAccel, DWORD, BSTR *, DWORD *) override { return E_NOTIMPL; }
    STDMETHODIMP_(DWORD) GetHWAccelDeviceIndex(LAVHWAccel, DWORD *) override { return 0U; }
    STDMETHODIMP SetHWAccelDeviceIndex(LAVHWAccel, DWORD, DWORD) override { return S_OK; }
    STDMETHODIMP SetH264MVCDecodingOverride(BOOL) override { return S_OK; }
    STDMETHODIMP SetEnableCCOutputPin(BOOL) override { return S_OK; }
};

class StubVideoCallback : public ILAVVideoCallback
{
  public:
    CMediaType inputType;
    CMediaType outputType;
    std::vector<LAVFrame *> frames;
    DWORD decodeFlags{ LAV_VIDEO_DEC_FLAG_NO_MT };
    LAVPinInfo pinInfo{};
    BOOL pinInfoValid{ FALSE };
    BOOL dynamicAllocator{ FALSE };
    int x264Build{ -1 };
    int storedX264Build{ -1 };

    STDMETHODIMP AllocateFrame(LAVFrame **ppFrame) override
    {
        if (ppFrame == nullptr)
        {
            return E_POINTER;
        }
        *ppFrame = new LAVFrame{};
        return S_OK;
    }

    STDMETHODIMP ReleaseFrame(LAVFrame **ppFrame) override
    {
        if ((ppFrame == nullptr) || (*ppFrame == nullptr))
        {
            return S_OK;
        }
        if ((*ppFrame)->destruct)
        {
            (*ppFrame)->destruct(*ppFrame);
        }
        delete *ppFrame;
        *ppFrame = nullptr;
        return S_OK;
    }

    STDMETHODIMP Deliver(LAVFrame *pFrame) override
    {
        frames.push_back(pFrame);
        return S_OK;
    }

    STDMETHODIMP_(LPWSTR) GetFileExtension() override { return nullptr; }
    STDMETHODIMP_(DWORD) GetDecodeFlags() override { return decodeFlags; }
    STDMETHODIMP_(CMediaType &) GetInputMediaType() override { return inputType; }
    STDMETHODIMP GetLAVPinInfo(LAVPinInfo &info) override
    {
        if (!pinInfoValid)
        {
            return E_NOTIMPL;
        }
        info = pinInfo;
        return S_OK;
    }
    STDMETHODIMP_(CBasePin *) GetOutputPin() override { return nullptr; }
    STDMETHODIMP_(CMediaType &) GetOutputMediaType() override { return outputType; }
    STDMETHODIMP DVDStripPacket(BYTE *&, long &) override { return S_FALSE; }
    STDMETHODIMP_(LAVFrame *) GetFlushFrame() override
    {
        LAVFrame *frame{ nullptr };
        if (FAILED(AllocateFrame(&frame)))
        {
            return nullptr;
        }
        frame->flags |= LAV_FRAME_FLAG_FLUSH;
        return frame;
    }
    STDMETHODIMP ReleaseAllDXVAResources() override { return S_OK; }
    STDMETHODIMP_(DWORD) GetGPUDeviceIndex() override { return static_cast<DWORD>(-1); }
    STDMETHODIMP_(BOOL) HasDynamicInputAllocator() override { return dynamicAllocator; }
    STDMETHODIMP SetX264Build(const int build) override
    {
        storedX264Build = build;
        return S_OK;
    }
    STDMETHODIMP_(int) GetX264Build() override { return x264Build; }

    void ClearFrames()
    {
        for (LAVFrame *frame : frames)
        {
            ReleaseFrame(&frame);
        }
        frames.clear();
    }
};

class StubDemuxSettings : public ILAVFSettingsInternal
{
  public:
    std::set<FormatInfo> formats;
    std::map<int, CMediaType> mediaTypes;
    LAVSubtitleMode subtitleMode{ LAVSubtitleMode_NoSubs };
    BOOL pgsForced{ FALSE };
    BOOL pgsOnlyForced{ FALSE };
    int vc1TimestampMode{ 0 };
    BOOL vc1CorrectionRequired{ FALSE };
    BOOL hearingImpaired{ FALSE };
    BOOL preferHighQuality{ TRUE };

    STDMETHODIMP QueryInterface(REFIID riid, void **ppv) override
    {
        if (ppv == nullptr)
        {
            return E_POINTER;
        }
        *ppv = nullptr;
        if ((riid == IID_IUnknown) || (riid == IID_ILAVFSettings) || (riid == IID_ILAVFSettingsInternal))
        {
            *ppv = static_cast<ILAVFSettingsInternal *>(this);
            return S_OK;
        }
        return E_NOINTERFACE;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return 1U; }
    STDMETHODIMP_(ULONG) Release() override { return 1U; }

    STDMETHODIMP SetRuntimeConfig(BOOL) override { return S_OK; }
    STDMETHODIMP GetPreferredLanguages(LPWSTR *ppLanguages) override
    {
        if (ppLanguages)
        {
            *ppLanguages = nullptr;
        }
        return S_OK;
    }
    STDMETHODIMP SetPreferredLanguages(LPCWSTR) override { return S_OK; }
    STDMETHODIMP GetPreferredSubtitleLanguages(LPWSTR *ppLanguages) override
    {
        if (ppLanguages)
        {
            *ppLanguages = nullptr;
        }
        return S_OK;
    }
    STDMETHODIMP SetPreferredSubtitleLanguages(LPCWSTR) override { return S_OK; }
    STDMETHODIMP_(LAVSubtitleMode) GetSubtitleMode() override { return subtitleMode; }
    STDMETHODIMP SetSubtitleMode(const LAVSubtitleMode mode) override
    {
        subtitleMode = mode;
        return S_OK;
    }
    STDMETHODIMP_(BOOL) GetSubtitleMatchingLanguage() override { return FALSE; }
    STDMETHODIMP SetSubtitleMatchingLanguage(BOOL) override { return S_OK; }
    STDMETHODIMP_(BOOL) GetPGSForcedStream() override { return pgsForced; }
    STDMETHODIMP SetPGSForcedStream(const BOOL enabled) override
    {
        pgsForced = enabled;
        return S_OK;
    }
    STDMETHODIMP_(BOOL) GetPGSOnlyForced() override { return pgsOnlyForced; }
    STDMETHODIMP SetPGSOnlyForced(const BOOL enabled) override
    {
        pgsOnlyForced = enabled;
        return S_OK;
    }
    STDMETHODIMP_(int) GetVC1TimestampMode() override { return vc1TimestampMode; }
    STDMETHODIMP SetVC1TimestampMode(const int mode) override
    {
        vc1TimestampMode = mode;
        return S_OK;
    }
    STDMETHODIMP SetSubstreamsEnabled(BOOL) override { return S_OK; }
    STDMETHODIMP_(BOOL) GetSubstreamsEnabled() override { return TRUE; }
    STDMETHODIMP SetVideoParsingEnabled(BOOL) override { return S_OK; }
    STDMETHODIMP_(BOOL) GetVideoParsingEnabled() override { return TRUE; }
    STDMETHODIMP SetFixBrokenHDPVR(BOOL) override { return S_OK; }
    STDMETHODIMP_(BOOL) GetFixBrokenHDPVR() override { return FALSE; }
    STDMETHODIMP_(HRESULT) SetFormatEnabled(LPCSTR, BOOL) override { return S_OK; }
    STDMETHODIMP_(BOOL) IsFormatEnabled(LPCSTR) override { return TRUE; }
    STDMETHODIMP SetStreamSwitchRemoveAudio(BOOL) override { return S_OK; }
    STDMETHODIMP_(BOOL) GetStreamSwitchRemoveAudio() override { return FALSE; }
    STDMETHODIMP GetAdvancedSubtitleConfig(LPWSTR *ppAdvancedConfig) override
    {
        if (ppAdvancedConfig)
        {
            *ppAdvancedConfig = nullptr;
        }
        return S_OK;
    }
    STDMETHODIMP SetAdvancedSubtitleConfig(LPCWSTR) override { return S_OK; }
    STDMETHODIMP SetUseAudioForHearingVisuallyImpaired(const BOOL enabled) override
    {
        hearingImpaired = enabled;
        return S_OK;
    }
    STDMETHODIMP_(BOOL) GetUseAudioForHearingVisuallyImpaired() override { return hearingImpaired; }
    STDMETHODIMP SetMaxQueueMemSize(DWORD) override { return S_OK; }
    STDMETHODIMP_(DWORD) GetMaxQueueMemSize() override { return 256U; }
    STDMETHODIMP SetTrayIcon(BOOL) override { return S_OK; }
    STDMETHODIMP_(BOOL) GetTrayIcon() override { return FALSE; }
    STDMETHODIMP SetPreferHighQualityAudioStreams(const BOOL enabled) override
    {
        preferHighQuality = enabled;
        return S_OK;
    }
    STDMETHODIMP_(BOOL) GetPreferHighQualityAudioStreams() override { return preferHighQuality; }
    STDMETHODIMP SetLoadMatroskaExternalSegments(BOOL) override { return S_OK; }
    STDMETHODIMP_(BOOL) GetLoadMatroskaExternalSegments() override { return FALSE; }
    STDMETHODIMP GetFormats(LPSTR **, UINT *) override { return E_NOTIMPL; }
    STDMETHODIMP SetNetworkStreamAnalysisDuration(DWORD) override { return S_OK; }
    STDMETHODIMP_(DWORD) GetNetworkStreamAnalysisDuration() override { return 1000U; }
    STDMETHODIMP SetMaxQueueSize(DWORD) override { return S_OK; }
    STDMETHODIMP_(DWORD) GetMaxQueueSize() override { return 350U; }
    STDMETHODIMP SetStreamSwitchReselectSubtitles(BOOL) override { return S_OK; }
    STDMETHODIMP_(BOOL) GetStreamSwitchReselectSubtitles() override { return FALSE; }

    STDMETHODIMP_(BOOL) IsVC1CorrectionRequired() override { return vc1CorrectionRequired; }
    STDMETHODIMP_(LPCSTR) GetInputFormat() override { return nullptr; }
    STDMETHODIMP_(std::set<FormatInfo> &) GetInputFormats() override { return formats; }
    STDMETHODIMP_(CMediaType *) GetOutputMediatype(int stream) override
    {
        const auto it{ mediaTypes.find(stream) };
        return (it == mediaTypes.end()) ? nullptr : new CMediaType(it->second);
    }
    STDMETHODIMP_(IFilterGraph *) GetFilterGraph() override { return nullptr; }
};

class StubDemuxElSettings : public StubDemuxSettings, public ILAVFSettingsEnhancementLayers
{
  public:
    BOOL demuxEnhancementLayers{ TRUE };

    STDMETHODIMP QueryInterface(REFIID riid, void **ppv) override
    {
        if (ppv == nullptr)
        {
            return E_POINTER;
        }
        *ppv = nullptr;
        if (riid == IID_ILAVFSettingsEnhancementLayers)
        {
            *ppv = static_cast<ILAVFSettingsEnhancementLayers *>(this);
            return S_OK;
        }
        return StubDemuxSettings::QueryInterface(riid, ppv);
    }
    STDMETHODIMP_(ULONG) AddRef() override { return 1U; }
    STDMETHODIMP_(ULONG) Release() override { return 1U; }
    STDMETHODIMP SetDemuxVideoEnhancementLayers(const BOOL enabled) override
    {
        demuxEnhancementLayers = enabled;
        return S_OK;
    }
    STDMETHODIMP_(BOOL) GetDemuxVideoEnhancementLayers() override { return demuxEnhancementLayers; }
};
