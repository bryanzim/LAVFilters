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
#include "CCOutputPin.h"
#include "DecodeManager.h"
#include "decoders/ILAVDecoder.h"
#include "FloatingAverage.h"
#include "ILAVPinInfo.h"
#include "IMediaSideData.h"
#include "ISpecifyPropertyPages2.h"
#include "LAVPixFmtConverter.h"
#include "LAVVideoSettings.h"
#include "subtitles/LAVSubtitleConsumer.h"
#include "subtitles/LAVVideoSubtitleInputPin.h"
#include "SynchronizedQueue.h"

extern "C"
{
#include <libavutil/mastering_display_metadata.h>
};

#include <array>

#define LAVC_VIDEO_REGISTRY_KEY L"Software\\LAV\\Video"
#define LAVC_VIDEO_REGISTRY_KEY_FORMATS L"Software\\LAV\\Video\\Formats"
#define LAVC_VIDEO_REGISTRY_KEY_OUTPUT L"Software\\LAV\\Video\\Output"
#define LAVC_VIDEO_REGISTRY_KEY_HWACCEL L"Software\\LAV\\Video\\HWAccel"

#define LAVC_VIDEO_LOG_FILE L"LAVVideo.txt"

#define DEBUG_FRAME_TIMINGS 0
#define DEBUG_PIXELCONV_TIMINGS 0

struct TimingCache
{
    REFERENCE_TIME rtStart{ 0 };
    REFERENCE_TIME rtStop{ 0 };
};

class __declspec(uuid("EE30215D-164F-4A92-A4EB-9D4C13390F9F")) CLAVVideo
    : public CTransformFilter
    , public ISpecifyPropertyPages2
    , public ILAVVideoSettings
    , public ILAVVideoStatus
    , public ILAVVideoCallback
    , public IPropertyBag
{
  public:
    CLAVVideo(LPUNKNOWN pUnk, HRESULT *phr);
    ~CLAVVideo();

    // IUnknown
    DECLARE_IUNKNOWN;
    STDMETHODIMP NonDelegatingQueryInterface(REFIID riid, void **ppv);

    // ISpecifyPropertyPages2
    STDMETHODIMP GetPages(CAUUID *pPages);
    STDMETHODIMP CreatePage(const GUID &guid, IPropertyPage **ppPage);

    // ILAVVideoSettings
    STDMETHODIMP SetRuntimeConfig(BOOL bRuntimeConfig);
    STDMETHODIMP SetFormatConfiguration(LAVVideoCodec vCodec, BOOL bEnabled);
    STDMETHODIMP_(BOOL) GetFormatConfiguration(LAVVideoCodec vCodec);
    STDMETHODIMP SetNumThreads(DWORD dwNum);
    STDMETHODIMP_(DWORD) GetNumThreads();
    STDMETHODIMP SetStreamAR(DWORD bStreamAR);
    STDMETHODIMP_(DWORD) GetStreamAR();
    STDMETHODIMP SetPixelFormat(LAVOutPixFmts pixFmt, BOOL bEnabled);
    STDMETHODIMP_(BOOL) GetPixelFormat(LAVOutPixFmts pixFmt);
    STDMETHODIMP SetRGBOutputRange(DWORD dwRange);
    STDMETHODIMP_(DWORD) GetRGBOutputRange();

    STDMETHODIMP SetDeintFieldOrder(LAVDeintFieldOrder fieldOrder);
    STDMETHODIMP_(LAVDeintFieldOrder) GetDeintFieldOrder();
    STDMETHODIMP SetDeintForce(BOOL bForce);
    STDMETHODIMP_(BOOL) GetDeintForce();
    STDMETHODIMP SetDeintAggressive(BOOL bAggressive);
    STDMETHODIMP_(BOOL) GetDeintAggressive();

    STDMETHODIMP_(DWORD) CheckHWAccelSupport(LAVHWAccel hwAccel);
    STDMETHODIMP SetHWAccel(LAVHWAccel hwAccel);
    STDMETHODIMP_(LAVHWAccel) GetHWAccel();
    STDMETHODIMP SetHWAccelCodec(LAVVideoHWCodec hwAccelCodec, BOOL bEnabled);
    STDMETHODIMP_(BOOL) GetHWAccelCodec(LAVVideoHWCodec hwAccelCodec);
    STDMETHODIMP SetHWAccelDeintMode(LAVHWDeintModes deintMode);
    STDMETHODIMP_(LAVHWDeintModes) GetHWAccelDeintMode();
    STDMETHODIMP SetHWAccelDeintOutput(LAVDeintOutput deintOutput);
    STDMETHODIMP_(LAVDeintOutput) GetHWAccelDeintOutput();
    STDMETHODIMP SetHWAccelDeintHQ(BOOL bHQ);
    STDMETHODIMP_(BOOL) GetHWAccelDeintHQ();
    STDMETHODIMP SetSWDeintMode(LAVSWDeintModes deintMode);
    STDMETHODIMP_(LAVSWDeintModes) GetSWDeintMode();
    STDMETHODIMP SetSWDeintOutput(LAVDeintOutput deintOutput);
    STDMETHODIMP_(LAVDeintOutput) GetSWDeintOutput();

    STDMETHODIMP SetDeintTreatAsProgressive(BOOL bEnabled);
    STDMETHODIMP_(BOOL) GetDeintTreatAsProgressive();

    STDMETHODIMP SetDitherMode(LAVDitherMode ditherMode);
    STDMETHODIMP_(LAVDitherMode) GetDitherMode();

    STDMETHODIMP SetUseMSWMV9Decoder(BOOL bEnabled);
    STDMETHODIMP_(BOOL) GetUseMSWMV9Decoder();

    STDMETHODIMP SetDVDVideoSupport(BOOL bEnabled);
    STDMETHODIMP_(BOOL) GetDVDVideoSupport();

    STDMETHODIMP SetHWAccelResolutionFlags(DWORD dwResFlags);
    STDMETHODIMP_(DWORD) GetHWAccelResolutionFlags();

    STDMETHODIMP SetTrayIcon(BOOL bEnabled);
    STDMETHODIMP_(BOOL) GetTrayIcon();

    STDMETHODIMP SetDeinterlacingMode(LAVDeintMode deintMode);
    STDMETHODIMP_(LAVDeintMode) GetDeinterlacingMode();

    STDMETHODIMP SetGPUDeviceIndex(DWORD dwDevice);

    STDMETHODIMP_(DWORD) GetHWAccelNumDevices(LAVHWAccel hwAccel);
    STDMETHODIMP GetHWAccelDeviceInfo(LAVHWAccel hwAccel, DWORD dwIndex, BSTR *pstrDeviceName,
                                      DWORD *pdwDeviceIdentifier);

    STDMETHODIMP_(DWORD) GetHWAccelDeviceIndex(LAVHWAccel hwAccel, DWORD *pdwDeviceIdentifier);
    STDMETHODIMP SetHWAccelDeviceIndex(LAVHWAccel hwAccel, DWORD dwIndex, DWORD dwDeviceIdentifier);

    STDMETHODIMP SetH264MVCDecodingOverride(BOOL bEnabled);

    STDMETHODIMP SetEnableCCOutputPin(BOOL bEnabled);

    // ILAVVideoStatus
    STDMETHODIMP_(const WCHAR *) GetActiveDecoderName() { return m_Decoder.GetDecoderName(); }
    STDMETHODIMP GetHWAccelActiveDevice(BSTR *pstrDeviceName);

    // CTransformFilter
    STDMETHODIMP Stop();

    HRESULT CheckInputType(const CMediaType *mtIn);
    HRESULT CheckTransform(const CMediaType *mtIn, const CMediaType *mtOut);
    HRESULT DecideBufferSize(IMemAllocator *pAllocator, ALLOCATOR_PROPERTIES *pprop);
    HRESULT GetMediaType(int iPosition, CMediaType *pMediaType);

    HRESULT SetMediaType(PIN_DIRECTION dir, const CMediaType *pmt);
    HRESULT EndOfStream();
    HRESULT BeginFlush();
    HRESULT EndFlush();
    HRESULT NewSegment(REFERENCE_TIME tStart, REFERENCE_TIME tStop, double dRate);
    HRESULT Receive(IMediaSample *pIn);
    // Caller must already hold m_csReceive (non-recursive).
    HRESULT RedrawStillImageHoldingReceiveLock();

    HRESULT CheckConnect(PIN_DIRECTION dir, IPin *pPin);
    HRESULT BreakConnect(PIN_DIRECTION dir);
    HRESULT CompleteConnect(PIN_DIRECTION dir, IPin *pReceivePin);

    HRESULT StartStreaming();

    int GetPinCount();
    CBasePin *GetPin(int n);

    STDMETHODIMP JoinFilterGraph(IFilterGraph *pGraph, LPCWSTR pName);

    // IPinSegmentEx
    HRESULT EndOfSegment();

    // ILAVVideoCallback
    STDMETHODIMP AllocateFrame(LAVFrame **ppFrame);
    STDMETHODIMP ReleaseFrame(LAVFrame **ppFrame);
    STDMETHODIMP Deliver(LAVFrame *pFrame);
    STDMETHODIMP_(LPWSTR) GetFileExtension();
    STDMETHODIMP_(BOOL) FilterInGraph(PIN_DIRECTION dir, const GUID &clsid)
    {
        if (dir == PINDIR_INPUT) { return FilterInGraphSafe(m_pInput, clsid); } else {
            return FilterInGraphSafe(m_pOutput, clsid);
        }
    }
    STDMETHODIMP_(DWORD) GetDecodeFlags() { return m_dwDecodeFlags; }
    STDMETHODIMP_(CMediaType &) GetInputMediaType() { return m_pInput->CurrentMediaType(); }
    STDMETHODIMP GetLAVPinInfo(LAVPinInfo &info)
    {
        if (m_LAVPinInfoValid)
        {
            info = m_LAVPinInfo;
            return S_OK;
        }
        return E_FAIL;
    }
    STDMETHODIMP_(CBasePin *) GetOutputPin() { return m_pOutput; }
    STDMETHODIMP_(CMediaType &) GetOutputMediaType() { return m_pOutput->CurrentMediaType(); }
    STDMETHODIMP DVDStripPacket(BYTE *&p, long &len)
    {
        static_cast<CDeCSSTransformInputPin *>(m_pInput)->StripPacket(p, len);
        return S_OK;
    }
    STDMETHODIMP_(LAVFrame *) GetFlushFrame();
    STDMETHODIMP ReleaseAllDXVAResources()
    {
        ReleaseLastSequenceFrame();
        return S_OK;
    }
    STDMETHODIMP_(DWORD) GetGPUDeviceIndex() { return m_dwGPUDeviceIndex; }
    STDMETHODIMP_(BOOL) HasDynamicInputAllocator();
    STDMETHODIMP SetX264Build(int nBuild)
    {
        m_X264Build = nBuild;
        return S_OK;
    }
    STDMETHODIMP_(int) GetX264Build() { return m_X264Build; }

    // IPropertyBag
    STDMETHODIMP Read(LPCOLESTR pszPropName, VARIANT *pVar, IErrorLog *pErrorLog);
    STDMETHODIMP Write([[maybe_unused]] LPCOLESTR pszPropName, [[maybe_unused]] VARIANT *pVar) { return E_NOTIMPL; }

  public:
    // Pin Configuration
    static const AMOVIESETUP_MEDIATYPE sudPinTypesIn[];
    static const UINT sudPinTypesInCount;
    static const AMOVIESETUP_MEDIATYPE sudPinTypesOut[];
    static const UINT sudPinTypesOutCount;

  private:
    HRESULT LoadDefaults();
    HRESULT ReadSettings(HKEY rootKey);
    HRESULT LoadSettings();
    HRESULT SaveSettings();

    HRESULT CreateTrayIcon();

    HRESULT CreateDecoder(const CMediaType *pmt);

    HRESULT GetDeliveryBuffer(IMediaSample **ppOut, int width, int height, AVRational ar,
                              DXVA2_ExtendedFormat dxvaExtFormat, REFERENCE_TIME avgFrameDuration);
    HRESULT ReconnectOutput(int width, int height, AVRational ar, DXVA2_ExtendedFormat dxvaExtFlags,
                            REFERENCE_TIME avgFrameDuration, BOOL bDXVA = FALSE);

    HRESULT SetFrameFlags(IMediaSample *pMS, LAVFrame *pFrame);

    HRESULT NegotiatePixelFormat(CMediaType &mt, int width, int height);
    BOOL IsInterlacedOutput();

    HRESULT CheckDirectMode();
    HRESULT DeDirectFrame(LAVFrame *pFrame, bool bDisableDirectMode = true);

    HRESULT Filter(LAVFrame *pFrame);
    HRESULT DeliverToRenderer(LAVFrame *pFrame);

    HRESULT PerformFlush();
    HRESULT ReleaseLastSequenceFrame();
    // Always re-probe downstream (cached FALSE after a premature check skips madVR paths).
    void RefreshMadVRFlags();

    HRESULT GetD3DBuffer(LAVFrame *pFrame);
    HRESULT RedrawStillImage();
    HRESULT SetInDVDMenu(bool menu)
    {
        m_bInDVDMenu = menu;
        return S_OK;
    }

  private:
    friend class CVideoInputPin;
    friend class CVideoOutputPin;
    friend class CDecodeManager;
    friend class CLAVSubtitleProvider;
    friend class CLAVSubtitleConsumer;

    CDecodeManager m_Decoder;

    REFERENCE_TIME m_rtPrevStart{ 0 };
    REFERENCE_TIME m_rtPrevStop{ 0 };
    REFERENCE_TIME m_rtAvgTimePerFrame{ static_cast<REFERENCE_TIME>(AV_NOPTS_VALUE) };

    BOOL m_bForceInputAR{ FALSE };
    BOOL m_bSendMediaType{ FALSE };
    // Stashed ExtFormat MT for sample-only madVR color updates (no pin/RC).
    BOOL m_bMadVRSampleOnlyColor{ FALSE };
    CMediaType m_mtPendingMadVRColor;
    BOOL m_bMadVRExclusiveColorReady{ FALSE };
    BOOL m_bMadVRColorArmed{ FALSE };
    DXVA2_ExtendedFormat m_madVRArmedColor{};
    BOOL m_bPendingMadVRStillRedraw{ FALSE };
    REFERENCE_TIME m_rtMadVRStillClock{ 0 };
    BOOL m_bFlushing{ FALSE };
    BOOL m_bForceFormatNegotiation{ FALSE };

    HRESULT m_hrDeliver{ S_OK };

    CLAVPixFmtConverter m_PixFmtConverter;
    std::wstring m_strExtension;

    BOOL m_bDXVAExtFormatSupport{ TRUE };
    DWORD m_bMadVR{ static_cast<DWORD>(-1) };
    DWORD m_bJRVR{ static_cast<DWORD>(-1) };
    DWORD m_bOverlayMixer{ static_cast<DWORD>(-1) };
    DWORD m_dwDecodeFlags{ 0U };

    BOOL m_bInDVDMenu{ FALSE };

    AVFilterGraph *m_pFilterGraph{ nullptr };
    AVFilterContext *m_pFilterBufferSrc{ nullptr };
    AVFilterContext *m_pFilterBufferSink{ nullptr };

    BOOL m_bDeintFieldRate{ FALSE };
    LAVPixelFormat m_filterPixFmt{ LAVPixFmt_None };
    int m_filterBpp{ 0 };
    int m_filterWidth{ 0 };
    int m_filterHeight{ 0 };
    LAVSWDeintModes m_filterDeintMode{ SWDeintMode_None };
    LAVDeintOutput m_filterDeintOutput{ DeintOutput_FramePerField };
    LAVFrame m_FilterPrevFrame;

    BOOL m_LAVPinInfoValid{ FALSE };
    LAVPinInfo m_LAVPinInfo;
    int m_X264Build{ -1 };

    struct
    {
        AVMasteringDisplayMetadata Mastering;
        AVContentLightMetadata ContentLight;
    } m_SideData;

    CLAVVideoSubtitleInputPin *m_pSubtitleInput{ nullptr };
    CLAVSubtitleConsumer *m_SubtitleConsumer{ nullptr };

    CCCOutputPin *m_pCCOutputPin{ nullptr };

    LAVFrame *m_pLastSequenceFrame{ nullptr };

    AM_SimpleRateChange m_DVDRate{ AM_SimpleRateChange{ static_cast<REFERENCE_TIME>(AV_NOPTS_VALUE), 10000 } };

    BOOL m_bRuntimeConfig{ FALSE };
    struct VideoSettings
    {
        BOOL TrayIcon{ FALSE };
        DWORD StreamAR{ 0U };
        DWORD NumThreads{ 0U };
        std::array<BOOL, Codec_VideoNB> bFormats{};
        BOOL bMSWMV9DMO{ FALSE };
        std::array<BOOL, LAVOutPixFmt_NB> bPixFmts{};
        DWORD RGBRange{ 0U };
        DWORD HWAccel{ 0U };
        std::array<BOOL, HWCodec_NB> bHWFormats{};
        DWORD HWAccelResFlags{ 0U };
        BOOL HWAccelCUVIDXVA{ FALSE };
        DWORD HWDeintMode{ 0U };
        DWORD HWDeintOutput{ 0U };
        DWORD DeintFieldOrder{ 0U };
        LAVDeintMode DeintMode;
        DWORD SWDeintMode{ 0U };
        DWORD SWDeintOutput{ 0U };
        DWORD DitherMode{ 0U };
        BOOL bDVDVideo{ FALSE };
        DWORD HWAccelDeviceDXVA2{ 0U };
        DWORD HWAccelDeviceDXVA2Desc{ 0U };
        DWORD HWAccelDeviceD3D11{ 0U };
        DWORD HWAccelDeviceD3D11Desc{ 0U };
        BOOL bH264MVCOverride{ FALSE };
        BOOL bCCOutputPinEnabled{ FALSE };
    } m_settings;

    DWORD m_dwGPUDeviceIndex{ DWORD_MAX };

    CBaseTrayIcon *m_pTrayIcon{ nullptr };

#ifdef DEBUG
    FloatingAverage<double> m_pixFmtTimingAvg;
#endif
};
