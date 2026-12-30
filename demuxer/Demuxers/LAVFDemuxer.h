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

#include "BaseDemuxer.h"
#include "DSMResourceBag.h"
#include "FontInstaller.h"
#include "IKeyFrameInfo.h"
#include "ITrackInfo.h"

#ifdef _WIN32
#include <Qnetwork.h>
#endif

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <ctime>
#include <set>
#include <sstream>


#define SUBMODE_FORCED_PGS_ONLY 0xFF

class FormatInfo;
class CBDDemuxer;
struct AVBSFContext;

#define FFMPEG_FILE_BUFFER_SIZE 32768 // default reading size for ffmpeg
class CLAVFDemuxer
    : public CBaseDemuxer
    , public CDSMResourceBag
    , public IAMExtendedSeeking
    , public IKeyFrameInfo
    , public ITrackInfo
    , public IAMMediaContent
    , public IPropertyBag
{
  public:
    CLAVFDemuxer(CCritSec *pLock, ILAVFSettingsInternal *settings);
    ~CLAVFDemuxer();

    friend class LavUnitDemuxerAccess;

    static std::set<FormatInfo> GetFormatList();

    // IUnknown
    DECLARE_IUNKNOWN
    STDMETHODIMP NonDelegatingQueryInterface(REFIID riid, void **ppv);

    // IDispatch
    STDMETHODIMP GetTypeInfoCount([[maybe_unused]] UINT *pctinfo) { return E_NOTIMPL; }
    STDMETHODIMP GetTypeInfo([[maybe_unused]] UINT itinfo, [[maybe_unused]] LCID lcid, [[maybe_unused]] ITypeInfo **pptinfo)
    {
        return E_NOTIMPL;
    }
    STDMETHODIMP GetIDsOfNames([[maybe_unused]] REFIID riid, [[maybe_unused]] OLECHAR **rgszNames, [[maybe_unused]] UINT cNames,
                               [[maybe_unused]] LCID lcid, [[maybe_unused]] DISPID *rgdispid)
    {
        return E_NOTIMPL;
    }
    STDMETHODIMP Invoke([[maybe_unused]] DISPID dispidMember, [[maybe_unused]] REFIID riid, [[maybe_unused]] LCID lcid,
                        [[maybe_unused]] WORD wFlags, [[maybe_unused]] DISPPARAMS *pdispparams, [[maybe_unused]] VARIANT *pvarResult,
                        [[maybe_unused]] EXCEPINFO *pexcepinfo, [[maybe_unused]] UINT *puArgErr)
    {
        return E_NOTIMPL;
    }

    // CBaseDemuxer
    STDMETHODIMP Open(LPCOLESTR pszFileName, LPCOLESTR pszUserAgent = nullptr, LPCOLESTR pszReferrer = nullptr);
    STDMETHODIMP Start();
    STDMETHODIMP AbortOpening(int mode = 1, int timeout = 0);
    LONG InterruptForSeek();
    bool BeginSeek(LONG serial);
    void EndSeek(LONG serial);
    bool IsAborting() const;
    REFERENCE_TIME GetDuration() const;
    STDMETHODIMP GetNextPacket(Packet **ppPacket);
    STDMETHODIMP Seek(REFERENCE_TIME rTime);
    STDMETHODIMP Reset();
    const char *GetContainerFormat() const;
    virtual DWORD GetContainerFlags() { return m_bTSDiscont ? LAVFMT_TS_DISCONT : 0; }

    STDMETHODIMP SetTitle(int idx);
    STDMETHODIMP_(int) GetTitle();
    STDMETHODIMP GetTitleInfo(int idx, REFERENCE_TIME *rtDuration, WCHAR **ppszName);
    STDMETHODIMP_(int) GetNumTitles();

    void SettingsChanged(ILAVFSettingsInternal *pSettings);

    // Select the best video stream
    const stream *SelectVideoStream();
    const stream *SelectVideoELStream(DWORD dwVideoStreamPID);
    // Select the best audio stream
    const stream *SelectAudioStream(std::list<std::string> prefLanguages);
    // Select the best subtitle stream
    const stream *SelectSubtitleStream(std::list<CSubtitleSelector> subtitleSelectors, std::string audioLanguage);

    HRESULT SetActiveStream(StreamType type, int pid);

    STDMETHODIMP_(DWORD) GetStreamFlags(DWORD dwStream);
    STDMETHODIMP_(int) GetPixelFormat(DWORD dwStream);
    STDMETHODIMP_(int) GetHasBFrames(DWORD dwStream);
    STDMETHODIMP GetSideData(DWORD dwStream, GUID guidType, const BYTE **pData, std::size_t *pSize);

    // IAMExtendedSeeking
    STDMETHODIMP get_ExSeekCapabilities(long *pExCapabilities);
    STDMETHODIMP get_MarkerCount(long *pMarkerCount);
    STDMETHODIMP get_CurrentMarker(long *pCurrentMarker);
    STDMETHODIMP GetMarkerTime(long MarkerNum, double *pMarkerTime);
    STDMETHODIMP GetMarkerName(long MarkerNum, BSTR *pbstrMarkerName);
    STDMETHODIMP put_PlaybackSpeed([[maybe_unused]] double Speed) { return E_NOTIMPL; }
    STDMETHODIMP get_PlaybackSpeed([[maybe_unused]] double *pSpeed) { return E_NOTIMPL; }

    // IKeyFrameInfo
    STDMETHODIMP GetKeyFrameCount(UINT &nKFs);
    STDMETHODIMP GetKeyFrames(const GUID *pFormat, REFERENCE_TIME *pKFs, UINT &nKFs);

    // ITrackInfo
    STDMETHODIMP_(UINT) GetTrackCount();

    // \param aTrackIdx the track index (from 0 to GetTrackCount()-1)
    STDMETHODIMP_(BOOL) GetTrackInfo(UINT aTrackIdx, struct TrackElement *pStructureToFill);

    // Get an extended information struct relative to the track type
    STDMETHODIMP_(BOOL) GetTrackExtendedInfo(UINT aTrackIdx, void *pStructureToFill);

    STDMETHODIMP_(BSTR) GetTrackCodecID([[maybe_unused]] UINT aTrackIdx) { return nullptr; }
    STDMETHODIMP_(BSTR) GetTrackName(UINT aTrackIdx);
    STDMETHODIMP_(BSTR) GetTrackCodecName(UINT aTrackIdx);
    STDMETHODIMP_(BSTR) GetTrackCodecInfoURL([[maybe_unused]] UINT aTrackIdx) { return nullptr; }
    STDMETHODIMP_(BSTR) GetTrackCodecDownloadURL([[maybe_unused]] UINT aTrackIdx) { return nullptr; }

    // IAMMediaContent
    STDMETHODIMP get_AuthorName(BSTR *pbstrAuthorName) { return GetBSTRMetadata("artist", pbstrAuthorName); }
    STDMETHODIMP get_Title(BSTR *pbstrTitle) { return GetBSTRMetadata("title", pbstrTitle); }
    STDMETHODIMP get_Rating([[maybe_unused]] BSTR *pbstrRating) { return E_NOTIMPL; }
    STDMETHODIMP get_Description(BSTR *pbstrDescription)
    {
        HRESULT hr{ GetBSTRMetadata("comment", pbstrDescription) };
        if (hr == VFW_E_NOT_FOUND) {
            hr = GetBSTRMetadata("description", pbstrDescription);
        }
        return hr;
    }
    STDMETHODIMP get_Copyright(BSTR *pbstrCopyright) { return GetBSTRMetadata("copyright", pbstrCopyright); }
    STDMETHODIMP get_BaseURL([[maybe_unused]] BSTR *pbstrBaseURL) { return E_NOTIMPL; }
    STDMETHODIMP get_LogoURL([[maybe_unused]] BSTR *pbstrLogoURL) { return E_NOTIMPL; }
    STDMETHODIMP get_LogoIconURL([[maybe_unused]] BSTR *pbstrLogoURL) { return E_NOTIMPL; }
    STDMETHODIMP get_WatermarkURL([[maybe_unused]] BSTR *pbstrWatermarkURL) { return E_NOTIMPL; }
    STDMETHODIMP get_MoreInfoURL([[maybe_unused]] BSTR *pbstrMoreInfoURL) { return E_NOTIMPL; }
    STDMETHODIMP get_MoreInfoBannerImage([[maybe_unused]] BSTR *pbstrMoreInfoBannerImage) { return E_NOTIMPL; }
    STDMETHODIMP get_MoreInfoBannerURL([[maybe_unused]] BSTR *pbstrMoreInfoBannerURL) { return E_NOTIMPL; }
    STDMETHODIMP get_MoreInfoText([[maybe_unused]] BSTR *pbstrMoreInfoText) { return E_NOTIMPL; }

    // IPropertyBag
    STDMETHODIMP Read(LPCOLESTR pszPropName, VARIANT *pVar, IErrorLog *pErrorLog);
    STDMETHODIMP Write(LPCOLESTR pszPropName, VARIANT *pVar);

    STDMETHODIMP OpenInputStream(AVIOContext *byteContext, LPCOLESTR pszFileName = nullptr,
                                 const char *format = nullptr, BOOL bForce = FALSE, BOOL bFileSource = FALSE,
                                 LPCOLESTR pszUserAgent = nullptr, LPCOLESTR pszReferrer = nullptr);
    STDMETHODIMP SeekByte(std::int64_t pos, int flags);

    AVStream *GetAVStreamByPID(int pid);
    void UpdateSubStreams();
    [[nodiscard]] constexpr unsigned int GetNumStreams() const noexcept { return m_avFormat->nb_streams; }

    REFERENCE_TIME GetStartTime() const;
    void SetBluRay(CBDDemuxer *pBluRay) { m_pBluRay = pBluRay; }

    void AddMPEGTSStream(int pid, std::uint32_t stream_type);

  private:
    STDMETHODIMP AddStream(int streamId, bool bIsVideoEnhancementLayer = false);
    STDMETHODIMP CreateStreams();
    STDMETHODIMP InitAVFormat(LPCOLESTR pszFileName, BOOL bForce);
    void CleanupAVFormat();
    void UpdateParserFlags(AVStream *st);

    void FlushOnSeek();

    REFERENCE_TIME ConvertTimestampToRT(std::int64_t pts, int num, int den,
                                        std::int64_t starttime = static_cast<std::int64_t>(AV_NOPTS_VALUE)) const;
    std::int64_t ConvertRTToTimestamp(REFERENCE_TIME timestamp, int num, int den,
                                 std::int64_t starttime = static_cast<std::int64_t>(AV_NOPTS_VALUE)) const;

    int GetStreamIdxFromTotalIdx(std::size_t index) const;
    const CBaseDemuxer::stream *GetStreamFromTotalIdx(std::size_t index) const;
    HRESULT CheckBDM2TSCPLI(LPCOLESTR pszFileName);

    HRESULT UpdateForcedSubtitleStream(unsigned audio_pid);

    static int avio_interrupt_cb(void *opaque);

    STDMETHODIMP GetBSTRMetadata(const char *key, BSTR *pbstrValue, int stream = -1);
    STDMETHODIMP CreatePacketMediaType(Packet *pPacket, enum AVCodecID codec_id, BYTE *extradata, int extradata_size,
                                       BYTE *paramchange, int paramchange_size);
    STDMETHODIMP ParseICYMetadataPacket();

    STDMETHODIMP QueueMVCExtension(Packet *pPacket);
    STDMETHODIMP FlushMVCExtensionQueue();
    STDMETHODIMP CombineMVCBaseExtension(Packet *pBasePacket);

    STDMETHODIMP CreateDOVIEnhancementLayerSubStream(DWORD dwParentStream);
    STDMETHODIMP FlushDOVIRPUMergeQueues();

    STDMETHODIMP FetchDOVIPacket(Packet **ppPacket);
    STDMETHODIMP CombineDOVIRPU(Packet *pPacket);
    Packet *CreateRPUPacketFromEL(Packet *pPacketEL);

  private:
    friend class CBDDemuxer;
    AVFormatContext *m_avFormat{ nullptr };
    const char *m_pszInputFormat{ nullptr };

    BOOL m_bMatroska{ FALSE };
    BOOL m_bOgg{ FALSE };
    BOOL m_bAVI{ FALSE };
    BOOL m_bMPEGTS{ FALSE };
    BOOL m_bMPEGPS{ FALSE };
    BOOL m_bRM{ FALSE };
    BOOL m_bPMP{ FALSE };
    BOOL m_bMP4{ FALSE };

    BOOL m_bTSDiscont{ FALSE };
    BOOL m_bSubStreams{ FALSE };
    BOOL m_bVC1Correction{ FALSE };
    BOOL m_bVC1SeenTimestamp{ FALSE };
    BOOL m_bPGSNoParsing{ FALSE };

    BOOL m_bH264MVCCombine{ FALSE };
    int m_nH264MVCBaseStream{ -1 };
    int m_nH264MVCExtensionStream{ -1 };
    std::deque<Packet *> m_MVCExtensionQueue;

    int m_ForcedSubStream{ -1 };
    unsigned int m_program{ 0U };

    REFERENCE_TIME m_rtCurrent{ 0 };

    AVStreamParseType *m_stOrigParser{ nullptr };

    CFontInstaller *m_pFontInstaller{ nullptr };
    ILAVFSettingsInternal *m_pSettings{ nullptr };

    BOOL m_bEnableTrackInfo{ TRUE };

    CBDDemuxer *m_pBluRay{ nullptr };

    LONG m_Abort{ 0 };
    std::time_t m_timeAbort{ 0 };
    std::time_t m_timeOpening{ 0 };

    // Seek skips. m_ReadInterrupt drops the packet read already in progress.
    // m_SeekLimitSerial owns m_SeekDeadline so a finished skip cannot clear a
    // newer skip's limit.
    LONG m_ReadInterrupt{ 0 };
    LONG m_SeekSerial{ 0 };
    LONG m_SeekLimitSerial{ 0 };
    LONGLONG m_SeekDeadline{ 0 };

    struct
    {
        AVBSFContext *bsf{ nullptr };

        int nBLStreamId{ -1 };
        int nELStreamId{ -1 };

        int nBLNALSize{ -1 };
        int nELNALSize{ -1 };

        bool bBSFSplit{ false };
        bool bRPUMerge{ false };

        std::deque<Packet *> queueBLPackets;
        std::deque<Packet *> queueRPU;
        std::deque<Packet *> queueMergedPackets;
    } m_DOVI{};
};
