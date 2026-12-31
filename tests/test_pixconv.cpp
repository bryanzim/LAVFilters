#include "harness.h"

#include "prefix.h"
#include "UnitStubs.h"

extern "C"
{
#include <libswscale/swscale.h>
}

#include "ILAVDecoder.h"
#include "LAVPixFmtConverter.h"
#include "Media.h"
#include "moreuuids.h"

#include <cstdint>
#include <cstring>
#include <vector>

namespace
{
bool unit_direct_lock(LAVFrame *frame, LAVDirectBuffer *buffer)
{
    for (std::size_t plane{ 0U }; plane < 4U; ++plane)
    {
        buffer->data[plane] = frame->data[plane];
        buffer->stride[plane] = frame->stride[plane];
    }
    buffer->Width = static_cast<UINT>(frame->width);
    buffer->Height = static_cast<UINT>(frame->height);
    return true;
}

void unit_direct_unlock([[maybe_unused]] LAVFrame *frame)
{
}
}

namespace
{
LAVFrame make_yuv420(const int width, const int height, const BYTE y, const BYTE u, const BYTE v)
{
    LAVFrame frame{};
    frame.width = width;
    frame.height = height;
    frame.format = LAVPixFmt_YUV420;
    frame.bpp = 8;
    AllocLAVFrameBuffers(&frame);
    for (int row{ 0 }; row < height; ++row)
    {
        std::memset(frame.data[0U] + (row * frame.stride[0U]), y, static_cast<std::size_t>(width));
    }
    for (int row{ 0 }; row < (height / 2); ++row)
    {
        std::memset(frame.data[1U] + (row * frame.stride[1U]), u, static_cast<std::size_t>(width / 2));
        std::memset(frame.data[2U] + (row * frame.stride[2U]), v, static_cast<std::size_t>(width / 2));
    }
    return frame;
}

std::uint8_t *aligned_buffer(const std::size_t size)
{
    return static_cast<std::uint8_t *>(_aligned_malloc(size + 64U, 32));
}
}

LAV_TEST(pixconv, convert_paths)
{
    StubVideoSettings settings;
    CLAVPixFmtConverter conv;
    conv.SetSettings(&settings);

    CHECK_EQ(conv.GetOutputBySubtype(&MEDIASUBTYPE_YV12), LAVOutPixFmt_YV12);
    CHECK_EQ(conv.GetOutputBySubtype(&MEDIASUBTYPE_NV12), LAVOutPixFmt_NV12);
    CHECK_EQ(conv.GetOutputBySubtype(&GUID_NULL), LAVOutPixFmt_None);
    CHECK(conv.GetImageSize(64, 48, LAVOutPixFmt_YV12) == ((64 * 48 * 12) >> 3));
    CHECK(conv.GetImageSize(64, 48, LAVOutPixFmt_NV12) == ((64 * 48 * 12) >> 3));
    CHECK(conv.GetImageSize(64, 48, LAVOutPixFmt_YUY2) == static_cast<DWORD>(64 * 48 * 2));
    CHECK(conv.GetImageSize(64, 48, LAVOutPixFmt_RGB32) == static_cast<DWORD>(64 * 48 * 4));

    LAVFrame src{ make_yuv420(64, 48, 80, 90, 160) };
    const BYTE *planes[4U]{ src.data[0U], src.data[1U], src.data[2U], nullptr };
    const std::ptrdiff_t strides[4U]{ src.stride[0U], src.stride[1U], src.stride[2U], 0 };

    conv.SetInputFmt(LAVPixFmt_YUV420, 8);
    conv.SetOutputPixFmt(LAVOutPixFmt_YV12);
    const DWORD yv12_size{ conv.GetImageSize(64, 48, LAVOutPixFmt_YV12) };
    std::uint8_t *yv12{ aligned_buffer(yv12_size) };
    CHECK_EQ(conv.Convert(planes, strides, yv12, 64, 48, 64, 48), S_OK);
    CHECK_EQ(yv12[0U], 80);
    CHECK_EQ(yv12[64U * 48U], 160);
    _aligned_free(yv12);

    conv.SetOutputPixFmt(LAVOutPixFmt_NV12);
    const DWORD nv12_size{ conv.GetImageSize(64, 48, LAVOutPixFmt_NV12) };
    std::uint8_t *nv12{ aligned_buffer(nv12_size) };
    CHECK_EQ(conv.Convert(planes, strides, nv12, 64, 48, 64, 48), S_OK);
    CHECK_EQ(nv12[0U], 80);
    CHECK_EQ(nv12[64U * 48U], 90);
    CHECK_EQ(nv12[(64U * 48U) + 1U], 160);
    _aligned_free(nv12);

    conv.SetOutputPixFmt(LAVOutPixFmt_YUY2);
    const DWORD yuy2_size{ conv.GetImageSize(64, 48, LAVOutPixFmt_YUY2) };
    std::uint8_t *yuy2{ aligned_buffer(yuy2_size) };
    CHECK_EQ(conv.Convert(planes, strides, yuy2, 64, 48, 64, 48), S_OK);
    CHECK_EQ(yuy2[0U], 80);
    _aligned_free(yuy2);

    conv.SetColorProps(DXVA2_ExtendedFormat{}, 2);
    conv.SetOutputPixFmt(LAVOutPixFmt_RGB32);
    const DWORD rgb_size{ conv.GetImageSize(64, 48, LAVOutPixFmt_RGB32) };
    std::uint8_t *rgb{ aligned_buffer(rgb_size) };
    CHECK_EQ(conv.Convert(planes, strides, rgb, 64, 48, 64, 48), S_OK);
    CHECK((rgb[0U] != 0) || (rgb[1U] != 0) || (rgb[2U] != 0));
    _aligned_free(rgb);

    LAVFrame nvsrc{};
    nvsrc.width = 64;
    nvsrc.height = 48;
    nvsrc.format = LAVPixFmt_NV12;
    nvsrc.bpp = 8;
    AllocLAVFrameBuffers(&nvsrc);
    std::memset(nvsrc.data[0U], 70, static_cast<std::size_t>(nvsrc.stride[0U] * 48));
    for (int row{ 0 }; row < 24; ++row)
    {
        for (int col{ 0 }; col < 64; col += 2)
        {
            nvsrc.data[1U][(row * nvsrc.stride[1U]) + col] = 100;
            nvsrc.data[1U][(row * nvsrc.stride[1U]) + col + 1] = 140;
        }
    }
    const BYTE *nvplanes[4U]{ nvsrc.data[0U], nvsrc.data[1U], nullptr, nullptr };
    const std::ptrdiff_t nvstrides[4U]{ nvsrc.stride[0U], nvsrc.stride[1U], 0, 0 };
    conv.SetInputFmt(LAVPixFmt_NV12, 8);
    conv.SetOutputPixFmt(LAVOutPixFmt_NV12);
    std::uint8_t *nvdup{ aligned_buffer(nv12_size) };
    CHECK_EQ(conv.Convert(nvplanes, nvstrides, nvdup, 64, 48, 64, 48), S_OK);
    CHECK_EQ(nvdup[0U], 70);
    CHECK_EQ(nvdup[64U * 48U], 100);
    _aligned_free(nvdup);

    conv.SetOutputPixFmt(LAVOutPixFmt_YV12);
    std::uint8_t *nvyv{ aligned_buffer(yv12_size) };
    CHECK_EQ(conv.Convert(nvplanes, nvstrides, nvyv, 64, 48, 64, 48), S_OK);
    CHECK_EQ(nvyv[0U], 70);
    _aligned_free(nvyv);
    FreeLAVFrameBuffers(&nvsrc);

    LAVFrame p010{};
    p010.width = 64;
    p010.height = 48;
    p010.format = LAVPixFmt_P016;
    p010.bpp = 10;
    AllocLAVFrameBuffers(&p010);
    auto *y16{ reinterpret_cast<std::uint16_t *>(p010.data[0U]) };
    for (int i{ 0 }; i < (64 * 48); ++i)
    {
        y16[i] = static_cast<std::uint16_t>(200 << 6);
    }
    const BYTE *pplanes[4U]{ p010.data[0U], p010.data[1U], nullptr, nullptr };
    const std::ptrdiff_t pstrides[4U]{ p010.stride[0U], p010.stride[1U], 0, 0 };
    conv.SetInputFmt(LAVPixFmt_P016, 10);
    conv.SetOutputPixFmt(LAVOutPixFmt_NV12);
    std::uint8_t *pout{ aligned_buffer(nv12_size) };
    CHECK_EQ(conv.Convert(pplanes, pstrides, pout, 64, 48, 64, 48), S_OK);
    CHECK(pout[0U] > 0);
    _aligned_free(pout);
    FreeLAVFrameBuffers(&p010);

    FreeLAVFrameBuffers(&src);
}

LAV_TEST(pixconv, leftover_paths)
{
    StubVideoSettings settings;
    CLAVPixFmtConverter conv;
    conv.SetSettings(&settings);

    CHECK_EQ(conv.GetOutputBySubtype(&MEDIASUBTYPE_P010), LAVOutPixFmt_P010);
    CHECK_EQ(conv.GetOutputBySubtype(&MEDIASUBTYPE_RGB24), LAVOutPixFmt_RGB24);
    CHECK(conv.GetImageSize(64, 48, LAVOutPixFmt_P010) == ((64 * 48 * 24) >> 3));
    CHECK(conv.GetImageSize(64, 48, LAVOutPixFmt_RGB24) == static_cast<DWORD>(64 * 48 * 3));

    LAVFrame src{ make_yuv420(64, 48, 80, 90, 160) };
    const BYTE *planes[4U]{ src.data[0U], src.data[1U], src.data[2U], nullptr };
    const std::ptrdiff_t strides[4U]{ src.stride[0U], src.stride[1U], src.stride[2U], 0 };

    conv.SetColorProps(DXVA2_ExtendedFormat{}, 2);
    conv.SetInputFmt(LAVPixFmt_YUV420, 8);
    conv.SetOutputPixFmt(LAVOutPixFmt_RGB24);
    const DWORD rgb24_size{ conv.GetImageSize(64, 48, LAVOutPixFmt_RGB24) };
    std::uint8_t *rgb24{ aligned_buffer(rgb24_size) };
    CHECK_EQ(conv.Convert(planes, strides, rgb24, 64, 48, 64, 48), S_OK);
    CHECK((rgb24[0U] != 0) || (rgb24[1U] != 0) || (rgb24[2U] != 0));
    _aligned_free(rgb24);

    conv.SetOutputPixFmt(LAVOutPixFmt_NV12);
    const DWORD nv12_size{ conv.GetImageSize(64, 48, LAVOutPixFmt_NV12) };
    std::vector<std::uint8_t> unaligned(static_cast<std::size_t>(nv12_size) + 256U, 0);
    std::uint8_t *nv12{ unaligned.data() };
    CHECK_EQ(conv.Convert(planes, strides, nv12, 64, 48, 65, 48), S_OK);
    CHECK_EQ(nv12[0U], 80);
    CHECK_EQ(nv12[65U * 48U], 90);

    LAVFrame odd{ make_yuv420(63, 48, 77, 88, 150) };
    const BYTE *oddplanes[4U]{ odd.data[0U], odd.data[1U], odd.data[2U], nullptr };
    const std::ptrdiff_t oddstrides[4U]{ odd.stride[0U], odd.stride[1U], odd.stride[2U], 0 };
    conv.SetInputFmt(LAVPixFmt_YUV420, 8);
    conv.SetOutputPixFmt(LAVOutPixFmt_YV12);
    const DWORD odd_size{ conv.GetImageSize(64, 48, LAVOutPixFmt_YV12) };
    std::uint8_t *oddyv{ aligned_buffer(odd_size) };
    CHECK_EQ(conv.Convert(oddplanes, oddstrides, oddyv, 63, 48, 64, 48), S_OK);
    CHECK_EQ(oddyv[0U], 77);
    _aligned_free(oddyv);
    FreeLAVFrameBuffers(&odd);

    LAVFrame p016{};
    p016.width = 64;
    p016.height = 48;
    p016.format = LAVPixFmt_P016;
    p016.bpp = 10;
    AllocLAVFrameBuffers(&p016);
    auto *y16{ reinterpret_cast<std::uint16_t *>(p016.data[0U]) };
    for (int i{ 0 }; i < ((p016.stride[0U] / 2) * 48); ++i)
    {
        y16[i] = static_cast<std::uint16_t>(200 << 6);
    }
    const BYTE *pplanes[4U]{ p016.data[0U], p016.data[1U], nullptr, nullptr };
    const std::ptrdiff_t pstrides[4U]{ p016.stride[0U], p016.stride[1U], 0, 0 };
    conv.SetInputFmt(LAVPixFmt_P016, 10);
    conv.SetOutputPixFmt(LAVOutPixFmt_P010);
    const DWORD p010_size{ conv.GetImageSize(64, 48, LAVOutPixFmt_P010) };
    std::uint8_t *p010{ aligned_buffer(p010_size) };
    CHECK_EQ(conv.Convert(pplanes, pstrides, p010, 64, 48, 64, 48), S_OK);
    CHECK_EQ(reinterpret_cast<std::uint16_t *>(p010)[0U], static_cast<std::uint16_t>(200 << 6));
    _aligned_free(p010);
    FreeLAVFrameBuffers(&p016);

    LAVFrame yuv10{};
    yuv10.width = 64;
    yuv10.height = 48;
    yuv10.format = LAVPixFmt_YUV420bX;
    yuv10.bpp = 10;
    AllocLAVFrameBuffers(&yuv10);
    auto *y10{ reinterpret_cast<std::uint16_t *>(yuv10.data[0U]) };
    auto *u10{ reinterpret_cast<std::uint16_t *>(yuv10.data[1U]) };
    auto *v10{ reinterpret_cast<std::uint16_t *>(yuv10.data[2U]) };
    for (int i{ 0 }; i < ((yuv10.stride[0U] / 2) * 48); ++i)
    {
        y10[i] = 800;
    }
    for (int i{ 0 }; i < ((yuv10.stride[1U] / 2) * 24); ++i)
    {
        u10[i] = 400;
        v10[i] = 600;
    }
    const BYTE *bplanes[4U]{ yuv10.data[0U], yuv10.data[1U], yuv10.data[2U], nullptr };
    const std::ptrdiff_t bstrides[4U]{ yuv10.stride[0U], yuv10.stride[1U], yuv10.stride[2U], 0 };
    conv.SetInputFmt(LAVPixFmt_YUV420bX, 10);
    conv.SetOutputPixFmt(LAVOutPixFmt_P010);
    std::uint8_t *from10{ aligned_buffer(p010_size) };
    CHECK_EQ(conv.Convert(bplanes, bstrides, from10, 64, 48, 64, 48), S_OK);
    CHECK_EQ(reinterpret_cast<std::uint16_t *>(from10)[0U], static_cast<std::uint16_t>(800 << 6));
    _aligned_free(from10);

    conv.SetOutputPixFmt(LAVOutPixFmt_YV12);
    const DWORD yv12_size{ conv.GetImageSize(64, 48, LAVOutPixFmt_YV12) };
    std::uint8_t *dither{ aligned_buffer(yv12_size) };
    CHECK_EQ(conv.Convert(bplanes, bstrides, dither, 64, 48, 64, 48), S_OK);
    CHECK(dither[0U] > 150);
    CHECK(dither[0U] < 230);
    _aligned_free(dither);
    FreeLAVFrameBuffers(&yuv10);
    FreeLAVFrameBuffers(&src);
}

namespace
{
LAVFrame make_planar(const LAVPixelFormat format, const int bpp, const int width, const int height, const int y,
                     const int u, const int v)
{
    LAVFrame frame{};
    frame.width = width;
    frame.height = height;
    frame.format = format;
    frame.bpp = bpp;
    AllocLAVFrameBuffers(&frame);
    const int chromaW{ (format == LAVPixFmt_YUV444) || (format == LAVPixFmt_YUV444bX) ? width : (width / 2) };
    const int chromaH{ (format == LAVPixFmt_YUV420) || (format == LAVPixFmt_YUV420bX) || (format == LAVPixFmt_NV12) ||
                               (format == LAVPixFmt_P016)
                           ? (height / 2)
                           : height };
    if (bpp > 8)
    {
        auto *yp{ reinterpret_cast<std::uint16_t *>(frame.data[0U]) };
        auto *up{ reinterpret_cast<std::uint16_t *>(frame.data[1U]) };
        auto *vp{ reinterpret_cast<std::uint16_t *>(frame.data[2U]) };
        for (int i{ 0 }; i < ((frame.stride[0U] / 2) * height); ++i)
        {
            yp[i] = static_cast<std::uint16_t>(y);
        }
        for (int i{ 0 }; i < ((frame.stride[1U] / 2) * chromaH); ++i)
        {
            up[i] = static_cast<std::uint16_t>(u);
            if (frame.data[2U] != nullptr)
            {
                vp[i] = static_cast<std::uint16_t>(v);
            }
        }
    }
    else
    {
        for (int row{ 0 }; row < height; ++row)
        {
            std::memset(frame.data[0U] + (row * frame.stride[0U]), y, static_cast<std::size_t>(width));
        }
        for (int row{ 0 }; row < chromaH; ++row)
        {
            std::memset(frame.data[1U] + (row * frame.stride[1U]), u, static_cast<std::size_t>(chromaW));
            if (frame.data[2U] != nullptr)
            {
                std::memset(frame.data[2U] + (row * frame.stride[2U]), v, static_cast<std::size_t>(chromaW));
            }
        }
    }
    return frame;
}
}

LAV_TEST(pixconv, family_paths)
{
    StubVideoSettings settings;
    CLAVPixFmtConverter conv;
    conv.SetSettings(&settings);

    LAVFrame yuv422{ make_planar(LAVPixFmt_YUV422, 8, 64, 48, 80, 90, 160) };
    const BYTE *p422[4U]{ yuv422.data[0U], yuv422.data[1U], yuv422.data[2U], nullptr };
    const std::ptrdiff_t s422[4U]{ yuv422.stride[0U], yuv422.stride[1U], yuv422.stride[2U], 0 };
    conv.SetInputFmt(LAVPixFmt_YUV422, 8);
    conv.SetOutputPixFmt(LAVOutPixFmt_UYVY);
    const DWORD uyvy_size{ conv.GetImageSize(64, 48, LAVOutPixFmt_UYVY) };
    std::uint8_t *uyvy{ aligned_buffer(uyvy_size) };
    CHECK_EQ(conv.Convert(p422, s422, uyvy, 64, 48, 64, 48), S_OK);
    CHECK_EQ(uyvy[0U], 90);
    CHECK_EQ(uyvy[1U], 80);
    CHECK_EQ(uyvy[2U], 160);
    _aligned_free(uyvy);

    conv.SetOutputPixFmt(LAVOutPixFmt_YV16);
    const DWORD yv16_size{ conv.GetImageSize(64, 48, LAVOutPixFmt_YV16) };
    std::uint8_t *yv16{ aligned_buffer(yv16_size) };
    CHECK_EQ(conv.Convert(p422, s422, yv16, 64, 48, 64, 48), S_OK);
    CHECK_EQ(yv16[0U], 80);
    CHECK_EQ(yv16[64U * 48U], 160);
    _aligned_free(yv16);
    FreeLAVFrameBuffers(&yuv422);

    LAVFrame yuv444{ make_planar(LAVPixFmt_YUV444, 8, 64, 48, 70, 100, 140) };
    const BYTE *p444[4U]{ yuv444.data[0U], yuv444.data[1U], yuv444.data[2U], nullptr };
    const std::ptrdiff_t s444[4U]{ yuv444.stride[0U], yuv444.stride[1U], yuv444.stride[2U], 0 };
    conv.SetInputFmt(LAVPixFmt_YUV444, 8);
    conv.SetOutputPixFmt(LAVOutPixFmt_YV24);
    const DWORD yv24_size{ conv.GetImageSize(64, 48, LAVOutPixFmt_YV24) };
    std::uint8_t *yv24{ aligned_buffer(yv24_size) };
    CHECK_EQ(conv.Convert(p444, s444, yv24, 64, 48, 64, 48), S_OK);
    CHECK_EQ(yv24[0U], 70);
    CHECK_EQ(yv24[64U * 48U], 140);
    _aligned_free(yv24);

    conv.SetOutputPixFmt(LAVOutPixFmt_AYUV);
    const DWORD ayuv_size{ conv.GetImageSize(64, 48, LAVOutPixFmt_AYUV) };
    std::uint8_t *ayuv{ aligned_buffer(ayuv_size) };
    CHECK_EQ(conv.Convert(p444, s444, ayuv, 64, 48, 64, 48), S_OK);
    CHECK((ayuv[0U] != 0) || (ayuv[1U] != 0) || (ayuv[2U] != 0));
    _aligned_free(ayuv);
    FreeLAVFrameBuffers(&yuv444);

    LAVFrame yuy2{};
    yuy2.width = 64;
    yuy2.height = 48;
    yuy2.format = LAVPixFmt_YUY2;
    yuy2.bpp = 8;
    AllocLAVFrameBuffers(&yuy2);
    for (int i{ 0 }; i < (yuy2.stride[0U] * 48); i += 4)
    {
        yuy2.data[0U][i] = 80;
        yuy2.data[0U][i + 1] = 90;
        yuy2.data[0U][i + 2] = 80;
        yuy2.data[0U][i + 3] = 160;
    }
    const BYTE *pyuy[4U]{ yuy2.data[0U], nullptr, nullptr, nullptr };
    const std::ptrdiff_t syuy[4U]{ yuy2.stride[0U], 0, 0, 0 };
    conv.SetInputFmt(LAVPixFmt_YUY2, 8);
    conv.SetOutputPixFmt(LAVOutPixFmt_YV16);
    std::uint8_t *fromYuy{ aligned_buffer(yv16_size) };
    CHECK_EQ(conv.Convert(pyuy, syuy, fromYuy, 64, 48, 64, 48), S_OK);
    CHECK_EQ(fromYuy[0U], 80);
    _aligned_free(fromYuy);
    FreeLAVFrameBuffers(&yuy2);

    LAVFrame rgb48{};
    rgb48.width = 64;
    rgb48.height = 48;
    rgb48.format = LAVPixFmt_RGB48;
    rgb48.bpp = 16;
    AllocLAVFrameBuffers(&rgb48);
    auto *p48{ reinterpret_cast<std::uint16_t *>(rgb48.data[0U]) };
    for (int i{ 0 }; i < ((rgb48.stride[0U] / 2) * 48); i += 3)
    {
        p48[i] = 0x1100;
        p48[i + 1] = 0x2200;
        p48[i + 2] = 0x3300;
    }
    const BYTE *prgb[4U]{ rgb48.data[0U], nullptr, nullptr, nullptr };
    const std::ptrdiff_t srgb[4U]{ rgb48.stride[0U], 0, 0, 0 };
    conv.SetInputFmt(LAVPixFmt_RGB48, 16);
    conv.SetOutputPixFmt(LAVOutPixFmt_RGB32);
    const DWORD rgb32_size{ conv.GetImageSize(64, 48, LAVOutPixFmt_RGB32) };
    std::uint8_t *rgb32{ aligned_buffer(rgb32_size) };
    CHECK_EQ(conv.Convert(prgb, srgb, rgb32, 64, 48, 64, 48), S_OK);
    CHECK((rgb32[0U] != 0) || (rgb32[1U] != 0) || (rgb32[2U] != 0));
    _aligned_free(rgb32);
    FreeLAVFrameBuffers(&rgb48);

    LAVFrame yuv42210{ make_planar(LAVPixFmt_YUV422bX, 10, 64, 48, 800, 400, 600) };
    const BYTE *p42210[4U]{ yuv42210.data[0U], yuv42210.data[1U], yuv42210.data[2U], nullptr };
    const std::ptrdiff_t s42210[4U]{ yuv42210.stride[0U], yuv42210.stride[1U], yuv42210.stride[2U], 0 };
    conv.SetInputFmt(LAVPixFmt_YUV422bX, 10);
    conv.SetOutputPixFmt(LAVOutPixFmt_YUY2);
    const DWORD yuy2_size{ conv.GetImageSize(64, 48, LAVOutPixFmt_YUY2) };
    std::uint8_t *dither422{ aligned_buffer(yuy2_size) };
    CHECK_EQ(conv.Convert(p42210, s42210, dither422, 64, 48, 64, 48), S_OK);
    CHECK(dither422[0U] > 150);
    CHECK(dither422[0U] < 230);
    _aligned_free(dither422);

    conv.SetOutputPixFmt(LAVOutPixFmt_YV16);
    const DWORD yv16_10_size{ conv.GetImageSize(64, 48, LAVOutPixFmt_YV16) };
    std::uint8_t *yv16_10{ aligned_buffer(yv16_10_size) };
    CHECK_EQ(conv.Convert(p42210, s42210, yv16_10, 64, 48, 64, 48), S_OK);
    CHECK(yv16_10[0U] > 150);
    CHECK(yv16_10[0U] < 230);
    CHECK(yv16_10[(64U * 48U) + (32U * 47U)] > 140);
    CHECK(yv16_10[(64U * 48U) + (32U * 47U)] < 170);
    CHECK(yv16_10[(64U * 48U) + (32U * 48U) + (32U * 47U)] > 90);
    CHECK(yv16_10[(64U * 48U) + (32U * 48U) + (32U * 47U)] < 120);
    _aligned_free(yv16_10);

    conv.SetOutputPixFmt(LAVOutPixFmt_UYVY);
    const DWORD uyvy_10_size{ conv.GetImageSize(64, 48, LAVOutPixFmt_UYVY) };
    std::uint8_t *uyvy_10{ aligned_buffer(uyvy_10_size) };
    CHECK_EQ(conv.Convert(p42210, s42210, uyvy_10, 64, 48, 64, 48), S_OK);
    CHECK(uyvy_10[0U] > 90);
    CHECK(uyvy_10[0U] < 120);
    CHECK(uyvy_10[1U] > 150);
    CHECK(uyvy_10[1U] < 230);
    CHECK(uyvy_10[2U] > 140);
    CHECK(uyvy_10[2U] < 170);
    _aligned_free(uyvy_10);

    conv.SetOutputPixFmt(LAVOutPixFmt_RGB32);
    const DWORD rgb422_10_size{ conv.GetImageSize(64, 48, LAVOutPixFmt_RGB32) };
    std::uint8_t *rgb422_10{ aligned_buffer(rgb422_10_size) };
    CHECK_EQ(conv.Convert(p42210, s42210, rgb422_10, 64, 48, 64, 48), S_OK);
    CHECK((rgb422_10[0U] != 0) || (rgb422_10[1U] != 0) || (rgb422_10[2U] != 0));
    _aligned_free(rgb422_10);
    FreeLAVFrameBuffers(&yuv42210);

    LAVFrame p016{};
    p016.width = 64;
    p016.height = 48;
    p016.format = LAVPixFmt_P016;
    p016.bpp = 16;
    AllocLAVFrameBuffers(&p016);
    auto *y16{ reinterpret_cast<std::uint16_t *>(p016.data[0U]) };
    for (int i{ 0 }; i < ((p016.stride[0U] / 2) * 48); ++i)
    {
        y16[i] = 0xA500;
    }
    const BYTE *p16[4U]{ p016.data[0U], p016.data[1U], nullptr, nullptr };
    const std::ptrdiff_t s16[4U]{ p016.stride[0U], p016.stride[1U], 0, 0 };
    conv.SetInputFmt(LAVPixFmt_P016, 16);
    conv.SetOutputPixFmt(LAVOutPixFmt_P016);
    const DWORD p016_size{ conv.GetImageSize(64, 48, LAVOutPixFmt_P016) };
    std::uint8_t *p016out{ aligned_buffer(p016_size) };
    CHECK_EQ(conv.Convert(p16, s16, p016out, 64, 48, 64, 48), S_OK);
    CHECK_EQ(reinterpret_cast<std::uint16_t *>(p016out)[0U], 0xA500);
    _aligned_free(p016out);
    FreeLAVFrameBuffers(&p016);
}

LAV_TEST(pixconv, packed_high_depth)
{
    StubVideoSettings settings;
    CLAVPixFmtConverter conv;
    conv.SetSettings(&settings);

    CHECK(conv.GetImageSize(64, 48, LAVOutPixFmt_v210) == ((((64 + 47) / 48) * 128) * 48));
    CHECK(conv.GetImageSize(64, 48, LAVOutPixFmt_P210) == ((64 * 48 * 32) >> 3));
    CHECK(conv.GetImageSize(64, 48, LAVOutPixFmt_Y410) == static_cast<DWORD>(64 * 48 * 4));
    CHECK(conv.GetImageSize(64, 48, LAVOutPixFmt_RGB48) == static_cast<DWORD>(64 * 48 * 6));

    conv.SetInputFmt(LAVPixFmt_YUV420, 8);
    CHECK_EQ(conv.GetPreferredOutput(), LAVOutPixFmt_NV12);
    CHECK(conv.GetNumMediaTypes() > 0);
    CMediaType mt;
    conv.GetMediaType(&mt, 0, 64, 48, 4, 3, 400000, FALSE, TRUE);
    CHECK(mt.subtype == MEDIASUBTYPE_NV12);
    CHECK(mt.formattype == FORMAT_VideoInfo);
    const VIDEOINFOHEADER *vih{ reinterpret_cast<const VIDEOINFOHEADER *>(mt.Format()) };
    CHECK(vih != nullptr);
    if (vih)
    {
        CHECK_EQ(vih->bmiHeader.biWidth, 64);
        CHECK_EQ(vih->bmiHeader.biHeight, 48);
    }

    LAVFrame yuv42210{ make_planar(LAVPixFmt_YUV422bX, 10, 64, 48, 800, 400, 600) };
    const BYTE *p42210[4U]{ yuv42210.data[0U], yuv42210.data[1U], yuv42210.data[2U], nullptr };
    const std::ptrdiff_t s42210[4U]{ yuv42210.stride[0U], yuv42210.stride[1U], yuv42210.stride[2U], 0 };
    conv.SetInputFmt(LAVPixFmt_YUV422bX, 10);
    conv.SetOutputPixFmt(LAVOutPixFmt_P210);
    const DWORD p210_size{ conv.GetImageSize(64, 48, LAVOutPixFmt_P210) };
    std::uint8_t *p210{ aligned_buffer(p210_size) };
    CHECK_EQ(conv.Convert(p42210, s42210, p210, 64, 48, 64, 48), S_OK);
    CHECK_EQ(reinterpret_cast<std::uint16_t *>(p210)[0U], static_cast<std::uint16_t>(800 << 6));
    _aligned_free(p210);

    conv.SetOutputPixFmt(LAVOutPixFmt_v210);
    const DWORD v210_size{ conv.GetImageSize(64, 48, LAVOutPixFmt_v210) };
    std::uint8_t *v210{ aligned_buffer(v210_size) };
    CHECK_EQ(conv.Convert(p42210, s42210, v210, 64, 48, 64, 48), S_OK);
    const std::uint32_t v210pix{ *reinterpret_cast<std::uint32_t *>(v210) };
    CHECK_EQ(v210pix & 0x3FFU, 400U);
    CHECK_EQ((v210pix >> 10) & 0x3FFU, 800U);
    CHECK_EQ((v210pix >> 20) & 0x3FFU, 600U);
    _aligned_free(v210);
    FreeLAVFrameBuffers(&yuv42210);

    LAVFrame yuv42216{ make_planar(LAVPixFmt_YUV422bX, 16, 64, 48, 0xA500, 0xB600, 0xC700) };
    const BYTE *p42216[4U]{ yuv42216.data[0U], yuv42216.data[1U], yuv42216.data[2U], nullptr };
    const std::ptrdiff_t s42216[4U]{ yuv42216.stride[0U], yuv42216.stride[1U], yuv42216.stride[2U], 0 };
    conv.SetInputFmt(LAVPixFmt_YUV422bX, 16);
    conv.SetOutputPixFmt(LAVOutPixFmt_P216);
    const DWORD p216_size{ conv.GetImageSize(64, 48, LAVOutPixFmt_P216) };
    std::uint8_t *p216{ aligned_buffer(p216_size) };
    CHECK_EQ(conv.Convert(p42216, s42216, p216, 64, 48, 64, 48), S_OK);
    CHECK_EQ(reinterpret_cast<std::uint16_t *>(p216)[0U], 0xA500);
    _aligned_free(p216);
    FreeLAVFrameBuffers(&yuv42216);

    LAVFrame yuv44410{ make_planar(LAVPixFmt_YUV444bX, 10, 64, 48, 800, 400, 600) };
    const BYTE *p44410[4U]{ yuv44410.data[0U], yuv44410.data[1U], yuv44410.data[2U], nullptr };
    const std::ptrdiff_t s44410[4U]{ yuv44410.stride[0U], yuv44410.stride[1U], yuv44410.stride[2U], 0 };
    conv.SetInputFmt(LAVPixFmt_YUV444bX, 10);
    conv.SetOutputPixFmt(LAVOutPixFmt_Y410);
    const DWORD y410_size{ conv.GetImageSize(64, 48, LAVOutPixFmt_Y410) };
    std::uint8_t *y410{ aligned_buffer(y410_size) };
    CHECK_EQ(conv.Convert(p44410, s44410, y410, 64, 48, 64, 48), S_OK);
    const std::uint32_t y410pix{ *reinterpret_cast<std::uint32_t *>(y410) };
    CHECK_EQ(y410pix & 0x3FFU, 400U);
    CHECK_EQ((y410pix >> 10) & 0x3FFU, 800U);
    CHECK_EQ((y410pix >> 20) & 0x3FFU, 600U);
    _aligned_free(y410);

    conv.SetOutputPixFmt(LAVOutPixFmt_v410);
    const DWORD v410_size{ conv.GetImageSize(64, 48, LAVOutPixFmt_v410) };
    std::uint8_t *v410{ aligned_buffer(v410_size) };
    CHECK_EQ(conv.Convert(p44410, s44410, v410, 64, 48, 64, 48), S_OK);
    const std::uint32_t v410pix{ *reinterpret_cast<std::uint32_t *>(v410) };
    CHECK_EQ((v410pix >> 2) & 0x3FFU, 400U);
    CHECK_EQ((v410pix >> 12) & 0x3FFU, 800U);
    CHECK_EQ((v410pix >> 22) & 0x3FFU, 600U);
    _aligned_free(v410);

    conv.SetOutputPixFmt(LAVOutPixFmt_YV24);
    const DWORD yv24_10_size{ conv.GetImageSize(64, 48, LAVOutPixFmt_YV24) };
    std::uint8_t *yv24_10{ aligned_buffer(yv24_10_size) };
    CHECK_EQ(conv.Convert(p44410, s44410, yv24_10, 64, 48, 64, 48), S_OK);
    CHECK(yv24_10[0U] > 150);
    CHECK(yv24_10[0U] < 230);
    CHECK(yv24_10[(64U * 48U) + (64U * 47U) + 63U] > 140);
    CHECK(yv24_10[(64U * 48U) + (64U * 47U) + 63U] < 170);
    CHECK(yv24_10[(2U * 64U * 48U) + (64U * 47U) + 63U] > 90);
    CHECK(yv24_10[(2U * 64U * 48U) + (64U * 47U) + 63U] < 120);
    _aligned_free(yv24_10);

    conv.SetOutputPixFmt(LAVOutPixFmt_RGB32);
    const DWORD rgb444_10_size{ conv.GetImageSize(64, 48, LAVOutPixFmt_RGB32) };
    std::uint8_t *rgb444_10{ aligned_buffer(rgb444_10_size) };
    CHECK_EQ(conv.Convert(p44410, s44410, rgb444_10, 64, 48, 64, 48), S_OK);
    CHECK((rgb444_10[0U] != 0) || (rgb444_10[1U] != 0) || (rgb444_10[2U] != 0));
    _aligned_free(rgb444_10);
    FreeLAVFrameBuffers(&yuv44410);

    LAVFrame yuv44416{ make_planar(LAVPixFmt_YUV444bX, 16, 64, 48, 0xA500, 0xB600, 0xC700) };
    const BYTE *p44416[4U]{ yuv44416.data[0U], yuv44416.data[1U], yuv44416.data[2U], nullptr };
    const std::ptrdiff_t s44416[4U]{ yuv44416.stride[0U], yuv44416.stride[1U], yuv44416.stride[2U], 0 };
    conv.SetInputFmt(LAVPixFmt_YUV444bX, 16);
    conv.SetOutputPixFmt(LAVOutPixFmt_Y416);
    const DWORD y416_size{ conv.GetImageSize(64, 48, LAVOutPixFmt_Y416) };
    std::uint8_t *y416{ aligned_buffer(y416_size) };
    CHECK_EQ(conv.Convert(p44416, s44416, y416, 64, 48, 64, 48), S_OK);
    const std::uint16_t *y416p{ reinterpret_cast<std::uint16_t *>(y416) };
    CHECK_EQ(y416p[0U], 0xB600);
    CHECK_EQ(y416p[1U], 0xA500);
    CHECK_EQ(y416p[2U], 0xC700);
    CHECK_EQ(y416p[3U], 0xFFFF);
    _aligned_free(y416);
    FreeLAVFrameBuffers(&yuv44416);

    LAVFrame src420{ make_planar(LAVPixFmt_YUV420, 8, 64, 48, 80, 90, 160) };
    const BYTE *p420[4U]{ src420.data[0U], src420.data[1U], src420.data[2U], nullptr };
    const std::ptrdiff_t s420[4U]{ src420.stride[0U], src420.stride[1U], src420.stride[2U], 0 };
    conv.SetColorProps(DXVA2_ExtendedFormat{}, 2);
    conv.SetInputFmt(LAVPixFmt_YUV420, 8);
    conv.SetOutputPixFmt(LAVOutPixFmt_RGB48);
    const DWORD rgb48_size{ conv.GetImageSize(64, 48, LAVOutPixFmt_RGB48) };
    std::uint8_t *rgb48{ aligned_buffer(rgb48_size) };
    CHECK_EQ(conv.Convert(p420, s420, rgb48, 64, 48, 64, 48), S_OK);
    CHECK((rgb48[0U] != 0) || (rgb48[1U] != 0) || (rgb48[2U] != 0));
    _aligned_free(rgb48);
    FreeLAVFrameBuffers(&src420);
}

LAV_TEST(pixconv, direct_paths)
{
    StubVideoSettings settings;
    CLAVPixFmtConverter conv;
    conv.SetSettings(&settings);

    LAVFrame nv12{};
    nv12.width = 64;
    nv12.height = 48;
    nv12.format = LAVPixFmt_NV12;
    nv12.bpp = 8;
    AllocLAVFrameBuffers(&nv12);
    std::memset(nv12.data[0U], 70, static_cast<std::size_t>(nv12.stride[0U] * 48));
    for (int row{ 0 }; row < 24; ++row)
    {
        for (int col{ 0 }; col < 64; col += 2)
        {
            nv12.data[1U][(row * nv12.stride[1U]) + col] = 100;
            nv12.data[1U][(row * nv12.stride[1U]) + col + 1] = 140;
        }
    }
    nv12.direct = true;
    nv12.direct_lock = &unit_direct_lock;
    nv12.direct_unlock = &unit_direct_unlock;

    conv.SetInputFmt(LAVPixFmt_NV12, 8);
    conv.SetOutputPixFmt(LAVOutPixFmt_NV12);
    const DWORD nv12_size{ conv.GetImageSize(64, 48, LAVOutPixFmt_NV12) };
    std::uint8_t *nvdup{ aligned_buffer(nv12_size) };
    CHECK(conv.IsDirectModeSupported(reinterpret_cast<std::uintptr_t>(nvdup), 64));
    CHECK_EQ(conv.ConvertDirect(&nv12, nvdup, 64, 48, 64, 48), S_OK);
    CHECK_EQ(nvdup[0U], 70);
    CHECK_EQ(nvdup[64U * 48U], 100);
    _aligned_free(nvdup);

    conv.SetOutputPixFmt(LAVOutPixFmt_YV12);
    const DWORD yv12_size{ conv.GetImageSize(64, 48, LAVOutPixFmt_YV12) };
    std::uint8_t *nvyv{ aligned_buffer(yv12_size) };
    CHECK_EQ(conv.ConvertDirect(&nv12, nvyv, 64, 48, 64, 48), S_OK);
    CHECK_EQ(nvyv[0U], 70);
    CHECK_EQ(nvyv[64U * 48U], 140);
    _aligned_free(nvyv);
    FreeLAVFrameBuffers(&nv12);

    LAVFrame p016{};
    p016.width = 64;
    p016.height = 48;
    p016.format = LAVPixFmt_P016;
    p016.bpp = 10;
    AllocLAVFrameBuffers(&p016);
    auto *y16{ reinterpret_cast<std::uint16_t *>(p016.data[0U]) };
    for (int i{ 0 }; i < ((p016.stride[0U] / 2) * 48); ++i)
    {
        y16[i] = static_cast<std::uint16_t>(200 << 6);
    }
    p016.direct = true;
    p016.direct_lock = &unit_direct_lock;
    p016.direct_unlock = &unit_direct_unlock;
    conv.SetInputFmt(LAVPixFmt_P016, 10);
    conv.SetOutputPixFmt(LAVOutPixFmt_NV12);
    std::uint8_t *pout{ aligned_buffer(nv12_size) };
    CHECK_EQ(conv.ConvertDirect(&p016, pout, 64, 48, 64, 48), S_OK);
    CHECK(pout[0U] > 0);
    _aligned_free(pout);
    conv.SetOutputPixFmt(LAVOutPixFmt_P016);
    const DWORD p016DirectSize{ conv.GetImageSize(64, 48, LAVOutPixFmt_P016) };
    std::uint8_t *p016Direct{ aligned_buffer(p016DirectSize) };
    CHECK_EQ(conv.ConvertDirect(&p016, p016Direct, 64, 48, 64, 48), S_OK);
    CHECK_EQ(reinterpret_cast<std::uint16_t *>(p016Direct)[63U], static_cast<std::uint16_t>(200 << 6));
    CHECK_EQ(reinterpret_cast<std::uint16_t *>(p016Direct)[(64U * 48U) + 63U],
             reinterpret_cast<std::uint16_t *>(p016.data[1U])[63U]);
    _aligned_free(p016Direct);
    FreeLAVFrameBuffers(&p016);

    LAVFrame yuy2{};
    yuy2.width = 64;
    yuy2.height = 48;
    yuy2.format = LAVPixFmt_YUY2;
    yuy2.bpp = 8;
    AllocLAVFrameBuffers(&yuy2);
    for (int i{ 0 }; i < (yuy2.stride[0U] * 48); i += 4)
    {
        yuy2.data[0U][i] = 80;
        yuy2.data[0U][i + 1] = 90;
        yuy2.data[0U][i + 2] = 80;
        yuy2.data[0U][i + 3] = 160;
    }
    yuy2.direct = true;
    yuy2.direct_lock = &unit_direct_lock;
    yuy2.direct_unlock = &unit_direct_unlock;
    conv.SetInputFmt(LAVPixFmt_YUY2, 8);
    conv.SetOutputPixFmt(LAVOutPixFmt_YV16);
    const DWORD yv16_size{ conv.GetImageSize(64, 48, LAVOutPixFmt_YV16) };
    std::uint8_t *fromYuy{ aligned_buffer(yv16_size) };
    CHECK_EQ(conv.ConvertDirect(&yuy2, fromYuy, 64, 48, 64, 48), S_OK);
    CHECK_EQ(fromYuy[0U], 80);
    _aligned_free(fromYuy);
    conv.SetOutputPixFmt(LAVOutPixFmt_YUY2);
    const DWORD yuy2IdentitySize{ conv.GetImageSize(64, 48, LAVOutPixFmt_YUY2) };
    std::uint8_t *yuy2Identity{ aligned_buffer(yuy2IdentitySize) };
    CHECK_EQ(conv.ConvertDirect(&yuy2, yuy2Identity, 64, 48, 64, 48), S_OK);
    CHECK_EQ(yuy2Identity[0U], 80);
    CHECK_EQ(yuy2Identity[1U], 90);
    CHECK_EQ(yuy2Identity[2U], 80);
    CHECK_EQ(yuy2Identity[3U], 160);
    _aligned_free(yuy2Identity);
    FreeLAVFrameBuffers(&yuy2);

    LAVFrame y216{};
    y216.width = 64;
    y216.height = 48;
    y216.format = LAVPixFmt_Y216;
    y216.bpp = 10;
    AllocLAVFrameBuffers(&y216);
    auto *packed{ reinterpret_cast<std::uint16_t *>(y216.data[0U]) };
    for (int i{ 0 }; i < ((y216.stride[0U] / 2) * 48); i += 4)
    {
        packed[i] = static_cast<std::uint16_t>(800 << 6);
        packed[i + 1] = static_cast<std::uint16_t>(400 << 6);
        packed[i + 2] = static_cast<std::uint16_t>(800 << 6);
        packed[i + 3] = static_cast<std::uint16_t>(600 << 6);
    }
    y216.direct = true;
    y216.direct_lock = &unit_direct_lock;
    y216.direct_unlock = &unit_direct_unlock;
    conv.SetInputFmt(LAVPixFmt_Y216, 10);
    conv.SetOutputPixFmt(LAVOutPixFmt_P210);
    const DWORD p210_size{ conv.GetImageSize(64, 48, LAVOutPixFmt_P210) };
    std::uint8_t *p210{ aligned_buffer(p210_size) };
    CHECK_EQ(conv.ConvertDirect(&y216, p210, 64, 48, 64, 48), S_OK);
    CHECK_EQ(reinterpret_cast<std::uint16_t *>(p210)[0U], static_cast<std::uint16_t>(800 << 6));
    _aligned_free(p210);
    FreeLAVFrameBuffers(&y216);
}

LAV_TEST(pixconv, remaining_packed)
{
    StubVideoSettings settings;
    CLAVPixFmtConverter conv;
    conv.SetSettings(&settings);

    CHECK(conv.IsAllowedSubtype(&MEDIASUBTYPE_NV12));
    CHECK(!conv.IsAllowedSubtype(&GUID_NULL));

    LAVFrame src{ make_yuv420(64, 48, 80, 90, 160) };
    const BYTE *planes[4U]{ src.data[0U], src.data[1U], src.data[2U], nullptr };
    const std::ptrdiff_t strides[4U]{ src.stride[0U], src.stride[1U], src.stride[2U], 0 };
    conv.SetInputFmt(LAVPixFmt_YUV420, 8);
    conv.SetOutputPixFmt(LAVOutPixFmt_UYVY);
    const DWORD uyvy_size{ conv.GetImageSize(64, 48, LAVOutPixFmt_UYVY) };
    std::uint8_t *uyvy{ aligned_buffer(uyvy_size) };
    CHECK_EQ(conv.Convert(planes, strides, uyvy, 64, 48, 64, 48), S_OK);
    CHECK_EQ(uyvy[0U], 90);
    CHECK_EQ(uyvy[1U], 80);
    CHECK_EQ(uyvy[2U], 160);
    _aligned_free(uyvy);
    FreeLAVFrameBuffers(&src);

    LAVFrame nvsrc{};
    nvsrc.width = 64;
    nvsrc.height = 48;
    nvsrc.format = LAVPixFmt_NV12;
    nvsrc.bpp = 8;
    AllocLAVFrameBuffers(&nvsrc);
    std::memset(nvsrc.data[0U], 70, static_cast<std::size_t>(nvsrc.stride[0U] * 48));
    for (int row{ 0 }; row < 24; ++row)
    {
        for (int col{ 0 }; col < 64; col += 2)
        {
            nvsrc.data[1U][(row * nvsrc.stride[1U]) + col] = 100;
            nvsrc.data[1U][(row * nvsrc.stride[1U]) + col + 1] = 140;
        }
    }
    const BYTE *nvplanes[4U]{ nvsrc.data[0U], nvsrc.data[1U], nullptr, nullptr };
    const std::ptrdiff_t nvstrides[4U]{ nvsrc.stride[0U], nvsrc.stride[1U], 0, 0 };
    conv.SetInputFmt(LAVPixFmt_NV12, 8);
    conv.SetOutputPixFmt(LAVOutPixFmt_YUY2);
    const DWORD yuy2_size{ conv.GetImageSize(64, 48, LAVOutPixFmt_YUY2) };
    std::uint8_t *yuy2{ aligned_buffer(yuy2_size) };
    CHECK_EQ(conv.Convert(nvplanes, nvstrides, yuy2, 64, 48, 64, 48), S_OK);
    CHECK_EQ(yuy2[0U], 70);
    CHECK_EQ(yuy2[1U], 100);
    CHECK_EQ(yuy2[2U], 70);
    CHECK_EQ(yuy2[3U], 140);
    _aligned_free(yuy2);

    conv.SetOutputPixFmt(LAVOutPixFmt_UYVY);
    std::uint8_t *nvuyvy{ aligned_buffer(uyvy_size) };
    CHECK_EQ(conv.Convert(nvplanes, nvstrides, nvuyvy, 64, 48, 64, 48), S_OK);
    CHECK_EQ(nvuyvy[0U], 100);
    CHECK_EQ(nvuyvy[1U], 70);
    CHECK_EQ(nvuyvy[2U], 140);
    _aligned_free(nvuyvy);
    FreeLAVFrameBuffers(&nvsrc);

    LAVFrame yuv444{ make_planar(LAVPixFmt_YUV444, 8, 64, 48, 70, 100, 140) };
    const BYTE *p444[4U]{ yuv444.data[0U], yuv444.data[1U], yuv444.data[2U], nullptr };
    const std::ptrdiff_t s444[4U]{ yuv444.stride[0U], yuv444.stride[1U], yuv444.stride[2U], 0 };
    conv.SetInputFmt(LAVPixFmt_YUV444, 8);
    conv.SetOutputPixFmt(LAVOutPixFmt_AYUV);
    const DWORD ayuv_size{ conv.GetImageSize(64, 48, LAVOutPixFmt_AYUV) };
    std::uint8_t *ayuv{ aligned_buffer(ayuv_size) };
    CHECK_EQ(conv.Convert(p444, s444, ayuv, 64, 48, 64, 48), S_OK);
    CHECK_EQ(ayuv[0U], 140);
    CHECK_EQ(ayuv[1U], 100);
    CHECK_EQ(ayuv[2U], 70);
    CHECK_EQ(ayuv[3U], 0xFF);
    _aligned_free(ayuv);
    FreeLAVFrameBuffers(&yuv444);

    LAVFrame rgb48{};
    rgb48.width = 64;
    rgb48.height = 48;
    rgb48.format = LAVPixFmt_RGB48;
    rgb48.bpp = 16;
    AllocLAVFrameBuffers(&rgb48);
    auto *p48{ reinterpret_cast<std::uint16_t *>(rgb48.data[0U]) };
    for (int i{ 0 }; i < ((rgb48.stride[0U] / 2) * 48); i += 3)
    {
        p48[i] = 0x1100;
        p48[i + 1] = 0x2200;
        p48[i + 2] = 0x3300;
    }
    const BYTE *prgb[4U]{ rgb48.data[0U], nullptr, nullptr, nullptr };
    const std::ptrdiff_t srgb[4U]{ rgb48.stride[0U], 0, 0, 0 };
    conv.SetInputFmt(LAVPixFmt_RGB48, 16);
    conv.SetOutputPixFmt(LAVOutPixFmt_RGB24);
    const DWORD rgb24_size{ conv.GetImageSize(64, 48, LAVOutPixFmt_RGB24) };
    std::uint8_t *rgb24{ aligned_buffer(rgb24_size) };
    CHECK_EQ(conv.Convert(prgb, srgb, rgb24, 64, 48, 64, 48), S_OK);
    CHECK_EQ(rgb24[0U], 0x33);
    CHECK_EQ(rgb24[1U], 0x22);
    CHECK_EQ(rgb24[2U], 0x11);
    _aligned_free(rgb24);
    FreeLAVFrameBuffers(&rgb48);

    conv.SetInputFmt(LAVPixFmt_YUV420, 8);
    conv.SetOutputPixFmt(LAVOutPixFmt_NV12);
    CMediaType vih2;
    conv.GetMediaType(&vih2, 0, 64, 48, 4, 3, 400000, FALSE, FALSE);
    CHECK(vih2.formattype == FORMAT_VideoInfo2);
    const VIDEOINFOHEADER2 *info2{ reinterpret_cast<const VIDEOINFOHEADER2 *>(vih2.Format()) };
    CHECK(info2 != nullptr);
    if (info2)
    {
        CHECK_EQ(info2->bmiHeader.biWidth, 64);
        CHECK_EQ(info2->dwPictAspectRatioX, 4U);
        CHECK_EQ(info2->dwPictAspectRatioY, 3U);
    }

    conv.SetInputFmt(LAVPixFmt_YUV422bX, 10);
    int v210Index{ -1 };
    for (int index{ 0 }; index < conv.GetNumMediaTypes(); ++index)
    {
        CMediaType candidate;
        conv.GetMediaType(&candidate, index, 50, 48, 1, 1, 400000, FALSE, TRUE);
        if (candidate.subtype == FOURCCMap('012v'))
        {
            v210Index = index;
            const VIDEOINFOHEADER *v210vih{ reinterpret_cast<const VIDEOINFOHEADER *>(candidate.Format()) };
            CHECK(v210vih != nullptr);
            if (v210vih)
            {
                CHECK_EQ(v210vih->bmiHeader.biWidth, 96);
            }
            break;
        }
    }
    CHECK(v210Index >= 0);

    conv.SetInputFmt(LAVPixFmt_YUV420, 8);
    CMediaType interlaced;
    conv.GetMediaType(&interlaced, 0, 64, 48, 4, 3, 400000, TRUE, FALSE);
    CHECK(interlaced.formattype == FORMAT_VideoInfo2);
    const VIDEOINFOHEADER2 *interInfo{ reinterpret_cast<const VIDEOINFOHEADER2 *>(interlaced.Format()) };
    CHECK(interInfo != nullptr);
    if (interInfo)
    {
        CHECK((interInfo->dwInterlaceFlags & AMINTERLACE_IsInterlaced) != 0);
    }

    LAVFrame rgbSrc{ make_yuv420(64, 48, 80, 90, 160) };
    const BYTE *rgbPlanes[4U]{ rgbSrc.data[0U], rgbSrc.data[1U], rgbSrc.data[2U], nullptr };
    const std::ptrdiff_t rgbStrides[4U]{ rgbSrc.stride[0U], rgbSrc.stride[1U], rgbSrc.stride[2U], 0 };
    conv.SetInputFmt(LAVPixFmt_YUV420, 8);
    conv.SetOutputPixFmt(LAVOutPixFmt_RGB24);
    const DWORD rgb24_size_range{ conv.GetImageSize(64, 48, LAVOutPixFmt_RGB24) };
    std::uint8_t *rgbTv{ aligned_buffer(rgb24_size_range) };
    std::uint8_t *rgbPc{ aligned_buffer(rgb24_size_range) };
    std::uint8_t *rgbAuto{ aligned_buffer(rgb24_size_range) };
    conv.SetColorProps(DXVA2_ExtendedFormat{}, 1);
    CHECK_EQ(conv.Convert(rgbPlanes, rgbStrides, rgbTv, 64, 48, 64, 48), S_OK);
    conv.SetColorProps(DXVA2_ExtendedFormat{}, 2);
    CHECK_EQ(conv.Convert(rgbPlanes, rgbStrides, rgbPc, 64, 48, 64, 48), S_OK);
    conv.SetColorProps(DXVA2_ExtendedFormat{}, 0);
    CHECK_EQ(conv.Convert(rgbPlanes, rgbStrides, rgbAuto, 64, 48, 64, 48), S_OK);
    CHECK((rgbTv[0U] != rgbPc[0U]) || (rgbTv[1U] != rgbPc[1U]) || (rgbTv[2U] != rgbPc[2U]));
    _aligned_free(rgbTv);
    _aligned_free(rgbPc);
    _aligned_free(rgbAuto);
    FreeLAVFrameBuffers(&rgbSrc);

    LAVFrame yuv44410{ make_planar(LAVPixFmt_YUV444bX, 10, 64, 48, 800, 400, 600) };
    const BYTE *p44410[4U]{ yuv44410.data[0U], yuv44410.data[1U], yuv44410.data[2U], nullptr };
    const std::ptrdiff_t s44410[4U]{ yuv44410.stride[0U], yuv44410.stride[1U], yuv44410.stride[2U], 0 };
    conv.SetInputFmt(LAVPixFmt_YUV444bX, 10);
    conv.SetOutputPixFmt(LAVOutPixFmt_AYUV);
    const DWORD ayuv444_size{ conv.GetImageSize(64, 48, LAVOutPixFmt_AYUV) };
    std::uint8_t *ayuv444{ aligned_buffer(ayuv444_size) };
    CHECK_EQ(conv.Convert(p44410, s44410, ayuv444, 64, 48, 64, 48), S_OK);
    CHECK((ayuv444[0U] != 0) || (ayuv444[1U] != 0) || (ayuv444[2U] != 0));
    _aligned_free(ayuv444);
    FreeLAVFrameBuffers(&yuv44410);

    LAVFrame yuv42010{ make_planar(LAVPixFmt_YUV420bX, 10, 64, 48, 800, 400, 600) };
    const BYTE *p42010[4U]{ yuv42010.data[0U], yuv42010.data[1U], yuv42010.data[2U], nullptr };
    const std::ptrdiff_t s42010[4U]{ yuv42010.stride[0U], yuv42010.stride[1U], yuv42010.stride[2U], 0 };
    conv.SetInputFmt(LAVPixFmt_YUV420bX, 10);
    conv.SetOutputPixFmt(LAVOutPixFmt_NV12);
    const DWORD nv12_10_size{ conv.GetImageSize(64, 48, LAVOutPixFmt_NV12) };
    std::uint8_t *nv12dither{ aligned_buffer(nv12_10_size) };
    CHECK_EQ(conv.Convert(p42010, s42010, nv12dither, 64, 48, 64, 48), S_OK);
    CHECK(nv12dither[0U] > 150);
    CHECK(nv12dither[0U] < 230);
    CHECK(nv12dither[(64U * 48U) + (64U * 23U)] > 90);
    CHECK(nv12dither[(64U * 48U) + (64U * 23U)] < 120);
    CHECK(nv12dither[(64U * 48U) + (64U * 23U) + 1U] > 140);
    CHECK(nv12dither[(64U * 48U) + (64U * 23U) + 1U] < 170);
    _aligned_free(nv12dither);

    conv.SetOutputPixFmt(LAVOutPixFmt_YV12);
    const DWORD yv12_10_size{ conv.GetImageSize(64, 48, LAVOutPixFmt_YV12) };
    std::uint8_t *yv12dither{ aligned_buffer(yv12_10_size) };
    CHECK_EQ(conv.Convert(p42010, s42010, yv12dither, 64, 48, 64, 48), S_OK);
    CHECK(yv12dither[(64U * 48U) + (32U * 23U)] > 140);
    CHECK(yv12dither[(64U * 48U) + (32U * 23U)] < 170);
    CHECK(yv12dither[(64U * 48U) + (32U * 24U) + (32U * 23U)] > 90);
    CHECK(yv12dither[(64U * 48U) + (32U * 24U) + (32U * 23U)] < 120);
    _aligned_free(yv12dither);

    conv.SetOutputPixFmt(LAVOutPixFmt_YUY2);
    const DWORD yuy2_10_size{ conv.GetImageSize(64, 48, LAVOutPixFmt_YUY2) };
    std::uint8_t *yuy2_10{ aligned_buffer(yuy2_10_size) };
    CHECK_EQ(conv.Convert(p42010, s42010, yuy2_10, 64, 48, 64, 48), S_OK);
    CHECK(yuy2_10[0U] > 150);
    CHECK(yuy2_10[0U] < 230);
    _aligned_free(yuy2_10);
    FreeLAVFrameBuffers(&yuv42010);

    LAVFrame y216{};
    y216.width = 64;
    y216.height = 48;
    y216.format = LAVPixFmt_Y216;
    y216.bpp = 10;
    AllocLAVFrameBuffers(&y216);
    auto *y216p{ reinterpret_cast<std::uint16_t *>(y216.data[0U]) };
    for (int i{ 0 }; i < ((y216.stride[0U] / 2) * 48); i += 4)
    {
        y216p[i] = static_cast<std::uint16_t>(800 << 6);
        y216p[i + 1] = static_cast<std::uint16_t>(400 << 6);
        y216p[i + 2] = static_cast<std::uint16_t>(800 << 6);
        y216p[i + 3] = static_cast<std::uint16_t>(600 << 6);
    }
    const BYTE *py216[4U]{ y216.data[0U], nullptr, nullptr, nullptr };
    const std::ptrdiff_t sy216[4U]{ y216.stride[0U], 0, 0, 0 };
    conv.SetInputFmt(LAVPixFmt_Y216, 10);
    conv.SetOutputPixFmt(LAVOutPixFmt_P210);
    const DWORD p210_y216{ conv.GetImageSize(64, 48, LAVOutPixFmt_P210) };
    std::uint8_t *p210y{ aligned_buffer(p210_y216) };
    CHECK_EQ(conv.Convert(py216, sy216, p210y, 64, 48, 64, 48), S_OK);
    CHECK(reinterpret_cast<std::uint16_t *>(p210y)[0U] != 0);
    _aligned_free(p210y);
    FreeLAVFrameBuffers(&y216);
}

LAV_TEST(pixconv, leftover_matrix_and_dither)
{
    StubVideoSettings settings;
    CLAVPixFmtConverter conv;
    conv.SetSettings(&settings);

    CHECK_EQ(conv.GetOutputBySubtype(&MEDIASUBTYPE_YUY2), LAVOutPixFmt_YUY2);
    CHECK_EQ(conv.GetOutputBySubtype(&MEDIASUBTYPE_UYVY), LAVOutPixFmt_UYVY);
    CHECK_EQ(conv.GetOutputBySubtype(&MEDIASUBTYPE_AYUV), LAVOutPixFmt_AYUV);
    CHECK_EQ(conv.GetOutputBySubtype(&MEDIASUBTYPE_RGB32), LAVOutPixFmt_RGB32);
    CHECK_EQ(conv.GetOutputBySubtype(&MEDIASUBTYPE_YV16), LAVOutPixFmt_YV16);
    CHECK_EQ(conv.GetOutputBySubtype(&MEDIASUBTYPE_YV24), LAVOutPixFmt_YV24);
    const FOURCCMap v210Guid('012v');
    CHECK_EQ(conv.GetOutputBySubtype(&v210Guid), LAVOutPixFmt_v210);
    CHECK_EQ(conv.GetOutputBySubtype(&MEDIASUBTYPE_P210), LAVOutPixFmt_P210);
    CHECK_EQ(conv.GetOutputBySubtype(&MEDIASUBTYPE_P016), LAVOutPixFmt_P016);
    CHECK(conv.GetImageSize(64, 48, LAVOutPixFmt_v210) == ((((64 + 47) / 48) * 128) * 48));
    conv.SetOutputPixFmt(LAVOutPixFmt_None);
    CHECK(conv.GetImageSize(64, 48, LAVOutPixFmt_None) == static_cast<DWORD>(64 * 48 * 16));
    conv.SetOutputPixFmt(LAVOutPixFmt_YV12);
    CHECK(conv.GetImageSize(64, 48, LAVOutPixFmt_None) == ((64 * 48 * 12) >> 3));

    settings.SetPixelFormat(LAVOutPixFmt_YV12, FALSE);
    CHECK_EQ(settings.GetPixelFormat(LAVOutPixFmt_YV12), FALSE);
    settings.SetPixelFormat(LAVOutPixFmt_YV12, TRUE);
    CHECK_EQ(settings.GetDitherMode(), LAVDither_Ordered);
    settings.SetDitherMode(LAVDither_Random);
    CHECK_EQ(settings.GetDitherMode(), LAVDither_Random);
    settings.SetRGBOutputRange(2);
    CHECK_EQ(settings.GetRGBOutputRange(), 2U);
    settings.SetRGBOutputRange(0);
    settings.SetDeinterlacingMode(DeintMode_Force);
    CHECK_EQ(settings.GetDeinterlacingMode(), DeintMode_Force);
    settings.SetDeinterlacingMode(DeintMode_Disable);

    LAVFrame src{ make_yuv420(64, 48, 80, 90, 160) };
    const BYTE *planes[4U]{ src.data[0U], src.data[1U], src.data[2U], nullptr };
    const std::ptrdiff_t strides[4U]{ src.stride[0U], src.stride[1U], src.stride[2U], 0 };
    conv.SetInputFmt(LAVPixFmt_YUV420, 8);
    conv.SetOutputPixFmt(LAVOutPixFmt_RGB24);
    const DWORD rgbSize{ conv.GetImageSize(64, 48, LAVOutPixFmt_RGB24) };
    std::uint8_t *rgb601{ aligned_buffer(rgbSize) };
    std::uint8_t *rgb709{ aligned_buffer(rgbSize) };
    std::uint8_t *rgbYcgco{ aligned_buffer(rgbSize) };
    DXVA2_ExtendedFormat props601{};
    props601.VideoTransferMatrix = DXVA2_VideoTransferMatrix_BT601;
    conv.SetColorProps(props601, 0);
    CHECK_EQ(conv.Convert(planes, strides, rgb601, 64, 48, 64, 48), S_OK);
    DXVA2_ExtendedFormat props709{};
    props709.VideoTransferMatrix = DXVA2_VideoTransferMatrix_BT709;
    conv.SetColorProps(props709, 0);
    CHECK_EQ(conv.Convert(planes, strides, rgb709, 64, 48, 64, 48), S_OK);
    DXVA2_ExtendedFormat propsYcgco{};
    propsYcgco.VideoTransferMatrix = 7;
    conv.SetColorProps(propsYcgco, 0);
    CHECK_EQ(conv.Convert(planes, strides, rgbYcgco, 64, 48, 64, 48), S_OK);
    CHECK((rgb601[0U] != rgb709[0U]) || (rgb601[1U] != rgb709[1U]) || (rgb601[2U] != rgb709[2U]));
    CHECK((rgbYcgco[0U] != 0) || (rgbYcgco[1U] != 0) || (rgbYcgco[2U] != 0));
    _aligned_free(rgb601);
    _aligned_free(rgb709);
    _aligned_free(rgbYcgco);

    CMediaType mt;
    conv.GetMediaType(&mt, 0, 64, 48, 4, 3, 400000, FALSE, TRUE);
    CHECK(mt.majortype == MEDIATYPE_Video);
    CHECK(conv.GetNumMediaTypes() > 0);
    for (int i{ 0 }; i < LAVOutPixFmt_NB; ++i)
    {
        settings.SetPixelFormat(static_cast<LAVOutPixFmts>(i), FALSE);
    }
    CHECK_EQ(conv.GetNumMediaTypes(), static_cast<int>(LAVOutPixFmt_NB));
    for (int i{ 0 }; i < LAVOutPixFmt_NB; ++i)
    {
        settings.SetPixelFormat(static_cast<LAVOutPixFmts>(i), TRUE);
    }

    settings.SetDitherMode(LAVDither_Random);
    LAVFrame yuv10{ make_planar(LAVPixFmt_YUV420bX, 10, 64, 48, 800, 400, 600) };
    const BYTE *p10[4U]{ yuv10.data[0U], yuv10.data[1U], yuv10.data[2U], nullptr };
    const std::ptrdiff_t s10[4U]{ yuv10.stride[0U], yuv10.stride[1U], yuv10.stride[2U], 0 };
    conv.SetInputFmt(LAVPixFmt_YUV420bX, 10);
    conv.SetOutputPixFmt(LAVOutPixFmt_RGB32);
    const DWORD rgb32Size{ conv.GetImageSize(64, 48, LAVOutPixFmt_RGB32) };
    std::uint8_t *randRgb{ aligned_buffer(rgb32Size) };
    CHECK_EQ(conv.Convert(p10, s10, randRgb, 64, 48, 64, 48), S_OK);
    CHECK((randRgb[0U] != 0) || (randRgb[1U] != 0) || (randRgb[2U] != 0));
    _aligned_free(randRgb);
    FreeLAVFrameBuffers(&yuv10);

    LAVFrame yuv422{ make_planar(LAVPixFmt_YUV422, 8, 64, 48, 80, 90, 160) };
    const BYTE *p422[4U]{ yuv422.data[0U], yuv422.data[1U], yuv422.data[2U], nullptr };
    const std::ptrdiff_t s422[4U]{ yuv422.stride[0U], yuv422.stride[1U], yuv422.stride[2U], 0 };
    conv.SetInputFmt(LAVPixFmt_YUV422, 8);
    conv.SetOutputPixFmt(LAVOutPixFmt_YUY2);
    const DWORD yuy2Size{ conv.GetImageSize(64, 48, LAVOutPixFmt_YUY2) };
    std::uint8_t *yuy2{ aligned_buffer(yuy2Size) };
    CHECK_EQ(conv.Convert(p422, s422, yuy2, 64, 48, 64, 48), S_OK);
    CHECK_EQ(yuy2[0U], 80);
    CHECK_EQ(yuy2[1U], 90);
    CHECK_EQ(yuy2[3U], 160);
    _aligned_free(yuy2);

    std::uint8_t *yuy2Off{ aligned_buffer(yuy2Size + 8U) };
    CHECK_EQ(conv.Convert(p422, s422, yuy2Off + 1, 64, 48, 64, 48), S_OK);
    _aligned_free(yuy2Off);
    FreeLAVFrameBuffers(&yuv422);

    LAVFrame nvsrc{};
    nvsrc.width = 64;
    nvsrc.height = 48;
    nvsrc.format = LAVPixFmt_NV12;
    nvsrc.bpp = 8;
    AllocLAVFrameBuffers(&nvsrc);
    std::memset(nvsrc.data[0U], 80, static_cast<std::size_t>(nvsrc.stride[0U]) * 48U);
    std::memset(nvsrc.data[1U], 90, static_cast<std::size_t>(nvsrc.stride[1U]) * 24U);
    conv.SetInputFmt(LAVPixFmt_NV12, 8);
    conv.SetOutputPixFmt(LAVOutPixFmt_NV12);
    nvsrc.direct = true;
    nvsrc.direct_lock = &unit_direct_lock;
    nvsrc.direct_unlock = &unit_direct_unlock;
    CHECK(conv.IsDirectModeSupported(reinterpret_cast<std::uintptr_t>(nvsrc.data[0U]), nvsrc.stride[0U]));
    std::uint8_t *direct{ aligned_buffer(conv.GetImageSize(64, 48, LAVOutPixFmt_NV12)) };
    CHECK(SUCCEEDED(conv.ConvertDirect(&nvsrc, direct, 64, 48, 64, 48)));
    CHECK_EQ(direct[0U], 80);
    _aligned_free(direct);
    FreeLAVFrameBuffers(&nvsrc);
    FreeLAVFrameBuffers(&src);
}

LAV_TEST(pixconv, remaining_rgb_and_high_depth)
{
    StubVideoSettings settings;
    CLAVPixFmtConverter conv;
    conv.SetSettings(&settings);
    conv.SetColorProps(DXVA2_ExtendedFormat{}, 2);

    LAVFrame nv12src{};
    nv12src.width = 64;
    nv12src.height = 48;
    nv12src.format = LAVPixFmt_NV12;
    nv12src.bpp = 8;
    AllocLAVFrameBuffers(&nv12src);
    std::memset(nv12src.data[0U], 80, static_cast<std::size_t>(nv12src.stride[0U]) * 48U);
    std::memset(nv12src.data[1U], 128, static_cast<std::size_t>(nv12src.stride[1U]) * 24U);
    const BYTE *pnv[4U]{ nv12src.data[0U], nv12src.data[1U], nullptr, nullptr };
    const std::ptrdiff_t snv[4U]{ nv12src.stride[0U], nv12src.stride[1U], 0, 0 };
    conv.SetInputFmt(LAVPixFmt_NV12, 8);
    conv.SetOutputPixFmt(LAVOutPixFmt_RGB32);
    const DWORD rgb_size{ conv.GetImageSize(64, 48, LAVOutPixFmt_RGB32) };
    std::uint8_t *rgbNv{ aligned_buffer(rgb_size) };
    CHECK_EQ(conv.Convert(pnv, snv, rgbNv, 64, 48, 64, 48), S_OK);
    CHECK((rgbNv[0U] != 0) || (rgbNv[1U] != 0) || (rgbNv[2U] != 0));
    _aligned_free(rgbNv);
    FreeLAVFrameBuffers(&nv12src);

    LAVFrame yuv422{ make_planar(LAVPixFmt_YUV422, 8, 64, 48, 80, 90, 160) };
    const BYTE *p422[4U]{ yuv422.data[0U], yuv422.data[1U], yuv422.data[2U], nullptr };
    const std::ptrdiff_t s422[4U]{ yuv422.stride[0U], yuv422.stride[1U], yuv422.stride[2U], 0 };
    conv.SetInputFmt(LAVPixFmt_YUV422, 8);
    conv.SetOutputPixFmt(LAVOutPixFmt_RGB32);
    std::uint8_t *rgb422{ aligned_buffer(rgb_size) };
    CHECK_EQ(conv.Convert(p422, s422, rgb422, 64, 48, 64, 48), S_OK);
    CHECK((rgb422[0U] != 0) || (rgb422[1U] != 0) || (rgb422[2U] != 0));
    _aligned_free(rgb422);
    FreeLAVFrameBuffers(&yuv422);

    LAVFrame yuv444{ make_planar(LAVPixFmt_YUV444, 8, 64, 48, 70, 100, 140) };
    const BYTE *p444[4U]{ yuv444.data[0U], yuv444.data[1U], yuv444.data[2U], nullptr };
    const std::ptrdiff_t s444[4U]{ yuv444.stride[0U], yuv444.stride[1U], yuv444.stride[2U], 0 };
    conv.SetInputFmt(LAVPixFmt_YUV444, 8);
    conv.SetOutputPixFmt(LAVOutPixFmt_RGB32);
    std::uint8_t *rgb444{ aligned_buffer(rgb_size) };
    CHECK_EQ(conv.Convert(p444, s444, rgb444, 64, 48, 64, 48), S_OK);
    CHECK((rgb444[0U] != 0) || (rgb444[1U] != 0) || (rgb444[2U] != 0));
    _aligned_free(rgb444);
    FreeLAVFrameBuffers(&yuv444);

    LAVFrame p016{};
    p016.width = 64;
    p016.height = 48;
    p016.format = LAVPixFmt_P016;
    p016.bpp = 16;
    AllocLAVFrameBuffers(&p016);
    auto *y16{ reinterpret_cast<std::uint16_t *>(p016.data[0U]) };
    for (int i{ 0 }; i < ((p016.stride[0U] / 2) * 48); ++i)
    {
        y16[i] = 0xA500;
    }
    const BYTE *pp16[4U]{ p016.data[0U], p016.data[1U], nullptr, nullptr };
    const std::ptrdiff_t sp16[4U]{ p016.stride[0U], p016.stride[1U], 0, 0 };
    conv.SetInputFmt(LAVPixFmt_P016, 16);
    conv.SetOutputPixFmt(LAVOutPixFmt_RGB32);
    std::uint8_t *rgbP016{ aligned_buffer(rgb_size) };
    CHECK_EQ(conv.Convert(pp16, sp16, rgbP016, 64, 48, 64, 48), S_OK);
    CHECK((rgbP016[0U] != 0) || (rgbP016[1U] != 0) || (rgbP016[2U] != 0));
    _aligned_free(rgbP016);

    conv.SetOutputPixFmt(LAVOutPixFmt_P016);
    const DWORD p016_size{ conv.GetImageSize(64, 48, LAVOutPixFmt_P016) };
    std::uint8_t *p016copy{ aligned_buffer(p016_size) };
    CHECK_EQ(conv.Convert(pp16, sp16, p016copy, 64, 48, 64, 48), S_OK);
    CHECK_EQ(reinterpret_cast<std::uint16_t *>(p016copy)[0U], 0xA500);
    _aligned_free(p016copy);
    FreeLAVFrameBuffers(&p016);

    LAVFrame yuv42016{ make_planar(LAVPixFmt_YUV420bX, 16, 64, 48, 0xA500, 0x8000, 0x8000) };
    const BYTE *p42016[4U]{ yuv42016.data[0U], yuv42016.data[1U], yuv42016.data[2U], nullptr };
    const std::ptrdiff_t s42016[4U]{ yuv42016.stride[0U], yuv42016.stride[1U], yuv42016.stride[2U], 0 };
    conv.SetInputFmt(LAVPixFmt_YUV420bX, 16);
    conv.SetOutputPixFmt(LAVOutPixFmt_P016);
    std::uint8_t *p016from420{ aligned_buffer(p016_size) };
    CHECK_EQ(conv.Convert(p42016, s42016, p016from420, 64, 48, 64, 48), S_OK);
    CHECK_EQ(reinterpret_cast<std::uint16_t *>(p016from420)[0U], 0xA500);
    _aligned_free(p016from420);
    FreeLAVFrameBuffers(&yuv42016);
}

LAV_TEST(pixconv, leftover_remaining_paths)
{
    StubVideoSettings settings;
    CLAVPixFmtConverter conv;
    conv.SetSettings(&settings);

    LAVFrame src{ make_yuv420(64, 48, 80, 90, 160) };
    const BYTE *planes[4U]{ src.data[0U], src.data[1U], src.data[2U], nullptr };
    const std::ptrdiff_t strides[4U]{ src.stride[0U], src.stride[1U], src.stride[2U], 0 };
    conv.SetInputFmt(LAVPixFmt_YUV420, 8);
    conv.SetOutputPixFmt(LAVOutPixFmt_YV16);
    const DWORD yv16_size{ conv.GetImageSize(64, 48, LAVOutPixFmt_YV16) };
    std::uint8_t *yv16{ aligned_buffer(yv16_size) };
    CHECK_EQ(conv.Convert(planes, strides, yv16, 64, 48, 64, 48), S_OK);
    CHECK_EQ(yv16[0U], 80);
    _aligned_free(yv16);

    conv.SetOutputPixFmt(LAVOutPixFmt_YV12);
    std::uint8_t *wide{ aligned_buffer(conv.GetImageSize(72, 48, LAVOutPixFmt_YV12)) };
    CHECK_EQ(conv.Convert(planes, strides, wide, 64, 48, 72, 48), S_OK);
    CHECK_EQ(wide[0U], 80);
    _aligned_free(wide);

    for (int fmt{ 0 }; fmt < static_cast<int>(LAVOutPixFmt_NB); ++fmt)
    {
        settings.SetPixelFormat(static_cast<LAVOutPixFmts>(fmt), FALSE);
    }
    settings.SetPixelFormat(LAVOutPixFmt_P016, TRUE);
    conv.SetInputFmt(LAVPixFmt_P016, 16);
    CHECK_EQ(conv.GetPreferredOutput(), LAVOutPixFmt_P016);
    for (int fmt{ 0 }; fmt < static_cast<int>(LAVOutPixFmt_NB); ++fmt)
    {
        settings.SetPixelFormat(static_cast<LAVOutPixFmts>(fmt), TRUE);
    }

    LAVFrame y216{};
    y216.width = 64;
    y216.height = 48;
    y216.format = LAVPixFmt_Y216;
    y216.bpp = 16;
    AllocLAVFrameBuffers(&y216);
    auto *packed{ reinterpret_cast<std::uint16_t *>(y216.data[0U]) };
    for (int i{ 0 }; i < ((y216.stride[0U] / 2) * 48); i += 4)
    {
        packed[i] = 0xA500;
        packed[i + 1] = 0x4000;
        packed[i + 2] = 0xA500;
        packed[i + 3] = 0x6000;
    }
    const BYTE *py[4U]{ y216.data[0U], nullptr, nullptr, nullptr };
    const std::ptrdiff_t sy[4U]{ y216.stride[0U], 0, 0, 0 };
    conv.SetInputFmt(LAVPixFmt_Y216, 16);
    conv.SetOutputPixFmt(LAVOutPixFmt_P216);
    const DWORD p216_size{ conv.GetImageSize(64, 48, LAVOutPixFmt_P216) };
    std::uint8_t *p216{ aligned_buffer(p216_size) };
    CHECK_EQ(conv.Convert(py, sy, p216, 64, 48, 64, 48), S_OK);
    CHECK(reinterpret_cast<std::uint16_t *>(p216)[0U] != 0);
    _aligned_free(p216);
    FreeLAVFrameBuffers(&y216);

    LAVFrame rgb48{};
    rgb48.width = 63;
    rgb48.height = 48;
    rgb48.format = LAVPixFmt_RGB48;
    rgb48.bpp = 16;
    AllocLAVFrameBuffers(&rgb48);
    std::memset(rgb48.data[0U], 0x40, static_cast<std::size_t>(rgb48.stride[0U] * 48));
    const BYTE *prgb[4U]{ rgb48.data[0U], nullptr, nullptr, nullptr };
    const std::ptrdiff_t srgb[4U]{ rgb48.stride[0U], 0, 0, 0 };
    conv.SetInputFmt(LAVPixFmt_RGB48, 16);
    conv.SetOutputPixFmt(LAVOutPixFmt_RGB32);
    const DWORD rgb32_size{ conv.GetImageSize(64, 48, LAVOutPixFmt_RGB32) };
    std::uint8_t *rgb32{ aligned_buffer(rgb32_size) };
    CHECK_EQ(conv.Convert(prgb, srgb, rgb32, 63, 48, 64, 48), S_OK);
    _aligned_free(rgb32);
    FreeLAVFrameBuffers(&rgb48);

    DXVA2_ExtendedFormat props{};
    props.VideoTransferMatrix = DXVA2_VideoTransferMatrix_SMPTE240M;
    conv.SetColorProps(props, 0);
    conv.SetInputFmt(LAVPixFmt_YUV420, 8);
    conv.SetOutputPixFmt(LAVOutPixFmt_RGB32);
    std::uint8_t *rgb240{ aligned_buffer(rgb32_size) };
    CHECK_EQ(conv.Convert(planes, strides, rgb240, 64, 48, 64, 48), S_OK);
    _aligned_free(rgb240);
    props.VideoTransferMatrix = 6;
    conv.SetColorProps(props, 0);
    std::uint8_t *rgbFcc{ aligned_buffer(rgb32_size) };
    CHECK_EQ(conv.Convert(planes, strides, rgbFcc, 64, 48, 64, 48), S_OK);
    _aligned_free(rgbFcc);
    props.VideoTransferMatrix = MFVideoTransferMatrix_BT2020_10;
    conv.SetColorProps(props, 0);
    std::uint8_t *rgb2020{ aligned_buffer(rgb32_size) };
    CHECK_EQ(conv.Convert(planes, strides, rgb2020, 64, 48, 64, 48), S_OK);
    _aligned_free(rgb2020);

    conv.SetOutputPixFmt(LAVOutPixFmt_YV12);
    const DWORD yv12_size{ conv.GetImageSize(64, 48, LAVOutPixFmt_YV12) };
    std::uint8_t *ident{ aligned_buffer(yv12_size) };
    conv.SetInputFmt(LAVPixFmt_YUV420, 8);
    conv.SetOutputPixFmt(LAVOutPixFmt_YV12);
    CHECK_EQ(conv.Convert(planes, strides, ident, 64, 48, 64, 48), S_OK);
    CHECK_EQ(ident[0U], 80);
    _aligned_free(ident);

    LAVFrame yuy2Nv{};
    yuy2Nv.width = 64;
    yuy2Nv.height = 48;
    yuy2Nv.format = LAVPixFmt_YUY2;
    yuy2Nv.bpp = 8;
    AllocLAVFrameBuffers(&yuy2Nv);
    for (int i{ 0 }; i < (yuy2Nv.stride[0U] * 48); i += 4)
    {
        yuy2Nv.data[0U][i] = 80;
        yuy2Nv.data[0U][i + 1] = 90;
        yuy2Nv.data[0U][i + 2] = 80;
        yuy2Nv.data[0U][i + 3] = 160;
    }
    const BYTE *pyuyNv[4U]{ yuy2Nv.data[0U], nullptr, nullptr, nullptr };
    const std::ptrdiff_t syuyNv[4U]{ yuy2Nv.stride[0U], 0, 0, 0 };
    conv.SetInputFmt(LAVPixFmt_YUY2, 8);
    conv.SetOutputPixFmt(LAVOutPixFmt_NV12);
    const DWORD nv12Yuy{ conv.GetImageSize(64, 48, LAVOutPixFmt_NV12) };
    std::uint8_t *fromYuyNv{ aligned_buffer(nv12Yuy) };
    CHECK_EQ(conv.Convert(pyuyNv, syuyNv, fromYuyNv, 64, 48, 64, 48), S_OK);
    CHECK_EQ(fromYuyNv[0U], 80);
    _aligned_free(fromYuyNv);
    FreeLAVFrameBuffers(&yuy2Nv);

    conv.SetInputFmt(LAVPixFmt_YUV420, 8);
    conv.SetOutputPixFmt(LAVOutPixFmt_P010);
    const DWORD p010From8{ conv.GetImageSize(64, 48, LAVOutPixFmt_P010) };
    std::uint8_t *p0108{ aligned_buffer(p010From8) };
    CHECK_EQ(conv.Convert(planes, strides, p0108, 64, 48, 64, 48), S_OK);
    CHECK_EQ(reinterpret_cast<std::uint16_t *>(p0108)[0U], static_cast<std::uint16_t>(80 << 8));
    _aligned_free(p0108);

    CMediaType zeroAr;
    conv.SetInputFmt(LAVPixFmt_YUV420, 8);
    conv.SetOutputPixFmt(LAVOutPixFmt_NV12);
    conv.GetMediaType(&zeroAr, 0, 64, 48, 0, 0, 400000, FALSE, FALSE);
    CHECK(zeroAr.formattype == FORMAT_VideoInfo2);
    const VIDEOINFOHEADER2 *zeroInfo{ reinterpret_cast<const VIDEOINFOHEADER2 *>(zeroAr.Format()) };
    CHECK(zeroInfo != nullptr);
    if (zeroInfo)
    {
        CHECK(zeroInfo->dwPictAspectRatioX > 0U);
        CHECK(zeroInfo->dwPictAspectRatioY > 0U);
    }

    LAVFrame ayuvIn{};
    ayuvIn.width = 16;
    ayuvIn.height = 16;
    ayuvIn.format = LAVPixFmt_AYUV;
    ayuvIn.bpp = 8;
    AllocLAVFrameBuffers(&ayuvIn);
    for (int row{ 0 }; row < 16; ++row)
    {
        for (int col{ 0 }; col < 16; ++col)
        {
            BYTE *px{ ayuvIn.data[0U] + (row * ayuvIn.stride[0U]) + (col * 4) };
            px[0U] = 140;
            px[1U] = 100;
            px[2U] = 70;
            px[3U] = 255;
        }
    }
    const BYTE *payuv[4U]{ ayuvIn.data[0U], nullptr, nullptr, nullptr };
    const std::ptrdiff_t sayuv[4U]{ ayuvIn.stride[0U], 0, 0, 0 };
    conv.SetInputFmt(LAVPixFmt_AYUV, 8);
    conv.SetOutputPixFmt(LAVOutPixFmt_YV24);
    const DWORD yv24Size{ conv.GetImageSize(16, 16, LAVOutPixFmt_YV24) };
    std::uint8_t *fromAyuv{ aligned_buffer(yv24Size) };
    CHECK(fromAyuv != nullptr);
    if (fromAyuv)
    {
        CHECK_EQ(conv.Convert(payuv, sayuv, fromAyuv, 16, 16, 16, 16), S_OK);
        CHECK_EQ(fromAyuv[0U], 70);
        _aligned_free(fromAyuv);
    }
    conv.SetOutputPixFmt(LAVOutPixFmt_AYUV);
    const DWORD ayuvIdSize{ conv.GetImageSize(16, 16, LAVOutPixFmt_AYUV) };
    std::uint8_t *ayuvOut{ aligned_buffer(ayuvIdSize) };
    CHECK(ayuvOut != nullptr);
    if (ayuvOut)
    {
        CHECK_EQ(conv.Convert(payuv, sayuv, ayuvOut, 16, 16, 16, 16), S_OK);
        CHECK_EQ(ayuvOut[0U], 140);
        CHECK_EQ(ayuvOut[1U], 100);
        CHECK_EQ(ayuvOut[2U], 70);
        CHECK_EQ(ayuvOut[3U], 255);
        _aligned_free(ayuvOut);
    }
    FreeLAVFrameBuffers(&ayuvIn);

    LAVFrame yuyPad{};
    yuyPad.width = 4;
    yuyPad.height = 2;
    yuyPad.format = LAVPixFmt_YUY2;
    yuyPad.bpp = 8;
    AllocLAVFrameBuffers(&yuyPad, 16);
    CHECK(yuyPad.stride[0U] >= 8);
    FreeLAVFrameBuffers(&yuyPad);

    LAVFrame rgb32Id{};
    rgb32Id.width = 16;
    rgb32Id.height = 16;
    rgb32Id.format = LAVPixFmt_RGB32;
    rgb32Id.bpp = 8;
    AllocLAVFrameBuffers(&rgb32Id);
    rgb32Id.data[0U][0U] = 11;
    rgb32Id.data[0U][1U] = 22;
    rgb32Id.data[0U][2U] = 33;
    rgb32Id.data[0U][3U] = 44;
    const BYTE *prgb32[4U]{ rgb32Id.data[0U], nullptr, nullptr, nullptr };
    const std::ptrdiff_t srgb32[4U]{ rgb32Id.stride[0U], 0, 0, 0 };
    conv.SetInputFmt(LAVPixFmt_RGB32, 8);
    conv.SetOutputPixFmt(LAVOutPixFmt_RGB32);
    const DWORD rgb32IdSize{ conv.GetImageSize(16, 16, LAVOutPixFmt_RGB32) };
    std::uint8_t *rgb32Out{ aligned_buffer(rgb32IdSize) };
    CHECK(rgb32Out != nullptr);
    if (rgb32Out)
    {
        CHECK_EQ(conv.Convert(prgb32, srgb32, rgb32Out, 16, 16, 16, 16), S_OK);
        CHECK_EQ(rgb32Out[0U], 11);
        CHECK_EQ(rgb32Out[1U], 22);
        CHECK_EQ(rgb32Out[2U], 33);
        _aligned_free(rgb32Out);
    }
    FreeLAVFrameBuffers(&rgb32Id);

    LAVFrame rgb24Id{};
    rgb24Id.width = 16;
    rgb24Id.height = 16;
    rgb24Id.format = LAVPixFmt_RGB24;
    rgb24Id.bpp = 8;
    AllocLAVFrameBuffers(&rgb24Id);
    rgb24Id.data[0U][0U] = 9;
    rgb24Id.data[0U][1U] = 8;
    rgb24Id.data[0U][2U] = 7;
    const BYTE *prgb24[4U]{ rgb24Id.data[0U], nullptr, nullptr, nullptr };
    const std::ptrdiff_t srgb24[4U]{ rgb24Id.stride[0U], 0, 0, 0 };
    conv.SetInputFmt(LAVPixFmt_RGB24, 8);
    conv.SetOutputPixFmt(LAVOutPixFmt_RGB24);
    const DWORD rgb24Size{ conv.GetImageSize(16, 16, LAVOutPixFmt_RGB24) };
    std::uint8_t *rgb24Out{ aligned_buffer(rgb24Size) };
    CHECK(rgb24Out != nullptr);
    if (rgb24Out)
    {
        CHECK_EQ(conv.Convert(prgb24, srgb24, rgb24Out, 16, 16, 16, 16), S_OK);
        CHECK_EQ(rgb24Out[0U], 9);
        CHECK_EQ(rgb24Out[1U], 8);
        CHECK_EQ(rgb24Out[2U], 7);
        _aligned_free(rgb24Out);
    }
    FreeLAVFrameBuffers(&rgb24Id);

    LAVFrame yuyId{};
    yuyId.width = 16;
    yuyId.height = 16;
    yuyId.format = LAVPixFmt_YUY2;
    yuyId.bpp = 8;
    AllocLAVFrameBuffers(&yuyId);
    yuyId.data[0U][0U] = 80;
    yuyId.data[0U][1U] = 90;
    yuyId.data[0U][2U] = 80;
    yuyId.data[0U][3U] = 160;
    const BYTE *pyuyId[4U]{ yuyId.data[0U], nullptr, nullptr, nullptr };
    const std::ptrdiff_t syuyId[4U]{ yuyId.stride[0U], 0, 0, 0 };
    conv.SetInputFmt(LAVPixFmt_YUY2, 8);
    conv.SetOutputPixFmt(LAVOutPixFmt_YUY2);
    const DWORD yuyIdSize{ conv.GetImageSize(16, 16, LAVOutPixFmt_YUY2) };
    std::uint8_t *yuyIdOut{ aligned_buffer(yuyIdSize) };
    CHECK(yuyIdOut != nullptr);
    if (yuyIdOut)
    {
        CHECK_EQ(conv.Convert(pyuyId, syuyId, yuyIdOut, 16, 16, 16, 16), S_OK);
        CHECK_EQ(yuyIdOut[0U], 80);
        CHECK_EQ(yuyIdOut[1U], 90);
        CHECK_EQ(yuyIdOut[3U], 160);
        _aligned_free(yuyIdOut);
    }
    FreeLAVFrameBuffers(&yuyId);

    LAVFrame argbId{};
    argbId.width = 16;
    argbId.height = 16;
    argbId.format = LAVPixFmt_ARGB32;
    argbId.bpp = 8;
    AllocLAVFrameBuffers(&argbId);
    argbId.data[0U][0U] = 11;
    argbId.data[0U][1U] = 22;
    argbId.data[0U][2U] = 33;
    argbId.data[0U][3U] = 44;
    const BYTE *pargb[4U]{ argbId.data[0U], nullptr, nullptr, nullptr };
    const std::ptrdiff_t sargb[4U]{ argbId.stride[0U], 0, 0, 0 };
    conv.SetInputFmt(LAVPixFmt_ARGB32, 8);
    conv.SetOutputPixFmt(LAVOutPixFmt_RGB32);
    const DWORD argbSize{ conv.GetImageSize(16, 16, LAVOutPixFmt_RGB32) };
    std::uint8_t *argbOut{ aligned_buffer(argbSize) };
    CHECK(argbOut != nullptr);
    if (argbOut)
    {
        CHECK_EQ(conv.Convert(pargb, sargb, argbOut, 16, 16, 16, 16), S_OK);
        CHECK_EQ(argbOut[0U], 11);
        CHECK_EQ(argbOut[1U], 22);
        CHECK_EQ(argbOut[2U], 33);
        _aligned_free(argbOut);
    }
    FreeLAVFrameBuffers(&argbId);

    LAVFrame y410Id{};
    y410Id.width = 16;
    y410Id.height = 16;
    y410Id.format = LAVPixFmt_Y410;
    y410Id.bpp = 10;
    AllocLAVFrameBuffers(&y410Id);
    y410Id.data[0U][0U] = 0x21;
    y410Id.data[0U][1U] = 0x43;
    y410Id.data[0U][2U] = 0x65;
    y410Id.data[0U][3U] = 0x87;
    const BYTE *py410[4U]{ y410Id.data[0U], nullptr, nullptr, nullptr };
    const std::ptrdiff_t sy410[4U]{ y410Id.stride[0U], 0, 0, 0 };
    conv.SetInputFmt(LAVPixFmt_Y410, 10);
    conv.SetOutputPixFmt(LAVOutPixFmt_Y410);
    const DWORD y410Size{ conv.GetImageSize(16, 16, LAVOutPixFmt_Y410) };
    std::uint8_t *y410Out{ aligned_buffer(y410Size) };
    CHECK(y410Out != nullptr);
    if (y410Out)
    {
        CHECK_EQ(conv.Convert(py410, sy410, y410Out, 16, 16, 16, 16), S_OK);
        CHECK_EQ(y410Out[0U], 0x21);
        CHECK_EQ(y410Out[1U], 0x43);
        CHECK_EQ(y410Out[2U], 0x65);
        CHECK_EQ(y410Out[3U], 0x87);
        _aligned_free(y410Out);
    }
    FreeLAVFrameBuffers(&y410Id);

    LAVFrame y416Id{};
    y416Id.width = 16;
    y416Id.height = 16;
    y416Id.format = LAVPixFmt_Y416;
    y416Id.bpp = 16;
    AllocLAVFrameBuffers(&y416Id);
    y416Id.data[0U][0U] = 0x10;
    y416Id.data[0U][1U] = 0x32;
    y416Id.data[0U][2U] = 0x54;
    y416Id.data[0U][3U] = 0x76;
    y416Id.data[0U][4U] = 0x98;
    y416Id.data[0U][5U] = 0xBA;
    y416Id.data[0U][6U] = 0xDC;
    y416Id.data[0U][7U] = 0xFE;
    const BYTE *py416[4U]{ y416Id.data[0U], nullptr, nullptr, nullptr };
    const std::ptrdiff_t sy416[4U]{ y416Id.stride[0U], 0, 0, 0 };
    conv.SetInputFmt(LAVPixFmt_Y416, 16);
    conv.SetOutputPixFmt(LAVOutPixFmt_Y416);
    const DWORD y416Size{ conv.GetImageSize(16, 16, LAVOutPixFmt_Y416) };
    std::uint8_t *y416Out{ aligned_buffer(y416Size) };
    CHECK(y416Out != nullptr);
    if (y416Out)
    {
        CHECK_EQ(conv.Convert(py416, sy416, y416Out, 16, 16, 16, 16), S_OK);
        CHECK_EQ(y416Out[0U], 0x10);
        CHECK_EQ(y416Out[7U], 0xFE);
        _aligned_free(y416Out);
    }
    FreeLAVFrameBuffers(&y416Id);

    LAVFrame rgb48Id{};
    rgb48Id.width = 16;
    rgb48Id.height = 16;
    rgb48Id.format = LAVPixFmt_RGB48;
    rgb48Id.bpp = 16;
    AllocLAVFrameBuffers(&rgb48Id);
    auto *rgb48px{ reinterpret_cast<std::uint16_t *>(rgb48Id.data[0U]) };
    rgb48px[0U] = 0x1100;
    rgb48px[1U] = 0x2200;
    rgb48px[2U] = 0x3300;
    const BYTE *prgb48[4U]{ rgb48Id.data[0U], nullptr, nullptr, nullptr };
    const std::ptrdiff_t srgb48[4U]{ rgb48Id.stride[0U], 0, 0, 0 };
    conv.SetInputFmt(LAVPixFmt_RGB48, 16);
    conv.SetOutputPixFmt(LAVOutPixFmt_RGB48);
    const DWORD rgb48Size{ conv.GetImageSize(16, 16, LAVOutPixFmt_RGB48) };
    std::uint8_t *rgb48Out{ aligned_buffer(rgb48Size) };
    CHECK(rgb48Out != nullptr);
    if (rgb48Out)
    {
        CHECK_EQ(conv.Convert(prgb48, srgb48, rgb48Out, 16, 16, 16, 16), S_OK);
        CHECK_EQ(reinterpret_cast<std::uint16_t *>(rgb48Out)[0U], 0x1100);
        CHECK_EQ(reinterpret_cast<std::uint16_t *>(rgb48Out)[1U], 0x2200);
        CHECK_EQ(reinterpret_cast<std::uint16_t *>(rgb48Out)[2U], 0x3300);
        _aligned_free(rgb48Out);
    }
    FreeLAVFrameBuffers(&rgb48Id);

    FreeLAVFrameBuffers(&src);
}

LAV_TEST(pixconv, leftover_planeheight_rgb32_and_direct)
{
    StubVideoSettings settings;
    CLAVPixFmtConverter conv;
    conv.SetSettings(&settings);

    LAVFrame src{ make_yuv420(64, 48, 80, 90, 160) };
    const BYTE *planes[4U]{ src.data[0U], src.data[1U], src.data[2U], nullptr };
    const std::ptrdiff_t strides[4U]{ src.stride[0U], src.stride[1U], src.stride[2U], 0 };
    conv.SetInputFmt(LAVPixFmt_YUV420, 8);
    conv.SetOutputPixFmt(LAVOutPixFmt_YV12);
    const DWORD paddedSize{ conv.GetImageSize(64, 50, LAVOutPixFmt_YV12) };
    std::uint8_t *paddedYv12{ aligned_buffer(paddedSize) };
    CHECK(paddedYv12 != nullptr);
    if (paddedYv12)
    {
        std::memset(paddedYv12, 0, paddedSize);
        CHECK_EQ(conv.Convert(planes, strides, paddedYv12, 64, 48, 64, 50), S_OK);
        CHECK_EQ(paddedYv12[0U], 80);
        CHECK_EQ(paddedYv12[64U * 50U], 160);
        _aligned_free(paddedYv12);
    }
    std::vector<std::uint8_t> unalignedPad((65U * 50U) + (33U * 25U * 2U) + 256U, 0);
    std::uint8_t *unalignedDst{ unalignedPad.data() + 1 };
    CHECK_EQ(conv.Convert(planes, strides, unalignedDst, 64, 48, 65, 50), S_OK);
    CHECK_EQ(unalignedDst[0U], 80);
    CHECK_EQ(unalignedDst[65U * 50U], 160);

    LAVFrame nv12{};
    nv12.width = 64;
    nv12.height = 48;
    nv12.format = LAVPixFmt_NV12;
    nv12.bpp = 8;
    AllocLAVFrameBuffers(&nv12);
    std::memset(nv12.data[0U], 80, static_cast<std::size_t>(nv12.stride[0U] * 48));
    for (int row{ 0 }; row < 24; ++row)
    {
        for (int col{ 0 }; col < 64; col += 2)
        {
            nv12.data[1U][(row * nv12.stride[1U]) + col] = 90;
            nv12.data[1U][(row * nv12.stride[1U]) + col + 1] = 160;
        }
    }
    nv12.direct = true;
    nv12.direct_lock = &unit_direct_lock;
    nv12.direct_unlock = &unit_direct_unlock;
    conv.SetInputFmt(LAVPixFmt_NV12, 8);
    conv.SetOutputPixFmt(LAVOutPixFmt_YV12);
    std::uint8_t *directPad{ aligned_buffer(paddedSize) };
    CHECK(directPad != nullptr);
    if (directPad)
    {
        std::memset(directPad, 0, paddedSize);
        CHECK_EQ(conv.ConvertDirect(&nv12, directPad, 64, 48, 64, 50), S_OK);
        CHECK_EQ(directPad[0U], 80);
        CHECK_EQ(directPad[64U * 50U], 160);
        _aligned_free(directPad);
    }
    FreeLAVFrameBuffers(&nv12);
    FreeLAVFrameBuffers(&src);

    LAVFrame rgb24{};
    rgb24.width = 16;
    rgb24.height = 16;
    rgb24.format = LAVPixFmt_RGB24;
    rgb24.bpp = 8;
    AllocLAVFrameBuffers(&rgb24);
    rgb24.data[0U][0U] = 9;
    rgb24.data[0U][1U] = 8;
    rgb24.data[0U][2U] = 7;
    const BYTE *prgb24[4U]{ rgb24.data[0U], nullptr, nullptr, nullptr };
    const std::ptrdiff_t srgb24[4U]{ rgb24.stride[0U], 0, 0, 0 };
    conv.SetInputFmt(LAVPixFmt_RGB24, 8);
    conv.SetOutputPixFmt(LAVOutPixFmt_RGB32);
    const DWORD rgb32Size{ conv.GetImageSize(16, 16, LAVOutPixFmt_RGB32) };
    std::uint8_t *rgb32Out{ aligned_buffer(rgb32Size) };
    CHECK(rgb32Out != nullptr);
    if (rgb32Out)
    {
        CHECK_EQ(conv.Convert(prgb24, srgb24, rgb32Out, 16, 16, 16, 16), S_OK);
        CHECK_EQ(rgb32Out[0U], 9);
        CHECK_EQ(rgb32Out[1U], 8);
        CHECK_EQ(rgb32Out[2U], 7);
        CHECK_EQ(rgb32Out[3U], 255);
        _aligned_free(rgb32Out);
    }
    FreeLAVFrameBuffers(&rgb24);

    LAVFrame ayuv{};
    ayuv.width = 16;
    ayuv.height = 16;
    ayuv.format = LAVPixFmt_AYUV;
    ayuv.bpp = 8;
    AllocLAVFrameBuffers(&ayuv);
    ayuv.data[0U][0U] = 140;
    ayuv.data[0U][1U] = 100;
    ayuv.data[0U][2U] = 70;
    ayuv.data[0U][3U] = 255;
    ayuv.direct = true;
    ayuv.direct_lock = &unit_direct_lock;
    ayuv.direct_unlock = &unit_direct_unlock;
    conv.SetInputFmt(LAVPixFmt_AYUV, 8);
    conv.SetOutputPixFmt(LAVOutPixFmt_AYUV);
    const DWORD ayuvSize{ conv.GetImageSize(16, 16, LAVOutPixFmt_AYUV) };
    std::uint8_t *ayuvOut{ aligned_buffer(ayuvSize) };
    CHECK(ayuvOut != nullptr);
    if (ayuvOut)
    {
        CHECK(conv.IsDirectModeSupported(reinterpret_cast<std::uintptr_t>(ayuvOut), 16));
        CHECK_EQ(conv.ConvertDirect(&ayuv, ayuvOut, 16, 16, 16, 16), S_OK);
        CHECK_EQ(ayuvOut[0U], 140);
        CHECK_EQ(ayuvOut[1U], 100);
        CHECK_EQ(ayuvOut[2U], 70);
        CHECK_EQ(ayuvOut[3U], 255);
        _aligned_free(ayuvOut);
    }
    FreeLAVFrameBuffers(&ayuv);

    LAVFrame y410{};
    y410.width = 16;
    y410.height = 16;
    y410.format = LAVPixFmt_Y410;
    y410.bpp = 10;
    AllocLAVFrameBuffers(&y410);
    y410.data[0U][0U] = 0x21;
    y410.data[0U][1U] = 0x43;
    y410.data[0U][2U] = 0x65;
    y410.data[0U][3U] = 0x87;
    y410.direct = true;
    y410.direct_lock = &unit_direct_lock;
    y410.direct_unlock = &unit_direct_unlock;
    conv.SetInputFmt(LAVPixFmt_Y410, 10);
    conv.SetOutputPixFmt(LAVOutPixFmt_Y410);
    const DWORD y410Size{ conv.GetImageSize(16, 16, LAVOutPixFmt_Y410) };
    std::uint8_t *y410Out{ aligned_buffer(y410Size) };
    CHECK(y410Out != nullptr);
    if (y410Out)
    {
        CHECK_EQ(conv.ConvertDirect(&y410, y410Out, 16, 16, 16, 16), S_OK);
        CHECK_EQ(y410Out[0U], 0x21);
        CHECK_EQ(y410Out[3U], 0x87);
        _aligned_free(y410Out);
    }
    FreeLAVFrameBuffers(&y410);

    LAVFrame y416{};
    y416.width = 16;
    y416.height = 16;
    y416.format = LAVPixFmt_Y416;
    y416.bpp = 16;
    AllocLAVFrameBuffers(&y416);
    y416.data[0U][0U] = 0x10;
    y416.data[0U][7U] = 0xFE;
    y416.direct = true;
    y416.direct_lock = &unit_direct_lock;
    y416.direct_unlock = &unit_direct_unlock;
    conv.SetInputFmt(LAVPixFmt_Y416, 16);
    conv.SetOutputPixFmt(LAVOutPixFmt_Y416);
    const DWORD y416Size{ conv.GetImageSize(16, 16, LAVOutPixFmt_Y416) };
    std::uint8_t *y416Out{ aligned_buffer(y416Size) };
    CHECK(y416Out != nullptr);
    if (y416Out)
    {
        CHECK_EQ(conv.ConvertDirect(&y416, y416Out, 16, 16, 16, 16), S_OK);
        CHECK_EQ(y416Out[0U], 0x10);
        CHECK_EQ(y416Out[7U], 0xFE);
        _aligned_free(y416Out);
    }
    FreeLAVFrameBuffers(&y416);
}

LAV_TEST(pixconv, leftover_shift_range_matrix_and_unpack)
{
    StubVideoSettings settings;
    CLAVPixFmtConverter conv;
    conv.SetSettings(&settings);

    LAVFrame yuv44410{ make_planar(LAVPixFmt_YUV444bX, 10, 64, 48, 800, 400, 600) };
    const BYTE *p44410[4U]{ yuv44410.data[0U], yuv44410.data[1U], yuv44410.data[2U], nullptr };
    const std::ptrdiff_t s44410[4U]{ yuv44410.stride[0U], yuv44410.stride[1U], yuv44410.stride[2U], 0 };
    conv.SetInputFmt(LAVPixFmt_YUV444bX, 10);
    conv.SetOutputPixFmt(LAVOutPixFmt_Y416);
    const DWORD y416Size{ conv.GetImageSize(64, 48, LAVOutPixFmt_Y416) };
    std::uint8_t *y416{ aligned_buffer(y416Size) };
    CHECK(y416 != nullptr);
    if (y416)
    {
        CHECK_EQ(conv.Convert(p44410, s44410, y416, 64, 48, 64, 48), S_OK);
        const std::uint16_t *y416p{ reinterpret_cast<std::uint16_t *>(y416) };
        CHECK_EQ(y416p[0U], static_cast<std::uint16_t>(400 << 6));
        CHECK_EQ(y416p[1U], static_cast<std::uint16_t>(800 << 6));
        CHECK_EQ(y416p[2U], static_cast<std::uint16_t>(600 << 6));
        CHECK_EQ(y416p[3U], 0xFFFF);
        _aligned_free(y416);
    }
    FreeLAVFrameBuffers(&yuv44410);

    LAVFrame yuv44416{ make_planar(LAVPixFmt_YUV444bX, 16, 64, 48, 0xC800, 0x6400, 0x9600) };
    const BYTE *p44416[4U]{ yuv44416.data[0U], yuv44416.data[1U], yuv44416.data[2U], nullptr };
    const std::ptrdiff_t s44416[4U]{ yuv44416.stride[0U], yuv44416.stride[1U], yuv44416.stride[2U], 0 };
    conv.SetInputFmt(LAVPixFmt_YUV444bX, 16);
    conv.SetOutputPixFmt(LAVOutPixFmt_Y410);
    const DWORD y410Size{ conv.GetImageSize(64, 48, LAVOutPixFmt_Y410) };
    std::uint8_t *y410From16{ aligned_buffer(y410Size) };
    CHECK(y410From16 != nullptr);
    if (y410From16)
    {
        CHECK_EQ(conv.Convert(p44416, s44416, y410From16, 64, 48, 64, 48), S_OK);
        const std::uint32_t packed{ *reinterpret_cast<std::uint32_t *>(y410From16) };
        CHECK(((packed >> 10) & 0x3FFU) >= 790U);
        CHECK(((packed >> 10) & 0x3FFU) <= 810U);
        _aligned_free(y410From16);
    }
    FreeLAVFrameBuffers(&yuv44416);

    LAVFrame yuv4449{ make_planar(LAVPixFmt_YUV444bX, 9, 64, 48, 400, 200, 300) };
    const BYTE *p4449[4U]{ yuv4449.data[0U], yuv4449.data[1U], yuv4449.data[2U], nullptr };
    const std::ptrdiff_t s4449[4U]{ yuv4449.stride[0U], yuv4449.stride[1U], yuv4449.stride[2U], 0 };
    conv.SetInputFmt(LAVPixFmt_YUV444bX, 9);
    conv.SetOutputPixFmt(LAVOutPixFmt_Y410);
    std::uint8_t *y410From9{ aligned_buffer(y410Size) };
    CHECK(y410From9 != nullptr);
    if (y410From9)
    {
        CHECK_EQ(conv.Convert(p4449, s4449, y410From9, 64, 48, 64, 48), S_OK);
        const std::uint32_t packed{ *reinterpret_cast<std::uint32_t *>(y410From9) };
        CHECK_EQ(packed & 0x3FFU, 400U);
        CHECK_EQ((packed >> 10) & 0x3FFU, 800U);
        CHECK_EQ((packed >> 20) & 0x3FFU, 600U);
        _aligned_free(y410From9);
    }
    FreeLAVFrameBuffers(&yuv4449);

    LAVFrame yuv42016{ make_planar(LAVPixFmt_YUV420bX, 16, 64, 48, 0xC000, 0x8000, 0x8000) };
    const BYTE *p42016[4U]{ yuv42016.data[0U], yuv42016.data[1U], yuv42016.data[2U], nullptr };
    const std::ptrdiff_t s42016[4U]{ yuv42016.stride[0U], yuv42016.stride[1U], yuv42016.stride[2U], 0 };
    conv.SetInputFmt(LAVPixFmt_YUV420bX, 16);
    conv.SetOutputPixFmt(LAVOutPixFmt_RGB32);
    DXVA2_ExtendedFormat pcRange{};
    pcRange.NominalRange = DXVA2_NominalRange_0_255;
    conv.SetColorProps(pcRange, 2);
    const DWORD rgb32Size{ conv.GetImageSize(64, 48, LAVOutPixFmt_RGB32) };
    std::uint8_t *rgb16{ aligned_buffer(rgb32Size) };
    CHECK(rgb16 != nullptr);
    if (rgb16)
    {
        CHECK_EQ(conv.Convert(p42016, s42016, rgb16, 64, 48, 64, 48), S_OK);
        CHECK((rgb16[0U] != 0) || (rgb16[1U] != 0) || (rgb16[2U] != 0));
        _aligned_free(rgb16);
    }
    FreeLAVFrameBuffers(&yuv42016);

    LAVFrame black16{ make_yuv420(64, 48, 16, 128, 128) };
    const BYTE *blackPlanes[4U]{ black16.data[0U], black16.data[1U], black16.data[2U], nullptr };
    const std::ptrdiff_t blackStrides[4U]{ black16.stride[0U], black16.stride[1U], black16.stride[2U], 0 };
    conv.SetInputFmt(LAVPixFmt_YUV420, 8);
    conv.SetOutputPixFmt(LAVOutPixFmt_RGB32);
    DXVA2_ExtendedFormat limited{};
    limited.NominalRange = DXVA2_NominalRange_16_235;
    conv.SetColorProps(limited, 2);
    std::uint8_t *rgbLimited{ aligned_buffer(rgb32Size) };
    std::uint8_t *rgbFull{ aligned_buffer(rgb32Size) };
    CHECK((rgbLimited != nullptr) && (rgbFull != nullptr));
    if ((rgbLimited != nullptr) && (rgbFull != nullptr))
    {
        CHECK_EQ(conv.Convert(blackPlanes, blackStrides, rgbLimited, 64, 48, 64, 48), S_OK);
        DXVA2_ExtendedFormat full{};
        full.NominalRange = DXVA2_NominalRange_0_255;
        conv.SetColorProps(full, 2);
        CHECK_EQ(conv.Convert(blackPlanes, blackStrides, rgbFull, 64, 48, 64, 48), S_OK);
        CHECK(rgbLimited[0U] <= 4);
        CHECK(rgbLimited[1U] <= 4);
        CHECK(rgbLimited[2U] <= 4);
        CHECK(rgbFull[0U] >= 12);
        CHECK(rgbFull[1U] >= 12);
        CHECK(rgbFull[2U] >= 12);
        _aligned_free(rgbLimited);
        _aligned_free(rgbFull);
    }
    FreeLAVFrameBuffers(&black16);

    LAVFrame hd{ make_yuv420(1280, 16, 80, 90, 160) };
    const BYTE *hdPlanes[4U]{ hd.data[0U], hd.data[1U], hd.data[2U], nullptr };
    const std::ptrdiff_t hdStrides[4U]{ hd.stride[0U], hd.stride[1U], hd.stride[2U], 0 };
    conv.SetInputFmt(LAVPixFmt_YUV420, 8);
    conv.SetOutputPixFmt(LAVOutPixFmt_RGB32);
    const DWORD hdRgbSize{ conv.GetImageSize(1280, 16, LAVOutPixFmt_RGB32) };
    std::uint8_t *rgbUnknown{ aligned_buffer(hdRgbSize) };
    std::uint8_t *rgb709{ aligned_buffer(hdRgbSize) };
    std::uint8_t *rgb601{ aligned_buffer(hdRgbSize) };
    CHECK((rgbUnknown != nullptr) && (rgb709 != nullptr) && (rgb601 != nullptr));
    if ((rgbUnknown != nullptr) && (rgb709 != nullptr) && (rgb601 != nullptr))
    {
        conv.SetColorProps(DXVA2_ExtendedFormat{}, 0);
        CHECK_EQ(conv.Convert(hdPlanes, hdStrides, rgbUnknown, 1280, 16, 1280, 16), S_OK);
        DXVA2_ExtendedFormat props709{};
        props709.VideoTransferMatrix = DXVA2_VideoTransferMatrix_BT709;
        conv.SetColorProps(props709, 0);
        CHECK_EQ(conv.Convert(hdPlanes, hdStrides, rgb709, 1280, 16, 1280, 16), S_OK);
        DXVA2_ExtendedFormat props601{};
        props601.VideoTransferMatrix = DXVA2_VideoTransferMatrix_BT601;
        conv.SetColorProps(props601, 0);
        CHECK_EQ(conv.Convert(hdPlanes, hdStrides, rgb601, 1280, 16, 1280, 16), S_OK);
        CHECK_EQ(rgbUnknown[0U], rgb709[0U]);
        CHECK_EQ(rgbUnknown[1U], rgb709[1U]);
        CHECK_EQ(rgbUnknown[2U], rgb709[2U]);
        CHECK((rgb709[0U] != rgb601[0U]) || (rgb709[1U] != rgb601[1U]) || (rgb709[2U] != rgb601[2U]));
        _aligned_free(rgbUnknown);
        _aligned_free(rgb709);
        _aligned_free(rgb601);
    }
    FreeLAVFrameBuffers(&hd);

    LAVFrame y410In{};
    y410In.width = 16;
    y410In.height = 16;
    y410In.format = LAVPixFmt_Y410;
    y410In.bpp = 10;
    AllocLAVFrameBuffers(&y410In);
    const std::uint32_t y410Packed{ 400U | (800U << 10) | (600U << 20) | (3U << 30) };
    for (int row{ 0 }; row < 16; ++row)
    {
        auto *line{ reinterpret_cast<std::uint32_t *>(y410In.data[0U] + (row * y410In.stride[0U])) };
        for (int col{ 0 }; col < 16; ++col)
        {
            line[col] = y410Packed;
        }
    }
    const BYTE *py410[4U]{ y410In.data[0U], nullptr, nullptr, nullptr };
    const std::ptrdiff_t sy410[4U]{ y410In.stride[0U], 0, 0, 0 };
    conv.SetInputFmt(LAVPixFmt_Y410, 10);
    conv.SetOutputPixFmt(LAVOutPixFmt_YV24);
    const DWORD yv24Size{ conv.GetImageSize(16, 16, LAVOutPixFmt_YV24) };
    std::uint8_t *fromY410{ aligned_buffer(yv24Size) };
    CHECK(fromY410 != nullptr);
    if (fromY410)
    {
        CHECK_EQ(conv.Convert(py410, sy410, fromY410, 16, 16, 16, 16), S_OK);
        CHECK(fromY410[0U] > 180);
        CHECK(fromY410[0U] < 220);
        CHECK(fromY410[16U * 16U] > 130);
        CHECK(fromY410[16U * 16U] < 170);
        CHECK(fromY410[2U * 16U * 16U] > 80);
        CHECK(fromY410[2U * 16U * 16U] < 120);
        _aligned_free(fromY410);
    }
    FreeLAVFrameBuffers(&y410In);

    LAVFrame rgb32{};
    rgb32.width = 16;
    rgb32.height = 16;
    rgb32.format = LAVPixFmt_RGB32;
    rgb32.bpp = 8;
    AllocLAVFrameBuffers(&rgb32);
    for (int row{ 0 }; row < 16; ++row)
    {
        for (int col{ 0 }; col < 16; ++col)
        {
            BYTE *px{ rgb32.data[0U] + (row * rgb32.stride[0U]) + (col * 4) };
            px[0U] = 9;
            px[1U] = 8;
            px[2U] = 7;
            px[3U] = 255;
        }
    }
    const BYTE *prgb32[4U]{ rgb32.data[0U], nullptr, nullptr, nullptr };
    const std::ptrdiff_t srgb32[4U]{ rgb32.stride[0U], 0, 0, 0 };
    conv.SetInputFmt(LAVPixFmt_RGB32, 8);
    conv.SetOutputPixFmt(LAVOutPixFmt_NV12);
    const DWORD nv12Size{ conv.GetImageSize(16, 16, LAVOutPixFmt_NV12) };
    std::uint8_t *nv12FromRgb{ aligned_buffer(nv12Size) };
    CHECK(nv12FromRgb != nullptr);
    if (nv12FromRgb)
    {
        CHECK_EQ(conv.Convert(prgb32, srgb32, nv12FromRgb, 16, 16, 16, 16), S_OK);
        CHECK(nv12FromRgb[0U] != 9);
        CHECK((nv12FromRgb[16U * 16U] != 0) || (nv12FromRgb[(16U * 16U) + 1U] != 0));
        _aligned_free(nv12FromRgb);
    }
    FreeLAVFrameBuffers(&rgb32);

    LAVFrame yuv42250{ make_planar(LAVPixFmt_YUV422bX, 10, 50, 48, 800, 400, 600) };
    const BYTE *p42250[4U]{ yuv42250.data[0U], yuv42250.data[1U], yuv42250.data[2U], nullptr };
    const std::ptrdiff_t s42250[4U]{ yuv42250.stride[0U], yuv42250.stride[1U], yuv42250.stride[2U], 0 };
    conv.SetInputFmt(LAVPixFmt_YUV422bX, 10);
    conv.SetOutputPixFmt(LAVOutPixFmt_v210);
    const DWORD v210Size{ conv.GetImageSize(50, 48, LAVOutPixFmt_v210) };
    CHECK_EQ(v210Size, static_cast<DWORD>(128 * 2 * 48));
    std::uint8_t *v210{ aligned_buffer(v210Size) };
    CHECK(v210 != nullptr);
    if (v210)
    {
        CHECK_EQ(conv.Convert(p42250, s42250, v210, 50, 48, 50, 48), S_OK);
        const std::uint32_t *tail{ reinterpret_cast<std::uint32_t *>(v210 + 128) };
        CHECK_EQ(tail[0U] & 0x3FFU, 400U);
        CHECK_EQ((tail[0U] >> 10) & 0x3FFU, 800U);
        CHECK_EQ((tail[0U] >> 20) & 0x3FFU, 600U);
        CHECK_EQ(tail[1U] & 0x3FFU, 800U);
        _aligned_free(v210);
    }
    FreeLAVFrameBuffers(&yuv42250);

    conv.SetInputFmt(LAVPixFmt_NV12, 8);
    conv.SetOutputPixFmt(LAVOutPixFmt_YV12);
    std::uint8_t *alignedYV12{ aligned_buffer(64U * 48U * 3U / 2U) };
    CHECK(alignedYV12 != nullptr);
    if (alignedYV12)
    {
        CHECK(!conv.IsDirectModeSupported(reinterpret_cast<std::uintptr_t>(alignedYV12), 16));
        CHECK(conv.IsDirectModeSupported(reinterpret_cast<std::uintptr_t>(alignedYV12), 32));
        CHECK(!conv.IsDirectModeSupported(reinterpret_cast<std::uintptr_t>(alignedYV12 + 1), 32));
        _aligned_free(alignedYV12);
    }

    LAVFrame yuv42216rgb{ make_planar(LAVPixFmt_YUV422bX, 16, 64, 48, 0xC000, 0x8000, 0x8000) };
    const BYTE *p42216rgb[4U]{ yuv42216rgb.data[0U], yuv42216rgb.data[1U], yuv42216rgb.data[2U], nullptr };
    const std::ptrdiff_t s42216rgb[4U]{ yuv42216rgb.stride[0U], yuv42216rgb.stride[1U], yuv42216rgb.stride[2U], 0 };
    conv.SetInputFmt(LAVPixFmt_YUV422bX, 16);
    conv.SetOutputPixFmt(LAVOutPixFmt_RGB32);
    conv.SetColorProps(DXVA2_ExtendedFormat{}, 2);
    const DWORD rgb42216Size{ conv.GetImageSize(64, 48, LAVOutPixFmt_RGB32) };
    std::uint8_t *rgb42216{ aligned_buffer(rgb42216Size) };
    CHECK(rgb42216 != nullptr);
    if (rgb42216)
    {
        CHECK_EQ(conv.Convert(p42216rgb, s42216rgb, rgb42216, 64, 48, 64, 48), S_OK);
        CHECK((rgb42216[0U] != 0) || (rgb42216[1U] != 0) || (rgb42216[2U] != 0));
        _aligned_free(rgb42216);
    }
    conv.SetOutputPixFmt(LAVOutPixFmt_YUY2);
    const DWORD yuy42216Size{ conv.GetImageSize(64, 48, LAVOutPixFmt_YUY2) };
    std::uint8_t *yuy42216{ aligned_buffer(yuy42216Size) };
    CHECK(yuy42216 != nullptr);
    if (yuy42216)
    {
        CHECK_EQ(conv.Convert(p42216rgb, s42216rgb, yuy42216, 64, 48, 64, 48), S_OK);
        CHECK(yuy42216[0U] > 150);
        CHECK(yuy42216[0U] < 230);
        _aligned_free(yuy42216);
    }
    FreeLAVFrameBuffers(&yuv42216rgb);

    LAVFrame yuv44416rgb{ make_planar(LAVPixFmt_YUV444bX, 16, 64, 48, 0xC000, 0x8000, 0x8000) };
    const BYTE *p44416rgb[4U]{ yuv44416rgb.data[0U], yuv44416rgb.data[1U], yuv44416rgb.data[2U], nullptr };
    const std::ptrdiff_t s44416rgb[4U]{ yuv44416rgb.stride[0U], yuv44416rgb.stride[1U], yuv44416rgb.stride[2U], 0 };
    conv.SetInputFmt(LAVPixFmt_YUV444bX, 16);
    conv.SetOutputPixFmt(LAVOutPixFmt_RGB32);
    std::uint8_t *rgb44416{ aligned_buffer(rgb42216Size) };
    CHECK(rgb44416 != nullptr);
    if (rgb44416)
    {
        CHECK_EQ(conv.Convert(p44416rgb, s44416rgb, rgb44416, 64, 48, 64, 48), S_OK);
        CHECK((rgb44416[0U] != 0) || (rgb44416[1U] != 0) || (rgb44416[2U] != 0));
        _aligned_free(rgb44416);
    }
    FreeLAVFrameBuffers(&yuv44416rgb);

    LAVFrame yuv42016yuy{ make_planar(LAVPixFmt_YUV420bX, 16, 64, 48, 0xC000, 0x6400, 0x9600) };
    const BYTE *p42016yuy[4U]{ yuv42016yuy.data[0U], yuv42016yuy.data[1U], yuv42016yuy.data[2U], nullptr };
    const std::ptrdiff_t s42016yuy[4U]{ yuv42016yuy.stride[0U], yuv42016yuy.stride[1U], yuv42016yuy.stride[2U], 0 };
    conv.SetInputFmt(LAVPixFmt_YUV420bX, 16);
    conv.SetOutputPixFmt(LAVOutPixFmt_YUY2);
    std::uint8_t *yuy42016{ aligned_buffer(yuy42216Size) };
    CHECK(yuy42016 != nullptr);
    if (yuy42016)
    {
        CHECK_EQ(conv.Convert(p42016yuy, s42016yuy, yuy42016, 64, 48, 64, 48), S_OK);
        CHECK(yuy42016[0U] > 150);
        CHECK(yuy42016[0U] < 230);
        _aligned_free(yuy42016);
    }
    FreeLAVFrameBuffers(&yuv42016yuy);

    LAVFrame yuv4449v410{ make_planar(LAVPixFmt_YUV444bX, 9, 64, 48, 400, 200, 300) };
    const BYTE *p4449v410[4U]{ yuv4449v410.data[0U], yuv4449v410.data[1U], yuv4449v410.data[2U], nullptr };
    const std::ptrdiff_t s4449v410[4U]{ yuv4449v410.stride[0U], yuv4449v410.stride[1U], yuv4449v410.stride[2U], 0 };
    conv.SetInputFmt(LAVPixFmt_YUV444bX, 9);
    conv.SetOutputPixFmt(LAVOutPixFmt_v410);
    const DWORD v410Size{ conv.GetImageSize(64, 48, LAVOutPixFmt_v410) };
    std::uint8_t *v410From9{ aligned_buffer(v410Size) };
    CHECK(v410From9 != nullptr);
    if (v410From9)
    {
        CHECK_EQ(conv.Convert(p4449v410, s4449v410, v410From9, 64, 48, 64, 48), S_OK);
        const std::uint32_t packed{ *reinterpret_cast<std::uint32_t *>(v410From9) };
        CHECK_EQ((packed >> 2) & 0x3FFU, 400U);
        CHECK_EQ((packed >> 12) & 0x3FFU, 800U);
        CHECK_EQ((packed >> 22) & 0x3FFU, 600U);
        _aligned_free(v410From9);
    }
    FreeLAVFrameBuffers(&yuv4449v410);

    LAVFrame yuv44410y416{ make_planar(LAVPixFmt_YUV444bX, 9, 64, 48, 400, 200, 300) };
    const BYTE *p4449y416[4U]{ yuv44410y416.data[0U], yuv44410y416.data[1U], yuv44410y416.data[2U], nullptr };
    const std::ptrdiff_t s4449y416[4U]{ yuv44410y416.stride[0U], yuv44410y416.stride[1U], yuv44410y416.stride[2U], 0 };
    conv.SetInputFmt(LAVPixFmt_YUV444bX, 9);
    conv.SetOutputPixFmt(LAVOutPixFmt_Y416);
    const DWORD y4169Size{ conv.GetImageSize(64, 48, LAVOutPixFmt_Y416) };
    std::uint8_t *y416From9{ aligned_buffer(y4169Size) };
    CHECK(y416From9 != nullptr);
    if (y416From9)
    {
        CHECK_EQ(conv.Convert(p4449y416, s4449y416, y416From9, 64, 48, 64, 48), S_OK);
        const std::uint16_t *words{ reinterpret_cast<std::uint16_t *>(y416From9) };
        CHECK_EQ(words[0U], static_cast<std::uint16_t>(200 << 7));
        CHECK_EQ(words[1U], static_cast<std::uint16_t>(400 << 7));
        CHECK_EQ(words[2U], static_cast<std::uint16_t>(300 << 7));
        CHECK_EQ(words[3U], 0xFFFF);
        _aligned_free(y416From9);
    }
    FreeLAVFrameBuffers(&yuv44410y416);

    LAVFrame yuv42216v210{ make_planar(LAVPixFmt_YUV422bX, 16, 64, 48, 0xC000, 0x4000, 0x6000) };
    const BYTE *p42216v210[4U]{ yuv42216v210.data[0U], yuv42216v210.data[1U], yuv42216v210.data[2U], nullptr };
    const std::ptrdiff_t s42216v210[4U]{ yuv42216v210.stride[0U], yuv42216v210.stride[1U], yuv42216v210.stride[2U], 0 };
    conv.SetInputFmt(LAVPixFmt_YUV422bX, 16);
    conv.SetOutputPixFmt(LAVOutPixFmt_v210);
    const DWORD v210From16Size{ conv.GetImageSize(64, 48, LAVOutPixFmt_v210) };
    std::uint8_t *v210From16{ aligned_buffer(v210From16Size) };
    CHECK(v210From16 != nullptr);
    if (v210From16)
    {
        CHECK_EQ(conv.Convert(p42216v210, s42216v210, v210From16, 64, 48, 64, 48), S_OK);
        const std::uint32_t packed{ *reinterpret_cast<std::uint32_t *>(v210From16) };
        CHECK(((packed >> 10) & 0x3FFU) >= 740U);
        CHECK(((packed >> 10) & 0x3FFU) <= 790U);
        CHECK((packed & 0x3FFU) >= 230U);
        CHECK((packed & 0x3FFU) <= 280U);
        CHECK(((packed >> 20) & 0x3FFU) >= 360U);
        CHECK(((packed >> 20) & 0x3FFU) <= 410U);
        _aligned_free(v210From16);
    }
    FreeLAVFrameBuffers(&yuv42216v210);

    LAVFrame yuv44416v410{ make_planar(LAVPixFmt_YUV444bX, 16, 64, 48, 0xC800, 0x6400, 0x9600) };
    const BYTE *p44416v410[4U]{ yuv44416v410.data[0U], yuv44416v410.data[1U], yuv44416v410.data[2U], nullptr };
    const std::ptrdiff_t s44416v410[4U]{ yuv44416v410.stride[0U], yuv44416v410.stride[1U], yuv44416v410.stride[2U], 0 };
    conv.SetInputFmt(LAVPixFmt_YUV444bX, 16);
    conv.SetOutputPixFmt(LAVOutPixFmt_v410);
    const DWORD v410From16Size{ conv.GetImageSize(64, 48, LAVOutPixFmt_v410) };
    std::uint8_t *v410From16{ aligned_buffer(v410From16Size) };
    CHECK(v410From16 != nullptr);
    if (v410From16)
    {
        CHECK_EQ(conv.Convert(p44416v410, s44416v410, v410From16, 64, 48, 64, 48), S_OK);
        const std::uint32_t packed{ *reinterpret_cast<std::uint32_t *>(v410From16) };
        CHECK(((packed >> 12) & 0x3FFU) >= 790U);
        CHECK(((packed >> 12) & 0x3FFU) <= 810U);
        CHECK(((packed >> 2) & 0x3FFU) >= 390U);
        CHECK(((packed >> 2) & 0x3FFU) <= 410U);
        CHECK(((packed >> 22) & 0x3FFU) >= 590U);
        CHECK(((packed >> 22) & 0x3FFU) <= 610U);
        _aligned_free(v410From16);
    }
    FreeLAVFrameBuffers(&yuv44416v410);

    LAVFrame yuv420y416{ make_yuv420(64, 48, 80, 90, 160) };
    const BYTE *p420y416[4U]{ yuv420y416.data[0U], yuv420y416.data[1U], yuv420y416.data[2U], nullptr };
    const std::ptrdiff_t s420y416[4U]{ yuv420y416.stride[0U], yuv420y416.stride[1U], yuv420y416.stride[2U], 0 };
    conv.SetInputFmt(LAVPixFmt_YUV420, 8);
    conv.SetOutputPixFmt(LAVOutPixFmt_Y416);
    const DWORD y416From420Size{ conv.GetImageSize(64, 48, LAVOutPixFmt_Y416) };
    std::uint8_t *y416From420{ aligned_buffer(y416From420Size) };
    CHECK(y416From420 != nullptr);
    if (y416From420)
    {
        CHECK_EQ(conv.Convert(p420y416, s420y416, y416From420, 64, 48, 64, 48), S_OK);
        const std::uint16_t *words{ reinterpret_cast<std::uint16_t *>(y416From420) };
        CHECK(words[1U] > 18000);
        CHECK(words[1U] < 23000);
        CHECK_EQ(words[3U], 0xFFFF);
        _aligned_free(y416From420);
    }
    FreeLAVFrameBuffers(&yuv420y416);

    LAVFrame p012{};
    p012.width = 64;
    p012.height = 48;
    p012.format = LAVPixFmt_P016;
    p012.bpp = 12;
    AllocLAVFrameBuffers(&p012);
    auto *y12{ reinterpret_cast<std::uint16_t *>(p012.data[0U]) };
    auto *uv12{ reinterpret_cast<std::uint16_t *>(p012.data[1U]) };
    for (int i{ 0 }; i < ((p012.stride[0U] / 2) * 48); ++i)
    {
        y12[i] = static_cast<std::uint16_t>(200 << 4);
    }
    for (int i{ 0 }; i < ((p012.stride[1U] / 2) * 24); i += 2)
    {
        uv12[i] = static_cast<std::uint16_t>(90 << 4);
        uv12[i + 1] = static_cast<std::uint16_t>(160 << 4);
    }
    const BYTE *pp12[4U]{ p012.data[0U], p012.data[1U], nullptr, nullptr };
    const std::ptrdiff_t sp12[4U]{ p012.stride[0U], p012.stride[1U], 0, 0 };
    conv.SetInputFmt(LAVPixFmt_P016, 12);
    conv.SetOutputPixFmt(LAVOutPixFmt_RGB32);
    const DWORD rgb12Size{ conv.GetImageSize(64, 48, LAVOutPixFmt_RGB32) };
    std::uint8_t *rgbP012{ aligned_buffer(rgb12Size) };
    CHECK(rgbP012 != nullptr);
    if (rgbP012)
    {
        CHECK_EQ(conv.Convert(pp12, sp12, rgbP012, 64, 48, 64, 48), S_OK);
        CHECK((rgbP012[0U] != 0) || (rgbP012[1U] != 0) || (rgbP012[2U] != 0));
        _aligned_free(rgbP012);
    }
    FreeLAVFrameBuffers(&p012);

    LAVFrame yuv42012{ make_planar(LAVPixFmt_YUV420bX, 12, 64, 48, 3000, 1500, 2500) };
    const BYTE *p42012[4U]{ yuv42012.data[0U], yuv42012.data[1U], yuv42012.data[2U], nullptr };
    const std::ptrdiff_t s42012[4U]{ yuv42012.stride[0U], yuv42012.stride[1U], yuv42012.stride[2U], 0 };
    conv.SetInputFmt(LAVPixFmt_YUV420bX, 12);
    conv.SetOutputPixFmt(LAVOutPixFmt_YUY2);
    const DWORD yuy12Size{ conv.GetImageSize(64, 48, LAVOutPixFmt_YUY2) };
    std::uint8_t *yuy42012{ aligned_buffer(yuy12Size) };
    CHECK(yuy42012 != nullptr);
    if (yuy42012)
    {
        CHECK_EQ(conv.Convert(p42012, s42012, yuy42012, 64, 48, 64, 48), S_OK);
        CHECK(yuy42012[0U] > 150);
        CHECK(yuy42012[0U] < 230);
        _aligned_free(yuy42012);
    }
    conv.SetOutputPixFmt(LAVOutPixFmt_P010);
    const DWORD p010_12_size{ conv.GetImageSize(64, 48, LAVOutPixFmt_P010) };
    std::uint8_t *p010From12{ aligned_buffer(p010_12_size) };
    CHECK(p010From12 != nullptr);
    if (p010From12)
    {
        CHECK_EQ(conv.Convert(p42012, s42012, p010From12, 64, 48, 64, 48), S_OK);
        CHECK_EQ(reinterpret_cast<std::uint16_t *>(p010From12)[0U], static_cast<std::uint16_t>(3000 << 4));
        _aligned_free(p010From12);
    }
    FreeLAVFrameBuffers(&yuv42012);

    LAVFrame yuv4209{ make_planar(LAVPixFmt_YUV420bX, 9, 64, 48, 400, 200, 300) };
    const BYTE *p4209[4U]{ yuv4209.data[0U], yuv4209.data[1U], yuv4209.data[2U], nullptr };
    const std::ptrdiff_t s4209[4U]{ yuv4209.stride[0U], yuv4209.stride[1U], yuv4209.stride[2U], 0 };
    conv.SetInputFmt(LAVPixFmt_YUV420bX, 9);
    conv.SetOutputPixFmt(LAVOutPixFmt_YUY2);
    std::uint8_t *yuy4209{ aligned_buffer(yuy12Size) };
    CHECK(yuy4209 != nullptr);
    if (yuy4209)
    {
        CHECK_EQ(conv.Convert(p4209, s4209, yuy4209, 64, 48, 64, 48), S_OK);
        CHECK(yuy4209[0U] > 150);
        CHECK(yuy4209[0U] < 230);
        _aligned_free(yuy4209);
    }
    FreeLAVFrameBuffers(&yuv4209);

    LAVFrame yuv42014{ make_planar(LAVPixFmt_YUV420bX, 14, 64, 48, 12000, 6000, 10000) };
    const BYTE *p42014[4U]{ yuv42014.data[0U], yuv42014.data[1U], yuv42014.data[2U], nullptr };
    const std::ptrdiff_t s42014[4U]{ yuv42014.stride[0U], yuv42014.stride[1U], yuv42014.stride[2U], 0 };
    conv.SetInputFmt(LAVPixFmt_YUV420bX, 14);
    conv.SetOutputPixFmt(LAVOutPixFmt_YUY2);
    std::uint8_t *yuy42014{ aligned_buffer(yuy12Size) };
    CHECK(yuy42014 != nullptr);
    if (yuy42014)
    {
        CHECK_EQ(conv.Convert(p42014, s42014, yuy42014, 64, 48, 64, 48), S_OK);
        CHECK(yuy42014[0U] > 150);
        CHECK(yuy42014[0U] < 230);
        _aligned_free(yuy42014);
    }
    FreeLAVFrameBuffers(&yuv42014);

    LAVFrame yuv42212{ make_planar(LAVPixFmt_YUV422bX, 12, 64, 48, 3000, 1500, 2500) };
    const BYTE *p42212[4U]{ yuv42212.data[0U], yuv42212.data[1U], yuv42212.data[2U], nullptr };
    const std::ptrdiff_t s42212[4U]{ yuv42212.stride[0U], yuv42212.stride[1U], yuv42212.stride[2U], 0 };
    conv.SetInputFmt(LAVPixFmt_YUV422bX, 12);
    conv.SetOutputPixFmt(LAVOutPixFmt_YUY2);
    std::uint8_t *yuy42212{ aligned_buffer(yuy12Size) };
    CHECK(yuy42212 != nullptr);
    if (yuy42212)
    {
        CHECK_EQ(conv.Convert(p42212, s42212, yuy42212, 64, 48, 64, 48), S_OK);
        CHECK(yuy42212[0U] > 150);
        CHECK(yuy42212[0U] < 230);
        _aligned_free(yuy42212);
    }
    conv.SetOutputPixFmt(LAVOutPixFmt_P210);
    const DWORD p210_12_size{ conv.GetImageSize(64, 48, LAVOutPixFmt_P210) };
    std::uint8_t *p210From12{ aligned_buffer(p210_12_size) };
    CHECK(p210From12 != nullptr);
    if (p210From12)
    {
        CHECK_EQ(conv.Convert(p42212, s42212, p210From12, 64, 48, 64, 48), S_OK);
        CHECK_EQ(reinterpret_cast<std::uint16_t *>(p210From12)[0U], static_cast<std::uint16_t>(3000 << 4));
        _aligned_free(p210From12);
    }
    FreeLAVFrameBuffers(&yuv42212);

    LAVFrame yuv44412{ make_planar(LAVPixFmt_YUV444bX, 12, 64, 48, 3000, 1500, 2500) };
    const BYTE *p44412[4U]{ yuv44412.data[0U], yuv44412.data[1U], yuv44412.data[2U], nullptr };
    const std::ptrdiff_t s44412[4U]{ yuv44412.stride[0U], yuv44412.stride[1U], yuv44412.stride[2U], 0 };
    conv.SetInputFmt(LAVPixFmt_YUV444bX, 12);
    conv.SetOutputPixFmt(LAVOutPixFmt_YV24);
    const DWORD yv24_12_size{ conv.GetImageSize(64, 48, LAVOutPixFmt_YV24) };
    std::uint8_t *yv24From12{ aligned_buffer(yv24_12_size) };
    CHECK(yv24From12 != nullptr);
    if (yv24From12)
    {
        CHECK_EQ(conv.Convert(p44412, s44412, yv24From12, 64, 48, 64, 48), S_OK);
        CHECK(yv24From12[0U] > 150);
        CHECK(yv24From12[0U] < 230);
        _aligned_free(yv24From12);
    }
    conv.SetOutputPixFmt(LAVOutPixFmt_Y416);
    const DWORD y416_12_size{ conv.GetImageSize(64, 48, LAVOutPixFmt_Y416) };
    std::uint8_t *y416From12{ aligned_buffer(y416_12_size) };
    CHECK(y416From12 != nullptr);
    if (y416From12)
    {
        CHECK_EQ(conv.Convert(p44412, s44412, y416From12, 64, 48, 64, 48), S_OK);
        const std::uint16_t *y416Words{ reinterpret_cast<std::uint16_t *>(y416From12) };
        CHECK_EQ(y416Words[1U], static_cast<std::uint16_t>(3000 << 4));
        _aligned_free(y416From12);
    }
    FreeLAVFrameBuffers(&yuv44412);

    LAVFrame yuv4229{ make_planar(LAVPixFmt_YUV422bX, 9, 64, 48, 400, 200, 300) };
    const BYTE *p4229[4U]{ yuv4229.data[0U], yuv4229.data[1U], yuv4229.data[2U], nullptr };
    const std::ptrdiff_t s4229[4U]{ yuv4229.stride[0U], yuv4229.stride[1U], yuv4229.stride[2U], 0 };
    conv.SetInputFmt(LAVPixFmt_YUV422bX, 9);
    conv.SetOutputPixFmt(LAVOutPixFmt_YUY2);
    std::uint8_t *yuy4229{ aligned_buffer(yuy12Size) };
    CHECK(yuy4229 != nullptr);
    if (yuy4229)
    {
        CHECK_EQ(conv.Convert(p4229, s4229, yuy4229, 64, 48, 64, 48), S_OK);
        CHECK(yuy4229[0U] > 150);
        CHECK(yuy4229[0U] < 230);
        _aligned_free(yuy4229);
    }
    FreeLAVFrameBuffers(&yuv4229);

    LAVFrame yuv42214{ make_planar(LAVPixFmt_YUV422bX, 14, 64, 48, 12000, 6000, 10000) };
    const BYTE *p42214[4U]{ yuv42214.data[0U], yuv42214.data[1U], yuv42214.data[2U], nullptr };
    const std::ptrdiff_t s42214[4U]{ yuv42214.stride[0U], yuv42214.stride[1U], yuv42214.stride[2U], 0 };
    conv.SetInputFmt(LAVPixFmt_YUV422bX, 14);
    conv.SetOutputPixFmt(LAVOutPixFmt_YUY2);
    std::uint8_t *yuy42214{ aligned_buffer(yuy12Size) };
    CHECK(yuy42214 != nullptr);
    if (yuy42214)
    {
        CHECK_EQ(conv.Convert(p42214, s42214, yuy42214, 64, 48, 64, 48), S_OK);
        CHECK(yuy42214[0U] > 150);
        CHECK(yuy42214[0U] < 230);
        _aligned_free(yuy42214);
    }
    FreeLAVFrameBuffers(&yuv42214);

    LAVFrame yuv44414{ make_planar(LAVPixFmt_YUV444bX, 14, 64, 48, 12000, 6000, 10000) };
    const BYTE *p44414[4U]{ yuv44414.data[0U], yuv44414.data[1U], yuv44414.data[2U], nullptr };
    const std::ptrdiff_t s44414[4U]{ yuv44414.stride[0U], yuv44414.stride[1U], yuv44414.stride[2U], 0 };
    conv.SetInputFmt(LAVPixFmt_YUV444bX, 14);
    conv.SetOutputPixFmt(LAVOutPixFmt_YV24);
    const DWORD yv24_14_size{ conv.GetImageSize(64, 48, LAVOutPixFmt_YV24) };
    std::uint8_t *yv24From14{ aligned_buffer(yv24_14_size) };
    CHECK(yv24From14 != nullptr);
    if (yv24From14)
    {
        CHECK_EQ(conv.Convert(p44414, s44414, yv24From14, 64, 48, 64, 48), S_OK);
        CHECK(yv24From14[0U] > 150);
        CHECK(yv24From14[0U] < 230);
        _aligned_free(yv24From14);
    }
    FreeLAVFrameBuffers(&yuv44414);

    LAVFrame y21612{};
    y21612.width = 64;
    y21612.height = 48;
    y21612.format = LAVPixFmt_Y216;
    y21612.bpp = 12;
    AllocLAVFrameBuffers(&y21612);
    auto *packed12{ reinterpret_cast<std::uint16_t *>(y21612.data[0U]) };
    for (int i{ 0 }; i < ((y21612.stride[0U] / 2) * 48); i += 4)
    {
        packed12[i] = static_cast<std::uint16_t>(200 << 8);
        packed12[i + 1] = static_cast<std::uint16_t>(90 << 8);
        packed12[i + 2] = static_cast<std::uint16_t>(200 << 8);
        packed12[i + 3] = static_cast<std::uint16_t>(160 << 8);
    }
    const BYTE *py21612[4U]{ y21612.data[0U], nullptr, nullptr, nullptr };
    const std::ptrdiff_t sy21612[4U]{ y21612.stride[0U], 0, 0, 0 };
    conv.SetInputFmt(LAVPixFmt_Y216, 12);
    conv.SetOutputPixFmt(LAVOutPixFmt_YUY2);
    std::uint8_t *yuyY21612{ aligned_buffer(yuy12Size) };
    CHECK(yuyY21612 != nullptr);
    if (yuyY21612)
    {
        CHECK_EQ(conv.Convert(py21612, sy21612, yuyY21612, 64, 48, 64, 48), S_OK);
        CHECK(yuyY21612[0U] > 150);
        CHECK(yuyY21612[0U] < 230);
        _aligned_free(yuyY21612);
    }
    FreeLAVFrameBuffers(&y21612);
}

LAV_TEST(pixconv, leftover_generic_scale_rgb_and_height)
{
    StubVideoSettings settings;
    CLAVPixFmtConverter conv;
    conv.SetSettings(&settings);

    LAVFrame yuv420{ make_yuv420(64, 48, 80, 90, 160) };
    const BYTE *p420[4U]{ yuv420.data[0U], yuv420.data[1U], yuv420.data[2U], nullptr };
    const std::ptrdiff_t s420[4U]{ yuv420.stride[0U], yuv420.stride[1U], yuv420.stride[2U], 0 };
    conv.SetInputFmt(LAVPixFmt_YUV420, 8);
    conv.SetOutputPixFmt(LAVOutPixFmt_AYUV);
    const DWORD ayuvSize{ conv.GetImageSize(64, 48, LAVOutPixFmt_AYUV) };
    std::uint8_t *ayuv{ aligned_buffer(ayuvSize) };
    CHECK_EQ(conv.Convert(p420, s420, ayuv, 64, 48, 64, 48), S_OK);
    CHECK_EQ(ayuv[0U], 160);
    CHECK_EQ(ayuv[1U], 90);
    CHECK_EQ(ayuv[2U], 80);
    CHECK_EQ(ayuv[3U], 0xFF);
    _aligned_free(ayuv);
    FreeLAVFrameBuffers(&yuv420);

    LAVFrame yuv444{ make_planar(LAVPixFmt_YUV444, 8, 64, 48, 70, 100, 140) };
    const BYTE *p444[4U]{ yuv444.data[0U], yuv444.data[1U], yuv444.data[2U], nullptr };
    const std::ptrdiff_t s444[4U]{ yuv444.stride[0U], yuv444.stride[1U], yuv444.stride[2U], 0 };
    conv.SetInputFmt(LAVPixFmt_YUV444, 8);
    conv.SetOutputPixFmt(LAVOutPixFmt_YUY2);
    const DWORD yuy2Size{ conv.GetImageSize(64, 48, LAVOutPixFmt_YUY2) };
    std::uint8_t *yuy2{ aligned_buffer(yuy2Size) };
    CHECK_EQ(conv.Convert(p444, s444, yuy2, 64, 48, 64, 48), S_OK);
    CHECK_EQ(yuy2[0U], 70);
    CHECK_EQ(yuy2[1U], 100);
    CHECK_EQ(yuy2[2U], 70);
    CHECK_EQ(yuy2[3U], 140);
    _aligned_free(yuy2);
    FreeLAVFrameBuffers(&yuv444);

    LAVFrame yuv444Odd{ make_planar(LAVPixFmt_YUV444, 8, 18, 16, 70, 100, 140) };
    const BYTE *p444Odd[4U]{ yuv444Odd.data[0U], yuv444Odd.data[1U], yuv444Odd.data[2U], nullptr };
    const std::ptrdiff_t s444Odd[4U]{ yuv444Odd.stride[0U], yuv444Odd.stride[1U], yuv444Odd.stride[2U], 0 };
    conv.SetInputFmt(LAVPixFmt_YUV444, 8);
    conv.SetOutputPixFmt(LAVOutPixFmt_YUY2);
    const DWORD yuyOddSize{ conv.GetImageSize(18, 16, LAVOutPixFmt_YUY2) };
    std::uint8_t *yuyOdd{ aligned_buffer(yuyOddSize) };
    CHECK_EQ(conv.Convert(p444Odd, s444Odd, yuyOdd, 18, 16, 18, 16), S_OK);
    CHECK_EQ(yuyOdd[0U], 70);
    CHECK_EQ(yuyOdd[1U], 100);
    CHECK_EQ(yuyOdd[2U], 70);
    CHECK_EQ(yuyOdd[3U], 140);
    _aligned_free(yuyOdd);
    FreeLAVFrameBuffers(&yuv444Odd);

    LAVFrame yuv444Ayuv{ make_planar(LAVPixFmt_YUV444, 8, 18, 16, 70, 100, 140) };
    const BYTE *p444Ayuv[4U]{ yuv444Ayuv.data[0U], yuv444Ayuv.data[1U], yuv444Ayuv.data[2U], nullptr };
    const std::ptrdiff_t s444Ayuv[4U]{ yuv444Ayuv.stride[0U], yuv444Ayuv.stride[1U], yuv444Ayuv.stride[2U], 0 };
    conv.SetInputFmt(LAVPixFmt_YUV444, 8);
    conv.SetOutputPixFmt(LAVOutPixFmt_AYUV);
    const DWORD ayuvOddSize{ conv.GetImageSize(18, 16, LAVOutPixFmt_AYUV) };
    std::uint8_t *ayuvOdd{ aligned_buffer(ayuvOddSize) };
    CHECK_EQ(conv.Convert(p444Ayuv, s444Ayuv, ayuvOdd, 18, 16, 18, 16), S_OK);
    CHECK_EQ(ayuvOdd[0U], 140);
    CHECK_EQ(ayuvOdd[1U], 100);
    CHECK_EQ(ayuvOdd[2U], 70);
    CHECK_EQ(ayuvOdd[3U], 0xFF);
    const std::size_t lastAyuv{ ((15U * 18U) + 17U) * 4U };
    CHECK_EQ(ayuvOdd[lastAyuv], 140);
    CHECK_EQ(ayuvOdd[lastAyuv + 1U], 100);
    CHECK_EQ(ayuvOdd[lastAyuv + 2U], 70);
    CHECK_EQ(ayuvOdd[lastAyuv + 3U], 0xFF);
    _aligned_free(ayuvOdd);
    FreeLAVFrameBuffers(&yuv444Ayuv);

    LAVFrame yuyIn{};
    yuyIn.width = 64;
    yuyIn.height = 48;
    yuyIn.format = LAVPixFmt_YUY2;
    yuyIn.bpp = 8;
    AllocLAVFrameBuffers(&yuyIn);
    for (int i{ 0 }; i < (yuyIn.stride[0U] * 48); i += 4)
    {
        yuyIn.data[0U][i] = 80;
        yuyIn.data[0U][i + 1] = 90;
        yuyIn.data[0U][i + 2] = 80;
        yuyIn.data[0U][i + 3] = 160;
    }
    const BYTE *pyuy[4U]{ yuyIn.data[0U], nullptr, nullptr, nullptr };
    const std::ptrdiff_t syuy[4U]{ yuyIn.stride[0U], 0, 0, 0 };
    conv.SetInputFmt(LAVPixFmt_YUY2, 8);
    conv.SetOutputPixFmt(LAVOutPixFmt_RGB32);
    const DWORD rgbSize{ conv.GetImageSize(64, 48, LAVOutPixFmt_RGB32) };
    std::uint8_t *rgb{ aligned_buffer(rgbSize) };
    CHECK_EQ(conv.Convert(pyuy, syuy, rgb, 64, 48, 64, 48), S_OK);
    CHECK((rgb[0U] != 80) || (rgb[1U] != 90) || (rgb[2U] != 80) || (rgb[3U] != 160));
    CHECK_EQ(rgb[3U], 255);
    _aligned_free(rgb);
    FreeLAVFrameBuffers(&yuyIn);

    LAVFrame yuv422Odd{ make_planar(LAVPixFmt_YUV422, 8, 64, 47, 90, 100, 150) };
    const BYTE *p422Odd[4U]{ yuv422Odd.data[0U], yuv422Odd.data[1U], yuv422Odd.data[2U], nullptr };
    const std::ptrdiff_t s422Odd[4U]{ yuv422Odd.stride[0U], yuv422Odd.stride[1U], yuv422Odd.stride[2U], 0 };
    conv.SetInputFmt(LAVPixFmt_YUV422, 8);
    conv.SetOutputPixFmt(LAVOutPixFmt_RGB32);
    const DWORD rgbOddSize{ conv.GetImageSize(64, 47, LAVOutPixFmt_RGB32) };
    std::uint8_t *rgbOdd{ aligned_buffer(rgbOddSize) };
    CHECK_EQ(conv.Convert(p422Odd, s422Odd, rgbOdd, 64, 47, 64, 47), S_OK);
    CHECK((rgbOdd[0U] != 0) || (rgbOdd[1U] != 0) || (rgbOdd[2U] != 0));
    const std::size_t lastRow{ 46U * 64U * 4U };
    CHECK((rgbOdd[lastRow] != 0) || (rgbOdd[lastRow + 1U] != 0) || (rgbOdd[lastRow + 2U] != 0));
    _aligned_free(rgbOdd);
    FreeLAVFrameBuffers(&yuv422Odd);

    settings.pixelFormats.fill(FALSE);
    settings.SetPixelFormat(LAVOutPixFmt_RGB32, TRUE);
    conv.SetInputFmt(LAVPixFmt_YUV420, 8);
    CMediaType rgbMt;
    conv.GetMediaType(&rgbMt, 0, 64, -48, 4, 3, 400000, FALSE, TRUE);
    CHECK(rgbMt.subtype == MEDIASUBTYPE_RGB32);
    const VIDEOINFOHEADER *rgbVih{ reinterpret_cast<const VIDEOINFOHEADER *>(rgbMt.Format()) };
    CHECK(rgbVih != nullptr);
    if (rgbVih)
    {
        CHECK_EQ(rgbVih->bmiHeader.biHeight, -48);
        CHECK_EQ(rgbVih->bmiHeader.biSizeImage, static_cast<DWORD>(64 * 48 * 4));
        CHECK_EQ(rgbVih->bmiHeader.biCompression, static_cast<DWORD>(BI_RGB));
    }

    LAVFrame yuy50{};
    yuy50.width = 50;
    yuy50.height = 48;
    yuy50.format = LAVPixFmt_YUY2;
    yuy50.bpp = 8;
    AllocLAVFrameBuffers(&yuy50);
    for (int row{ 0 }; row < 48; ++row)
    {
        BYTE *line{ yuy50.data[0U] + (row * yuy50.stride[0U]) };
        for (int x{ 0 }; x < 50; x += 2)
        {
            line[(x * 2)] = 80;
            line[(x * 2) + 1] = 90;
            line[(x * 2) + 2] = 80;
            line[(x * 2) + 3] = 160;
        }
        line[96U] = 11;
        line[97U] = 22;
        line[98U] = 33;
        line[99U] = 44;
    }
    const BYTE *pyuy50[4U]{ yuy50.data[0U], nullptr, nullptr, nullptr };
    const std::ptrdiff_t syuy50[4U]{ yuy50.stride[0U], 0, 0, 0 };
    conv.SetInputFmt(LAVPixFmt_YUY2, 8);
    conv.SetOutputPixFmt(LAVOutPixFmt_YV16);
    const DWORD yv16_50{ conv.GetImageSize(50, 48, LAVOutPixFmt_YV16) };
    std::uint8_t *fromYuy50{ aligned_buffer(yv16_50) };
    CHECK(fromYuy50 != nullptr);
    if (fromYuy50)
    {
        CHECK_EQ(conv.Convert(pyuy50, syuy50, fromYuy50, 50, 48, 50, 48), S_OK);
        CHECK_EQ(fromYuy50[48U], 11);
        CHECK_EQ(fromYuy50[49U], 33);
        CHECK_EQ(fromYuy50[(50 * 48) + 24U], 44);
        CHECK_EQ(fromYuy50[(50 * 48) + (25 * 48) + 24U], 22);
        _aligned_free(fromYuy50);
    }
    FreeLAVFrameBuffers(&yuy50);

    LAVFrame y216_50{};
    y216_50.width = 50;
    y216_50.height = 48;
    y216_50.format = LAVPixFmt_Y216;
    y216_50.bpp = 16;
    AllocLAVFrameBuffers(&y216_50);
    auto *y216Words{ reinterpret_cast<std::uint16_t *>(y216_50.data[0U]) };
    for (int row{ 0 }; row < 48; ++row)
    {
        std::uint16_t *line{ y216Words + ((row * y216_50.stride[0U]) / 2) };
        for (int x{ 0 }; x < 50; x += 2)
        {
            line[x * 2] = 0xA500;
            line[(x * 2) + 1] = 0x4000;
            line[(x * 2) + 2] = 0xA500;
            line[(x * 2) + 3] = 0x6000;
        }
        line[96U] = 0x1100;
        line[97U] = 0x2200;
        line[98U] = 0x3300;
        line[99U] = 0x4400;
    }
    const BYTE *py21650[4U]{ y216_50.data[0U], nullptr, nullptr, nullptr };
    const std::ptrdiff_t sy21650[4U]{ y216_50.stride[0U], 0, 0, 0 };
    conv.SetInputFmt(LAVPixFmt_Y216, 16);
    conv.SetOutputPixFmt(LAVOutPixFmt_P210);
    const DWORD p210_50{ conv.GetImageSize(56, 48, LAVOutPixFmt_P210) };
    std::uint8_t *p210y50{ aligned_buffer(p210_50) };
    CHECK(p210y50 != nullptr);
    if (p210y50)
    {
        CHECK_EQ(conv.Convert(py21650, sy21650, p210y50, 50, 48, 56, 48), S_OK);
        const std::uint16_t *outY{ reinterpret_cast<const std::uint16_t *>(p210y50) };
        CHECK_EQ(outY[49U], 0x3300);
        _aligned_free(p210y50);
    }
    FreeLAVFrameBuffers(&y216_50);

    LAVFrame yuy16{};
    yuy16.width = 16;
    yuy16.height = 16;
    yuy16.format = LAVPixFmt_YUY2;
    yuy16.bpp = 8;
    AllocLAVFrameBuffers(&yuy16);
    for (int i{ 0 }; i < (yuy16.stride[0U] * 16); i += 4)
    {
        yuy16.data[0U][i] = 80;
        yuy16.data[0U][i + 1] = 90;
        yuy16.data[0U][i + 2] = 80;
        yuy16.data[0U][i + 3] = 160;
    }
    yuy16.data[0U][28U] = 11;
    yuy16.data[0U][29U] = 22;
    yuy16.data[0U][30U] = 33;
    yuy16.data[0U][31U] = 44;
    yuy16.direct = true;
    yuy16.direct_lock = &unit_direct_lock;
    yuy16.direct_unlock = &unit_direct_unlock;
    conv.SetInputFmt(LAVPixFmt_YUY2, 8);
    conv.SetOutputPixFmt(LAVOutPixFmt_YUY2);
    const DWORD yuy16Size{ conv.GetImageSize(16, 16, LAVOutPixFmt_YUY2) };
    std::uint8_t *yuy16Out{ aligned_buffer(yuy16Size) };
    CHECK(yuy16Out != nullptr);
    if (yuy16Out)
    {
        CHECK_EQ(conv.ConvertDirect(&yuy16, yuy16Out, 16, 16, 16, 16), S_OK);
        CHECK_EQ(yuy16Out[28U], 11);
        CHECK_EQ(yuy16Out[29U], 22);
        CHECK_EQ(yuy16Out[30U], 33);
        CHECK_EQ(yuy16Out[31U], 44);
        _aligned_free(yuy16Out);
    }
    FreeLAVFrameBuffers(&yuy16);

    LAVFrame tall{ make_yuv420(64, 592, 80, 90, 160) };
    const BYTE *tallPlanes[4U]{ tall.data[0U], tall.data[1U], tall.data[2U], nullptr };
    const std::ptrdiff_t tallStrides[4U]{ tall.stride[0U], tall.stride[1U], tall.stride[2U], 0 };
    conv.SetInputFmt(LAVPixFmt_YUV420, 8);
    conv.SetOutputPixFmt(LAVOutPixFmt_RGB32);
    const DWORD tallRgbSize{ conv.GetImageSize(64, 592, LAVOutPixFmt_RGB32) };
    std::uint8_t *tallUnknown{ aligned_buffer(tallRgbSize) };
    std::uint8_t *tall709{ aligned_buffer(tallRgbSize) };
    std::uint8_t *tall601{ aligned_buffer(tallRgbSize) };
    CHECK((tallUnknown != nullptr) && (tall709 != nullptr) && (tall601 != nullptr));
    if ((tallUnknown != nullptr) && (tall709 != nullptr) && (tall601 != nullptr))
    {
        conv.SetColorProps(DXVA2_ExtendedFormat{}, 0);
        CHECK_EQ(conv.Convert(tallPlanes, tallStrides, tallUnknown, 64, 592, 64, 592), S_OK);
        DXVA2_ExtendedFormat props709{};
        props709.VideoTransferMatrix = DXVA2_VideoTransferMatrix_BT709;
        conv.SetColorProps(props709, 0);
        CHECK_EQ(conv.Convert(tallPlanes, tallStrides, tall709, 64, 592, 64, 592), S_OK);
        DXVA2_ExtendedFormat props601{};
        props601.VideoTransferMatrix = DXVA2_VideoTransferMatrix_BT601;
        conv.SetColorProps(props601, 0);
        CHECK_EQ(conv.Convert(tallPlanes, tallStrides, tall601, 64, 592, 64, 592), S_OK);
        CHECK_EQ(tallUnknown[0U], tall709[0U]);
        CHECK_EQ(tallUnknown[1U], tall709[1U]);
        CHECK_EQ(tallUnknown[2U], tall709[2U]);
        CHECK((tall709[0U] != tall601[0U]) || (tall709[1U] != tall601[1U]) || (tall709[2U] != tall601[2U]));
        _aligned_free(tallUnknown);
        _aligned_free(tall709);
        _aligned_free(tall601);
    }
    FreeLAVFrameBuffers(&tall);

    LAVFrame yuyHd{};
    yuyHd.width = 64;
    yuyHd.height = 720;
    yuyHd.format = LAVPixFmt_YUY2;
    yuyHd.bpp = 8;
    AllocLAVFrameBuffers(&yuyHd);
    for (int i{ 0 }; i < (yuyHd.stride[0U] * 720); i += 4)
    {
        yuyHd.data[0U][i] = 80;
        yuyHd.data[0U][i + 1] = 90;
        yuyHd.data[0U][i + 2] = 80;
        yuyHd.data[0U][i + 3] = 160;
    }
    const BYTE *pyuyHd[4U]{ yuyHd.data[0U], nullptr, nullptr, nullptr };
    const std::ptrdiff_t syuyHd[4U]{ yuyHd.stride[0U], 0, 0, 0 };
    conv.SetInputFmt(LAVPixFmt_YUY2, 8);
    conv.SetOutputPixFmt(LAVOutPixFmt_RGB32);
    const DWORD yuyHdSize{ conv.GetImageSize(64, 720, LAVOutPixFmt_RGB32) };
    std::uint8_t *yuyHdUnknown{ aligned_buffer(yuyHdSize) };
    std::uint8_t *yuyHd709{ aligned_buffer(yuyHdSize) };
    std::uint8_t *yuyHd601{ aligned_buffer(yuyHdSize) };
    CHECK((yuyHdUnknown != nullptr) && (yuyHd709 != nullptr) && (yuyHd601 != nullptr));
    if ((yuyHdUnknown != nullptr) && (yuyHd709 != nullptr) && (yuyHd601 != nullptr))
    {
        conv.SetColorProps(DXVA2_ExtendedFormat{}, 0);
        CHECK_EQ(conv.Convert(pyuyHd, syuyHd, yuyHdUnknown, 64, 720, 64, 720), S_OK);
        DXVA2_ExtendedFormat props709{};
        props709.VideoTransferMatrix = DXVA2_VideoTransferMatrix_BT709;
        conv.SetColorProps(props709, 0);
        CHECK_EQ(conv.Convert(pyuyHd, syuyHd, yuyHd709, 64, 720, 64, 720), S_OK);
        DXVA2_ExtendedFormat props601{};
        props601.VideoTransferMatrix = DXVA2_VideoTransferMatrix_BT601;
        conv.SetColorProps(props601, 0);
        CHECK_EQ(conv.Convert(pyuyHd, syuyHd, yuyHd601, 64, 720, 64, 720), S_OK);
        CHECK_EQ(yuyHdUnknown[0U], yuyHd709[0U]);
        CHECK_EQ(yuyHdUnknown[1U], yuyHd709[1U]);
        CHECK_EQ(yuyHdUnknown[2U], yuyHd709[2U]);
        CHECK((yuyHd709[0U] != yuyHd601[0U]) || (yuyHd709[1U] != yuyHd601[1U]) || (yuyHd709[2U] != yuyHd601[2U]));
        _aligned_free(yuyHdUnknown);
        _aligned_free(yuyHd709);
        _aligned_free(yuyHd601);
    }
    FreeLAVFrameBuffers(&yuyHd);

    LAVFrame sdWide{ make_yuv420(1024, 16, 80, 90, 160) };
    const BYTE *sdWidePlanes[4U]{ sdWide.data[0U], sdWide.data[1U], sdWide.data[2U], nullptr };
    const std::ptrdiff_t sdWideStrides[4U]{ sdWide.stride[0U], sdWide.stride[1U], sdWide.stride[2U], 0 };
    conv.SetInputFmt(LAVPixFmt_YUV420, 8);
    conv.SetOutputPixFmt(LAVOutPixFmt_RGB32);
    const DWORD sdWideSize{ conv.GetImageSize(1024, 16, LAVOutPixFmt_RGB32) };
    std::uint8_t *sdWideUnknown{ aligned_buffer(sdWideSize) };
    std::uint8_t *sdWide709{ aligned_buffer(sdWideSize) };
    std::uint8_t *sdWide601{ aligned_buffer(sdWideSize) };
    CHECK((sdWideUnknown != nullptr) && (sdWide709 != nullptr) && (sdWide601 != nullptr));
    if ((sdWideUnknown != nullptr) && (sdWide709 != nullptr) && (sdWide601 != nullptr))
    {
        conv.SetColorProps(DXVA2_ExtendedFormat{}, 0);
        CHECK_EQ(conv.Convert(sdWidePlanes, sdWideStrides, sdWideUnknown, 1024, 16, 1024, 16), S_OK);
        DXVA2_ExtendedFormat props709{};
        props709.VideoTransferMatrix = DXVA2_VideoTransferMatrix_BT709;
        conv.SetColorProps(props709, 0);
        CHECK_EQ(conv.Convert(sdWidePlanes, sdWideStrides, sdWide709, 1024, 16, 1024, 16), S_OK);
        DXVA2_ExtendedFormat props601{};
        props601.VideoTransferMatrix = DXVA2_VideoTransferMatrix_BT601;
        conv.SetColorProps(props601, 0);
        CHECK_EQ(conv.Convert(sdWidePlanes, sdWideStrides, sdWide601, 1024, 16, 1024, 16), S_OK);
        CHECK_EQ(sdWideUnknown[0U], sdWide601[0U]);
        CHECK_EQ(sdWideUnknown[1U], sdWide601[1U]);
        CHECK_EQ(sdWideUnknown[2U], sdWide601[2U]);
        CHECK((sdWide709[0U] != sdWide601[0U]) || (sdWide709[1U] != sdWide601[1U]) || (sdWide709[2U] != sdWide601[2U]));
        _aligned_free(sdWideUnknown);
        _aligned_free(sdWide709);
        _aligned_free(sdWide601);
    }
    FreeLAVFrameBuffers(&sdWide);

    LAVFrame hdWide{ make_yuv420(1088, 16, 80, 90, 160) };
    const BYTE *hdWidePlanes[4U]{ hdWide.data[0U], hdWide.data[1U], hdWide.data[2U], nullptr };
    const std::ptrdiff_t hdWideStrides[4U]{ hdWide.stride[0U], hdWide.stride[1U], hdWide.stride[2U], 0 };
    conv.SetInputFmt(LAVPixFmt_YUV420, 8);
    conv.SetOutputPixFmt(LAVOutPixFmt_RGB32);
    const DWORD hdWideSize{ conv.GetImageSize(1088, 16, LAVOutPixFmt_RGB32) };
    std::uint8_t *hdWideUnknown{ aligned_buffer(hdWideSize) };
    std::uint8_t *hdWide709{ aligned_buffer(hdWideSize) };
    std::uint8_t *hdWide601{ aligned_buffer(hdWideSize) };
    CHECK((hdWideUnknown != nullptr) && (hdWide709 != nullptr) && (hdWide601 != nullptr));
    if ((hdWideUnknown != nullptr) && (hdWide709 != nullptr) && (hdWide601 != nullptr))
    {
        conv.SetColorProps(DXVA2_ExtendedFormat{}, 0);
        CHECK_EQ(conv.Convert(hdWidePlanes, hdWideStrides, hdWideUnknown, 1088, 16, 1088, 16), S_OK);
        DXVA2_ExtendedFormat props709{};
        props709.VideoTransferMatrix = DXVA2_VideoTransferMatrix_BT709;
        conv.SetColorProps(props709, 0);
        CHECK_EQ(conv.Convert(hdWidePlanes, hdWideStrides, hdWide709, 1088, 16, 1088, 16), S_OK);
        DXVA2_ExtendedFormat props601{};
        props601.VideoTransferMatrix = DXVA2_VideoTransferMatrix_BT601;
        conv.SetColorProps(props601, 0);
        CHECK_EQ(conv.Convert(hdWidePlanes, hdWideStrides, hdWide601, 1088, 16, 1088, 16), S_OK);
        CHECK_EQ(hdWideUnknown[0U], hdWide709[0U]);
        CHECK_EQ(hdWideUnknown[1U], hdWide709[1U]);
        CHECK_EQ(hdWideUnknown[2U], hdWide709[2U]);
        CHECK((hdWide709[0U] != hdWide601[0U]) || (hdWide709[1U] != hdWide601[1U]) || (hdWide709[2U] != hdWide601[2U]));
        _aligned_free(hdWideUnknown);
        _aligned_free(hdWide709);
        _aligned_free(hdWide601);
    }
    FreeLAVFrameBuffers(&hdWide);

    LAVFrame yuyWide{};
    yuyWide.width = 1280;
    yuyWide.height = 16;
    yuyWide.format = LAVPixFmt_YUY2;
    yuyWide.bpp = 8;
    AllocLAVFrameBuffers(&yuyWide);
    for (int i{ 0 }; i < (yuyWide.stride[0U] * 16); i += 4)
    {
        yuyWide.data[0U][i] = 80;
        yuyWide.data[0U][i + 1] = 90;
        yuyWide.data[0U][i + 2] = 80;
        yuyWide.data[0U][i + 3] = 160;
    }
    const BYTE *pyuyWide[4U]{ yuyWide.data[0U], nullptr, nullptr, nullptr };
    const std::ptrdiff_t syuyWide[4U]{ yuyWide.stride[0U], 0, 0, 0 };
    conv.SetInputFmt(LAVPixFmt_YUY2, 8);
    conv.SetOutputPixFmt(LAVOutPixFmt_RGB32);
    const DWORD yuyWideSize{ conv.GetImageSize(1280, 16, LAVOutPixFmt_RGB32) };
    std::uint8_t *yuyWideUnknown{ aligned_buffer(yuyWideSize) };
    std::uint8_t *yuyWide709{ aligned_buffer(yuyWideSize) };
    std::uint8_t *yuyWide601{ aligned_buffer(yuyWideSize) };
    CHECK((yuyWideUnknown != nullptr) && (yuyWide709 != nullptr) && (yuyWide601 != nullptr));
    if ((yuyWideUnknown != nullptr) && (yuyWide709 != nullptr) && (yuyWide601 != nullptr))
    {
        conv.SetColorProps(DXVA2_ExtendedFormat{}, 0);
        CHECK_EQ(conv.Convert(pyuyWide, syuyWide, yuyWideUnknown, 1280, 16, 1280, 16), S_OK);
        DXVA2_ExtendedFormat props709{};
        props709.VideoTransferMatrix = DXVA2_VideoTransferMatrix_BT709;
        conv.SetColorProps(props709, 0);
        CHECK_EQ(conv.Convert(pyuyWide, syuyWide, yuyWide709, 1280, 16, 1280, 16), S_OK);
        DXVA2_ExtendedFormat props601{};
        props601.VideoTransferMatrix = DXVA2_VideoTransferMatrix_BT601;
        conv.SetColorProps(props601, 0);
        CHECK_EQ(conv.Convert(pyuyWide, syuyWide, yuyWide601, 1280, 16, 1280, 16), S_OK);
        CHECK_EQ(yuyWideUnknown[0U], yuyWide709[0U]);
        CHECK_EQ(yuyWideUnknown[1U], yuyWide709[1U]);
        CHECK_EQ(yuyWideUnknown[2U], yuyWide709[2U]);
        CHECK((yuyWide709[0U] != yuyWide601[0U]) || (yuyWide709[1U] != yuyWide601[1U]) ||
              (yuyWide709[2U] != yuyWide601[2U]));
        _aligned_free(yuyWideUnknown);
        _aligned_free(yuyWide709);
        _aligned_free(yuyWide601);
    }
    FreeLAVFrameBuffers(&yuyWide);
}

LAV_TEST(pixconv, remaining_gap_swscale_and_uyvy)
{
    StubVideoSettings settings;
    CLAVPixFmtConverter conv;
    conv.SetSettings(&settings);

    LAVFrame src{ make_yuv420(64, 48, 80, 90, 160) };
    const BYTE *planes[4U]{ src.data[0U], src.data[1U], src.data[2U], nullptr };
    const std::ptrdiff_t strides[4U]{ src.stride[0U], src.stride[1U], src.stride[2U], 0 };
    conv.SetInputFmt(LAVPixFmt_YUV420, 8);

    conv.SetOutputPixFmt(LAVOutPixFmt_P210);
    const DWORD p210Size{ conv.GetImageSize(64, 48, LAVOutPixFmt_P210) };
    std::uint8_t *p210{ aligned_buffer(p210Size) };
    CHECK_EQ(conv.Convert(planes, strides, p210, 64, 48, 64, 48), S_OK);
    CHECK(p210[0U] != 0 || p210[1U] != 0);
    _aligned_free(p210);

    conv.SetOutputPixFmt(LAVOutPixFmt_P216);
    const DWORD p216Size{ conv.GetImageSize(64, 48, LAVOutPixFmt_P216) };
    std::uint8_t *p216{ aligned_buffer(p216Size) };
    CHECK_EQ(conv.Convert(planes, strides, p216, 64, 48, 64, 48), S_OK);
    CHECK(p216[0U] != 0 || p216[1U] != 0);
    _aligned_free(p216);

    conv.SetOutputPixFmt(LAVOutPixFmt_v210);
    const DWORD v210Size{ conv.GetImageSize(64, 48, LAVOutPixFmt_v210) };
    std::uint8_t *v210{ aligned_buffer(v210Size) };
    CHECK_EQ(conv.Convert(planes, strides, v210, 64, 48, 64, 48), S_OK);
    CHECK((v210[0U] != 0) || (v210[1U] != 0) || (v210[2U] != 0));
    _aligned_free(v210);

    conv.SetOutputPixFmt(LAVOutPixFmt_Y410);
    const DWORD y410Size{ conv.GetImageSize(64, 48, LAVOutPixFmt_Y410) };
    std::uint8_t *y410{ aligned_buffer(y410Size) };
    CHECK_EQ(conv.Convert(planes, strides, y410, 64, 48, 64, 48), S_OK);
    CHECK((y410[0U] != 0) || (y410[1U] != 0) || (y410[2U] != 0));
    _aligned_free(y410);

    conv.SetOutputPixFmt(LAVOutPixFmt_v410);
    const DWORD v410Size{ conv.GetImageSize(64, 48, LAVOutPixFmt_v410) };
    std::uint8_t *v410{ aligned_buffer(v410Size) };
    CHECK_EQ(conv.Convert(planes, strides, v410, 64, 48, 64, 48), S_OK);
    CHECK((v410[0U] != 0) || (v410[1U] != 0) || (v410[2U] != 0));
    _aligned_free(v410);
    FreeLAVFrameBuffers(&src);

    LAVFrame yuy2{};
    yuy2.width = 64;
    yuy2.height = 48;
    yuy2.format = LAVPixFmt_YUY2;
    yuy2.bpp = 8;
    AllocLAVFrameBuffers(&yuy2);
    for (int i{ 0 }; i < (yuy2.stride[0U] * 48); i += 4)
    {
        yuy2.data[0U][i] = 80;
        yuy2.data[0U][i + 1] = 90;
        yuy2.data[0U][i + 2] = 80;
        yuy2.data[0U][i + 3] = 160;
    }
    const BYTE *pyuy[4U]{ yuy2.data[0U], nullptr, nullptr, nullptr };
    const std::ptrdiff_t syuy[4U]{ yuy2.stride[0U], 0, 0, 0 };
    conv.SetInputFmt(LAVPixFmt_YUY2, 8);
    conv.SetOutputPixFmt(LAVOutPixFmt_UYVY);
    const DWORD uyvySize{ conv.GetImageSize(64, 48, LAVOutPixFmt_UYVY) };
    std::uint8_t *uyvy{ aligned_buffer(uyvySize) };
    CHECK_EQ(conv.Convert(pyuy, syuy, uyvy, 64, 48, 64, 48), S_OK);
    CHECK_EQ(uyvy[0U], 90);
    CHECK_EQ(uyvy[1U], 80);
    CHECK_EQ(uyvy[2U], 160);
    _aligned_free(uyvy);
    FreeLAVFrameBuffers(&yuy2);
}

