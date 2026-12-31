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

#include "LAVSubtitleConsumer.h"

#include "LAVVideo.h"
#include "Media.h"
#include "version.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>


#define OFFSET(x) offsetof(LAVSubtitleConsumerContext, x)
// clang-format off
static const std::array<SubRenderOption, 4U> options{{ 
  { "name",              OFFSET(name),              SROPT_TYPE_STRING, SROPT_FLAG_READONLY },
  { "version",           OFFSET(version),           SROPT_TYPE_STRING, SROPT_FLAG_READONLY },
  { "originalVideoSize", OFFSET(originalVideoSize), SROPT_TYPE_SIZE,   SROPT_FLAG_READONLY },
  { nullptr }
}};
// clang-format on

#define FAST_DIV255(x) ((((x) + 128) * 257) >> 16)

CLAVSubtitleConsumer::CLAVSubtitleConsumer(CLAVVideo *pLAVVideo)
    : CSubRenderOptionsImpl(::options.data(), &context)
    , CUnknown(L"CLAVSubtitleConsumer", nullptr)
    , m_pLAVVideo{pLAVVideo}
{
    std::memset(&context, 0, sizeof(context));
    context.name = TEXT(LAV_VIDEO);
    context.version = TEXT(LAV_VERSION_STR);
    m_evFrame.Reset();
}

CLAVSubtitleConsumer::~CLAVSubtitleConsumer(void)
{
    if (m_pProvider)
    {
        m_pProvider->Disconnect();
    }
    Disconnect();
}

STDMETHODIMP CLAVSubtitleConsumer::NonDelegatingQueryInterface(REFIID riid, void **ppv)
{
    CheckPointer(ppv, E_POINTER);

    *ppv = nullptr;

    return QI(ISubRenderConsumer) QI(ISubRenderConsumer2) __super::NonDelegatingQueryInterface(riid, ppv);
}

STDMETHODIMP CLAVSubtitleConsumer::Connect(ISubRenderProvider *subtitleRenderer)
{
    SafeRelease(&m_pProvider);
    m_pProvider = subtitleRenderer;
    return S_OK;
}

STDMETHODIMP CLAVSubtitleConsumer::Disconnect(void)
{
    SafeRelease(&m_pProvider);
    if (m_pSwsContext)
    {
        sws_freeContext(m_pSwsContext);
        m_pSwsContext = nullptr;
    }
    return S_OK;
}

STDMETHODIMP CLAVSubtitleConsumer::DeliverFrame([[maybe_unused]] REFERENCE_TIME start, [[maybe_unused]] REFERENCE_TIME stop, [[maybe_unused]] LPVOID frameContext,
                                                ISubRenderFrame *subtitleFrame)
{
    ASSERT(m_SubtitleFrame == nullptr);
    if (subtitleFrame) {
        subtitleFrame->AddRef();
    }
    m_SubtitleFrame = subtitleFrame;
    m_evFrame.Set();

    return S_OK;
}

STDMETHODIMP CLAVSubtitleConsumer::Clear([[maybe_unused]] REFERENCE_TIME clearNewerThan)
{
    m_pLAVVideo->RedrawStillImage();
    return S_OK;
}

STDMETHODIMP CLAVSubtitleConsumer::RequestFrame(REFERENCE_TIME rtStart, REFERENCE_TIME rtStop)
{
    CheckPointer(m_pProvider, E_FAIL);
    return m_pProvider->RequestFrame(rtStart, rtStop, nullptr);
}

STDMETHODIMP CLAVSubtitleConsumer::ProcessFrame(LAVFrame *pFrame)
{
    CheckPointer(m_pProvider, E_FAIL);
    LPDIRECT3DSURFACE9 pSurface{ nullptr };

    // Wait for the requested frame
    m_evFrame.Wait();

    if (m_SubtitleFrame != nullptr)
    {
        int count{ 0 };
        if (FAILED(m_SubtitleFrame->GetBitmapCount(&count)))
        {
            count = 0;
        }

        if (count == 0)
        {
            SafeRelease(&m_SubtitleFrame);
            return S_FALSE;
        }

        std::array<BYTE *, 4U> data{ nullptr};
        std::array<std::ptrdiff_t, 4U> stride{0};
        const LAVPixelFormat format{ pFrame->format };
        const int bpp{ pFrame->bpp };

        if (pFrame->format == LAVPixFmt_DXVA2)
        {
            SafeRelease(&m_SubtitleFrame);
            return E_FAIL;
        }
        else if (pFrame->format == LAVPixFmt_D3D11)
        {
            SafeRelease(&m_SubtitleFrame);
            return E_FAIL;
        }
        else
        {
            if (!(pFrame->flags & LAV_FRAME_FLAG_BUFFER_MODIFY))
            {
                CopyLAVFrameInPlace(pFrame);
            }
            std::memcpy(&data, &pFrame->data, sizeof(pFrame->data));
            std::memcpy(stride.data(), &pFrame->stride, sizeof(pFrame->stride));
        }

        RECT videoRect;
        ::SetRect(&videoRect, 0, 0, pFrame->width, pFrame->height);

        RECT subRect;
        m_SubtitleFrame->GetOutputRect(&subRect);

        ULONGLONG id{ 0U };
        POINT position;
        SIZE size;
        const std::uint8_t *rgbData;
        int pitch{ 0 };
        for (int i{ 0 }; i < count; ++i)
        {
            if (FAILED(m_SubtitleFrame->GetBitmap(i, &id, &position, &size, reinterpret_cast<LPCVOID *>(&rgbData), &pitch)))
            {
                DbgLog((LOG_TRACE, 10, L"GetBitmap() failed on index %d", i));
                break;
            }
            ProcessSubtitleBitmap(format, bpp, videoRect, data.data(), stride.data(), subRect, position, size, rgbData, pitch);
        }

        if (pSurface) {
            pSurface->UnlockRect();
        }

        SafeRelease(&m_SubtitleFrame);
        return S_OK;
    }

    return S_FALSE;
}

struct LavFfSubtitlePixfmtMapEntry
{
    LAVPixelFormat pixfmt;
    AVPixelFormat ffpixfmt;
};

static std::array<LavFfSubtitlePixfmtMapEntry, 12U> lav_ff_subtitle_pixfmt_map{{ 
    {LAVPixFmt_YUV420, AV_PIX_FMT_YUVA420P}, {LAVPixFmt_YUV420bX, AV_PIX_FMT_YUVA420P},
    {LAVPixFmt_YUV422, AV_PIX_FMT_YUVA422P}, {LAVPixFmt_YUV422bX, AV_PIX_FMT_YUVA422P},
    {LAVPixFmt_YUV444, AV_PIX_FMT_YUVA444P}, {LAVPixFmt_YUV444bX, AV_PIX_FMT_YUVA444P},
    {LAVPixFmt_NV12, AV_PIX_FMT_YUVA420P},   {LAVPixFmt_P016, AV_PIX_FMT_YUVA420P},
    {LAVPixFmt_YUY2, AV_PIX_FMT_YUVA422P},   {LAVPixFmt_RGB24, AV_PIX_FMT_BGRA},
    {LAVPixFmt_RGB32, AV_PIX_FMT_BGRA},      {LAVPixFmt_ARGB32, AV_PIX_FMT_BGRA},
}};

static std::array<LAVPixFmtDesc, 4U> ff_sub_pixfmt_desc{{ 
    {1, 4, {1, 2, 2, 1}, {1, 2, 2, 1}}, ///< PIX_FMT_YUVA420P
    {1, 4, {1, 2, 2, 1}, {1, 1, 1, 1}}, ///< PIX_FMT_YUVA422P
    {1, 4, {1, 1, 1, 1}, {1, 1, 1, 1}}, ///< PIX_FMT_YUVA444P
    {4, 1, {1}, {1}},                   ///< PIX_FMT_BGRA
}};

static LAVPixFmtDesc getFFSubPixelFormatDesc(AVPixelFormat pixFmt)
{
    int index{ 0 };
    switch (pixFmt)
    {
    case AV_PIX_FMT_YUVA420P: index = 0; break;
    case AV_PIX_FMT_YUVA422P: index = 1; break;
    case AV_PIX_FMT_YUVA444P: index = 2; break;
    case AV_PIX_FMT_BGRA: index = 3; break;
    default: ASSERT(0);
    }
    return ff_sub_pixfmt_desc[index];
}

static AVPixelFormat getFFPixFmtForSubtitle(LAVPixelFormat pixFmt)
{
    for (int i{ 0 }; i < countof(lav_ff_subtitle_pixfmt_map); ++i)
    {
        if (lav_ff_subtitle_pixfmt_map[i].pixfmt == pixFmt)
        {
            return lav_ff_subtitle_pixfmt_map[i].ffpixfmt;
        }
    }
    ASSERT(0);
    return AV_PIX_FMT_NONE;
}

STDMETHODIMP CLAVSubtitleConsumer::SelectBlendFunction()
{
    switch (m_PixFmt)
    {
    case LAVPixFmt_RGB32:
    case LAVPixFmt_RGB24: blend = &CLAVSubtitleConsumer::blend_rgb_c; break;
    case LAVPixFmt_NV12: blend = &CLAVSubtitleConsumer::blend_yuv_c<std::uint8_t, 1>; break;
    case LAVPixFmt_P016: blend = &CLAVSubtitleConsumer::blend_yuv_c<std::uint16_t, 1>; break;
    case LAVPixFmt_YUV420:
    case LAVPixFmt_YUV422:
    case LAVPixFmt_YUV444: blend = &CLAVSubtitleConsumer::blend_yuv_c<std::uint8_t, 0>; break;
    case LAVPixFmt_YUV420bX:
    case LAVPixFmt_YUV422bX:
    case LAVPixFmt_YUV444bX: blend = &CLAVSubtitleConsumer::blend_yuv_c<std::uint16_t, 0>; break;
    case LAVPixFmt_YUY2: blend = &CLAVSubtitleConsumer::blend_yuv_c<std::uint8_t, 0>; break;
    default: DbgLog((LOG_ERROR, 10, L"ProcessSubtitleBitmap(): No Blend function available")); blend = nullptr;
    }

    return S_OK;
}

STDMETHODIMP CLAVSubtitleConsumer::ProcessSubtitleBitmap(LAVPixelFormat pixFmt, int bpp, RECT videoRect,
                                                         BYTE *videoData[4U], std::ptrdiff_t videoStride[4U], RECT subRect,
                                                         POINT subPosition, SIZE subSize, const std::uint8_t *rgbData,
                                                         std::ptrdiff_t pitch)
{
    if ((subRect.left != 0) || (subRect.top != 0))
    {
        DbgLog((LOG_ERROR, 10, L"ProcessSubtitleBitmap(): Left/Top in SubRect non-zero"));
    }

    BOOL bNeedScaling{ FALSE };

    // We need scaling if the width is not the same, or the subtitle rect is higher then the video rect
    if ((subRect.right != videoRect.right) || (subRect.bottom > videoRect.bottom))
    {
        bNeedScaling = TRUE;
    }

    if ((pixFmt != LAVPixFmt_RGB32) && (pixFmt != LAVPixFmt_RGB24))
    {
        bNeedScaling = TRUE;
    }

    if (m_PixFmt != pixFmt)
    {
        m_PixFmt = pixFmt;
        SelectBlendFunction();
    }

    // P010/P016 is always handled like its 16 bpp to compensate for having the data in the high bits
    if (pixFmt == LAVPixFmt_P016) {
        bpp = 16;
    }

    std::array<BYTE *, 4U> subData{ nullptr, nullptr, nullptr, nullptr};
    std::array<std::ptrdiff_t, 4U> subStride{0, 0, 0, 0};
    std::uint8_t *tmpBuf{ nullptr };
    AVPixelFormat avPixFmt{ AV_PIX_FMT_NONE };
    RECT newRect{};
    SIZE newSize{};
    std::array<const std::uint8_t *, 4U> src{ nullptr, nullptr, nullptr, nullptr };
    std::array<std::ptrdiff_t, 4U> srcStride{ 0, 0, 0, 0 };
    int videoWidth{ 0 };
    int videoHeight{ 0 };
    std::ptrdiff_t yStride{ 0 };
    std::ptrdiff_t uvStride{ 0 };
    BYTE *yPlane{ nullptr };
    BYTE *uPlane{ nullptr };
    BYTE *vPlane{ nullptr };
    BYTE *planar[4U]{ nullptr, nullptr, nullptr, nullptr };
    std::ptrdiff_t planarStride[4U]{ 0, 0, 0, 0 };

    // If we need scaling (either scaling or pixel conversion), do it here before starting the blend process
    if (bNeedScaling)
    {
        avPixFmt = getFFPixFmtForSubtitle(pixFmt);

        // Calculate scaled size
        // We must ensure that the scaled subs still fit into the video

        // HACK: Scale to video size. In the future, we should take AR and the likes into account
        newRect = videoRect;
        /*
        float subAR{ static_cast<float>(subRect.right) / static_cast<float>(subRect.bottom) };
        if (newRect.right != videoRect.right) {
          newRect.right = videoRect.right;
          newRect.bottom = (LONG)(newRect.right / subAR);
        }
        if (newRect.bottom > videoRect.bottom) {
          newRect.bottom = videoRect.bottom;
          newRect.right = (LONG)(newRect.bottom * subAR);
        }*/

        newSize.cx = static_cast<LONG>(av_rescale(subSize.cx, newRect.right, subRect.right));
        newSize.cy = static_cast<LONG>(av_rescale(subSize.cy, newRect.bottom, subRect.bottom));

        // And scaled position
        subPosition.x = static_cast<LONG>(av_rescale(subPosition.x, newSize.cx, subSize.cx));
        subPosition.y = static_cast<LONG>(av_rescale(subPosition.y, newSize.cy, subSize.cy));

        m_pSwsContext =
            sws_getCachedContext(m_pSwsContext, subSize.cx, subSize.cy, AV_PIX_FMT_BGRA, newSize.cx, newSize.cy,
                                 avPixFmt, SWS_BILINEAR | SWS_FULL_CHR_H_INP, nullptr, nullptr, nullptr);

        src = { reinterpret_cast<const std::uint8_t *>(rgbData), nullptr, nullptr, nullptr};
        srcStride[0U] = pitch;

        const LAVPixFmtDesc desc{ getFFSubPixelFormatDesc(avPixFmt) };
        const std::ptrdiff_t stride{ FFALIGN(newSize.cx, 64) * desc.codedbytes };

        for (int plane{ 0 }; plane < desc.planes; ++plane)
        {
            subStride[plane] = stride / desc.planeWidth[plane];
            const std::size_t size{ static_cast<std::size_t>(subStride[plane] * FFALIGN(newSize.cy, 2) / desc.planeHeight[plane]) };
            subData[plane] = reinterpret_cast<BYTE *>(av_mallocz(size + AV_INPUT_BUFFER_PADDING_SIZE));
            if (subData[plane] == nullptr) {
                goto fail;
            }
        }

        // Un-pre-multiply alpha for YUV formats
        // TODO: Can we SIMD this? See ARGBUnattenuateRow_C/SSE2 in libyuv
        if (avPixFmt != AV_PIX_FMT_BGRA)
        {
            tmpBuf = reinterpret_cast<std::uint8_t *>(av_malloc(pitch * subSize.cy));
            if (tmpBuf == nullptr) {
                goto fail;
            }

            std::memcpy(tmpBuf, rgbData, pitch * subSize.cy);
            for (int line{ 0 }; line < subSize.cy; ++line)
            {
                std::uint8_t * p{ tmpBuf + line * pitch };
                for (int col{ 0 }; col < subSize.cx; ++col)
                {
                    if ((p[3U] != 0) && (p[3U] != 255))
                    {
                        p[0U] = av_clip_uint8(p[0U] * 255 / p[3U]);
                        p[1U] = av_clip_uint8(p[1U] * 255 / p[3U]);
                        p[2U] = av_clip_uint8(p[2U] * 255 / p[3U]);
                    }
                    p += 4;
                }
            }
            src[0U] = tmpBuf;
        }

        [[maybe_unused]] const int scaleResult{
            sws_scale2(m_pSwsContext, src.data(), srcStride.data(), 0, subSize.cy, subData.data(), subStride.data()) };
        subSize = newSize;

        if (tmpBuf) {
            av_free(tmpBuf);
        }
    }
    else
    {
        subData[0U] = const_cast<BYTE *>(reinterpret_cast<const BYTE *>(rgbData));
        subStride[0U] = pitch;
    }

    ASSERT((subPosition.x + subSize.cx) <= videoRect.right);
    ASSERT((subPosition.y + subSize.cy) <= videoRect.bottom);

    if ((pixFmt == LAVPixFmt_YUY2) && (blend != nullptr) && (videoData[0U] != nullptr))
    {
        videoWidth = videoRect.right - videoRect.left;
        videoHeight = videoRect.bottom - videoRect.top;
        yStride = videoWidth;
        uvStride = videoWidth / 2;
        yPlane = reinterpret_cast<BYTE *>(av_mallocz(static_cast<std::size_t>(yStride * videoHeight) + AV_INPUT_BUFFER_PADDING_SIZE));
        uPlane = reinterpret_cast<BYTE *>(av_mallocz(static_cast<std::size_t>(uvStride * videoHeight) + AV_INPUT_BUFFER_PADDING_SIZE));
        vPlane = reinterpret_cast<BYTE *>(av_mallocz(static_cast<std::size_t>(uvStride * videoHeight) + AV_INPUT_BUFFER_PADDING_SIZE));
        if ((yPlane == nullptr) || (uPlane == nullptr) || (vPlane == nullptr))
        {
            av_freep(&yPlane);
            av_freep(&uPlane);
            av_freep(&vPlane);
            goto fail;
        }

        for (int row{ 0 }; row < videoHeight; ++row)
        {
            const BYTE *src{ videoData[0U] + (row * videoStride[0U]) };
            BYTE *dstY{ yPlane + (row * yStride) };
            BYTE *dstU{ uPlane + (row * uvStride) };
            BYTE *dstV{ vPlane + (row * uvStride) };
            for (int col{ 0 }; (col + 1) < videoWidth; col += 2)
            {
                dstY[col] = src[0U];
                dstU[col / 2] = src[1U];
                dstY[col + 1] = src[2U];
                dstV[col / 2] = src[3U];
                src += 4;
            }
        }

        planar[0U] = yPlane;
        planar[1U] = uPlane;
        planar[2U] = vPlane;
        planarStride[0U] = yStride;
        planarStride[1U] = uvStride;
        planarStride[2U] = uvStride;
        (this->*blend)(planar, planarStride, videoRect, subData.data(), subStride.data(), subPosition, subSize,
                       LAVPixFmt_YUV422, 8);

        for (int row{ 0 }; row < videoHeight; ++row)
        {
            BYTE *dst{ videoData[0U] + (row * videoStride[0U]) };
            const BYTE *srcY{ yPlane + (row * yStride) };
            const BYTE *srcU{ uPlane + (row * uvStride) };
            const BYTE *srcV{ vPlane + (row * uvStride) };
            for (int col{ 0 }; (col + 1) < videoWidth; col += 2)
            {
                dst[0U] = srcY[col];
                dst[1U] = srcU[col / 2];
                dst[2U] = srcY[col + 1];
                dst[3U] = srcV[col / 2];
                dst += 4;
            }
        }

        av_freep(&yPlane);
        av_freep(&uPlane);
        av_freep(&vPlane);
    }
    else if (blend)
    {
        (this->*blend)(videoData, videoStride, videoRect, subData.data(), subStride.data(), subPosition, subSize, pixFmt, bpp);
    }

    if (bNeedScaling)
    {
        for (int i{ 0 }; i < 4; ++i)
        {
            av_freep(&subData[i]);
        }
    }

    return S_OK;

fail:
    for (int i{ 0 }; i < 4; ++i)
    {
        av_freep(&subData[i]);
    }
    return E_OUTOFMEMORY;
}
