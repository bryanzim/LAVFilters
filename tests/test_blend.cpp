#include "harness.h"

#include "prefix.h"
#include "UnitStubs.h"

extern "C"
{
#include <libswscale/swscale.h>
}

#include "SubRenderIntf.h"
#include "LAVSubtitleConsumer.h"

#include <cstdint>
#include <cstring>
#include <vector>

struct LavUnitSubtitleAccess
{
    static HRESULT Process(CLAVSubtitleConsumer &consumer, const LAVPixelFormat pixFmt, const int bpp, RECT videoRect,
                           BYTE *videoData[4U], std::ptrdiff_t videoStride[4U], RECT subRect, POINT subPosition,
                           SIZE subSize, const std::uint8_t *rgbData, const std::ptrdiff_t pitch)
    {
        return consumer.ProcessSubtitleBitmap(pixFmt, bpp, videoRect, videoData, videoStride, subRect, subPosition,
                                              subSize, rgbData, pitch);
    }
};

LAV_TEST(blend, rgb_and_yuv)
{
    CLAVSubtitleConsumer consumer(nullptr);

    std::vector<BYTE> rgb(8U * 8U * 4U, 0);
    BYTE *rgbPlanes[4U]{ rgb.data(), nullptr, nullptr, nullptr };
    std::ptrdiff_t rgbStride[4U]{ 32, 0, 0, 0 };
    std::vector<std::uint8_t> overlay(8U * 8U * 4U, 0);
    for (std::size_t i{ 0U }; i < overlay.size(); i += 4U)
    {
        overlay[i] = 10;
        overlay[i + 1U] = 20;
        overlay[i + 2U] = 30;
        overlay[i + 3U] = 255;
    }
    RECT videoRect{ 0, 0, 8, 8 };
    RECT subRect{ 0, 0, 8, 8 };
    POINT pos{ 0, 0 };
    SIZE size{ 8, 8 };
    CHECK_EQ(LavUnitSubtitleAccess::Process(consumer, LAVPixFmt_RGB32, 8, videoRect, rgbPlanes, rgbStride, subRect, pos,
                                            size, overlay.data(), 32),
             S_OK);
    CHECK_EQ(rgb[0U], 10);
    CHECK_EQ(rgb[1U], 20);
    CHECK_EQ(rgb[2U], 30);

    overlay[3U] = 0;
    rgb[0U] = 1;
    rgb[1U] = 2;
    rgb[2U] = 3;
    CHECK_EQ(LavUnitSubtitleAccess::Process(consumer, LAVPixFmt_RGB32, 8, videoRect, rgbPlanes, rgbStride, subRect, pos,
                                            size, overlay.data(), 32),
             S_OK);
    CHECK_EQ(rgb[0U], 1);

    LAVFrame yuv{};
    yuv.width = 16;
    yuv.height = 16;
    yuv.format = LAVPixFmt_YUV420;
    yuv.bpp = 8;
    AllocLAVFrameBuffers(&yuv);
    std::memset(yuv.data[0U], 16, static_cast<std::size_t>(yuv.stride[0U] * 16));
    std::memset(yuv.data[1U], 128, static_cast<std::size_t>(yuv.stride[1U] * 8));
    std::memset(yuv.data[2U], 128, static_cast<std::size_t>(yuv.stride[2U] * 8));
    BYTE *yuvPlanes[4U]{ yuv.data[0U], yuv.data[1U], yuv.data[2U], nullptr };
    std::ptrdiff_t yuvStride[4U]{ yuv.stride[0U], yuv.stride[1U], yuv.stride[2U], 0 };
    std::vector<std::uint8_t> yuvOverlay(16U * 16U * 4U, 0);
    for (std::size_t i{ 0U }; i < yuvOverlay.size(); i += 4U)
    {
        yuvOverlay[i] = 235;
        yuvOverlay[i + 1U] = 235;
        yuvOverlay[i + 2U] = 235;
        yuvOverlay[i + 3U] = 255;
    }
    RECT yuvRect{ 0, 0, 16, 16 };
    SIZE yuvSize{ 16, 16 };
    CHECK_EQ(LavUnitSubtitleAccess::Process(consumer, LAVPixFmt_YUV420, 8, yuvRect, yuvPlanes, yuvStride, yuvRect, pos,
                                            yuvSize, yuvOverlay.data(), 64),
             S_OK);
    CHECK(yuv.data[0U][0U] != 16);
    const BYTE overlayY{ yuv.data[0U][0U] };
    FreeLAVFrameBuffers(&yuv);

    LAVFrame nv12{};
    nv12.width = 16;
    nv12.height = 16;
    nv12.format = LAVPixFmt_NV12;
    nv12.bpp = 8;
    AllocLAVFrameBuffers(&nv12);
    std::memset(nv12.data[0U], 16, static_cast<std::size_t>(nv12.stride[0U] * 16));
    std::memset(nv12.data[1U], 128, static_cast<std::size_t>(nv12.stride[1U] * 8));
    BYTE *nvPlanes[4U]{ nv12.data[0U], nv12.data[1U], nullptr, nullptr };
    std::ptrdiff_t nvStride[4U]{ nv12.stride[0U], nv12.stride[1U], 0, 0 };
    CHECK_EQ(LavUnitSubtitleAccess::Process(consumer, LAVPixFmt_NV12, 8, yuvRect, nvPlanes, nvStride, yuvRect, pos, yuvSize,
                                            yuvOverlay.data(), 64),
             S_OK);
    CHECK(nv12.data[0U][0U] != 16);
    FreeLAVFrameBuffers(&nv12);

    LAVFrame p016{};
    p016.width = 16;
    p016.height = 16;
    p016.format = LAVPixFmt_P016;
    p016.bpp = 10;
    AllocLAVFrameBuffers(&p016);
    auto *y16{ reinterpret_cast<std::uint16_t *>(p016.data[0U]) };
    auto *uv16{ reinterpret_cast<std::uint16_t *>(p016.data[1U]) };
    for (int i{ 0 }; i < ((p016.stride[0U] / 2) * 16); ++i)
    {
        y16[i] = static_cast<std::uint16_t>(16 << 8);
    }
    for (int i{ 0 }; i < ((p016.stride[1U] / 2) * 8); ++i)
    {
        uv16[i] = static_cast<std::uint16_t>(128 << 8);
    }
    BYTE *pPlanes[4U]{ p016.data[0U], p016.data[1U], nullptr, nullptr };
    std::ptrdiff_t pStride[4U]{ p016.stride[0U], p016.stride[1U], 0, 0 };
    CHECK_EQ(LavUnitSubtitleAccess::Process(consumer, LAVPixFmt_P016, 10, yuvRect, pPlanes, pStride, yuvRect, pos, yuvSize,
                                            yuvOverlay.data(), 64),
             S_OK);
    CHECK_EQ(y16[0U], static_cast<std::uint16_t>(overlayY << 8));
    FreeLAVFrameBuffers(&p016);

    LAVFrame yuv422{};
    yuv422.width = 16;
    yuv422.height = 16;
    yuv422.format = LAVPixFmt_YUV422;
    yuv422.bpp = 8;
    AllocLAVFrameBuffers(&yuv422);
    std::memset(yuv422.data[0U], 16, static_cast<std::size_t>(yuv422.stride[0U] * 16));
    std::memset(yuv422.data[1U], 128, static_cast<std::size_t>(yuv422.stride[1U] * 16));
    std::memset(yuv422.data[2U], 128, static_cast<std::size_t>(yuv422.stride[2U] * 16));
    BYTE *yuv422Planes[4U]{ yuv422.data[0U], yuv422.data[1U], yuv422.data[2U], nullptr };
    std::ptrdiff_t yuv422Stride[4U]{ yuv422.stride[0U], yuv422.stride[1U], yuv422.stride[2U], 0 };
    std::vector<std::uint8_t> yuv422Overlay(16U * 16U * 4U, 0);
    for (std::size_t i{ 0U }; i < yuv422Overlay.size(); i += 4U)
    {
        yuv422Overlay[i] = 0;
        yuv422Overlay[i + 1U] = 0;
        yuv422Overlay[i + 2U] = 255;
        yuv422Overlay[i + 3U] = 255;
    }
    CHECK_EQ(LavUnitSubtitleAccess::Process(consumer, LAVPixFmt_YUV422, 8, yuvRect, yuv422Planes, yuv422Stride, yuvRect,
                                            pos, yuvSize, yuv422Overlay.data(), 64),
             S_OK);
    CHECK(yuv422.data[0U][0U] != 16);
    CHECK(yuv422.data[1U][0U] != 128);
    CHECK(yuv422.data[1U][static_cast<std::size_t>(yuv422.stride[1U] * 15)] != 128);
    FreeLAVFrameBuffers(&yuv422);

    LAVFrame yuv10{};
    yuv10.width = 16;
    yuv10.height = 16;
    yuv10.format = LAVPixFmt_YUV420bX;
    yuv10.bpp = 10;
    AllocLAVFrameBuffers(&yuv10);
    auto *y10{ reinterpret_cast<std::uint16_t *>(yuv10.data[0U]) };
    auto *u10{ reinterpret_cast<std::uint16_t *>(yuv10.data[1U]) };
    auto *v10{ reinterpret_cast<std::uint16_t *>(yuv10.data[2U]) };
    for (int i{ 0 }; i < ((yuv10.stride[0U] / 2) * 16); ++i)
    {
        y10[i] = 16;
    }
    for (int i{ 0 }; i < ((yuv10.stride[1U] / 2) * 8); ++i)
    {
        u10[i] = 128;
        v10[i] = 128;
    }
    BYTE *yuv10Planes[4U]{ yuv10.data[0U], yuv10.data[1U], yuv10.data[2U], nullptr };
    std::ptrdiff_t yuv10Stride[4U]{ yuv10.stride[0U], yuv10.stride[1U], yuv10.stride[2U], 0 };
    CHECK_EQ(LavUnitSubtitleAccess::Process(consumer, LAVPixFmt_YUV420bX, 10, yuvRect, yuv10Planes, yuv10Stride, yuvRect,
                                            pos, yuvSize, yuvOverlay.data(), 64),
             S_OK);
    CHECK_EQ(y10[0U], static_cast<std::uint16_t>(overlayY << 2));
    FreeLAVFrameBuffers(&yuv10);

    std::vector<BYTE> rgb24(8U * 8U * 3U, 4);
    BYTE *rgb24Planes[4U]{ rgb24.data(), nullptr, nullptr, nullptr };
    std::ptrdiff_t rgb24Stride[4U]{ 24, 0, 0, 0 };
    overlay[3U] = 255;
    CHECK_EQ(LavUnitSubtitleAccess::Process(consumer, LAVPixFmt_RGB24, 8, videoRect, rgb24Planes, rgb24Stride, subRect,
                                            pos, size, overlay.data(), 32),
             S_OK);
    CHECK_EQ(rgb24[0U], 10);
    CHECK_EQ(rgb24[1U], 20);
    CHECK_EQ(rgb24[2U], 30);

    rgb[0U] = 100;
    rgb[1U] = 50;
    rgb[2U] = 0;
    overlay[0U] = 200;
    overlay[1U] = 150;
    overlay[2U] = 100;
    overlay[3U] = 128;
    CHECK_EQ(LavUnitSubtitleAccess::Process(consumer, LAVPixFmt_RGB32, 8, videoRect, rgbPlanes, rgbStride, subRect, pos,
                                            size, overlay.data(), 32),
             S_OK);
    const auto fast_div255 = [](const int value) { return ((((value) + 128) * 257) >> 16); };
    CHECK_EQ(rgb[0U], static_cast<BYTE>(fast_div255(100 * (255 - 128)) + 200));
    CHECK_EQ(rgb[1U], static_cast<BYTE>(fast_div255(50 * (255 - 128)) + 150));
    CHECK_EQ(rgb[2U], static_cast<BYTE>(fast_div255(0 * (255 - 128)) + 100));

    LAVFrame yuv444{};
    yuv444.width = 16;
    yuv444.height = 16;
    yuv444.format = LAVPixFmt_YUV444;
    yuv444.bpp = 8;
    AllocLAVFrameBuffers(&yuv444);
    std::memset(yuv444.data[0U], 16, static_cast<std::size_t>(yuv444.stride[0U] * 16));
    std::memset(yuv444.data[1U], 128, static_cast<std::size_t>(yuv444.stride[1U] * 16));
    std::memset(yuv444.data[2U], 128, static_cast<std::size_t>(yuv444.stride[2U] * 16));
    BYTE *yuv444Planes[4U]{ yuv444.data[0U], yuv444.data[1U], yuv444.data[2U], nullptr };
    std::ptrdiff_t yuv444Stride[4U]{ yuv444.stride[0U], yuv444.stride[1U], yuv444.stride[2U], 0 };
    CHECK_EQ(LavUnitSubtitleAccess::Process(consumer, LAVPixFmt_YUV444, 8, yuvRect, yuv444Planes, yuv444Stride, yuvRect,
                                            pos, yuvSize, yuv422Overlay.data(), 64),
             S_OK);
    CHECK(yuv444.data[0U][0U] != 16);
    CHECK(yuv444.data[1U][0U] != 128);
    CHECK(yuv444.data[1U][static_cast<std::size_t>(yuv444.stride[1U] * 15)] != 128);
    FreeLAVFrameBuffers(&yuv444);

    std::vector<BYTE> rgbOffset(8U * 8U * 4U, 7);
    BYTE *offsetPlanes[4U]{ rgbOffset.data(), nullptr, nullptr, nullptr };
    POINT offsetPos{ 2, 3 };
    SIZE offsetSize{ 2, 2 };
    RECT offsetSub{ videoRect };
    std::vector<std::uint8_t> smallOverlay(2U * 2U * 4U, 0);
    for (std::size_t i{ 0U }; i < smallOverlay.size(); i += 4U)
    {
        smallOverlay[i] = 11;
        smallOverlay[i + 1U] = 22;
        smallOverlay[i + 2U] = 33;
        smallOverlay[i + 3U] = 255;
    }
    CHECK_EQ(LavUnitSubtitleAccess::Process(consumer, LAVPixFmt_RGB32, 8, videoRect, offsetPlanes, rgbStride, offsetSub,
                                            offsetPos, offsetSize, smallOverlay.data(), 8),
             S_OK);
    CHECK_EQ(rgbOffset[0U], 7);
    const std::size_t offsetIndex{ ((3U * 8U) + 2U) * 4U };
    CHECK_EQ(rgbOffset[offsetIndex], 11);
    CHECK_EQ(rgbOffset[offsetIndex + 1U], 22);
    CHECK_EQ(rgbOffset[offsetIndex + 2U], 33);

    std::vector<BYTE> yuy2(16U * 16U * 2U, 0);
    for (std::size_t i{ 0U }; i < yuy2.size(); i += 4U)
    {
        yuy2[i] = 16;
        yuy2[i + 1U] = 128;
        yuy2[i + 2U] = 16;
        yuy2[i + 3U] = 128;
    }
    BYTE *yuy2Planes[4U]{ yuy2.data(), nullptr, nullptr, nullptr };
    std::ptrdiff_t yuy2Stride[4U]{ 32, 0, 0, 0 };
    CHECK_EQ(LavUnitSubtitleAccess::Process(consumer, LAVPixFmt_YUY2, 8, yuvRect, yuy2Planes, yuy2Stride, yuvRect, pos,
                                            yuvSize, yuv422Overlay.data(), 64),
             S_OK);
    CHECK(yuy2[0U] != 16);
    CHECK(yuy2[1U] != 128);

    LAVFrame yuv42210{};
    yuv42210.width = 16;
    yuv42210.height = 16;
    yuv42210.format = LAVPixFmt_YUV422bX;
    yuv42210.bpp = 10;
    AllocLAVFrameBuffers(&yuv42210);
    auto *y42210{ reinterpret_cast<std::uint16_t *>(yuv42210.data[0U]) };
    auto *u42210{ reinterpret_cast<std::uint16_t *>(yuv42210.data[1U]) };
    auto *v42210{ reinterpret_cast<std::uint16_t *>(yuv42210.data[2U]) };
    for (int i{ 0 }; i < ((yuv42210.stride[0U] / 2) * 16); ++i)
    {
        y42210[i] = 16;
    }
    for (int i{ 0 }; i < ((yuv42210.stride[1U] / 2) * 16); ++i)
    {
        u42210[i] = 128;
        v42210[i] = 128;
    }
    BYTE *yuv42210Planes[4U]{ yuv42210.data[0U], yuv42210.data[1U], yuv42210.data[2U], nullptr };
    std::ptrdiff_t yuv42210Stride[4U]{ yuv42210.stride[0U], yuv42210.stride[1U], yuv42210.stride[2U], 0 };
    CHECK_EQ(LavUnitSubtitleAccess::Process(consumer, LAVPixFmt_YUV422bX, 10, yuvRect, yuv42210Planes, yuv42210Stride,
                                            yuvRect, pos, yuvSize, yuv422Overlay.data(), 64),
             S_OK);
    CHECK(y42210[0U] != 16);
    FreeLAVFrameBuffers(&yuv42210);

    LAVFrame yuv44410{};
    yuv44410.width = 16;
    yuv44410.height = 16;
    yuv44410.format = LAVPixFmt_YUV444bX;
    yuv44410.bpp = 10;
    AllocLAVFrameBuffers(&yuv44410);
    auto *y44410{ reinterpret_cast<std::uint16_t *>(yuv44410.data[0U]) };
    auto *u44410{ reinterpret_cast<std::uint16_t *>(yuv44410.data[1U]) };
    auto *v44410{ reinterpret_cast<std::uint16_t *>(yuv44410.data[2U]) };
    for (int i{ 0 }; i < ((yuv44410.stride[0U] / 2) * 16); ++i)
    {
        y44410[i] = 16;
    }
    for (int i{ 0 }; i < ((yuv44410.stride[1U] / 2) * 16); ++i)
    {
        u44410[i] = 128;
        v44410[i] = 128;
    }
    BYTE *yuv44410Planes[4U]{ yuv44410.data[0U], yuv44410.data[1U], yuv44410.data[2U], nullptr };
    std::ptrdiff_t yuv44410Stride[4U]{ yuv44410.stride[0U], yuv44410.stride[1U], yuv44410.stride[2U], 0 };
    CHECK_EQ(LavUnitSubtitleAccess::Process(consumer, LAVPixFmt_YUV444bX, 10, yuvRect, yuv44410Planes, yuv44410Stride,
                                            yuvRect, pos, yuvSize, yuv422Overlay.data(), 64),
             S_OK);
    CHECK(y44410[0U] != 16);
    FreeLAVFrameBuffers(&yuv44410);

    LAVFrame yuvPartial{};
    yuvPartial.width = 16;
    yuvPartial.height = 16;
    yuvPartial.format = LAVPixFmt_YUV420;
    yuvPartial.bpp = 8;
    AllocLAVFrameBuffers(&yuvPartial);
    std::memset(yuvPartial.data[0U], 16, static_cast<std::size_t>(yuvPartial.stride[0U] * 16));
    std::memset(yuvPartial.data[1U], 128, static_cast<std::size_t>(yuvPartial.stride[1U] * 8));
    std::memset(yuvPartial.data[2U], 128, static_cast<std::size_t>(yuvPartial.stride[2U] * 8));
    BYTE *partialPlanes[4U]{ yuvPartial.data[0U], yuvPartial.data[1U], yuvPartial.data[2U], nullptr };
    std::ptrdiff_t partialStride[4U]{ yuvPartial.stride[0U], yuvPartial.stride[1U], yuvPartial.stride[2U], 0 };
    std::vector<std::uint8_t> partialOverlay(16U * 16U * 4U, 0);
    for (std::size_t i{ 0U }; i < partialOverlay.size(); i += 4U)
    {
        partialOverlay[i] = 235;
        partialOverlay[i + 1U] = 128;
        partialOverlay[i + 2U] = 128;
        partialOverlay[i + 3U] = 128;
    }
    CHECK_EQ(LavUnitSubtitleAccess::Process(consumer, LAVPixFmt_YUV420, 8, yuvRect, partialPlanes, partialStride, yuvRect,
                                            pos, yuvSize, partialOverlay.data(), 64),
             S_OK);
    CHECK(yuvPartial.data[0U][0U] != 16);
    CHECK(yuvPartial.data[0U][0U] != 235);
    FreeLAVFrameBuffers(&yuvPartial);

    LAVFrame p016Partial{};
    p016Partial.width = 16;
    p016Partial.height = 16;
    p016Partial.format = LAVPixFmt_P016;
    p016Partial.bpp = 10;
    AllocLAVFrameBuffers(&p016Partial);
    auto *yPartial16{ reinterpret_cast<std::uint16_t *>(p016Partial.data[0U]) };
    auto *uvPartial16{ reinterpret_cast<std::uint16_t *>(p016Partial.data[1U]) };
    for (int i{ 0 }; i < ((p016Partial.stride[0U] / 2) * 16); ++i)
    {
        yPartial16[i] = static_cast<std::uint16_t>(16 << 8);
    }
    for (int i{ 0 }; i < ((p016Partial.stride[1U] / 2) * 8); ++i)
    {
        uvPartial16[i] = static_cast<std::uint16_t>(128 << 8);
    }
    BYTE *p016PartialPlanes[4U]{ p016Partial.data[0U], p016Partial.data[1U], nullptr, nullptr };
    std::ptrdiff_t p016PartialStride[4U]{ p016Partial.stride[0U], p016Partial.stride[1U], 0, 0 };
    CHECK_EQ(LavUnitSubtitleAccess::Process(consumer, LAVPixFmt_P016, 10, yuvRect, p016PartialPlanes, p016PartialStride,
                                            yuvRect, pos, yuvSize, partialOverlay.data(), 64),
             S_OK);
    CHECK(yPartial16[0U] != static_cast<std::uint16_t>(16 << 8));
    FreeLAVFrameBuffers(&p016Partial);

    consumer.SetVideoSize(1280, 720);
    SIZE videoSize{};
    CHECK_EQ(consumer.GetSize("originalVideoSize", &videoSize), S_OK);
    CHECK_EQ(videoSize.cx, 1280);
    CHECK_EQ(videoSize.cy, 720);
    LPWSTR name{ nullptr };
    int chars{ 0 };
    CHECK_EQ(consumer.GetString("name", &name, &chars), S_OK);
    CHECK(name != nullptr);
    CHECK(chars > 0);
    LocalFree(name);
}

LAV_TEST(blend, leftover_scale_and_rgb24)
{
    CLAVSubtitleConsumer consumer(nullptr);

    std::vector<BYTE> rgb24(16U * 16U * 3U, 7);
    BYTE *rgbPlanes[4U]{ rgb24.data(), nullptr, nullptr, nullptr };
    std::ptrdiff_t rgbStride[4U]{ 48, 0, 0, 0 };
    std::vector<std::uint8_t> overlay(8U * 8U * 4U, 0);
    for (std::size_t i{ 0U }; i < overlay.size(); i += 4U)
    {
        overlay[i] = 11;
        overlay[i + 1U] = 22;
        overlay[i + 2U] = 33;
        overlay[i + 3U] = 255;
    }
    RECT videoRect{ 0, 0, 16, 16 };
    RECT subRect{ 0, 0, 8, 8 };
    POINT pos{ 0, 0 };
    SIZE size{ 8, 8 };
    CHECK_EQ(LavUnitSubtitleAccess::Process(consumer, LAVPixFmt_RGB24, 8, videoRect, rgbPlanes, rgbStride, subRect, pos,
                                            size, overlay.data(), 32),
             S_OK);
    CHECK(rgb24[0U] != 7);

    std::vector<std::uint8_t> scaledOverlay(4U * 4U * 4U, 0);
    for (std::size_t i{ 0U }; i < scaledOverlay.size(); i += 4U)
    {
        scaledOverlay[i] = 90;
        scaledOverlay[i + 1U] = 80;
        scaledOverlay[i + 2U] = 70;
        scaledOverlay[i + 3U] = 255;
    }
    RECT scaledSub{ 0, 0, 8, 8 };
    SIZE scaledSize{ 4, 4 };
    CHECK_EQ(LavUnitSubtitleAccess::Process(consumer, LAVPixFmt_RGB24, 8, videoRect, rgbPlanes, rgbStride, scaledSub, pos,
                                            scaledSize, scaledOverlay.data(), 16),
             S_OK);

    std::vector<std::uint8_t> premul(16U * 16U * 4U, 0);
    for (std::size_t i{ 0U }; i < premul.size(); i += 4U)
    {
        premul[i] = 64;
        premul[i + 1U] = 32;
        premul[i + 2U] = 16;
        premul[i + 3U] = 128;
    }
    LAVFrame yuv{};
    yuv.width = 16;
    yuv.height = 16;
    yuv.format = LAVPixFmt_YUV420;
    yuv.bpp = 8;
    AllocLAVFrameBuffers(&yuv);
    std::memset(yuv.data[0U], 16, static_cast<std::size_t>(yuv.stride[0U] * 16));
    std::memset(yuv.data[1U], 128, static_cast<std::size_t>(yuv.stride[1U] * 8));
    std::memset(yuv.data[2U], 128, static_cast<std::size_t>(yuv.stride[2U] * 8));
    BYTE *yuvPlanes[4U]{ yuv.data[0U], yuv.data[1U], yuv.data[2U], nullptr };
    std::ptrdiff_t yuvStride[4U]{ yuv.stride[0U], yuv.stride[1U], yuv.stride[2U], 0 };
    RECT yuvRect{ 0, 0, 16, 16 };
    SIZE yuvSize{ 16, 16 };
    CHECK_EQ(LavUnitSubtitleAccess::Process(consumer, LAVPixFmt_YUV420, 8, yuvRect, yuvPlanes, yuvStride, yuvRect, pos,
                                            yuvSize, premul.data(), 64),
             S_OK);
    CHECK(yuv.data[0U][0U] != 16);
    FreeLAVFrameBuffers(&yuv);

    std::vector<BYTE> yuy2(16U * 16U * 2U, 0);
    for (std::size_t i{ 0U }; i < yuy2.size(); i += 4U)
    {
        yuy2[i] = 16;
        yuy2[i + 1U] = 128;
        yuy2[i + 2U] = 16;
        yuy2[i + 3U] = 128;
    }
    BYTE *yuy2Planes[4U]{ yuy2.data(), nullptr, nullptr, nullptr };
    std::ptrdiff_t yuy2Stride[4U]{ 32, 0, 0, 0 };
    CHECK_EQ(LavUnitSubtitleAccess::Process(consumer, LAVPixFmt_YUY2, 8, yuvRect, yuy2Planes, yuy2Stride, yuvRect, pos,
                                            yuvSize, premul.data(), 64),
             S_OK);
    CHECK(yuy2[0U] != 16);
}

LAV_TEST(blend, leftover_scale_and_p016)
{
    CLAVSubtitleConsumer consumer(nullptr);
    std::vector<BYTE> rgb(16U * 16U * 4U, 0);
    BYTE *rgbPlanes[4U]{ rgb.data(), nullptr, nullptr, nullptr };
    std::ptrdiff_t rgbStride[4U]{ 64, 0, 0, 0 };
    RECT videoRect{ 0, 0, 16, 16 };
    RECT subRect{ 0, 0, 8, 8 };
    POINT pos{ 0, 0 };
    SIZE size{ 8, 8 };
    std::vector<std::uint8_t> overlay(8U * 8U * 4U, 0);
    for (std::size_t i{ 0U }; i < overlay.size(); i += 4U)
    {
        overlay[i] = 200;
        overlay[i + 1U] = 10;
        overlay[i + 2U] = 20;
        overlay[i + 3U] = 255;
    }
    CHECK_EQ(LavUnitSubtitleAccess::Process(consumer, LAVPixFmt_RGB32, 8, videoRect, rgbPlanes, rgbStride, subRect, pos,
                                            size, overlay.data(), 32),
             S_OK);
    CHECK(rgb[0U] != 0);

    std::vector<std::uint8_t> fullOverlay(16U * 16U * 4U, 0);
    for (std::size_t i{ 0U }; i < fullOverlay.size(); i += 4U)
    {
        fullOverlay[i] = 200;
        fullOverlay[i + 1U] = 10;
        fullOverlay[i + 2U] = 20;
        fullOverlay[i + 3U] = 255;
    }

    LAVFrame p016{};
    p016.width = 16;
    p016.height = 16;
    p016.format = LAVPixFmt_P016;
    p016.bpp = 10;
    AllocLAVFrameBuffers(&p016);
    auto *y{ reinterpret_cast<std::uint16_t *>(p016.data[0U]) };
    auto *uv{ reinterpret_cast<std::uint16_t *>(p016.data[1U]) };
    for (int i{ 0 }; i < ((p016.stride[0U] / 2) * 16); ++i)
    {
        y[i] = static_cast<std::uint16_t>(16 << 6);
    }
    for (int i{ 0 }; i < ((p016.stride[1U] / 2) * 8); ++i)
    {
        uv[i] = static_cast<std::uint16_t>(128 << 8);
    }
    BYTE *planes[4U]{ p016.data[0U], p016.data[1U], nullptr, nullptr };
    std::ptrdiff_t stride[4U]{ p016.stride[0U], p016.stride[1U], 0, 0 };
    CHECK_EQ(LavUnitSubtitleAccess::Process(consumer, LAVPixFmt_P016, 10, videoRect, planes, stride, videoRect, pos,
                                            SIZE{ 16, 16 }, fullOverlay.data(), 64),
             S_OK);
    CHECK(y[0U] != static_cast<std::uint16_t>(16 << 6));
    FreeLAVFrameBuffers(&p016);

    LAVFrame nv12{};
    nv12.width = 16;
    nv12.height = 16;
    nv12.format = LAVPixFmt_NV12;
    nv12.bpp = 8;
    AllocLAVFrameBuffers(&nv12);
    std::memset(nv12.data[0U], 16, static_cast<std::size_t>(nv12.stride[0U] * 16));
    std::memset(nv12.data[1U], 128, static_cast<std::size_t>(nv12.stride[1U] * 8));
    BYTE *nvPlanes[4U]{ nv12.data[0U], nv12.data[1U], nullptr, nullptr };
    std::ptrdiff_t nvStride[4U]{ nv12.stride[0U], nv12.stride[1U], 0, 0 };
    POINT offset{ 2, 2 };
    CHECK_EQ(LavUnitSubtitleAccess::Process(consumer, LAVPixFmt_NV12, 8, videoRect, nvPlanes, nvStride, videoRect, offset,
                                            SIZE{ 8, 8 }, overlay.data(), 32),
             S_OK);
    CHECK_EQ(nv12.data[0U][0U], 16);
    FreeLAVFrameBuffers(&nv12);

    LAVFrame yuvOdd{};
    yuvOdd.width = 16;
    yuvOdd.height = 16;
    yuvOdd.format = LAVPixFmt_YUV420;
    yuvOdd.bpp = 8;
    AllocLAVFrameBuffers(&yuvOdd);
    std::memset(yuvOdd.data[0U], 16, static_cast<std::size_t>(yuvOdd.stride[0U] * 16));
    std::memset(yuvOdd.data[1U], 128, static_cast<std::size_t>(yuvOdd.stride[1U] * 8));
    std::memset(yuvOdd.data[2U], 128, static_cast<std::size_t>(yuvOdd.stride[2U] * 8));
    BYTE *yuvOddPlanes[4U]{ yuvOdd.data[0U], yuvOdd.data[1U], yuvOdd.data[2U], nullptr };
    std::ptrdiff_t yuvOddStride[4U]{ yuvOdd.stride[0U], yuvOdd.stride[1U], yuvOdd.stride[2U], 0 };
    POINT oddPos{ 1, 1 };
    CHECK_EQ(LavUnitSubtitleAccess::Process(consumer, LAVPixFmt_YUV420, 8, videoRect, yuvOddPlanes, yuvOddStride, videoRect,
                                            oddPos, SIZE{ 8, 8 }, overlay.data(), 32),
             S_OK);
    CHECK_EQ(yuvOdd.data[0U][0U], 16);
    CHECK(yuvOdd.data[0U][yuvOdd.stride[0U] + 1] != 16);
    FreeLAVFrameBuffers(&yuvOdd);

    LAVFrame yuvAlpha{};
    yuvAlpha.width = 16;
    yuvAlpha.height = 16;
    yuvAlpha.format = LAVPixFmt_YUV420;
    yuvAlpha.bpp = 8;
    AllocLAVFrameBuffers(&yuvAlpha);
    std::memset(yuvAlpha.data[0U], 16, static_cast<std::size_t>(yuvAlpha.stride[0U] * 16));
    std::memset(yuvAlpha.data[1U], 128, static_cast<std::size_t>(yuvAlpha.stride[1U] * 8));
    std::memset(yuvAlpha.data[2U], 128, static_cast<std::size_t>(yuvAlpha.stride[2U] * 8));
    BYTE *alphaPlanes[4U]{ yuvAlpha.data[0U], yuvAlpha.data[1U], yuvAlpha.data[2U], nullptr };
    std::ptrdiff_t alphaStride[4U]{ yuvAlpha.stride[0U], yuvAlpha.stride[1U], yuvAlpha.stride[2U], 0 };
    std::vector<std::uint8_t> clearOverlay(16U * 16U * 4U, 0);
    RECT alphaRect{ 0, 0, 16, 16 };
    POINT alphaPos{ 0, 0 };
    SIZE alphaSize{ 16, 16 };
    CHECK_EQ(LavUnitSubtitleAccess::Process(consumer, LAVPixFmt_YUV420, 8, alphaRect, alphaPlanes, alphaStride, alphaRect,
                                            alphaPos, alphaSize, clearOverlay.data(), 64),
             S_OK);
    CHECK_EQ(yuvAlpha.data[0U][0U], 16);
    FreeLAVFrameBuffers(&yuvAlpha);
}

LAV_TEST(blend, leftover_argb_odd_yuy2_and_rgb_bottom)
{
    CLAVSubtitleConsumer consumer(nullptr);
    std::vector<std::uint8_t> overlay(16U * 16U * 4U, 0);
    for (std::size_t i{ 0U }; i < overlay.size(); i += 4U)
    {
        overlay[i] = 200;
        overlay[i + 1U] = 10;
        overlay[i + 2U] = 20;
        overlay[i + 3U] = 255;
    }

    std::vector<BYTE> argb(8U * 8U * 4U, 40);
    BYTE *argbPlanes[4U]{ argb.data(), nullptr, nullptr, nullptr };
    std::ptrdiff_t argbStride[4U]{ 32, 0, 0, 0 };
    RECT argbRect{ 0, 0, 8, 8 };
    POINT origin{ 0, 0 };
    CHECK_EQ(LavUnitSubtitleAccess::Process(consumer, LAVPixFmt_ARGB32, 8, argbRect, argbPlanes, argbStride, argbRect,
                                            origin, SIZE{ 8, 8 }, overlay.data(), 64),
             S_OK);
    CHECK_EQ(argb[0U], 40);
    CHECK_EQ(argb[1U], 40);
    CHECK_EQ(argb[2U], 40);
    CHECK_EQ(argb[3U], 40);

    const int oddWidth{ 15 };
    std::vector<BYTE> yuy2(static_cast<std::size_t>(oddWidth) * 16U * 2U, 0);
    for (std::size_t i{ 0U }; (i + 3U) < yuy2.size(); i += 4U)
    {
        yuy2[i] = 16;
        yuy2[i + 1U] = 128;
        yuy2[i + 2U] = 16;
        yuy2[i + 3U] = 128;
    }
    yuy2[yuy2.size() - 2U] = 16;
    yuy2[yuy2.size() - 1U] = 128;
    BYTE *yuy2Planes[4U]{ yuy2.data(), nullptr, nullptr, nullptr };
    std::ptrdiff_t yuy2Stride[4U]{ oddWidth * 2, 0, 0, 0 };
    RECT yuyRect{ 0, 0, oddWidth, 16 };
    CHECK_EQ(LavUnitSubtitleAccess::Process(consumer, LAVPixFmt_YUY2, 8, yuyRect, yuy2Planes, yuy2Stride, yuyRect, origin,
                                            SIZE{ oddWidth, 16 }, overlay.data(), 64),
             S_OK);
    CHECK(yuy2[0U] != 16);
    CHECK_EQ(yuy2[yuy2.size() - 2U], 16);
    CHECK_EQ(yuy2[yuy2.size() - 1U], 128);

    std::vector<BYTE> rgb(16U * 16U * 4U, 0);
    BYTE *rgbPlanes[4U]{ rgb.data(), nullptr, nullptr, nullptr };
    std::ptrdiff_t rgbStride[4U]{ 64, 0, 0, 0 };
    RECT videoRect{ 0, 0, 16, 16 };
    RECT tallSub{ 0, 0, 16, 24 };
    std::vector<std::uint8_t> tallOverlay(16U * 8U * 4U, 0);
    for (std::size_t i{ 0U }; i < tallOverlay.size(); i += 4U)
    {
        tallOverlay[i] = 200;
        tallOverlay[i + 1U] = 10;
        tallOverlay[i + 2U] = 20;
        tallOverlay[i + 3U] = 255;
    }
    CHECK_EQ(LavUnitSubtitleAccess::Process(consumer, LAVPixFmt_RGB32, 8, videoRect, rgbPlanes, rgbStride, tallSub, origin,
                                            SIZE{ 16, 8 }, tallOverlay.data(), 64),
             S_OK);
    CHECK(rgb[0U] != 0);

    LAVFrame nv12Partial{};
    nv12Partial.width = 16;
    nv12Partial.height = 16;
    nv12Partial.format = LAVPixFmt_NV12;
    nv12Partial.bpp = 8;
    AllocLAVFrameBuffers(&nv12Partial);
    std::memset(nv12Partial.data[0U], 16, static_cast<std::size_t>(nv12Partial.stride[0U] * 16));
    std::memset(nv12Partial.data[1U], 128, static_cast<std::size_t>(nv12Partial.stride[1U] * 8));
    BYTE *nvPartialPlanes[4U]{ nv12Partial.data[0U], nv12Partial.data[1U], nullptr, nullptr };
    std::ptrdiff_t nvPartialStride[4U]{ nv12Partial.stride[0U], nv12Partial.stride[1U], 0, 0 };
    std::vector<std::uint8_t> partialOverlay(16U * 16U * 4U, 0);
    for (std::size_t i{ 0U }; i < partialOverlay.size(); i += 4U)
    {
        partialOverlay[i] = 200;
        partialOverlay[i + 1U] = 10;
        partialOverlay[i + 2U] = 20;
        partialOverlay[i + 3U] = 128;
    }
    RECT nvRect{ 0, 0, 16, 16 };
    CHECK_EQ(LavUnitSubtitleAccess::Process(consumer, LAVPixFmt_NV12, 8, nvRect, nvPartialPlanes, nvPartialStride, nvRect,
                                            POINT{ 0, 0 }, SIZE{ 16, 16 }, partialOverlay.data(), 64),
             S_OK);
    CHECK((nv12Partial.data[1U][0U] != 128) || (nv12Partial.data[1U][1U] != 128));
    FreeLAVFrameBuffers(&nv12Partial);

    LAVFrame yuv422Partial{};
    yuv422Partial.width = 16;
    yuv422Partial.height = 16;
    yuv422Partial.format = LAVPixFmt_YUV422;
    yuv422Partial.bpp = 8;
    AllocLAVFrameBuffers(&yuv422Partial);
    std::memset(yuv422Partial.data[0U], 16, static_cast<std::size_t>(yuv422Partial.stride[0U] * 16));
    std::memset(yuv422Partial.data[1U], 128, static_cast<std::size_t>(yuv422Partial.stride[1U] * 16));
    std::memset(yuv422Partial.data[2U], 128, static_cast<std::size_t>(yuv422Partial.stride[2U] * 16));
    BYTE *yuv422PartialPlanes[4U]{ yuv422Partial.data[0U], yuv422Partial.data[1U], yuv422Partial.data[2U], nullptr };
    std::ptrdiff_t yuv422PartialStride[4U]{ yuv422Partial.stride[0U], yuv422Partial.stride[1U], yuv422Partial.stride[2U],
                                           0 };
    CHECK_EQ(LavUnitSubtitleAccess::Process(consumer, LAVPixFmt_YUV422, 8, nvRect, yuv422PartialPlanes,
                                            yuv422PartialStride, nvRect, POINT{ 0, 0 }, SIZE{ 16, 16 },
                                            partialOverlay.data(), 64),
             S_OK);
    CHECK((yuv422Partial.data[1U][0U] != 128) && (yuv422Partial.data[1U][0U] != 10));
    CHECK(yuv422Partial.data[1U][static_cast<std::size_t>(yuv422Partial.stride[1U] * 15)] != 128);
    FreeLAVFrameBuffers(&yuv422Partial);

    LAVFrame yuv444Partial{};
    yuv444Partial.width = 16;
    yuv444Partial.height = 16;
    yuv444Partial.format = LAVPixFmt_YUV444;
    yuv444Partial.bpp = 8;
    AllocLAVFrameBuffers(&yuv444Partial);
    std::memset(yuv444Partial.data[0U], 16, static_cast<std::size_t>(yuv444Partial.stride[0U] * 16));
    std::memset(yuv444Partial.data[1U], 128, static_cast<std::size_t>(yuv444Partial.stride[1U] * 16));
    std::memset(yuv444Partial.data[2U], 128, static_cast<std::size_t>(yuv444Partial.stride[2U] * 16));
    BYTE *yuv444PartialPlanes[4U]{ yuv444Partial.data[0U], yuv444Partial.data[1U], yuv444Partial.data[2U], nullptr };
    std::ptrdiff_t yuv444PartialStride[4U]{ yuv444Partial.stride[0U], yuv444Partial.stride[1U], yuv444Partial.stride[2U],
                                           0 };
    CHECK_EQ(LavUnitSubtitleAccess::Process(consumer, LAVPixFmt_YUV444, 8, nvRect, yuv444PartialPlanes,
                                            yuv444PartialStride, nvRect, POINT{ 0, 0 }, SIZE{ 16, 16 },
                                            partialOverlay.data(), 64),
             S_OK);
    CHECK((yuv444Partial.data[1U][0U] != 128) && (yuv444Partial.data[1U][0U] != 10));
    CHECK(yuv444Partial.data[1U][static_cast<std::size_t>(yuv444Partial.stride[1U] * 15)] != 128);
    FreeLAVFrameBuffers(&yuv444Partial);
}

LAV_TEST(blend, remaining_gap_high_bit_partial)
{
    CLAVSubtitleConsumer consumer(nullptr);

    std::vector<std::uint8_t> overlay(16U * 16U * 4U, 0);
    for (std::size_t i{ 0U }; i < overlay.size(); i += 4U)
    {
        overlay[i] = 235;
        overlay[i + 1U] = 235;
        overlay[i + 2U] = 235;
        overlay[i + 3U] = 128;
    }
    RECT rect{ 0, 0, 16, 16 };

    LAVFrame yuv420{};
    yuv420.width = 16;
    yuv420.height = 16;
    yuv420.format = LAVPixFmt_YUV420bX;
    yuv420.bpp = 10;
    AllocLAVFrameBuffers(&yuv420);
    auto *y420{ reinterpret_cast<std::uint16_t *>(yuv420.data[0U]) };
    auto *u420{ reinterpret_cast<std::uint16_t *>(yuv420.data[1U]) };
    auto *v420{ reinterpret_cast<std::uint16_t *>(yuv420.data[2U]) };
    for (int i{ 0 }; i < ((yuv420.stride[0U] / 2) * 16); ++i)
    {
        y420[i] = static_cast<std::uint16_t>(16 << 2);
    }
    for (int i{ 0 }; i < ((yuv420.stride[1U] / 2) * 8); ++i)
    {
        u420[i] = static_cast<std::uint16_t>(128 << 2);
        v420[i] = static_cast<std::uint16_t>(128 << 2);
    }
    BYTE *p420[4U]{ yuv420.data[0U], yuv420.data[1U], yuv420.data[2U], nullptr };
    std::ptrdiff_t s420[4U]{ yuv420.stride[0U], yuv420.stride[1U], yuv420.stride[2U], 0 };
    CHECK_EQ(LavUnitSubtitleAccess::Process(consumer, LAVPixFmt_YUV420bX, 10, rect, p420, s420, rect, POINT{ 0, 0 },
                                            SIZE{ 16, 16 }, overlay.data(), 64),
             S_OK);
    CHECK(y420[0U] > static_cast<std::uint16_t>(16 << 2));
    CHECK(y420[0U] < static_cast<std::uint16_t>(235 << 2));
    FreeLAVFrameBuffers(&yuv420);

    LAVFrame yuv422{};
    yuv422.width = 16;
    yuv422.height = 16;
    yuv422.format = LAVPixFmt_YUV422bX;
    yuv422.bpp = 10;
    AllocLAVFrameBuffers(&yuv422);
    auto *y422{ reinterpret_cast<std::uint16_t *>(yuv422.data[0U]) };
    auto *u422{ reinterpret_cast<std::uint16_t *>(yuv422.data[1U]) };
    auto *v422{ reinterpret_cast<std::uint16_t *>(yuv422.data[2U]) };
    for (int i{ 0 }; i < ((yuv422.stride[0U] / 2) * 16); ++i)
    {
        y422[i] = static_cast<std::uint16_t>(16 << 2);
    }
    for (int i{ 0 }; i < ((yuv422.stride[1U] / 2) * 16); ++i)
    {
        u422[i] = static_cast<std::uint16_t>(128 << 2);
        v422[i] = static_cast<std::uint16_t>(128 << 2);
    }
    BYTE *p422[4U]{ yuv422.data[0U], yuv422.data[1U], yuv422.data[2U], nullptr };
    std::ptrdiff_t s422[4U]{ yuv422.stride[0U], yuv422.stride[1U], yuv422.stride[2U], 0 };
    CHECK_EQ(LavUnitSubtitleAccess::Process(consumer, LAVPixFmt_YUV422bX, 10, rect, p422, s422, rect, POINT{ 0, 0 },
                                            SIZE{ 16, 16 }, overlay.data(), 64),
             S_OK);
    CHECK(y422[0U] > static_cast<std::uint16_t>(16 << 2));
    CHECK(y422[0U] < static_cast<std::uint16_t>(235 << 2));
    FreeLAVFrameBuffers(&yuv422);

    LAVFrame yuv444{};
    yuv444.width = 16;
    yuv444.height = 16;
    yuv444.format = LAVPixFmt_YUV444bX;
    yuv444.bpp = 10;
    AllocLAVFrameBuffers(&yuv444);
    auto *y444{ reinterpret_cast<std::uint16_t *>(yuv444.data[0U]) };
    auto *u444{ reinterpret_cast<std::uint16_t *>(yuv444.data[1U]) };
    auto *v444{ reinterpret_cast<std::uint16_t *>(yuv444.data[2U]) };
    for (int i{ 0 }; i < ((yuv444.stride[0U] / 2) * 16); ++i)
    {
        y444[i] = static_cast<std::uint16_t>(16 << 2);
    }
    for (int i{ 0 }; i < ((yuv444.stride[1U] / 2) * 16); ++i)
    {
        u444[i] = static_cast<std::uint16_t>(128 << 2);
        v444[i] = static_cast<std::uint16_t>(128 << 2);
    }
    BYTE *p444[4U]{ yuv444.data[0U], yuv444.data[1U], yuv444.data[2U], nullptr };
    std::ptrdiff_t s444[4U]{ yuv444.stride[0U], yuv444.stride[1U], yuv444.stride[2U], 0 };
    CHECK_EQ(LavUnitSubtitleAccess::Process(consumer, LAVPixFmt_YUV444bX, 10, rect, p444, s444, rect, POINT{ 0, 0 },
                                            SIZE{ 16, 16 }, overlay.data(), 64),
             S_OK);
    CHECK(y444[0U] > static_cast<std::uint16_t>(16 << 2));
    CHECK(y444[0U] < static_cast<std::uint16_t>(235 << 2));
    FreeLAVFrameBuffers(&yuv444);
}
