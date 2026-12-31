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

#include "LAVSubtitleProvider.h"

#include "LAVVideo.h"
#include "moreuuids.h"
#include "version.h"

#include <libavutil/colorspace.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>


#define FAST_DIV255(x) ((((x) + 128) * 257) >> 16)
#define SUBTITLE_PTS_TIMEOUT (static_cast<REFERENCE_TIME>(AV_NOPTS_VALUE) + 1)

#define OFFSET(x) offsetof(LAVSubtitleProviderContext, x)
// clang-format off
static const std::array<SubRenderOption, 9U> options{{ 
  { "name",           OFFSET(name),            SROPT_TYPE_STRING, SROPT_FLAG_READONLY },
  { "version",        OFFSET(version),         SROPT_TYPE_STRING, SROPT_FLAG_READONLY },
  { "yuvMatrix",      OFFSET(yuvMatrix),       SROPT_TYPE_STRING, SROPT_FLAG_READONLY },
  { "outputLevels",   OFFSET(outputLevels),    SROPT_TYPE_STRING, SROPT_FLAG_READONLY },
  { "colorPrimaries", OFFSET(primaries),       SROPT_TYPE_STRING, SROPT_FLAG_READONLY },
  { "isBitmap",       OFFSET(isBitmap),        SROPT_TYPE_BOOL,   SROPT_FLAG_READONLY },
  { "isMovable",      OFFSET(isMovable),       SROPT_TYPE_BOOL,   SROPT_FLAG_READONLY },
  { "combineBitmaps", OFFSET(combineBitmaps),  SROPT_TYPE_BOOL,   0                   },
  { nullptr }
}};
// clang-format on

#define COLOR_PRIM_NTSC _T("601_525")
#define COLOR_PRIM_PAL  _T("601_625")

CLAVSubtitleProvider::CLAVSubtitleProvider(CLAVVideo *pLAVVideo, ISubRenderConsumer *pConsumer)
  : CSubRenderOptionsImpl(::options.data(), &context)
  , CUnknown(L"CLAVSubtitleProvider", nullptr)
  , m_pLAVVideo{pLAVVideo}
{
  m_ControlThread = new CLAVSubtitleProviderControlThread();

  ASSERT(pConsumer);
  std::memset(&context, 0, sizeof(context));
  context.name = TEXT(LAV_VIDEO);
  context.version = TEXT(LAV_VERSION_STR);
  context.yuvMatrix = _T("None");
  context.outputLevels = _T("PC");
  context.primaries = COLOR_PRIM_NTSC;
  context.isBitmap = true;
  context.isMovable = true;
  AddRef();

  SetConsumer(pConsumer);
}

CLAVSubtitleProvider::~CLAVSubtitleProvider(void)
{
  Flush();
  CloseDecoder();
  DisconnectConsumer();
  SAFE_DELETE(m_ControlThread);
}

void CLAVSubtitleProvider::CloseDecoder()
{
  const CAutoLock lock{ this };
  m_pAVCodec = nullptr;
  if (m_pAVCtx) {
    if (m_pAVCtx->extradata) {
      av_freep(&m_pAVCtx->extradata);
    }
    avcodec_free_context(&m_pAVCtx);
  }
  if (m_pParser) {
    av_parser_close(m_pParser);
    m_pParser = nullptr;
  }

  av_packet_free(&m_pSubtitlePacket);
}

STDMETHODIMP CLAVSubtitleProvider::SetConsumer(ISubRenderConsumer *pConsumer)
{
  const CAutoLock lock{ this };
  if (m_pConsumer) {
    DisconnectConsumer();
  }

  CheckPointer(pConsumer, E_FAIL);

  m_pConsumer = pConsumer;
  m_pConsumer->AddRef();
  m_pConsumer->Connect(this);

  if (FAILED(m_pConsumer->QueryInterface(&m_pConsumer2))) {
    m_pConsumer2 = nullptr;
  }

  m_ControlThread->SetConsumer2(m_pConsumer2);

  return S_OK;
}

STDMETHODIMP CLAVSubtitleProvider::DisconnectConsumer(void)
{
  const CAutoLock lock{ this };
  CheckPointer(m_pConsumer, S_FALSE);
  m_ControlThread->SetConsumer2(nullptr);
  m_pConsumer->Disconnect();
  SafeRelease(&m_pConsumer);
  SafeRelease(&m_pConsumer2);

  return S_OK;
}

#define PTS2RT(pts) (10000i64 * pts / 90)

STDMETHODIMP CLAVSubtitleProvider::RequestFrame(REFERENCE_TIME start, REFERENCE_TIME stop, LPVOID frameContext)
{
  ASSERT(m_pConsumer);

  // Create a new frame
  CLAVSubtitleFrame * subtitleFrame{ new CLAVSubtitleFrame() };
  subtitleFrame->AddRef();

  if ((m_pAVCtx->width == 720) && (m_pAVCtx->height == 480)) {
    SIZE videoSize;
    m_pConsumer->GetSize("originalVideoSize", &videoSize);
    if (videoSize.cx == 720) {
      m_pAVCtx->height = videoSize.cy;
    }
  }

  // update primaries based on the video dimensions
  if (m_pAVCtx->height == 480) {
      this->context.primaries = COLOR_PRIM_NTSC;
  } else if (m_pAVCtx->height == 576) {
      this->context.primaries = COLOR_PRIM_PAL;
  }

  RECT outputRect;
  ::SetRect(&outputRect, 0, 0, m_pAVCtx->width, m_pAVCtx->height);
  subtitleFrame->SetOutputRect(outputRect);

  const REFERENCE_TIME mid{ start + ((stop-start) >> 1) };

  // Scope this so we limit the provider-lock to the part where its needed
  {
    const CAutoLock lock{ this };
    for (auto it{ m_SubFrames.begin() }; it != m_SubFrames.end(); ++it) {
      CLAVSubRect * pRect{ *it };
      if (((pRect->rtStart == AV_NOPTS_VALUE) || (pRect->rtStart <= mid))
        && ((pRect->rtStop == AV_NOPTS_VALUE) || (pRect->rtStop > mid))
        && (m_bComposit || pRect->forced)) {

        if (m_pHLI && (PTS2RT(m_pHLI->StartPTM) <= mid) && (PTS2RT(m_pHLI->EndPTM) >= mid)) {
          pRect = ProcessDVDHLI(pRect);
        }
        subtitleFrame->AddBitmap(pRect);
      }
    }

    m_rtLastFrame = start;
  }

  if (subtitleFrame->Empty()) {
    SafeRelease(&subtitleFrame);
  }

  // Deliver Frame
  m_pConsumer->DeliverFrame(start, stop, frameContext, subtitleFrame);
  SafeRelease(&subtitleFrame);

  TimeoutSubtitleRects(stop);

  return S_OK;
}

STDMETHODIMP CLAVSubtitleProvider::Disconnect(void)
{
  SafeRelease(&m_pConsumer);
  return S_OK;
}

STDMETHODIMP CLAVSubtitleProvider::InitDecoder(const CMediaType *pmt, AVCodecID codecId)
{
  const CAutoLock lock{ this };
  m_pAVCodec = avcodec_find_decoder(codecId);
  CheckPointer(m_pAVCodec, VFW_E_TYPE_NOT_ACCEPTED);

  m_pAVCtx = avcodec_alloc_context3(m_pAVCodec);
  CheckPointer(m_pAVCtx, E_POINTER);

  m_pParser = av_parser_init(codecId);

  std::size_t extralen{ 0U };
  getExtraData(reinterpret_cast<const BYTE *>(pmt->Format()), pmt->FormatType(), pmt->FormatLength(), nullptr, &extralen);

  if (extralen > 0) {
    // Just copy extradata
    BYTE * extra{ reinterpret_cast<std::uint8_t *>(av_mallocz(extralen + AV_INPUT_BUFFER_PADDING_SIZE)) };
    getExtraData(reinterpret_cast<const BYTE *>(pmt->Format()), pmt->FormatType(), pmt->FormatLength(), extra, nullptr);

    m_pAVCtx->extradata = extra;
    m_pAVCtx->extradata_size = static_cast<int>(extralen);
  }

  if (pmt->formattype == FORMAT_SubtitleInfo) {
    // Not much info in here
  } else {
    // Try video info
    BITMAPINFOHEADER *bmi{ nullptr };
    videoFormatTypeHandler(*pmt, &bmi, nullptr, nullptr, nullptr);
    m_pAVCtx->width = bmi->biWidth;
    m_pAVCtx->height = bmi->biHeight;
  }

  const int ret{ avcodec_open2(m_pAVCtx, m_pAVCodec, nullptr) };
  if (ret < 0) {
    DbgLog((LOG_TRACE, 10, L"CLAVSubtitleProvider::InitDecoder(): avocdec_open2 failed with %d", ret));
    CloseDecoder();
    return VFW_E_TYPE_NOT_ACCEPTED;
  }

  return S_OK;
}

STDMETHODIMP CLAVSubtitleProvider::Flush()
{
  const CAutoLock lock{ this };
  ClearSubtitleRects();
  SAFE_DELETE(m_pHLI);

  m_rtLastFrame = AV_NOPTS_VALUE;
  context.isMovable = true;
  m_pLAVVideo->SetInDVDMenu(false);

  av_packet_free(&m_pSubtitlePacket);

  return S_OK;
}

void CLAVSubtitleProvider::ClearSubtitleRects()
{
  const CAutoLock lock{ this };
  for (auto it{ m_SubFrames.begin() }; it != m_SubFrames.end(); ++it) {
    (*it)->Release();
  }
  m_SubFrames.clear();
}

void CLAVSubtitleProvider::TimeoutSubtitleRects(REFERENCE_TIME rt)
{
  const CAutoLock lock{ this };
  const REFERENCE_TIME timestamp{ rt - 10 * 10000000 }; // Timeout all subs 10 seconds in the past
  auto it{ m_SubFrames.begin() };
  while (it != m_SubFrames.end()) {
    if (((*it)->rtStop != AV_NOPTS_VALUE) && ((*it)->rtStop < timestamp)) {
      DbgLog((LOG_TRACE, 10, L"Timed out subtitle at %I64d", (*it)->rtStart));
      (*it)->Release();
      it = m_SubFrames.erase(it);
    } else {
      ++it;
    }
  }
}

STDMETHODIMP CLAVSubtitleProvider::Decode(BYTE *buf, int buflen, REFERENCE_TIME rtStartIn, [[maybe_unused]] REFERENCE_TIME rtStopIn)
{
  ASSERT(m_pAVCtx);

  if (m_pSubtitlePacket == nullptr) {
      m_pSubtitlePacket = av_packet_alloc();
  }

  AVSubtitle sub;
  std::memset(&sub, 0, sizeof(sub));

  if (!buflen || !buf) { return S_OK; }

  while (buflen > 0) {
    REFERENCE_TIME rtStart{ rtStartIn };
    int used_bytes{ 0 };
    int got_sub{ 0 };
    if (m_pParser) {
      std::uint8_t *pOut{ nullptr };
      int pOut_size{ 0 };
      used_bytes = av_parser_parse2(m_pParser, m_pAVCtx, &pOut, &pOut_size, buf, buflen, AV_NOPTS_VALUE, AV_NOPTS_VALUE, 0);
      if ((used_bytes == 0) && (pOut_size == 0)) {
        DbgLog((LOG_TRACE, 50, L"CLAVSubtitleProvider::Decode - could not process buffer"));
        break;
      }

      if (used_bytes > pOut_size) {
        if (rtStartIn != AV_NOPTS_VALUE) {
          m_rtStartCache = rtStartIn;
        }
      } else if (used_bytes == pOut_size) {
        m_rtStartCache = rtStartIn = AV_NOPTS_VALUE;
      } else if (pOut_size > used_bytes) {
        rtStart = m_rtStartCache;
        m_rtStartCache = rtStartIn;
        // The value was used once, don't use it for multiple frames, that ends up in weird timings
        rtStartIn = AV_NOPTS_VALUE;
      }

      if (pOut_size > 0) {
        m_pSubtitlePacket->data = pOut;
        m_pSubtitlePacket->size = pOut_size;
        m_pSubtitlePacket->pts = rtStart;
        m_pSubtitlePacket->duration = 0;

        const int ret{ avcodec_decode_subtitle2(m_pAVCtx, &sub, &got_sub, m_pSubtitlePacket) };
        if (ret < 0) {
          DbgLog((LOG_TRACE, 50, L"CLAVSubtitleProvider::Decode - decoding failed despite successful parsing"));
          got_sub = 0;
        }
      } else {
        got_sub = 0;
      }
    }

    if (used_bytes < 0) { return S_OK; }

    if (!m_pParser && (!got_sub && (used_bytes == 0))) {
      buflen = 0;
    } else {
      buf += used_bytes;
      buflen -= used_bytes;
    }

    if (got_sub) {
      ProcessSubtitleFrame(&sub, rtStart);
    }

    avsubtitle_free(&sub);
  }

  return S_OK;
}

void CLAVSubtitleProvider::ProcessSubtitleFrame(AVSubtitle *sub, REFERENCE_TIME rtStart)
{
  DbgLog((LOG_TRACE, 10, L"Decoded Sub: rtStart: %I64d, start_display_time: %d, end_display_time: %d, num_rects: %u, num_dvd_palette: %d", rtStart, sub->start_display_time, sub->end_display_time, sub->num_rects, sub->num_dvd_palette));
  if (sub->num_rects > 0) {
    if (m_pAVCtx->codec_id == AV_CODEC_ID_DVD_SUBTITLE) {
      const CAutoLock lock{ this };

      // DVD subs have the limitation that only one subtitle can be shown at a given time,
      // so we need to timeout unlimited subs when a new one appears, as well as limit the duration of timed subs
      // to prevent overlapping subtitles
      const REFERENCE_TIME rtSubTimeout{ (rtStart != AV_NOPTS_VALUE) ? rtStart - 1 : SUBTITLE_PTS_TIMEOUT };
      for (auto it{ m_SubFrames.begin() }; it != m_SubFrames.end(); ++it) {
        if (((*it)->rtStop == AV_NOPTS_VALUE) || (rtStart == AV_NOPTS_VALUE) || ((*it)->rtStop > rtStart)) {
          (*it)->rtStop = rtSubTimeout;
        }
      }

      // Override subtitle timestamps if we have a timeout, and are not in a menu
      if ((rtStart == AV_NOPTS_VALUE) && (sub->end_display_time > 0) && (!(sub->rects[0U]->flags & AV_SUBTITLE_FLAG_FORCED))) {
        DbgLog((LOG_TRACE, 10, L" -> Overriding subtitle timestamp to %I64d", m_rtLastFrame));
        rtStart = m_rtLastFrame;
      }
    }

    REFERENCE_TIME rtStop{ static_cast<REFERENCE_TIME>(AV_NOPTS_VALUE) };
    if (rtStart != AV_NOPTS_VALUE) {
      if (sub->end_display_time > 0) {
        rtStop = rtStart + (sub->end_display_time * 10000i64);
      }
      rtStart += sub->start_display_time * 10000i64;
    }

    for (unsigned i{ 0U }; i < sub->num_rects; ++i) {
      if ((sub->num_dvd_palette > 1) && (rtStart != AV_NOPTS_VALUE)) {
        REFERENCE_TIME rtStartRect{ rtStart - (sub->start_display_time * 10000i64) };
        REFERENCE_TIME rtStopRect{ rtStart };
        for (unsigned k{ 0U }; k < sub->num_dvd_palette; ++k) {
          // Start is the stop of the previous part
          rtStartRect = rtStopRect;

          // Stop is either the start of the next part, or the final stop
          if (k < (sub->num_dvd_palette-1)) {
            rtStopRect = rtStart + (sub->dvd_palette[k+1]->start_display_time * 10000i64);
          } else {
            rtStopRect = rtStop;
          }

          // Update palette with new alpha values
          for (unsigned j{ 0U }; j < 4; ++j) {
            sub->rects[i]->data[1U][(j << 2) + 3] = sub->dvd_palette[k]->alpha[j] * 17;
          }

          ProcessSubtitleRect(sub->rects[i], rtStartRect, rtStopRect);
        }
      } else {
        ProcessSubtitleRect(sub->rects[i], rtStart, rtStop);
      }
    }
  }
}

void CLAVSubtitleProvider::ProcessSubtitleRect(AVSubtitleRect *rect, REFERENCE_TIME rtStart, REFERENCE_TIME rtStop)
{
  DbgLog((LOG_TRACE, 10, L"Subtitle Rect, start: %I64d, stop: %I64d", rtStart, rtStop));
  // Skip zero-length subs
  if ((rtStart != AV_NOPTS_VALUE) && (rtStart == rtStop))
  {
    return;
  }

  if ((rect->w <= 0) || (rect->h <= 0) || (rect->w > 16384) || (rect->h > 16384)) {
    return;
  }

  const int hpad{ rect->x & 1 };
  const int vpad{ rect->y & 1 };

  int width{ rect->w + hpad };
  if (width & 1)
  {
    ++width;
  }

  int height{ rect->h + vpad };
  if (height & 1)
  {
    ++height;
  }

  const int rgbStride{ FFALIGN(width, 16) };
  if ((rgbStride <= 0) || (height <= 0) ||
      (static_cast<std::size_t>(rgbStride) > (SIZE_MAX / 4) / static_cast<std::size_t>(height))) {
    return;
  }
  const std::size_t bytes{ static_cast<std::size_t>(rgbStride) * static_cast<std::size_t>(height) * 4 };

  BYTE * rgbSub{ reinterpret_cast<BYTE *>(CoTaskMemAlloc(bytes)) };
  if (!rgbSub)
  {
    return;
  }
  BYTE * rgbSubStart{ rgbSub };
  const BYTE * palSub{ rect->data[0U] };
  const BYTE * palette{ rect->data[1U] };

  std::memset(rgbSub, 0, bytes);

  rgbSub += (rgbStride * vpad + hpad) * 4;

  for (int y{ 0 }; y < rect->h; ++y) {
    for (int x{ 0 }; x < rect->w; ++x) {
      // Read paletted value
      const int idx{ palSub[x] };

      // Skip invalid values
      if (idx >= rect->nb_colors) {
        continue;
      }

      // Read RGB values from palette
      const BYTE b{ palette[(idx << 2) + 0] };
      const BYTE g{ palette[(idx << 2) + 1] };
      const BYTE r{ palette[(idx << 2) + 2] };
      const BYTE a{ palette[(idx << 2) + 3] };
      // Store as RGBA pixel, pre-multiplied
      rgbSub[(x << 2) + 0] = FAST_DIV255(b * a);
      rgbSub[(x << 2) + 1] = FAST_DIV255(g * a);
      rgbSub[(x << 2) + 2] = FAST_DIV255(r * a);
      rgbSub[(x << 2) + 3] = a;
    }
    palSub += rect->linesize[0U];
    rgbSub += rgbStride * 4;
  }

  // Store the rect
  const POINT position{ rect->x - hpad, rect->y - vpad };
  const SIZE size{ width, height };
  CLAVSubRect * lavRect{ new CLAVSubRect() };
  if (!lavRect)
  {
    return;
  }
  lavRect->id       = m_SubPicId++;
  lavRect->pitch    = rgbStride;
  lavRect->pixels   = rgbSubStart;
  lavRect->position = position;
  lavRect->size     = size;
  lavRect->rtStart  = rtStart;
  lavRect->rtStop   = rtStop;
  lavRect->forced   = rect->flags & AV_SUBTITLE_FLAG_FORCED;

  if (m_pAVCtx->codec_id == AV_CODEC_ID_DVD_SUBTITLE) {
    lavRect->pixelsPal = CoTaskMemAlloc(lavRect->pitch * lavRect->size.cy);
    if (!lavRect->pixelsPal)
    {
      return;
    }

    int paletteTransparent{ 0 };
    for (int i{ 0 }; i < rect->nb_colors; ++i) {
      if (palette[(i << 2) + 3] == 0) {
        paletteTransparent = i;
        break;
      }
    }
    std::memset(lavRect->pixelsPal, paletteTransparent, lavRect->pitch * lavRect->size.cy);
    BYTE * palPixels{ reinterpret_cast<BYTE *>(lavRect->pixelsPal) };
    palSub = rect->data[0U];

    palPixels += lavRect->pitch * vpad + hpad;
    for (int y{ 0 }; y < rect->h; ++y) {
      std::memcpy(palPixels, palSub, rect->w);
      palPixels += lavRect->pitch;
      palSub += rect->linesize[0U];
    }
  }

  // Ensure the width/height in avctx are valid
  m_pAVCtx->width  = FFMAX(m_pAVCtx->width,  position.x + size.cx);
  m_pAVCtx->height = FFMAX(m_pAVCtx->height, position.y + size.cy);

  // HACK: Since we're only dealing with DVDs so far, do some trickery here
  if ((m_pAVCtx->height > 480) && (m_pAVCtx->height < 576)) {
    m_pAVCtx->height = 576;
  }

  AddSubtitleRect(lavRect);
}

void CLAVSubtitleProvider::AddSubtitleRect(CLAVSubRect *rect)
{
  const CAutoLock lock{ this };
  rect->AddRef();
  m_SubFrames.push_back(rect);
}

struct DVDSubContext
{
  AVClass *avclass;
  std::array<std::uint32_t, 16U> palette{};
  char *palette_str{ nullptr };
  char *ifo_str{ nullptr };
  int has_palette{ 0 };
  std::array<std::uint8_t, 4U> colormap{};
  std::array<std::uint8_t, 256U> alpha{};
  std::uint8_t  buf[0x10000];
  int buf_size{ 0 };
  int forced_subs_only{ 0 };
};

#define MAX_NEG_CROP 1024
extern "C" __declspec(dllimport) std::uint8_t ff_crop_tab[256 + 2 * MAX_NEG_CROP];

STDMETHODIMP CLAVSubtitleProvider::SetDVDPalette(AM_PROPERTY_SPPAL *pPal)
{
  DbgLog((LOG_TRACE, 10, L"CLAVSubtitleProvider(): Setting new DVD Palette"));
  const CAutoLock lock{ this };
  if (!m_pAVCtx || (m_pAVCtx->codec_id != AV_CODEC_ID_DVD_SUBTITLE) || !pPal) { return E_FAIL; }

  DVDSubContext * ctx{ reinterpret_cast<DVDSubContext *>(m_pAVCtx->priv_data) };
  ctx->has_palette = 1;

  std::uint8_t r,g,b;
  int i, y, cb, cr;
  int r_add, g_add, b_add;
  std::uint8_t * cm{ ff_crop_tab + MAX_NEG_CROP };
  for (i = 0; i < 16; ++i) {
    y  = pPal->sppal[i].Y;
    cb = pPal->sppal[i].V;
    cr = pPal->sppal[i].U;
    YUV_TO_RGB1_CCIR(cb, cr);
    YUV_TO_RGB2_CCIR(r, g, b, y);
    ctx->palette[i] = (0xFF << 24) | (r << 16) | (g << 8) | b;
  }

  return S_OK;
}

STDMETHODIMP CLAVSubtitleProvider::SetDVDHLI(struct _AM_PROPERTY_SPHLI *pHLI)
{
  bool redraw{ false };

  // Scoped lock so the lock is lifted when the redraw is issued
  // Otherwise we can deadlock in the decoder - this one holding the provider lock, the decoder holding the decoder lock...
  {
    const CAutoLock lock{ this };
    if (pHLI) {
  #define DHLI(var) (pHLI->var != m_pHLI->var)
      if (!m_pHLI || DHLI(StartX) || DHLI(StopX) || DHLI(StartY) || DHLI(StopY) || (std::memcmp(&pHLI->ColCon, &m_pHLI->ColCon, sizeof(pHLI->ColCon)) != 0)) {
        DbgLog((LOG_TRACE, 10, L"CLAVSubtitleProvider(): DVD HLI event. HLISS: %u, x: %u->%u, y: %u->%u, StartPTM: %u, EndPTM: %u", pHLI->HLISS, pHLI->StartX, pHLI->StopX, pHLI->StartY, pHLI->StopY, pHLI->StartPTM, pHLI->EndPTM));
        SAFE_DELETE(m_pHLI);
        m_pHLI = new AM_PROPERTY_SPHLI(*pHLI);
        redraw = true;
      }
      context.isMovable = false;
      m_pLAVVideo->SetInDVDMenu(true);
    } else {
      SAFE_DELETE(m_pHLI);
    }
  }

  if (redraw) {
    const HRESULT hrFlush{ ControlCmd(CNTRL_FLUSH) };
    if (FAILED(hrFlush))
    {
      return hrFlush;
    }
  }

  return S_OK;
}

CLAVSubRect* CLAVSubtitleProvider::ProcessDVDHLI(CLAVSubRect *rect)
{
  DVDSubContext * ctx{ reinterpret_cast<DVDSubContext *>(m_pAVCtx->priv_data) };
  if (!m_pHLI || (!rect->pixelsPal) || (!ctx->has_palette)) { return rect; }

  LPVOID newPixels{ CoTaskMemAlloc(rect->pitch * rect->size.cy * 4) };
  if (!newPixels) { return rect; }

  // copy pixels before modification
  std::memcpy(newPixels, rect->pixels, rect->pitch * rect->size.cy * 4);

  std::uint8_t * originalPalPixels{ reinterpret_cast<std::uint8_t *>(rect->pixelsPal) };

  // create new object
  rect = new CLAVSubRect(*rect);
  rect->ResetRefCount();
  rect->pixels = newPixels;
  rect->pixelsPal = nullptr;

  // Need to assign a new Id since we're modifying it here..
  rect->id = m_SubPicId++;

  std::uint8_t * palette{ reinterpret_cast<std::uint8_t *>(ctx->palette.data()) };
  for (int y{ 0 }; y < rect->size.cy; ++y) {
    if ((y+rect->position.y < m_pHLI->StartY) || (y+rect->position.y > m_pHLI->StopY)) {
      continue;
    }
    std::uint8_t * pixelsPal{ originalPalPixels + rect->pitch * y };
    std::uint8_t * pixels{ (reinterpret_cast<std::uint8_t *>(rect->pixels)) + rect->pitch * y * 4 };
    for (int x{ 0 }; x < rect->size.cx; ++x) {
      if ((x+rect->position.x < m_pHLI->StartX) || (x+rect->position.x > m_pHLI->StopX)) {
        continue;
      }
      std::uint8_t idx{ pixelsPal[x] };
      std::uint8_t alpha{ 0U };
      switch (idx) {
      case 0:
        idx = m_pHLI->ColCon.backcol;
        alpha = m_pHLI->ColCon.backcon;
        break;
      case 1:
        idx = m_pHLI->ColCon.patcol;
        alpha = m_pHLI->ColCon.patcon;
        break;
      case 2:
        idx = m_pHLI->ColCon.emph1col;
        alpha = m_pHLI->ColCon.emph1con;
        break;
      case 3:
        idx = m_pHLI->ColCon.emph2col;
        alpha = m_pHLI->ColCon.emph2con;
        break;
      }
      // Read RGB values from palette
      const BYTE b{ palette[(idx << 2) + 0] };
      const BYTE g{ palette[(idx << 2) + 1] };
      const BYTE r{ palette[(idx << 2) + 2] };
      const BYTE a{ static_cast<BYTE>(alpha << 4) };
      // Store as RGBA pixel, pre-multiplied
      pixels[(x << 2) + 0] = FAST_DIV255(b * a);
      pixels[(x << 2) + 1] = FAST_DIV255(g * a);
      pixels[(x << 2) + 2] = FAST_DIV255(r * a);
      pixels[(x << 2) + 3] = a;
    }
  }
  return rect;
}

STDMETHODIMP CLAVSubtitleProvider::SetDVDComposit(BOOL bComposit)
{
  const CAutoLock lock{ this };
  m_bComposit = bComposit;
  return S_OK;
}

CLAVSubtitleProviderControlThread::CLAVSubtitleProviderControlThread()
  : CAMThread{}
{
  Create();
}

CLAVSubtitleProviderControlThread::~CLAVSubtitleProviderControlThread()
{
  CallWorker(CLAVSubtitleProvider::CNTRL_EXIT);
  Close();
}

void CLAVSubtitleProviderControlThread::SetConsumer2(ISubRenderConsumer2 * pConsumer2)
{
  const CAutoLock lock{ this };
  m_pConsumer2 = pConsumer2;
}

DWORD CLAVSubtitleProviderControlThread::ThreadProc()
{
  SetThreadName(static_cast<DWORD>(-1), "LAV Subtitle Control Thread");
  DWORD cmd{ 0U };
  while (1) {
    cmd = GetRequest();
    switch (cmd) {
    case CLAVSubtitleProvider::CNTRL_EXIT:
      Reply(S_OK);
      return 0;
    case CLAVSubtitleProvider::CNTRL_FLUSH:
      Reply(S_OK);
      {
        const CAutoLock lock{ this };
        if (m_pConsumer2) {
          m_pConsumer2->Clear();
        }
      }
      break;
    }
  }
  return 1;
}
