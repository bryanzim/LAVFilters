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

#include "LAVFDemuxer.h"

#include "BDDemuxer.h"
#include "CueSheet.h"
#include "ExtradataParser.h"
#include "H264Nalu.h"
#include "ILAVPinInfo.h"
#include "IMediaSideDataFFmpeg.h"
#include "lavf_log.h"
#include "LAVFStreamInfo.h"
#include "LAVFUtils.h"
#include "LAVFVideoHelper.h"
#include "LAVSplitterSettingsInternal.h"
#include "moreuuids.h"

extern "C"
{
    enum AVCodecID ff_get_pcm_codec_id(int bps, int flt, int be, int sflags);

#include <libavcodec/bsf.h>
#include <libavformat/demux.h>
#include <libavformat/isom.h>
#include <libavformat/matroska.h>
#include <libavformat/mpegts.h>
#include <libavutil/avstring.h>
#include <libavutil/dovi_meta.h>
}

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <ctime>
#include <cwchar>
#include <string>
#include <vector>

extern "C"
{
    struct CodecMime
    {
        std::array<char, 32U> str{};
        enum AVCodecID id;
    };
}


#define AVFORMAT_OPEN_TIMEOUT 20
// A keyframe scan is allowed this many seconds, then the skip gives up.
#define AVFORMAT_SEEK_TIMEOUT 5

extern void lavf_get_iformat_infos(const AVInputFormat *pFormat, const char **pszName, const char **pszDescription);

static const AVRational AV_RATIONAL_TIMEBASE{ 1, AV_TIME_BASE };

std::set<FormatInfo> CLAVFDemuxer::GetFormatList()
{
    std::set<FormatInfo> formats;
    const AVInputFormat *f{ nullptr };
    void *state{ nullptr };

    while ((f = av_demuxer_iterate(&state)) != nullptr)
    {
        FormatInfo format;
        lavf_get_iformat_infos(f, &format.strName, &format.strDescription);
        if (format.strName) {
            formats.insert(format);
        }
    }
    return formats;
}

CLAVFDemuxer::CLAVFDemuxer(CCritSec *pLock, ILAVFSettingsInternal *settings)
    : CBaseDemuxer(L"lavf demuxer", pLock)
{
#ifdef DEBUG
    DbgSetModuleLevel(LOG_CUSTOM1, DWORD_MAX); // FFMPEG messages use custom1
    av_log_set_callback(lavf_log_callback);
#else
    av_log_set_callback(nullptr);
#endif

    m_bSubStreams = settings->GetSubstreamsEnabled();

    m_pSettings = settings;

    std::array<WCHAR, 1024U> fileName{};
    GetModuleFileName(nullptr, fileName.data(), 1024);
    const WCHAR * file{ PathFindFileName(fileName.data()) };

    if (::_wcsicmp(file, L"zplayer.exe") == 0)
    {
        m_bEnableTrackInfo = FALSE;

        // TrackInfo is only properly handled in ZoomPlayer 8.0.0.74 and above
        const DWORD dwVersionSize{ GetFileVersionInfoSize(fileName.data(), nullptr) };
        if (dwVersionSize > 0)
        {
            void * versionInfo{ CoTaskMemAlloc(dwVersionSize) };
            if (!versionInfo) {
                return;
            }
            GetFileVersionInfo(fileName.data(), 0, dwVersionSize, versionInfo);
            VS_FIXEDFILEINFO *info;
            unsigned cbInfo{};
            BOOL bInfoPresent{ VerQueryValue(versionInfo, TEXT("\\"), reinterpret_cast<LPVOID *>(&info), &cbInfo) };
            if (bInfoPresent)
            {
                std::uint64_t version{ info->dwFileVersionMS };
                version <<= 32;
                version += info->dwFileVersionLS;
                if (version >= 0x000800000000004A) {
                    m_bEnableTrackInfo = TRUE;
                }
            }
            CoTaskMemFree(versionInfo);
        }
    }
}

CLAVFDemuxer::~CLAVFDemuxer()
{
    CleanupAVFormat();
    SAFE_DELETE(m_pFontInstaller);
}

STDMETHODIMP CLAVFDemuxer::NonDelegatingQueryInterface(REFIID riid, void **ppv)
{
    CheckPointer(ppv, E_POINTER);

    *ppv = nullptr;

    return QI(IKeyFrameInfo) m_bEnableTrackInfo &&
           QI(ITrackInfo) QI2(IAMExtendedSeeking) QI2(IAMMediaContent) QI(IPropertyBag)
               QI(IDSMResourceBag) __super::NonDelegatingQueryInterface(riid, ppv);
}

/////////////////////////////////////////////////////////////////////////////
// Demuxer Functions
STDMETHODIMP CLAVFDemuxer::Open(LPCOLESTR pszFileName, LPCOLESTR pszUserAgent, LPCOLESTR pszReferrer)
{
    return OpenInputStream(nullptr, pszFileName, nullptr, TRUE, false, pszUserAgent, pszReferrer);
}

STDMETHODIMP CLAVFDemuxer::Start()
{
    if (m_bH264MVCCombine)
    {
        CMediaType * pmt{ m_pSettings->GetOutputMediatype(m_nH264MVCBaseStream) };
        if (pmt)
        {
            if ((pmt->subtype != MEDIASUBTYPE_AMVC) && (pmt->subtype != MEDIASUBTYPE_MVC1))
            {
                DbgLog(
                    (LOG_TRACE, 10,
                     L"CLAVFDemuxer::Start(): Disabling MVC demuxing, downstream did not select an appropriate type"));
                m_bH264MVCCombine = FALSE;
                m_nH264MVCBaseStream = -1;
                m_nH264MVCExtensionStream = -1;
            }
        }
    }

    if (m_avFormat) {
        av_read_play(m_avFormat);
    }

    return S_OK;
}

STDMETHODIMP CLAVFDemuxer::AbortOpening(int mode, int timeout)
{
    m_timeAbort = timeout ? std::time(nullptr) + timeout : 0;
    InterlockedExchange(&m_Abort, mode);
    return S_OK;
}

LONG CLAVFDemuxer::InterruptForSeek()
{
    const LONG serial{ static_cast<LONG>(InterlockedIncrement(&m_SeekSerial)) };
    // The demux thread is blocked in the current packet read. Fail that read
    // now. BeginSeek() arms the keyframe-scan deadline once this skip actually
    // starts, so the deadline is not spent waiting for the old read.
    InterlockedExchange(&m_ReadInterrupt, 1);
    return serial;
}

bool CLAVFDemuxer::BeginSeek(LONG serial)
{
    if (InterlockedCompareExchange(&m_SeekSerial, 0, 0) != serial) {
        return false;
    }

    const LONGLONG deadline{ static_cast<LONGLONG>(std::time(nullptr)) + AVFORMAT_SEEK_TIMEOUT };
    InterlockedExchange64(&m_SeekDeadline, deadline);
    InterlockedExchange(&m_SeekLimitSerial, serial);
    InterlockedExchange(&m_ReadInterrupt, 0);

    if (InterlockedCompareExchange(&m_SeekSerial, 0, 0) != serial)
    {
        // A newer skip replaced this one while the interrupt was cleared.
        InterlockedExchange(&m_ReadInterrupt, 1);
        return false;
    }
    return true;
}

void CLAVFDemuxer::EndSeek(LONG serial)
{
    // Compare-exchange so a newer skip's deadline stays armed.
    InterlockedCompareExchange(&m_SeekLimitSerial, 0, serial);
    if (InterlockedCompareExchange(&m_SeekSerial, 0, 0) == serial) {
        InterlockedExchange(&m_ReadInterrupt, 0);
    }
}

bool CLAVFDemuxer::IsAborting() const
{
    return InterlockedCompareExchange(const_cast<LONG *>(&m_Abort), 0, 0) != 0;
}

int CLAVFDemuxer::avio_interrupt_cb(void *opaque)
{
    CLAVFDemuxer * demux{ reinterpret_cast<CLAVFDemuxer *>(opaque) };

    // Check for file opening timeout
    const std::time_t now{ std::time(nullptr) };
    if ((demux->m_timeOpening) && (now > (demux->m_timeOpening + AVFORMAT_OPEN_TIMEOUT))) {
        return 1;
    }

    if ((InterlockedCompareExchange(&demux->m_Abort, 0, 0)) && (now > demux->m_timeAbort)) {
        return 1;
    }

    if (InterlockedCompareExchange(&demux->m_ReadInterrupt, 0, 0)) {
        return 1;
    }

    const LONG limitSerial{ static_cast<LONG>(InterlockedCompareExchange(&demux->m_SeekLimitSerial, 0, 0)) };
    if ((limitSerial != 0) && (limitSerial == InterlockedCompareExchange(&demux->m_SeekSerial, 0, 0)))
    {
        const LONGLONG deadline{ InterlockedCompareExchange64(&demux->m_SeekDeadline, 0, 0) };
        if ((deadline != 0) && (static_cast<LONGLONG>(now) > deadline)) {
            return 1;
        }
    }

    return 0;
}

static std::array<LPCWSTR, 11U> wszImageExtensions{ 
    L".png",  L".mng",  L".pns", // PNG
    L".tif",  L".tiff",          // TIFF
    L".jpeg", L".jpg",  L".jps", // JPEG
    L".tga",                     // TGA
    L".bmp",                     // BMP
    L".j2c",                     // JPEG2000
};

static std::array<LPCWSTR, 2U> wszBlockedExtensions{ L".ifo", L".bup"};

static const std::array<std::pair<const char *, const char *>, 14U> rtmpParametersTranslate{ 
    std::make_pair("app", "rtmp_app"),
    std::make_pair("buffer", "rtmp_buffer"),
    std::make_pair("conn", "rtmp_conn"),
    std::make_pair("flashVer", "rtmp_flashver"),
    std::make_pair("rtmp_flush_interval", "rtmp_flush_interval"),
    std::make_pair("live", "rtmp_live"),
    std::make_pair("pageUrl", "rtmp_pageurl"),
    std::make_pair("playpath", "rtmp_playpath"),
    std::make_pair("subscribe", "rtmp_subscribe"),
    std::make_pair("swfHash", "rtmp_swfhash"),
    std::make_pair("swfSize", "rtmp_swfsize"),
    std::make_pair("swfUrl", "rtmp_swfurl"),
    std::make_pair("swfVfy", "rtmp_swfverify"),
    std::make_pair("tcUrl", "rtmp_tcurl")};

STDMETHODIMP CLAVFDemuxer::OpenInputStream(AVIOContext *byteContext, LPCOLESTR pszFileName, const char *format,
                                           BOOL bForce, BOOL bFileSource, LPCOLESTR pszUserAgent,
                                           LPCOLESTR pszReferrer)
{
    const CAutoLock lock{ m_pLock };
    HRESULT hr{ S_OK };

    int ret; // return code from avformat functions

    // Convert the filename from wchar to char for avformat
    char *fileName{ nullptr };
    if (pszFileName) {
        fileName = CoTaskGetMultiByteFromWideChar(CP_UTF8, 0, pszFileName, -1);
    }

    if (fileName == nullptr)
    {
        fileName = reinterpret_cast<char *>(CoTaskMemAlloc(1));
        *fileName = 0;
    }

    // handle pipe, we only support stdin pipes
    if (::_strnicmp("pipe://", fileName, 7) == 0)
    {
        // convert pipe://stdin to pipe:0
        fileName[5U] = '0';
        fileName[6U] = 0;
    }

    // mms:// becomes mmsh://. That inserts one character, so the buffer has to grow.
    if (::_strnicmp("mms:", fileName, 4) == 0)
    {
        // the string grows by one char, make room for it and the terminator
        const std::size_t len{ std::strlen(fileName) };
        char * newFileName{ reinterpret_cast<char *>(CoTaskMemRealloc(fileName, len + 2)) };
        if (newFileName == nullptr)
        {
            SAFE_CO_FREE(fileName);
            return E_OUTOFMEMORY;
        }
        fileName = newFileName;
        std::memmove(fileName + 1, fileName, len + 1);
        std::memcpy(fileName, "mmsh", 4);
    }

    // replace "icyx" protocol by http
    if (::_strnicmp("icyx:", fileName, 5) == 0)
    {
        std::memcpy(fileName, "http", 4);
    }

    char *rtmp_prameters{ nullptr };
    const char *rtsp_transport{ nullptr };
    // check for rtsp transport protocol options
    if (::_strnicmp("rtsp", fileName, 4) == 0)
    {
        if (::_strnicmp("rtspu:", fileName, 6) == 0)
        {
            rtsp_transport = "udp";
        }
        else if (::_strnicmp("rtspm:", fileName, 6) == 0)
        {
            rtsp_transport = "udp_multicast";
        }
        else if (::_strnicmp("rtspt:", fileName, 6) == 0)
        {
            rtsp_transport = "tcp";
        }
        else if (::_strnicmp("rtsph:", fileName, 6) == 0)
        {
            rtsp_transport = "http";
        }

        // replace "rtsp[u|m|t|h]" protocol by rtsp
        if (rtsp_transport != nullptr)
        {
            std::memmove(fileName + 4, fileName + 5, std::strlen(fileName) - 4);
        }
    }
    else if (::_strnicmp("rtmp", fileName, 4) == 0)
    {
        rtmp_prameters = std::strchr(fileName, ' ');
        if (rtmp_prameters)
        {
            *rtmp_prameters = '\0'; // Trim not supported part form fileName
        }
    }

    const AVIOInterruptCB cb{ avio_interrupt_cb, this };

trynoformat:
    // Create the avformat_context
    m_avFormat = avformat_alloc_context();
    m_avFormat->pb = byteContext;
    m_avFormat->interrupt_callback = cb;

    if (m_avFormat->pb) {
        m_avFormat->flags |= AVFMT_FLAG_CUSTOM_IO;
    }

    const AVInputFormat *inputFormat{ nullptr };
    if (format)
    {
        inputFormat = av_find_input_format(format);
    }
    else if (pszFileName)
    {
        LPWSTR extension{ PathFindExtensionW(pszFileName) };
        for (int i{ 0 }; i < countof(wszImageExtensions); ++i)
        {
            if (::_wcsicmp(extension, wszImageExtensions[i]) == 0)
            {
                if (byteContext)
                {
                    inputFormat = av_find_input_format("image2pipe");
                }
                else
                {
                    inputFormat = av_find_input_format("image2");
                }
                break;
            }
        }

        if ((byteContext == nullptr) || bFileSource)
        {
            for (int i{ 0 }; i < countof(wszBlockedExtensions); ++i)
            {
                if (::_wcsicmp(extension, wszBlockedExtensions[i]) == 0)
                {
                    goto done;
                }
            }
        }
    }

    if ((inputFormat == nullptr) && byteContext)
    {
        ret = av_probe_input_buffer2(byteContext, &inputFormat, fileName, m_avFormat, 0, m_avFormat->format_probesize);
        if ((ret >= 0) && inputFormat)
        {
            DbgLog((LOG_TRACE, 10, TEXT("::OpenInputStream(): av_probe_input_buffer2 probed format %S with score %d"), inputFormat->name, ret));

            // disable custom IO for HLS and DASH, if we have an URL to load from
            if (fileName && fileName[0U] && (
                (std::strcmp(inputFormat->name, "hls")  == 0) ||
                (std::strcmp(inputFormat->name, "dash") == 0)
                ))
            {
                m_avFormat->pb = nullptr;
                m_avFormat->flags &= ~AVFMT_FLAG_CUSTOM_IO;
            }
        }
    }

    // Disable loading of external mkv segments, if required
    if (!m_pSettings->GetLoadMatroskaExternalSegments()) {
        m_avFormat->flags |= AVFMT_FLAG_NOEXTERNAL;
    }

    // demuxer/protocol options
    AVDictionary *options{ nullptr };
    // tcp_open copies this onto the connect timeout as well, and its default
    // connect timeout is 5 seconds, so keep the same value. Each later read
    // then fails after 5 seconds with no data instead of waiting forever.
    // AbortOpening() still returns sooner: the wait polls the interrupt callback.
    av_dict_set(&options, "rw_timeout", "5000000", 0);
    av_dict_set(&options, "icy", "1", 0);               // request ICY metadata
    av_dict_set(&options, "advanced_editlist", "0", 0); // disable broken mov editlist handling
    av_dict_set(&options, "reconnect", "1", 0);         // for http, reconnect if we get disconnected
    av_dict_set(&options, "skip_clear", "1", 0);        // mpegts program handling
    av_dict_set(&options, "max_reload", "7", 0);        // playlist reloading for HLS
    av_dict_set(&options, "extension_picky", "0", 0);   // less strict HLS parsing

    if (pszUserAgent)
    {
        char * strUserAgent{ CoTaskGetMultiByteFromWideChar(CP_UTF8, 0, pszUserAgent, -1) };
        if (strUserAgent && *strUserAgent) { // if valid, and non-empty
            av_dict_set(&options, "user_agent", strUserAgent, 0);
        }

        SAFE_CO_FREE(strUserAgent);
    }

    if (pszReferrer != nullptr)
    {
        char * strReferrer{ CoTaskGetMultiByteFromWideChar(CP_UTF8, 0, pszReferrer, -1) };
        if (strReferrer && *strReferrer) { // if valid, and non-empty
            av_dict_set(&options, "referer", strReferrer, 0);
        }

        SAFE_CO_FREE(strReferrer);
    }
    else
    {
        av_dict_set(&options, "referer", fileName, 0); // for http, send self as referer if none was specified explicitly
    }

    if (rtsp_transport != nullptr)
    {
        av_dict_set(&options, "rtsp_transport", rtsp_transport, 0);
    }

    if (rtmp_prameters != nullptr)
    {
        // copy into a buffer sized to fit, the parameters can be of any length
        std::vector<char> buff(rtmp_prameters + 1, rtmp_prameters + std::strlen(rtmp_prameters + 1) + 2);
        char *next_token{ nullptr };
        bool bSwfVerify{ false };

        const char * token{ ::strtok_s(buff.data(), " ", &next_token) };
        while (token)
        {
            for (std::size_t i{ 0U }; i < rtmpParametersTranslate.size(); ++i)
            {
                const std::size_t len{ std::strlen(rtmpParametersTranslate[i].first) };
                if (::_strnicmp(token, rtmpParametersTranslate[i].first, len) == 0)
                {
                    if ((std::strlen(token) > len + 1) && (token[len] == '='))
                    {
                        if (::_strnicmp("swfVfy", rtmpParametersTranslate[i].first, len) == 0)
                        {
                            bSwfVerify = token[len + 1] == '1';
                            continue;
                        }
                        else if (::_strnicmp("live", rtmpParametersTranslate[i].first, len) == 0)
                        {
                            if (token[len + 1] == '1')
                            {
                                av_dict_set(&options, rtmpParametersTranslate[i].second, "live", 0);
                            }
                            else if (token[len + 1] == '0')
                            {
                                av_dict_set(&options, rtmpParametersTranslate[i].second, "recorded", 0);
                            }
                            continue;
                        }
                        av_dict_set(&options, rtmpParametersTranslate[i].second, token + len + 1, 0);
                    }
                }
            }
            token = ::strtok_s(nullptr, " ", &next_token);
        }

        if (bSwfVerify)
        {
            const AVDictionaryEntry * swfUrlEntry{ av_dict_get(options, "rtmp_swfurl", nullptr, 0) };
            if (swfUrlEntry)
            {
                av_dict_set(&options, "rtmp_swfverify", swfUrlEntry->value, 0);
            }
        }
    }

    m_timeOpening = std::time(nullptr);
    ret = avformat_open_input(&m_avFormat, fileName, inputFormat, &options);
    av_dict_free(&options);
    if (ret < 0)
    {
        DbgLog((LOG_ERROR, 0, TEXT("::OpenInputStream(): avformat_open_input failed (%d)"), ret));
        if (format)
        {
            DbgLog((LOG_ERROR, 0, TEXT(" -> trying again without specific format")));
            format = nullptr;
            avformat_close_input(&m_avFormat);
            if (byteContext)
            {
                avio_seek(byteContext, 0, SEEK_SET);
            }
            goto trynoformat;
        }
        goto done;
    }
    DbgLog((LOG_TRACE, 10,
            TEXT("::OpenInputStream(): avformat_open_input opened file of type '%S' (took %I64d seconds)"),
            m_avFormat->iformat->name, std::time(nullptr) - m_timeOpening));
    m_timeOpening = 0;

    CHECK_HR(hr = InitAVFormat(pszFileName, bForce));

    SAFE_CO_FREE(fileName);
    return S_OK;
done:
    CleanupAVFormat();
    SAFE_CO_FREE(fileName);
    return E_FAIL;
}

void CLAVFDemuxer::AddMPEGTSStream(int pid, std::uint32_t stream_type)
{
    if (m_avFormat)
    {
        int program{ -1 };
        if (m_avFormat->nb_programs > 0)
        {
            const unsigned nb_streams{ 0U };
            for (unsigned i{ 0U }; i < m_avFormat->nb_programs; ++i)
            {
                if (m_avFormat->programs[i]->nb_stream_indexes > nb_streams) {
                    program = i;
                }
            }
        }
        avpriv_mpegts_add_stream(m_avFormat, pid, stream_type, program >= 0 ? m_avFormat->programs[program]->id : -1);
    }
}

HRESULT CLAVFDemuxer::CheckBDM2TSCPLI(LPCOLESTR pszFileName)
{
    const std::size_t len{ std::wcslen(pszFileName) };

    if ((len <= 23) || ((::_wcsnicmp(pszFileName + len - 23, L"\\BDMV\\STREAM\\", 13) != 0) &&
                      ((len <= 28) || (::_wcsnicmp(pszFileName + len - 28, L"\\BDMV\\STREAM\\SSIF\\", 18) != 0)))) {
        return E_FAIL;
    }

    // Get the base file name (should be a number, like 00000)
    const WCHAR * file{ pszFileName + (len - 10) };
    std::array<WCHAR, 6U> basename{};
    ::wcsncpy_s(basename.data(), basename.size(),  file, 5);
    basename[5U] = 0;

    // Convert to UTF-8 path
    std::size_t a_len{ static_cast<std::size_t>(WideCharToMultiByte(CP_UTF8, 0, pszFileName, -1, nullptr, 0, nullptr, nullptr)) };
    a_len += 2; // one extra char because CLIPINF is 7 chars and STREAM is 6, and one for the terminating-zero

    char * path{ reinterpret_cast<char *>(CoTaskMemAlloc(a_len * sizeof(char))) };
    if (!path) { return E_OUTOFMEMORY; }
    WideCharToMultiByte(CP_UTF8, 0, pszFileName, -1, path, static_cast<int>(a_len), nullptr, nullptr);

    // Remove file name itself
    PathRemoveFileSpecA(path);

    // Remove SSIF if appropriate
    BOOL bSSIF{ FALSE };
    if (::_strnicmp(path + std::strlen(path) - 5, "\\SSIF", 5) == 0)
    {
        bSSIF = TRUE;
        PathRemoveFileSpecA(path);
    }

    // Remove STREAM folder
    PathRemoveFileSpecA(path);

    // Write new path
    ::sprintf_s(path + std::strlen(path), a_len - std::strlen(path), "\\CLIPINF\\%S.clpi", basename.data());

    CLPI_CL * cl{ bd_read_clpi(path) };
    if (!cl)
    {
        CoTaskMemFree(path);
        return E_FAIL;
    }

    // Clip Info was found, add the language metadata to the AVStreams
    for (unsigned i{ 0U }; i < cl->program.num_prog; ++i)
    {
        CLPI_PROG * p{ &cl->program.progs[i] };
        for (unsigned k{ 0U }; k < p->num_streams; ++k)
        {
            CLPI_PROG_STREAM * s{ &p->streams[k] };
            AVStream * avstream{ GetAVStreamByPID(s->pid) };
            if (avstream)
            {
                if (s->lang[0U] != 0) {
                    av_dict_set(&avstream->metadata, "language", reinterpret_cast<const char *>(s->lang), 0);
                }
            }
        }
    }
    // Free the clip
    bd_free_clpi(cl);
    cl = nullptr;

    if (bSSIF)
    {
        const std::uint32_t clip_id{ static_cast<std::uint32_t>(::_wtoi(basename.data())) };

        // Remove filename
        PathRemoveFileSpecA(path);

        // Remove CLIPINF
        PathRemoveFileSpecA(path);

        // Remove BDMV
        PathRemoveFileSpecA(path);

        BLURAY * bd{ bd_open(path, nullptr) };
        if (!bd)
        {
            CoTaskMemFree(path);
            return S_FALSE;
        }

        const std::uint32_t nTitles{ bd_get_titles(bd, TITLES_RELEVANT, 0) };
        BOOL found{ FALSE };
        for (std::uint32_t n{ 0U }; (n < nTitles) && !found; ++n)
        {
            BLURAY_TITLE_INFO * TitleInfo{ bd_get_title_info(bd, n, 0) };
            if (TitleInfo)
            {
                for (std::uint32_t i{ 0U }; i < TitleInfo->clip_count; ++i)
                {
                    BLURAY_CLIP_INFO * Clip{ &TitleInfo->clips[i] };
                    if (Clip->idx == clip_id)
                    {
                        AVStream *avstream{ nullptr };
                        for (std::uint8_t c{ 0U }; (c < Clip->video_stream_count) && !avstream; ++c)
                        {
                            if (Clip->video_streams[c].coding_type == BLURAY_STREAM_TYPE_VIDEO_H264) {
                                avstream = GetAVStreamByPID(Clip->video_streams[c].pid);
                            }
                        }

                        if (avstream) {
                            av_dict_set(&avstream->metadata, "stereo_mode",
                                        TitleInfo->mvc_base_view_r_flag ? "mvc_rl" : "mvc_lr", 0);
                        }

                        found = TRUE;
                        break;
                    }
                }

                bd_free_title_info(TitleInfo);
            }
        }

        bd_close(bd);
    }

    CoTaskMemFree(path);
    return S_OK;
}

inline static int init_parser(AVFormatContext *s, AVStream *st)
{
    if (av_lav_stream_parser_get_needed(st) && (!(s->flags & AVFMT_FLAG_NOPARSE)))
    {
        av_lav_stream_parser_init(st);
    }
    return 0;
}

void CLAVFDemuxer::UpdateParserFlags(AVStream *st)
{
    int flags{ av_lav_stream_parser_get_flags(st) };
    if (((st->codecpar->codec_id == AV_CODEC_ID_MPEG2VIDEO) || (st->codecpar->codec_id == AV_CODEC_ID_MPEG1VIDEO)) &&
        (::_stricmp(m_pszInputFormat, "mpegvideo") != 0))
    {
        flags |= PARSER_FLAG_NO_TIMESTAMP_MANGLING;
    }
    else if (st->codecpar->codec_id == AV_CODEC_ID_H264)
    {
        flags |= PARSER_FLAG_NO_TIMESTAMP_MANGLING;
    }
    else if (st->codecpar->codec_id == AV_CODEC_ID_VC1)
    {
        if (m_bVC1Correction)
        {
            flags &= ~PARSER_FLAG_NO_TIMESTAMP_MANGLING;
        }
        else
        {
            flags |= PARSER_FLAG_NO_TIMESTAMP_MANGLING;
        }
    }
    av_lav_stream_parser_update_flags(st, flags);
}

struct sCoverMimeTypes
{
    AVCodecID codec;
    LPCWSTR mime;
    LPCWSTR ext;
};

static std::array<sCoverMimeTypes, 5U> CoverMimeTypes{{ 
    {AV_CODEC_ID_MJPEG, L"image/jpeg", L".jpg"}, {AV_CODEC_ID_PNG, L"image/png", L".png"},
    {AV_CODEC_ID_GIF, L"image/gif", L".gif"},    {AV_CODEC_ID_BMP, L"image/bmp", L".bmp"},
    {AV_CODEC_ID_TIFF, L"image/tiff", L".tiff"},
}};

STDMETHODIMP CLAVFDemuxer::InitAVFormat(LPCOLESTR pszFileName, BOOL bForce)
{
    HRESULT hr{ S_OK };

    const char *format{ nullptr };
    lavf_get_iformat_infos(m_avFormat->iformat, &format, nullptr);
    if (!bForce && (!format || !m_pSettings->IsFormatEnabled(format)))
    {
        DbgLog((LOG_TRACE, 20, L"::InitAVFormat() - format of type '%S' disabled, failing",
                format ? format : m_avFormat->iformat->name));
        return E_FAIL;
    }

    m_pszInputFormat = format ? format : m_avFormat->iformat->name;

    m_bVC1SeenTimestamp = FALSE;

    m_bMatroska = (::_strnicmp(m_pszInputFormat, "matroska", 8) == 0);
    m_bOgg = (::_strnicmp(m_pszInputFormat, "ogg", 3) == 0);
    m_bAVI = (::_strnicmp(m_pszInputFormat, "avi", 3) == 0);
    m_bMPEGTS = (::_strnicmp(m_pszInputFormat, "mpegts", 6) == 0);
    m_bMPEGPS = (::_stricmp(m_pszInputFormat, "mpeg") == 0);
    m_bRM = (::_stricmp(m_pszInputFormat, "rm") == 0);
    m_bPMP = (::_stricmp(m_pszInputFormat, "pmp") == 0);
    m_bMP4 = (::_stricmp(m_pszInputFormat, "mp4") == 0);

    m_bTSDiscont = (m_avFormat->iformat->flags & AVFMT_TS_DISCONT) || m_bRM || (::_stricmp(m_pszInputFormat, "dash") == 0);

    std::array<WCHAR, 24U> szProt{L"file"};
    if (pszFileName)
    {
        DWORD dwNumChars{ 24U };
        hr = UrlGetPart(pszFileName, szProt.data(), &dwNumChars, URL_PART_SCHEME, 0);
        if (SUCCEEDED(hr) && dwNumChars && (::_wcsicmp(szProt.data(), L"file") != 0))
        {
            m_avFormat->flags |= AVFMT_FLAG_NETWORK;
            DbgLog((LOG_TRACE, 10, TEXT("::InitAVFormat(): detected network protocol: %s"), szProt.data()));
        }
    }

    // TODO: make both durations below configurable
    // decrease analyze duration for network streams
    if ((m_avFormat->flags & AVFMT_FLAG_NETWORK) ||
        ((m_avFormat->flags & AVFMT_FLAG_CUSTOM_IO) && !m_avFormat->pb->seekable))
    {
        // require at least 0.2 seconds
        av_opt_set_int(m_avFormat, "analyzeduration",
                       max(m_pSettings->GetNetworkStreamAnalysisDuration() * 1000, 200000), 0);
    }
    else
    {
        av_opt_set_int(m_avFormat, "analyzeduration", 7500000, 0);
        // And increase it for mpeg-ts/ps files
        if (m_bMPEGTS || m_bMPEGPS)
        {
            av_opt_set_int(m_avFormat, "analyzeduration", 30000000, 0);
            av_opt_set_int(m_avFormat, "probesize", 75000000, 0);
        }
    }

    av_opt_set_int(m_avFormat, "correct_ts_overflow", !m_pBluRay, 0);

    m_timeOpening = std::time(nullptr);
    const int ret{ avformat_find_stream_info(m_avFormat, nullptr) };
    if (ret < 0)
    {
        DbgLog((LOG_ERROR, 0, TEXT("::InitAVFormat(): av_find_stream_info failed (%d)"), ret));
        goto done;
    }
    DbgLog((LOG_TRACE, 10, TEXT("::InitAVFormat(): avformat_find_stream_info finished, took %I64d seconds"),
            std::time(nullptr) - m_timeOpening));
    m_timeOpening = 0;

    // Check if this is a m2ts in a BD structure, and if it is, read some extra stream properties out of the CLPI files
    if (m_pBluRay)
    {
        m_pBluRay->ProcessBluRayMetadata();
    }
    else if (pszFileName && m_bMPEGTS)
    {
        CheckBDM2TSCPLI(pszFileName);
    }

    char *icy_headers{ nullptr };
    if ((av_opt_get(m_avFormat, "icy_metadata_headers", AV_OPT_SEARCH_CHILDREN, reinterpret_cast<std::uint8_t **>(&icy_headers)) >= 0) &&
        icy_headers && (std::strlen(icy_headers) > 0))
    {
        const std::string icyHeaders(icy_headers);
        std::stringstream icyHeaderStream(icyHeaders);

        std::string line;
        while (std::getline(icyHeaderStream, line))
        {
            const std::size_t seperatorIdx{ line.find_first_of(":") };
            const std::string token{ line.substr(0, seperatorIdx) };
            const std::string value{ line.substr(seperatorIdx + 1) };
            if (::_stricmp(token.c_str(), "icy-name") == 0)
            {
                // not entirely correct, but this way it gets exported through IAMMediaContent
                av_dict_set(&m_avFormat->metadata, "artist", value.c_str(), 0);
            }
            else if (::_stricmp(token.c_str(), "icy-description") == 0)
            {
                av_dict_set(&m_avFormat->metadata, "comment", value.c_str(), 0);
            }
            else if (::_stricmp(token.c_str(), "icy-genre") == 0)
            {
                av_dict_set(&m_avFormat->metadata, "genre", value.c_str(), 0);
            }
        }

        ParseICYMetadataPacket();
    }
    av_freep(&icy_headers);

    SAFE_CO_FREE(m_stOrigParser);
    m_stOrigParser = static_cast<enum AVStreamParseType *>(CoTaskMemAlloc(m_avFormat->nb_streams * sizeof(enum AVStreamParseType)));
    if (!m_stOrigParser) { return E_OUTOFMEMORY; }

    for (unsigned int idx{ 0U }; idx < m_avFormat->nb_streams; ++idx)
    {
        AVStream * st{ m_avFormat->streams[idx] };

        // Disable full stream parsing for these formats
        if (av_lav_stream_parser_get_needed(st) == AVSTREAM_PARSE_FULL)
        {
            if (st->codecpar->codec_id == AV_CODEC_ID_DVB_SUBTITLE)
            {
                av_lav_stream_parser_set_needed(st, AVSTREAM_PARSE_NONE);
            }
        }

        if (m_bOgg && (st->codecpar->codec_id == AV_CODEC_ID_H264))
        {
            av_lav_stream_parser_set_needed(st, AVSTREAM_PARSE_FULL);
        }

        // Create the parsers with the appropriate flags
        init_parser(m_avFormat, st);
        UpdateParserFlags(st);

#ifdef DEBUG
        AVProgram * streamProg{ av_find_program_from_stream(m_avFormat, nullptr, idx) };
        DbgLog((LOG_TRACE, 30, L"Stream %d (pid %d) - program: %d, codec: %S; parsing: %S;", idx, st->id,
                streamProg ? streamProg->pmt_pid : -1, avcodec_get_name(st->codecpar->codec_id),
                lavf_get_parsing_string(av_lav_stream_parser_get_needed(st))));
#endif
        m_stOrigParser[idx] = av_lav_stream_parser_get_needed(st);

        if (((st->codecpar->codec_id == AV_CODEC_ID_DTS) && (st->codecpar->codec_tag == 0xA2)) ||
            ((st->codecpar->codec_id == AV_CODEC_ID_EAC3) && (st->codecpar->codec_tag == 0xA1))) {
            st->disposition |= LAVF_DISPOSITION_SECONDARY_AUDIO;
        }

        UpdateSubStreams();

        if (st->codecpar->codec_type == AVMEDIA_TYPE_ATTACHMENT)
        {
            const AVDictionaryEntry * attachFilename{ av_dict_get(st->metadata, "filename", nullptr, 0) };
            const AVDictionaryEntry * attachMimeType{ av_dict_get(st->metadata, "mimetype", nullptr, 0) };
            const AVDictionaryEntry * attachDescription{ av_dict_get(st->metadata, "comment", nullptr, 0) };

            if (attachFilename && attachMimeType)
            {
                LPWSTR chFilename{ CoTaskGetWideCharFromMultiByte(CP_UTF8, MB_ERR_INVALID_CHARS, attachFilename->value, -1) };
                LPWSTR chMimetype{ CoTaskGetWideCharFromMultiByte(CP_UTF8, MB_ERR_INVALID_CHARS, attachMimeType->value, -1) };
                LPWSTR chDescription{ nullptr };

                if (attachDescription) {
                    chDescription =
                        CoTaskGetWideCharFromMultiByte(CP_UTF8, MB_ERR_INVALID_CHARS, attachDescription->value, -1);
                }

                if (chFilename && chMimetype) {
                    ResAppend(chFilename, chDescription, chMimetype, st->codecpar->extradata,
                              static_cast<DWORD>(st->codecpar->extradata_size));
                }

                SAFE_CO_FREE(chFilename);
                SAFE_CO_FREE(chMimetype);
                SAFE_CO_FREE(chDescription);
            }
            else
            {
                DbgLog((LOG_TRACE, 10, L" -> Unknown attachment, missing filename or mimetype"));
            }

            // Try to guess the codec id for fonts only listed by name
            if ((st->codecpar->codec_id == AV_CODEC_ID_NONE) && attachFilename)
            {
                char * dot{ std::strrchr(attachFilename->value, '.') };
                if (dot && !::_stricmp(dot, ".ttf")) {
                    st->codecpar->codec_id = AV_CODEC_ID_TTF;
                } else if (dot && !::_stricmp(dot, ".otf")) {
                    st->codecpar->codec_id = AV_CODEC_ID_OTF;
                }
            }

            if (((st->codecpar->codec_id == AV_CODEC_ID_TTF) || (st->codecpar->codec_id == AV_CODEC_ID_OTF)) &&
                (st->codecpar->extradata != nullptr) && (st->codecpar->extradata_size > 0))
            {
                if (!m_pFontInstaller)
                {
                    m_pFontInstaller = new CFontInstaller();
                }
                m_pFontInstaller->InstallFont(st->codecpar->extradata,
                                              static_cast<UINT>(st->codecpar->extradata_size));
            }
        }
        else if ((st->disposition & AV_DISPOSITION_ATTACHED_PIC) && (st->attached_pic.data) && (st->attached_pic.size > 0))
        {
            LPWSTR chFilename{ nullptr };
            LPWSTR chMimeType{ nullptr };
            LPWSTR chDescription{ nullptr };

            // gather a filename
            const AVDictionaryEntry * attachFilename{ av_dict_get(st->metadata, "filename", nullptr, 0) };
            if (attachFilename) {
                chFilename = CoTaskGetWideCharFromMultiByte(CP_UTF8, MB_ERR_INVALID_CHARS, attachFilename->value, -1);
            }

            // gather a mimetype
            const AVDictionaryEntry * attachMimeType{ av_dict_get(st->metadata, "mimetype", nullptr, 0) };
            if (attachMimeType) {
                chMimeType = CoTaskGetWideCharFromMultiByte(CP_UTF8, MB_ERR_INVALID_CHARS, attachMimeType->value, -1);
            }

            // gather description
            const AVDictionaryEntry * attachDescription{ av_dict_get(st->metadata, "comment", nullptr, 0) };
            if (attachDescription) {
                chDescription =
                    CoTaskGetWideCharFromMultiByte(CP_UTF8, MB_ERR_INVALID_CHARS, attachDescription->value, -1);
            }

            for (int c{ 0 }; c < countof(CoverMimeTypes); ++c)
            {
                if (CoverMimeTypes[c].codec == st->codecpar->codec_id)
                {
                    if (chFilename == nullptr)
                    {
                        const std::size_t size{ std::wcslen(CoverMimeTypes[c].ext) + 15 };
                        chFilename = static_cast<LPWSTR>(CoTaskMemAlloc(size * sizeof(wchar_t)));
                        ::wcscpy_s(chFilename, size, L"EmbeddedCover");
                        ::wcscat_s(chFilename, size, CoverMimeTypes[c].ext);
                    }
                    if (chMimeType == nullptr)
                    {
                        const std::size_t size{ std::wcslen(CoverMimeTypes[c].mime) + 1 };
                        chMimeType = static_cast<LPWSTR>(CoTaskMemAlloc(size * sizeof(wchar_t)));
                        ::wcscpy_s(chMimeType, size, CoverMimeTypes[c].mime);
                    }
                    break;
                }
            }

            // Export embedded cover-art through IDSMResourceBag interface
            if (chFilename && chMimeType)
            {
                ResAppend(chFilename, chDescription, chMimeType, st->attached_pic.data, static_cast<DWORD>(st->attached_pic.size));
            }
            else
            {
                DbgLog((LOG_TRACE, 10, L" -> Unknown attachment, missing filename or mimetype"));
            }

            SAFE_CO_FREE(chFilename);
            SAFE_CO_FREE(chMimeType);
            SAFE_CO_FREE(chDescription);
        }
    }

    if (AVDictionaryEntry *cue{ av_dict_get(m_avFormat->metadata, "CUESHEET", nullptr, 0) })
    {
        CCueSheet cueSheet;
        if (SUCCEEDED(cueSheet.Parse(cue->value)))
        {
            // Metadata
            if (!cueSheet.m_Title.empty() && (!av_dict_get(m_avFormat->metadata, "title", nullptr, 0))) {
                av_dict_set(&m_avFormat->metadata, "title", cueSheet.m_Title.c_str(), 0);
            }
            if (!cueSheet.m_Performer.empty() && (!av_dict_get(m_avFormat->metadata, "artist", nullptr, 0))) {
                av_dict_set(&m_avFormat->metadata, "artist", cueSheet.m_Performer.c_str(), 0);
            }
            // Free old chapters
            while (m_avFormat->nb_chapters--)
            {
                av_dict_free(&m_avFormat->chapters[m_avFormat->nb_chapters]->metadata);
                av_freep(&m_avFormat->chapters[m_avFormat->nb_chapters]);
            }
            av_freep(&m_avFormat->chapters);
            m_avFormat->nb_chapters = 0;
            for (CCueSheet::Track track : cueSheet.m_Tracks)
            {
                avpriv_new_chapter(m_avFormat, track.index, AVRational{1, DSHOW_TIME_BASE}, track.Time, track.Time,
                                   cueSheet.FormatTrack(track).c_str());
            }
        }
    }

    CHECK_HR(hr = CreateStreams());

    return S_OK;
done:
    CleanupAVFormat();
    return E_FAIL;
}

void CLAVFDemuxer::CleanupAVFormat()
{
    FlushMVCExtensionQueue();
    if (m_avFormat)
    {
        // Give a protocol a moment to finish its close handshake, then force
        // the interrupt callback so a close that does poll cannot sit here.
        AbortOpening(1, 1);
        avformat_close_input(&m_avFormat);
    }
    SAFE_CO_FREE(m_stOrigParser);

    FlushDOVIRPUMergeQueues();
    if (m_DOVI.bsf) {
        av_bsf_free(&m_DOVI.bsf);
    }
}

AVStream *CLAVFDemuxer::GetAVStreamByPID(int pid)
{
    if (!m_avFormat) { return nullptr; }

    for (unsigned int idx{ 0U }; idx < m_avFormat->nb_streams; ++idx)
    {
        if ((m_avFormat->streams[idx]->id == pid) &&
            (!(m_avFormat->streams[idx]->disposition & LAVF_DISPOSITION_SUB_STREAM))) {
            return m_avFormat->streams[idx];
        }
    }

    return nullptr;
}

HRESULT CLAVFDemuxer::SetActiveStream(StreamType type, int pid)
{
    HRESULT hr{ S_OK };

    if (type == audio) {
        UpdateForcedSubtitleStream(pid);
    }

    hr = __super::SetActiveStream(type, pid);

    // Usually selecting an audio stream would set the forced substream (since it uses the audio stream language)
    // but in case there is no audio stream, do a fallback selection of any PGS stream here.
    if ((type == subpic) && (pid == FORCED_SUBTITLE_PID) && (m_ForcedSubStream == -1))
    {
        std::list<CSubtitleSelector> selectors;
        CSubtitleSelector selector;
        selector.audioLanguage = "*";
        selector.subtitleLanguage = "*";
        selector.dwFlagsSet = SUBTITLE_FLAG_PGS;
        selector.dwFlagsNot = 0;
        selectors.push_back(selector);

        const stream * subst{ SelectSubtitleStream(selectors, "") };
        if (subst) {
            m_ForcedSubStream = subst->pid;
        }
    }

    for (unsigned int idx{ 0U }; idx < m_avFormat->nb_streams; ++idx)
    {
        AVStream * st{ m_avFormat->streams[idx] };
        if (st->codecpar->codec_type == AVMEDIA_TYPE_VIDEO)
        {
            st->discard = ((m_dActiveStreams[video] == static_cast<int>(idx)) || (m_dActiveStreams[video_el] == static_cast<int>(idx))) ? AVDISCARD_DEFAULT : AVDISCARD_ALL;

            // don't discard h264 mvc streams
            if (m_bH264MVCCombine && (st->codecpar->codec_id == AV_CODEC_ID_H264_MVC)) {
                st->discard = AVDISCARD_DEFAULT;
            }

            // don't discard the DOVI EL stream if we're merging
            if (m_DOVI.bRPUMerge && (static_cast<int>(idx) == m_DOVI.nELStreamId)) {
                st->discard = AVDISCARD_DEFAULT;
            }
        }
        else if (st->codecpar->codec_type == AVMEDIA_TYPE_AUDIO)
        {
            st->discard = (m_dActiveStreams[audio] == static_cast<int>(idx)) ? AVDISCARD_DEFAULT : AVDISCARD_ALL;
            // If the stream is a sub stream, make sure to activate the main stream as well
            if (m_bMPEGTS && (st->disposition & LAVF_DISPOSITION_SUB_STREAM) && (st->discard == AVDISCARD_DEFAULT))
            {
                for (unsigned int idx2{ 0U }; idx2 < m_avFormat->nb_streams; ++idx2)
                {
                    AVStream * mst{ m_avFormat->streams[idx2] };
                    if (mst->id == st->id)
                    {
                        mst->discard = AVDISCARD_DEFAULT;
                        break;
                    }
                }
            }
        }
        else if (st->codecpar->codec_type == AVMEDIA_TYPE_SUBTITLE)
        {
            st->discard = ((m_dActiveStreams[subpic] == static_cast<int>(idx)) ||
                           ((m_dActiveStreams[subpic] == FORCED_SUBTITLE_PID) && (m_ForcedSubStream == static_cast<int>(idx))))
                              ? AVDISCARD_DEFAULT
                              : AVDISCARD_ALL;
        }
        else
        {
            st->discard = AVDISCARD_ALL;
        }
    }

    return hr;
}

void CLAVFDemuxer::UpdateSubStreams()
{
    for (unsigned int idx{ 0U }; idx < m_avFormat->nb_streams; ++idx)
    {
        AVStream * st{ m_avFormat->streams[idx] };
        // Find and flag the AC-3 substream
        if (m_bMPEGTS && (st->codecpar->codec_id == AV_CODEC_ID_TRUEHD))
        {
            const int id{ st->id };
            AVStream *sub_st{ nullptr };

            for (unsigned int i{ 0U }; i < m_avFormat->nb_streams; ++i)
            {
                AVStream * sst{ m_avFormat->streams[i] };
                if ((idx != i) && (sst->id == id))
                {
                    sub_st = sst;
                    break;
                }
            }
            if (sub_st)
            {
                sub_st->disposition = st->disposition | LAVF_DISPOSITION_SUB_STREAM;
                av_dict_copy(&sub_st->metadata, st->metadata, 0);
            }
        }
    }
}

STDMETHODIMP CLAVFDemuxer::SetTitle(int idx)
{
    if (!m_bMatroska) { return E_NOTIMPL; }
    av_mkv_set_next_edition(m_avFormat, idx);

    // Update duration
    AVEdition *editions{ nullptr };
    av_mkv_get_editions(m_avFormat, &editions);
    m_avFormat->duration = editions[idx].duration;

    return S_OK;
}

STDMETHODIMP_(int) CLAVFDemuxer::GetTitle()
{
    if (!m_bMatroska) { return 0; }
    return av_mkv_get_edition(m_avFormat);
}

STDMETHODIMP CLAVFDemuxer::GetTitleInfo(int idx, REFERENCE_TIME *rtDuration, WCHAR **ppszName)
{
    if (!m_bMatroska) { return E_NOTIMPL; }

    AVEdition *editions{ nullptr };
    av_mkv_get_editions(m_avFormat, &editions);

    AVEdition * current_edition{ &editions[idx] };

    if (rtDuration) {
        *rtDuration = av_rescale(current_edition->duration, DSHOW_TIME_BASE, AV_TIME_BASE);
    }
    if (ppszName)
    {
        char *title{ nullptr };
        const int total_seconds{ static_cast<int>((current_edition->duration / AV_TIME_BASE)) };
        const int seconds{ total_seconds % 60 };
        const int minutes{ total_seconds / 60 % 60 };
        const int hours{ total_seconds / 3600 };
        if (current_edition->title)
        {
            title = av_asprintf("E: %s [%02d:%02d:%02d]", current_edition->title, hours, minutes, seconds);
        }
        else
        {
            title = av_asprintf("E: Edition %d [%02d:%02d:%02d]", idx + 1, hours, minutes, seconds);
        }
        *ppszName = CoTaskGetWideCharFromMultiByte(CP_UTF8, MB_ERR_INVALID_CHARS, title, -1);
        av_freep(&title);
    }
    return S_OK;
}

STDMETHODIMP_(int) CLAVFDemuxer::GetNumTitles()
{
    if (!m_bMatroska || !m_avFormat || (!m_avFormat->priv_data) || (!m_avFormat->iformat) || (std::strcmp(m_avFormat->iformat->name, "matroska") != 0)) {
        return 0;
    }
    return av_mkv_get_num_editions(m_avFormat);
}

void CLAVFDemuxer::SettingsChanged(ILAVFSettingsInternal *pSettings)
{
    const int vc1Mode{ pSettings->GetVC1TimestampMode() };
    if ((vc1Mode == 1) || (std::strcmp(m_pszInputFormat, "rawvideo") == 0))
    {
        m_bVC1Correction = true;
    }
    else if (vc1Mode == 2)
    {
        const BOOL bReq{ pSettings->IsVC1CorrectionRequired() };
        m_bVC1Correction = m_bMatroska ? !bReq : bReq;
    }
    else
    {
        m_bVC1Correction = false;
    }

    for (unsigned int idx{ 0U }; idx < m_avFormat->nb_streams; ++idx)
    {
        AVStream * st{ m_avFormat->streams[idx] };
        if (st->codecpar->codec_id == AV_CODEC_ID_VC1)
        {
            UpdateParserFlags(st);
        }
        else if (st->codecpar->codec_type == AVMEDIA_TYPE_VIDEO)
        {
            av_lav_stream_parser_set_needed(st, m_stOrigParser[idx]);
        }
    }

    m_bPGSNoParsing = !pSettings->GetPGSOnlyForced();
}

REFERENCE_TIME CLAVFDemuxer::GetDuration() const
{
    std::int64_t iLength{ 0 };
    if ((m_avFormat->duration == static_cast<std::int64_t>(AV_NOPTS_VALUE)) || (m_avFormat->duration < 0LL))
    {
        // no duration is available for us
        // try to calculate it
        // TODO
        /*if ((m_rtCurrent != Packet::INVALID_TIME) && (m_avFormat->file_size > 0) && (m_avFormat->pb) && (m_avFormat->pb->pos
        > 0)) { iLength = (((m_rtCurrent * m_avFormat->file_size) / m_avFormat->pb->pos) / 1000) & 0xFFFFFFFF;
        }*/
        // DbgLog((LOG_ERROR, 1, TEXT("duration is not available")));
        return -1;
    }
    else
    {
        iLength = m_avFormat->duration;
    }
    return ConvertTimestampToRT(iLength, 1, AV_TIME_BASE, 0);
}

#define VC1_CODE_RES0 0x00000100
#define IS_VC1_MARKER(x) (((x) & ~0xFF) == VC1_CODE_RES0)

STDMETHODIMP CLAVFDemuxer::CreatePacketMediaType(Packet *pPacket, enum AVCodecID codec_id, BYTE *extradata,
                                                 int extradata_size, BYTE *paramchange, [[maybe_unused]] int paramchange_size)
{
    CMediaType * pmt{ m_pSettings->GetOutputMediatype(pPacket->StreamId) };
    if (pmt)
    {
        if (extradata && extradata_size)
        {
            if (codec_id == AV_CODEC_ID_H264)
            {
                MPEG2VIDEOINFO * mp2vi{ reinterpret_cast<MPEG2VIDEOINFO *>(pmt->ReallocFormatBuffer(sizeof(MPEG2VIDEOINFO) + extradata_size)) };
                const int ret{ g_VideoHelper.ProcessH264Extradata(extradata, extradata_size, mp2vi, FALSE) };
                if (ret < 0)
                {
                    mp2vi->cbSequenceHeader = extradata_size;
                    std::memcpy(&mp2vi->dwSequenceHeader[0U], extradata, extradata_size);
                }
                else
                {
                    const int mp2visize{ static_cast<int>(SIZE_MPEG2VIDEOINFO(mp2vi)) };
                    std::memset(reinterpret_cast<BYTE *>(mp2vi) + mp2visize, 0, pmt->cbFormat - mp2visize);
                }
            }
            else if (codec_id == AV_CODEC_ID_MPEG2VIDEO)
            {
                MPEG2VIDEOINFO * mp2vi{ reinterpret_cast<MPEG2VIDEOINFO *>(pmt->ReallocFormatBuffer(sizeof(MPEG2VIDEOINFO) + extradata_size)) };
                CExtradataParser parser{ extradata, static_cast<std::size_t>(extradata_size) };
                mp2vi->cbSequenceHeader = static_cast<DWORD>(parser.ParseMPEGSequenceHeader(reinterpret_cast<BYTE *>(&mp2vi->dwSequenceHeader[0U])));
            }
            else if (codec_id == AV_CODEC_ID_VC1)
            {
                VIDEOINFOHEADER2 * vih2{ reinterpret_cast<VIDEOINFOHEADER2 *>(pmt->ReallocFormatBuffer(sizeof(VIDEOINFOHEADER2) + extradata_size + 1)) };
                int i{ 0 };
                for (i = 0; i < (extradata_size - 4); ++i)
                {
                    const std::uint32_t code{ AV_RB32(extradata + i) };
                    if (IS_VC1_MARKER(code)) {
                        break;
                    }
                }
                if (i == 0)
                {
                    *(reinterpret_cast<BYTE *>(vih2) + sizeof(VIDEOINFOHEADER2)) = 0;
                    std::memcpy(reinterpret_cast<BYTE *>(vih2) + sizeof(VIDEOINFOHEADER2) + 1, extradata, extradata_size);
                }
                else
                {
                    std::memcpy(reinterpret_cast<BYTE *>(vih2) + sizeof(VIDEOINFOHEADER2), extradata, extradata_size);
                }
            }
            else if (codec_id == AV_CODEC_ID_ASS)
            {
                SUBTITLEINFO * sif{ reinterpret_cast<SUBTITLEINFO *>(pmt->ReallocFormatBuffer(sizeof(SUBTITLEINFO) + extradata_size)) };
                std::memcpy(reinterpret_cast<BYTE *>(sif) + sizeof(SUBTITLEINFO), extradata, extradata_size);
            }
            else
            {
                if (pmt->formattype == FORMAT_VideoInfo)
                {
                    VIDEOINFOHEADER * vih{ reinterpret_cast<VIDEOINFOHEADER *>(pmt->ReallocFormatBuffer(sizeof(VIDEOINFOHEADER) + extradata_size)) };
                    vih->bmiHeader.biSize = sizeof(BITMAPINFOHEADER) + extradata_size;
                    std::memcpy(reinterpret_cast<BYTE *>(vih) + sizeof(VIDEOINFOHEADER), extradata, extradata_size);
                }
                else if (pmt->formattype == FORMAT_VideoInfo2)
                {
                    VIDEOINFOHEADER2 * vih2{ reinterpret_cast<VIDEOINFOHEADER2 *>(pmt->ReallocFormatBuffer(sizeof(VIDEOINFOHEADER2) + extradata_size)) };
                    vih2->bmiHeader.biSize = sizeof(BITMAPINFOHEADER) + extradata_size;
                    std::memcpy(reinterpret_cast<BYTE *>(vih2) + sizeof(VIDEOINFOHEADER2), extradata, extradata_size);
                }
                else if (pmt->formattype == FORMAT_WaveFormatEx)
                {
                    WAVEFORMATEX * wfex{ reinterpret_cast<WAVEFORMATEX *>(pmt->ReallocFormatBuffer(sizeof(WAVEFORMATEX) + extradata_size)) };
                    wfex->cbSize = static_cast<WORD>(extradata_size);
                    std::memcpy(reinterpret_cast<BYTE *>(wfex) + sizeof(WAVEFORMATEX), extradata, extradata_size);
                }
                else if (pmt->formattype == FORMAT_WaveFormatExFFMPEG)
                {
                    WAVEFORMATEXFFMPEG * wfex{ reinterpret_cast<WAVEFORMATEXFFMPEG *>(pmt->ReallocFormatBuffer(sizeof(WAVEFORMATEXFFMPEG) + extradata_size)) };
                    wfex->wfex.cbSize = static_cast<WORD>(extradata_size);
                    std::memcpy(reinterpret_cast<BYTE *>(wfex) + sizeof(WAVEFORMATEXFFMPEG), extradata, extradata_size);
                }
                else if (pmt->formattype == FORMAT_VorbisFormat2)
                {
                    bool valid{ (extradata != nullptr) && (extradata_size >= 1) };
                    BYTE * p{ extradata };
                    BYTE * const end{ valid ? (extradata + extradata_size) : nullptr };
                    std::vector<int> sizes;
                    if (valid)
                    {
                        for (BYTE n{ *p++ }; (n > 0) && valid; --n)
                        {
                            int size{ 0 };
                            // Xiph Lacing
                            do
                            {
                                if (p >= end)
                                {
                                    valid = false;
                                    break;
                                }
                                size += *p;
                            } while (valid && (*p++ == 0xFF));
                            if (valid)
                            {
                                sizes.push_back(size);
                            }
                        }
                    }

                    int totalsize{ 0 };
                    for (std::size_t i{ 0U }; i < sizes.size(); ++i) {
                        totalsize += sizes[i];
                    }

                    const int lastSize{ valid ? (extradata_size - static_cast<int>((p - extradata)) - totalsize) : -1 };
                    if (valid && (sizes.size() == 2) && (lastSize >= 0))
                    {
                        sizes.push_back(lastSize);
                        totalsize += lastSize;

                        // 3 blocks is the currently valid Vorbis format
                        VORBISFORMAT2 * pvf2{ reinterpret_cast<VORBISFORMAT2 *>(pmt->ReallocFormatBuffer(sizeof(VORBISFORMAT2) + totalsize)) };
                        BYTE * p2{ reinterpret_cast<BYTE *>(pvf2) + sizeof(VORBISFORMAT2) };
                        for (unsigned int i{ 0U }; i < sizes.size(); p += sizes[i], p2 += sizes[i], ++i)
                        {
                            std::memcpy(p2, p, pvf2->HeaderSize[i] = sizes[i]);
                        }
                    }
                }
                else
                {
                    DbgLog((LOG_TRACE, 10, L"::GetNextPacket() - Unsupported PMT change on codec %S",
                            avcodec_get_name(codec_id)));
                }
            }
        }
        if (paramchange)
        {
            const std::uint32_t flags{ AV_RL32(paramchange) };
            int channels{ 0 };
            int sample_rate{ 0 };
            int width{ 0 };
            int height{ 0 };
            int aspect_num{ 0 };
            int aspect_den{ 0 };
            paramchange += 4;
            if (flags & AV_SIDE_DATA_PARAM_CHANGE_CHANNEL_COUNT)
            {
                channels = AV_RL32(paramchange);
                paramchange += 4;
            }
            if (flags & AV_SIDE_DATA_PARAM_CHANGE_CHANNEL_LAYOUT)
            {
                paramchange += 8;
            }
            if (flags & AV_SIDE_DATA_PARAM_CHANGE_SAMPLE_RATE)
            {
                sample_rate = AV_RL32(paramchange);
                paramchange += 4;
            }
            if (flags & AV_SIDE_DATA_PARAM_CHANGE_DIMENSIONS)
            {
                width = AV_RL32(paramchange);
                height = AV_RL32(paramchange + 4);
                paramchange += 8;
            }
            if (flags & AV_SIDE_DATA_PARAM_CHANGE_ASPECTRATIO)
            {
                aspect_num = AV_RL32(paramchange);
                aspect_den = AV_RL32(paramchange + 4);
                paramchange += 8;
            }
            if (pmt->majortype == MEDIATYPE_Video)
            {
                if (((pmt->formattype == FORMAT_VideoInfo) || (pmt->formattype == FORMAT_MPEGVideo)) && width && height)
                {
                    VIDEOINFOHEADER * vih{ reinterpret_cast<VIDEOINFOHEADER *>(pmt->pbFormat) };
                    vih->bmiHeader.biWidth = width;
                    vih->bmiHeader.biHeight = height;
                    vih->rcTarget.right = vih->rcSource.right = width;
                    vih->rcTarget.bottom = vih->rcSource.bottom = height;
                }
                else if (((pmt->formattype == FORMAT_VideoInfo2) || (pmt->formattype == FORMAT_MPEG2Video)) &&
                         ((width && height) || (aspect_num && aspect_den)))
                {
                    VIDEOINFOHEADER2 * vih2{ reinterpret_cast<VIDEOINFOHEADER2 *>(pmt->pbFormat) };
                    if (width && height)
                    {
                        vih2->bmiHeader.biWidth = width;
                        vih2->bmiHeader.biHeight = height;
                        vih2->rcTarget.right = vih2->rcSource.right = width;
                        vih2->rcTarget.bottom = vih2->rcSource.bottom = height;
                    }
                    if (aspect_num && aspect_den)
                    {
                        int num{ vih2->bmiHeader.biWidth };
                        int den{ vih2->bmiHeader.biHeight };
                        av_reduce(&num, &den, static_cast<std::int64_t>(aspect_num) * num, static_cast<std::int64_t>(aspect_den) * den, INT_MAX);
                        vih2->dwPictAspectRatioX = num;
                        vih2->dwPictAspectRatioY = den;
                    }
                }
            }
            else if (pmt->majortype == MEDIATYPE_Audio)
            {
                if (((pmt->formattype == FORMAT_WaveFormatEx) || (pmt->formattype == FORMAT_WaveFormatExFFMPEG)) &&
                    (channels || sample_rate))
                {
                    WAVEFORMATEX *wfex{ nullptr };
                    if (pmt->formattype == FORMAT_WaveFormatExFFMPEG)
                    {
                        WAVEFORMATEXFFMPEG * wfexff{ reinterpret_cast<WAVEFORMATEXFFMPEG *>(pmt->pbFormat) };
                        wfex = &wfexff->wfex;
                    }
                    else
                    {
                        wfex = reinterpret_cast<WAVEFORMATEX *>(pmt->pbFormat);
                    }
                    if (channels) {
                        wfex->nChannels = static_cast<WORD>(channels);
                    }
                    if (sample_rate) {
                        wfex->nSamplesPerSec = sample_rate;
                    }
                }
            }
        }

        if (pmt)
        {
            pPacket->pmt = CreateMediaType(pmt);
            SAFE_DELETE(pmt);
        }
    }
    return S_OK;
}

STDMETHODIMP CLAVFDemuxer::ParseICYMetadataPacket()
{
    char *icy_data{ nullptr };
    if ((av_opt_get(m_avFormat, "icy_metadata_packet", AV_OPT_SEARCH_CHILDREN, reinterpret_cast<std::uint8_t **>(&icy_data)) >= 0) && icy_data &&
        (std::strlen(icy_data) > 0))
    {
        const std::string icyData(icy_data);
        std::size_t idx{ icyData.find("StreamTitle") };
        if (idx != std::string::npos)
        {
            // strip StreamTitle token and =
            std::string value{ icyData.substr(idx + 12) };
            idx = value.find_first_of(";");
            if (idx != std::string::npos) {
                value = value.substr(0, idx);
            }
            if ((value[0U] == '\'') || (value[0U] == '"')) {
                value = value.substr(1);
            }
            if ((value[value.length() - 1] == '\'') || (value[value.length() - 1] == '"')) {
                value = value.substr(0, value.length() - 1);
            }
            if (value.length() > 0)
            {
                av_dict_set(&m_avFormat->metadata, "title", value.c_str(), 0);
            }
        }
        // clear value, and only read again when its send again
        av_opt_set(m_avFormat, "icy_metadata_packet", "", AV_OPT_SEARCH_CHILDREN);
    }
    av_freep(&icy_data);

    return S_OK;
}

STDMETHODIMP CLAVFDemuxer::GetNextPacket(Packet **ppPacket)
{
    CheckPointer(ppPacket, E_POINTER);

    // If true, S_FALSE is returned, indicating a soft-failure
    bool bReturnEmpty{ false };

    // Read packet
    AVPacket pkt{};
    Packet *pPacket{ nullptr };

    // assume we are not eof
    if (m_avFormat->pb)
    {
        m_avFormat->pb->eof_reached = 0;
    }

    // fetch any queued DOVI packets
    if (m_DOVI.bRPUMerge)
    {
        const HRESULT hr{ FetchDOVIPacket(&pPacket) };
        if ((hr == S_OK) && pPacket)
        {
            *ppPacket = pPacket;
            return S_OK;
        }
    }

    // try to read from the DOVI BSF
    if (m_DOVI.bBSFSplit && m_DOVI.bsf)
    {
        if (av_bsf_receive_packet(m_DOVI.bsf, &pkt) < 0) {
            pkt.data = nullptr;
        } else {
            pkt.stream_index = m_DOVI.nELStreamId;
        }
    }

    int result{ 0 };
    try
    {
        // if the packet is empty, read from actual file
        if (pkt.data == nullptr)
        {
            DBG_TIMING("av_read_frame", 30, result = av_read_frame(m_avFormat, &pkt))
        }
    }
    catch (...)
    {
        // ignore..
    }

    if ((result == AVERROR(EINTR)) || (result == AVERROR(EAGAIN)) || (result == AVERROR(ETIMEDOUT)))
    {
        // A read that hits rw_timeout is a stall, not the end of the file.
        // Returning empty lets the demux loop try again instead of sending EOS.
        bReturnEmpty = true;
    }
    else if (result == AVERROR_EOF)
    {
        DbgLog((LOG_TRACE, 10, L"::GetNextPacket(): End of File reached"));
    }
    else if (result < 0)
    {
        // meh, fail
    }
    else if ((pkt.size <= 0) || (pkt.stream_index < 0) || (static_cast<unsigned>(pkt.stream_index) >= m_avFormat->nb_streams))
    {
        // XXX, in some cases ffmpeg returns a zero or negative packet size
        if ((m_avFormat->pb) && (!m_avFormat->pb->eof_reached))
        {
            bReturnEmpty = true;
        }
        av_packet_unref(&pkt);
    }
    else
    {
        // Check right here if the stream is active, we can drop the package otherwise.
        AVStream * stream{ m_avFormat->streams[pkt.stream_index] };
        BOOL streamActive{ FALSE };
        BOOL forcedSubStream{ FALSE };
        for (int i{ 0 }; i < unknown; ++i)
        {
            if (m_dActiveStreams[i] == pkt.stream_index)
            {
                streamActive = TRUE;
                break;
            }
        }

        // Accept it if its the forced subpic stream
        if ((m_dActiveStreams[subpic] == FORCED_SUBTITLE_PID) && (pkt.stream_index == m_ForcedSubStream))
        {
            forcedSubStream = streamActive = TRUE;
        }

        // Accept H264 MVC streams, as they get combined with the base stream later
        if (m_bH264MVCCombine && (stream->codecpar->codec_id == AV_CODEC_ID_H264_MVC)) {
            streamActive = TRUE;
        }

        // DOVI merge
        if (m_DOVI.bRPUMerge && (pkt.stream_index == m_DOVI.nELStreamId)) {
            streamActive = TRUE;
        }

        if (!streamActive)
        {
            av_packet_unref(&pkt);
            return S_FALSE;
        }

        if (m_DOVI.bBSFSplit && m_DOVI.bsf && (pkt.stream_index == m_DOVI.nBLStreamId))
        {
            // copy the packet, as the BSF will take ownership of this ref
            AVPacket pkt_bsf{};
            if (av_packet_ref(&pkt_bsf, &pkt) >= 0)
            {
                if (av_bsf_send_packet(m_DOVI.bsf, &pkt_bsf) < 0) {
                    av_packet_unref(&pkt_bsf);
                }
            }
        }

        pPacket = new Packet();
        if (!pPacket) { return E_OUTOFMEMORY; }

        // Convert timestamps to reference time and set them on the packet
        REFERENCE_TIME pts{ ConvertTimestampToRT(pkt.pts, stream->time_base.num, stream->time_base.den) };
        REFERENCE_TIME dts{ ConvertTimestampToRT(pkt.dts, stream->time_base.num, stream->time_base.den) };
        const REFERENCE_TIME duration{ ConvertTimestampToRT(pkt.duration, stream->time_base.num, stream->time_base.den, 0) };

        pPacket->rtPTS = pts;
        pPacket->rtDTS = dts;
        pPacket->StreamId = static_cast<DWORD>(pkt.stream_index);
        pPacket->bPosition = pkt.pos;

        if (stream->codecpar->codec_id == AV_CODEC_ID_H264)
        {
            if (m_bMatroska || m_bOgg)
            {
                if ((!stream->codecpar->extradata_size) || (stream->codecpar->extradata[0U] != 1) ||
                    (AV_RB32(pkt.data) == 0x00000001))
                {
                    pPacket->dwFlags |= LAV_PACKET_H264_ANNEXB;
                }
                else
                { // No DTS for H264 in native format
                    dts = Packet::INVALID_TIME;
                }
            }
            else if (!m_bPMP && !m_bAVI)
            { // For most formats, DTS timestamps for h.264 are no fun
                dts = Packet::INVALID_TIME;
            }
        }

        if (m_bAVI && (stream->codecpar->codec_type == AVMEDIA_TYPE_VIDEO))
        {
            // AVI's always have borked pts, specially if m_pFormatContext->flags includes
            // AVFMT_FLAG_GENPTS so always use dts
            pts = Packet::INVALID_TIME;
        }

        if ((stream->codecpar->codec_id == AV_CODEC_ID_RV10) || (stream->codecpar->codec_id == AV_CODEC_ID_RV20) ||
            (stream->codecpar->codec_id == AV_CODEC_ID_RV30) || (stream->codecpar->codec_id == AV_CODEC_ID_RV40))
        {
            pts = Packet::INVALID_TIME;
        }

        // Never use DTS for these formats
        if (!m_bAVI && ((stream->codecpar->codec_id == AV_CODEC_ID_MPEG2VIDEO) ||
                        (stream->codecpar->codec_id == AV_CODEC_ID_MPEG1VIDEO))) {
            dts = Packet::INVALID_TIME;
        }

        if (pkt.data)
        {
            result = pPacket->SetPacket(&pkt);
            if (result < 0)
            {
                SAFE_DELETE(pPacket);
                return E_OUTOFMEMORY;
            }
        }

        // Select the appropriate timestamps
        REFERENCE_TIME rt{ Packet::INVALID_TIME };
        // Try the different times set, pts first, dts when pts is not valid
        if (pts != Packet::INVALID_TIME)
        {
            rt = pts;
        }
        else if (dts != Packet::INVALID_TIME)
        {
            rt = dts;
        }

        if (stream->codecpar->codec_id == AV_CODEC_ID_VC1)
        {
            if (m_bMatroska && m_bVC1Correction)
            {
                rt = pts;
                if (!m_bVC1SeenTimestamp)
                {
                    if ((rt == Packet::INVALID_TIME) && (dts != Packet::INVALID_TIME)) {
                        rt = dts;
                    }
                    m_bVC1SeenTimestamp = (pts != Packet::INVALID_TIME);
                }
            }
            else if (m_bVC1Correction)
            {
                rt = dts;
                pPacket->dwFlags |= LAV_PACKET_PARSED;
            }
        }
        else if (stream->codecpar->codec_id == AV_CODEC_ID_MOV_TEXT)
        {
            pPacket->dwFlags |= LAV_PACKET_MOV_TEXT;
        }

        // Mark the packet as parsed, so the forced subtitle parser doesn't hit it
        if ((stream->codecpar->codec_id == AV_CODEC_ID_HDMV_PGS_SUBTITLE) && m_bPGSNoParsing)
        {
            pPacket->dwFlags |= LAV_PACKET_PARSED;
        }

        pPacket->rtStart = pPacket->rtStop = rt;
        if (rt != Packet::INVALID_TIME)
        {
            pPacket->rtStop += ((duration > 0) || (stream->codecpar->codec_id == AV_CODEC_ID_TRUEHD)) ? duration : 1;
        }

        if (stream->codecpar->codec_type == AVMEDIA_TYPE_SUBTITLE)
        {
            pPacket->bDiscontinuity = TRUE;

            if (forcedSubStream)
            {
                pPacket->dwFlags |= LAV_PACKET_FORCED_SUBTITLE;
                pPacket->dwFlags &= ~LAV_PACKET_PARSED;
            }

            if ((stream->codecpar->codec_id == AV_CODEC_ID_SRT) ||
                (stream->codecpar->codec_id == AV_CODEC_ID_SUBRIP))
            {
                pPacket->dwFlags |= LAV_PACKET_SRT;
            }
        }

        if ((stream->codecpar->codec_id == AV_CODEC_ID_PCM_S16BE_PLANAR) ||
            (stream->codecpar->codec_id == AV_CODEC_ID_PCM_S16LE_PLANAR) ||
            (stream->codecpar->codec_id == AV_CODEC_ID_PCM_S24LE_PLANAR) ||
            (stream->codecpar->codec_id == AV_CODEC_ID_PCM_S32LE_PLANAR)) {
            pPacket->dwFlags |= LAV_PACKET_PLANAR_PCM;
        }

        if (stream->codecpar->codec_id == AV_CODEC_ID_WEBVTT)
        {
            std::size_t id_size{ 0U };
            std::size_t settings_size{ 0U };
            std::uint8_t * id{ nullptr };
            std::uint8_t * settings{ nullptr };
            id = av_packet_get_side_data(&pkt, AV_PKT_DATA_WEBVTT_IDENTIFIER, &id_size);
            settings = av_packet_get_side_data(&pkt, AV_PKT_DATA_WEBVTT_SETTINGS, &settings_size);

            const int text_size{ pPacket->GetDataSize() };

            // allocate size for id/settings
            const int pkt_size{ text_size + static_cast<int>(id_size) + 2 + static_cast<int>(settings_size) + 2 };
            pPacket->SetDataSize(pkt_size);

            std::uint8_t * data{ pPacket->GetData() };

            // offset data
            std::memmove(data + id_size + 2 + settings_size + 2, data, text_size);

            // write id
            if (id && (id_size > 0)) {
                std::memcpy(data, id, id_size);
            }

            data[id_size + 0] = '\r';
            data[id_size + 1] = '\n';

            // write settings
            if (settings && (settings_size > 0)) {
                std::memcpy(data + id_size + 2, settings, settings_size);
            }

            data[id_size + 2 + settings_size + 0] = '\r';
            data[id_size + 2 + settings_size + 1] = '\n';
        }

        // Update extradata and send new mediatype, when required
        std::size_t sidedata_size{ 0U };
        std::uint8_t * sidedata{ av_packet_get_side_data(&pkt, AV_PKT_DATA_NEW_EXTRADATA, &sidedata_size) };
        std::size_t paramchange_size{ 0U };
        std::uint8_t * paramchange{ av_packet_get_side_data(&pkt, AV_PKT_DATA_PARAM_CHANGE, &paramchange_size) };
        if ((sidedata && sidedata_size) || (paramchange && paramchange_size))
        {
            CreatePacketMediaType(pPacket, stream->codecpar->codec_id, sidedata, static_cast<int>(sidedata_size), paramchange,
                                  static_cast<int>(paramchange_size));
        }

        pPacket->bSyncPoint = pkt.flags & AV_PKT_FLAG_KEY;
        if (!m_pBluRay && (pkt.flags & AV_PKT_FLAG_CORRUPT))
        {
            pPacket->bDiscontinuity = TRUE;
        }
#ifdef DEBUG
        if (pkt.flags & AV_PKT_FLAG_CORRUPT) {
            DbgLog((LOG_TRACE, 10, L"::GetNextPacket() - Signaling Discontinuinty because of corrupt package"));
        }
#endif

        if (pPacket->rtStart != AV_NOPTS_VALUE) {
            m_rtCurrent = pPacket->rtStart;
        }

        av_packet_unref(&pkt);
    }

    if (m_pBluRay && pPacket)
    {
        const HRESULT hr{ m_pBluRay->ProcessPacket(pPacket) };
        if (hr != S_OK)
        {
            SAFE_DELETE(pPacket);
            bReturnEmpty = bReturnEmpty || (hr == S_FALSE);
        }
    }

    if (m_bH264MVCCombine && pPacket && (pPacket->StreamId == static_cast<DWORD>(m_nH264MVCExtensionStream)))
    {
        if (FAILED(QueueMVCExtension(pPacket)))
        {
            SAFE_DELETE(pPacket);
            return E_FAIL;
        }

        return S_FALSE;
    }

    if (m_bH264MVCCombine && pPacket && (pPacket->StreamId == static_cast<DWORD>(m_nH264MVCBaseStream)))
    {
        const HRESULT hr{ CombineMVCBaseExtension(pPacket) };
        if (hr != S_OK)
        {
            SAFE_DELETE(pPacket);

            // S_FALSE indicates a skipped packet, not a hard failure
            if (hr == S_FALSE) {
                bReturnEmpty = true;
            }
        }
    }

    if (m_DOVI.bRPUMerge && pPacket && ((pPacket->StreamId == static_cast<DWORD>(m_DOVI.nBLStreamId)) || (pPacket->StreamId == static_cast<DWORD>(m_DOVI.nELStreamId))))
    {
        const HRESULT hr{ CombineDOVIRPU(pPacket) };

        // can't return a packet now, as data is missing
        if (hr == S_FALSE)
        {
            pPacket = nullptr;
            bReturnEmpty = true;
        }
    }

    if (bReturnEmpty && !pPacket)
    {
        return S_FALSE;
    }
    if (!pPacket)
    {
        return E_FAIL;
    }

    ParseICYMetadataPacket();

    *ppPacket = pPacket;
    return S_OK;
}

STDMETHODIMP CLAVFDemuxer::QueueMVCExtension(Packet *pPacket)
{
    m_MVCExtensionQueue.push_back(pPacket);
    return S_OK;
}

STDMETHODIMP CLAVFDemuxer::FlushMVCExtensionQueue()
{
    for (auto it{ m_MVCExtensionQueue.begin() }; it != m_MVCExtensionQueue.end(); ++it)
    {
        delete (*it);
    }

    m_MVCExtensionQueue.clear();
    return S_OK;
}

STDMETHODIMP CLAVFDemuxer::CombineMVCBaseExtension(Packet *pBasePacket)
{
    while (!m_MVCExtensionQueue.empty())
    {
        Packet * pExtensionPacket{ m_MVCExtensionQueue.front() };
        if ((pExtensionPacket->rtDTS == pBasePacket->rtDTS) || (pBasePacket->rtDTS == Packet::INVALID_TIME) ||
            (pExtensionPacket->rtDTS == Packet::INVALID_TIME))
        {
            if (pBasePacket->Append(pExtensionPacket) < 0) {
                return E_FAIL;
            }

            m_MVCExtensionQueue.pop_front();
            delete pExtensionPacket;
            return S_OK;
        }
        else if (pExtensionPacket->rtDTS < pBasePacket->rtDTS)
        {
            DbgLog((LOG_TRACE, 10, L"CLAVFDemuxer::CombineMVCBaseExtension(): Dropping extension %I64d, base is %I64d",
                    pExtensionPacket->rtDTS, pBasePacket->rtDTS));
            m_MVCExtensionQueue.pop_front();
            delete pExtensionPacket;
        }
        else if (pExtensionPacket->rtDTS > pBasePacket->rtDTS)
        {
            DbgLog((LOG_TRACE, 10,
                    L"CLAVFDemuxer::CombineMVCBaseExtension(): Dropping base %I64d, next extension is %I64d",
                    pBasePacket->rtDTS, pExtensionPacket->rtDTS));
            return S_FALSE;
        }
    }

    if (m_pBluRay && m_MVCExtensionQueue.empty())
    {
        const HRESULT hr{ m_pBluRay->FillMVCExtensionQueue(pBasePacket->rtDTS) };
        if (hr == S_OK) { return CombineMVCBaseExtension(pBasePacket); } else if (FAILED(hr))
        {
            DbgLog((LOG_TRACE, 10, L"CLAVFDemuxer::CombineMVCBaseExtension(): Filling MVC extension queue failed"));
            return hr;
        }
    }

    DbgLog((LOG_TRACE, 10, L"CLAVFDemuxer::CombineMVCBaseExtension(): Ran out of extension packets for base %I64d",
            pBasePacket->rtDTS));
    return S_FALSE;
}

STDMETHODIMP CLAVFDemuxer::FetchDOVIPacket(Packet** ppPacket)
{
    CheckPointer(ppPacket, E_POINTER);

    if (m_DOVI.queueMergedPackets.empty() == false)
    {
        *ppPacket = m_DOVI.queueMergedPackets.front();
        m_DOVI.queueMergedPackets.pop_front();

        return S_OK;
    }

    return S_FALSE;
}

STDMETHODIMP CLAVFDemuxer::CombineDOVIRPU(Packet *pPacket)
{
    CheckPointer(pPacket, E_POINTER);
    if (pPacket->StreamId == static_cast<DWORD>(m_DOVI.nBLStreamId))
    {
        while (!m_DOVI.queueRPU.empty())
        {
            Packet * pPacketRPU{ m_DOVI.queueRPU.front() };
            if ((pPacketRPU->rtDTS == pPacket->rtDTS) || (pPacket->rtDTS == Packet::INVALID_TIME) ||
                (pPacketRPU->rtDTS == Packet::INVALID_TIME))
            {
                if (pPacket->Append(pPacketRPU) < 0) {
                    return E_OUTOFMEMORY;
                }

                m_DOVI.queueRPU.pop_front();
                delete pPacketRPU;

                return S_OK;
            }
            else if (pPacketRPU->rtDTS < pPacket->rtDTS)
            {
                DbgLog((LOG_TRACE, 10, L"CLAVFDemuxer::CombineDOVIRPU(): Dropping RPU %I64d, base is %I64d",
                        pPacketRPU->rtDTS, pPacket->rtDTS));
                m_DOVI.queueRPU.pop_front();
                delete pPacketRPU;
            }
            else if (pPacketRPU->rtDTS > pPacket->rtDTS)
            {
                DbgLog((LOG_TRACE, 10, L"CLAVFDemuxer::CombineDOVIRPU(): No RPU for base %I64d, next RPU is %I64d",
                        pPacket->rtDTS, pPacketRPU->rtDTS));
                return S_OK;
            }
        }

        // nothing to merge yet, queue BL packet
        m_DOVI.queueBLPackets.push_back(pPacket);
        return S_FALSE;
    }
    else if (pPacket->StreamId == static_cast<DWORD>(m_DOVI.nELStreamId))
    {
        Packet * pPacketRPU{ CreateRPUPacketFromEL(pPacket) };
        while (!m_DOVI.queueBLPackets.empty())
        {
            Packet * pPacketBL{ m_DOVI.queueBLPackets.front() };
            if ((pPacket->rtDTS == pPacketBL->rtDTS) || (pPacketBL->rtDTS == Packet::INVALID_TIME) ||
                (pPacket->rtDTS == Packet::INVALID_TIME))
            {
                if (pPacketRPU)
                {
                    if (pPacketBL->Append(pPacketRPU) < 0)
                    {
                        delete pPacketRPU;
                        return E_OUTOFMEMORY;
                    }
                }

                m_DOVI.queueBLPackets.pop_front();
                m_DOVI.queueMergedPackets.push_back(pPacketBL);

                delete pPacketRPU;
                return S_OK;
            }
            else if (pPacket->rtDTS < pPacketBL->rtDTS)
            {
                DbgLog((LOG_TRACE, 10, L"CLAVFDemuxer::CombineDOVIRPU(): Dropping RPU %I64d, base is %I64d",
                        pPacket->rtDTS, pPacketBL->rtDTS));
                delete pPacketRPU;
                return S_OK;
            }
            else if (pPacket->rtDTS > pPacketBL->rtDTS)
            {
                DbgLog((LOG_TRACE, 10, L"CLAVFDemuxer::CombineDOVIRPU(): No RPU for base %I64d, next RPU is %I64d",
                        pPacketBL->rtDTS, pPacket->rtDTS));

                m_DOVI.queueBLPackets.pop_front();
                m_DOVI.queueMergedPackets.push_back(pPacketBL);
            }
        }

        // queue RPU for the next BL, this case should not usually happen as RPUs come after BLs
        if (pPacketRPU) {
            m_DOVI.queueRPU.push_back(pPacketRPU);
        }
        return S_OK;
    }

    return E_UNEXPECTED;
}

Packet* CLAVFDemuxer::CreateRPUPacketFromEL(Packet* pPacketEL)
{
    if ((m_DOVI.nBLNALSize < 0) || (m_DOVI.nELNALSize < 0)) { return nullptr; }

    const int nBLHeaderSize{ m_DOVI.nBLNALSize > 0 ? m_DOVI.nBLNALSize : 4 };

    CH265Nalu Nalu;
    Nalu.SetBuffer(pPacketEL->GetData(), pPacketEL->GetDataSize(), m_DOVI.nELNALSize);
    while (Nalu.ReadNext())
    {
        if (Nalu.GetType() == HEVC_NAL_UNSPEC62) // RPU
        {
            const int nDataSize{ static_cast<int>(Nalu.GetDataLength()) };

            Packet * pRPUPacket{ new Packet() };

            pRPUPacket->SetDataSize(nDataSize + nBLHeaderSize);
            BYTE * dst{ pRPUPacket->GetData() };

            switch (m_DOVI.nBLNALSize)
            {
            case 0: AV_WB32(dst, 1); break;
            case 1: AV_WB8(dst, static_cast<std::uint8_t>(nDataSize)); break;
            case 2: AV_WB16(dst, static_cast<std::uint16_t>(nDataSize)); break;
            case 3:
                dst[0U] = static_cast<BYTE>(nDataSize >> 16);
                dst[1U] = static_cast<BYTE>(nDataSize >> 8);
                dst[2U] = static_cast<BYTE>(nDataSize);
                break;
            case 4: AV_WB32(dst, nDataSize); break;
            }

            std::memcpy(dst + nBLHeaderSize, Nalu.GetDataBuffer(), nDataSize);

            pRPUPacket->CopyProperties(pPacketEL);
            return pRPUPacket;
        }
    }

    return nullptr;
}

STDMETHODIMP CLAVFDemuxer::FlushDOVIRPUMergeQueues()
{
    for (auto it{ m_DOVI.queueBLPackets.begin() }; it != m_DOVI.queueBLPackets.end(); ++it)
    {
        delete (*it);
    }
    m_DOVI.queueBLPackets.clear();

    for (auto it{ m_DOVI.queueRPU.begin() }; it != m_DOVI.queueRPU.end(); ++it)
    {
        delete (*it);
    }
    m_DOVI.queueRPU.clear();

    for (auto it{ m_DOVI.queueMergedPackets.begin() }; it != m_DOVI.queueMergedPackets.end(); ++it)
    {
        delete (*it);
    }
    m_DOVI.queueMergedPackets.clear();

    return S_OK;
}

STDMETHODIMP CLAVFDemuxer::Seek(REFERENCE_TIME rTime)
{
    int seekStreamId{ m_dActiveStreams[video] };
    std::int64_t seek_pts{ 0 };
retry:
    // If we have a video stream, seek on that one. If we don't, well, then don't!
    if (rTime > 0)
    {
        if (seekStreamId != -1)
        {
            AVStream * stream{ m_avFormat->streams[seekStreamId] };
            seek_pts = ConvertRTToTimestamp(rTime, stream->time_base.num, stream->time_base.den);
        }
        else
        {
            seek_pts = ConvertRTToTimestamp(rTime, 1, AV_TIME_BASE);
        }
    }

    if (seek_pts < 0) {
        seek_pts = 0;
    }

    if ((std::strcmp(m_pszInputFormat, "rawvideo") == 0) && (seek_pts == 0)) {
        return SeekByte(0, AVSEEK_FLAG_BACKWARD);
    }

    const int flags{ AVSEEK_FLAG_BACKWARD };

    int ret{ av_seek_frame(m_avFormat, seekStreamId, seek_pts, flags) };
    if (ret < 0)
    {
        DbgLog((LOG_CUSTOM1, 1, L"::Seek() -- Key-Frame Seek failed"));
        ret = av_seek_frame(m_avFormat, seekStreamId, seek_pts, flags | AVSEEK_FLAG_ANY);
        if (ret < 0)
        {
            DbgLog((LOG_ERROR, 1, L"::Seek() -- Inaccurate Seek failed as well"));
            if ((seekStreamId == m_dActiveStreams[video]) && (seekStreamId != -1) && (m_dActiveStreams[audio] != -1))
            {
                DbgLog((LOG_ERROR, 1, L"::Seek() -- retrying seek on audio stream"));
                seekStreamId = m_dActiveStreams[audio];
                goto retry;
            }
            if (seek_pts == 0)
            {
                DbgLog((LOG_ERROR, 1, L" -> attempting byte seek to position 0"));
                return SeekByte(0, AVSEEK_FLAG_BACKWARD);
            }
        }
    }

    FlushOnSeek();

    return S_OK;
}

STDMETHODIMP CLAVFDemuxer::SeekByte(std::int64_t pos, int flags)
{
    const int ret{ av_seek_frame(m_avFormat, -1, pos, flags | AVSEEK_FLAG_BYTE) };
    if (ret < 0)
    {
        DbgLog((LOG_ERROR, 1, L"::SeekByte() -- Seek failed"));
    }

    FlushOnSeek();

    return S_OK;
}

STDMETHODIMP CLAVFDemuxer::Reset()
{
    return SeekByte(0, AVSEEK_FLAG_ANY);
}

void CLAVFDemuxer::FlushOnSeek()
{
    for (unsigned i{ 0U }; i < m_avFormat->nb_streams; ++i)
    {
        init_parser(m_avFormat, m_avFormat->streams[i]);
        UpdateParserFlags(m_avFormat->streams[i]);
    }

    m_bVC1SeenTimestamp = FALSE;

    // Flush MVC extensions on seek (no-op if empty)
    FlushMVCExtensionQueue();

    // Flush DOVI
    FlushDOVIRPUMergeQueues();

    if (m_DOVI.bsf) {
        av_bsf_flush(m_DOVI.bsf);
    }
}

const char *CLAVFDemuxer::GetContainerFormat() const
{
    return m_pszInputFormat;
}

/////////////////////////////////////////////////////////////////////////////
// IAMExtendedSeeking
STDMETHODIMP CLAVFDemuxer::get_ExSeekCapabilities(long *pExCapabilities)
{
    CheckPointer(pExCapabilities, E_POINTER);
    *pExCapabilities = AM_EXSEEK_CANSEEK;
    if (m_avFormat && (m_avFormat->nb_chapters > 0)) {
        *pExCapabilities |= AM_EXSEEK_MARKERSEEK;
    }
    return S_OK;
}

STDMETHODIMP CLAVFDemuxer::get_MarkerCount(long *pMarkerCount)
{
    CheckPointer(pMarkerCount, E_POINTER);
    CheckPointer(m_avFormat, E_UNEXPECTED);
    *pMarkerCount = static_cast<long>(m_avFormat->nb_chapters);
    return S_OK;
}

STDMETHODIMP CLAVFDemuxer::get_CurrentMarker(long *pCurrentMarker)
{
    CheckPointer(pCurrentMarker, E_POINTER);
    CheckPointer(m_avFormat, E_UNEXPECTED);

    *pCurrentMarker = 0;

    REFERENCE_TIME rtCurrent{ m_rtCurrent };
    IFilterGraph * pGraph{ m_pSettings->GetFilterGraph() };
    if (pGraph)
    {
        IMediaSeeking *pSeeking{ nullptr };
        if (SUCCEEDED(pGraph->QueryInterface(&pSeeking)))
        {
            if (FAILED(pSeeking->GetCurrentPosition(&rtCurrent)))
            {
                DbgLog((LOG_TRACE, 10, L"get_CurrentMarker: Obtaining current playback position failed"));
                rtCurrent = m_rtCurrent;
            }
            SafeRelease(&pSeeking);
        }
        SafeRelease(&pGraph);
    }

    // Can the time_base change in between chapters?
    // Anyhow, we do the calculation in the loop, just to be safe
    for (unsigned int i{ 0U }; i < m_avFormat->nb_chapters; ++i)
    {
        const std::int64_t pts{ ConvertRTToTimestamp(rtCurrent, m_avFormat->chapters[i]->time_base.num,
                                           m_avFormat->chapters[i]->time_base.den) };
        // Check if the pts is in between the bounds of the chapter
        if (pts >= m_avFormat->chapters[i]->start)
        {
            *pCurrentMarker = (i + 1);
            // Many files only have chapter start points and no end times
            if (pts <= m_avFormat->chapters[i]->end) { return S_OK; }
        }
    }
    return *pCurrentMarker > 0 ? S_OK : E_FAIL;
}

STDMETHODIMP CLAVFDemuxer::GetMarkerTime(long MarkerNum, double *pMarkerTime)
{
    CheckPointer(pMarkerTime, E_POINTER);
    // Chapters go by a 1-based index, doh
    const unsigned int index{ static_cast<unsigned int>(MarkerNum - 1) };
    if (index >= m_avFormat->nb_chapters)
    {
        return E_FAIL;
    }

    const REFERENCE_TIME rt{ ConvertTimestampToRT(m_avFormat->chapters[index]->start, m_avFormat->chapters[index]->time_base.num,
                             m_avFormat->chapters[index]->time_base.den) };
    *pMarkerTime = static_cast<double>(rt) / DSHOW_TIME_BASE;

    return S_OK;
}

STDMETHODIMP CLAVFDemuxer::GetMarkerName(long MarkerNum, BSTR *pbstrMarkerName)
{
    CheckPointer(pbstrMarkerName, E_POINTER);
    // Chapters go by a 1-based index, doh
    const unsigned int index{ static_cast<unsigned int>(MarkerNum - 1) };
    if (index >= m_avFormat->nb_chapters)
    {
        return E_FAIL;
    }
    // Get the title, or generate one
    if (AVDictionaryEntry *dictEntry{ av_dict_get(m_avFormat->chapters[index]->metadata, "title", nullptr, 0) })
    {
        *pbstrMarkerName = ConvertCharToBSTR(dictEntry->value);
    }
    else
    {
        std::array<OLECHAR, 128U> wTitle{};
        ::swprintf_s(wTitle.data(), wTitle.size(),  L"Chapter %d", MarkerNum);
        *pbstrMarkerName = SysAllocString(wTitle.data());
    }

    return S_OK;
}

/////////////////////////////////////////////////////////////////////////////
// IKeyFrameInfo
STDMETHODIMP CLAVFDemuxer::GetKeyFrameCount(UINT &nKFs)
{
    if (m_dActiveStreams[video] < 0)
    {
        return E_NOTIMPL;
    }

    if (!m_bMatroska && !m_bAVI && !m_bMP4)
    {
        return E_FAIL;
    }

    // No reliable info for fragmented mp4 files
    if (m_bMP4)
    {
        MOVContext * mov{ reinterpret_cast<MOVContext *>(m_avFormat->priv_data) };
        if (mov->frag_index.nb_items) { return S_FALSE; }
    }

    nKFs = 0;

    AVStream * stream{ m_avFormat->streams[m_dActiveStreams[video]] };
    const int nb_indexes{ avformat_index_get_entries_count(stream) };
    for (int i{ 0 }; i < nb_indexes; ++i)
    {
        const AVIndexEntry * entry{ avformat_index_get_entry(stream, i) };
        if (entry && (entry->flags & AVINDEX_KEYFRAME)) {
            ++nKFs;
        }
    }
    return (nKFs == stream->nb_frames) ? S_FALSE : S_OK;
}

STDMETHODIMP CLAVFDemuxer::GetKeyFrames(const GUID *pFormat, REFERENCE_TIME *pKFs, UINT &nKFs)
{
    CheckPointer(pFormat, E_POINTER);
    CheckPointer(pKFs, E_POINTER);

    if (m_dActiveStreams[video] < 0)
    {
        return E_NOTIMPL;
    }

    if (!m_bMatroska && !m_bAVI && !m_bMP4)
    {
        return E_FAIL;
    }

    // No reliable info for fragmented mp4 files
    if (m_bMP4)
    {
        MOVContext * mov{ reinterpret_cast<MOVContext *>(m_avFormat->priv_data) };
        if (mov->frag_index.nb_items) { return S_FALSE; }
    }

    if (*pFormat != TIME_FORMAT_MEDIA_TIME) { return E_INVALIDARG; }

    const UINT nKFsMax{ nKFs };
    nKFs = 0;

    AVStream * stream{ m_avFormat->streams[m_dActiveStreams[video]] };
    const int nb_indexes{ avformat_index_get_entries_count(stream) };
    for (int i{ 0 }; (i < nb_indexes) && (nKFs < nKFsMax); ++i)
    {
        const AVIndexEntry * entry{ avformat_index_get_entry(stream, i) };
        if (entry && (entry->flags & AVINDEX_KEYFRAME))
        {
            std::int64_t timestamp{ entry->timestamp };

            // MP4 index timestamps are DTS, seeking expects PTS however, so offset them accordingly to ensure seeking
            // works as expected
            if (m_bMP4)
            {
                const MOVStreamContext * sc{ reinterpret_cast<const MOVStreamContext *>(stream->priv_data) };
                std::int64_t compositionOffset{ sc->min_corrected_pts };
                if (sc->tts_data && (static_cast<unsigned>(i) < sc->tts_count))
                {
                    compositionOffset = sc->tts_data[i].offset;
                }
                timestamp += (compositionOffset + sc->dts_shift);
            }

            pKFs[nKFs] = ConvertTimestampToRT(timestamp, stream->time_base.num, stream->time_base.den);
            ++nKFs;
        }
    }
    return S_OK;
}

int CLAVFDemuxer::GetStreamIdxFromTotalIdx(std::size_t index) const
{
    const stream * st{ GetStreamFromTotalIdx(index) };
    if (st) { return st->pid; }
    return -1;
}

const CBaseDemuxer::stream *CLAVFDemuxer::GetStreamFromTotalIdx(std::size_t index) const
{
    int type{ video };
    const std::size_t count_v{ m_streams[video].size() };
    const std::size_t count_a{ m_streams[audio].size() };
    const std::size_t count_s{ m_streams[subpic].size() };
    const std::size_t count_el{ m_streams[video_el].size() };
    if (index >= count_v)
    {
        index -= count_v;
        type = audio;
        if (index >= count_a)
        {
            index -= count_a;
            type = subpic;
            if (index >= count_s)
            {
                index -= count_s;
                type = video_el;
                if (index >= count_el) { return nullptr; }
            }
        }
    }

    return &m_streams[type][index];
}

/////////////////////////////////////////////////////////////////////////////
// ITrackInfo
STDMETHODIMP_(UINT) CLAVFDemuxer::GetTrackCount()
{
    if (!m_avFormat) { return 0; }

    const std::size_t count{ m_streams[video].size() + m_streams[audio].size() + m_streams[subpic].size() + m_streams[video_el].size() };

    return static_cast<UINT>(count);
}

// \param aTrackIdx the track index (from 0 to GetTrackCount()-1)
STDMETHODIMP_(BOOL) CLAVFDemuxer::GetTrackInfo(UINT aTrackIdx, struct TrackElement *pStructureToFill)
{
    DbgLog((LOG_TRACE, 20, L"ITrackInfo::GetTrackInfo(): index %d, struct: %p", aTrackIdx, pStructureToFill));

    if (!m_avFormat || !pStructureToFill) { return FALSE; }

    std::memset(pStructureToFill, 0, sizeof(*pStructureToFill));
    pStructureToFill->Size = sizeof(*pStructureToFill);

    const stream * st{ GetStreamFromTotalIdx(aTrackIdx) };
    if (!st || (st->pid < 0) || ((st->pid >= m_avFormat->nb_streams) && !(st->pid == FORCED_SUBTITLE_PID))) {
        return FALSE;
    }

    if (st->pid == FORCED_SUBTITLE_PID)
    {
        pStructureToFill->FlagDefault = 0;
        pStructureToFill->FlagForced = 1;
        pStructureToFill->Type = TypeSubtitle;
        ::strcpy_s(pStructureToFill->Language.data(), pStructureToFill->Language.size(), "und");
    }
    else
    {
        const AVStream * avst{ m_avFormat->streams[st->pid] };

        // Fill structure
        pStructureToFill->FlagDefault = (avst->disposition & AV_DISPOSITION_DEFAULT);
        pStructureToFill->FlagForced = (avst->disposition & AV_DISPOSITION_FORCED);
        ::strncpy_s(pStructureToFill->Language.data(), pStructureToFill->Language.size(), st->language.c_str(), _TRUNCATE);
        pStructureToFill->Language[3U] = '\0';

        pStructureToFill->Type = (avst->codecpar->codec_type == AVMEDIA_TYPE_VIDEO)
                                     ? TypeVideo
                                     : (avst->codecpar->codec_type == AVMEDIA_TYPE_AUDIO)
                                           ? TypeAudio
                                           : (avst->codecpar->codec_type == AVMEDIA_TYPE_SUBTITLE) ? TypeSubtitle : 0;
    }

    // The following flags are not exported via avformat
    pStructureToFill->FlagLacing = 0;
    pStructureToFill->MaxCache = 0;
    pStructureToFill->MinCache = 0;

    return TRUE;
}

// Get an extended information struct relative to the track type
STDMETHODIMP_(BOOL) CLAVFDemuxer::GetTrackExtendedInfo(UINT aTrackIdx, void *pStructureToFill)
{
    if (!m_avFormat || !pStructureToFill) { return FALSE; }

    const int id{ GetStreamIdxFromTotalIdx(aTrackIdx) };
    if ((id < 0) || (static_cast<unsigned>(id) >= m_avFormat->nb_streams)) {
        return FALSE;
    }

    const AVStream * st{ m_avFormat->streams[id] };

    if (st->codecpar->codec_type == AVMEDIA_TYPE_VIDEO)
    {
        TrackExtendedInfoVideo * pTEIV{ reinterpret_cast<TrackExtendedInfoVideo *>(pStructureToFill) };

        std::memset(pTEIV, 0, sizeof(*pTEIV));

        pTEIV->Size = sizeof(*pTEIV);
        pTEIV->DisplayUnit = 0; // always pixels
        pTEIV->DisplayWidth = st->codecpar->width;
        pTEIV->DisplayHeight = st->codecpar->height;

        pTEIV->PixelWidth = st->codecpar->width;
        pTEIV->PixelHeight = st->codecpar->height;

        pTEIV->AspectRatioType = 0;
        pTEIV->Interlaced = 0;
    }
    else if (st->codecpar->codec_type == AVMEDIA_TYPE_AUDIO)
    {
        TrackExtendedInfoAudio * pTEIA{ reinterpret_cast<TrackExtendedInfoAudio *>(pStructureToFill) };

        std::memset(pTEIA, 0, sizeof(*pTEIA));

        pTEIA->Size = sizeof(*pTEIA);
        pTEIA->BitDepth = st->codecpar->bits_per_coded_sample;
        pTEIA->Channels = st->codecpar->ch_layout.nb_channels;
        pTEIA->OutputSamplingFrequency = static_cast<FLOAT>(st->codecpar->sample_rate);
        pTEIA->SamplingFreq = static_cast<FLOAT>(st->codecpar->sample_rate);
    }

    return TRUE;
}

STDMETHODIMP_(BSTR) CLAVFDemuxer::GetTrackName(UINT aTrackIdx)
{

    const stream * st{ GetStreamFromTotalIdx(aTrackIdx) };
    if (!st) { return nullptr; }

    BSTR trackName{ nullptr };
    if (!st->trackName.empty())
    {
        trackName = ConvertCharToBSTR(st->trackName.c_str());
    }

    return trackName;
}

STDMETHODIMP_(BSTR) CLAVFDemuxer::GetTrackCodecName(UINT aTrackIdx)
{
    if (!m_avFormat) { return nullptr; }

    const int id{ GetStreamIdxFromTotalIdx(aTrackIdx) };
    if ((id < 0) || (static_cast<unsigned>(id) >= m_avFormat->nb_streams)) {
        return FALSE;
    }

    const AVStream * st{ m_avFormat->streams[id] };

    BSTR codecName{ nullptr };

    const std::string codec{ get_codec_name(st->codecpar) };
    if (!codec.empty())
    {
        codecName = ConvertCharToBSTR(codec.c_str());
    }

    return codecName;
}

/////////////////////////////////////////////////////////////////////////////
// IPropertyBag

struct MappedPropertysEntry
{
    const char *original{ nullptr };
    const char *map{ nullptr };
    int stream; // 0 = none, 1 = video, 2 = audio, 3 = sub
};

static std::array<MappedPropertysEntry, 7U> mappedPropertys{{ 
    {"rotation", "rotate", 1},
    {"rotate", nullptr, 1},
    {"stereoscopic3dmode", "stereo_mode", 1},
    {"stereo_mode", nullptr, 1},
    {"stereo_subtitle_offset_id", "3d-plane", 3},
    {"stereo_subtitle_offset_ids", "pg_offset_sequences", 0},
    {"stereo_interactive_offset_ids", "ig_offset_sequences", 0},
}};

STDMETHODIMP CLAVFDemuxer::Read(LPCOLESTR pszPropName, VARIANT *pVar, [[maybe_unused]] IErrorLog *pErrorLog)
{
    CheckPointer(pszPropName, E_INVALIDARG);
    CheckPointer(pVar, E_INVALIDARG);
    int stream{ -1 };

    // Verify type
    if ((pVar->vt != VT_EMPTY) && (pVar->vt != VT_BSTR)) { return E_FAIL; }

    const ATL::CW2A propNameConv(pszPropName);
    const char * propName{ propNameConv };

    // Map property names
    for (int i{ 0 }; i < countof(mappedPropertys); ++i)
    {
        if (::_stricmp(propName, mappedPropertys[i].original) == 0)
        {
            if (mappedPropertys[i].map) {
                propName = mappedPropertys[i].map;
            }
            if (mappedPropertys[i].stream)
            {
                const int nStreamType{ mappedPropertys[i].stream - 1 };
                stream = m_dActiveStreams[nStreamType];
                if ((nStreamType == subpic) && (stream == FORCED_SUBTITLE_PID)) {
                    stream = m_ForcedSubStream;
                }
            }
            break;
        }
    }

    BSTR bstrValue{ nullptr };
    const HRESULT hr{ GetBSTRMetadata(propName, &bstrValue, stream) };
    if (SUCCEEDED(hr))
    {
        VariantClear(pVar);
        pVar->vt = VT_BSTR;
        pVar->bstrVal = bstrValue;
    }
    return hr;
}

STDMETHODIMP CLAVFDemuxer::Write([[maybe_unused]] LPCOLESTR pszPropName, [[maybe_unused]] VARIANT *pVar)
{
    return E_NOTIMPL;
}

static int s_GetHEVCNALSize(const BYTE *extradata, int extradata_size)
{
    if (extradata && (extradata_size >= 23) && (extradata[0U] || extradata[1U] || (extradata[2U] > 1)))
    {
        return (extradata[21U] & 3) + 1;
    }

    return 0;
}

/////////////////////////////////////////////////////////////////////////////
// Internal Functions
STDMETHODIMP CLAVFDemuxer::AddStream(int streamId, bool bIsVideoEnhancementLayer)
{
    HRESULT hr{ S_OK };
    AVStream * pStream{ m_avFormat->streams[streamId] };

    if ((pStream->codecpar->codec_type == AVMEDIA_TYPE_UNKNOWN) || (pStream->discard == AVDISCARD_ALL) ||
        ((pStream->codecpar->codec_id == AV_CODEC_ID_NONE) && (pStream->codecpar->codec_tag == 0)) ||
        (!m_bSubStreams && (pStream->disposition & LAVF_DISPOSITION_SUB_STREAM)) ||
        (pStream->disposition & AV_DISPOSITION_ATTACHED_PIC))
    {
        pStream->discard = AVDISCARD_ALL;
        return S_FALSE;
    }

    stream s;
    s.pid = streamId;

    // Extract language
    const char *lang{ nullptr };
    if (AVDictionaryEntry *dictEntry{ av_dict_get(pStream->metadata, "language", nullptr, 0) })
    {
        lang = dictEntry->value;
    }
    if (lang)
    {
        s.language = ProbeForISO6392(lang);
        s.lcid = ProbeLangForLCID(s.language.c_str());
    }
    else
    {
        s.language = "und";
        s.lcid = 0;
    }
    const char * title{ lavf_get_stream_title(pStream) };
    if (title) {
        s.trackName = title;
    }

    // determine if the stream is an EL stream
    if ((bIsVideoEnhancementLayer == false) && (pStream->codecpar->codec_type == AVMEDIA_TYPE_VIDEO))
    {
        for (unsigned int i{ 0U }; i < m_avFormat->nb_stream_groups; ++i)
        {
            // A group entry can be a nested group, only a pair of plain streams forms a BL/EL pair.
            const AVStreamGroup *const group{ m_avFormat->stream_groups[i] };
            if ((group->type == AV_STREAM_GROUP_PARAMS_DOLBY_VISION) && (group->nb_entries == 2U) &&
                (group->entries[0U]->type == AV_STREAM_GROUP_ENTRY_STREAM) &&
                (group->entries[1U]->type == AV_STREAM_GROUP_ENTRY_STREAM))
            {
                const unsigned int el_idx{ group->params.layered_video->el_index };
                const unsigned int bl_idx{ !el_idx };
                if ((el_idx < 2U) && (group->entries[el_idx]->stream->index == streamId))
                {
                    bIsVideoEnhancementLayer = true;

                    m_DOVI.nBLStreamId = group->entries[bl_idx]->stream->index;
                    m_DOVI.nELStreamId = streamId;

                    m_DOVI.nBLNALSize =
                        s_GetHEVCNALSize(m_avFormat->streams[m_DOVI.nBLStreamId]->codecpar->extradata,
                                         m_avFormat->streams[m_DOVI.nBLStreamId]->codecpar->extradata_size);
                    m_DOVI.nELNALSize =
                        s_GetHEVCNALSize(m_avFormat->streams[m_DOVI.nELStreamId]->codecpar->extradata,
                                         m_avFormat->streams[m_DOVI.nELStreamId]->codecpar->extradata_size);

                    m_DOVI.bRPUMerge = true;

                    break;
                }
            }
        }
    }

    s.streamInfo = new CLAVFStreamInfo(m_avFormat, pStream, m_pszInputFormat, hr, bIsVideoEnhancementLayer);

    if (hr != S_OK)
    {
        delete s.streamInfo;
        pStream->discard = AVDISCARD_ALL;
        return hr;
    }

    switch (pStream->codecpar->codec_type)
    {
    case AVMEDIA_TYPE_VIDEO:
        if (bIsVideoEnhancementLayer) {
            m_streams[video_el].push_back(s);
        } else {
            m_streams[video].push_back(s);
        }
        break;
    case AVMEDIA_TYPE_AUDIO: m_streams[audio].push_back(s); break;
    case AVMEDIA_TYPE_SUBTITLE: m_streams[subpic].push_back(s); break;
    default:
        // unsupported stream
        // Normally this should be caught while creating the stream info already.
        delete s.streamInfo;
        return E_FAIL;
    }
    return S_OK;
}

// Pin creation
STDMETHODIMP CLAVFDemuxer::CreateStreams()
{
    DbgLog((LOG_TRACE, 10, L"CLAVFDemuxer::CreateStreams()"));
    const CAutoLock lock{ m_pLock };

    for (int i{ 0 }; i < countof(m_streams); ++i)
    {
        m_streams[i].Clear();
    }

    m_program = UINT_MAX;

    if ((m_avFormat->nb_programs) && !m_pBluRay)
    {
        DbgLog(
            (LOG_TRACE, 10, L" -> File has %d programs, trying to detect the correct one..", m_avFormat->nb_programs));
        // Use a scoring system to select the best available program
        // A "good" program at least has a valid video and audio stream
        // We'll try here to detect these streams and decide on the best program
        // Every present stream gets one point, if it appears to be valid, it gets 4
        // Every present video stream has also video resolution score: width x height.
        // Valid video streams have a width and height, valid audio streams have a channel count.
        // Total program bitrate is used as a tiebreaker.
        // We search for "good" program with highest score.
        DWORD dwScore{ 0U };                       // Stream found: 1, stream valid: 4
        DWORD dwVideoResolutionProgramScore{ 0U }; // Score = width x height
        DWORD dwProgramBitrate{ 0U };              // Total bitrate of the program
        for (unsigned int i{ 0U }; i < m_avFormat->nb_programs; ++i)
        {
            AVProgram * program{ m_avFormat->programs[i] };
            if (program->nb_stream_indexes > 0)
            {
                DWORD dwVideoScore{ 0U };
                DWORD dwVideoResolutionScore{ 0U };
                DWORD dwAudioScore{ 0U };
                DWORD dwBitrate{ 0U };
                for (unsigned k{ 0U }; k < program->nb_stream_indexes; ++k)
                {
                    const unsigned streamIdx{ program->stream_index[k] };
                    AVStream * st{ m_avFormat->streams[streamIdx] };
                    if (st->codecpar->codec_type == AVMEDIA_TYPE_VIDEO)
                    {
                        if ((st->codecpar->width != 0) && (st->codecpar->height != 0))
                        {
                            dwVideoScore = 4;
                            const DWORD dwResolutionScore{ static_cast<DWORD>(st->codecpar->width * st->codecpar->height) };
                            if (dwResolutionScore > dwVideoResolutionScore) {
                                dwVideoResolutionScore = dwResolutionScore;
                            }
                        }
                        else if (dwVideoScore == 0) {
                            dwVideoScore = 1;
                        }
                    }
                    else if ((st->codecpar->codec_type == AVMEDIA_TYPE_AUDIO) && (dwAudioScore < 4))
                    {
                        if (st->codecpar->ch_layout.nb_channels != 0) {
                            dwAudioScore = 4;
                        } else {
                            dwAudioScore = 1;
                        }
                    }
                }

                AVDictionaryEntry * dict{ av_dict_get(program->metadata, "variant_bitrate", nullptr, 0) };
                if (dict && (dict->value)) {
                    dwBitrate = std::atol(dict->value);
                }

                // Check the score of the previously found stream
                // In addition, we always require a valid video stream (or none), a invalid one is not allowed.
                DbgLog((LOG_TRACE, 10,
                        L"  -> Program %d with score: %ld (video), %ld (video resolution), %ld (audio), %ld (bitrate)",
                        i, dwVideoScore, dwVideoResolutionScore, dwAudioScore, dwBitrate));
                const DWORD dwVideoAndAudioScore{ dwVideoScore + dwAudioScore };
                if ((dwVideoScore != 1) &&
                    ((dwVideoAndAudioScore > dwScore) ||
                     ((dwVideoAndAudioScore == dwScore) && (dwVideoResolutionScore > dwVideoResolutionProgramScore)) ||
                     ((dwVideoAndAudioScore == dwScore) && (dwVideoResolutionScore == dwVideoResolutionProgramScore) &&
                      (dwBitrate > dwProgramBitrate))))
                {
                    dwScore = dwVideoAndAudioScore;
                    dwVideoResolutionProgramScore = dwVideoResolutionScore;
                    dwProgramBitrate = dwBitrate;
                    m_program = i;
                }
            }
        }
        DbgLog((LOG_TRACE, 10, L" -> Using Program %d", m_program));
    }

    // File has programs
    const bool bProgram{ (m_program < m_avFormat->nb_programs) };

    // Discard unwanted programs
    if (bProgram)
    {
        for (unsigned int i{ 0U }; i < m_avFormat->nb_programs; ++i)
        {
            if (i != m_program) {
                m_avFormat->programs[i]->discard = AVDISCARD_ALL;
            }
        }
    }

    // Re-compute the overall file duration based on video and audio durations
    std::int64_t duration{ INT64_MIN };
    std::int64_t st_duration{ 0 };
    std::int64_t start_time{ INT64_MAX };
    std::int64_t st_start_time{ 0 };

    // Number of streams (either in file or in program)
    const unsigned int nbIndex{ bProgram ? m_avFormat->programs[m_program]->nb_stream_indexes : m_avFormat->nb_streams };

    // File has PGS streams
    bool bHasPGS{ false };

    // add streams from selected program, or all streams if no program was selected
    for (unsigned int i{ 0U }; i < nbIndex; ++i)
    {
        const int streamIdx{ static_cast<int>(bProgram ? m_avFormat->programs[m_program]->stream_index[i] : i) };
        if (S_OK != AddStream(streamIdx)) {
            continue;
        }

        AVStream * st{ m_avFormat->streams[streamIdx] };
        if ((st->codecpar->codec_type == AVMEDIA_TYPE_VIDEO) || (st->codecpar->codec_type == AVMEDIA_TYPE_AUDIO))
        {
            if (st->duration != AV_NOPTS_VALUE)
            {
                st_duration = av_rescale_q(st->duration, st->time_base, AV_RATIONAL_TIMEBASE);
                if (st_duration > duration) {
                    duration = st_duration;
                }
            }

            if (st->start_time != AV_NOPTS_VALUE)
            {
                st_start_time = av_rescale_q(st->start_time, st->time_base, AV_RATIONAL_TIMEBASE);
                if (st_start_time < start_time) {
                    start_time = st_start_time;
                }
            }
        }
        if (st->codecpar->codec_id == AV_CODEC_ID_HDMV_PGS_SUBTITLE) {
            bHasPGS = true;
        }
    }

    if ((m_bTSDiscont || (m_avFormat->duration == AV_NOPTS_VALUE)) && (duration != INT64_MIN))
    {
        DbgLog(
            (LOG_TRACE, 10, L" -> Changing duration to %I64d (from %I64d, diff %.3fs)", duration, m_avFormat->duration,
             m_avFormat->duration == AV_NOPTS_VALUE ? 0.0f
                                                    : static_cast<float>((duration - m_avFormat->duration)) / static_cast<float>(AV_TIME_BASE)));
        m_avFormat->duration = duration;
    }
    if ((m_bTSDiscont || (m_avFormat->start_time == AV_NOPTS_VALUE)) && (start_time != INT64_MAX))
    {
        DbgLog((LOG_TRACE, 10, L" -> Changing start_time to %I64d (from %I64d, diff %.3fs)", start_time,
                m_avFormat->start_time,
                m_avFormat->start_time == AV_NOPTS_VALUE
                    ? 0.0f
                    : static_cast<float>((start_time - m_avFormat->start_time)) / static_cast<float>(AV_TIME_BASE)));
        m_avFormat->start_time = start_time;
    }

    if (bHasPGS && (m_pSettings->GetPGSForcedStream()))
    {
        CreatePGSForcedSubtitleStream();
    }

    // Create fake subtitle pin
    if (!m_streams[subpic].empty())
    {
        CreateNoSubtitleStream();
    }

    if (m_bMPEGTS)
    {
        m_bH264MVCCombine = GetH264MVCStreamIndices(m_avFormat, &m_nH264MVCBaseStream, &m_nH264MVCExtensionStream);
    }

    if (m_bMatroska)
    {
        std::list<std::string> pg_sequences;
        for (unsigned i{ 0U }; i < m_avFormat->nb_streams; ++i)
        {
            if (m_avFormat->streams[i]->codecpar->codec_type == AVMEDIA_TYPE_SUBTITLE)
            {
                AVDictionaryEntry * e{ av_dict_get(m_avFormat->streams[i]->metadata, "3d-plane", nullptr, AV_DICT_IGNORE_SUFFIX) };
                if (e && (e->value))
                {
                    pg_sequences.push_back(std::string(e->value));
                }
            }
        }

        // export the list of pg sequences
        if (pg_sequences.size() > 0)
        {
            // strip duplicate entries
            pg_sequences.sort();
            pg_sequences.unique();

            // the values come from file metadata and can be of any length
            std::string offsets;
            for (auto it{ pg_sequences.begin() }; it != pg_sequences.end(); ++it)
            {
                if (!offsets.empty())
                {
                    offsets.push_back(',');
                }
                offsets += *it;
            }

            av_dict_set(&m_avFormat->metadata, "pg_offset_sequences", offsets.c_str(), 0);
        }
    }

    auto pLayerConfig{ dynamic_cast<ILAVFSettingsEnhancementLayers *>(m_pSettings) };
    if (pLayerConfig && (pLayerConfig->GetDemuxVideoEnhancementLayers()) && m_streams[video_el].empty())
    {
        for (unsigned int i{ 0U }; i < nbIndex; ++i)
        {
            const unsigned int streamIdx{ bProgram ? m_avFormat->programs[m_program]->stream_index[i] : i };
            AVStream * st{ m_avFormat->streams[streamIdx] };

            if (st->codecpar->codec_type == AVMEDIA_TYPE_VIDEO)
            {
                const AVPacketSideData * data{ av_packet_side_data_get(st->codecpar->coded_side_data, st->codecpar->nb_coded_side_data, AV_PKT_DATA_DOVI_CONF) };
                if (data)
                {
                    AVDOVIDecoderConfigurationRecord * dovi{ reinterpret_cast<AVDOVIDecoderConfigurationRecord *>(data->data) };
                    if ((dovi->dv_profile == 7) && (dovi->el_present_flag))
                    {
                        CreateDOVIEnhancementLayerSubStream(streamIdx);
                        break;
                    }
                }
            }
        }
    }

    return S_OK;
}

STDMETHODIMP CLAVFDemuxer::CreateDOVIEnhancementLayerSubStream(DWORD dwParentStream)
{
    if (!m_bMatroska && !m_bMP4) { // creating faux streams is kinda dangerous
        return E_UNEXPECTED;
    }

    const AVBitStreamFilter * dovi_bsf{ av_bsf_get_by_name("dovi_split") };
    if (dovi_bsf == nullptr) { return E_UNEXPECTED; }

    AVStream * bl_st{ m_avFormat->streams[dwParentStream] };

    int ret{ av_bsf_alloc(dovi_bsf, &m_DOVI.bsf) };
    if (ret < 0) { return E_FAIL; }

    // set mode for the EL stream, we want the EL and the RPU data
    av_opt_set(m_DOVI.bsf, "mode", "el_rpu", AV_OPT_SEARCH_CHILDREN);

    // copy parameters
    avcodec_parameters_copy(m_DOVI.bsf->par_in, bl_st->codecpar);
    m_DOVI.bsf->time_base_in = bl_st->time_base;

    ret = av_bsf_init(m_DOVI.bsf);
    if (ret < 0)
    {
        av_bsf_free(&m_DOVI.bsf);
        return E_FAIL;
    }

    // create fake stream for the Enhancement Layer
    AVStream * el_st{ avformat_new_stream(m_avFormat, nullptr) };
    avcodec_parameters_copy(el_st->codecpar, m_DOVI.bsf->par_out);

    // setup faux per-stream data for MP4/MOV
    if (m_bMP4)
    {
        el_st->priv_data = av_mallocz(sizeof(MOVStreamContext));
    }

    // copy timing related properties
    el_st->time_base = bl_st->time_base;
    el_st->start_time = bl_st->start_time;
    el_st->pts_wrap_bits = bl_st->pts_wrap_bits;
    el_st->avg_frame_rate = bl_st->avg_frame_rate;
    el_st->r_frame_rate = bl_st->r_frame_rate;

    // track it
    AddStream(el_st->index, true);

    // setup DOVI properties
    m_DOVI.bBSFSplit = true;
    m_DOVI.nBLStreamId = dwParentStream;
    m_DOVI.nELStreamId = el_st->index;

    return S_OK;
}

REFERENCE_TIME CLAVFDemuxer::GetStartTime() const
{
    return av_rescale(m_avFormat->start_time, DSHOW_TIME_BASE, AV_TIME_BASE);
}

// Converts the lavf pts timestamp to a DShow REFERENCE_TIME
// Based on DVDDemuxFFMPEG
REFERENCE_TIME CLAVFDemuxer::ConvertTimestampToRT(std::int64_t pts, int num, int den, std::int64_t starttime) const
{
    if (pts == static_cast<std::int64_t>(AV_NOPTS_VALUE))
    {
        return Packet::INVALID_TIME;
    }

    if (starttime == AV_NOPTS_VALUE)
    {
        if (m_avFormat->start_time != AV_NOPTS_VALUE)
        {
            starttime = av_rescale(m_avFormat->start_time, den, static_cast<std::int64_t>(AV_TIME_BASE) * num);
        }
        else
        {
            starttime = 0;
        }
    }

    if (starttime != 0)
    {
        pts -= starttime;
    }

    // Let av_rescale do the work, its smart enough to not overflow
    const REFERENCE_TIME timestamp{ av_rescale(pts, static_cast<std::int64_t>(num) * DSHOW_TIME_BASE, den) };

    return timestamp;
}

// Converts the lavf pts timestamp to a DShow REFERENCE_TIME
// Based on DVDDemuxFFMPEG
std::int64_t CLAVFDemuxer::ConvertRTToTimestamp(REFERENCE_TIME timestamp, int num, int den, std::int64_t starttime) const
{
    if (timestamp == Packet::INVALID_TIME)
    {
        return static_cast<std::int64_t>(AV_NOPTS_VALUE);
    }

    if (starttime == AV_NOPTS_VALUE)
    {
        if (m_avFormat->start_time != AV_NOPTS_VALUE)
        {
            starttime = av_rescale(m_avFormat->start_time, den, static_cast<std::int64_t>(AV_TIME_BASE) * num);
        }
        else
        {
            starttime = 0;
        }
    }

    std::int64_t pts{ av_rescale(timestamp, den, static_cast<std::int64_t>(num) * DSHOW_TIME_BASE) };
    if (starttime != 0)
    {
        pts += starttime;
    }

    return pts;
}

HRESULT CLAVFDemuxer::UpdateForcedSubtitleStream(unsigned audio_pid)
{
    if (!m_avFormat || (audio_pid >= m_avFormat->nb_streams)) { return E_UNEXPECTED; }

    stream * audiost{ GetStreams(audio)->FindStream(audio_pid) };
    if (!audiost) { return E_FAIL; }

    // Build CSubtitleSelector for this special case
    std::list<CSubtitleSelector> selectors;
    CSubtitleSelector selector;
    selector.audioLanguage = "*";
    selector.subtitleLanguage = audiost->language;
    selector.dwFlagsSet = SUBTITLE_FLAG_PGS;
    selector.dwFlagsNot = 0;
    selectors.push_back(selector);

    selector.subtitleLanguage = "*";
    selectors.push_back(selector);

    const stream * subst{ SelectSubtitleStream(selectors, audiost->language) };
    if (subst)
    {
        m_ForcedSubStream = subst->pid;

        CStreamList * streams{ GetStreams(subpic) };
        stream * forced{ streams->FindStream(FORCED_SUBTITLE_PID) };
        if (forced)
        {
            const CMediaType mtype{ forced->streamInfo->mtypes.back() };
            forced->streamInfo->mtypes.pop_back();
            forced->language = audiost->language;
            forced->lcid = audiost->lcid;

            SUBTITLEINFO * subInfo{ reinterpret_cast<SUBTITLEINFO *>(mtype.Format()) };
            ::strncpy_s(subInfo->IsoLang.data(), subInfo->IsoLang.size(), audiost->language.c_str(), 3);
            subInfo->IsoLang[3U] = 0;

            forced->streamInfo->mtypes.push_back(mtype);
        }
    }

    return subst ? S_OK : S_FALSE;
}

// Select the best video stream
const CBaseDemuxer::stream *CLAVFDemuxer::SelectVideoStream()
{
    const stream *best{ nullptr };
    CStreamList * streams{ GetStreams(video) };

    std::deque<stream>::iterator it;
    for (it = streams->begin(); it != streams->end(); ++it)
    {
        stream * check{ &*it };

        if (!best)
        {
            best = check;
            continue;
        }

        // if the best stream is an unknown codec, prefer any other
        if ((m_avFormat->streams[best->pid]->codecpar->codec_id == AV_CODEC_ID_NONE) &&
            (m_avFormat->streams[check->pid]->codecpar->codec_id != AV_CODEC_ID_NONE))
        {
            best = check;
            continue;
        }

        // prefer default streams
        const bool checkDefault{ (m_avFormat->streams[check->pid]->disposition & AV_DISPOSITION_DEFAULT) != 0 };
        const bool bestDefault{ (m_avFormat->streams[best->pid]->disposition & AV_DISPOSITION_DEFAULT) != 0 };

        if (checkDefault != bestDefault)
        {
            if (checkDefault) {
                best = check;
            }
            continue;
        }

        const std::uint64_t bestPixels{ static_cast<std::uint64_t>(m_avFormat->streams[best->pid]->codecpar->width) *
                              m_avFormat->streams[best->pid]->codecpar->height };
        const std::uint64_t checkPixels{ static_cast<std::uint64_t>(m_avFormat->streams[check->pid]->codecpar->width) *
                               m_avFormat->streams[check->pid]->codecpar->height };

        const int check_nb_f{ av_lav_stream_codec_info_nb_frames(m_avFormat->streams[check->pid]) };
        const int best_nb_f{ av_lav_stream_codec_info_nb_frames(m_avFormat->streams[best->pid]) };
        if (m_bRM && ((check_nb_f > 0) && (best_nb_f <= 0)))
        {
            best = check;
        }
        else if (m_bMP4 && (m_avFormat->streams[check->pid]->nb_frames == 1) && (m_avFormat->streams[best->pid]->nb_frames > 1))
        {
            // avoid selecting a video stream with only one frame
        }
        else if (m_bMP4 && (m_avFormat->streams[best->pid]->nb_frames == 1) && (m_avFormat->streams[check->pid]->nb_frames > 1))
        {
            // prefer a stream with more then one frame, if available
            best = check;
        }
        else if (!m_bRM || (check_nb_f > 0))
        {
            if (checkPixels > bestPixels)
            {
                best = check;
            }
            else if (checkPixels == bestPixels)
            {
                const std::int64_t best_rate{ m_avFormat->streams[best->pid]->codecpar->bit_rate };
                const std::int64_t check_rate{ m_avFormat->streams[check->pid]->codecpar->bit_rate };
                if (best_rate && check_rate && (check_rate > best_rate)) {
                    best = check;
                }
            }
        }
    }

    return best;
}

const CBaseDemuxer::stream * CLAVFDemuxer::SelectVideoELStream([[maybe_unused]] DWORD dwVideoStreamPID)
{
    CStreamList * streams{ GetStreams(video_el) };
    if (streams->empty() == false) {
        return &streams->front();
    }

    return nullptr;
}

static int audio_codec_priority(const AVCodecParameters *par)
{
    int priority{ 0 };
    const AVCodecDescriptor * desc{ avcodec_descriptor_get(par->codec_id) };

    // lossless codecs have highest priority
    if (desc && ((desc->props & (AV_CODEC_PROP_LOSSLESS | AV_CODEC_PROP_LOSSY)) == AV_CODEC_PROP_LOSSLESS))
    {
        priority = 10;
    }
    else if (desc && (desc->props & AV_CODEC_PROP_LOSSLESS))
    {
        priority = 8;

        if (par->codec_id == AV_CODEC_ID_DTS)
        {
            priority = 7;

            if (par->profile == AV_PROFILE_DTS_EXPRESS)
            {
                priority -= 1;
            }
            else if (par->profile == AV_PROFILE_DTS_HD_MA)
            {
                priority += 3;
            }
            else if (par->profile == AV_PROFILE_DTS_HD_HRA)
            {
                priority += 2;
            }
            else if (par->profile >= AV_PROFILE_DTS_ES)
            {
                priority += 1;
            }
        }
    }
    else
    {
        switch (par->codec_id)
        {
        case AV_CODEC_ID_EAC3: priority = 7; break;
        case AV_CODEC_ID_AC3:
        case AV_CODEC_ID_AAC:
        case AV_CODEC_ID_AAC_LATM: priority = 5; break;
        case AV_CODEC_ID_MP3: priority = 3; break;
        }

        // WAVE_FORMAT_EXTENSIBLE is multi-channel PCM, which doesn't have a proper tag otherwise
        if (par->codec_tag == WAVE_FORMAT_EXTENSIBLE)
        {
            priority = 10;
        }
    }

    // low priority for S302M with non-pcm content
    if ((par->codec_id == AV_CODEC_ID_S302M) && (par->codec_tag != -1)) {
        priority = -1;
    }

    return priority;
}

// Select the best audio stream
const CBaseDemuxer::stream *CLAVFDemuxer::SelectAudioStream(std::list<std::string> prefLanguages)
{
    const stream *best{ nullptr };
    CStreamList * streams{ GetStreams(audio) };

    std::deque<stream *> checkedStreams;

    // Filter for language
    if (!prefLanguages.empty())
    {
        std::list<std::string>::iterator it;
        for (it = prefLanguages.begin(); it != prefLanguages.end(); ++it)
        {
            const std::string checkLanguage{ ProbeForISO6392(it->c_str()) };
            std::deque<stream>::iterator sit;
            for (sit = streams->begin(); sit != streams->end(); ++sit)
            {
                const std::string language{ sit->language };
                // check if the language matches
                if (language == checkLanguage)
                {
                    checkedStreams.push_back(&*sit);
                }
            }
            // First language that has any streams is a match
            if (!checkedStreams.empty())
            {
                break;
            }
        }
    }

    // If no language was set, or no matching streams were found
    // Put all streams in there
    if (checkedStreams.empty())
    {
        std::deque<stream>::iterator sit;
        for (sit = streams->begin(); sit != streams->end(); ++sit)
        {
            checkedStreams.push_back(&*sit);
        }
    }

    // Check for a stream with a default flag
    // If in our current set is one, that one prevails
    std::deque<stream *>::iterator sit;
    for (sit = checkedStreams.begin(); sit != checkedStreams.end(); ++sit)
    {
        if (m_avFormat->streams[(*sit)->pid]->disposition & AV_DISPOSITION_DEFAULT)
        {
            best = *sit;
            break;
        }
    }

    const BOOL bCheckQuality{ m_pSettings->GetPreferHighQualityAudioStreams() };
    const BOOL bImpaired{ m_pSettings->GetUseAudioForHearingVisuallyImpaired() };
#define DISPO_IMPAIRED (AV_DISPOSITION_HEARING_IMPAIRED | AV_DISPOSITION_VISUAL_IMPAIRED)

    if (!best && !checkedStreams.empty())
    {
        // If only one stream is left, just use that one
        if (checkedStreams.size() == 1)
        {
            best = checkedStreams.at(0);
        }
        else
        {
            // Check for quality
            std::deque<stream *>::iterator qualityIt;
            for (qualityIt = checkedStreams.begin(); qualityIt != checkedStreams.end(); ++qualityIt)
            {
                if (!best)
                {
                    best = *qualityIt;
                    continue;
                }
                AVStream * old_stream{ m_avFormat->streams[best->pid] };
                AVStream * new_stream{ m_avFormat->streams[(*qualityIt)->pid] };

                // ignore streams with an unknown codec or no decoder
                if ((new_stream->codecpar->codec_id == AV_CODEC_ID_NONE) || (avcodec_find_decoder(new_stream->codecpar->codec_id) == nullptr)) {
                    continue;
                } else if ((old_stream->codecpar->codec_id == AV_CODEC_ID_NONE) || (avcodec_find_decoder(old_stream->codecpar->codec_id) == nullptr))
                {
                    best = *qualityIt;
                    continue;
                }

                const int check_nb_f{ av_lav_stream_codec_info_nb_frames(new_stream) };
                const int best_nb_f{ av_lav_stream_codec_info_nb_frames(old_stream) };
                if (m_bRM && ((check_nb_f > 0) && (best_nb_f <= 0)))
                {
                    best = *qualityIt;
                }
                else if (!m_bRM || (check_nb_f > 0))
                {
                    if (!(old_stream->disposition & DISPO_IMPAIRED) != !(new_stream->disposition & DISPO_IMPAIRED))
                    {
                        if ((bImpaired && !(old_stream->disposition & DISPO_IMPAIRED)) ||
                            (!bImpaired && !(new_stream->disposition & DISPO_IMPAIRED)))
                        {
                            best = *qualityIt;
                        }
                        continue;
                    }
                    if (!bCheckQuality) {
                        continue;
                    }

                    // First, check number of channels
                    const int old_num_chans{ old_stream->codecpar->ch_layout.nb_channels };
                    const int new_num_chans{ new_stream->codecpar->ch_layout.nb_channels };
                    if (new_num_chans > old_num_chans)
                    {
                        best = *qualityIt;
                    }
                    else if (new_num_chans == old_num_chans)
                    {
                        // Same number of channels, check codec
                        const int old_priority{ audio_codec_priority(old_stream->codecpar) };
                        const int new_priority{ audio_codec_priority(new_stream->codecpar) };
                        if (new_priority > old_priority)
                        {
                            best = *qualityIt;
                        }
                    }
                }
            }
        }
    }

    return best;
}

static inline bool does_language_match(std::string selector, std::string selectee)
{
    return ((selector == "*") || (selector == selectee));
}

// ugly hack to only convert ascii to lower case, as there is no proper unicode function for utf-8 in std::string
static inline char asciitolower(char in)
{
    if ((in <= 'Z') && (in >= 'A')) { return in - ('Z' - 'z'); }
    {
        return in;
    }
}

// Select the best subtitle stream
const CBaseDemuxer::stream *CLAVFDemuxer::SelectSubtitleStream(std::list<CSubtitleSelector> subtitleSelectors,
                                                               std::string audioLanguage)
{
    const stream *best{ nullptr };
    CStreamList * streams{ GetStreams(subpic) };

    std::deque<stream *> checkedStreams;

    std::list<CSubtitleSelector>::iterator it{ subtitleSelectors.begin() };
    for (it = subtitleSelectors.begin(); (it != subtitleSelectors.end()) && checkedStreams.empty(); ++it)
    {

        if (!does_language_match(it->audioLanguage, audioLanguage)) {
            continue;
        }

        if (it->subtitleLanguage == "off") {
            break;
        }

        // lower-case version of the trackname query
        std::string subtitleTrackNameQueryLower{ it->subtitleTrackName };
        if (subtitleTrackNameQueryLower.empty() == false) {
            std::transform(subtitleTrackNameQueryLower.begin(), subtitleTrackNameQueryLower.end(),
                           subtitleTrackNameQueryLower.begin(), asciitolower);
        }

        std::deque<stream>::iterator sit;
        for (sit = streams->begin(); sit != streams->end(); ++sit)
        {
            if (sit->pid == NO_SUBTITLE_PID) {
                continue;
            }


            if (!subtitleTrackNameQueryLower.empty())
            {
                // create lowercase version of the track name
                std::string trackNameLower{ sit->trackName };
                std::transform(trackNameLower.begin(), trackNameLower.end(), trackNameLower.begin(), asciitolower);

                if (trackNameLower.find(subtitleTrackNameQueryLower) == std::string::npos) {
                    continue;
                }
            }

            if (sit->pid == FORCED_SUBTITLE_PID)
            {
                if (((it->dwFlagsSet == 0) || it->dwFlagsSet & SUBTITLE_FLAG_VIRTUAL) &&
                    (does_language_match(it->subtitleLanguage, audioLanguage))) {
                    checkedStreams.push_back(&*sit);
                }
                continue;
            }

            const bool streamIsDefault{ (m_avFormat->streams[sit->pid]->disposition & AV_DISPOSITION_DEFAULT) != 0 };
            const bool streamIsForced{ (m_avFormat->streams[sit->pid]->disposition & AV_DISPOSITION_FORCED) != 0 };
            const bool streamIsImpaired{ (m_avFormat->streams[sit->pid]->disposition &
                                    (AV_DISPOSITION_HEARING_IMPAIRED | AV_DISPOSITION_VISUAL_IMPAIRED)) != 0 };
            const bool streamIsNormal{ !streamIsDefault && !streamIsForced && !streamIsImpaired };
            const bool streamIsPgsFormat{ (m_avFormat->streams[sit->pid]->codecpar->codec_id == AV_CODEC_ID_HDMV_PGS_SUBTITLE) };

            const bool flagsSetMatch{ ((it->dwFlagsSet == 0) ||
                 ((it->dwFlagsSet & SUBTITLE_FLAG_DEFAULT) && streamIsDefault) ||
                 ((it->dwFlagsSet & SUBTITLE_FLAG_FORCED) && streamIsForced) ||
                 ((it->dwFlagsSet & SUBTITLE_FLAG_IMPAIRED) && streamIsImpaired) ||
                 ((it->dwFlagsSet & SUBTITLE_FLAG_PGS) && streamIsPgsFormat) ||
                 ((it->dwFlagsSet & SUBTITLE_FLAG_NORMAL) && streamIsNormal)
                ) };

            const bool flagsNotMatch{ (!((it->dwFlagsNot & SUBTITLE_FLAG_DEFAULT) && streamIsDefault) &&
                 !((it->dwFlagsNot & SUBTITLE_FLAG_FORCED) && streamIsForced) &&
                 !((it->dwFlagsNot & SUBTITLE_FLAG_IMPAIRED) && streamIsImpaired) &&
                 !((it->dwFlagsNot & SUBTITLE_FLAG_NORMAL) && streamIsNormal)
                ) };

            if (flagsSetMatch && flagsNotMatch)
            {
                const std::string streamLanguage{ sit->language };
                if (does_language_match(it->subtitleLanguage, streamLanguage)) {
                    checkedStreams.push_back(&*sit);
                }
            }
        }
    }

    if (!checkedStreams.empty()) {
        best = streams->FindStream(checkedStreams.front()->pid);
    } else {
        best = streams->FindStream(NO_SUBTITLE_PID);
    }

    return best;
}


STDMETHODIMP_(DWORD) CLAVFDemuxer::GetStreamFlags(DWORD dwStream)
{
    if (!m_avFormat || (dwStream >= m_avFormat->nb_streams)) { return 0; }

    // redirect to the original stream
    if (m_bMP4 && m_DOVI.bBSFSplit && (dwStream == static_cast<DWORD>(m_DOVI.nELStreamId))) {
        dwStream = m_DOVI.nBLStreamId;
    }

    DWORD dwFlags{ 0U };
    AVStream * st{ m_avFormat->streams[dwStream] };

    if (std::strcmp(m_pszInputFormat, "rawvideo") == 0) {
        dwFlags |= LAV_STREAM_FLAG_ONLY_DTS;
    }

    if ((st->codecpar->codec_id == AV_CODEC_ID_H264) &&
        (m_bAVI || m_bPMP || (m_bMatroska && (!st->codecpar->extradata_size || (st->codecpar->extradata[0U] != 1))) ||
         (m_bMP4 && st->priv_data && ((reinterpret_cast<MOVStreamContext *>(st->priv_data))->ctts_count == 0)))) {
        dwFlags |= LAV_STREAM_FLAG_ONLY_DTS;
    }

    if ((st->codecpar->codec_id == AV_CODEC_ID_HEVC) &&
        (m_bAVI || (m_bMP4 && st->priv_data && ((reinterpret_cast<MOVStreamContext *>(st->priv_data))->ctts_count == 0)))) {
        dwFlags |= LAV_STREAM_FLAG_ONLY_DTS;
    }

    if ((st->codecpar->codec_id == AV_CODEC_ID_VVC) &&
        (m_bAVI || (m_bMP4 && st->priv_data && ((reinterpret_cast<MOVStreamContext *>(st->priv_data))->ctts_count == 0)))) {
        dwFlags |= LAV_STREAM_FLAG_ONLY_DTS;
    }

    if (m_bMatroska && ((st->codecpar->codec_id == AV_CODEC_ID_RV30) || (st->codecpar->codec_id == AV_CODEC_ID_RV40))) {
        dwFlags |= LAV_STREAM_FLAG_RV34_MKV;
    }

    if (m_avFormat->flags & AVFMT_FLAG_NETWORK) {
        dwFlags |= LAV_STREAM_FLAG_LIVE;
    }

    return dwFlags;
}

STDMETHODIMP_(int) CLAVFDemuxer::GetPixelFormat(DWORD dwStream)
{
    if (!m_avFormat || (dwStream >= m_avFormat->nb_streams)) { return AV_PIX_FMT_NONE; }

    return m_avFormat->streams[dwStream]->codecpar->format;
}

STDMETHODIMP_(int) CLAVFDemuxer::GetHasBFrames(DWORD dwStream)
{
    if (!m_avFormat || (dwStream >= m_avFormat->nb_streams)) { return -1; }

    return m_avFormat->streams[dwStream]->codecpar->video_delay;
}

STDMETHODIMP CLAVFDemuxer::GetSideData(DWORD dwStream, GUID guidType, const BYTE **pData, std::size_t *pSize)
{
    if (!m_avFormat || (dwStream >= m_avFormat->nb_streams)) { return E_INVALIDARG; }

    if (guidType == IID_MediaSideDataFFMpeg)
    {
        CBaseDemuxer::stream * pStream{ FindStream(dwStream) };
        if (!pStream) { return E_FAIL; }

        pStream->SideData.side_data = m_avFormat->streams[dwStream]->codecpar->coded_side_data;
        pStream->SideData.side_data_elems = m_avFormat->streams[dwStream]->codecpar->nb_coded_side_data;
        *pData = reinterpret_cast<BYTE *>(&pStream->SideData);
        *pSize = sizeof(pStream->SideData);

        return S_OK;
    }

    return E_INVALIDARG;
}

STDMETHODIMP CLAVFDemuxer::GetBSTRMetadata(const char *key, BSTR *pbstrValue, int stream)
{
    if (!m_avFormat) { return VFW_E_NOT_FOUND; }

    if (stream >= static_cast<int>(m_avFormat->nb_streams)) {
        return E_INVALIDARG;
    }

    if ((::_stricmp(key, "rotate") == 0) && (stream >= 0))
    {
        const AVPacketSideData * sd{ av_packet_side_data_get(
            m_avFormat->streams[stream]->codecpar->coded_side_data,
            m_avFormat->streams[stream]->codecpar->nb_coded_side_data, AV_PKT_DATA_DISPLAYMATRIX) };

        if (sd && (sd->size == (9*sizeof(std::int32_t))))
        {
            const double dRotation{ av_display_rotation_get(reinterpret_cast<const std::int32_t *>(sd->data)) };
            int nRotation{ -lrint(dRotation) };

            // normalize rotation to 0-360
            while (nRotation < 0) {
                nRotation += 360;
            }

            while (nRotation >= 360) {
                nRotation -= 360;
            }

            std::array<char, 34U> buf{0};
            ::sprintf_s(buf.data(), buf.size(),  "%d", nRotation);
            *pbstrValue = ConvertCharToBSTR(buf.data());
            if (*pbstrValue == nullptr) { return E_OUTOFMEMORY; }

            return S_OK;
        }
    }

    AVDictionaryEntry * entry{ av_dict_get(stream >= 0 ? m_avFormat->streams[stream]->metadata : m_avFormat->metadata,
                                           key, nullptr, AV_DICT_IGNORE_SUFFIX) };
    if (!entry || (!entry->value) || (entry->value[0U] == '\0')) { return VFW_E_NOT_FOUND; }

    *pbstrValue = ConvertCharToBSTR(entry->value);
    if (*pbstrValue == nullptr) { return E_OUTOFMEMORY; }

    return S_OK;
}
