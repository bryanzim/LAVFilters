#include "harness.h"

#include "FakeStream.h"
#include "prefix.h"

#include "BaseDemuxer.h"
#include "CSSauth.h"
#include "CSSscramble.h"
#include "CueSheet.h"
#include "DeCSSInputPin.h"
#include "DSMResourceBag.h"
#include "FloatingAverage.h"
#include "ILAVDecoder.h"
#include "LAVFUtils.h"
#include "LAVSplitterSettingsInternal.h"
#include "Media.h"
#include "MediaSampleSideData.h"
#include "Packet.h"
#include "PacketQueue.h"
#include "SynchronizedQueue.h"
#include "growarray.h"
#include "gpu_memcpy_sse4.h"
#include "moreuuids.h"
#include "rand_sse.h"

#ifdef _WIN32
#include <ks.h>
#include <ksmedia.h>
#endif

#include <algorithm>
#include <cmath>
#include <list>
#include <string>
#include <vector>

extern void lavf_get_iformat_infos(const AVInputFormat *pFormat, const char **pszName, const char **pszDescription);

namespace
{
class TestDeCSSPinHelper : public CDeCSSPinHelper
{
  public:
    STDMETHODIMP QueryInterface([[maybe_unused]] REFIID riid, void **ppv) override
    {
        if (ppv == nullptr)
        {
            return E_POINTER;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }

    STDMETHODIMP_(ULONG) AddRef() override
    {
        return 1U;
    }

    STDMETHODIMP_(ULONG) Release() override
    {
        return 1U;
    }
};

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

class TestResourceBag : public CDSMResourceBag
{
  public:
    STDMETHODIMP QueryInterface(REFIID riid, void **ppv) override
    {
        if (ppv == nullptr)
        {
            return E_POINTER;
        }
        *ppv = nullptr;
        if ((riid == IID_IUnknown) || (riid == __uuidof(IDSMResourceBag)))
        {
            *ppv = static_cast<IDSMResourceBag *>(this);
            AddRef();
            return S_OK;
        }
        return E_NOINTERFACE;
    }

    STDMETHODIMP_(ULONG) AddRef() override
    {
        return 1U;
    }

    STDMETHODIMP_(ULONG) Release() override
    {
        return 1U;
    }
};
}

LAV_TEST(packet, queue_and_helpers)
{
    Packet pkt;
    const BYTE data[]{ 1, 2, 3, 4, 5 };
    CHECK_EQ(pkt.SetData(data, 5), 0);
    CHECK_EQ(pkt.GetDataSize(), 5);
    CHECK_EQ(pkt.AppendData(data, 2), 0);
    CHECK_EQ(pkt.GetDataSize(), 7);
    CHECK_EQ(pkt.RemoveHead(2), 0);
    CHECK_EQ(pkt.GetDataSize(), 5);
    CHECK_EQ(pkt.SetDataSize(3), 0);
    CHECK_EQ(pkt.GetDataSize(), 3);
    CHECK_EQ(pkt.GetData()[0U], 3);
    CHECK(pkt.SetDataSize(-1) < 0);
    CHECK(pkt.SetData(nullptr, 1) < 0);

    Packet src;
    src.SetData(data, 3);
    src.StreamId = 7;
    src.bSyncPoint = TRUE;
    src.dwFlags = LAV_PACKET_PARSED;
    Packet dst;
    CHECK(dst.CopyProperties(&src));
    CHECK_EQ(dst.StreamId, 7U);
    CHECK(dst.bSyncPoint);

    AVPacket *avpkt{ av_packet_alloc() };
    av_new_packet(avpkt, 4);
    avpkt->data[0U] = 9;
    std::uint8_t *sd{ av_packet_new_side_data(avpkt, AV_PKT_DATA_PALETTE, 4) };
    CHECK(sd != nullptr);
    Packet sided;
    CHECK_EQ(sided.SetPacket(avpkt), 0);
    CHECK(sided.GetNumSideData() >= 1);
    av_packet_free(&avpkt);

    Packet *a{ new Packet() };
    Packet *b{ new Packet() };
    a->SetData(data, 2);
    b->SetData(data, 3);
    CPacketQueue queue;
    queue.Queue(a);
    queue.Queue(nullptr);
    queue.Queue(b);
    CHECK_EQ(queue.Size(), 3U);
    CHECK_EQ(queue.DataSize(), 5U);
    Packet *got{ queue.Get() };
    CHECK(got == a);
    delete got;
    queue.Clear();
    CHECK(queue.IsEmpty());

    MediaSideDataFFMpeg ff{};
    AVPacketSideData entry{};
    BYTE blob[4U]{ 1, 2, 3, 4 };
    entry.type = AV_PKT_DATA_PALETTE;
    entry.data = blob;
    entry.size = 4;
    ff.side_data = &entry;
    ff.side_data_elems = 1;
    const MediaSideDataFFMpeg *ptr{ &ff };
    AVPacket *dstpkt{ av_packet_alloc() };
    CopyMediaSideDataFF(dstpkt, &ptr);
    CHECK(ptr == nullptr);
    CHECK(dstpkt->side_data_elems >= 1);
    CopyMediaSideDataFF(nullptr, &ptr);
    av_packet_free(&dstpkt);

    HRESULT hr{ S_OK };
    StubAllocator alloc{ &hr };
    BYTE sample_buf[16U]{};
    TestMediaSampleSideData *sample{ new TestMediaSampleSideData(&alloc, &hr, sample_buf, 16) };
    sample->AddRef();
    const BYTE payload[]{ 7, 8, 9 };
    CHECK_EQ(sample->SetSideData(IID_MediaSideDataFFMpeg, payload, 3), S_OK);
    const BYTE *got_sd{ nullptr };
    std::size_t got_size{ 0U };
    CHECK_EQ(sample->GetSideData(IID_MediaSideDataFFMpeg, &got_sd, &got_size), S_OK);
    CHECK_EQ(got_size, 3U);
    CHECK_EQ(got_sd[0U], 7);
    const BYTE payload2[]{ 1, 2 };
    CHECK_EQ(sample->SetSideData(IID_MediaSideDataFFMpeg, payload2, 2), S_OK);
    const BYTE payload3[]{ 4, 5, 6, 7, 8, 9 };
    CHECK_EQ(sample->SetSideData(IID_MediaSideDataFFMpeg, payload3, 6), S_OK);
    CHECK_EQ(sample->GetSideData(IID_MediaSideDataFFMpeg, &got_sd, &got_size), S_OK);
    CHECK_EQ(got_size, 6U);
    CHECK_EQ(got_sd[5U], 9);
    CHECK(FAILED(sample->SetSideData(IID_MediaSideDataFFMpeg, nullptr, 3)));
    CHECK(FAILED(sample->GetSideData(IID_MediaSideDataFFMpeg, nullptr, &got_size)));
    CHECK(FAILED(sample->GetSideData(GUID_NULL, &got_sd, &got_size)));
    IMediaSideData *qi{ nullptr };
    CHECK_EQ(sample->QueryInterface(__uuidof(IMediaSideData), reinterpret_cast<void **>(&qi)), S_OK);
    if (qi)
    {
        qi->Release();
    }
    sample->Release();

    TestResourceBag bag;
    BYTE resdata[]{ 1, 2, 3 };
    CHECK_EQ(bag.ResAppend(L"a", L"d", L"m", resdata, 3, 1), S_OK);
    CHECK_EQ(bag.ResGetCount(), 1U);
    BSTR name{ nullptr };
    BSTR desc{ nullptr };
    BSTR mime{ nullptr };
    BYTE *out{ nullptr };
    DWORD len{ 0U };
    DWORD_PTR tag{ 0U };
    CHECK_EQ(bag.ResGet(0, &name, &desc, &mime, &out, &len, &tag), S_OK);
    CHECK_EQ(len, 3U);
    SysFreeString(name);
    SysFreeString(desc);
    SysFreeString(mime);
    CoTaskMemFree(out);
    CHECK_EQ(bag.ResSet(0, L"b", L"d", L"m", resdata, 3, 2), S_OK);
    CHECK_EQ(bag.ResRemoveAt(0), S_OK);
    CHECK_EQ(bag.ResGet(0, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr), E_INVALIDARG);
    CHECK_EQ(bag.ResSet(0, L"x", L"d", L"m", resdata, 3, 1), E_INVALIDARG);
    CHECK_EQ(bag.ResRemoveAt(0), E_INVALIDARG);
    bag.ResAppend(L"a", L"d", L"m", resdata, 3, 9);
    BYTE *badOut{ nullptr };
    CHECK_EQ(bag.ResGet(0, nullptr, nullptr, nullptr, &badOut, nullptr, nullptr), E_INVALIDARG);
    bag.ResAppend(L"c", L"d", L"m", resdata, 3, 8);
    bag.ResRemoveAll(9);
    CHECK_EQ(bag.ResGetCount(), 1U);
    bag.ResRemoveAll();
}

LAV_TEST(pixfmt, mapping_and_frames)
{
    const LAVPixFmtDesc yuv{ getPixelFormatDesc(LAVPixFmt_YUV420) };
    CHECK_EQ(yuv.planes, 3);
    CHECK_EQ(getFFPixelFormatFromLAV(LAVPixFmt_YUV420, 8), AV_PIX_FMT_YUV420P);
    CHECK_EQ(getFFPixelFormatFromLAV(LAVPixFmt_YUV420bX, 9), AV_PIX_FMT_YUV420P9LE);
    CHECK_EQ(getFFPixelFormatFromLAV(LAVPixFmt_YUV420bX, 10), AV_PIX_FMT_YUV420P10LE);
    CHECK_EQ(getFFPixelFormatFromLAV(LAVPixFmt_YUV422bX, 9), AV_PIX_FMT_YUV422P9LE);
    CHECK_EQ(getFFPixelFormatFromLAV(LAVPixFmt_YUV422bX, 12), AV_PIX_FMT_YUV422P12LE);
    CHECK_EQ(getFFPixelFormatFromLAV(LAVPixFmt_YUV444bX, 9), AV_PIX_FMT_YUV444P9LE);
    CHECK_EQ(getFFPixelFormatFromLAV(LAVPixFmt_YUV444bX, 14), AV_PIX_FMT_YUV444P14LE);
    CHECK_EQ(getFFPixelFormatFromLAV(LAVPixFmt_YUV420bX, 16), AV_PIX_FMT_YUV420P16LE);
    CHECK_EQ(getFFPixelFormatFromLAV(LAVPixFmt_P016, 10), AV_PIX_FMT_P010LE);
    CHECK_EQ(getFFPixelFormatFromLAV(LAVPixFmt_P016, 12), AV_PIX_FMT_P016LE);
    CHECK_EQ(getFFPixelFormatFromLAV(LAVPixFmt_P016, 16), AV_PIX_FMT_P016LE);
    CHECK_EQ(getFFPixelFormatFromLAV(LAVPixFmt_Y216, 10), AV_PIX_FMT_Y210);
    CHECK_EQ(getFFPixelFormatFromLAV(LAVPixFmt_Y216, 16), AV_PIX_FMT_Y216);
    CHECK_EQ(getFFPixelFormatFromLAV(LAVPixFmt_YUV420bX, 12), AV_PIX_FMT_YUV420P12LE);
    CHECK_EQ(getFFPixelFormatFromLAV(LAVPixFmt_YUV420bX, 14), AV_PIX_FMT_YUV420P14LE);
    CHECK_EQ(getFFPixelFormatFromLAV(LAVPixFmt_YUV422bX, 10), AV_PIX_FMT_YUV422P10LE);
    CHECK_EQ(getFFPixelFormatFromLAV(LAVPixFmt_YUV422bX, 14), AV_PIX_FMT_YUV422P14LE);
    CHECK_EQ(getFFPixelFormatFromLAV(LAVPixFmt_YUV422bX, 16), AV_PIX_FMT_YUV422P16LE);
    CHECK_EQ(getFFPixelFormatFromLAV(LAVPixFmt_YUV444bX, 10), AV_PIX_FMT_YUV444P10LE);
    CHECK_EQ(getFFPixelFormatFromLAV(LAVPixFmt_YUV444bX, 12), AV_PIX_FMT_YUV444P12LE);
    CHECK_EQ(getFFPixelFormatFromLAV(LAVPixFmt_YUV444bX, 16), AV_PIX_FMT_YUV444P16LE);
    CHECK_EQ(getFFPixelFormatFromLAV(LAVPixFmt_Y216, 12), AV_PIX_FMT_Y216);
    CHECK_EQ(getFFPixelFormatFromLAV(LAVPixFmt_P016, 8), AV_PIX_FMT_P010LE);

    const AVPixelFormatMapping nv12{ getFFToLAVPixFmtMapping(AV_PIX_FMT_NV12) };
    CHECK_EQ(nv12.lavpixfmt, LAVPixFmt_NV12);
    const AVPixelFormatMapping nv21{ getFFToLAVPixFmtMapping(AV_PIX_FMT_NV21) };
    CHECK_EQ(nv21.lavpixfmt, LAVPixFmt_NV12);
    CHECK(nv21.conversion);
    const AVPixelFormatMapping jpeg{ getFFToLAVPixFmtMapping(AV_PIX_FMT_YUVJ420P) };
    CHECK_EQ(jpeg.lavpixfmt, LAVPixFmt_YUV420);
    const AVPixelFormatMapping hw{ getFFToLAVPixFmtMapping(AV_PIX_FMT_DXVA2_VLD) };
    CHECK_EQ(hw.lavpixfmt, LAVPixFmt_DXVA2);
    const AVPixelFormatMapping unknown{ getFFToLAVPixFmtMapping(AV_PIX_FMT_NONE) };
    CHECK_EQ(unknown.lavpixfmt, LAVPixFmt_YUV420);
    const AVPixelFormatMapping gray{ getFFToLAVPixFmtMapping(AV_PIX_FMT_GRAY8) };
    CHECK_EQ(gray.lavpixfmt, LAVPixFmt_YUV420);
    CHECK(gray.conversion);
    const AVPixelFormatMapping rgb{ getFFToLAVPixFmtMapping(AV_PIX_FMT_RGB24) };
    CHECK_EQ(rgb.lavpixfmt, LAVPixFmt_RGB32);
    CHECK(rgb.conversion);
    const AVPixelFormatMapping pal{ getFFToLAVPixFmtMapping(AV_PIX_FMT_PAL8) };
    CHECK_EQ(pal.lavpixfmt, LAVPixFmt_RGB32);
    CHECK(pal.conversion);
    const AVPixelFormatMapping yuv411{ getFFToLAVPixFmtMapping(AV_PIX_FMT_YUV411P) };
    CHECK_EQ(yuv411.lavpixfmt, LAVPixFmt_YUV422);
    CHECK(yuv411.conversion);
    const AVPixelFormatMapping p012{ getFFToLAVPixFmtMapping(AV_PIX_FMT_P012LE) };
    CHECK_EQ(p012.lavpixfmt, LAVPixFmt_P016);
    CHECK_EQ(p012.bpp, 12);
    CHECK(!p012.conversion);
    const AVPixelFormatMapping xv30{ getFFToLAVPixFmtMapping(AV_PIX_FMT_XV30LE) };
    CHECK_EQ(xv30.lavpixfmt, LAVPixFmt_Y410);
    CHECK_EQ(xv30.bpp, 10);
    const AVPixelFormatMapping xv48{ getFFToLAVPixFmtMapping(AV_PIX_FMT_XV48LE) };
    CHECK_EQ(xv48.lavpixfmt, LAVPixFmt_Y416);
    CHECK_EQ(xv48.bpp, 10);
    const AVPixelFormatMapping rgb48{ getFFToLAVPixFmtMapping(AV_PIX_FMT_RGB48LE) };
    CHECK_EQ(rgb48.lavpixfmt, LAVPixFmt_RGB48);
    CHECK(!rgb48.conversion);
    const AVPixelFormatMapping vuyx{ getFFToLAVPixFmtMapping(AV_PIX_FMT_VUYX) };
    CHECK_EQ(vuyx.lavpixfmt, LAVPixFmt_AYUV);
    CHECK(!vuyx.conversion);
    const AVPixelFormatMapping vuya{ getFFToLAVPixFmtMapping(AV_PIX_FMT_VUYA) };
    CHECK_EQ(vuya.lavpixfmt, LAVPixFmt_AYUV);
    CHECK(!vuya.conversion);
    const AVPixelFormatMapping bgr0{ getFFToLAVPixFmtMapping(AV_PIX_FMT_BGR0) };
    CHECK_EQ(bgr0.lavpixfmt, LAVPixFmt_RGB32);
    CHECK(!bgr0.conversion);
    const AVPixelFormatMapping jpeg422{ getFFToLAVPixFmtMapping(AV_PIX_FMT_YUVJ422P) };
    CHECK_EQ(jpeg422.lavpixfmt, LAVPixFmt_YUV422);
    CHECK(!jpeg422.conversion);
    const AVPixelFormatMapping jpeg444{ getFFToLAVPixFmtMapping(AV_PIX_FMT_YUVJ444P) };
    CHECK_EQ(jpeg444.lavpixfmt, LAVPixFmt_YUV444);
    CHECK(!jpeg444.conversion);
    const AVPixelFormatMapping rgb48be{ getFFToLAVPixFmtMapping(AV_PIX_FMT_RGB48BE) };
    CHECK_EQ(rgb48be.lavpixfmt, LAVPixFmt_RGB48);
    CHECK(rgb48be.conversion);
    const AVPixelFormatMapping nv24{ getFFToLAVPixFmtMapping(AV_PIX_FMT_NV24) };
    CHECK_EQ(nv24.lavpixfmt, LAVPixFmt_YUV444);
    CHECK(nv24.conversion);
    const AVPixelFormatMapping yuyv{ getFFToLAVPixFmtMapping(AV_PIX_FMT_YUYV422) };
    CHECK_EQ(yuyv.lavpixfmt, LAVPixFmt_YUY2);
    CHECK(!yuyv.conversion);
    const AVPixelFormatMapping bgr24{ getFFToLAVPixFmtMapping(AV_PIX_FMT_BGR24) };
    CHECK_EQ(bgr24.lavpixfmt, LAVPixFmt_RGB24);
    CHECK(!bgr24.conversion);
    const AVPixelFormatMapping bgra{ getFFToLAVPixFmtMapping(AV_PIX_FMT_BGRA) };
    CHECK_EQ(bgra.lavpixfmt, LAVPixFmt_ARGB32);
    CHECK(!bgra.conversion);
    const AVPixelFormatMapping p010be{ getFFToLAVPixFmtMapping(AV_PIX_FMT_P010BE) };
    CHECK_EQ(p010be.lavpixfmt, LAVPixFmt_P016);
    CHECK_EQ(p010be.bpp, 10);
    CHECK(p010be.conversion);
    const AVPixelFormatMapping y210le{ getFFToLAVPixFmtMapping(AV_PIX_FMT_Y210LE) };
    CHECK_EQ(y210le.lavpixfmt, LAVPixFmt_Y216);
    CHECK_EQ(y210le.bpp, 10);
    CHECK(!y210le.conversion);
    const AVPixelFormatMapping gray10{ getFFToLAVPixFmtMapping(AV_PIX_FMT_GRAY10LE) };
    CHECK_EQ(gray10.lavpixfmt, LAVPixFmt_YUV420bX);
    CHECK_EQ(gray10.bpp, 10);
    CHECK(gray10.conversion);
    const AVPixelFormatMapping gray16{ getFFToLAVPixFmtMapping(AV_PIX_FMT_GRAY16LE) };
    CHECK_EQ(gray16.lavpixfmt, LAVPixFmt_YUV420bX);
    CHECK_EQ(gray16.bpp, 16);
    CHECK(gray16.conversion);
    const AVPixelFormatMapping yuv410{ getFFToLAVPixFmtMapping(AV_PIX_FMT_YUV410P) };
    CHECK_EQ(yuv410.lavpixfmt, LAVPixFmt_YUV420);
    CHECK(yuv410.conversion);
    const AVPixelFormatMapping yuv440{ getFFToLAVPixFmtMapping(AV_PIX_FMT_YUV440P) };
    CHECK_EQ(yuv440.lavpixfmt, LAVPixFmt_YUV444);
    CHECK(yuv440.conversion);
    const AVPixelFormatMapping nv16{ getFFToLAVPixFmtMapping(AV_PIX_FMT_NV16) };
    CHECK_EQ(nv16.lavpixfmt, LAVPixFmt_YUV422);
    CHECK(nv16.conversion);
    const AVPixelFormatMapping rgb0{ getFFToLAVPixFmtMapping(AV_PIX_FMT_RGB0) };
    CHECK_EQ(rgb0.lavpixfmt, LAVPixFmt_RGB32);
    CHECK(rgb0.conversion);
    const AVPixelFormatMapping uyvy{ getFFToLAVPixFmtMapping(AV_PIX_FMT_UYVY422) };
    CHECK_EQ(uyvy.lavpixfmt, LAVPixFmt_YUV422);
    CHECK(uyvy.conversion);
    const AVPixelFormatMapping bayerLe{ getFFToLAVPixFmtMapping(AV_PIX_FMT_BAYER_RGGB16LE) };
    CHECK_EQ(bayerLe.lavpixfmt, LAVPixFmt_RGB48);
    CHECK(bayerLe.conversion);
    const AVPixelFormatMapping bayerBe{ getFFToLAVPixFmtMapping(AV_PIX_FMT_BAYER_RGGB16BE) };
    CHECK_EQ(bayerBe.lavpixfmt, LAVPixFmt_RGB48);
    CHECK(bayerBe.conversion);
    const AVPixelFormatMapping yuva422{ getFFToLAVPixFmtMapping(AV_PIX_FMT_YUVA422P10LE) };
    CHECK_EQ(yuva422.lavpixfmt, LAVPixFmt_YUV422bX);
    CHECK_EQ(yuva422.bpp, 10);
    CHECK(!yuva422.conversion);
    const AVPixelFormatMapping yuva444{ getFFToLAVPixFmtMapping(AV_PIX_FMT_YUVA444P10LE) };
    CHECK_EQ(yuva444.lavpixfmt, LAVPixFmt_YUV444bX);
    CHECK_EQ(yuva444.bpp, 10);
    CHECK(!yuva444.conversion);
    const AVPixelFormatMapping gbrp{ getFFToLAVPixFmtMapping(AV_PIX_FMT_GBRP) };
    CHECK_EQ(gbrp.lavpixfmt, LAVPixFmt_RGB32);
    CHECK(gbrp.conversion);
    const AVPixelFormatMapping xyz12{ getFFToLAVPixFmtMapping(AV_PIX_FMT_XYZ12LE) };
    CHECK_EQ(xyz12.lavpixfmt, LAVPixFmt_YUV444bX);
    CHECK_EQ(xyz12.bpp, 12);
    CHECK(xyz12.conversion);
    const AVPixelFormatMapping jpeg411{ getFFToLAVPixFmtMapping(AV_PIX_FMT_YUVJ411P) };
    CHECK_EQ(jpeg411.lavpixfmt, LAVPixFmt_YUV422);
    CHECK(jpeg411.conversion);
    const AVPixelFormatMapping jpeg440{ getFFToLAVPixFmtMapping(AV_PIX_FMT_YUVJ440P) };
    CHECK_EQ(jpeg440.lavpixfmt, LAVPixFmt_YUV444);
    CHECK(jpeg440.conversion);
    const AVPixelFormatMapping yuva422p{ getFFToLAVPixFmtMapping(AV_PIX_FMT_YUVA422P) };
    CHECK_EQ(yuva422p.lavpixfmt, LAVPixFmt_YUV422);
    CHECK(yuva422p.conversion);
    const AVPixelFormatMapping yuva444p{ getFFToLAVPixFmtMapping(AV_PIX_FMT_YUVA444P) };
    CHECK_EQ(yuva444p.lavpixfmt, LAVPixFmt_YUV444);
    CHECK(yuva444p.conversion);
    const AVPixelFormatMapping yuv420p10{ getFFToLAVPixFmtMapping(AV_PIX_FMT_YUV420P10LE) };
    CHECK_EQ(yuv420p10.lavpixfmt, LAVPixFmt_YUV420bX);
    CHECK_EQ(yuv420p10.bpp, 10);
    CHECK(!yuv420p10.conversion);
    const AVPixelFormatMapping yuv422p10{ getFFToLAVPixFmtMapping(AV_PIX_FMT_YUV422P10LE) };
    CHECK_EQ(yuv422p10.lavpixfmt, LAVPixFmt_YUV422bX);
    CHECK_EQ(yuv422p10.bpp, 10);
    CHECK(!yuv422p10.conversion);
    const AVPixelFormatMapping yuv444p10{ getFFToLAVPixFmtMapping(AV_PIX_FMT_YUV444P10LE) };
    CHECK_EQ(yuv444p10.lavpixfmt, LAVPixFmt_YUV444bX);
    CHECK_EQ(yuv444p10.bpp, 10);
    CHECK(!yuv444p10.conversion);

    LAVFrame frame{};
    frame.width = 64;
    frame.height = 48;
    frame.format = LAVPixFmt_YUV420;
    CHECK_EQ(AllocLAVFrameBuffers(&frame), S_OK);
    CHECK(frame.stride[0U] >= 64);
    CHECK((frame.stride[0U] % 32) == 0 || frame.stride[0U] >= 64);
    CHECK(ValidateLAVFrameBuffers(&frame));
    frame.stride[0U] = 8;
    CHECK(!ValidateLAVFrameBuffers(&frame));
    frame.direct = true;
    CHECK(ValidateLAVFrameBuffers(&frame));
    FreeLAVFrameBuffers(&frame);

    LAVFrame directEmpty{};
    directEmpty.width = 32;
    directEmpty.height = 32;
    directEmpty.format = LAVPixFmt_YUV420;
    directEmpty.bpp = 8;
    directEmpty.direct = true;
    CHECK(ValidateLAVFrameBuffers(&directEmpty));
    directEmpty.direct = false;
    CHECK(!ValidateLAVFrameBuffers(&directEmpty));

    LAVFrame mvc{};
    mvc.width = 32;
    mvc.height = 32;
    mvc.format = LAVPixFmt_YUV420;
    mvc.flags = LAV_FRAME_FLAG_MVC;
    CHECK_EQ(AllocLAVFrameBuffers(&mvc), S_OK);
    CHECK(mvc.stereo[0U] != nullptr);
    mvc.data[0U][0U] = 11;
    mvc.stereo[0U][0U] = 77;
    LAVFrame *copy{ nullptr };
    CHECK_EQ(CopyLAVFrame(&mvc, &copy), S_OK);
    CHECK(copy != nullptr);
    if (copy)
    {
        CHECK_EQ(copy->data[0U][0U], 11);
        CHECK(copy->stereo[0U] != nullptr);
        if (copy->stereo[0U] != nullptr)
        {
            CHECK_EQ(copy->stereo[0U][0U], 77);
        }
        FreeLAVFrameBuffers(copy);
        CoTaskMemFree(copy);
    }

    mvc.data[0U][1U] = 13;
    CHECK_EQ(CopyLAVFrameInPlace(&mvc), S_OK);
    CHECK_EQ(mvc.data[0U][1U], 13);
    CHECK(mvc.stereo[0U] != nullptr);
    if (mvc.stereo[0U] != nullptr)
    {
        CHECK_EQ(mvc.stereo[0U][0U], 77);
    }
    std::size_t sideSize{ 0U };
    CHECK(GetLAVFrameSideData(&mvc, IID_MediaSideDataHDR, &sideSize) == nullptr);
    BYTE *added{ AddLAVFrameSideData(&mvc, IID_MediaSideDataHDR, 4) };
    CHECK(added != nullptr);
    if (added)
    {
        added[0U] = 5;
        CHECK(GetLAVFrameSideData(&mvc, IID_MediaSideDataHDR, &sideSize) == added);
        CHECK_EQ(sideSize, 4U);
        CHECK_EQ(added[0U], 5);
    }
    CHECK(GetLAVFrameSideData(nullptr, IID_MediaSideDataHDR, &sideSize) == nullptr);
    FreeLAVFrameBuffers(&mvc);
}

LAV_TEST(tables, video_media_and_helpers)
{
    CMediaType mt;
    mt.majortype = MEDIATYPE_Video;
    mt.subtype = MEDIASUBTYPE_AVC1;
    CHECK_EQ(FindCodecId(&mt), AV_CODEC_ID_H264);
    mt.subtype = MEDIASUBTYPE_HEVC;
    CHECK_EQ(FindCodecId(&mt), AV_CODEC_ID_HEVC);
    mt.subtype = MEDIASUBTYPE_VVC1;
    CHECK_EQ(FindCodecId(&mt), AV_CODEC_ID_VVC);
    mt.subtype = MEDIASUBTYPE_WVC1;
    CHECK_EQ(FindCodecId(&mt), AV_CODEC_ID_VC1);
    mt.subtype = MEDIASUBTYPE_MPEG2_VIDEO;
    CHECK_EQ(FindCodecId(&mt), AV_CODEC_ID_MPEG2VIDEO);
    mt.subtype = MEDIASUBTYPE_PNG;
    CHECK_EQ(FindCodecId(&mt), AV_CODEC_ID_PNG);
    mt.subtype = MEDIASUBTYPE_VP90;
    CHECK_EQ(FindCodecId(&mt), AV_CODEC_ID_VP9);
    mt.subtype = MEDIASUBTYPE_AV01;
    CHECK_EQ(FindCodecId(&mt), AV_CODEC_ID_AV1);
    mt.subtype = MEDIASUBTYPE_MP4V;
    CHECK_EQ(FindCodecId(&mt), AV_CODEC_ID_MPEG4);
    mt.subtype = MEDIASUBTYPE_MJPG;
    CHECK_EQ(FindCodecId(&mt), AV_CODEC_ID_MJPEG);
    mt.subtype = MEDIASUBTYPE_HVC1;
    CHECK_EQ(FindCodecId(&mt), AV_CODEC_ID_HEVC);
    mt.subtype = MEDIASUBTYPE_H265;
    CHECK_EQ(FindCodecId(&mt), AV_CODEC_ID_HEVC);
    mt.subtype = MEDIASUBTYPE_WMVA;
    CHECK_EQ(FindCodecId(&mt), AV_CODEC_ID_VC1);
    mt.subtype = MEDIASUBTYPE_VP80;
    CHECK_EQ(FindCodecId(&mt), AV_CODEC_ID_VP8);
    mt.subtype = MEDIASUBTYPE_DVSD;
    CHECK_EQ(FindCodecId(&mt), AV_CODEC_ID_DVVIDEO);
    mt.subtype = MEDIASUBTYPE_v210;
    CHECK_EQ(FindCodecId(&mt), AV_CODEC_ID_V210);
    mt.subtype = MEDIASUBTYPE_apch;
    CHECK_EQ(FindCodecId(&mt), AV_CODEC_ID_PRORES);
    mt.subtype = MEDIASUBTYPE_FFV1;
    CHECK_EQ(FindCodecId(&mt), AV_CODEC_ID_FFV1);
    mt.subtype = MEDIASUBTYPE_MPEG1Video;
    CHECK_EQ(FindCodecId(&mt), AV_CODEC_ID_MPEG1VIDEO);
    mt.subtype = MEDIASUBTYPE_THEORA;
    CHECK_EQ(FindCodecId(&mt), AV_CODEC_ID_THEORA);
    mt.subtype = MEDIASUBTYPE_theora;
    CHECK_EQ(FindCodecId(&mt), AV_CODEC_ID_THEORA);
    mt.subtype = MEDIASUBTYPE_VP30;
    CHECK_EQ(FindCodecId(&mt), AV_CODEC_ID_VP3);
    mt.subtype = MEDIASUBTYPE_VP31;
    CHECK_EQ(FindCodecId(&mt), AV_CODEC_ID_VP3);
    mt.subtype = MEDIASUBTYPE_NULL;
    CHECK_EQ(FindCodecId(&mt), AV_CODEC_ID_NONE);

    const codec_config_t *cfg{ get_codec_config(Codec_H264) };
    CHECK(cfg != nullptr);
    CHECK_EQ(cfg->codecs[0U], AV_CODEC_ID_H264);

    std::uint32_t state{ 0xFFFFFFFFU };
    const std::uint8_t gop[]{ 0x00, 0x00, 0x01, 0xB8, 0x00 };
    CHECK(CheckForSequenceMarkers(AV_CODEC_ID_MPEG2VIDEO, gop, 5, &state) & STATE_GOP_FOUND);
    const std::uint8_t endc[]{ 0x00, 0x00, 0x01, 0xB7 };
    CHECK(CheckForSequenceMarkers(AV_CODEC_ID_MPEG2VIDEO, endc, 4, &state) & STATE_EOS_FOUND);
    state = 0x00000100U;
    const std::uint8_t split[]{ 0x01, 0xB8 };
    CheckForSequenceMarkers(AV_CODEC_ID_MPEG2VIDEO, split, 2, &state);
    CHECK_EQ(CheckForSequenceMarkers(AV_CODEC_ID_H264, gop, 5, &state), 0);

    BYTE plane[8U]{ 1, 1, 2, 2, 3, 3, 4, 4 };
    CHECK_EQ(flip_plane(plane, 2, 4), 0);
    CHECK_EQ(plane[0U], 4);
    BYTE odd[6U]{ 1, 1, 2, 2, 3, 3 };
    CHECK_EQ(flip_plane(odd, 2, 3), 0);
    CHECK_EQ(odd[0U], 3);

    DXVA2_ExtendedFormat fmt{};
    fillDXVAExtFormat(fmt, 0, AVCOL_PRI_BT709, AVCOL_SPC_BT709, AVCOL_TRC_BT709);
    CHECK_EQ(fmt.VideoPrimaries, DXVA2_VideoPrimaries_BT709);
    fillDXVAExtFormat(fmt, 1, AVCOL_PRI_BT2020, AVCOL_SPC_BT2020_NCL, AVCOL_TRC_SMPTEST2084);
    CHECK_EQ(fmt.VideoPrimaries, MFVideoPrimaries_BT2020);
    fillDXVAExtFormat(fmt, 0, AVCOL_PRI_BT2020, AVCOL_SPC_BT2020_NCL, AVCOL_TRC_ARIB_STD_B67);
    fillDXVAExtFormat(fmt, 0, AVCOL_PRI_BT470BG, AVCOL_SPC_BT470BG, AVCOL_TRC_BT709);
    CHECK_EQ(fmt.VideoPrimaries, DXVA2_VideoPrimaries_BT470_2_SysBG);
    fillDXVAExtFormat(fmt, 0, AVCOL_PRI_SMPTE170M, AVCOL_SPC_SMPTE170M, AVCOL_TRC_BT709);
    CHECK_EQ(fmt.VideoTransferMatrix, DXVA2_VideoTransferMatrix_BT601);

    MediaSideDataHDR hdr{};
    AVMasteringDisplayMetadata master{};
    master.has_primaries = 1;
    master.has_luminance = 1;
    master.display_primaries[0U][0U] = AVRational{ 34, 50 };
    master.display_primaries[0U][1U] = AVRational{ 16, 50 };
    master.display_primaries[1U][0U] = AVRational{ 15, 50 };
    master.display_primaries[1U][1U] = AVRational{ 30, 50 };
    master.display_primaries[2U][0U] = AVRational{ 7, 50 };
    master.display_primaries[2U][1U] = AVRational{ 3, 50 };
    master.white_point[0U] = AVRational{ 1, 2 };
    master.white_point[1U] = AVRational{ 1, 2 };
    master.max_luminance = AVRational{ 1000, 1 };
    master.min_luminance = AVRational{ 1, 10000 };
    processFFHDRData(&hdr, &master);
    CHECK(std::fabs(hdr.max_display_mastering_luminance - 1000.0) < 0.01);
    MediaSideDataHDR emptyHdr{};
    AVMasteringDisplayMetadata emptyMaster{};
    processFFHDRData(&emptyHdr, &emptyMaster);
    CHECK(std::fabs(emptyHdr.max_display_mastering_luminance) < 0.01);
    CHECK(std::fabs(hdr.display_primaries_x[0U] - (15.0 / 50.0)) < 0.01);
    CHECK(std::fabs(hdr.display_primaries_x[1U] - (7.0 / 50.0)) < 0.01);
    CHECK(std::fabs(hdr.display_primaries_x[2U] - (34.0 / 50.0)) < 0.01);
    processFFHDRData(nullptr, &master);
    MediaSideDataHDR lumOnly{};
    AVMasteringDisplayMetadata lumMaster{};
    lumMaster.has_luminance = 1;
    lumMaster.max_luminance = AVRational{ 400, 1 };
    lumMaster.min_luminance = AVRational{ 1, 1000 };
    lumMaster.display_primaries[0U][0U] = AVRational{ 34, 50 };
    lumMaster.display_primaries[0U][1U] = AVRational{ 16, 50 };
    processFFHDRData(&lumOnly, &lumMaster);
    CHECK(std::fabs(lumOnly.max_display_mastering_luminance - 400.0) < 0.01);
    CHECK(std::fabs(lumOnly.display_primaries_x[0U]) < 0.01);
    CHECK(std::fabs(lumOnly.display_primaries_y[0U]) < 0.01);

    MediaSideDataHDR10Plus plus{};
    AVDynamicHDRPlus dyn{};
    dyn.itu_t_t35_country_code = 0xB5;
    dyn.application_version = 1;
    dyn.num_windows = 1;
    dyn.params[0U].window_lower_right_corner_x = AVRational{ 1, 1 };
    dyn.params[0U].window_lower_right_corner_y = AVRational{ 1, 1 };
    dyn.params[0U].tone_mapping_flag = 1;
    dyn.params[0U].knee_point_x = AVRational{ 1, 2 };
    dyn.params[0U].knee_point_y = AVRational{ 1, 4 };
    dyn.params[0U].num_bezier_curve_anchors = 1;
    dyn.params[0U].bezier_curve_anchors[0U] = AVRational{ 1, 3 };
    dyn.params[0U].color_saturation_mapping_flag = 1;
    dyn.params[0U].color_saturation_weight = AVRational{ 1, 5 };
    processFFHDR10PlusData(&plus, &dyn, 1920, 1080);
    CHECK_EQ(plus.num_windows, 1);
    CHECK_EQ(plus.windows[0U].tone_mapping_flag, 1);
    CHECK(std::fabs(plus.windows[0U].knee_point_x - 0.5) < 0.01);
    CHECK(std::fabs(plus.windows[0U].color_saturation_weight - 0.2) < 0.01);

    CHECK_EQ(plus.windows[0U].lower_right_corner_x, 1919);
    CHECK_EQ(plus.windows[0U].lower_right_corner_y, 1079);
    dyn.targeted_system_display_actual_peak_luminance_flag = 1;
    dyn.num_rows_targeted_system_display_actual_peak_luminance = 1;
    dyn.num_cols_targeted_system_display_actual_peak_luminance = 1;
    dyn.targeted_system_display_actual_peak_luminance[0U][0U] = AVRational{ 1, 2 };
    dyn.mastering_display_actual_peak_luminance_flag = 1;
    dyn.num_rows_mastering_display_actual_peak_luminance = 1;
    dyn.num_cols_mastering_display_actual_peak_luminance = 1;
    dyn.mastering_display_actual_peak_luminance[0U][0U] = AVRational{ 1, 4 };
    processFFHDR10PlusData(&plus, &dyn, 1920, 1080);
    CHECK_EQ(plus.targeted_system_display_actual_peak_luminance_flag, 1);
    CHECK(std::fabs(plus.targeted_system_display_actual_peak_luminance[0U][0U] - 0.5) < 0.01);
    CHECK_EQ(plus.mastering_display_actual_peak_luminance_flag, 1);
    CHECK(std::fabs(plus.mastering_display_actual_peak_luminance[0U][0U] - 0.25) < 0.01);
    dyn.num_windows = 4;
    processFFHDR10PlusData(&plus, &dyn, 1920, 1080);
    CHECK_EQ(plus.num_windows, 1);
    processFFHDR10PlusData(nullptr, &dyn, 1920, 1080);
    processFFHDR10PlusData(&plus, nullptr, 1920, 1080);
    dyn.num_windows = 0;
    dyn.params[0U].num_distribution_maxrgb_percentiles = 1;
    dyn.params[0U].distribution_maxrgb[0U].percentage = 50;
    dyn.params[0U].distribution_maxrgb[0U].percentile = AVRational{ 1, 4 };
    processFFHDR10PlusData(&plus, &dyn, 1920, 1080);
    CHECK_EQ(plus.num_windows, 0);
    dyn.num_windows = 1;
    processFFHDR10PlusData(&plus, &dyn, 1920, 1080);
    CHECK_EQ(plus.windows[0U].num_distribution_maxrgb_percentiles, 1);
    CHECK_EQ(plus.windows[0U].distribution_maxrgb_percentiles[0U].percentage, 50);
    CHECK(std::fabs(plus.windows[0U].distribution_maxrgb_percentiles[0U].percentile - 0.25) < 0.01);

    MediaSideDataDOVIMetadata dovi{};
    AVDOVIMetadata *ffdovi{ av_dovi_metadata_alloc(nullptr) };
    CHECK(ffdovi != nullptr);
    if (ffdovi)
    {
        AVDOVIRpuDataHeader *header{ av_dovi_get_header(ffdovi) };
        AVDOVIDataMapping *mapping{ av_dovi_get_mapping(ffdovi) };
        AVDOVIColorMetadata *color{ av_dovi_get_color(ffdovi) };
        if (header)
        {
            header->rpu_type = 2;
            header->bl_bit_depth = 10;
        }
        if (mapping)
        {
            mapping->vdr_rpu_id = 1;
            mapping->curves[0U].num_pivots = 2;
        }
        if (color)
        {
            color->signal_bit_depth = 12;
        }
        processFFDOVIData(&dovi, ffdovi);
        CHECK_EQ(dovi.Header.rpu_type, 2);
        CHECK_EQ(dovi.Header.bl_bit_depth, 10);
        CHECK_EQ(dovi.Mapping.vdr_rpu_id, 1);
        CHECK_EQ(dovi.Mapping.curves[0U].num_pivots, 2);
        CHECK_EQ(dovi.ColorMetadata.signal_bit_depth, 12);

        ffdovi->num_ext_blocks = 3;
        AVDOVIDmData *level1{ av_dovi_get_ext(ffdovi, 0) };
        AVDOVIDmData *unknown{ av_dovi_get_ext(ffdovi, 1) };
        AVDOVIDmData *level5{ av_dovi_get_ext(ffdovi, 2) };
        level1->level = 1;
        level1->l1.min_pq = 10;
        level1->l1.max_pq = 20;
        level1->l1.avg_pq = 15;
        unknown->level = 7;
        level5->level = 5;
        level5->l5.left_offset = 4;
        level5->l5.right_offset = 5;
        level5->l5.top_offset = 6;
        level5->l5.bottom_offset = 7;
        MediaSideDataDOVIMetadata copied{};
        processFFDOVIData(&copied, ffdovi);
        CHECK_EQ(copied.Extensions[0U].level, 1);
        CHECK_EQ(copied.Extensions[0U].Level1.min_pq, 10);
        CHECK_EQ(copied.Extensions[0U].Level1.max_pq, 20);
        CHECK_EQ(copied.Extensions[0U].Level1.avg_pq, 15);
        CHECK_EQ(copied.Extensions[1U].level, 5);
        CHECK_EQ(copied.Extensions[1U].Level5.left_offset, 4);
        CHECK_EQ(copied.Extensions[1U].Level5.right_offset, 5);
        CHECK_EQ(copied.Extensions[1U].Level5.top_offset, 6);
        CHECK_EQ(copied.Extensions[1U].Level5.bottom_offset, 7);
        CHECK_EQ(copied.Extensions[2U].level, 0);

        ffdovi->num_ext_blocks = 10;
        AVDOVIDmData *level2{ av_dovi_get_ext(ffdovi, 0) };
        AVDOVIDmData *level3{ av_dovi_get_ext(ffdovi, 1) };
        AVDOVIDmData *level4{ av_dovi_get_ext(ffdovi, 2) };
        AVDOVIDmData *level6{ av_dovi_get_ext(ffdovi, 3) };
        AVDOVIDmData *level8{ av_dovi_get_ext(ffdovi, 4) };
        AVDOVIDmData *level9{ av_dovi_get_ext(ffdovi, 5) };
        AVDOVIDmData *level10{ av_dovi_get_ext(ffdovi, 6) };
        AVDOVIDmData *level11{ av_dovi_get_ext(ffdovi, 7) };
        AVDOVIDmData *level254{ av_dovi_get_ext(ffdovi, 8) };
        AVDOVIDmData *level255{ av_dovi_get_ext(ffdovi, 9) };
        level2->level = 2;
        level2->l2.target_max_pq = 100;
        level2->l2.trim_slope = 11;
        level2->l2.trim_offset = 12;
        level2->l2.trim_power = 13;
        level2->l2.trim_chroma_weight = 14;
        level2->l2.trim_saturation_gain = 15;
        level2->l2.ms_weight = -3;
        level3->level = 3;
        level3->l3.min_pq_offset = 21;
        level3->l3.max_pq_offset = 22;
        level3->l3.avg_pq_offset = 23;
        level4->level = 4;
        level4->l4.anchor_pq = 31;
        level4->l4.anchor_power = 32;
        level6->level = 6;
        level6->l6.max_luminance = 41;
        level6->l6.min_luminance = 42;
        level6->l6.max_cll = 43;
        level6->l6.max_fall = 44;
        level8->level = 8;
        level8->l8.target_display_index = 2;
        level8->l8.trim_slope = 51;
        level8->l8.trim_offset = 52;
        level8->l8.trim_power = 53;
        level8->l8.trim_chroma_weight = 54;
        level8->l8.trim_saturation_gain = 55;
        level8->l8.ms_weight = 56;
        level8->l8.target_mid_contrast = 57;
        level8->l8.clip_trim = 58;
        for (int field{ 0 }; field < 6; ++field)
        {
            level8->l8.saturation_vector_field[field] = static_cast<std::uint8_t>(60 + field);
            level8->l8.hue_vector_field[field] = static_cast<std::uint8_t>(70 + field);
        }
        level9->level = 9;
        level9->l9.source_primary_index = 1;
        level9->l9.source_display_primaries.wp.x = AVRational{ 1, 2 };
        level9->l9.source_display_primaries.wp.y = AVRational{ 1, 3 };
        level9->l9.source_display_primaries.prim.r.x = AVRational{ 34, 50 };
        level9->l9.source_display_primaries.prim.r.y = AVRational{ 16, 50 };
        level9->l9.source_display_primaries.prim.g.x = AVRational{ 15, 50 };
        level9->l9.source_display_primaries.prim.g.y = AVRational{ 30, 50 };
        level9->l9.source_display_primaries.prim.b.x = AVRational{ 7, 50 };
        level9->l9.source_display_primaries.prim.b.y = AVRational{ 3, 50 };
        level10->level = 10;
        level10->l10.target_display_index = 3;
        level10->l10.target_max_pq = 81;
        level10->l10.target_min_pq = 82;
        level10->l10.target_primary_index = 4;
        level10->l10.target_display_primaries.wp.x = AVRational{ 2, 5 };
        level10->l10.target_display_primaries.wp.y = AVRational{ 3, 5 };
        level10->l10.target_display_primaries.prim.r.x = AVRational{ 32, 50 };
        level10->l10.target_display_primaries.prim.r.y = AVRational{ 17, 50 };
        level10->l10.target_display_primaries.prim.g.x = AVRational{ 14, 50 };
        level10->l10.target_display_primaries.prim.g.y = AVRational{ 29, 50 };
        level10->l10.target_display_primaries.prim.b.x = AVRational{ 8, 50 };
        level10->l10.target_display_primaries.prim.b.y = AVRational{ 4, 50 };
        level11->level = 11;
        level11->l11.content_type = 5;
        level11->l11.whitepoint = 6;
        level11->l11.reference_mode_flag = 1;
        level254->level = 254;
        level254->l254.dm_mode = 7;
        level254->l254.dm_version_index = 8;
        level255->level = 255;
        MediaSideDataDOVIMetadata remaining{};
        processFFDOVIData(&remaining, ffdovi);
        CHECK_EQ(remaining.Extensions[0U].level, 2);
        CHECK_EQ(remaining.Extensions[0U].Level2.target_max_pq, 100);
        CHECK_EQ(remaining.Extensions[0U].Level2.ms_weight, -3);
        CHECK_EQ(remaining.Extensions[1U].level, 3);
        CHECK_EQ(remaining.Extensions[1U].Level3.min_pq_offset, 21);
        CHECK_EQ(remaining.Extensions[1U].Level3.max_pq_offset, 22);
        CHECK_EQ(remaining.Extensions[1U].Level3.avg_pq_offset, 23);
        CHECK_EQ(remaining.Extensions[2U].level, 4);
        CHECK_EQ(remaining.Extensions[2U].Level4.anchor_pq, 31);
        CHECK_EQ(remaining.Extensions[2U].Level4.anchor_power, 32);
        CHECK_EQ(remaining.Extensions[3U].level, 6);
        CHECK_EQ(remaining.Extensions[3U].Level6.max_luminance, 41);
        CHECK_EQ(remaining.Extensions[3U].Level6.min_luminance, 42);
        CHECK_EQ(remaining.Extensions[3U].Level6.max_cll, 43);
        CHECK_EQ(remaining.Extensions[3U].Level6.max_fall, 44);
        CHECK_EQ(remaining.Extensions[4U].level, 8);
        CHECK_EQ(remaining.Extensions[4U].Level8.target_display_index, 2);
        CHECK_EQ(remaining.Extensions[4U].Level8.saturation_vector_field[5U], 65);
        CHECK_EQ(remaining.Extensions[4U].Level8.hue_vector_field[0U], 70);
        CHECK_EQ(remaining.Extensions[5U].level, 9);
        CHECK_EQ(remaining.Extensions[5U].Level9.source_primary_index, 1);
        CHECK(std::fabs(remaining.Extensions[5U].Level9.white_point_x - 0.5) < 0.01);
        CHECK(std::fabs(remaining.Extensions[5U].Level9.display_primaries_x[2U] - (7.0 / 50.0)) < 0.01);
        CHECK_EQ(remaining.Extensions[6U].level, 10);
        CHECK_EQ(remaining.Extensions[6U].Level10.target_max_pq, 81);
        CHECK_EQ(remaining.Extensions[6U].Level10.target_min_pq, 82);
        CHECK(std::fabs(remaining.Extensions[6U].Level10.white_point_y - 0.6) < 0.01);
        CHECK_EQ(remaining.Extensions[7U].level, 11);
        CHECK_EQ(remaining.Extensions[7U].Level11.content_type, 5);
        CHECK_EQ(remaining.Extensions[7U].Level11.whitepoint, 6);
        CHECK_EQ(remaining.Extensions[7U].Level11.reference_mode_flag, 1);
        CHECK_EQ(remaining.Extensions[8U].level, 254);
        CHECK_EQ(remaining.Extensions[8U].Level254.dm_mode, 7);
        CHECK_EQ(remaining.Extensions[8U].Level254.dm_version_index, 8);
        CHECK_EQ(remaining.Extensions[9U].level, 0);

        ffdovi->num_ext_blocks = 32;
        for (int block{ 0 }; block < 32; ++block)
        {
            AVDOVIDmData *filled{ av_dovi_get_ext(ffdovi, block) };
            filled->level = 1;
            filled->l1.min_pq = static_cast<std::uint16_t>(block + 1);
        }
        MediaSideDataDOVIMetadata capped{};
        processFFDOVIData(&capped, ffdovi);
        CHECK_EQ(capped.Extensions[31U].level, 1);
        CHECK_EQ(capped.Extensions[31U].Level1.min_pq, 32);
        av_free(ffdovi);
    }

    DXVA2_ExtendedFormat color{};
    fillDXVAExtFormat(color, 0, AVCOL_PRI_BT470M, AVCOL_SPC_FCC, AVCOL_TRC_GAMMA22);
    CHECK_EQ(color.NominalRange, DXVA2_NominalRange_16_235);
    CHECK_EQ(color.VideoPrimaries, DXVA2_VideoPrimaries_BT470_2_SysM);
    CHECK_EQ(color.VideoTransferMatrix, static_cast<DXVA2_VideoTransferMatrix>(6));
    CHECK_EQ(color.VideoTransferFunction, DXVA2_VideoTransFunc_22);
    fillDXVAExtFormat(color, 0, AVCOL_PRI_SMPTE170M, AVCOL_SPC_YCGCO, AVCOL_TRC_GAMMA28);
    CHECK_EQ(color.VideoPrimaries, DXVA2_VideoPrimaries_SMPTE170M);
    CHECK_EQ(color.VideoTransferMatrix, static_cast<DXVA2_VideoTransferMatrix>(7));
    CHECK_EQ(color.VideoTransferFunction, DXVA2_VideoTransFunc_28);
    fillDXVAExtFormat(color, 0, AVCOL_PRI_SMPTE240M, AVCOL_SPC_SMPTE240M, AVCOL_TRC_SMPTE240M);
    CHECK_EQ(color.VideoPrimaries, DXVA2_VideoPrimaries_SMPTE240M);
    CHECK_EQ(color.VideoTransferMatrix, DXVA2_VideoTransferMatrix_SMPTE240M);
    CHECK_EQ(color.VideoTransferFunction, DXVA2_VideoTransFunc_240M);
    fillDXVAExtFormat(color, 0, AVCOL_PRI_SMPTE428, AVCOL_SPC_BT2020_CL, AVCOL_TRC_BT2020_10);
    CHECK_EQ(color.VideoPrimaries, MFVideoPrimaries_XYZ);
    CHECK_EQ(color.VideoTransferMatrix, MFVideoTransferMatrix_BT2020_10);
    CHECK_EQ(color.VideoTransferFunction, MFVideoTransFunc_2020_const);
    fillDXVAExtFormat(color, 0, AVCOL_PRI_SMPTE431, AVCOL_SPC_BT2020_NCL, AVCOL_TRC_LINEAR);
    CHECK_EQ(color.VideoPrimaries, MFVideoPrimaries_DCI_P3);
    CHECK_EQ(color.VideoTransferFunction, DXVA2_VideoTransFunc_10);
    fillDXVAExtFormat(color, 0, AVCOL_PRI_BT709, AVCOL_SPC_BT709, AVCOL_TRC_LOG);
    CHECK_EQ(color.VideoTransferFunction, MFVideoTransFunc_Log_100);
    fillDXVAExtFormat(color, 0, AVCOL_PRI_BT709, AVCOL_SPC_BT709, AVCOL_TRC_LOG_SQRT);
    CHECK_EQ(color.VideoTransferFunction, MFVideoTransFunc_Log_316);
    fillDXVAExtFormat(color, 0, AVCOL_PRI_BT2020, AVCOL_SPC_BT2020_NCL, AVCOL_TRC_ARIB_STD_B67);
    CHECK_EQ(color.VideoTransferFunction, MFVideoTransFunc_HLG);
    fillDXVAExtFormat(color, 1, AVCOL_PRI_BT2020, AVCOL_SPC_BT2020_NCL, AVCOL_TRC_SMPTEST2084);
    CHECK_EQ(color.NominalRange, DXVA2_NominalRange_0_255);
    CHECK_EQ(color.VideoTransferFunction, MFVideoTransFunc_2084);
    fillDXVAExtFormat(color, 0, AVCOL_PRI_BT2020, AVCOL_SPC_BT2020_NCL, AVCOL_TRC_BT2020_12);
    CHECK_EQ(color.VideoTransferFunction, MFVideoTransFunc_2020);
    fillDXVAExtFormat(color, 0, AVCOL_PRI_BT709, AVCOL_SPC_BT709, AVCOL_TRC_SMPTE170M);
    CHECK_EQ(color.VideoTransferFunction, DXVA2_VideoTransFunc_709);
    DXVA2_ExtendedFormat keep{};
    keep.VideoPrimaries = DXVA2_VideoPrimaries_BT709;
    keep.NominalRange = DXVA2_NominalRange_16_235;
    fillDXVAExtFormat(keep, -1, AVCOL_PRI_UNSPECIFIED, AVCOL_SPC_UNSPECIFIED, AVCOL_TRC_UNSPECIFIED, 0, false);
    CHECK_EQ(keep.VideoPrimaries, DXVA2_VideoPrimaries_BT709);
    CHECK_EQ(keep.NominalRange, DXVA2_NominalRange_16_235);
}

LAV_TEST(locale, codes)
{
    CHECK(ISO6391To6392("en") == "eng");
    CHECK(ISO6392To6391("eng") == "en");
    CHECK(ISO6392ToLanguage("ger").find("German") != std::string::npos || ISO6392ToLanguage("deu").find("German") != std::string::npos);
    CHECK(ISO6392To6391("ger") == "de" || ISO6392To6391("deu") == "de");
    CHECK(ISO6391ToLanguage("fr").find("French") != std::string::npos);
    CHECK(ISO6391ToLcid("en") != 0);
    CHECK(ISO6392ToLcid("eng") != 0);
    CHECK(ISO6391To6392("zz") == "zz");
    CHECK(ISO6392To6391("zzz").empty());
    CHECK(ProbeForISO6392("en") == "eng");
    CHECK(ProbeForISO6392("eng") == "eng");
    CHECK(ProbeForISO6392("deu") == "ger");
    CHECK(ProbeForISO6392("English") == "eng");
    CHECK(ProbeForISO6392("Commentary [eng]") == "eng");
    CHECK(ProbeForISO6392("xyzzy") == "xyzzy");
    CHECK(ProbeLangForLanguage("eng").find("English") != std::string::npos || ProbeLangForLanguage("en").size() > 0U);
    CHECK(ProbeLangForLCID("en") != 0);
    CHECK(ProbeLangForLCID("eng") != 0);
    CHECK_EQ(ProbeLangForLCID("x"), 0);
    CHECK(ISO6391ToLanguage("zz").empty());
    CHECK(ISO6392ToLanguage("zzz").empty());
    CHECK_EQ(ISO6391ToLcid("zz"), 0);
    CHECK_EQ(ISO6392ToLcid("zzz"), 0);
    CHECK(ProbeLangForLanguage("x").empty());
    CHECK(ISO6391ToLanguage("kl") == "Greenlandic");
    CHECK(ISO6392ToLanguage("kal") == "Greenlandic");
    CHECK(ProbeLangForLanguage("kl") == "Greenlandic");
}

LAV_TEST(helpers, strings_cues_arrays)
{
    std::list<std::string> words;
    split("a,b;c", ",;", words);
    CHECK_EQ(words.size(), 3U);

    WCHAR wide[8U]{};
    CHECK(SafeMultiByteToWideChar(CP_UTF8, 0, "hi", -1, wide, 8) > 0);
    CHECK(SafeMultiByteToWideChar(CP_UTF8, 0, "hi", -1, nullptr, 0) > 0);
    WCHAR tiny[1U]{};
    SafeMultiByteToWideChar(CP_UTF8, 0, "hello", -1, tiny, 1);
    CHECK_EQ(tiny[0U], 0);
    char narrow[8U]{};
    CHECK(SafeWideCharToMultiByte(CP_UTF8, 0, L"hi", -1, narrow, 8, nullptr, nullptr) > 0);
    CHECK(SafeWideCharToMultiByte(CP_UTF8, 0, L"hi", -1, nullptr, 0, nullptr, nullptr) > 0);
    char tinyNarrow[1U]{};
    SafeWideCharToMultiByte(CP_UTF8, 0, L"hello", -1, tinyNarrow, 1, nullptr, nullptr);
    CHECK_EQ(tinyNarrow[0U], 0);
    CHECK(!WStringFromGUID(GUID_NULL).empty());

    CCueSheet cue;
    const std::string sheet{
        "PERFORMER \"Artist\"\n"
        "TITLE \"Album\"\n"
        "FILE \"a.wav\" WAVE\n"
        "  TRACK 01 AUDIO\n"
        "    TITLE \"Song\"\n"
        "    INDEX 01 00:00:00\n"
        "  TRACK 02 AUDIO\n"
        "    INDEX 01 01:00:00\n"};
    CHECK_EQ(cue.Parse(sheet), S_OK);
    CHECK(cue.m_Title.find("Album") != std::string::npos);
    CHECK(cue.m_Performer.find("Artist") != std::string::npos);
    CHECK_EQ(cue.m_Tracks.size(), 2U);
    CHECK(cue.m_Tracks.front().Time == 0);
    CHECK(cue.m_Tracks.back().Time > 0);
    CHECK_EQ(cue.m_Tracks.back().Time, 60LL * 10000000LL);
    CHECK(cue.m_Tracks.front().Title == "Song");
    CCueSheet minuteCue;
    CHECK_EQ(minuteCue.Parse("FILE \"a.wav\" WAVE\n  TRACK 01 AUDIO\n    INDEX 01 00:01:00\n"), S_OK);
    CHECK_EQ(minuteCue.m_Tracks.front().Time, 10000000LL);
    CCueSheet framesCue;
    CHECK_EQ(framesCue.Parse("FILE \"a.wav\" WAVE\n  TRACK 01 AUDIO\n    INDEX 01 00:00:15\n"), S_OK);
    CHECK_EQ(framesCue.m_Tracks.front().Time, (15LL * 10000000LL) / 75LL);
    CCueSheet pregap;
    CHECK_EQ(pregap.Parse("FILE \"a.wav\" WAVE\n  TRACK 01 AUDIO\n    INDEX 00 00:00:00\n    INDEX 01 00:00:02\n"), S_OK);
    CHECK_EQ(pregap.m_Tracks.size(), 1U);
    CHECK_EQ(pregap.m_Tracks.front().Time, (2LL * 10000000LL) / 75LL);
    CCueSheet onlyZero;
    CHECK_EQ(onlyZero.Parse("FILE \"a.wav\" WAVE\n  TRACK 01 AUDIO\n    INDEX 00 00:00:05\n"), S_OK);
    CHECK(onlyZero.m_Tracks.front().Time > 0);
    CCueSheet::Track track{ cue.m_Tracks.front() };
    CHECK(!cue.FormatTrack(track).empty());
    CCueSheet::Track named{ track };
    named.Id = "01";
    named.Title = "Song";
    named.Performer.clear();
    CHECK(cue.FormatTrack(named) == "01. Song");
    named.Performer = "Artist";
    CHECK(cue.FormatTrack(named) == "01. Artist - Song");
    CCueSheet bad;
    CHECK(FAILED(bad.Parse("FILE a\nFILE b\n")));

    FloatingAverage<int> avg(3);
    avg.Sample(3);
    avg.Sample(6);
    avg.Sample(9);
    CHECK_EQ(avg.Average(), 6);
    CHECK_EQ(avg.Minimum(), 3);
    CHECK_EQ(avg.Maximum(), 9);
    CHECK_EQ(avg.AbsMinimum(), 3);
    CHECK_EQ(avg.AbsMaximum(), 9);
    avg.Sample(0);
    CHECK_EQ(avg.Minimum(), 0);
    avg.SetNumSamples(5);
    CHECK_EQ(avg.Maximum(), 9);
    FloatingAverage<int> signedAvg(3);
    signedAvg.Sample(-8);
    signedAvg.Sample(3);
    signedAvg.Sample(5);
    CHECK_EQ(signedAvg.AbsMinimum(), 3);
    signedAvg.OffsetValues(1);
    CHECK_EQ(signedAvg.Minimum(), -7);
    CHECK_EQ(signedAvg.Maximum(), 6);
    FloatingAverage<int> truncAvg(3);
    truncAvg.Sample(1);
    truncAvg.Sample(2);
    truncAvg.Sample(3);
    CHECK_EQ(truncAvg.Average(), 1);
    FloatingAverage<int> wrap(3);
    wrap.Sample(3);
    wrap.Sample(6);
    wrap.Sample(9);
    wrap.Sample(12);
    CHECK_EQ(wrap.Average(), 9);
    CHECK_EQ(wrap.Minimum(), 6);
    CHECK_EQ(wrap.Maximum(), 12);

    GrowableArray<BYTE> bytes;
    CHECK(SUCCEEDED(bytes.Allocate(4)));
    const BYTE payload[]{ 1, 2, 3 };
    CHECK(SUCCEEDED(bytes.Append(payload, 3)));
    CHECK_EQ(bytes.GetCount(), 3U);
    CHECK_EQ(bytes[1U], 2);
    bytes.Consume(1);
    CHECK_EQ(bytes.GetCount(), 2U);
    CHECK(SUCCEEDED(bytes.AppendZero(3)));
    CHECK_EQ(bytes.GetCount(), 5U);
    CHECK_EQ(bytes[2U], 0);
    CHECK_EQ(bytes[4U], 0);
    CHECK(SUCCEEDED(bytes.SetSize(3)));
    CHECK_EQ(bytes.GetCount(), 3U);
    CHECK_EQ(bytes.Clear(), S_OK);
    CHECK_EQ(bytes.GetCount(), 0U);

    GrowableArray<DWORD> dwords;
    const DWORD vals[]{ 0x11223344U, 0x55667788U };
    CHECK(SUCCEEDED(dwords.Append(vals, 2)));
    CHECK_EQ(dwords.GetCount(), 2U);
    CHECK_EQ(dwords[0U], 0x00003344U);

    CSynchronizedQueue<int *> q;
    int x{ 1 };
    int y{ 2 };
    CHECK(q.Empty());
    CHECK_EQ(q.Size(), 0U);
    q.Push(&x);
    q.Push(&y);
    CHECK(!q.Empty());
    CHECK_EQ(q.Size(), 2U);
    CHECK(q.Pop() == &x);
    CHECK(q.Pop() == &y);
    CHECK(q.Pop() == nullptr);
    CHECK(q.Empty());

    FormatInfo a("Matroska", "mkv");
    FormatInfo b("matroska", "mkv");
    FormatInfo n(nullptr, nullptr);
    CHECK(a == b);
    CHECK(n < a);
    CHECK(!(a < n));

    CBaseDemuxer::CStreamList list;
    CStreamInfo *info{ new CStreamInfo() };
    CBaseDemuxer::stream s;
    s.pid = 42;
    s.streamInfo = info;
    list.push_back(s);
    CHECK(list.FindStream(42) != nullptr);
    CHECK(list.FindStream(1) == nullptr);
    CHECK(CBaseDemuxer::CStreamList::ToString(CBaseDemuxer::video) != nullptr);
    CHECK(CBaseDemuxer::CStreamList::ToStringW(CBaseDemuxer::audio) != nullptr);
    list.Clear();
    CHECK(list.empty());

    FakeStream stream;
    stream.set_audio(AV_CODEC_ID_PCM_S32LE, 2, 48000);
    stream.par->format = AV_SAMPLE_FMT_S32;
    stream.par->bits_per_raw_sample = 24;
    CHECK_EQ(get_bits_per_sample(stream.par, true), 24);
    stream.set_audio(AV_CODEC_ID_PCM_S16LE, 2, 48000);
    stream.par->format = AV_SAMPLE_FMT_S16;
    stream.par->bits_per_coded_sample = 24;
    CHECK_EQ(get_bits_per_sample(stream.par, false), 16);
    CHECK_EQ(get_bits_per_sample(stream.par, true), 16);
    stream.set_audio(AV_CODEC_ID_FLAC, 2, 48000);
    stream.par->format = AV_SAMPLE_FMT_S32;
    stream.par->bits_per_coded_sample = 24;
    stream.par->bits_per_raw_sample = 0;
    CHECK_EQ(get_bits_per_sample(stream.par, false), 24);
    stream.set_audio(AV_CODEC_ID_PCM_S32LE, 2, 48000);
    stream.par->format = AV_SAMPLE_FMT_S32P;
    stream.par->bits_per_coded_sample = 0;
    stream.par->bits_per_raw_sample = 20;
    CHECK_EQ(get_bits_per_sample(stream.par, true), 20);
    stream.par->format = AV_SAMPLE_FMT_S32;
    stream.par->bits_per_raw_sample = 0;
    CHECK_EQ(get_bits_per_sample(stream.par, true), 32);
    stream.set_audio(AV_CODEC_ID_PCM_S16LE, 2, 48000);
    stream.par->format = AV_SAMPLE_FMT_S16;
    CHECK(get_bits_per_sample(stream.par) > 0);

    av_dict_set(&stream.stream.metadata, "language", "und", 0);
    CHECK(get_stream_language(&stream.stream) == nullptr);
    av_dict_set(&stream.stream.metadata, "language", "eng", 0);
    CHECK(std::strcmp(get_stream_language(&stream.stream), "eng") == 0);
    av_dict_set(&stream.stream.metadata, "handler_name", "VideoHandler", 0);
    CHECK(lavf_get_stream_title(&stream.stream) == nullptr);
    av_dict_set(&stream.stream.metadata, "title", nullptr, 0);
    av_dict_set(&stream.stream.metadata, "handler_name", "Main Audio", 0);
    CHECK(lavf_get_stream_title(&stream.stream) != nullptr);
    if (lavf_get_stream_title(&stream.stream))
    {
        CHECK(std::strcmp(lavf_get_stream_title(&stream.stream), "Main Audio") == 0);
    }
    av_dict_set(&stream.stream.metadata, "title", "Main", 0);
    CHECK(std::strcmp(lavf_get_stream_title(&stream.stream), "Main") == 0);

    stream.set_video(AV_CODEC_ID_H264, 1280, 720);
    stream.par->profile = 100;
    stream.par->level = 40;
    CHECK(get_codec_name(stream.par).find("h264") != std::string::npos);
    CHECK(get_codec_name(stream.par).find("L4.0") != std::string::npos);
    stream.set_video(AV_CODEC_ID_HEVC, 1280, 720);
    stream.par->profile = 1;
    stream.par->level = 120;
    CHECK(get_codec_name(stream.par).find("hevc") != std::string::npos);
    CHECK(get_codec_name(stream.par).find("L4.0") != std::string::npos);
    stream.set_video(AV_CODEC_ID_VC1, 720, 480);
    stream.par->profile = 1;
    stream.par->level = 2;
    CHECK(get_codec_name(stream.par).find("vc-1") != std::string::npos);
    CHECK(get_codec_name(stream.par).find("L2") != std::string::npos);
    stream.set_audio(AV_CODEC_ID_DTS, 2, 48000);
    stream.par->codec_tag = 0xA2;
    CHECK(get_codec_name(stream.par).find("dts express") != std::string::npos);
    stream.set_audio(AV_CODEC_ID_EAC3, 6, 48000);
    stream.par->profile = AV_PROFILE_EAC3_DDP_ATMOS;
    CHECK(get_codec_name(stream.par).find("atmos") != std::string::npos);
    stream.set_audio(AV_CODEC_ID_TRUEHD, 6, 48000);
    stream.par->profile = AV_PROFILE_TRUEHD_ATMOS;
    CHECK(get_codec_name(stream.par).find("atmos") != std::string::npos);
    stream.set_audio(AV_CODEC_ID_AAC, 2, 48000);
    stream.par->profile = AV_PROFILE_AAC_HE;
    CHECK(get_codec_name(stream.par).find("he") != std::string::npos);
    stream.par->profile = AV_PROFILE_AAC_LOW;
    CHECK(get_codec_name(stream.par).find("aac") != std::string::npos);
    CHECK(get_codec_name(stream.par).find("lc") != std::string::npos);
    CHECK(lavf_get_stream_description(&stream.stream, false).find("A: ") != std::string::npos);
    stream.set_video(AV_CODEC_ID_H264, 1280, 720);
    stream.par->profile = AV_PROFILE_H264_STEREO_HIGH;
    av_dict_set(&stream.stream.metadata, "stereo_mode", "mvc_lr", 0);
    CHECK(lavf_get_stream_description(&stream.stream, false).find("lr") != std::string::npos);
    av_dict_set(&stream.stream.metadata, "stereo_mode", "mvc_rl", 0);
    CHECK(lavf_get_stream_description(&stream.stream, false).find("rl") != std::string::npos);
    CHECK(lavf_get_stream_description(&stream.stream, true).find("EL: ") != std::string::npos);
    stream.stream.disposition |= AV_DISPOSITION_DEFAULT;
    CHECK(lavf_get_stream_description(&stream.stream, false).find("default") != std::string::npos);
    stream.set_audio(AV_CODEC_ID_FLAC, 2, 48000);
    stream.par->format = AV_SAMPLE_FMT_S16;
    CHECK(lavf_get_stream_description(&stream.stream, false).find("s16") != std::string::npos);
    stream.set_audio(AV_CODEC_ID_PCM_F32LE, 2, 48000);
    stream.par->format = AV_SAMPLE_FMT_FLT;
    CHECK(lavf_get_stream_description(&stream.stream, false).find("fp") != std::string::npos);
    stream.par->codec_type = AVMEDIA_TYPE_ATTACHMENT;
    CHECK(lavf_get_stream_description(&stream.stream, false).find("Unknown: Stream #") != std::string::npos);
    stream.set_video(AV_CODEC_ID_JPEG2000, 1280, 720);
    stream.par->profile = AV_PROFILE_JPEG2000_DCINEMA_2K;
    CHECK(get_codec_name(stream.par).find("2k") != std::string::npos);
    stream.par->codec_id = AV_CODEC_ID_NONE;
    stream.par->profile = AV_PROFILE_UNKNOWN;
    stream.par->codec_tag = MKTAG('A', 'B', 'C', 'D');
    CHECK(get_codec_name(stream.par).find("ABCD") != std::string::npos || get_codec_name(stream.par).find("0x") != std::string::npos);
    stream.set_video(AV_CODEC_ID_H264, 1280, 720);
    stream.par->profile = 100;
    stream.par->bit_rate = 2500000;
    av_dict_set(&stream.stream.metadata, "title", "Feature", 0);
    av_dict_set(&stream.stream.metadata, "language", "eng", 0);
    CHECK(lavf_get_stream_description(&stream.stream, false).find("Feature [eng]") != std::string::npos);
    CHECK(lavf_get_stream_description(&stream.stream, false).find("2500 kb/s") != std::string::npos);
    stream.par->codec_type = AVMEDIA_TYPE_SUBTITLE;
    stream.par->codec_id = AV_CODEC_ID_SUBRIP;
    stream.stream.disposition = AV_DISPOSITION_FORCED | AV_DISPOSITION_HEARING_IMPAIRED;
    CHECK(lavf_get_stream_description(&stream.stream, false).find("S: ") != std::string::npos);
    CHECK(lavf_get_stream_description(&stream.stream, false).find("forced") != std::string::npos);
    CHECK(lavf_get_stream_description(&stream.stream, false).find("hearing impaired") != std::string::npos);
    stream.stream.disposition = AV_DISPOSITION_VISUAL_IMPAIRED | LAVF_DISPOSITION_SUB_STREAM | LAVF_DISPOSITION_SECONDARY_AUDIO;
    CHECK(lavf_get_stream_description(&stream.stream, false).find("visual impaired") != std::string::npos);
    CHECK(lavf_get_stream_description(&stream.stream, false).find("sub") != std::string::npos);
    CHECK(lavf_get_stream_description(&stream.stream, false).find("secondary") != std::string::npos);

    stream.set_video(AV_CODEC_ID_H264, 1280, 720);
    stream.par->profile = AV_PROFILE_UNKNOWN;
    stream.par->level = AV_LEVEL_UNKNOWN;
    CHECK(get_codec_name(stream.par).find(" L") == std::string::npos);
    stream.par->profile = 100;
    stream.par->level = 1000;
    CHECK(get_codec_name(stream.par).find(" L") == std::string::npos);
    stream.set_video(AV_CODEC_ID_HEVC, 1280, 720);
    stream.par->profile = 1;
    stream.par->level = 1000;
    CHECK(get_codec_name(stream.par).find(" L") == std::string::npos);
    stream.set_video(AV_CODEC_ID_MPEG2VIDEO, 720, 576);
    CHECK(get_codec_name(stream.par).find("mpeg2") != std::string::npos);
    stream.set_audio(AV_CODEC_ID_AAC_LATM, 2, 48000);
    CHECK(get_codec_name(stream.par).find("aac (latm)") != std::string::npos);

    stream.set_video(AV_CODEC_ID_H264, 1280, 720);
    stream.par->profile = 100;
    stream.par->format = AV_PIX_FMT_YUV420P;
    av_dict_set(&stream.stream.metadata, "title", nullptr, 0);
    av_dict_set(&stream.stream.metadata, "language", "eng", 0);
    CHECK(lavf_get_stream_description(&stream.stream, false).find("[eng]") != std::string::npos);
    CHECK(lavf_get_stream_description(&stream.stream, false).find("1280x720") != std::string::npos);
    CHECK(lavf_get_stream_description(&stream.stream, false).find("yuv420p") != std::string::npos);
    av_dict_set(&stream.stream.metadata, "title", "Feature", 0);
    av_dict_set(&stream.stream.metadata, "language", "und", 0);
    CHECK(lavf_get_stream_description(&stream.stream, false).find("Feature (") != std::string::npos);
    av_dict_set(&stream.stream.metadata, "title", "", 0);
    CHECK(lavf_get_stream_description(&stream.stream, false).find("Feature") == std::string::npos);
    stream.set_audio(AV_CODEC_ID_PCM_S16LE, 2, 48000);
    stream.par->format = AV_SAMPLE_FMT_S16;
    stream.par->bit_rate = 0;
    CHECK(lavf_get_stream_description(&stream.stream, false).find("48000 Hz") != std::string::npos);
    CHECK(lavf_get_stream_description(&stream.stream, false).find("1536 kb/s") != std::string::npos);
    stream.set_audio(AV_CODEC_ID_DTS, 6, 48000);
    stream.par->profile = AV_PROFILE_DTS_HD_MA;
    stream.par->format = AV_SAMPLE_FMT_S32;
    stream.par->bits_per_raw_sample = 24;
    CHECK(lavf_get_stream_description(&stream.stream, false).find(", s24") != std::string::npos);
    stream.set_audio(AV_CODEC_ID_DTS, 6, 48000);
    stream.par->profile = AV_PROFILE_DTS;
    stream.par->format = AV_SAMPLE_FMT_S32;
    stream.par->bits_per_raw_sample = 24;
    CHECK(lavf_get_stream_description(&stream.stream, false).find(", s24") == std::string::npos);
    stream.set_audio(AV_CODEC_ID_AAC, 2, 48000);
    stream.par->profile = AV_PROFILE_AAC_LOW;
    stream.par->format = AV_SAMPLE_FMT_FLTP;
    CHECK(lavf_get_stream_description(&stream.stream, false).find(", s16") == std::string::npos);
    CHECK(lavf_get_stream_description(&stream.stream, false).find(", s24") == std::string::npos);
    CHECK(lavf_get_stream_description(&stream.stream, false).find(", fp") == std::string::npos);
    stream.par->codec_type = AVMEDIA_TYPE_SUBTITLE;
    stream.par->codec_id = AV_CODEC_ID_SUBRIP;
    av_dict_set(&stream.stream.metadata, "title", "Captions", 0);
    av_dict_set(&stream.stream.metadata, "language", "und", 0);
    CHECK(lavf_get_stream_description(&stream.stream, false).find("Captions (") != std::string::npos);
    av_dict_set(&stream.stream.metadata, "title", nullptr, 0);
    av_dict_set(&stream.stream.metadata, "language", "eng", 0);
    CHECK(lavf_get_stream_description(&stream.stream, false).find("[eng]") != std::string::npos);

    FakeContext ctx(2U);
    ctx.params[0U]->codec_id = AV_CODEC_ID_H264;
    ctx.params[0U]->width = 1920;
    ctx.params[0U]->height = 1080;
    ctx.params[1U]->codec_id = AV_CODEC_ID_H264_MVC;
    ctx.params[1U]->extradata = static_cast<std::uint8_t *>(av_mallocz(4U + AV_INPUT_BUFFER_PADDING_SIZE));
    ctx.params[1U]->extradata_size = 4;
    int base{ -1 };
    int ext{ -1 };
    CHECK(GetH264MVCStreamIndices(ctx.fmt, &base, &ext));
    CHECK_EQ(base, 0);
    CHECK_EQ(ext, 1);

    FakeContext ctx720(2U);
    ctx720.params[0U]->codec_id = AV_CODEC_ID_H264;
    ctx720.params[0U]->width = 1280;
    ctx720.params[0U]->height = 720;
    ctx720.params[1U]->codec_id = AV_CODEC_ID_H264_MVC;
    ctx720.params[1U]->extradata = static_cast<std::uint8_t *>(av_mallocz(4U + AV_INPUT_BUFFER_PADDING_SIZE));
    ctx720.params[1U]->extradata_size = 4;
    int base720{ -1 };
    int ext720{ -1 };
    CHECK(GetH264MVCStreamIndices(ctx720.fmt, &base720, &ext720));
    CHECK_EQ(base720, 0);
    CHECK_EQ(ext720, 1);
    av_freep(&ctx720.params[1U]->extradata);

    FakeContext mvcNoExtra(2U);
    mvcNoExtra.params[0U]->codec_id = AV_CODEC_ID_H264;
    mvcNoExtra.params[0U]->width = 1920;
    mvcNoExtra.params[0U]->height = 1080;
    mvcNoExtra.params[1U]->codec_id = AV_CODEC_ID_H264_MVC;
    mvcNoExtra.params[1U]->extradata_size = 0;
    int noExtraBase{ -1 };
    int noExtraExt{ -1 };
    CHECK(!GetH264MVCStreamIndices(mvcNoExtra.fmt, &noExtraBase, &noExtraExt));

    FakeContext dualMvc(3U);
    dualMvc.params[0U]->codec_id = AV_CODEC_ID_H264;
    dualMvc.params[0U]->width = 1920;
    dualMvc.params[0U]->height = 1080;
    dualMvc.params[1U]->codec_id = AV_CODEC_ID_H264_MVC;
    dualMvc.params[1U]->extradata = static_cast<std::uint8_t *>(av_mallocz(4U + AV_INPUT_BUFFER_PADDING_SIZE));
    dualMvc.params[1U]->extradata_size = 4;
    dualMvc.params[2U]->codec_id = AV_CODEC_ID_H264_MVC;
    dualMvc.params[2U]->extradata = static_cast<std::uint8_t *>(av_mallocz(4U + AV_INPUT_BUFFER_PADDING_SIZE));
    dualMvc.params[2U]->extradata_size = 4;
    int dualBase{ -1 };
    int dualExt{ -1 };
    CHECK(!GetH264MVCStreamIndices(dualMvc.fmt, &dualBase, &dualExt));
    av_freep(&dualMvc.params[1U]->extradata);
    av_freep(&dualMvc.params[2U]->extradata);

    FakeContext twoHdBases(3U);
    twoHdBases.params[0U]->codec_id = AV_CODEC_ID_H264;
    twoHdBases.params[0U]->width = 1920;
    twoHdBases.params[0U]->height = 1080;
    twoHdBases.params[1U]->codec_id = AV_CODEC_ID_H264;
    twoHdBases.params[1U]->width = 1280;
    twoHdBases.params[1U]->height = 720;
    twoHdBases.params[2U]->codec_id = AV_CODEC_ID_H264_MVC;
    twoHdBases.params[2U]->extradata = static_cast<std::uint8_t *>(av_mallocz(4U + AV_INPUT_BUFFER_PADDING_SIZE));
    twoHdBases.params[2U]->extradata_size = 4;
    int twoHdBaseIndex{ -1 };
    int twoHdExt{ -1 };
    CHECK(!GetH264MVCStreamIndices(twoHdBases.fmt, &twoHdBaseIndex, &twoHdExt));
    av_freep(&twoHdBases.params[2U]->extradata);

    FakeContext sdBase(2U);
    sdBase.params[0U]->codec_id = AV_CODEC_ID_H264;
    sdBase.params[0U]->width = 640;
    sdBase.params[0U]->height = 480;
    sdBase.params[1U]->codec_id = AV_CODEC_ID_H264_MVC;
    sdBase.params[1U]->extradata = static_cast<std::uint8_t *>(av_mallocz(4U + AV_INPUT_BUFFER_PADDING_SIZE));
    sdBase.params[1U]->extradata_size = 4;
    int sdBaseIndex{ -1 };
    int sdExt{ -1 };
    CHECK(!GetH264MVCStreamIndices(sdBase.fmt, &sdBaseIndex, &sdExt));
    av_freep(&sdBase.params[1U]->extradata);

    FakeContext baseOnly(1U);
    baseOnly.params[0U]->codec_id = AV_CODEC_ID_H264;
    baseOnly.params[0U]->width = 1920;
    baseOnly.params[0U]->height = 1080;
    int onlyBase{ -1 };
    int onlyExt{ -1 };
    CHECK(!GetH264MVCStreamIndices(baseOnly.fmt, &onlyBase, &onlyExt));

    FakeContext mvcOnly(1U);
    mvcOnly.params[0U]->codec_id = AV_CODEC_ID_H264_MVC;
    mvcOnly.params[0U]->extradata = static_cast<std::uint8_t *>(av_mallocz(4U + AV_INPUT_BUFFER_PADDING_SIZE));
    mvcOnly.params[0U]->extradata_size = 4;
    int mvcOnlyBase{ -1 };
    int mvcOnlyExt{ -1 };
    CHECK(!GetH264MVCStreamIndices(mvcOnly.fmt, &mvcOnlyBase, &mvcOnlyExt));
    av_freep(&mvcOnly.params[0U]->extradata);

    FakeContext progBase(3U);
    progBase.params[0U]->codec_id = AV_CODEC_ID_H264;
    progBase.params[0U]->width = 1920;
    progBase.params[0U]->height = 1080;
    progBase.params[1U]->codec_id = AV_CODEC_ID_H264;
    progBase.params[1U]->width = 1280;
    progBase.params[1U]->height = 720;
    progBase.params[2U]->codec_id = AV_CODEC_ID_H264_MVC;
    progBase.params[2U]->extradata = static_cast<std::uint8_t *>(av_mallocz(4U + AV_INPUT_BUFFER_PADDING_SIZE));
    progBase.params[2U]->extradata_size = 4;
    AVProgram *program{ av_new_program(progBase.fmt, 1) };
    CHECK(program != nullptr);
    if (program)
    {
        av_program_add_stream_index(progBase.fmt, 1, 1);
    }
    int progBaseIndex{ -1 };
    int progExt{ -1 };
    CHECK(GetH264MVCStreamIndices(progBase.fmt, &progBaseIndex, &progExt));
    CHECK_EQ(progBaseIndex, 1);
    CHECK_EQ(progExt, 2);
    av_freep(&progBase.params[2U]->extradata);

    FakeContext keepProg(3U);
    keepProg.params[0U]->codec_id = AV_CODEC_ID_H264;
    keepProg.params[0U]->width = 1920;
    keepProg.params[0U]->height = 1080;
    keepProg.params[1U]->codec_id = AV_CODEC_ID_H264;
    keepProg.params[1U]->width = 1280;
    keepProg.params[1U]->height = 720;
    keepProg.params[2U]->codec_id = AV_CODEC_ID_H264_MVC;
    keepProg.params[2U]->extradata = static_cast<std::uint8_t *>(av_mallocz(4U + AV_INPUT_BUFFER_PADDING_SIZE));
    keepProg.params[2U]->extradata_size = 4;
    AVProgram *keepProgram{ av_new_program(keepProg.fmt, 1) };
    CHECK(keepProgram != nullptr);
    if (keepProgram)
    {
        av_program_add_stream_index(keepProg.fmt, 1, 0);
    }
    int keepBase{ -1 };
    int keepExt{ -1 };
    CHECK(GetH264MVCStreamIndices(keepProg.fmt, &keepBase, &keepExt));
    CHECK_EQ(keepBase, 0);
    CHECK_EQ(keepExt, 2);
    av_freep(&keepProg.params[2U]->extradata);

    FakeContext bothProg(3U);
    bothProg.params[0U]->codec_id = AV_CODEC_ID_H264;
    bothProg.params[0U]->width = 1920;
    bothProg.params[0U]->height = 1080;
    bothProg.params[1U]->codec_id = AV_CODEC_ID_H264;
    bothProg.params[1U]->width = 1280;
    bothProg.params[1U]->height = 720;
    bothProg.params[2U]->codec_id = AV_CODEC_ID_H264_MVC;
    bothProg.params[2U]->extradata = static_cast<std::uint8_t *>(av_mallocz(4U + AV_INPUT_BUFFER_PADDING_SIZE));
    bothProg.params[2U]->extradata_size = 4;
    AVProgram *firstProgram{ av_new_program(bothProg.fmt, 1) };
    AVProgram *secondProgram{ av_new_program(bothProg.fmt, 2) };
    CHECK(firstProgram != nullptr);
    CHECK(secondProgram != nullptr);
    if (firstProgram)
    {
        av_program_add_stream_index(bothProg.fmt, 1, 0);
    }
    if (secondProgram)
    {
        av_program_add_stream_index(bothProg.fmt, 2, 1);
    }
    int bothBase{ -1 };
    int bothExt{ -1 };
    CHECK(!GetH264MVCStreamIndices(bothProg.fmt, &bothBase, &bothExt));
    av_freep(&bothProg.params[2U]->extradata);

    AVInputFormat fmt{};
    const char *name{ nullptr };
    const char *desc{ nullptr };
    fmt.name = "matroska,webm";
    fmt.long_name = "Matroska";
    lavf_get_iformat_infos(&fmt, &name, &desc);
    CHECK(std::strcmp(name, "matroska") == 0);
    fmt.name = "mov,mp4,m4a,3gp,3g2,mj2";
    lavf_get_iformat_infos(&fmt, &name, &desc);
    CHECK(std::strcmp(name, "mp4") == 0);
    fmt.name = "h264";
    lavf_get_iformat_infos(&fmt, &name, &desc);
    CHECK(std::strcmp(name, "rawvideo") == 0);
    fmt.name = "s16le";
    lavf_get_iformat_infos(&fmt, &name, &desc);
    CHECK(std::strcmp(name, "rawaudio") == 0);
    fmt.name = "ffm";
    lavf_get_iformat_infos(&fmt, &name, &desc);
    CHECK(name == nullptr);
    fmt.name = "unknownfmt";
    fmt.long_name = "Unknown";
    lavf_get_iformat_infos(&fmt, &name, &desc);
    CHECK(std::strcmp(name, "unknownfmt") == 0);

    BYTE src[64U];
    BYTE dst[64U];
    for (int i{ 0 }; i < 64; ++i)
    {
        src[i] = static_cast<BYTE>(i);
    }
    CHECK(gpu_memcpy(dst, src, 64) == dst);
    CHECK_BYTES(dst, src, 64);
    CHECK(gpu_memcpy(dst + 1, src + 1, 16) == dst + 1);
    CHECK(gpu_memcpy(nullptr, src, 8) == nullptr);

    srand_sse(1);
    alignas(16) int r1[4U]{};
    alignas(16) int r2[4U]{};
    rand_sse(r1);
    srand_sse(1);
    rand_sse(r2);
    CHECK_EQ(r1[0U], r2[0U]);
}

LAV_TEST(css, table_crypto)
{
    unsigned char challenge[10U]{ 1, 2, 3, 4, 5, 6, 7, 8, 9, 10 };
    unsigned char key1[5U]{};
    unsigned char key2[5U]{};
    unsigned char bus[5U]{};
    CSSkey1(0, challenge, key1);
    CSSkey2(0, challenge, key2);
    CSSbuskey(0, challenge, bus);
    unsigned char dkey[5U]{};
    CSSdisckey(dkey, g_PlayerKeys[0U].data());
    unsigned char tkey[10U]{};
    tkey[0U] = 1;
    CSStitlekey(tkey, dkey);

    std::vector<unsigned char> sector(2048U, 0x5A);
    std::vector<unsigned char> before{ sector };
    CSSdescramble(sector.data(), tkey);
    CHECK(sector != before);
    CHECK(std::equal(sector.begin(), sector.begin() + 0x80, before.begin()));
    std::vector<unsigned char> once{ sector };
    CSSdescramble(sector.data(), tkey);
    CHECK(sector != once);
    CHECK(std::equal(sector.begin(), sector.begin() + 0x80, before.begin()));

    TestDeCSSPinHelper css;
    CMediaType packMt;
    packMt.majortype = MEDIATYPE_MPEG2_PACK;
    packMt.subtype = MEDIASUBTYPE_MPEG2_VIDEO;
    css.SetCSSMediaType(&packMt);
    std::vector<BYTE> packed{ 0x00, 0x00, 0x01, 0xBA, 0x44, 0x00, 0x04, 0x00, 0x04, 0x01, 0x00, 0x00, 0x03, 0xF8, 0x00,
                              0x00, 0x01, 0xE0, 0x00, 0x08, 0x80, 0x00, 0x00, 0xAB, 0xCD };
    BYTE *packPtr{ packed.data() };
    long packLen{ static_cast<long>(packed.size()) };
    css.StripPacket(packPtr, packLen);
    CHECK_EQ(packLen, 2);
    CHECK_EQ(packPtr[0U], 0xAB);
    CHECK_EQ(packPtr[1U], 0xCD);

    CMediaType pesMt;
    pesMt.majortype = MEDIATYPE_MPEG2_PES;
    pesMt.subtype = MEDIASUBTYPE_MPEG2_VIDEO;
    css.SetCSSMediaType(&pesMt);
    std::vector<BYTE> pes{ 0x00, 0x00, 0x01, 0xE0, 0x00, 0x08, 0x80, 0x00, 0x00, 0x11, 0x22 };
    BYTE *pesPtr{ pes.data() };
    long pesLen{ static_cast<long>(pes.size()) };
    css.StripPacket(pesPtr, pesLen);
    CHECK_EQ(pesLen, 2);
    CHECK_EQ(pesPtr[0U], 0x11);
    CHECK_EQ(pesPtr[1U], 0x22);

    CMediaType ac3Mt;
    ac3Mt.majortype = MEDIATYPE_MPEG2_PES;
    ac3Mt.subtype = MEDIASUBTYPE_DOLBY_AC3;
    css.SetCSSMediaType(&ac3Mt);
    std::vector<BYTE> ac3{ 0x00, 0x00, 0x01, 0xBD, 0x00, 0x0C, 0x80, 0x00, 0x00, 0x80, 0x00, 0x00, 0x00, 0x33, 0x44 };
    BYTE *ac3Ptr{ ac3.data() };
    long ac3Len{ static_cast<long>(ac3.size()) };
    css.StripPacket(ac3Ptr, ac3Len);
    CHECK_EQ(ac3Len, 2);
    CHECK_EQ(ac3Ptr[0U], 0x33);
    CHECK_EQ(ac3Ptr[1U], 0x44);

    unsigned char challenge2[10U]{ 10, 9, 8, 7, 6, 5, 4, 3, 2, 1 };
    unsigned char key1b[5U]{};
    unsigned char key2b[5U]{};
    CSSkey1(1, challenge2, key1b);
    CSSkey2(1, challenge2, key2b);
    CHECK((key1b[0U] != key1[0U]) || (key1b[1U] != key1[1U]) || (key1b[2U] != key1[2U]));
}

LAV_TEST(css, leftover_decrypt_strip_and_helpers)
{
    TestDeCSSPinHelper css;
    HRESULT phr{ S_OK };
    StubAllocator alloc(&phr);
    std::vector<BYTE> sector(2048U, 0x5A);
    sector[0x14U] = 0x30;
    std::vector<BYTE> before{ sector };
    TestMediaSampleSideData sample(&alloc, &phr, sector.data(), 2048);
    CMediaType enc;
    enc.majortype = MEDIATYPE_DVD_ENCRYPTED_PACK;
    enc.subtype = MEDIASUBTYPE_MPEG2_VIDEO;
    css.SetCSSMediaType(&enc);
    css.Decrypt(&sample);
    CHECK_EQ(sector[0x14U] & 0x30, 0);
    CHECK(sector != before);

    std::vector<BYTE> clearSector(2048U, 0x00);
    std::vector<BYTE> clearBefore{ clearSector };
    TestMediaSampleSideData clearSample(&alloc, &phr, clearSector.data(), 2048);
    css.Decrypt(&clearSample);
    CHECK(clearSector == clearBefore);

    CMediaType mpegAudioMt;
    mpegAudioMt.majortype = MEDIATYPE_MPEG2_PES;
    mpegAudioMt.subtype = MEDIASUBTYPE_MPEG2_AUDIO;
    css.SetCSSMediaType(&mpegAudioMt);
    std::vector<BYTE> mpegAudio{ 0x00, 0x00, 0x01, 0xC0, 0x00, 0x08, 0x80, 0x00, 0x00, 0x21, 0x22 };
    BYTE *mpegAudioPtr{ mpegAudio.data() };
    long mpegAudioLen{ static_cast<long>(mpegAudio.size()) };
    css.StripPacket(mpegAudioPtr, mpegAudioLen);
    CHECK_EQ(mpegAudioLen, 2);
    CHECK_EQ(mpegAudioPtr[0U], 0x21);

    CMediaType pesMt;
    pesMt.majortype = MEDIATYPE_MPEG2_PES;
    pesMt.subtype = MEDIASUBTYPE_MPEG2_VIDEO;
    css.SetCSSMediaType(&pesMt);
    std::vector<BYTE> stuffedPes{ 0x00, 0x00, 0x01, 0xE0, 0x00, 0x0A, 0xFF, 0xFF, 0x80, 0x00, 0x00, 0x31, 0x32 };
    BYTE *stuffedPesPtr{ stuffedPes.data() };
    long stuffedPesLen{ static_cast<long>(stuffedPes.size()) };
    css.StripPacket(stuffedPesPtr, stuffedPesLen);
    CHECK_EQ(stuffedPesLen, 2);
    CHECK_EQ(stuffedPesPtr[0U], 0x31);

    CMediaType lpcmMt;
    lpcmMt.majortype = MEDIATYPE_MPEG2_PES;
    lpcmMt.subtype = MEDIASUBTYPE_DVD_LPCM_AUDIO;
    css.SetCSSMediaType(&lpcmMt);
    std::vector<BYTE> lpcm{ 0x00, 0x00, 0x01, 0xBD, 0x00, 0x0E, 0x80, 0x00, 0x00, 0xA0, 0x00, 0x00, 0x00, 0x00, 0x00,
                            0x00, 0x11, 0x22 };
    BYTE *lpcmPtr{ lpcm.data() };
    long lpcmLen{ static_cast<long>(lpcm.size()) };
    css.StripPacket(lpcmPtr, lpcmLen);
    CHECK_EQ(lpcmLen, 2);
    CHECK_EQ(lpcmPtr[0U], 0x11);
    CHECK_EQ(lpcmPtr[1U], 0x22);

    CMediaType dtsMt;
    dtsMt.majortype = MEDIATYPE_MPEG2_PES;
    dtsMt.subtype = MEDIASUBTYPE_DTS;
    css.SetCSSMediaType(&dtsMt);
    std::vector<BYTE> dts{ 0x00, 0x00, 0x01, 0xBD, 0x00, 0x0B, 0x80, 0x00, 0x00, 0x88, 0x00, 0x00, 0x00, 0x33, 0x44 };
    BYTE *dtsPtr{ dts.data() };
    long dtsLen{ static_cast<long>(dts.size()) };
    css.StripPacket(dtsPtr, dtsLen);
    CHECK_EQ(dtsLen, 2);
    CHECK_EQ(dtsPtr[0U], 0x33);

    CMediaType mpeg1Mt;
    mpeg1Mt.majortype = MEDIATYPE_MPEG2_PES;
    mpeg1Mt.subtype = MEDIASUBTYPE_MPEG2_VIDEO;
    css.SetCSSMediaType(&mpeg1Mt);
    std::vector<BYTE> mpeg1{ 0x00, 0x00, 0x01, 0xE0, 0x00, 0x05, 0x40, 0x00, 0x0F, 0x55, 0x66 };
    BYTE *mpeg1Ptr{ mpeg1.data() };
    long mpeg1Len{ static_cast<long>(mpeg1.size()) };
    css.StripPacket(mpeg1Ptr, mpeg1Len);
    CHECK_EQ(mpeg1Len, 2);
    CHECK_EQ(mpeg1Ptr[0U], 0x55);

    std::vector<BYTE> pesClip{ 0x00, 0x00, 0x01, 0xE0, 0x00, 0x05, 0x80, 0x00, 0x00, 0x11, 0x22, 0xAA, 0xBB, 0xCC };
    BYTE *pesClipPtr{ pesClip.data() };
    long pesClipLen{ static_cast<long>(pesClip.size()) };
    css.SetCSSMediaType(&pesMt);
    css.StripPacket(pesClipPtr, pesClipLen);
    CHECK_EQ(pesClipLen, 2);
    CHECK_EQ(pesClipPtr[0U], 0x11);
    CHECK_EQ(pesClipPtr[1U], 0x22);

    std::vector<BYTE> mpeg1Pts{ 0x00, 0x00, 0x01, 0xE0, 0x00, 0x07, 0x20, 0x00, 0x00, 0x00, 0x00, 0x31, 0x32 };
    BYTE *mpeg1PtsPtr{ mpeg1Pts.data() };
    long mpeg1PtsLen{ static_cast<long>(mpeg1Pts.size()) };
    css.SetCSSMediaType(&mpeg1Mt);
    css.StripPacket(mpeg1PtsPtr, mpeg1PtsLen);
    CHECK_EQ(mpeg1PtsLen, 2);
    CHECK_EQ(mpeg1PtsPtr[0U], 0x31);

    std::vector<BYTE> mpeg1Both{ 0x00, 0x00, 0x01, 0xE0, 0x00, 0x0C, 0x30, 0x00, 0x00, 0x00, 0x00, 0x10, 0x00, 0x00,
                                 0x00, 0x00, 0x41, 0x42 };
    BYTE *mpeg1BothPtr{ mpeg1Both.data() };
    long mpeg1BothLen{ static_cast<long>(mpeg1Both.size()) };
    css.StripPacket(mpeg1BothPtr, mpeg1BothLen);
    CHECK_EQ(mpeg1BothLen, 2);
    CHECK_EQ(mpeg1BothPtr[0U], 0x41);

    std::vector<BYTE> shortEnc(1024U, 0x5A);
    shortEnc[0x14U] = 0x30;
    std::vector<BYTE> shortBefore{ shortEnc };
    TestMediaSampleSideData shortSample(&alloc, &phr, shortEnc.data(), 1024);
    css.SetCSSMediaType(&enc);
    css.Decrypt(&shortSample);
    CHECK(shortEnc == shortBefore);

    CMediaType packMt;
    packMt.majortype = MEDIATYPE_MPEG2_PACK;
    packMt.subtype = MEDIASUBTYPE_MPEG2_VIDEO;
    css.SetCSSMediaType(&packMt);
    std::vector<BYTE> stuffed{ 0x00, 0x00, 0x01, 0xBA, 0x44, 0x00, 0x04, 0x00, 0x04, 0x01, 0x00, 0x00, 0x03, 0xF9, 0xAA,
                               0x00, 0x00, 0x01, 0xE0, 0x00, 0x08, 0x80, 0x00, 0x00, 0x77, 0x88 };
    BYTE *stuffPtr{ stuffed.data() };
    long stuffLen{ static_cast<long>(stuffed.size()) };
    css.StripPacket(stuffPtr, stuffLen);
    CHECK_EQ(stuffLen, 2);
    CHECK_EQ(stuffPtr[0U], 0x77);

    std::vector<BYTE> shortPack{ 0x00, 0x00, 0x01, 0xBA, 0x00 };
    BYTE *shortPtr{ shortPack.data() };
    long shortLen{ static_cast<long>(shortPack.size()) };
    css.StripPacket(shortPtr, shortLen);
    CHECK_EQ(shortLen, 0);

    css.SetCSSMediaType(&mpeg1Mt);
    std::vector<BYTE> sys{ 0x00, 0x00, 0x01, 0xBB, 0x00, 0x06, 0x80, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0xE0,
                           0x00, 0x08, 0x80, 0x00, 0x00, 0x99, 0xAA };
    BYTE *sysPtr{ sys.data() };
    long sysLen{ static_cast<long>(sys.size()) };
    css.StripPacket(sysPtr, sysLen);
    CHECK_EQ(sysLen, 2);
    CHECK_EQ(sysPtr[0U], 0x99);

    AM_DVDCOPY_CHLGKEY challenge{};
    ULONG returned{ 0U };
    CHECK_EQ(css.Get(AM_KSPROPSETID_CopyProt, AM_PROPERTY_DVDCOPY_CHLG_KEY, nullptr, 0, &challenge, sizeof(challenge),
                     &returned),
             S_OK);
    for (int i{ 0 }; i < 10; ++i)
    {
        CHECK_EQ(challenge.ChlgKey[i], static_cast<BYTE>(9 - i));
    }
    CHECK_EQ(css.Set(AM_KSPROPSETID_CopyProt, AM_PROPERTY_DVDCOPY_CHLG_KEY, nullptr, 0, &challenge, sizeof(challenge)),
             S_OK);

    BSTR converted{ ConvertCharToBSTR("hi") };
    CHECK(converted != nullptr);
    if (converted)
    {
        CHECK(std::wstring(converted) == L"hi");
        SysFreeString(converted);
    }
    CHECK(ConvertCharToBSTR(nullptr) == nullptr);
    CHECK(ConvertCharToBSTR("") == nullptr);

    Packet pkt;
    const BYTE data[]{ 1, 2, 3, 4 };
    CHECK_EQ(pkt.SetData(data, 4), 0);
    CHECK(pkt.RemoveHead(5) < 0);
    CHECK(pkt.RemoveHead(-1) < 0);
    CHECK_EQ(pkt.SetDataSize(6), 0);
    CHECK_EQ(pkt.GetDataSize(), 6);
    CHECK_EQ(pkt.SetDataSize(2), 0);
    CHECK_EQ(pkt.GetDataSize(), 2);
    Packet dst;
    Packet src;
    src.SetData(data, 2);
    src.rtStop = 400000;
    src.bDiscontinuity = TRUE;
    CHECK(dst.CopyProperties(&src));
    CHECK_EQ(dst.rtStop, 400000);
    CHECK(dst.bDiscontinuity);
    CMediaType srcMt;
    srcMt.majortype = MEDIATYPE_Audio;
    srcMt.subtype = MEDIASUBTYPE_PCM;
    src.pmt = CreateMediaType(&srcMt);
    CMediaType oldMt;
    oldMt.majortype = MEDIATYPE_Video;
    dst.pmt = CreateMediaType(&oldMt);
    CHECK(dst.CopyProperties(&src));
    CHECK(dst.pmt != nullptr);
    if (dst.pmt)
    {
        CHECK(dst.pmt->majortype == MEDIATYPE_Audio);
    }

    AVPacket *cleared{ av_packet_alloc() };
    CHECK_EQ(av_new_packet(cleared, 4), 0);
    const MediaSideDataFFMpeg *none{ nullptr };
    CopyMediaSideDataFF(cleared, &none);
    CHECK_EQ(cleared->side_data_elems, 0);
    CopyMediaSideDataFF(cleared, nullptr);
    CHECK_EQ(cleared->side_data_elems, 0);
    av_packet_free(&cleared);

    BYTE gpuSrc[256U];
    BYTE gpuDst[256U];
    for (int i{ 0 }; i < 256; ++i)
    {
        gpuSrc[i] = static_cast<BYTE>(i);
    }
    CHECK(gpu_memcpy(gpuDst, gpuSrc, 256) == gpuDst);
    CHECK_BYTES(gpuDst, gpuSrc, 256);

    CCueSheet performer;
    CHECK_EQ(performer.Parse("PERFORMER \"A\\\"B\"\nFILE \"a.wav\" WAVE\n  TRACK 01 AUDIO\n    INDEX 01 00:00:01\n"), S_OK);
    CHECK(performer.m_Performer.find("A\"B") != std::string::npos || performer.m_Performer.find("A\\\"B") != std::string::npos
          || !performer.m_Performer.empty());
    CCueSheet untitled;
    CHECK_EQ(untitled.Parse("FILE \"a.wav\" WAVE\n  TRACK 01 AUDIO\n    INDEX 00 00:00:03\n"), S_OK);
    CHECK_EQ(untitled.m_Tracks.front().Time, (3LL * 10000000LL) / 75LL);
    CCueSheet performerTrack;
    CHECK_EQ(performerTrack.Parse("FILE \"a.wav\" WAVE\n  TRACK 01 AUDIO\n    PERFORMER \"Band\"\n    INDEX 01 00:00:00\n"),
             S_OK);
    CHECK(performerTrack.m_Tracks.front().Performer == "Band");
    CCueSheet indexTwo;
    CHECK_EQ(indexTwo.Parse("FILE \"a.wav\" WAVE\n  TRACK 01 AUDIO\n    INDEX 01 00:00:00\n    INDEX 02 00:01:00\n"), S_OK);
    CHECK_EQ(indexTwo.m_Tracks.front().Time, 0);
    CCueSheet lower;
    CHECK_EQ(lower.Parse("file \"a.wav\" WAVE\n  track 01 AUDIO\n    index 01 00:00:02\n"), S_OK);
    CHECK_EQ(lower.m_Tracks.size(), 1U);
    CHECK_EQ(lower.m_Tracks.front().Time, (2LL * 10000000LL) / 75LL);

    CHECK(ISO6392To6391("fra") == "fr" || ISO6392To6391("fre") == "fr");
    CHECK(ProbeForISO6392("fre") == "fre" || ProbeForISO6392("fra") == "fra" || ProbeForISO6392("fra") == "fre");

    LAVFrame srcFrame{};
    srcFrame.width = 33;
    srcFrame.height = 17;
    srcFrame.format = LAVPixFmt_YUV420;
    srcFrame.bpp = 8;
    CHECK_EQ(AllocLAVFrameBuffers(&srcFrame), S_OK);
    CHECK(ValidateLAVFrameBuffers(&srcFrame));
    BYTE *side{ AddLAVFrameSideData(&srcFrame, IID_MediaSideDataHDR, 8) };
    CHECK(side != nullptr);
    if (side)
    {
        side[0U] = 9;
    }
    LAVFrame *copied{ nullptr };
    CHECK_EQ(CopyLAVFrame(&srcFrame, &copied), S_OK);
    CHECK(copied != nullptr);
    if (copied)
    {
        CHECK_EQ(copied->side_data_count, 1);
        CHECK_EQ(copied->data[0U][0U], srcFrame.data[0U][0U]);
        FreeLAVFrameBuffers(copied);
        CoTaskMemFree(copied);
    }
    FreeLAVFrameBuffers(&srcFrame);

    DXVA2_ExtendedFormat range{};
    fillDXVAExtFormat(range, 1, AVCOL_PRI_BT709, AVCOL_SPC_BT709, AVCOL_TRC_BT709);
    CHECK_EQ(range.NominalRange, DXVA2_NominalRange_0_255);

    std::uint32_t state{ 0xFFFFFFFFU };
    const std::uint8_t eos[]{ 0x00, 0x00, 0x01, 0xB7, 0x11 };
    const std::uint8_t *pos{ nullptr };
    CHECK(CheckForSequenceMarkers(AV_CODEC_ID_MPEG2VIDEO, eos, 5, &state, &pos) & STATE_EOS_FOUND);
    CHECK(pos != nullptr);

    DXVA2_ExtendedFormat chroma{};
    fillDXVAExtFormat(chroma, 0, AVCOL_PRI_BT709, AVCOL_SPC_BT709, AVCOL_TRC_BT709, AVCHROMA_LOC_LEFT);
    CHECK_EQ(chroma.VideoChromaSubsampling, DXVA2_VideoChromaSubsampling_MPEG2);
    fillDXVAExtFormat(chroma, 0, AVCOL_PRI_BT709, AVCOL_SPC_BT709, AVCOL_TRC_BT709, AVCHROMA_LOC_CENTER);
    CHECK_EQ(chroma.VideoChromaSubsampling, DXVA2_VideoChromaSubsampling_MPEG1);
    fillDXVAExtFormat(chroma, 0, AVCOL_PRI_BT709, AVCOL_SPC_BT709, AVCOL_TRC_BT709, AVCHROMA_LOC_TOPLEFT);
    CHECK_EQ(chroma.VideoChromaSubsampling, DXVA2_VideoChromaSubsampling_Cosited);

    CHECK_EQ(CheckForSequenceMarkers(AV_CODEC_ID_MPEG2VIDEO, nullptr, 4, &state), 0);
    CHECK_EQ(CheckForSequenceMarkers(AV_CODEC_ID_MPEG2VIDEO, eos, 0, &state), 0);
    state = 0xFFFFFFFFU;
    const std::uint8_t gopThenEos[]{ 0x00, 0x00, 0x01, 0xB8, 0x00, 0x00, 0x00, 0x01, 0xB7 };
    const int both{ CheckForSequenceMarkers(AV_CODEC_ID_MPEG2VIDEO, gopThenEos, 9, &state, &pos) };
    CHECK(both & STATE_GOP_FOUND);
    CHECK(both & STATE_EOS_FOUND);

    CHECK(ISO6391To6392("he") == "heb");
    CHECK(ISO6391To6392("id") == "ind");
    CHECK(ISO6391ToLanguage("gd") == "Gaelic");
    CHECK(ISO6391To6392("EN") == "eng");
    CHECK(ISO6392ToLanguage("ENG").find("English") != std::string::npos);

    BSTR invalidUtf{ ConvertCharToBSTR("\xFF") };
    CHECK(invalidUtf != nullptr);
    if (invalidUtf)
    {
        SysFreeString(invalidUtf);
    }
    WCHAR wideInvalid[8U]{};
    CHECK(SafeMultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, "\xFF", 1, wideInvalid, 8) > 0);

    LPWSTR wideName{ CoTaskGetWideCharFromMultiByte(CP_UTF8, 0, "Unit", -1) };
    CHECK(wideName != nullptr);
    if (wideName)
    {
        CHECK(std::wstring(wideName) == L"Unit");
        LPSTR narrowName{ CoTaskGetMultiByteFromWideChar(CP_UTF8, 0, wideName, -1) };
        CHECK(narrowName != nullptr);
        if (narrowName)
        {
            CHECK(std::string(narrowName) == "Unit");
            CoTaskMemFree(narrowName);
        }
        CoTaskMemFree(wideName);
    }
}

LAV_TEST(css, handshake_and_title_key)
{
    TestDeCSSPinHelper css;
    AM_DVDCOPY_CHLGKEY host{};
    ULONG returned{ 0U };
    CHECK_EQ(css.Get(AM_KSPROPSETID_CopyProt, AM_PROPERTY_DVDCOPY_CHLG_KEY, nullptr, 0, &host, sizeof(host), &returned),
             S_OK);
    unsigned char challenge[10U]{};
    for (int i{ 0 }; i < 10; ++i)
    {
        challenge[i] = host.ChlgKey[9 - i];
    }
    unsigned char key1[5U]{};
    CSSkey1(5, challenge, key1);
    AM_DVDCOPY_BUSKEY dvdKey1{};
    for (int i{ 0 }; i < 5; ++i)
    {
        dvdKey1.BusKey[4 - i] = key1[i];
    }
    CHECK_EQ(css.Set(AM_KSPROPSETID_CopyProt, AM_PROPERTY_DVDCOPY_DVD_KEY1, nullptr, 0, &dvdKey1, sizeof(dvdKey1)), S_OK);

    unsigned char driveNonce[10U]{ 3, 1, 4, 1, 5, 9, 2, 6, 5, 3 };
    AM_DVDCOPY_CHLGKEY drive{};
    for (int i{ 0 }; i < 10; ++i)
    {
        drive.ChlgKey[9 - i] = driveNonce[i];
    }
    CHECK_EQ(css.Set(AM_KSPROPSETID_CopyProt, AM_PROPERTY_DVDCOPY_CHLG_KEY, nullptr, 0, &drive, sizeof(drive)), S_OK);
    AM_DVDCOPY_BUSKEY decKey2{};
    CHECK_EQ(css.Get(AM_KSPROPSETID_CopyProt, AM_PROPERTY_DVDCOPY_DEC_KEY2, nullptr, 0, &decKey2, sizeof(decKey2),
                     &returned),
             S_OK);
    unsigned char key2[5U]{};
    CSSkey2(5, driveNonce, key2);
    unsigned char gotKey2[5U]{};
    for (int i{ 0 }; i < 5; ++i)
    {
        gotKey2[i] = decKey2.BusKey[4 - i];
    }
    CHECK_BYTES(gotKey2, key2, 5);

    int variant{ -1 };
    unsigned char busKey[10U]{};
    for (int i{ 0 }; i < 5; ++i)
    {
        busKey[i] = dvdKey1.BusKey[4 - i];
    }
    unsigned char tmpKey[5U]{};
    for (int i{ 31 }; i >= 0; --i)
    {
        CSSkey1(i, challenge, tmpKey);
        if (std::memcmp(tmpKey, busKey, 5) == 0)
        {
            variant = i;
        }
    }
    CHECK(variant >= 0);
    CSSkey2(variant, driveNonce, busKey + 5);
    unsigned char keyCheck[5U]{};
    CSSbuskey(variant, busKey, keyCheck);

    const unsigned char encDisc[5U]{ 0x78, 0xE8, 0x5F, 0x8C, 0x59 };
    const unsigned char encHash[5U]{ 0x09, 0x52, 0x12, 0x10, 0xA8 };
    AM_DVDCOPY_DISCKEY enc{};
    for (int i{ 0 }; i < 5; ++i)
    {
        enc.DiscKey[i] = static_cast<BYTE>(encHash[i] ^ keyCheck[4 - i]);
        enc.DiscKey[5 + i] = static_cast<BYTE>(encDisc[i] ^ keyCheck[4 - i]);
    }
    CHECK_EQ(css.Set(AM_KSPROPSETID_CopyProt, AM_PROPERTY_DVDCOPY_DISC_KEY, nullptr, 0, &enc, sizeof(enc)), S_OK);

    AM_DVDCOPY_TITLEKEY title{};
    title.TitleKey[0U] = 9;
    title.TitleKey[1U] = 8;
    title.TitleKey[2U] = 7;
    title.TitleKey[3U] = 6;
    title.TitleKey[4U] = 5;
    CHECK_EQ(css.Set(AM_KSPROPSETID_CopyProt, AM_PROPERTY_DVDCOPY_TITLE_KEY, nullptr, 0, &title, sizeof(title)), S_OK);
}
