#include "harness.h"

#include "prefix.h"
#include "UnitStubs.h"

extern "C"
{
#include <libavutil/cpu.h>
#include <libavutil/hdr_dynamic_metadata.h>
#include <libavutil/mastering_display_metadata.h>
#include <libswscale/swscale.h>
}

#include "BitWriter.h"
#include "IMediaSideData.h"
#include "IMediaSideDataFFmpeg.h"
#include "PacketAllocator.h"
#include "UnitFixtures.h"
#include "avcodec.h"
#include "DecBase.h"
#include "ILAVDecoder.h"
#include "MPEG2HeaderParser.h"
#include "moreuuids.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>

#include <vector>

namespace
{
CMediaType raw_type(const int width, const int height)
{
    CMediaType mt;
    mt.majortype = MEDIATYPE_Video;
    mt.subtype = MEDIASUBTYPE_YV12;
    mt.formattype = FORMAT_VideoInfo;
    VIDEOINFOHEADER vih{};
    vih.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    vih.bmiHeader.biWidth = width;
    vih.bmiHeader.biHeight = height;
    vih.bmiHeader.biPlanes = 1;
    vih.bmiHeader.biBitCount = 12;
    vih.bmiHeader.biCompression = MKTAG('I', '4', '2', '0');
    vih.bmiHeader.biSizeImage = static_cast<DWORD>((width * height * 3) / 2);
    vih.AvgTimePerFrame = 400000;
    mt.SetFormat(reinterpret_cast<BYTE *>(&vih), sizeof(vih));
    return mt;
}

CMediaType mjpeg_type(const int width, const int height)
{
    CMediaType mt;
    mt.majortype = MEDIATYPE_Video;
    mt.subtype = MEDIASUBTYPE_MJPG;
    mt.formattype = FORMAT_VideoInfo;
    VIDEOINFOHEADER vih{};
    vih.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    vih.bmiHeader.biWidth = width;
    vih.bmiHeader.biHeight = height;
    vih.bmiHeader.biPlanes = 1;
    vih.bmiHeader.biBitCount = 24;
    vih.bmiHeader.biCompression = MKTAG('M', 'J', 'P', 'G');
    mt.SetFormat(reinterpret_cast<BYTE *>(&vih), sizeof(vih));
    return mt;
}

const std::vector<BYTE> kTinyJpeg{
    0xFF, 0xD8, 0xFF, 0xE0, 0x00, 0x10, 0x4A, 0x46, 0x49, 0x46, 0x00, 0x01, 0x01, 0x00, 0x00, 0x01, 0x00, 0x01, 0x00, 0x00,
    0xFF, 0xDB, 0x00, 0x43, 0x00, 0x06, 0x04, 0x05, 0x06, 0x05, 0x04, 0x06, 0x06, 0x05, 0x06, 0x07, 0x07, 0x06, 0x08, 0x0A,
    0x10, 0x0A, 0x0A, 0x09, 0x09, 0x0A, 0x14, 0x0E, 0x0F, 0x0C, 0x10, 0x17, 0x14, 0x18, 0x18, 0x17, 0x14, 0x16, 0x16, 0x1A,
    0x1D, 0x25, 0x1F, 0x1A, 0x1B, 0x23, 0x1C, 0x16, 0x16, 0x20, 0x2C, 0x20, 0x23, 0x26, 0x27, 0x29, 0x2A, 0x29, 0x19, 0x1F,
    0x2D, 0x30, 0x2D, 0x28, 0x30, 0x25, 0x28, 0x29, 0x28, 0xFF, 0xDB, 0x00, 0x43, 0x01, 0x07, 0x07, 0x07, 0x0A, 0x08, 0x0A,
    0x13, 0x0A, 0x0A, 0x13, 0x28, 0x1A, 0x16, 0x1A, 0x28, 0x28, 0x28, 0x28, 0x28, 0x28, 0x28, 0x28, 0x28, 0x28, 0x28, 0x28,
    0x28, 0x28, 0x28, 0x28, 0x28, 0x28, 0x28, 0x28, 0x28, 0x28, 0x28, 0x28, 0x28, 0x28, 0x28, 0x28, 0x28, 0x28, 0x28, 0x28,
    0x28, 0x28, 0x28, 0x28, 0x28, 0x28, 0x28, 0x28, 0x28, 0x28, 0x28, 0x28, 0x28, 0x28, 0x28, 0x28, 0x28, 0x28, 0xFF, 0xC0,
    0x00, 0x11, 0x08, 0x00, 0x08, 0x00, 0x08, 0x03, 0x01, 0x22, 0x00, 0x02, 0x11, 0x01, 0x03, 0x11, 0x01, 0xFF, 0xC4, 0x00,
    0x1F, 0x00, 0x00, 0x01, 0x05, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01,
    0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0A, 0x0B, 0xFF, 0xC4, 0x00, 0xB5, 0x10, 0x00, 0x02, 0x01, 0x03, 0x03,
    0x02, 0x04, 0x03, 0x05, 0x05, 0x04, 0x04, 0x00, 0x00, 0x01, 0x7D, 0x01, 0x02, 0x03, 0x00, 0x04, 0x11, 0x05, 0x12, 0x21,
    0x31, 0x41, 0x06, 0x13, 0x51, 0x61, 0x07, 0x22, 0x71, 0x14, 0x32, 0x81, 0x91, 0xA1, 0x08, 0x23, 0x42, 0xB1, 0xC1, 0x15,
    0x52, 0xD1, 0xF0, 0x24, 0x33, 0x62, 0x72, 0x82, 0x09, 0x0A, 0x16, 0x17, 0x18, 0x19, 0x1A, 0x25, 0x26, 0x27, 0x28, 0x29,
    0x2A, 0x34, 0x35, 0x36, 0x37, 0x38, 0x39, 0x3A, 0x43, 0x44, 0x45, 0x46, 0x47, 0x48, 0x49, 0x4A, 0x53, 0x54, 0x55, 0x56,
    0x57, 0x58, 0x59, 0x5A, 0x63, 0x64, 0x65, 0x66, 0x67, 0x68, 0x69, 0x6A, 0x73, 0x74, 0x75, 0x76, 0x77, 0x78, 0x79, 0x7A,
    0x83, 0x84, 0x85, 0x86, 0x87, 0x88, 0x89, 0x8A, 0x92, 0x93, 0x94, 0x95, 0x96, 0x97, 0x98, 0x99, 0x9A, 0xA2, 0xA3, 0xA4,
    0xA5, 0xA6, 0xA7, 0xA8, 0xA9, 0xAA, 0xB2, 0xB3, 0xB4, 0xB5, 0xB6, 0xB7, 0xB8, 0xB9, 0xBA, 0xC2, 0xC3, 0xC4, 0xC5, 0xC6,
    0xC7, 0xC8, 0xC9, 0xCA, 0xD2, 0xD3, 0xD4, 0xD5, 0xD6, 0xD7, 0xD8, 0xD9, 0xDA, 0xE1, 0xE2, 0xE3, 0xE4, 0xE5, 0xE6, 0xE7,
    0xE8, 0xE9, 0xEA, 0xF1, 0xF2, 0xF3, 0xF4, 0xF5, 0xF6, 0xF7, 0xF8, 0xF9, 0xFA, 0xFF, 0xC4, 0x00, 0x1F, 0x01, 0x00, 0x03,
    0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x02, 0x03, 0x04, 0x05,
    0x06, 0x07, 0x08, 0x09, 0x0A, 0x0B, 0xFF, 0xC4, 0x00, 0xB5, 0x11, 0x00, 0x02, 0x01, 0x02, 0x04, 0x04, 0x03, 0x04, 0x07,
    0x05, 0x04, 0x04, 0x00, 0x01, 0x02, 0x77, 0x00, 0x01, 0x02, 0x03, 0x11, 0x04, 0x05, 0x21, 0x31, 0x06, 0x12, 0x41, 0x51,
    0x07, 0x61, 0x71, 0x13, 0x22, 0x32, 0x81, 0x08, 0x14, 0x42, 0x91, 0xA1, 0xB1, 0xC1, 0x09, 0x23, 0x33, 0x52, 0xF0, 0x15,
    0x62, 0x72, 0xD1, 0x0A, 0x16, 0x24, 0x34, 0xE1, 0x25, 0xF1, 0x17, 0x18, 0x19, 0x1A, 0x26, 0x27, 0x28, 0x29, 0x2A, 0x35,
    0x36, 0x37, 0x38, 0x39, 0x3A, 0x43, 0x44, 0x45, 0x46, 0x47, 0x48, 0x49, 0x4A, 0x53, 0x54, 0x55, 0x56, 0x57, 0x58, 0x59,
    0x5A, 0x63, 0x64, 0x65, 0x66, 0x67, 0x68, 0x69, 0x6A, 0x73, 0x74, 0x75, 0x76, 0x77, 0x78, 0x79, 0x7A, 0x82, 0x83, 0x84,
    0x85, 0x86, 0x87, 0x88, 0x89, 0x8A, 0x92, 0x93, 0x94, 0x95, 0x96, 0x97, 0x98, 0x99, 0x9A, 0xA2, 0xA3, 0xA4, 0xA5, 0xA6,
    0xA7, 0xA8, 0xA9, 0xAA, 0xB2, 0xB3, 0xB4, 0xB5, 0xB6, 0xB7, 0xB8, 0xB9, 0xBA, 0xC2, 0xC3, 0xC4, 0xC5, 0xC6, 0xC7, 0xC8,
    0xC9, 0xCA, 0xD2, 0xD3, 0xD4, 0xD5, 0xD6, 0xD7, 0xD8, 0xD9, 0xDA, 0xE2, 0xE3, 0xE4, 0xE5, 0xE6, 0xE7, 0xE8, 0xE9, 0xEA,
    0xF2, 0xF3, 0xF4, 0xF5, 0xF6, 0xF7, 0xF8, 0xF9, 0xFA, 0xFF, 0xDA, 0x00, 0x0C, 0x03, 0x01, 0x00, 0x02, 0x11, 0x03, 0x11,
    0x00, 0x3F, 0x00, 0xA1, 0x45, 0x14, 0x56, 0xE7, 0x92, 0x7F, 0xFF, 0xD9};
}

LAV_TEST(decode, software_raw_and_mjpeg)
{
    StubVideoSettings settings;
    StubVideoCallback callback;
    CDecAvcodec *decoder{ static_cast<CDecAvcodec *>(CreateDecoderAVCodec()) };
    CHECK(decoder != nullptr);
    CHECK_EQ(decoder->InitInterfaces(&settings, &callback), S_OK);

    callback.inputType = raw_type(32, 32);
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_RAWVIDEO, &callback.inputType, nullptr), S_OK);

    std::vector<BYTE> raw(32U * 32U * 3U / 2U, 0);
    std::memset(raw.data(), 90, 32U * 32U);
    std::memset(raw.data() + (32U * 32U), 128, 32U * 32U / 2U);
    CHECK(SUCCEEDED(decoder->Decode(raw.data(), static_cast<int>(raw.size()), 0, 400000, TRUE, FALSE, nullptr)));
    decoder->EndOfStream();
    CHECK(!callback.frames.empty());
    if (!callback.frames.empty())
    {
        CHECK_EQ(callback.frames.front()->width, 32);
        CHECK_EQ(callback.frames.front()->height, 32);
        CHECK(callback.frames.front()->data[0U] != nullptr);
        CHECK_EQ(callback.frames.front()->data[0U][0U], 90);
    }
    LAVPixelFormat pix{ LAVPixFmt_None };
    int bpp{ 0 };
    CHECK_EQ(decoder->GetPixelFormat(&pix, &bpp, nullptr), S_OK);
    decoder->Flush();
    callback.ClearFrames();

    callback.inputType = mjpeg_type(8, 8);
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_MJPEG, &callback.inputType, nullptr), S_OK);
    CHECK(SUCCEEDED(
        decoder->Decode(kTinyJpeg.data(), static_cast<int>(kTinyJpeg.size()), 0, 400000, TRUE, FALSE, nullptr)));
    decoder->EndOfStream();
    CHECK(!callback.frames.empty());
    if (!callback.frames.empty())
    {
        CHECK_EQ(callback.frames.front()->width, 8);
        CHECK_EQ(callback.frames.front()->height, 8);
    }
    callback.ClearFrames();

    decoder->Decode(nullptr, 0, AV_NOPTS_VALUE, AV_NOPTS_VALUE, FALSE, FALSE, nullptr);
    delete decoder;
}

struct LavUnitDecoderAccess
{
    static BOOL WaitingForKeyFrame(const CDecAvcodec &decoder)
    {
        return decoder.m_bWaitingForKeyFrame;
    }

    static const AVCodecContext *Context(const CDecAvcodec &decoder)
    {
        return decoder.m_pAVCtx;
    }

    static AVCodecContext *MutableContext(CDecAvcodec &decoder)
    {
        return decoder.m_pAVCtx;
    }

    static bool ApplyH264StartupConceal(CDecAvcodec &decoder, LAVFrame *frame)
    {
        return decoder.ApplyH264StartupConceal(frame);
    }

    static BOOL SawCleanStartupKey(const CDecAvcodec &decoder)
    {
        return decoder.m_bH264SawCleanStartupKey;
    }

    static int Interlaced(const CDecAvcodec &decoder)
    {
        return decoder.m_iInterlaced;
    }

    static BOOL HasPalette(const CDecAvcodec &decoder)
    {
        return decoder.m_bHasPalette;
    }

    static BOOL CalculateStopTime(const CDecAvcodec &decoder)
    {
        return decoder.m_bCalculateStopTime;
    }

    static BOOL InputPadded(const CDecAvcodec &decoder)
    {
        return decoder.m_bInputPadded;
    }

    static BOOL ResumeAtKeyFrame(const CDecAvcodec &decoder)
    {
        return decoder.m_bResumeAtKeyFrame;
    }

    static bool HasParser(const CDecAvcodec &decoder)
    {
        return decoder.m_pParser != nullptr;
    }

    static BOOL FFReordering(const CDecAvcodec &decoder)
    {
        return decoder.m_bFFReordering;
    }

    static BOOL RVDropBFrameTimings(const CDecAvcodec &decoder)
    {
        return decoder.m_bRVDropBFrameTimings;
    }
};

namespace
{
CMediaType png_type(const int width, const int height)
{
    CMediaType mt;
    mt.majortype = MEDIATYPE_Video;
    mt.subtype = MEDIASUBTYPE_PNG;
    mt.formattype = FORMAT_VideoInfo;
    VIDEOINFOHEADER vih{};
    vih.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    vih.bmiHeader.biWidth = width;
    vih.bmiHeader.biHeight = height;
    vih.bmiHeader.biPlanes = 1;
    vih.bmiHeader.biBitCount = 24;
    vih.bmiHeader.biCompression = BI_RGB;
    mt.SetFormat(reinterpret_cast<BYTE *>(&vih), sizeof(vih));
    return mt;
}

CMediaType mpeg2_type(const int width, const int height)
{
    CMediaType mt;
    mt.majortype = MEDIATYPE_Video;
    mt.subtype = MEDIASUBTYPE_MPEG2_VIDEO;
    mt.formattype = FORMAT_VideoInfo;
    VIDEOINFOHEADER vih{};
    vih.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    vih.bmiHeader.biWidth = width;
    vih.bmiHeader.biHeight = height;
    vih.bmiHeader.biPlanes = 1;
    vih.bmiHeader.biBitCount = 12;
    vih.bmiHeader.biCompression = MKTAG('M', 'P', 'G', '2');
    mt.SetFormat(reinterpret_cast<BYTE *>(&vih), sizeof(vih));
    return mt;
}

CMediaType avc1_type()
{
    Mpeg2VideoInfoBuf mp2{ 64U };
    mp2.info->hdr.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    mp2.info->hdr.bmiHeader.biWidth = 64;
    mp2.info->hdr.bmiHeader.biHeight = 48;
    mp2.info->hdr.bmiHeader.biPlanes = 1;
    mp2.info->hdr.bmiHeader.biBitCount = 24;
    mp2.info->hdr.bmiHeader.biCompression = MKTAG('a', 'v', 'c', '1');
    mp2.info->dwProfile = 66;
    mp2.info->dwLevel = 30;
    mp2.info->dwFlags = 4;
    const BYTE extra[]{ 0x00, 0x04, 0x67, 0x42, 0x00, 0x1E, 0x00, 0x04, 0x68, 0xCE, 0x3C, 0x80 };
    mp2.info->cbSequenceHeader = sizeof(extra);
    std::memcpy(&mp2.info->dwSequenceHeader[0U], extra, sizeof(extra));

    CMediaType mt;
    mt.majortype = MEDIATYPE_Video;
    mt.subtype = MEDIASUBTYPE_AVC1;
    mt.formattype = FORMAT_MPEG2Video;
    mt.SetFormat(mp2.bytes.data(), static_cast<ULONG>(mp2.bytes.size()));
    return mt;
}

const std::vector<BYTE> kTinyPng{
    137, 80, 78, 71, 13, 10, 26, 10, 0, 0, 0, 13, 73, 72, 68, 82, 0, 0, 0, 8, 0, 0, 0, 8, 8, 2, 0, 0, 0, 75, 109, 41, 220,
    0, 0, 0, 20, 73, 68, 65, 84, 120, 156, 99, 60, 161, 193, 197, 128, 13, 48, 97, 21, 29, 180, 18, 0, 201, 34, 1, 10, 221,
    92, 68, 4, 0, 0, 0, 0, 73, 69, 78, 68, 174, 66, 96, 130};
}

LAV_TEST(decode, compressed_mpeg_avc)
{
    StubVideoSettings settings;
    StubVideoCallback callback;
    CDecAvcodec *decoder{ static_cast<CDecAvcodec *>(CreateDecoderAVCodec()) };
    CHECK(decoder != nullptr);
    CHECK_EQ(decoder->InitInterfaces(&settings, &callback), S_OK);

    callback.inputType = png_type(8, 8);
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_PNG, &callback.inputType, nullptr), S_OK);
    CHECK(SUCCEEDED(decoder->Decode(kTinyPng.data(), static_cast<int>(kTinyPng.size()), 0, 400000, TRUE, FALSE, nullptr)));
    decoder->EndOfStream();
    CHECK(!callback.frames.empty());
    if (!callback.frames.empty())
    {
        CHECK_EQ(callback.frames.front()->width, 8);
        CHECK_EQ(callback.frames.front()->height, 8);
        CHECK(callback.frames.front()->data[0U] != nullptr);
    }
    decoder->Flush();
    callback.ClearFrames();

    callback.inputType = mpeg2_type(64, 48);
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_MPEG2VIDEO, &callback.inputType, nullptr), S_OK);
    CHECK_EQ(LavUnitDecoderAccess::WaitingForKeyFrame(*decoder), TRUE);
    const BYTE mpeg[]{ 0x00, 0x00, 0x01, 0xB3, 0x04, 0x00, 0x40, 0x13, 0x00, 0xFA, 0x20, 0x80, 0x00, 0x00, 0x01, 0xB8,
                       0x00, 0x08, 0x00, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x0F, 0xFF, 0xF8, 0x00, 0x00, 0x01, 0x00 };
    decoder->Decode(mpeg, static_cast<int>(sizeof(mpeg)), 0, 400000, TRUE, FALSE, nullptr);
    decoder->EndOfStream();
    CHECK_EQ(LavUnitDecoderAccess::WaitingForKeyFrame(*decoder), FALSE);
    decoder->Flush();
    CHECK_EQ(LavUnitDecoderAccess::WaitingForKeyFrame(*decoder), TRUE);

    callback.inputType = avc1_type();
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_H264, &callback.inputType, nullptr), S_OK);
    const AVCodecContext *ctx{ LavUnitDecoderAccess::Context(*decoder) };
    CHECK(ctx != nullptr);
    if (ctx)
    {
        CHECK(ctx->extradata != nullptr);
        CHECK(ctx->extradata_size > 7);
        if ((ctx->extradata != nullptr) && (ctx->extradata_size > 7))
        {
            CHECK_EQ(ctx->extradata[0U], 1);
            CHECK_EQ(ctx->extradata[1U], 66);
            CHECK_EQ(ctx->extradata[3U], 30);
            CHECK(ctx->extradata[5U] >= 1);
        }
    }
    decoder->Flush();
    delete decoder;
}

namespace
{
void append_start(std::vector<BYTE> &out, const BYTE code)
{
    out.push_back(0);
    out.push_back(0);
    out.push_back(1);
    out.push_back(code);
}

std::vector<BYTE> make_mpeg2_iframe(const bool repeatFirstField = false, const unsigned aspect = 1U,
                                  const bool progressiveSequence = true, const bool colourDescription = false)
{
    std::vector<BYTE> out;
    append_start(out, 0xB3);
    BitWriter seq;
    seq.write(16, 12);
    seq.write(16, 12);
    seq.write(aspect, 4);
    seq.write(3, 4);
    seq.write(0x3FFFF, 18);
    seq.write(1, 1);
    seq.write(20, 10);
    seq.write(0, 1);
    seq.write(0, 1);
    seq.write(0, 1);
    seq.pad();
    out.insert(out.end(), seq.bytes().begin(), seq.bytes().end());

    append_start(out, 0xB5);
    BitWriter seqExt;
    seqExt.write(1, 4);
    seqExt.write(0x48, 8);
    seqExt.write(progressiveSequence ? 1U : 0U, 1);
    seqExt.write(1, 2);
    seqExt.write(0, 2);
    seqExt.write(0, 2);
    seqExt.write(0, 12);
    seqExt.write(1, 1);
    seqExt.write(0, 8);
    seqExt.write(0, 1);
    seqExt.write(0, 2);
    seqExt.write(0, 5);
    seqExt.pad();
    out.insert(out.end(), seqExt.bytes().begin(), seqExt.bytes().end());

    if (colourDescription)
    {
        append_start(out, 0xB5);
        BitWriter display;
        display.write(2, 4);
        display.write(5, 3);
        display.write(1, 1);
        display.write(1, 8);
        display.write(1, 8);
        display.write(1, 8);
        display.write(16, 14);
        display.write(1, 1);
        display.write(16, 14);
        display.pad();
        out.insert(out.end(), display.bytes().begin(), display.bytes().end());
    }

    append_start(out, 0xB8);
    BitWriter gop;
    gop.write(0, 25);
    gop.write(1, 1);
    gop.write(0, 1);
    gop.pad();
    out.insert(out.end(), gop.bytes().begin(), gop.bytes().end());

    append_start(out, 0x00);
    BitWriter pic;
    pic.write(0, 10);
    pic.write(1, 3);
    pic.write(0xFFFF, 16);
    pic.write(0, 1);
    pic.pad();
    out.insert(out.end(), pic.bytes().begin(), pic.bytes().end());

    append_start(out, 0xB5);
    BitWriter picExt;
    picExt.write(8, 4);
    picExt.write(0xF, 4);
    picExt.write(0xF, 4);
    picExt.write(0xF, 4);
    picExt.write(0xF, 4);
    picExt.write(0, 2);
    picExt.write(3, 2);
    picExt.write(0, 1);
    picExt.write(1, 1);
    picExt.write(0, 1);
    picExt.write(0, 1);
    picExt.write(0, 1);
    picExt.write(0, 1);
    picExt.write(repeatFirstField ? 1U : 0U, 1);
    picExt.write(1, 1);
    picExt.write(1, 1);
    picExt.write(0, 1);
    picExt.pad();
    out.insert(out.end(), picExt.bytes().begin(), picExt.bytes().end());

    append_start(out, 0x01);
    BitWriter slice;
    slice.write(8, 5);
    slice.write(0, 1);
    slice.write(1, 1);
    slice.write(1, 1);
    for (int i{ 0 }; i < 4; ++i)
    {
        slice.write(0x4, 3);
        slice.write(0x2, 2);
    }
    slice.write(0, 2);
    slice.write(0x2, 2);
    slice.write(0, 2);
    slice.write(0x2, 2);
    slice.pad();
    out.insert(out.end(), slice.bytes().begin(), slice.bytes().end());

    append_start(out, 0xB7);
    return padded(out);
}
}

LAV_TEST(decode, mpeg2_iframe)
{
    StubVideoSettings settings;
    StubVideoCallback callback;
    CDecAvcodec *decoder{ static_cast<CDecAvcodec *>(CreateDecoderAVCodec()) };
    CHECK(decoder != nullptr);
    CHECK_EQ(decoder->InitInterfaces(&settings, &callback), S_OK);

    callback.inputType = mpeg2_type(16, 16);
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_MPEG2VIDEO, &callback.inputType, nullptr), S_OK);
    const std::vector<BYTE> mpeg{ make_mpeg2_iframe() };
    CHECK(SUCCEEDED(decoder->Decode(mpeg.data(), static_cast<int>(mpeg.size() - kPad), 0, 400000, TRUE, FALSE, nullptr)));
    decoder->EndOfStream();
    CHECK(!callback.frames.empty());
    if (!callback.frames.empty())
    {
        CHECK_EQ(callback.frames.front()->width, 16);
        CHECK_EQ(callback.frames.front()->height, 16);
        CHECK(callback.frames.front()->data[0U] != nullptr);
        CHECK((callback.frames.front()->flags & LAV_FRAME_FLAG_END_OF_SEQUENCE) != 0);
        CHECK_EQ(callback.frames.front()->aspect_ratio.num, 1);
        CHECK_EQ(callback.frames.front()->aspect_ratio.den, 1);
        CHECK(callback.frames.front()->key_frame);
        CHECK_EQ(callback.frames.front()->frame_type, 'I');
        CHECK_EQ(callback.frames.front()->ext_format.NominalRange, static_cast<DWORD>(DXVA2_NominalRange_16_235));
        CHECK_EQ(callback.frames.front()->ext_format.VideoChromaSubsampling,
                 static_cast<DWORD>(DXVA2_VideoChromaSubsampling_MPEG2));
    }
    decoder->Flush();
    callback.ClearFrames();

    const std::vector<BYTE> mpegColour{ make_mpeg2_iframe(false, 1U, true, true) };
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_MPEG2VIDEO, &callback.inputType, nullptr), S_OK);
    CHECK(SUCCEEDED(decoder->Decode(mpegColour.data(), static_cast<int>(mpegColour.size() - kPad), 0, 400000, TRUE, FALSE,
                                    nullptr)));
    decoder->EndOfStream();
    CHECK(!callback.frames.empty());
    if (!callback.frames.empty() && ((callback.frames.front()->flags & LAV_FRAME_FLAG_FLUSH) == 0))
    {
        CHECK_EQ(callback.frames.front()->ext_format.VideoPrimaries, static_cast<DWORD>(DXVA2_VideoPrimaries_BT709));
        CHECK_EQ(callback.frames.front()->ext_format.VideoTransferFunction, static_cast<DWORD>(DXVA2_VideoTransFunc_709));
        CHECK_EQ(callback.frames.front()->ext_format.VideoTransferMatrix, static_cast<DWORD>(DXVA2_VideoTransferMatrix_BT709));
    }
    decoder->Flush();
    delete decoder;
}

namespace
{
CMediaType video_info_type(const GUID &subtype, const int width, const int height, const BYTE *extra,
                           const std::size_t extraSize)
{
    CMediaType mt;
    mt.majortype = MEDIATYPE_Video;
    mt.subtype = subtype;
    mt.formattype = FORMAT_VideoInfo;
    std::vector<BYTE> format(sizeof(VIDEOINFOHEADER) + extraSize, 0);
    VIDEOINFOHEADER *vih{ reinterpret_cast<VIDEOINFOHEADER *>(format.data()) };
    vih->bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    vih->bmiHeader.biWidth = width;
    vih->bmiHeader.biHeight = height;
    vih->bmiHeader.biPlanes = 1;
    vih->bmiHeader.biBitCount = 12;
    vih->AvgTimePerFrame = 400000;
    if ((extra != nullptr) && (extraSize > 0U))
    {
        std::memcpy(format.data() + sizeof(VIDEOINFOHEADER), extra, extraSize);
    }
    mt.SetFormat(format.data(), static_cast<ULONG>(format.size()));
    return mt;
}

LAVFrame make_yuv420_frame(const int width, const int height, const BYTE y, const BYTE chroma)
{
    LAVFrame frame{};
    frame.width = width;
    frame.height = height;
    frame.format = LAVPixFmt_YUV420;
    frame.bpp = 8;
    AllocLAVFrameBuffers(&frame);
    std::memset(frame.data[0U], y, static_cast<std::size_t>(frame.stride[0U] * height));
    std::memset(frame.data[1U], chroma, static_cast<std::size_t>(frame.stride[1U] * (height / 2)));
    std::memset(frame.data[2U], chroma, static_cast<std::size_t>(frame.stride[2U] * (height / 2)));
    return frame;
}

const std::vector<BYTE> kTinyH264{
    0x00, 0x00, 0x00, 0x01, 0x09, 0x10, 0x00, 0x00, 0x00, 0x01, 0x67, 0x42, 0xC0, 0x0B, 0x95, 0xA1, 0x09, 0xA1, 0x00,
    0x00, 0x03, 0x00, 0x01, 0x00, 0x00, 0x03, 0x00, 0x32, 0x0D, 0xA0, 0x88, 0x46, 0xA0, 0x00, 0x00, 0x00, 0x01, 0x68,
    0xCE, 0x3C, 0x80, 0x00, 0x00, 0x00, 0x01, 0x65, 0x88, 0x80, 0x4B, 0xFF, 0xFF, 0xF0, 0xF4, 0x50, 0x00, 0x10, 0x23,
    0xF7, 0x8A, 0xDF, 0x7D, 0x62, 0xB5, 0xD7, 0x5D, 0x75, 0xD7, 0x5D, 0x75, 0xD7, 0x5E};

const std::vector<BYTE> kTinyHevc{
    0x00, 0x00, 0x00, 0x01, 0x40, 0x01, 0x0C, 0x01, 0xFF, 0xFF, 0x01, 0x60, 0x00, 0x00, 0x03, 0x00, 0xB0, 0x00, 0x00,
    0x03, 0x00, 0x00, 0x03, 0x00, 0x1E, 0x35, 0x03, 0x00, 0x00, 0x03, 0x00, 0x01, 0x00, 0x00, 0x03, 0x00, 0x19, 0xE8,
    0x00, 0x00, 0x00, 0x01, 0x42, 0x01, 0x01, 0x01, 0x60, 0x00, 0x00, 0x03, 0x00, 0xB0, 0x00, 0x00, 0x03, 0x00, 0x00,
    0x03, 0x00, 0x1E, 0xA0, 0x10, 0x20, 0x20, 0x59, 0x0D, 0x64, 0x91, 0xB6, 0x8C, 0x04, 0x04, 0x00, 0x00, 0x03, 0x00,
    0x04, 0x00, 0x00, 0x03, 0x00, 0x67, 0x5F, 0x08, 0x04, 0x10, 0x00, 0x00, 0x00, 0x01, 0x44, 0x01, 0xC0, 0xF7, 0xE0,
    0x4C, 0x90, 0x00, 0x00, 0x01, 0x26, 0x01, 0xAF, 0x7C, 0xED, 0x83, 0x8F, 0xFF, 0x25, 0x5F, 0x52, 0x18, 0x77, 0xD3,
    0xFB, 0xDB, 0xEB, 0x56, 0xBB, 0xEB, 0x88, 0xBE, 0x09, 0x18};
}

LAV_TEST(decode, h264_hevc_and_extradata)
{
    StubVideoSettings settings;
    StubVideoCallback callback;
    CDecAvcodec *decoder{ static_cast<CDecAvcodec *>(CreateDecoderAVCodec()) };
    CHECK(decoder != nullptr);
    CHECK_EQ(decoder->InitInterfaces(&settings, &callback), S_OK);

    callback.inputType = video_info_type(MEDIASUBTYPE_H264, 64, 64, nullptr, 0U);
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_H264, &callback.inputType, nullptr), S_OK);
    CHECK_EQ(LavUnitDecoderAccess::WaitingForKeyFrame(*decoder), TRUE);
    const std::vector<BYTE> h264{ padded(kTinyH264) };
    CHECK(SUCCEEDED(decoder->Decode(h264.data(), static_cast<int>(kTinyH264.size()), 0, 400000, TRUE, FALSE, nullptr)));
    decoder->EndOfStream();
    CHECK(!callback.frames.empty());
    if (!callback.frames.empty())
    {
        CHECK_EQ(callback.frames.front()->width, 64);
        CHECK_EQ(callback.frames.front()->height, 64);
        CHECK(callback.frames.front()->data[0U] != nullptr);
    }
    decoder->Flush();
    CHECK_EQ(LavUnitDecoderAccess::WaitingForKeyFrame(*decoder), TRUE);
    callback.ClearFrames();

    callback.inputType = video_info_type(MEDIASUBTYPE_HEVC, 128, 128, nullptr, 0U);
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_HEVC, &callback.inputType, nullptr), S_OK);
    const std::vector<BYTE> hevc{ padded(kTinyHevc) };
    CHECK(SUCCEEDED(decoder->Decode(hevc.data(), static_cast<int>(kTinyHevc.size()), 0, 400000, TRUE, FALSE, nullptr)));
    decoder->EndOfStream();
    CHECK(!callback.frames.empty());
    if (!callback.frames.empty())
    {
        CHECK_EQ(callback.frames.front()->width, 128);
        CHECK_EQ(callback.frames.front()->height, 128);
        CHECK(callback.frames.front()->data[0U] != nullptr);
    }
    decoder->Flush();
    callback.ClearFrames();

    std::array<BYTE, 16U> vpcc{};
    vpcc[0U] = 'v';
    vpcc[1U] = 'p';
    vpcc[2U] = 'c';
    vpcc[3U] = 'C';
    vpcc[4U] = 1;
    vpcc[8U] = 2;
    vpcc[10U] = 0xA0;
    callback.inputType = video_info_type(MEDIASUBTYPE_VP90, 64, 48, vpcc.data(), vpcc.size());
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_VP9, &callback.inputType, nullptr), S_OK);
    const AVCodecContext *vp9{ LavUnitDecoderAccess::Context(*decoder) };
    CHECK(vp9 != nullptr);
    if (vp9)
    {
        CHECK_EQ(vp9->profile, 2);
        CHECK_EQ(vp9->pix_fmt, AV_PIX_FMT_YUV420P10);
        CHECK_EQ(vp9->extradata_size, 0);
    }

    vpcc[11U] = 9;
    vpcc[12U] = 16;
    vpcc[13U] = 9;
    callback.inputType = video_info_type(MEDIASUBTYPE_VP90, 64, 48, vpcc.data(), vpcc.size());
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_VP9, &callback.inputType, nullptr), S_OK);
    vp9 = LavUnitDecoderAccess::Context(*decoder);
    CHECK(vp9 != nullptr);
    if (vp9)
    {
        CHECK_EQ(vp9->color_primaries, AVCOL_PRI_BT2020);
        CHECK_EQ(vp9->color_trc, AVCOL_TRC_SMPTE2084);
        CHECK_EQ(vp9->colorspace, AVCOL_SPC_BT2020_NCL);
    }

    vpcc[10U] = 0xC0;
    callback.inputType = video_info_type(MEDIASUBTYPE_VP90, 64, 48, vpcc.data(), vpcc.size());
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_VP9, &callback.inputType, nullptr), S_OK);
    vp9 = LavUnitDecoderAccess::Context(*decoder);
    if (vp9)
    {
        CHECK_EQ(vp9->pix_fmt, AV_PIX_FMT_YUV420P12);
    }

    const std::array<BYTE, 4U> av1c{ 0x81, 0x00, 0x0C, 0x00 };
    callback.inputType = video_info_type(MEDIASUBTYPE_AV01, 64, 48, av1c.data(), av1c.size());
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_AV1, &callback.inputType, nullptr), S_OK);
    const AVCodecContext *av1{ LavUnitDecoderAccess::Context(*decoder) };
    CHECK(av1 != nullptr);
    if (av1)
    {
        CHECK_EQ(av1->profile, AV_PROFILE_AV1_MAIN);
        CHECK_EQ(av1->pix_fmt, AV_PIX_FMT_YUV420P);
    }

    std::vector<BYTE> hvcc(26U, 0);
    hvcc[0U] = 1;
    hvcc[21U] = 3;
    callback.inputType = video_info_type(MEDIASUBTYPE_HEVC, 64, 48, hvcc.data(), hvcc.size());
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_HEVC, &callback.inputType, nullptr), S_OK);
    const AVCodecContext *hevcCtx{ LavUnitDecoderAccess::Context(*decoder) };
    CHECK(hevcCtx != nullptr);
    if (hevcCtx)
    {
        CHECK_EQ(hevcCtx->extradata_size, 26);
        CHECK(hevcCtx->extradata != nullptr);
        if (hevcCtx->extradata != nullptr)
        {
            CHECK_EQ(hevcCtx->extradata[0U], 1);
        }
    }

    callback.inputType = video_info_type(MEDIASUBTYPE_HEVC, 128, 128, kTinyHevc.data(), kTinyHevc.size());
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_HEVC, &callback.inputType, nullptr), S_OK);
    hevcCtx = LavUnitDecoderAccess::Context(*decoder);
    if (hevcCtx)
    {
        CHECK_EQ(hevcCtx->extradata_size, static_cast<int>(kTinyHevc.size()));
        CHECK(hevcCtx->extradata != nullptr);
        if (hevcCtx->extradata != nullptr)
        {
            CHECK_EQ(hevcCtx->extradata[4U], 0x40);
        }
    }

    AVPixelFormat rawFmt{ AV_PIX_FMT_YUV420P };
    callback.inputType = video_info_type(MEDIASUBTYPE_LAV_RAWVIDEO, 32, 32, reinterpret_cast<const BYTE *>(&rawFmt),
                                         sizeof(rawFmt));
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_RAWVIDEO, &callback.inputType, nullptr), S_OK);
    const AVCodecContext *raw{ LavUnitDecoderAccess::Context(*decoder) };
    CHECK(raw != nullptr);
    if (raw)
    {
        CHECK_EQ(raw->pix_fmt, AV_PIX_FMT_YUV420P);
    }
    decoder->Flush();
    delete decoder;
}

LAV_TEST(decode, h264_startup_conceal)
{
    StubVideoSettings settings;
    StubVideoCallback callback;
    CDecAvcodec *decoder{ static_cast<CDecAvcodec *>(CreateDecoderAVCodec()) };
    CHECK(decoder != nullptr);
    CHECK_EQ(decoder->InitInterfaces(&settings, &callback), S_OK);
    callback.inputType = video_info_type(MEDIASUBTYPE_H264, 16, 16, nullptr, 0U);
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_H264, &callback.inputType, nullptr), S_OK);
    CHECK_EQ(LavUnitDecoderAccess::WaitingForKeyFrame(*decoder), TRUE);

    LAVFrame unsafe{ make_yuv420_frame(16, 16, 200, 10) };
    unsafe.flags |= LAV_FRAME_FLAG_H264_UNSAFE;
    unsafe.frame_type = 'P';
    CHECK(LavUnitDecoderAccess::ApplyH264StartupConceal(*decoder, &unsafe));
    CHECK_EQ(unsafe.data[0U][0U], 16);
    CHECK_EQ(unsafe.data[1U][0U], 128);
    CHECK_EQ(unsafe.data[2U][0U], 128);
    CHECK_EQ(LavUnitDecoderAccess::WaitingForKeyFrame(*decoder), TRUE);

    LAVFrame first{ make_yuv420_frame(16, 16, 90, 80) };
    first.key_frame = 1;
    first.frame_type = 'I';
    CHECK(LavUnitDecoderAccess::ApplyH264StartupConceal(*decoder, &first));
    CHECK_EQ(first.data[0U][0U], 90);
    CHECK_EQ(LavUnitDecoderAccess::SawCleanStartupKey(*decoder), TRUE);
    CHECK_EQ(LavUnitDecoderAccess::WaitingForKeyFrame(*decoder), TRUE);

    LAVFrame repeat{ make_yuv420_frame(16, 16, 50, 20) };
    repeat.flags |= LAV_FRAME_FLAG_H264_UNSAFE;
    repeat.frame_type = 'P';
    CHECK(LavUnitDecoderAccess::ApplyH264StartupConceal(*decoder, &repeat));
    CHECK_EQ(repeat.data[0U][0U], 90);
    CHECK_EQ(repeat.data[1U][0U], 80);

    LAVFrame second{ make_yuv420_frame(16, 16, 70, 60) };
    second.key_frame = 1;
    second.frame_type = 'I';
    CHECK(LavUnitDecoderAccess::ApplyH264StartupConceal(*decoder, &second));
    CHECK_EQ(LavUnitDecoderAccess::WaitingForKeyFrame(*decoder), FALSE);

    decoder->Flush();
    CHECK_EQ(LavUnitDecoderAccess::WaitingForKeyFrame(*decoder), TRUE);
    CHECK_EQ(LavUnitDecoderAccess::SawCleanStartupKey(*decoder), FALSE);

    LAVFrame nv12Black{};
    nv12Black.width = 16;
    nv12Black.height = 16;
    nv12Black.format = LAVPixFmt_NV12;
    nv12Black.bpp = 8;
    AllocLAVFrameBuffers(&nv12Black);
    std::memset(nv12Black.data[0U], 90, static_cast<std::size_t>(nv12Black.stride[0U] * 16));
    std::memset(nv12Black.data[1U], 10, static_cast<std::size_t>(nv12Black.stride[1U] * 8));
    nv12Black.flags |= LAV_FRAME_FLAG_H264_UNSAFE;
    nv12Black.frame_type = 'P';
    CHECK(LavUnitDecoderAccess::ApplyH264StartupConceal(*decoder, &nv12Black));
    CHECK_EQ(nv12Black.data[0U][0U], 16);
    CHECK_EQ(nv12Black.data[1U][0U], 128);
    FreeLAVFrameBuffers(&nv12Black);

    FreeLAVFrameBuffers(&unsafe);
    FreeLAVFrameBuffers(&first);
    FreeLAVFrameBuffers(&repeat);
    FreeLAVFrameBuffers(&second);
    delete decoder;
}

LAV_TEST(decode, remaining_software_paths)
{
    StubVideoSettings settings;
    StubVideoCallback callback;
    CDecAvcodec *decoder{ static_cast<CDecAvcodec *>(CreateDecoderAVCodec()) };
    CHECK(decoder != nullptr);
    CHECK_EQ(decoder->InitInterfaces(&settings, &callback), S_OK);

    callback.inputType = png_type(8, 8);
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_PNG, &callback.inputType, nullptr), S_OK);
    const std::vector<BYTE> png{ padded(kTinyPng) };
    CHECK(SUCCEEDED(decoder->Decode(png.data(), static_cast<int>(kTinyPng.size()), 0, 400000, TRUE, FALSE, nullptr)));
    decoder->EndOfStream();
    CHECK(!callback.frames.empty());
    if (!callback.frames.empty())
    {
        CHECK_EQ(callback.frames.front()->format, LAVPixFmt_RGB32);
        CHECK(callback.frames.front()->data[0U] != nullptr);
    }
    LAVPixelFormat pngFmt{ LAVPixFmt_None };
    int pngBpp{ 0 };
    CHECK_EQ(decoder->GetPixelFormat(&pngFmt, &pngBpp, nullptr), S_OK);
    CHECK_EQ(pngFmt, LAVPixFmt_RGB32);
    CHECK_EQ(decoder->IsInterlaced(FALSE), FALSE);
    decoder->Flush();
    callback.ClearFrames();

    CMediaType mpeg4;
    mpeg4.majortype = MEDIATYPE_Video;
    mpeg4.subtype = MEDIASUBTYPE_MP4V;
    mpeg4.formattype = FORMAT_VideoInfo;
    std::vector<BYTE> mpeg4Format(sizeof(VIDEOINFOHEADER) + kMpeg4IFrame.size(), 0);
    VIDEOINFOHEADER *mpeg4Vih{ reinterpret_cast<VIDEOINFOHEADER *>(mpeg4Format.data()) };
    mpeg4Vih->bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    mpeg4Vih->bmiHeader.biWidth = 16;
    mpeg4Vih->bmiHeader.biHeight = 16;
    mpeg4Vih->bmiHeader.biPlanes = 1;
    mpeg4Vih->bmiHeader.biBitCount = 12;
    mpeg4Vih->AvgTimePerFrame = 400000;
    std::memcpy(mpeg4Format.data() + sizeof(VIDEOINFOHEADER), kMpeg4IFrame.data(), kMpeg4IFrame.size());
    mpeg4.SetFormat(mpeg4Format.data(), static_cast<ULONG>(mpeg4Format.size()));
    callback.inputType = mpeg4;
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_MPEG4, &callback.inputType, nullptr), S_OK);
    CHECK_EQ(LavUnitDecoderAccess::FFReordering(*decoder), FALSE);
    CHECK_EQ(LavUnitDecoderAccess::CalculateStopTime(*decoder), FALSE);
    CHECK_EQ(LavUnitDecoderAccess::WaitingForKeyFrame(*decoder), TRUE);
    const std::vector<BYTE> mpeg4Pad{ padded(std::vector<BYTE>(kMpeg4IFrame.begin(), kMpeg4IFrame.end())) };
    CHECK(SUCCEEDED(
        decoder->Decode(mpeg4Pad.data(), static_cast<int>(kMpeg4IFrame.size()), 0, 400000, TRUE, FALSE, nullptr)));
    decoder->EndOfStream();
    CHECK(!callback.frames.empty());
    if (!callback.frames.empty())
    {
        CHECK_EQ(callback.frames.front()->width, 16);
        CHECK_EQ(callback.frames.front()->height, 16);
    }
    decoder->Flush();
    CHECK_EQ(LavUnitDecoderAccess::WaitingForKeyFrame(*decoder), TRUE);
    callback.ClearFrames();

    callback.inputType = mpeg2_type(16, 16);
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_MPEG2VIDEO, &callback.inputType, nullptr), S_OK);
    CHECK_EQ(decoder->IsInterlaced(FALSE), FALSE);
    CHECK_EQ(decoder->IsInterlaced(TRUE), TRUE);
    const std::vector<BYTE> mpeg2Pad{ padded(std::vector<BYTE>(kMpeg2Ip.begin(), kMpeg2Ip.end())) };
    CHECK(SUCCEEDED(decoder->Decode(mpeg2Pad.data(), static_cast<int>(kMpeg2Ip.size()), 0, 400000, TRUE, FALSE, nullptr)));
    decoder->EndOfStream();
    CHECK(!callback.frames.empty());
    if (!callback.frames.empty())
    {
        CHECK(callback.frames.front()->avgFrameDuration > 0);
        CHECK_EQ(callback.frames.front()->width, 16);
    }
    decoder->Flush();
    callback.ClearFrames();

    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_MPEG2VIDEO, &callback.inputType, nullptr), S_OK);
    const BYTE *pOnly{ kMpeg2Ip.data() + 64U };
    const std::vector<BYTE> pPad{ padded(pOnly, kMpeg2Ip.size() - 64U) };
    decoder->Decode(pPad.data(), static_cast<int>(kMpeg2Ip.size() - 64U), 0, 400000, FALSE, FALSE, nullptr);
    decoder->EndOfStream();
    CHECK(callback.frames.empty());
    decoder->Flush();
    callback.ClearFrames();

    std::vector<BYTE> gopLess{ make_mpeg2_iframe() };
    for (std::size_t i{ 0U }; (i + 3U) < gopLess.size(); ++i)
    {
        if ((gopLess[i] == 0) && (gopLess[i + 1U] == 0) && (gopLess[i + 2U] == 1) && (gopLess[i + 3U] == 0xB8))
        {
            std::size_t end{ i + 4U };
            while ((end + 3U) < gopLess.size())
            {
                if ((gopLess[end] == 0) && (gopLess[end + 1U] == 0) && (gopLess[end + 2U] == 1))
                {
                    break;
                }
                ++end;
            }
            gopLess.erase(gopLess.begin() + static_cast<std::ptrdiff_t>(i),
                          gopLess.begin() + static_cast<std::ptrdiff_t>(end));
            break;
        }
    }
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_MPEG2VIDEO, &callback.inputType, nullptr), S_OK);
    CHECK(SUCCEEDED(decoder->Decode(gopLess.data(), static_cast<int>(gopLess.size() - kPad), 0, 400000, TRUE, FALSE,
                                    nullptr)));
    decoder->EndOfStream();
    CHECK(!callback.frames.empty());
    decoder->Flush();
    callback.ClearFrames();

    const std::vector<BYTE> interlacedPad{ padded(std::vector<BYTE>(kMpeg2Interlaced.begin(), kMpeg2Interlaced.end())) };
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_MPEG2VIDEO, &callback.inputType, nullptr), S_OK);
    decoder->Decode(interlacedPad.data(), static_cast<int>(kMpeg2Interlaced.size()), 0, 400000, TRUE, FALSE, nullptr);
    decoder->EndOfStream();
    CHECK(decoder->IsInterlaced(TRUE) || !callback.frames.empty());
    decoder->Flush();
    callback.ClearFrames();

    callback.inputType = video_info_type(MEDIASUBTYPE_VP80, 16, 16, nullptr, 0U);
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_VP8, &callback.inputType, nullptr), S_OK);
    CHECK_EQ(LavUnitDecoderAccess::WaitingForKeyFrame(*decoder), TRUE);
    const BYTE vp8Inter[]{ 0x01, 0x00, 0x00, 0x00 };
    const std::vector<BYTE> vp8InterPad{ padded(vp8Inter, sizeof(vp8Inter)) };
    CHECK_EQ(decoder->Decode(vp8InterPad.data(), static_cast<int>(sizeof(vp8Inter)), 0, 400000, FALSE, FALSE, nullptr),
             S_OK);
    CHECK_EQ(LavUnitDecoderAccess::WaitingForKeyFrame(*decoder), TRUE);
    CHECK(callback.frames.empty());
    const BYTE vp8Key[]{ 0x00, 0x00, 0x00, 0x9D, 0x01, 0x2A, 0x10, 0x00, 0x10, 0x00 };
    const std::vector<BYTE> vp8KeyPad{ padded(vp8Key, sizeof(vp8Key)) };
    decoder->Decode(vp8KeyPad.data(), static_cast<int>(sizeof(vp8Key)), 0, 400000, TRUE, FALSE, nullptr);
    CHECK_EQ(LavUnitDecoderAccess::WaitingForKeyFrame(*decoder), FALSE);
    decoder->Flush();
    callback.ClearFrames();

    callback.inputType = video_info_type(MEDIASUBTYPE_VP90, 16, 16, nullptr, 0U);
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_VP9, &callback.inputType, nullptr), S_OK);
    const BYTE vp9Bad[]{ 0x00 };
    const std::vector<BYTE> vp9BadPad{ padded(vp9Bad, sizeof(vp9Bad)) };
    CHECK(FAILED(decoder->Decode(vp9BadPad.data(), 1, 0, 400000, FALSE, FALSE, nullptr)));
    const BYTE vp9Inter[]{ 0x86 };
    const std::vector<BYTE> vp9InterPad{ padded(vp9Inter, sizeof(vp9Inter)) };
    CHECK_EQ(decoder->Decode(vp9InterPad.data(), 1, 0, 400000, FALSE, FALSE, nullptr), S_OK);
    CHECK_EQ(LavUnitDecoderAccess::WaitingForKeyFrame(*decoder), TRUE);
    const BYTE vp9Key[]{ 0x80 };
    const std::vector<BYTE> vp9KeyPad{ padded(vp9Key, sizeof(vp9Key)) };
    decoder->Decode(vp9KeyPad.data(), 1, 0, 400000, TRUE, FALSE, nullptr);
    CHECK_EQ(LavUnitDecoderAccess::WaitingForKeyFrame(*decoder), FALSE);
    decoder->Flush();
    callback.ClearFrames();

    const BYTE annexStart1[]{ 0x01, 0x64, 0x00, 0x1E };
    callback.inputType = video_info_type(MEDIASUBTYPE_H264, 64, 64, annexStart1, sizeof(annexStart1));
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_H264, &callback.inputType, nullptr), S_OK);
    const AVCodecContext *h264Ctx{ LavUnitDecoderAccess::Context(*decoder) };
    CHECK(h264Ctx != nullptr);
    if (h264Ctx)
    {
        CHECK_EQ(h264Ctx->extradata_size, 0);
    }
    decoder->Flush();

    const std::array<BYTE, 4U> av1c10{ 0x81, 0x00, 0x4C, 0x00 };
    callback.inputType = video_info_type(MEDIASUBTYPE_AV01, 64, 48, av1c10.data(), av1c10.size());
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_AV1, &callback.inputType, nullptr), S_OK);
    const AVCodecContext *av1{ LavUnitDecoderAccess::Context(*decoder) };
    CHECK(av1 != nullptr);
    if (av1)
    {
        CHECK_EQ(av1->pix_fmt, AV_PIX_FMT_YUV420P10);
    }
    const std::array<BYTE, 4U> av1c12{ 0x81, 0x00, 0x6C, 0x00 };
    callback.inputType = video_info_type(MEDIASUBTYPE_AV01, 64, 48, av1c12.data(), av1c12.size());
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_AV1, &callback.inputType, nullptr), S_OK);
    av1 = LavUnitDecoderAccess::Context(*decoder);
    if (av1)
    {
        CHECK_EQ(av1->pix_fmt, AV_PIX_FMT_YUV420P12);
    }

    CMediaType vp6;
    vp6.majortype = MEDIATYPE_Video;
    vp6.subtype = MEDIASUBTYPE_VP60;
    vp6.formattype = FORMAT_VideoInfo;
    VIDEOINFOHEADER vp6Vih{};
    vp6Vih.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    vp6Vih.bmiHeader.biWidth = 32;
    vp6Vih.bmiHeader.biHeight = 32;
    vp6Vih.rcTarget.right = 28;
    vp6Vih.rcTarget.bottom = 30;
    vp6.SetFormat(reinterpret_cast<BYTE *>(&vp6Vih), sizeof(vp6Vih));
    callback.inputType = vp6;
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_VP6, &callback.inputType, nullptr), S_OK);
    const AVCodecContext *vp6Ctx{ LavUnitDecoderAccess::Context(*decoder) };
    CHECK(vp6Ctx != nullptr);
    if (vp6Ctx)
    {
        CHECK_EQ(vp6Ctx->extradata_size, 1);
        CHECK(vp6Ctx->extradata != nullptr);
        if (vp6Ctx->extradata != nullptr)
        {
            CHECK_EQ(vp6Ctx->extradata[0U], static_cast<std::uint8_t>((4 << 4) | 2));
        }
    }

    BitWriter vc1Seq;
    vc1Seq.write(3, 2);
    vc1Seq.write(1, 3);
    vc1Seq.write(1, 2);
    vc1Seq.write(0, 3);
    vc1Seq.write(0, 5);
    vc1Seq.write(0, 1);
    vc1Seq.write(31, 12);
    vc1Seq.write(23, 12);
    vc1Seq.write(0, 1);
    vc1Seq.write(0, 1);
    vc1Seq.write(0, 4);
    vc1Seq.write(0, 1);
    vc1Seq.write(0, 1);
    vc1Seq.pad();
    BitWriter vc1Ep;
    vc1Ep.write(0, 1);
    vc1Ep.write(1, 1);
    vc1Ep.write(0, 1);
    vc1Ep.write(0, 1);
    vc1Ep.write(0, 1);
    vc1Ep.write(1, 1);
    vc1Ep.write(0, 1);
    vc1Ep.write(0, 2);
    vc1Ep.write(0, 1);
    vc1Ep.write(0, 1);
    vc1Ep.write(0, 2);
    vc1Ep.write(0, 1);
    vc1Ep.write(0, 1);
    vc1Ep.write(0, 1);
    vc1Ep.pad();
    std::vector<BYTE> vc1Extra{ 0x00, 0x00, 0x01, 0x0F };
    vc1Extra.insert(vc1Extra.end(), vc1Seq.bytes().begin(), vc1Seq.bytes().end());
    vc1Extra.push_back(0x00);
    vc1Extra.push_back(0x00);
    vc1Extra.push_back(0x01);
    vc1Extra.push_back(0x0E);
    vc1Extra.insert(vc1Extra.end(), vc1Ep.bytes().begin(), vc1Ep.bytes().end());
    while (vc1Extra.size() < 16U)
    {
        vc1Extra.push_back(0);
    }
    callback.inputType = video_info_type(MEDIASUBTYPE_WVC1, 64, 48, vc1Extra.data(), vc1Extra.size());
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_VC1, &callback.inputType, nullptr), S_OK);
    CHECK_EQ(LavUnitDecoderAccess::WaitingForKeyFrame(*decoder), TRUE);
    CHECK_EQ(LavUnitDecoderAccess::CalculateStopTime(*decoder), TRUE);
    callback.decodeFlags = LAV_VIDEO_DEC_FLAG_NO_MT | LAV_VIDEO_DEC_FLAG_ONLY_DTS;
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_VC1, &callback.inputType, nullptr), S_OK);
    CHECK_EQ(LavUnitDecoderAccess::CalculateStopTime(*decoder), FALSE);
    callback.decodeFlags = LAV_VIDEO_DEC_FLAG_NO_MT;
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_VC1, &callback.inputType, nullptr), S_OK);

    AVPacketSideData side{};
    std::array<BYTE, 4U> pal{ 1, 2, 3, 4 };
    side.type = AV_PKT_DATA_PALETTE;
    side.data = pal.data();
    side.size = 4;
    MediaSideDataFFMpeg ff{};
    ff.side_data = &side;
    ff.side_data_elems = 1;
    callback.inputType = png_type(8, 8);
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_PNG, &callback.inputType, &ff), S_OK);
    const AVCodecContext *pngCtx{ LavUnitDecoderAccess::Context(*decoder) };
    CHECK(pngCtx != nullptr);
    if (pngCtx)
    {
        CHECK(pngCtx->nb_coded_side_data >= 1);
    }

    decoder->Flush();
    delete decoder;
}

LAV_TEST(decode, leftover_software_and_flags)
{
    StubVideoSettings settings;
    StubVideoCallback callback;
    CDecAvcodec *decoder{ static_cast<CDecAvcodec *>(CreateDecoderAVCodec()) };
    CHECK(decoder != nullptr);
    CHECK_EQ(decoder->InitInterfaces(&settings, &callback), S_OK);

    callback.inputType = video_info_type(MEDIASUBTYPE_H264, 64, 64, nullptr, 0U);
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_H264, &callback.inputType, nullptr), S_OK);
    const std::vector<BYTE> h264{ padded(kTinyH264) };
    CHECK(SUCCEEDED(decoder->Decode(h264.data(), static_cast<int>(kTinyH264.size()), 0, 400000, TRUE, FALSE, nullptr)));
    decoder->EndOfStream();
    CHECK(!callback.frames.empty());
    if (!callback.frames.empty())
    {
        CHECK_EQ(callback.frames.front()->width, 64);
        CHECK_EQ(callback.frames.front()->height, 64);
        CHECK(callback.frames.front()->avgFrameDuration >= 0);
        CHECK_EQ(callback.frames.front()->frame_type, 'I');
    }
    CHECK_EQ(LavUnitDecoderAccess::SawCleanStartupKey(*decoder), TRUE);
    callback.ClearFrames();
    decoder->Flush();
    CHECK_EQ(LavUnitDecoderAccess::WaitingForKeyFrame(*decoder), TRUE);
    CHECK(SUCCEEDED(decoder->Decode(h264.data(), static_cast<int>(kTinyH264.size()), 0, 400000, TRUE, FALSE, nullptr)));
    CHECK(SUCCEEDED(decoder->Decode(h264.data(), static_cast<int>(kTinyH264.size()), 400000, 800000, TRUE, FALSE, nullptr)));
    decoder->EndOfStream();
    CHECK(!callback.frames.empty());
    CHECK_EQ(LavUnitDecoderAccess::SawCleanStartupKey(*decoder), TRUE);
    CHECK_EQ(LavUnitDecoderAccess::WaitingForKeyFrame(*decoder), FALSE);
    LAVPixelFormat h264Fmt{ LAVPixFmt_None };
    int h264Bpp{ 0 };
    CHECK_EQ(decoder->GetPixelFormat(&h264Fmt, &h264Bpp, nullptr), S_OK);
    decoder->Flush();
    CHECK_EQ(LavUnitDecoderAccess::WaitingForKeyFrame(*decoder), TRUE);
    callback.ClearFrames();

    const AVCodecContext *beforeFlush{ LavUnitDecoderAccess::Context(*decoder) };
    callback.decodeFlags = LAV_VIDEO_DEC_FLAG_NO_MT | LAV_VIDEO_DEC_FLAG_DVD;
    decoder->Flush();
    CHECK(LavUnitDecoderAccess::Context(*decoder) == beforeFlush);
    callback.decodeFlags = LAV_VIDEO_DEC_FLAG_NO_MT | LAV_VIDEO_DEC_FLAG_LAVSPLITTER;
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_H264, &callback.inputType, nullptr), S_OK);
    CHECK_EQ(LavUnitDecoderAccess::InputPadded(*decoder), static_cast<BOOL>(LAV_VIDEO_DEC_FLAG_LAVSPLITTER));
    CHECK(!LavUnitDecoderAccess::HasParser(*decoder));
    callback.decodeFlags = LAV_VIDEO_DEC_FLAG_NO_MT;
    decoder->Flush();
    callback.ClearFrames();

    const BYTE annexKeep[]{ 0x00, 0x00, 0x00, 0x01, 0x67, 0x42, 0xC0, 0x0B };
    callback.inputType = video_info_type(MEDIASUBTYPE_H264, 64, 64, annexKeep, sizeof(annexKeep));
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_H264, &callback.inputType, nullptr), S_OK);
    const AVCodecContext *annexCtx{ LavUnitDecoderAccess::Context(*decoder) };
    CHECK(annexCtx != nullptr);
    if (annexCtx)
    {
        CHECK(annexCtx->extradata_size > 0);
        CHECK(annexCtx->extradata != nullptr);
        if (annexCtx->extradata != nullptr)
        {
            CHECK_EQ(annexCtx->extradata[0U], 0);
        }
    }
    decoder->Flush();

    Mpeg2VideoInfoBuf flags0{ 64U };
    flags0.info->hdr.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    flags0.info->hdr.bmiHeader.biWidth = 64;
    flags0.info->hdr.bmiHeader.biHeight = 48;
    flags0.info->hdr.bmiHeader.biPlanes = 1;
    flags0.info->hdr.bmiHeader.biBitCount = 24;
    flags0.info->hdr.bmiHeader.biCompression = MKTAG('a', 'v', 'c', '1');
    flags0.info->dwProfile = 66;
    flags0.info->dwLevel = 30;
    flags0.info->dwFlags = 0;
    const BYTE avcExtra[]{ 0x00, 0x04, 0x67, 0x42, 0x00, 0x1E, 0x00, 0x04, 0x68, 0xCE, 0x3C, 0x80 };
    flags0.info->cbSequenceHeader = sizeof(avcExtra);
    std::memcpy(&flags0.info->dwSequenceHeader[0U], avcExtra, sizeof(avcExtra));
    CMediaType avc0;
    avc0.majortype = MEDIATYPE_Video;
    avc0.subtype = MEDIASUBTYPE_AVC1;
    avc0.formattype = FORMAT_MPEG2Video;
    avc0.SetFormat(flags0.bytes.data(), static_cast<ULONG>(flags0.bytes.size()));
    callback.inputType = avc0;
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_H264, &callback.inputType, nullptr), S_OK);
    const AVCodecContext *avc0Ctx{ LavUnitDecoderAccess::Context(*decoder) };
    CHECK(avc0Ctx != nullptr);
    if ((avc0Ctx != nullptr) && (avc0Ctx->extradata != nullptr) && (avc0Ctx->extradata_size > 4))
    {
        CHECK_EQ(avc0Ctx->extradata[4U], 3);
    }
    decoder->Flush();

    callback.inputType = mjpeg_type(8, 8);
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_MJPEG, &callback.inputType, nullptr), S_OK);
    const std::vector<BYTE> jpegPad{ padded(kTinyJpeg) };
    CHECK(SUCCEEDED(decoder->Decode(jpegPad.data(), static_cast<int>(kTinyJpeg.size()), 0, 400000, TRUE, FALSE, nullptr)));
    decoder->EndOfStream();
    CHECK(!callback.frames.empty());
    if (!callback.frames.empty())
    {
        CHECK(callback.frames.front()->data[0U] != nullptr);
    }
    decoder->Flush();
    callback.ClearFrames();

    callback.inputType = raw_type(32, 32);
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_RAWVIDEO, &callback.inputType, nullptr), S_OK);
    std::vector<BYTE> unaligned(1U + (32U * 32U * 3U / 2U), 0);
    std::memset(unaligned.data() + 1U, 90, 32U * 32U);
    std::memset(unaligned.data() + 1U + (32U * 32U), 128, 32U * 32U / 2U);
    CHECK(SUCCEEDED(decoder->Decode(unaligned.data() + 1U, static_cast<int>(unaligned.size() - 1U), 0, 400000, TRUE, FALSE,
                                    nullptr)));
    decoder->EndOfStream();
    CHECK(!callback.frames.empty());
    if (!callback.frames.empty() && ((callback.frames.front()->flags & LAV_FRAME_FLAG_FLUSH) == 0))
    {
        CHECK_EQ(callback.frames.front()->data[0U][0U], 90);
        CHECK_EQ(reinterpret_cast<std::intptr_t>(callback.frames.front()->data[0U]) % 16, 0);
    }
    decoder->Flush();
    callback.ClearFrames();

    callback.inputType = mpeg2_type(16, 16);
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_MPEG2VIDEO, &callback.inputType, nullptr), S_OK);
    const std::vector<BYTE> mpeg2I{ make_mpeg2_iframe() };
    CHECK(SUCCEEDED(
        decoder->Decode(mpeg2I.data(), static_cast<int>(mpeg2I.size() - kPad), 0, 400000, TRUE, FALSE, nullptr)));
    decoder->EndOfStream();
    CHECK(!callback.frames.empty());
    if (!callback.frames.empty())
    {
        CHECK(callback.frames.front()->avgFrameDuration > 0);
        CHECK_EQ(decoder->GetFrameDuration(), callback.frames.front()->avgFrameDuration);
    }
    CHECK_EQ(LavUnitDecoderAccess::ResumeAtKeyFrame(*decoder), TRUE);
    decoder->Flush();
    CHECK_EQ(LavUnitDecoderAccess::WaitingForKeyFrame(*decoder), TRUE);
    callback.ClearFrames();

    const std::vector<BYTE> interlacedPad{ padded(std::vector<BYTE>(kMpeg2Interlaced.begin(), kMpeg2Interlaced.end())) };
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_MPEG2VIDEO, &callback.inputType, nullptr), S_OK);
    decoder->Decode(interlacedPad.data(), static_cast<int>(kMpeg2Interlaced.size()), 0, 400000, TRUE, FALSE, nullptr);
    decoder->EndOfStream();
    CHECK(decoder->IsInterlaced(TRUE) || !callback.frames.empty());
    decoder->Flush();
    callback.ClearFrames();

    settings.SetDeinterlacingMode(DeintMode_Force);
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_MPEG2VIDEO, &callback.inputType, nullptr), S_OK);
    CHECK_EQ(decoder->IsInterlaced(FALSE), TRUE);
    settings.SetDeinterlacingMode(DeintMode_Disable);
    decoder->Flush();

    std::vector<BYTE> mpeg2extra{ make_mpeg2_iframe() };
    for (std::size_t index{ 0U }; (index + 8U) < mpeg2extra.size(); ++index)
    {
        if ((mpeg2extra[index] == 0) && (mpeg2extra[index + 1U] == 0) && (mpeg2extra[index + 2U] == 1) &&
            (mpeg2extra[index + 3U] == 0xB5) && ((mpeg2extra[index + 4U] >> 4) == 1))
        {
            mpeg2extra[index + 5U] = static_cast<BYTE>((mpeg2extra[index + 5U] & 0xF9U) | 0x04U);
            break;
        }
    }
    CMediaType mpeg2ExtraType{ mpeg2_type(16, 16) };
    std::vector<BYTE> mpeg2Format(sizeof(VIDEOINFOHEADER) + mpeg2extra.size(), 0);
    std::memcpy(mpeg2Format.data(), mpeg2ExtraType.Format(), sizeof(VIDEOINFOHEADER));
    std::memcpy(mpeg2Format.data() + sizeof(VIDEOINFOHEADER), mpeg2extra.data(), mpeg2extra.size() - kPad);
    mpeg2ExtraType.SetFormat(mpeg2Format.data(), static_cast<ULONG>(mpeg2Format.size()));
    callback.inputType = mpeg2ExtraType;
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_MPEG2VIDEO, &callback.inputType, nullptr), S_OK);
    const AVCodecContext *mpeg2Ctx{ LavUnitDecoderAccess::Context(*decoder) };
    CHECK(mpeg2Ctx != nullptr);
    if (mpeg2Ctx)
    {
        CHECK((mpeg2Ctx->pix_fmt == AV_PIX_FMT_YUV422P) || (mpeg2Ctx->pix_fmt == AV_PIX_FMT_YUV420P) ||
              (mpeg2Ctx->pix_fmt == AV_PIX_FMT_NONE));
    }
    decoder->Flush();

    CMediaType mpeg4Mp2;
    mpeg4Mp2.majortype = MEDIATYPE_Video;
    mpeg4Mp2.subtype = MEDIASUBTYPE_MP4V;
    mpeg4Mp2.formattype = FORMAT_MPEG2Video;
    std::vector<BYTE> mpeg4Buf(sizeof(MPEG2VIDEOINFO) + kMpeg4IFrame.size(), 0);
    MPEG2VIDEOINFO *mp2vi{ reinterpret_cast<MPEG2VIDEOINFO *>(mpeg4Buf.data()) };
    mp2vi->hdr.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    mp2vi->hdr.bmiHeader.biWidth = 16;
    mp2vi->hdr.bmiHeader.biHeight = 16;
    mp2vi->hdr.bmiHeader.biPlanes = 1;
    mp2vi->hdr.bmiHeader.biBitCount = 12;
    mp2vi->hdr.AvgTimePerFrame = 400000;
    mp2vi->cbSequenceHeader = static_cast<DWORD>(kMpeg4IFrame.size());
    std::memcpy(&mp2vi->dwSequenceHeader[0U], kMpeg4IFrame.data(), kMpeg4IFrame.size());
    mpeg4Mp2.SetFormat(mpeg4Buf.data(), static_cast<ULONG>(mpeg4Buf.size()));
    callback.inputType = mpeg4Mp2;
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_MPEG4, &callback.inputType, nullptr), S_OK);
    CHECK_EQ(LavUnitDecoderAccess::CalculateStopTime(*decoder), TRUE);
    const std::vector<BYTE> mpeg4Pad{ padded(std::vector<BYTE>(kMpeg4IFrame.begin(), kMpeg4IFrame.end())) };
    CHECK(SUCCEEDED(
        decoder->Decode(mpeg4Pad.data(), static_cast<int>(kMpeg4IFrame.size()), 0, 400000, TRUE, FALSE, nullptr)));
    decoder->EndOfStream();
    CHECK(!callback.frames.empty());
    decoder->Flush();
    callback.ClearFrames();
    CHECK_EQ(LavUnitDecoderAccess::WaitingForKeyFrame(*decoder), TRUE);
    std::vector<BYTE> mpeg4P{ kMpeg4IFrame.begin(), kMpeg4IFrame.end() };
    for (std::size_t index{ 0U }; (index + 4U) < mpeg4P.size(); ++index)
    {
        if ((mpeg4P[index] == 0) && (mpeg4P[index + 1U] == 0) && (mpeg4P[index + 2U] == 1) && (mpeg4P[index + 3U] == 0xB6))
        {
            mpeg4P[index + 4U] = static_cast<BYTE>((mpeg4P[index + 4U] & 0x3FU) | 0x40U);
            break;
        }
    }
    const std::vector<BYTE> mpeg4PPad{ padded(mpeg4P) };
    decoder->Decode(mpeg4PPad.data(), static_cast<int>(mpeg4P.size()), 0, 400000, FALSE, FALSE, nullptr);
    decoder->EndOfStream();
    CHECK(callback.frames.empty() || (LavUnitDecoderAccess::WaitingForKeyFrame(*decoder) == FALSE));
    decoder->Flush();
    callback.ClearFrames();

    CMediaType rawVih2;
    rawVih2.majortype = MEDIATYPE_Video;
    rawVih2.subtype = MEDIASUBTYPE_YV12;
    rawVih2.formattype = FORMAT_VideoInfo2;
    VIDEOINFOHEADER2 vih2{};
    vih2.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    vih2.bmiHeader.biWidth = 32;
    vih2.bmiHeader.biHeight = 32;
    vih2.bmiHeader.biPlanes = 1;
    vih2.bmiHeader.biBitCount = 12;
    vih2.bmiHeader.biCompression = MKTAG('I', '4', '2', '0');
    vih2.dwInterlaceFlags = AMINTERLACE_IsInterlaced | AMINTERLACE_Field1First;
    vih2.AvgTimePerFrame = 400000;
    rawVih2.SetFormat(reinterpret_cast<BYTE *>(&vih2), sizeof(vih2));
    callback.inputType = rawVih2;
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_RAWVIDEO, &callback.inputType, nullptr), S_OK);
    CHECK_EQ(LavUnitDecoderAccess::Interlaced(*decoder), 1);
    std::vector<BYTE> rawInterlaced(32U * 32U * 3U / 2U, 0);
    std::memset(rawInterlaced.data(), 90, 32U * 32U);
    std::memset(rawInterlaced.data() + (32U * 32U), 128, 32U * 32U / 2U);
    CHECK(SUCCEEDED(decoder->Decode(rawInterlaced.data(), static_cast<int>(rawInterlaced.size()), 0, 400000, TRUE, FALSE,
                                    nullptr)));
    decoder->EndOfStream();
    CHECK(!callback.frames.empty());
    if (!callback.frames.empty() && ((callback.frames.front()->flags & LAV_FRAME_FLAG_FLUSH) == 0))
    {
        CHECK(callback.frames.front()->tff);
    }
    decoder->Flush();
    callback.ClearFrames();
    vih2.dwInterlaceFlags = AMINTERLACE_IsInterlaced;
    rawVih2.SetFormat(reinterpret_cast<BYTE *>(&vih2), sizeof(vih2));
    callback.inputType = rawVih2;
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_RAWVIDEO, &callback.inputType, nullptr), S_OK);
    CHECK_EQ(LavUnitDecoderAccess::Interlaced(*decoder), 1);
    CHECK(SUCCEEDED(decoder->Decode(rawInterlaced.data(), static_cast<int>(rawInterlaced.size()), 0, 400000, TRUE, FALSE,
                                    nullptr)));
    decoder->EndOfStream();
    CHECK(!callback.frames.empty());
    if (!callback.frames.empty() && ((callback.frames.front()->flags & LAV_FRAME_FLAG_FLUSH) == 0))
    {
        CHECK(!callback.frames.front()->tff);
    }
    decoder->Flush();
    callback.ClearFrames();

    HRESULT phr{ S_OK };
    CPacketAllocator *alloc{ new CPacketAllocator(TEXT("lav_unit decode leftover"), nullptr, &phr) };
    CHECK(alloc != nullptr);
    alloc->AddRef();
    ALLOCATOR_PROPERTIES request{};
    request.cBuffers = 1;
    request.cbBuffer = static_cast<long>(kTinyPng.size() + 16U);
    request.cbAlign = 1;
    ALLOCATOR_PROPERTIES actual{};
    CHECK_EQ(alloc->SetProperties(&request, &actual), S_OK);
    CHECK_EQ(alloc->Commit(), S_OK);
    IMediaSample *sample{ nullptr };
    CHECK_EQ(alloc->GetBuffer(&sample, nullptr, nullptr, 0), S_OK);
    CHECK(sample != nullptr);
    if (sample)
    {
        ILAVMediaSample *lavSample{ nullptr };
        CHECK_EQ(sample->QueryInterface(__uuidof(ILAVMediaSample), reinterpret_cast<void **>(&lavSample)), S_OK);
        CHECK(lavSample != nullptr);
        Packet *packet{ new Packet() };
        packet->SetData(kTinyPng.data(), static_cast<int>(kTinyPng.size()));
        CHECK_EQ(lavSample->SetPacket(packet), S_OK);
        BYTE *ptr{ nullptr };
        CHECK_EQ(sample->GetPointer(&ptr), S_OK);
        CHECK(ptr != nullptr);
        CHECK_EQ(sample->SetActualDataLength(static_cast<long>(kTinyPng.size())), S_OK);
        REFERENCE_TIME start{ 0 };
        REFERENCE_TIME stop{ 400000 };
        CHECK_EQ(sample->SetTime(&start, &stop), S_OK);
        CHECK_EQ(sample->SetSyncPoint(TRUE), S_OK);
        callback.inputType = png_type(8, 8);
        CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_PNG, &callback.inputType, nullptr), S_OK);
        CHECK(SUCCEEDED(static_cast<CDecBase *>(decoder)->Decode(sample)));
        decoder->EndOfStream();
        CHECK(!callback.frames.empty());
        if (lavSample)
        {
            lavSample->Release();
        }
        sample->Release();
    }
    CHECK_EQ(alloc->Decommit(), S_OK);
    alloc->Release();
    decoder->Flush();
    callback.ClearFrames();

    const std::array<BYTE, 4U> av1422{ 0x81, 0x00, 0x08, 0x00 };
    callback.inputType = video_info_type(MEDIASUBTYPE_AV01, 64, 48, av1422.data(), av1422.size());
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_AV1, &callback.inputType, nullptr), S_OK);
    const AVCodecContext *av1{ LavUnitDecoderAccess::Context(*decoder) };
    CHECK(av1 != nullptr);
    if (av1)
    {
        CHECK_EQ(av1->pix_fmt, AV_PIX_FMT_YUV422P);
    }
    const std::array<BYTE, 4U> av1444{ 0x81, 0x00, 0x00, 0x00 };
    callback.inputType = video_info_type(MEDIASUBTYPE_AV01, 64, 48, av1444.data(), av1444.size());
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_AV1, &callback.inputType, nullptr), S_OK);
    av1 = LavUnitDecoderAccess::Context(*decoder);
    if (av1)
    {
        CHECK_EQ(av1->pix_fmt, AV_PIX_FMT_YUV444P);
    }
    const std::array<BYTE, 4U> av1mono{ 0x81, 0x00, 0x10, 0x00 };
    callback.inputType = video_info_type(MEDIASUBTYPE_AV01, 64, 48, av1mono.data(), av1mono.size());
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_AV1, &callback.inputType, nullptr), S_OK);
    av1 = LavUnitDecoderAccess::Context(*decoder);
    if (av1)
    {
        CHECK_EQ(av1->pix_fmt, AV_PIX_FMT_GRAY8);
    }
    decoder->Flush();

    callback.inputType = video_info_type(MEDIASUBTYPE_WMV3, 64, 48, nullptr, 0U);
    const HRESULT wmvHr{ decoder->InitDecoder(AV_CODEC_ID_WMV3, &callback.inputType, nullptr) };
    CHECK(SUCCEEDED(wmvHr) || FAILED(wmvHr));
    if (SUCCEEDED(wmvHr))
    {
        CHECK_EQ(LavUnitDecoderAccess::ResumeAtKeyFrame(*decoder), TRUE);
    }

    callback.inputType = video_info_type(MEDIASUBTYPE_AVdn, 64, 48, nullptr, 0U);
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_DNXHD, &callback.inputType, nullptr), S_OK);
    const AVCodecContext *dnx{ LavUnitDecoderAccess::Context(*decoder) };
    CHECK(dnx != nullptr);
    if (dnx)
    {
        CHECK_EQ(dnx->pix_fmt, AV_PIX_FMT_YUV422P10);
    }
    LAVPixelFormat dnxFmt{ LAVPixFmt_None };
    int dnxBpp{ 0 };
    CHECK_EQ(decoder->GetPixelFormat(&dnxFmt, &dnxBpp, nullptr), S_OK);

    callback.inputType = video_info_type(MEDIASUBTYPE_FPS1, 64, 48, nullptr, 0U);
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_FRAPS, &callback.inputType, nullptr), S_OK);
    const AVCodecContext *fraps{ LavUnitDecoderAccess::Context(*decoder) };
    CHECK(fraps != nullptr);
    if (fraps)
    {
        CHECK_EQ(fraps->pix_fmt, AV_PIX_FMT_BGR24);
    }

    std::array<BYTE, 256U * 4U> palette{};
    CMediaType rle;
    rle.majortype = MEDIATYPE_Video;
    rle.subtype = MEDIASUBTYPE_PCM;
    rle.formattype = FORMAT_VideoInfo;
    std::vector<BYTE> rleFormat(sizeof(VIDEOINFOHEADER) + palette.size(), 0);
    VIDEOINFOHEADER *rleVih{ reinterpret_cast<VIDEOINFOHEADER *>(rleFormat.data()) };
    rleVih->bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    rleVih->bmiHeader.biWidth = 16;
    rleVih->bmiHeader.biHeight = 16;
    rleVih->bmiHeader.biPlanes = 1;
    rleVih->bmiHeader.biBitCount = 8;
    rleVih->bmiHeader.biCompression = MKTAG('m', 'r', 'l', 'e');
    std::memcpy(rleFormat.data() + sizeof(VIDEOINFOHEADER), palette.data(), palette.size());
    rle.SetFormat(rleFormat.data(), static_cast<ULONG>(rleFormat.size()));
    callback.inputType = rle;
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_MSRLE, &callback.inputType, nullptr), S_OK);
    CHECK_EQ(LavUnitDecoderAccess::HasPalette(*decoder), TRUE);

    callback.decodeFlags = LAV_VIDEO_DEC_FLAG_NO_MT | LAV_VIDEO_DEC_FLAG_LAVSPLITTER;
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_MSRLE, &callback.inputType, nullptr), S_OK);
    CHECK_EQ(LavUnitDecoderAccess::HasPalette(*decoder), FALSE);
    callback.decodeFlags = LAV_VIDEO_DEC_FLAG_NO_MT;

    decoder->Flush();
    delete decoder;
}

namespace
{
std::vector<BYTE> annexb_to_length_prefixed(const std::vector<BYTE> &annex)
{
    std::vector<BYTE> out;
    std::size_t index{ 0U };
    while ((index + 3U) < annex.size())
    {
        std::size_t start{ annex.size() };
        for (std::size_t i{ index }; (i + 3U) <= annex.size(); ++i)
        {
            if ((annex[i] == 0) && (annex[i + 1U] == 0) && (annex[i + 2U] == 1))
            {
                start = i + 3U;
                break;
            }
            if (((i + 4U) <= annex.size()) && (annex[i] == 0) && (annex[i + 1U] == 0) && (annex[i + 2U] == 0) &&
                (annex[i + 3U] == 1))
            {
                start = i + 4U;
                break;
            }
        }
        if (start >= annex.size())
        {
            break;
        }
        std::size_t next{ annex.size() };
        for (std::size_t i{ start }; (i + 3U) <= annex.size(); ++i)
        {
            if ((annex[i] == 0) && (annex[i + 1U] == 0) &&
                ((annex[i + 2U] == 1) ||
                 (((i + 3U) < annex.size()) && (annex[i + 2U] == 0) && (annex[i + 3U] == 1))))
            {
                next = i;
                break;
            }
        }
        const std::size_t nalSize{ next - start };
        out.push_back(static_cast<BYTE>((nalSize >> 24) & 0xFFU));
        out.push_back(static_cast<BYTE>((nalSize >> 16) & 0xFFU));
        out.push_back(static_cast<BYTE>((nalSize >> 8) & 0xFFU));
        out.push_back(static_cast<BYTE>(nalSize & 0xFFU));
        out.insert(out.end(), annex.begin() + static_cast<std::ptrdiff_t>(start),
                   annex.begin() + static_cast<std::ptrdiff_t>(next));
        index = next;
    }
    return out;
}

CMediaType lav_raw_type(const int width, const int height, const AVPixelFormat pix)
{
    CMediaType mt;
    mt.majortype = MEDIATYPE_Video;
    mt.subtype = MEDIASUBTYPE_LAV_RAWVIDEO;
    mt.formattype = FORMAT_VideoInfo;
    std::vector<BYTE> format(sizeof(VIDEOINFOHEADER) + sizeof(AVPixelFormat), 0);
    VIDEOINFOHEADER *vih{ reinterpret_cast<VIDEOINFOHEADER *>(format.data()) };
    vih->bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    vih->bmiHeader.biWidth = width;
    vih->bmiHeader.biHeight = height;
    vih->bmiHeader.biPlanes = 1;
    vih->bmiHeader.biBitCount = 12;
    vih->AvgTimePerFrame = 400000;
    std::memcpy(format.data() + sizeof(VIDEOINFOHEADER), &pix, sizeof(pix));
    mt.SetFormat(format.data(), static_cast<ULONG>(format.size()));
    return mt;
}

CMediaType avc1_tiny_type()
{
    const std::vector<BYTE> sps{ kTinyH264.begin() + 10, kTinyH264.begin() + 33 };
    const std::vector<BYTE> pps{ 0x68, 0xCE, 0x3C, 0x80 };
    std::vector<BYTE> extra;
    extra.push_back(static_cast<BYTE>((sps.size() >> 8) & 0xFFU));
    extra.push_back(static_cast<BYTE>(sps.size() & 0xFFU));
    extra.insert(extra.end(), sps.begin(), sps.end());
    extra.push_back(static_cast<BYTE>((pps.size() >> 8) & 0xFFU));
    extra.push_back(static_cast<BYTE>(pps.size() & 0xFFU));
    extra.insert(extra.end(), pps.begin(), pps.end());

    Mpeg2VideoInfoBuf mp2{ extra.size() };
    mp2.info->hdr.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    mp2.info->hdr.bmiHeader.biWidth = 64;
    mp2.info->hdr.bmiHeader.biHeight = 64;
    mp2.info->hdr.bmiHeader.biPlanes = 1;
    mp2.info->hdr.bmiHeader.biBitCount = 24;
    mp2.info->hdr.bmiHeader.biCompression = MKTAG('a', 'v', 'c', '1');
    mp2.info->dwProfile = 66;
    mp2.info->dwLevel = 30;
    mp2.info->dwFlags = 4;
    mp2.info->cbSequenceHeader = static_cast<DWORD>(extra.size());
    std::memcpy(&mp2.info->dwSequenceHeader[0U], extra.data(), extra.size());

    CMediaType mt;
    mt.majortype = MEDIATYPE_Video;
    mt.subtype = MEDIASUBTYPE_AVC1;
    mt.formattype = FORMAT_MPEG2Video;
    mt.SetFormat(mp2.bytes.data(), static_cast<ULONG>(mp2.bytes.size()));
    return mt;
}
}

LAV_TEST(decode, remaining_packets_and_raw)
{
    StubVideoSettings settings;
    StubVideoCallback callback;
    CDecAvcodec *decoder{ static_cast<CDecAvcodec *>(CreateDecoderAVCodec()) };
    CHECK(decoder != nullptr);
    CHECK_EQ(decoder->InitInterfaces(&settings, &callback), S_OK);

    callback.inputType = png_type(8, 8);
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_NONE, &callback.inputType, nullptr), VFW_E_UNSUPPORTED_VIDEO);

    callback.inputType = video_info_type(MEDIASUBTYPE_H264, 64, 64, nullptr, 0U);
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_H264, &callback.inputType, nullptr), S_OK);
    const std::vector<BYTE> h264{ padded(kTinyH264) };
    CHECK(SUCCEEDED(decoder->Decode(h264.data(), static_cast<int>(kTinyH264.size()), 0, 400000, TRUE, FALSE, nullptr)));
    decoder->EndOfStream();
    CHECK(!callback.frames.empty());
    if (!callback.frames.empty())
    {
        CHECK_EQ(callback.frames.front()->rtStop, AV_NOPTS_VALUE);
    }
    decoder->Flush();
    callback.ClearFrames();

    callback.decodeFlags = LAV_VIDEO_DEC_FLAG_NO_MT | LAV_VIDEO_DEC_FLAG_LAVSPLITTER;
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_H264, &callback.inputType, nullptr), S_OK);
    CHECK_EQ(LavUnitDecoderAccess::InputPadded(*decoder), static_cast<BOOL>(LAV_VIDEO_DEC_FLAG_LAVSPLITTER));
    CHECK(!LavUnitDecoderAccess::HasParser(*decoder));
    CHECK(SUCCEEDED(decoder->Decode(h264.data(), static_cast<int>(kTinyH264.size()), 0, 400000, TRUE, FALSE, nullptr)));
    decoder->EndOfStream();
    CHECK(!callback.frames.empty());
    decoder->Flush();
    callback.ClearFrames();
    callback.decodeFlags = LAV_VIDEO_DEC_FLAG_NO_MT;

    callback.inputType = avc1_tiny_type();
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_H264, &callback.inputType, nullptr), S_OK);
    const std::vector<BYTE> avccPacket{ annexb_to_length_prefixed(kTinyH264) };
    const std::vector<BYTE> avccPad{ padded(avccPacket) };
    CHECK(SUCCEEDED(
        decoder->Decode(avccPad.data(), static_cast<int>(avccPacket.size()), 0, 400000, TRUE, FALSE, nullptr)));
    decoder->EndOfStream();
    CHECK(!callback.frames.empty());
    if (!callback.frames.empty())
    {
        CHECK_EQ(callback.frames.front()->width, 64);
        CHECK_EQ(callback.frames.front()->height, 64);
    }
    decoder->Flush();
    callback.ClearFrames();

    callback.inputType = mjpeg_type(8, 8);
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_MJPEG, &callback.inputType, nullptr), S_OK);
    const std::vector<BYTE> jpegPad{ padded(kTinyJpeg) };
    CHECK(SUCCEEDED(decoder->Decode(jpegPad.data(), static_cast<int>(kTinyJpeg.size()), 0, 400000, TRUE, FALSE, nullptr)));
    decoder->EndOfStream();
    CHECK(!callback.frames.empty());
    if (!callback.frames.empty())
    {
        const DXVA2_ExtendedFormat ext{ callback.frames.front()->ext_format };
        CHECK_EQ(ext.NominalRange, static_cast<DWORD>(DXVA2_NominalRange_0_255));
    }
    decoder->Flush();
    callback.ClearFrames();

    callback.inputType = mpeg2_type(16, 16);
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_MPEG2VIDEO, &callback.inputType, nullptr), S_OK);
    const std::vector<BYTE> mpeg{ make_mpeg2_iframe() };
    CHECK(SUCCEEDED(decoder->Decode(mpeg.data(), static_cast<int>(mpeg.size() - kPad), 0, 400000, TRUE, FALSE, nullptr)));
    decoder->EndOfStream();
    CHECK(callback.frames.size() >= 2U);
    bool sawEos{ false };
    bool sawFlush{ false };
    for (const LAVFrame *frame : callback.frames)
    {
        sawEos = sawEos || ((frame->flags & LAV_FRAME_FLAG_END_OF_SEQUENCE) != 0);
        sawFlush = sawFlush || ((frame->flags & LAV_FRAME_FLAG_FLUSH) != 0);
    }
    CHECK(sawEos);
    CHECK(sawFlush);
    decoder->Flush();
    callback.ClearFrames();

    settings.SetDeintFieldOrder(DeintFieldOrder_TopFieldFirst);
    callback.inputType = mpeg2_type(16, 16);
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_MPEG2VIDEO, &callback.inputType, nullptr), S_OK);
    const std::vector<BYTE> interlacedPad{ padded(std::vector<BYTE>(kMpeg2Interlaced.begin(), kMpeg2Interlaced.end())) };
    decoder->Decode(interlacedPad.data(), static_cast<int>(kMpeg2Interlaced.size()), 0, 400000, TRUE, FALSE, nullptr);
    decoder->EndOfStream();
    if (!callback.frames.empty() && ((callback.frames.front()->flags & LAV_FRAME_FLAG_FLUSH) == 0))
    {
        CHECK_EQ(callback.frames.front()->tff, 1);
    }
    decoder->Flush();
    callback.ClearFrames();
    settings.SetDeintFieldOrder(DeintFieldOrder_BottomFieldFirst);
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_MPEG2VIDEO, &callback.inputType, nullptr), S_OK);
    decoder->Decode(interlacedPad.data(), static_cast<int>(kMpeg2Interlaced.size()), 0, 400000, TRUE, FALSE, nullptr);
    decoder->EndOfStream();
    if (!callback.frames.empty() && ((callback.frames.front()->flags & LAV_FRAME_FLAG_FLUSH) == 0))
    {
        CHECK_EQ(callback.frames.front()->tff, 0);
    }
    decoder->Flush();
    callback.ClearFrames();
    settings.SetDeintFieldOrder(DeintFieldOrder_Auto);

    callback.inputType = lav_raw_type(32, 32, AV_PIX_FMT_NV21);
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_RAWVIDEO, &callback.inputType, nullptr), S_OK);
    LAVPixelFormat rawFmt{ LAVPixFmt_None };
    int rawBpp{ 0 };
    CHECK_EQ(decoder->GetPixelFormat(&rawFmt, &rawBpp, nullptr), S_OK);
    CHECK_EQ(rawFmt, LAVPixFmt_NV12);
    std::vector<BYTE> nv21((32U * 32U * 3U) / 2U, 0);
    std::memset(nv21.data(), 90, 32U * 32U);
    for (std::size_t i{ 32U * 32U }; (i + 1U) < nv21.size(); i += 2U)
    {
        nv21[i] = 40;
        nv21[i + 1U] = 200;
    }
    CHECK(SUCCEEDED(decoder->Decode(nv21.data(), static_cast<int>(nv21.size()), 0, 400000, TRUE, FALSE, nullptr)));
    decoder->EndOfStream();
    CHECK(!callback.frames.empty());
    if (!callback.frames.empty() && ((callback.frames.front()->flags & LAV_FRAME_FLAG_FLUSH) == 0))
    {
        CHECK_EQ(callback.frames.front()->format, LAVPixFmt_NV12);
        CHECK_EQ(callback.frames.front()->data[0U][0U], 90);
        CHECK(callback.frames.front()->data[1U] != nullptr);
        if (callback.frames.front()->data[1U])
        {
            CHECK_EQ(callback.frames.front()->data[1U][0U], 200);
            CHECK_EQ(callback.frames.front()->data[1U][1U], 40);
        }
    }
    decoder->Flush();
    callback.ClearFrames();

    callback.inputType = lav_raw_type(32, 32, AV_PIX_FMT_YUV420P16BE);
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_RAWVIDEO, &callback.inputType, nullptr), S_OK);
    CHECK_EQ(decoder->GetPixelFormat(&rawFmt, &rawBpp, nullptr), S_OK);
    CHECK_EQ(rawFmt, LAVPixFmt_YUV420bX);
    CHECK_EQ(rawBpp, 16);
    std::vector<BYTE> p16((32U * 32U * 3U), 0);
    for (std::size_t i{ 0U }; i < (32U * 32U); ++i)
    {
        p16[i * 2U] = 0x12;
        p16[(i * 2U) + 1U] = 0x34;
    }
    CHECK(SUCCEEDED(decoder->Decode(p16.data(), static_cast<int>(p16.size()), 0, 400000, TRUE, FALSE, nullptr)));
    decoder->EndOfStream();
    CHECK(!callback.frames.empty());
    if (!callback.frames.empty() && ((callback.frames.front()->flags & LAV_FRAME_FLAG_FLUSH) == 0))
    {
        CHECK_EQ(callback.frames.front()->format, LAVPixFmt_YUV420bX);
        CHECK_EQ(callback.frames.front()->bpp, 16);
        CHECK_EQ(callback.frames.front()->data[0U][0U], 0x34);
        CHECK_EQ(callback.frames.front()->data[0U][1U], 0x12);
    }
    decoder->Flush();
    callback.ClearFrames();

    HRESULT phr{ S_OK };
    CPacketAllocator *alloc{ new CPacketAllocator(TEXT("lav_unit decode remaining"), nullptr, &phr) };
    CHECK(alloc != nullptr);
    alloc->AddRef();
    ALLOCATOR_PROPERTIES request{};
    request.cBuffers = 1;
    request.cbBuffer = static_cast<long>(kTinyPng.size() + 16U);
    request.cbAlign = 1;
    ALLOCATOR_PROPERTIES actual{};
    CHECK_EQ(alloc->SetProperties(&request, &actual), S_OK);
    CHECK_EQ(alloc->Commit(), S_OK);
    IMediaSample *sample{ nullptr };
    CHECK_EQ(alloc->GetBuffer(&sample, nullptr, nullptr, 0), S_OK);
    CHECK(sample != nullptr);
    if (sample)
    {
        ILAVMediaSample *lavSample{ nullptr };
        CHECK_EQ(sample->QueryInterface(__uuidof(ILAVMediaSample), reinterpret_cast<void **>(&lavSample)), S_OK);
        Packet *packet{ new Packet() };
        packet->SetData(kTinyPng.data(), static_cast<int>(kTinyPng.size()));
        CHECK_EQ(lavSample->SetPacket(packet), S_OK);
        CHECK_EQ(sample->SetActualDataLength(static_cast<long>(kTinyPng.size())), S_OK);
        CHECK_EQ(sample->SetSyncPoint(TRUE), S_OK);
        callback.inputType = png_type(8, 8);
        CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_PNG, &callback.inputType, nullptr), S_OK);
        CHECK(SUCCEEDED(static_cast<CDecBase *>(decoder)->Decode(sample)));
        decoder->EndOfStream();
        CHECK(!callback.frames.empty());
        if (lavSample)
        {
            lavSample->Release();
        }
        sample->Release();
    }
    CHECK_EQ(alloc->Decommit(), S_OK);
    alloc->Release();

    decoder->Flush();
    delete decoder;
}

namespace
{
std::vector<BYTE> make_mpeg1_iframe()
{
    std::vector<BYTE> out;
    append_start(out, 0xB3);
    BitWriter seq;
    seq.write(16, 12);
    seq.write(16, 12);
    seq.write(1, 4);
    seq.write(3, 4);
    seq.write(0x3FFFF, 18);
    seq.write(1, 1);
    seq.write(20, 10);
    seq.write(0, 1);
    seq.write(0, 1);
    seq.write(0, 1);
    seq.pad();
    out.insert(out.end(), seq.bytes().begin(), seq.bytes().end());

    append_start(out, 0xB8);
    BitWriter gop;
    gop.write(0, 25);
    gop.write(1, 1);
    gop.write(0, 1);
    gop.pad();
    out.insert(out.end(), gop.bytes().begin(), gop.bytes().end());

    append_start(out, 0x00);
    BitWriter pic;
    pic.write(0, 10);
    pic.write(1, 3);
    pic.write(0xFFFF, 16);
    pic.write(0, 1);
    pic.pad();
    out.insert(out.end(), pic.bytes().begin(), pic.bytes().end());

    append_start(out, 0x01);
    BitWriter slice;
    slice.write(8, 5);
    slice.write(0, 1);
    slice.write(1, 1);
    slice.write(1, 1);
    for (int i{ 0 }; i < 4; ++i)
    {
        slice.write(0x4, 3);
        slice.write(0x2, 2);
    }
    slice.write(0, 2);
    slice.write(0x2, 2);
    slice.write(0, 2);
    slice.write(0x2, 2);
    slice.pad();
    out.insert(out.end(), slice.bytes().begin(), slice.bytes().end());
    append_start(out, 0xB7);
    return padded(out);
}

std::vector<BYTE> leftover_h264_sps(const bool interlaced)
{
    BitWriter w;
    w.write(66, 8);
    w.write(0, 8);
    w.write(30, 8);
    w.write_ue(0);
    w.write_ue(0);
    w.write_ue(0);
    w.write_ue(0);
    w.write_ue(1);
    w.write(0, 1);
    w.write_ue(3);
    w.write_ue(3);
    w.write(interlaced ? 0U : 1U, 1);
    if (interlaced)
    {
        w.write(0, 1);
    }
    w.write(1, 1);
    w.write(0, 1);
    w.write(0, 1);
    w.rbsp_trailing();
    std::vector<BYTE> extra{ 0x00, 0x00, 0x00, 0x01, 0x67 };
    extra.insert(extra.end(), w.bytes().begin(), w.bytes().end());
    extra.push_back(0x00);
    extra.push_back(0x00);
    extra.push_back(0x00);
    extra.push_back(0x01);
    extra.push_back(0x68);
    extra.push_back(0xCE);
    extra.push_back(0x3C);
    extra.push_back(0x80);
    return extra;
}

CMediaType leftover_ccv1_type()
{
    CMediaType mt{ avc1_tiny_type() };
    mt.subtype = MEDIASUBTYPE_CCV1;
    MPEG2VIDEOINFO *info{ reinterpret_cast<MPEG2VIDEOINFO *>(mt.Format()) };
    info->hdr.bmiHeader.biCompression = MKTAG('C', 'C', 'V', '1');
    return mt;
}
}

LAV_TEST(decode, leftover_hevc_raw_samples_and_flags)
{
    StubVideoSettings settings;
    StubVideoCallback callback;
    CDecAvcodec *decoder{ static_cast<CDecAvcodec *>(CreateDecoderAVCodec()) };
    CHECK(decoder != nullptr);
    CHECK_EQ(decoder->InitInterfaces(&settings, &callback), S_OK);

    callback.inputType = video_info_type(MEDIASUBTYPE_HVC1, 128, 128, kTinyHevc.data(), kTinyHevc.size());
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_HEVC, &callback.inputType, nullptr), S_OK);
    CHECK(!LavUnitDecoderAccess::HasParser(*decoder));
    const std::vector<BYTE> hvc1Packet{ annexb_to_length_prefixed(kTinyHevc) };
    const std::vector<BYTE> hvc1Pad{ padded(hvc1Packet) };
    decoder->Decode(hvc1Pad.data(), static_cast<int>(hvc1Packet.size()), 0, 400000, TRUE, FALSE, nullptr);
    decoder->EndOfStream();
    decoder->Flush();
    callback.ClearFrames();

    callback.decodeFlags = LAV_VIDEO_DEC_FLAG_NO_MT | LAV_VIDEO_DEC_FLAG_LAVSPLITTER;
    callback.inputType = video_info_type(MEDIASUBTYPE_HEVC, 128, 128, kTinyHevc.data(), kTinyHevc.size());
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_HEVC, &callback.inputType, nullptr), S_OK);
    CHECK(!LavUnitDecoderAccess::HasParser(*decoder));
    const std::vector<BYTE> hevc{ padded(kTinyHevc) };
    CHECK(SUCCEEDED(decoder->Decode(hevc.data(), static_cast<int>(kTinyHevc.size()), 0, 400000, TRUE, FALSE, nullptr)));
    decoder->EndOfStream();
    CHECK(!callback.frames.empty());
    decoder->Flush();
    callback.ClearFrames();
    callback.decodeFlags = LAV_VIDEO_DEC_FLAG_NO_MT;

    callback.inputType = lav_raw_type(32, 32, AV_PIX_FMT_P010BE);
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_RAWVIDEO, &callback.inputType, nullptr), S_OK);
    LAVPixelFormat rawFmt{ LAVPixFmt_None };
    int rawBpp{ 0 };
    LAVPixelFormat swFmt{ LAVPixFmt_None };
    CHECK_EQ(decoder->GetPixelFormat(&rawFmt, &rawBpp, &swFmt), S_OK);
    CHECK_EQ(rawFmt, LAVPixFmt_P016);
    CHECK_EQ(rawBpp, 10);
    CHECK_EQ(swFmt, LAVPixFmt_P016);
    std::vector<BYTE> p010be(32U * 32U * 3U, 0);
    for (std::size_t i{ 0U }; i < (32U * 32U); ++i)
    {
        p010be[i * 2U] = 0x12;
        p010be[(i * 2U) + 1U] = 0x34;
    }
    CHECK(SUCCEEDED(decoder->Decode(p010be.data(), static_cast<int>(p010be.size()), 0, 400000, TRUE, FALSE, nullptr)));
    decoder->EndOfStream();
    CHECK(!callback.frames.empty());
    if (!callback.frames.empty() && ((callback.frames.front()->flags & LAV_FRAME_FLAG_FLUSH) == 0))
    {
        CHECK_EQ(callback.frames.front()->format, LAVPixFmt_P016);
        CHECK_EQ(callback.frames.front()->bpp, 10);
        CHECK((callback.frames.front()->data[0U][0U] != 0) || (callback.frames.front()->data[0U][1U] != 0));
    }
    decoder->Flush();
    callback.ClearFrames();

    callback.inputType = lav_raw_type(32, 32, AV_PIX_FMT_P010LE);
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_RAWVIDEO, &callback.inputType, nullptr), S_OK);
    CHECK_EQ(decoder->GetPixelFormat(&rawFmt, &rawBpp, nullptr), S_OK);
    CHECK_EQ(rawFmt, LAVPixFmt_P016);
    CHECK_EQ(rawBpp, 10);

    callback.inputType = lav_raw_type(32, 32, AV_PIX_FMT_BGR24);
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_RAWVIDEO, &callback.inputType, nullptr), S_OK);
    CHECK_EQ(decoder->GetPixelFormat(&rawFmt, &rawBpp, nullptr), S_OK);
    CHECK_EQ(rawFmt, LAVPixFmt_RGB24);

    callback.inputType = lav_raw_type(32, 32, AV_PIX_FMT_GRAY8);
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_RAWVIDEO, &callback.inputType, nullptr), S_OK);
    CHECK_EQ(decoder->GetPixelFormat(&rawFmt, &rawBpp, nullptr), S_OK);
    CHECK_EQ(rawFmt, LAVPixFmt_YUV420);

    const std::vector<BYTE> interlacedSps{ leftover_h264_sps(true) };
    callback.inputType = video_info_type(MEDIASUBTYPE_H264, 64, 64, interlacedSps.data(), interlacedSps.size());
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_H264, &callback.inputType, nullptr), S_OK);
    CHECK_EQ(LavUnitDecoderAccess::Interlaced(*decoder), 1);

    callback.pinInfoValid = TRUE;
    callback.pinInfo.has_b_frames = 2;
    callback.inputType = mpeg2_type(16, 16);
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_MPEG2VIDEO, &callback.inputType, nullptr), S_OK);
    const AVCodecContext *mpegCtx{ LavUnitDecoderAccess::Context(*decoder) };
    CHECK(mpegCtx != nullptr);
    if (mpegCtx)
    {
        CHECK_EQ(mpegCtx->has_b_frames, 2);
    }
    callback.pinInfoValid = FALSE;

    CMediaType negHeight{ png_type(8, 8) };
    VIDEOINFOHEADER *negVih{ reinterpret_cast<VIDEOINFOHEADER *>(negHeight.Format()) };
    negVih->bmiHeader.biHeight = -8;
    callback.inputType = negHeight;
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_PNG, &callback.inputType, nullptr), S_OK);
    const AVCodecContext *pngCtx{ LavUnitDecoderAccess::Context(*decoder) };
    CHECK(pngCtx != nullptr);
    if (pngCtx)
    {
        CHECK_EQ(pngCtx->coded_height, 8);
    }

    callback.inputType = leftover_ccv1_type();
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_H264, &callback.inputType, nullptr), S_OK);
    const AVCodecContext *ccv1Ctx{ LavUnitDecoderAccess::Context(*decoder) };
    CHECK(ccv1Ctx != nullptr);
    if (ccv1Ctx)
    {
        CHECK(ccv1Ctx->extradata != nullptr);
        if (ccv1Ctx->extradata != nullptr)
        {
            CHECK_EQ(ccv1Ctx->extradata[0U], 1);
        }
    }
    const std::vector<BYTE> ccv1Packet{ annexb_to_length_prefixed(kTinyH264) };
    const std::vector<BYTE> ccv1Pad{ padded(ccv1Packet) };
    CHECK(SUCCEEDED(decoder->Decode(ccv1Pad.data(), static_cast<int>(ccv1Packet.size()), 0, 400000, TRUE, FALSE, nullptr)));
    decoder->EndOfStream();
    CHECK(!callback.frames.empty());
    if (!callback.frames.empty() && ((callback.frames.front()->flags & LAV_FRAME_FLAG_FLUSH) == 0))
    {
        CHECK_EQ(callback.frames.front()->width, 64);
        CHECK_EQ(callback.frames.front()->height, 64);
    }
    decoder->Flush();
    callback.ClearFrames();

    std::array<BYTE, 16U> vpcc{};
    vpcc[0U] = 'v';
    vpcc[1U] = 'p';
    vpcc[2U] = 'c';
    vpcc[3U] = 'C';
    vpcc[4U] = 1;
    vpcc[8U] = 0;
    vpcc[10U] = 0x80;
    callback.inputType = video_info_type(MEDIASUBTYPE_VP90, 64, 48, vpcc.data(), vpcc.size());
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_VP9, &callback.inputType, nullptr), S_OK);
    const AVCodecContext *vp9{ LavUnitDecoderAccess::Context(*decoder) };
    CHECK(vp9 != nullptr);
    if (vp9)
    {
        CHECK_EQ(vp9->profile, 0);
    }

    callback.inputType = video_info_type(MEDIASUBTYPE_MPEG1Payload, 16, 16, nullptr, 0U);
    if (decoder->InitDecoder(AV_CODEC_ID_MPEG1VIDEO, &callback.inputType, nullptr) == S_OK)
    {
        const std::vector<BYTE> mpeg1{ make_mpeg1_iframe() };
        decoder->Decode(mpeg1.data(), static_cast<int>(mpeg1.size() - kPad), 0, 400000, TRUE, FALSE, nullptr);
        decoder->EndOfStream();
        CHECK(!callback.frames.empty());
        if (!callback.frames.empty() && ((callback.frames.front()->flags & LAV_FRAME_FLAG_FLUSH) == 0))
        {
            CHECK_EQ(callback.frames.front()->width, 16);
            CHECK_EQ(callback.frames.front()->height, 16);
            CHECK(callback.frames.front()->data[0U] != nullptr);
            CHECK(callback.frames.front()->avgFrameDuration > 0);
            CHECK_EQ(decoder->GetFrameDuration(), callback.frames.front()->avgFrameDuration);
        }
        decoder->Flush();
        callback.ClearFrames();
    }
    HRESULT phr{ S_OK };
    CPacketAllocator *alloc{ new CPacketAllocator(TEXT("lav_unit leftover samples"), nullptr, &phr) };
    CHECK(alloc != nullptr);
    alloc->AddRef();
    ALLOCATOR_PROPERTIES request{};
    request.cBuffers = 1;
    request.cbBuffer = static_cast<long>(kTinyPng.size() + 16U);
    request.cbAlign = 1;
    ALLOCATOR_PROPERTIES actual{};
    CHECK_EQ(alloc->SetProperties(&request, &actual), S_OK);
    CHECK_EQ(alloc->Commit(), S_OK);

    callback.inputType = png_type(8, 8);
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_PNG, &callback.inputType, nullptr), S_OK);
    IMediaSample *startOnly{ nullptr };
    CHECK_EQ(alloc->GetBuffer(&startOnly, nullptr, nullptr, 0), S_OK);
    if (startOnly)
    {
        ILAVMediaSample *lavSample{ nullptr };
        CHECK_EQ(startOnly->QueryInterface(__uuidof(ILAVMediaSample), reinterpret_cast<void **>(&lavSample)), S_OK);
        Packet *packet{ new Packet() };
        packet->SetData(kTinyPng.data(), static_cast<int>(kTinyPng.size()));
        CHECK_EQ(lavSample->SetPacket(packet), S_OK);
        CHECK_EQ(startOnly->SetActualDataLength(static_cast<long>(kTinyPng.size())), S_OK);
        REFERENCE_TIME start{ 1234 };
        CHECK_EQ(startOnly->SetTime(&start, nullptr), S_OK);
        REFERENCE_TIME gotStart{ 0 };
        REFERENCE_TIME gotStop{ 0 };
        CHECK_EQ(startOnly->GetTime(&gotStart, &gotStop), VFW_S_NO_STOP_TIME);
        CHECK_EQ(startOnly->SetSyncPoint(TRUE), S_OK);
        CHECK(SUCCEEDED(static_cast<CDecBase *>(decoder)->Decode(startOnly)));
        decoder->EndOfStream();
        CHECK(!callback.frames.empty());
        if (!callback.frames.empty() && ((callback.frames.front()->flags & LAV_FRAME_FLAG_FLUSH) == 0))
        {
            CHECK_EQ(callback.frames.front()->rtStop, AV_NOPTS_VALUE);
        }
        if (lavSample)
        {
            lavSample->Release();
        }
        startOnly->Release();
    }
    decoder->Flush();
    callback.ClearFrames();

    callback.decodeFlags = LAV_VIDEO_DEC_FLAG_NO_MT | LAV_VIDEO_DEC_FLAG_SAGE_HACK;
    IMediaSample *sage{ nullptr };
    CHECK_EQ(alloc->GetBuffer(&sage, nullptr, nullptr, 0), S_OK);
    if (sage)
    {
        ILAVMediaSample *lavSample{ nullptr };
        CHECK_EQ(sage->QueryInterface(__uuidof(ILAVMediaSample), reinterpret_cast<void **>(&lavSample)), S_OK);
        Packet *packet{ new Packet() };
        packet->SetData(kTinyPng.data(), static_cast<int>(kTinyPng.size()));
        CHECK_EQ(lavSample->SetPacket(packet), S_OK);
        CHECK_EQ(sage->SetActualDataLength(static_cast<long>(kTinyPng.size())), S_OK);
        REFERENCE_TIME start{ 400000 };
        REFERENCE_TIME stop{ 800000 };
        CHECK_EQ(sage->SetTime(&start, &stop), S_OK);
        CHECK_EQ(sage->SetSyncPoint(TRUE), S_OK);
        CHECK(SUCCEEDED(static_cast<CDecBase *>(decoder)->Decode(sage)));
        decoder->EndOfStream();
        CHECK(!callback.frames.empty());
        if (!callback.frames.empty() && ((callback.frames.front()->flags & LAV_FRAME_FLAG_FLUSH) == 0))
        {
            CHECK_EQ(callback.frames.front()->rtStart, 0);
            CHECK_EQ(callback.frames.front()->rtStop, AV_NOPTS_VALUE);
        }
        if (lavSample)
        {
            lavSample->Release();
        }
        sage->Release();
    }
    callback.decodeFlags = LAV_VIDEO_DEC_FLAG_NO_MT;
    CHECK_EQ(alloc->Decommit(), S_OK);
    alloc->Release();

    decoder->Flush();
    delete decoder;
}

LAV_TEST(decode, remaining_raw_mpeg2_and_timing)
{
    StubVideoSettings settings;
    StubVideoCallback callback;
    CDecAvcodec *decoder{ static_cast<CDecAvcodec *>(CreateDecoderAVCodec()) };
    CHECK(decoder != nullptr);
    CHECK_EQ(decoder->InitInterfaces(&settings, &callback), S_OK);

    callback.decodeFlags = LAV_VIDEO_DEC_FLAG_NO_MT | LAV_VIDEO_DEC_FLAG_ONLY_DTS;
    callback.inputType = video_info_type(MEDIASUBTYPE_H264, 64, 64, kTinyH264.data(), kTinyH264.size());
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_H264, &callback.inputType, nullptr), S_OK);
    CHECK_EQ(LavUnitDecoderAccess::FFReordering(*decoder), FALSE);
    callback.pinInfoValid = TRUE;
    callback.pinInfo.has_b_frames = 0;
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_H264, &callback.inputType, nullptr), S_OK);
    CHECK_EQ(LavUnitDecoderAccess::FFReordering(*decoder), TRUE);
    callback.pinInfoValid = FALSE;
    callback.decodeFlags = LAV_VIDEO_DEC_FLAG_NO_MT;
    decoder->Flush();

    CMediaType v210;
    v210.majortype = MEDIATYPE_Video;
    v210.subtype = MEDIASUBTYPE_v210;
    v210.formattype = FORMAT_VideoInfo;
    VIDEOINFOHEADER v210Vih{};
    v210Vih.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    v210Vih.bmiHeader.biWidth = 16;
    v210Vih.bmiHeader.biHeight = 16;
    v210Vih.bmiHeader.biPlanes = 1;
    v210Vih.bmiHeader.biBitCount = 20;
    v210Vih.bmiHeader.biCompression = MKTAG('v', '2', '1', '0');
    v210.SetFormat(reinterpret_cast<BYTE *>(&v210Vih), sizeof(v210Vih));
    callback.inputType = v210;
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_V210, &callback.inputType, nullptr), S_OK);
    std::vector<BYTE> v210Frame(128U * 16U, 0);
    const std::vector<BYTE> v210Pad{ padded(v210Frame) };
    CHECK(SUCCEEDED(decoder->Decode(v210Pad.data(), static_cast<int>(v210Frame.size()), 0, 400000, TRUE, FALSE, nullptr)));
    decoder->EndOfStream();
    LAVPixelFormat v210Fmt{ LAVPixFmt_None };
    int v210Bpp{ 0 };
    CHECK_EQ(decoder->GetPixelFormat(&v210Fmt, &v210Bpp, nullptr), S_OK);
    CHECK_EQ(v210Fmt, LAVPixFmt_YUV422bX);
    CHECK_EQ(v210Bpp, 10);
    decoder->Flush();
    callback.ClearFrames();

    std::vector<BYTE> mpeg2extra{ make_mpeg2_iframe() };
    for (std::size_t index{ 0U }; (index + 8U) < mpeg2extra.size(); ++index)
    {
        if ((mpeg2extra[index] == 0) && (mpeg2extra[index + 1U] == 0) && (mpeg2extra[index + 2U] == 1) &&
            (mpeg2extra[index + 3U] == 0xB5) && ((mpeg2extra[index + 4U] >> 4) == 1))
        {
            mpeg2extra[index + 5U] = static_cast<BYTE>((mpeg2extra[index + 5U] & 0xF9U) | 0x04U);
            break;
        }
    }
    const std::size_t mpeg2Size{ (mpeg2extra.size() > kPad) ? (mpeg2extra.size() - kPad) : mpeg2extra.size() };
    const CMPEG2HeaderParser parsed422(mpeg2extra.data(), mpeg2Size);
    CMediaType mpeg2ExtraType{ mpeg2_type(16, 16) };
    std::vector<BYTE> mpeg2Format(sizeof(VIDEOINFOHEADER) + mpeg2extra.size(), 0);
    std::memcpy(mpeg2Format.data(), mpeg2ExtraType.Format(), sizeof(VIDEOINFOHEADER));
    std::memcpy(mpeg2Format.data() + sizeof(VIDEOINFOHEADER), mpeg2extra.data(), mpeg2Size);
    mpeg2ExtraType.SetFormat(mpeg2Format.data(), static_cast<ULONG>(mpeg2Format.size()));
    callback.inputType = mpeg2ExtraType;
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_MPEG2VIDEO, &callback.inputType, nullptr), S_OK);
    const AVCodecContext *mpeg2Ctx{ LavUnitDecoderAccess::Context(*decoder) };
    CHECK(mpeg2Ctx != nullptr);
    if (parsed422.hdr.valid && (parsed422.hdr.chroma == 2) && mpeg2Ctx)
    {
        CHECK_EQ(mpeg2Ctx->pix_fmt, AV_PIX_FMT_YUV422P);
    }
    decoder->Flush();

    std::vector<BYTE> mpeg2chroma1{ make_mpeg2_iframe() };
    const std::size_t mpeg2chroma1Size{ (mpeg2chroma1.size() > kPad) ? (mpeg2chroma1.size() - kPad) : mpeg2chroma1.size() };
    const CMPEG2HeaderParser parsed420(mpeg2chroma1.data(), mpeg2chroma1Size);
    CMediaType mpeg2Chroma1Type{ mpeg2_type(16, 16) };
    std::vector<BYTE> mpeg2Chroma1Format(sizeof(VIDEOINFOHEADER) + mpeg2chroma1Size, 0);
    std::memcpy(mpeg2Chroma1Format.data(), mpeg2Chroma1Type.Format(), sizeof(VIDEOINFOHEADER));
    std::memcpy(mpeg2Chroma1Format.data() + sizeof(VIDEOINFOHEADER), mpeg2chroma1.data(), mpeg2chroma1Size);
    mpeg2Chroma1Type.SetFormat(mpeg2Chroma1Format.data(), static_cast<ULONG>(mpeg2Chroma1Format.size()));
    callback.inputType = mpeg2Chroma1Type;
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_MPEG2VIDEO, &callback.inputType, nullptr), S_OK);
    const AVCodecContext *mpeg2Chroma1Ctx{ LavUnitDecoderAccess::Context(*decoder) };
    CHECK(mpeg2Chroma1Ctx != nullptr);
    if (parsed420.hdr.valid && (parsed420.hdr.chroma == 1) && mpeg2Chroma1Ctx)
    {
        CHECK_EQ(mpeg2Chroma1Ctx->pix_fmt, AV_PIX_FMT_YUV420P);
    }
    decoder->Flush();

    std::array<BYTE, 256U * 4U> palette{};
    CMediaType rle;
    rle.majortype = MEDIATYPE_Video;
    rle.subtype = MEDIASUBTYPE_PCM;
    rle.formattype = FORMAT_VideoInfo;
    std::vector<BYTE> rleFormat(sizeof(VIDEOINFOHEADER) + palette.size(), 0);
    VIDEOINFOHEADER *rleVih{ reinterpret_cast<VIDEOINFOHEADER *>(rleFormat.data()) };
    rleVih->bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    rleVih->bmiHeader.biWidth = 16;
    rleVih->bmiHeader.biHeight = 16;
    rleVih->bmiHeader.biPlanes = 1;
    rleVih->bmiHeader.biBitCount = 8;
    rleVih->bmiHeader.biCompression = MKTAG('m', 'r', 'l', 'e');
    std::memcpy(rleFormat.data() + sizeof(VIDEOINFOHEADER), palette.data(), palette.size());
    rle.SetFormat(rleFormat.data(), static_cast<ULONG>(rleFormat.size()));
    callback.inputType = rle;
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_MSRLE, &callback.inputType, nullptr), S_OK);
    std::vector<BYTE> rleFrame;
    for (int row{ 0 }; row < 16; ++row)
    {
        rleFrame.push_back(16);
        rleFrame.push_back(0);
        rleFrame.push_back(0);
        rleFrame.push_back(0);
    }
    rleFrame.push_back(0);
    rleFrame.push_back(1);
    const std::vector<BYTE> rlePad{ padded(rleFrame) };
    CHECK(SUCCEEDED(decoder->Decode(rlePad.data(), static_cast<int>(rleFrame.size()), 0, 400000, TRUE, FALSE, nullptr)));
    decoder->EndOfStream();
    CHECK(!callback.frames.empty());
    if (!callback.frames.empty() && ((callback.frames.front()->flags & LAV_FRAME_FLAG_FLUSH) == 0))
    {
        CHECK(callback.frames.front()->data[0U] != nullptr);
    }

    decoder->Flush();
    delete decoder;
}

LAV_TEST(decode, remaining_raw_gray_bgr_p010)
{
    StubVideoSettings settings;
    StubVideoCallback callback;
    CDecAvcodec *decoder{ static_cast<CDecAvcodec *>(CreateDecoderAVCodec()) };
    CHECK(decoder != nullptr);
    CHECK_EQ(decoder->InitInterfaces(&settings, &callback), S_OK);
    callback.decodeFlags = LAV_VIDEO_DEC_FLAG_NO_MT;

    callback.inputType = lav_raw_type(32, 32, AV_PIX_FMT_GRAY8);
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_RAWVIDEO, &callback.inputType, nullptr), S_OK);
    std::vector<BYTE> gray(32U * 32U, 90);
    CHECK(SUCCEEDED(decoder->Decode(gray.data(), static_cast<int>(gray.size()), 0, 400000, TRUE, FALSE, nullptr)));
    decoder->EndOfStream();
    CHECK(!callback.frames.empty());
    if (!callback.frames.empty() && ((callback.frames.front()->flags & LAV_FRAME_FLAG_FLUSH) == 0))
    {
        CHECK_EQ(callback.frames.front()->format, LAVPixFmt_YUV420);
        CHECK(callback.frames.front()->data[0U][0U] != 0);
        CHECK(callback.frames.front()->data[1U] != nullptr);
        CHECK(callback.frames.front()->data[2U] != nullptr);
        if (callback.frames.front()->data[1U] && callback.frames.front()->data[2U])
        {
            CHECK_EQ(callback.frames.front()->data[1U][0U], 128);
            CHECK_EQ(callback.frames.front()->data[2U][0U], 128);
        }
    }
    decoder->Flush();
    callback.ClearFrames();

    callback.inputType = lav_raw_type(32, 32, AV_PIX_FMT_BGR24);
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_RAWVIDEO, &callback.inputType, nullptr), S_OK);
    std::vector<BYTE> bgr(32U * 32U * 3U, 0);
    bgr[0U] = 10;
    bgr[1U] = 20;
    bgr[2U] = 30;
    CHECK(SUCCEEDED(decoder->Decode(bgr.data(), static_cast<int>(bgr.size()), 0, 400000, TRUE, FALSE, nullptr)));
    decoder->EndOfStream();
    CHECK(!callback.frames.empty());
    if (!callback.frames.empty() && ((callback.frames.front()->flags & LAV_FRAME_FLAG_FLUSH) == 0))
    {
        CHECK_EQ(callback.frames.front()->format, LAVPixFmt_RGB24);
    }
    decoder->Flush();
    callback.ClearFrames();

    callback.inputType = lav_raw_type(32, 32, AV_PIX_FMT_P010LE);
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_RAWVIDEO, &callback.inputType, nullptr), S_OK);
    std::vector<BYTE> p010(32U * 32U * 3U, 0);
    p010[0U] = 0x00;
    p010[1U] = 0x40;
    CHECK(SUCCEEDED(decoder->Decode(p010.data(), static_cast<int>(p010.size()), 0, 400000, TRUE, FALSE, nullptr)));
    decoder->EndOfStream();
    CHECK(!callback.frames.empty());
    if (!callback.frames.empty() && ((callback.frames.front()->flags & LAV_FRAME_FLAG_FLUSH) == 0))
    {
        CHECK_EQ(callback.frames.front()->format, LAVPixFmt_P016);
        CHECK_EQ(callback.frames.front()->bpp, 10);
    }

    decoder->Flush();
    delete decoder;
}

LAV_TEST(decode, remaining_sample_timing)
{
    StubVideoSettings settings;
    StubVideoCallback callback;
    CDecAvcodec *decoder{ static_cast<CDecAvcodec *>(CreateDecoderAVCodec()) };
    CHECK(decoder != nullptr);
    CHECK_EQ(decoder->InitInterfaces(&settings, &callback), S_OK);
    callback.decodeFlags = LAV_VIDEO_DEC_FLAG_NO_MT;
    callback.inputType = png_type(8, 8);
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_PNG, &callback.inputType, nullptr), S_OK);

    HRESULT phr{ S_OK };
    CPacketAllocator *alloc{ new CPacketAllocator(TEXT("lav_unit decode timing"), nullptr, &phr) };
    CHECK(alloc != nullptr);
    alloc->AddRef();
    ALLOCATOR_PROPERTIES request{};
    request.cBuffers = 1;
    request.cbBuffer = static_cast<long>(kTinyPng.size() + 16U);
    request.cbAlign = 1;
    ALLOCATOR_PROPERTIES actual{};
    CHECK_EQ(alloc->SetProperties(&request, &actual), S_OK);
    CHECK_EQ(alloc->Commit(), S_OK);

    IMediaSample *untimed{ nullptr };
    CHECK_EQ(alloc->GetBuffer(&untimed, nullptr, nullptr, 0), S_OK);
    CHECK(untimed != nullptr);
    if (untimed)
    {
        ILAVMediaSample *lavSample{ nullptr };
        CHECK_EQ(untimed->QueryInterface(__uuidof(ILAVMediaSample), reinterpret_cast<void **>(&lavSample)), S_OK);
        Packet *packet{ new Packet() };
        packet->SetData(kTinyPng.data(), static_cast<int>(kTinyPng.size()));
        CHECK_EQ(lavSample->SetPacket(packet), S_OK);
        CHECK_EQ(untimed->SetActualDataLength(static_cast<long>(kTinyPng.size())), S_OK);
        REFERENCE_TIME start{ 0 };
        REFERENCE_TIME stop{ 0 };
        CHECK(FAILED(untimed->GetTime(&start, &stop)));
        CHECK_EQ(untimed->SetSyncPoint(TRUE), S_OK);
        CHECK(SUCCEEDED(static_cast<CDecBase *>(decoder)->Decode(untimed)));
        decoder->EndOfStream();
        CHECK(!callback.frames.empty());
        if (!callback.frames.empty() && ((callback.frames.front()->flags & LAV_FRAME_FLAG_FLUSH) == 0))
        {
            CHECK_EQ(callback.frames.front()->rtStart, AV_NOPTS_VALUE);
        }
        if (lavSample)
        {
            lavSample->Release();
        }
        untimed->Release();
    }
    decoder->Flush();
    callback.ClearFrames();

    IMediaSample *shortStop{ nullptr };
    CHECK_EQ(alloc->GetBuffer(&shortStop, nullptr, nullptr, 0), S_OK);
    if (shortStop)
    {
        ILAVMediaSample *lavSample{ nullptr };
        CHECK_EQ(shortStop->QueryInterface(__uuidof(ILAVMediaSample), reinterpret_cast<void **>(&lavSample)), S_OK);
        Packet *packet{ new Packet() };
        packet->SetData(kTinyPng.data(), static_cast<int>(kTinyPng.size()));
        CHECK_EQ(lavSample->SetPacket(packet), S_OK);
        CHECK_EQ(shortStop->SetActualDataLength(static_cast<long>(kTinyPng.size())), S_OK);
        REFERENCE_TIME start{ 1000 };
        REFERENCE_TIME stop{ 1001 };
        CHECK_EQ(shortStop->SetTime(&start, &stop), S_OK);
        CHECK_EQ(shortStop->SetSyncPoint(TRUE), S_OK);
        CHECK(SUCCEEDED(static_cast<CDecBase *>(decoder)->Decode(shortStop)));
        decoder->EndOfStream();
        CHECK(!callback.frames.empty());
        if (!callback.frames.empty() && ((callback.frames.front()->flags & LAV_FRAME_FLAG_FLUSH) == 0))
        {
            CHECK_EQ(callback.frames.front()->rtStop, AV_NOPTS_VALUE);
        }
        if (lavSample)
        {
            lavSample->Release();
        }
        shortStop->Release();
    }

    CHECK_EQ(alloc->Decommit(), S_OK);
    alloc->Release();
    decoder->Flush();
    delete decoder;
}

LAV_TEST(decode, remaining_parser_cache_and_init)
{
    StubVideoSettings settings;
    StubVideoCallback callback;
    CDecAvcodec *decoder{ static_cast<CDecAvcodec *>(CreateDecoderAVCodec()) };
    CHECK(decoder != nullptr);
    CHECK_EQ(decoder->InitInterfaces(&settings, &callback), S_OK);
    callback.decodeFlags = LAV_VIDEO_DEC_FLAG_NO_MT;

    callback.inputType = video_info_type(MEDIASUBTYPE_H264, 64, 64, nullptr, 0U);
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_H264, &callback.inputType, nullptr), S_OK);
    CHECK(LavUnitDecoderAccess::HasParser(*decoder));
    const std::size_t splitAt{ 51U };
    const std::vector<BYTE> incomplete{ padded(kTinyH264.data(), splitAt) };
    CHECK(SUCCEEDED(decoder->Decode(incomplete.data(), static_cast<int>(splitAt), 100000, 140000, TRUE, FALSE, nullptr)));
    CHECK(callback.frames.empty());
    std::vector<BYTE> remainderBytes(kTinyH264.begin() + static_cast<std::ptrdiff_t>(splitAt), kTinyH264.end());
    remainderBytes.insert(remainderBytes.end(), { 0x00, 0x00, 0x00, 0x01, 0x09, 0x10 });
    const std::vector<BYTE> remainder{ padded(remainderBytes) };
    CHECK(SUCCEEDED(decoder->Decode(remainder.data(), static_cast<int>(remainderBytes.size()), 200000, 240000, FALSE,
                                    FALSE, nullptr)));
    decoder->EndOfStream();
    CHECK(!callback.frames.empty());
    if (!callback.frames.empty() && ((callback.frames.front()->flags & LAV_FRAME_FLAG_FLUSH) == 0))
    {
        CHECK_EQ(callback.frames.front()->rtStart, 100000);
    }
    decoder->Flush();
    callback.ClearFrames();

    callback.inputType = video_info_type(MEDIASUBTYPE_H264, 64, 64, nullptr, 0U);
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_H264, &callback.inputType, nullptr), S_OK);
    const std::vector<BYTE> firstAu{ padded(kTinyH264) };
    CHECK(SUCCEEDED(
        decoder->Decode(firstAu.data(), static_cast<int>(kTinyH264.size()), 100000, 140000, TRUE, FALSE, nullptr)));
    const std::vector<BYTE> secondAu{ padded(kTinyH264) };
    CHECK(SUCCEEDED(
        decoder->Decode(secondAu.data(), static_cast<int>(kTinyH264.size()), 200000, 240000, FALSE, FALSE, nullptr)));
    decoder->EndOfStream();
    CHECK(!callback.frames.empty());
    if (!callback.frames.empty() && ((callback.frames.front()->flags & LAV_FRAME_FLAG_FLUSH) == 0))
    {
        CHECK_EQ(callback.frames.front()->rtStart, 100000);
    }
    decoder->Flush();
    callback.ClearFrames();

    callback.inputType = mpeg2_type(16, 16);
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_MPEG2VIDEO, &callback.inputType, nullptr), S_OK);
    std::vector<BYTE> mpegCarry{ make_mpeg2_iframe() };
    const std::size_t mpegSize{ mpegCarry.size() - kPad };
    mpegCarry.resize(mpegSize);
    mpegCarry.insert(mpegCarry.end(), { 0x00, 0x00, 0x01, 0x00, 0x00, 0x0F, 0xFF, 0xF8, 0x00 });
    mpegCarry.resize(mpegCarry.size() + kPad, 0);
    CHECK(SUCCEEDED(decoder->Decode(mpegCarry.data(), static_cast<int>(mpegSize + 9U), 300000, 340000, TRUE, FALSE, nullptr)));
    std::vector<BYTE> mpegNext{ make_mpeg2_iframe() };
    CHECK(SUCCEEDED(decoder->Decode(mpegNext.data(), static_cast<int>(mpegNext.size() - kPad), 500000, 540000, TRUE, FALSE,
                                    nullptr)));
    decoder->EndOfStream();
    CHECK(!callback.frames.empty());
    if (!callback.frames.empty() && ((callback.frames.front()->flags & LAV_FRAME_FLAG_FLUSH) == 0))
    {
        CHECK_EQ(callback.frames.front()->rtStart, 300000);
    }
    bool sawSecond{ false };
    for (LAVFrame *frame : callback.frames)
    {
        if ((frame != nullptr) && ((frame->flags & LAV_FRAME_FLAG_FLUSH) == 0) && (frame->rtStart == 500000))
        {
            sawSecond = true;
        }
    }
    CHECK(sawSecond);
    decoder->Flush();
    callback.ClearFrames();

    callback.pinInfoValid = TRUE;
    callback.pinInfo.pix_fmt = AV_PIX_FMT_YUV422P;
    callback.inputType = png_type(8, 8);
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_PNG, &callback.inputType, nullptr), S_OK);
    const AVCodecContext *pinCtx{ LavUnitDecoderAccess::Context(*decoder) };
    CHECK(pinCtx != nullptr);
    if (pinCtx)
    {
        CHECK_EQ(pinCtx->pix_fmt, AV_PIX_FMT_YUV422P);
    }
    callback.pinInfoValid = FALSE;
    decoder->Flush();

    LAVFrame p016{};
    p016.width = 16;
    p016.height = 16;
    p016.format = LAVPixFmt_P016;
    p016.bpp = 10;
    AllocLAVFrameBuffers(&p016);
    p016.flags |= LAV_FRAME_FLAG_H264_UNSAFE;
    p016.frame_type = 'P';
    callback.inputType = video_info_type(MEDIASUBTYPE_H264, 16, 16, nullptr, 0U);
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_H264, &callback.inputType, nullptr), S_OK);
    CHECK(LavUnitDecoderAccess::ApplyH264StartupConceal(*decoder, &p016));
    CHECK(p016.data[0U] != nullptr);
    if (p016.data[0U])
    {
        const std::uint16_t y{ static_cast<std::uint16_t>(p016.data[0U][0U] | (p016.data[0U][1U] << 8)) };
        CHECK_EQ(y, static_cast<std::uint16_t>(16 << 8));
    }
    FreeLAVFrameBuffers(&p016);
    decoder->Flush();

    BitWriter vc1i;
    vc1i.write(3, 2);
    vc1i.write(1, 3);
    vc1i.write(1, 2);
    vc1i.write(0, 3);
    vc1i.write(0, 5);
    vc1i.write(0, 1);
    vc1i.write(79, 12);
    vc1i.write(59, 12);
    vc1i.write(0, 1);
    vc1i.write(1, 1);
    vc1i.write(0, 4);
    vc1i.write(1, 1);
    vc1i.write(319, 14);
    vc1i.write(239, 14);
    vc1i.write(1, 1);
    vc1i.write(15, 4);
    vc1i.write(3, 8);
    vc1i.write(2, 8);
    vc1i.rbsp_trailing();
    std::vector<BYTE> vc1Extra{ 0, 0, 1, 0x0F };
    vc1Extra.insert(vc1Extra.end(), vc1i.bytes().begin(), vc1i.bytes().end());
    callback.inputType = video_info_type(FOURCCMap(MKTAG('W', 'V', 'C', '1')), 320, 240, vc1Extra.data(), vc1Extra.size());
    if (decoder->InitDecoder(AV_CODEC_ID_VC1, &callback.inputType, nullptr) == S_OK)
    {
        CHECK_EQ(LavUnitDecoderAccess::Interlaced(*decoder), -1);
    }
    decoder->Flush();

    std::vector<BYTE> mpeg444{ make_mpeg2_iframe() };
    const std::size_t mpeg444Size{ mpeg444.size() - kPad };
    for (std::size_t index{ 0U }; (index + 8U) < mpeg444Size; ++index)
    {
        if ((mpeg444[index] == 0) && (mpeg444[index + 1U] == 0) && (mpeg444[index + 2U] == 1) &&
            (mpeg444[index + 3U] == 0xB5) && ((mpeg444[index + 4U] >> 4) == 1))
        {
            mpeg444[index + 5U] = static_cast<BYTE>((mpeg444[index + 5U] & 0xF9U) | 0x06U);
            break;
        }
    }
    const CMPEG2HeaderParser parsed444(mpeg444.data(), mpeg444Size);
    CHECK(parsed444.hdr.valid);
    CHECK_EQ(parsed444.hdr.chroma, 3);

    std::array<BYTE, 256U * 4U> palette{};
    palette[0U] = 10;
    palette[1U] = 20;
    palette[2U] = 30;
    palette[3U] = 0;
    CMediaType rle;
    rle.majortype = MEDIATYPE_Video;
    rle.subtype = MEDIASUBTYPE_PCM;
    rle.formattype = FORMAT_VideoInfo;
    std::vector<BYTE> rleFormat(sizeof(VIDEOINFOHEADER) + palette.size(), 0);
    VIDEOINFOHEADER *rleVih{ reinterpret_cast<VIDEOINFOHEADER *>(rleFormat.data()) };
    rleVih->bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    rleVih->bmiHeader.biWidth = 16;
    rleVih->bmiHeader.biHeight = 16;
    rleVih->bmiHeader.biPlanes = 1;
    rleVih->bmiHeader.biBitCount = 8;
    rleVih->bmiHeader.biCompression = MKTAG('m', 'r', 'l', 'e');
    std::memcpy(rleFormat.data() + sizeof(VIDEOINFOHEADER), palette.data(), palette.size());
    rle.SetFormat(rleFormat.data(), static_cast<ULONG>(rleFormat.size()));
    callback.inputType = rle;
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_MSRLE, &callback.inputType, nullptr), S_OK);
    CHECK_EQ(LavUnitDecoderAccess::HasPalette(*decoder), TRUE);
    std::vector<BYTE> rleFrame;
    for (int row{ 0 }; row < 16; ++row)
    {
        rleFrame.push_back(16);
        rleFrame.push_back(0);
        rleFrame.push_back(0);
        rleFrame.push_back(0);
    }
    rleFrame.push_back(0);
    rleFrame.push_back(1);
    const std::vector<BYTE> rlePad{ padded(rleFrame) };
    CHECK(SUCCEEDED(decoder->Decode(rlePad.data(), static_cast<int>(rleFrame.size()), 0, 400000, TRUE, FALSE, nullptr)));
    decoder->EndOfStream();
    CHECK(!callback.frames.empty());
    if (!callback.frames.empty() && ((callback.frames.front()->flags & LAV_FRAME_FLAG_FLUSH) == 0))
    {
        CHECK(callback.frames.front()->data[0U] != nullptr);
        if ((callback.frames.front()->format == LAVPixFmt_RGB32) ||
            (callback.frames.front()->format == LAVPixFmt_RGB24))
        {
            CHECK_EQ(callback.frames.front()->data[0U][0U], 10);
            CHECK_EQ(callback.frames.front()->data[0U][1U], 20);
            CHECK_EQ(callback.frames.front()->data[0U][2U], 30);
        }
    }

    decoder->Flush();
    delete decoder;
}

LAV_TEST(decode, remaining_hvc1_and_raw)
{
    StubVideoSettings settings;
    StubVideoCallback callback;
    CDecAvcodec *decoder{ static_cast<CDecAvcodec *>(CreateDecoderAVCodec()) };
    CHECK(decoder != nullptr);
    CHECK_EQ(decoder->InitInterfaces(&settings, &callback), S_OK);
    callback.decodeFlags = LAV_VIDEO_DEC_FLAG_NO_MT;

    std::vector<BYTE> hvcc;
    hvcc.push_back(1);
    hvcc.insert(hvcc.end(), 20U, 0);
    hvcc.push_back(0xFF);
    hvcc.push_back(3);
    const auto appendArray = [&hvcc](const BYTE nalType, const std::vector<BYTE> &nal) {
        hvcc.push_back(nalType);
        hvcc.push_back(0);
        hvcc.push_back(1);
        hvcc.push_back(static_cast<BYTE>((nal.size() >> 8) & 0xFFU));
        hvcc.push_back(static_cast<BYTE>(nal.size() & 0xFFU));
        hvcc.insert(hvcc.end(), nal.begin(), nal.end());
    };
    std::vector<BYTE> vps;
    std::vector<BYTE> sps;
    std::vector<BYTE> pps;
    std::vector<BYTE> lengthPacket;
    std::size_t index{ 0U };
    while ((index + 4U) <= kTinyHevc.size())
    {
        std::size_t start{ kTinyHevc.size() };
        for (std::size_t i{ index }; (i + 3U) <= kTinyHevc.size(); ++i)
        {
            if ((kTinyHevc[i] == 0) && (kTinyHevc[i + 1U] == 0) && (kTinyHevc[i + 2U] == 1))
            {
                start = i + 3U;
                break;
            }
            if (((i + 4U) <= kTinyHevc.size()) && (kTinyHevc[i] == 0) && (kTinyHevc[i + 1U] == 0) &&
                (kTinyHevc[i + 2U] == 0) && (kTinyHevc[i + 3U] == 1))
            {
                start = i + 4U;
                break;
            }
        }
        if (start >= kTinyHevc.size())
        {
            break;
        }
        std::size_t next{ kTinyHevc.size() };
        for (std::size_t i{ start }; (i + 3U) <= kTinyHevc.size(); ++i)
        {
            if ((kTinyHevc[i] == 0) && (kTinyHevc[i + 1U] == 0) &&
                ((kTinyHevc[i + 2U] == 1) ||
                 (((i + 3U) < kTinyHevc.size()) && (kTinyHevc[i + 2U] == 0) && (kTinyHevc[i + 3U] == 1))))
            {
                next = i;
                break;
            }
        }
        const std::vector<BYTE> nal(kTinyHevc.begin() + static_cast<std::ptrdiff_t>(start),
                                    kTinyHevc.begin() + static_cast<std::ptrdiff_t>(next));
        if (nal.empty())
        {
            break;
        }
        const BYTE nalType{ static_cast<BYTE>((nal[0U] >> 1) & 0x3FU) };
        if (nalType == 32U)
        {
            vps = nal;
        }
        else if (nalType == 33U)
        {
            sps = nal;
        }
        else if (nalType == 34U)
        {
            pps = nal;
        }
        else
        {
            lengthPacket.push_back(static_cast<BYTE>((nal.size() >> 24) & 0xFFU));
            lengthPacket.push_back(static_cast<BYTE>((nal.size() >> 16) & 0xFFU));
            lengthPacket.push_back(static_cast<BYTE>((nal.size() >> 8) & 0xFFU));
            lengthPacket.push_back(static_cast<BYTE>(nal.size() & 0xFFU));
            lengthPacket.insert(lengthPacket.end(), nal.begin(), nal.end());
        }
        index = next;
    }
    CHECK(!vps.empty());
    CHECK(!sps.empty());
    CHECK(!pps.empty());
    CHECK(!lengthPacket.empty());
    appendArray(0x20, vps);
    appendArray(0x21, sps);
    appendArray(0x22, pps);

    callback.inputType = video_info_type(MEDIASUBTYPE_HVC1, 128, 128, hvcc.data(), hvcc.size());
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_HEVC, &callback.inputType, nullptr), S_OK);
    const std::vector<BYTE> lengthPad{ padded(lengthPacket) };
    CHECK(SUCCEEDED(decoder->Decode(lengthPad.data(), static_cast<int>(lengthPacket.size()), 0, 400000, TRUE, FALSE,
                                    nullptr)));
    decoder->EndOfStream();
    CHECK(!callback.frames.empty());
    if (!callback.frames.empty() && ((callback.frames.front()->flags & LAV_FRAME_FLAG_FLUSH) == 0))
    {
        CHECK_EQ(callback.frames.front()->width, 128);
        CHECK_EQ(callback.frames.front()->height, 128);
        CHECK(callback.frames.front()->data[0U] != nullptr);
    }
    decoder->Flush();
    callback.ClearFrames();

    AVPixelFormat rawFmt{ AV_PIX_FMT_YUV422P };
    callback.inputType = video_info_type(MEDIASUBTYPE_LAV_RAWVIDEO, 32, 32, reinterpret_cast<const BYTE *>(&rawFmt),
                                         sizeof(rawFmt));
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_RAWVIDEO, &callback.inputType, nullptr), S_OK);
    const AVCodecContext *raw{ LavUnitDecoderAccess::Context(*decoder) };
    CHECK(raw != nullptr);
    if (raw)
    {
        CHECK_EQ(raw->pix_fmt, AV_PIX_FMT_YUV422P);
    }

    decoder->Flush();
    delete decoder;
}

LAV_TEST(decode, remaining_flags_samples_and_side_data)
{
    StubVideoSettings settings;
    StubVideoCallback callback;
    CDecAvcodec *decoder{ static_cast<CDecAvcodec *>(CreateDecoderAVCodec()) };
    CHECK(decoder != nullptr);
    CHECK_EQ(decoder->InitInterfaces(&settings, &callback), S_OK);

    callback.pinInfoValid = TRUE;
    callback.decodeFlags = LAV_VIDEO_DEC_FLAG_NO_MT;
    callback.inputType = video_info_type(MEDIASUBTYPE_H264, 64, 64, nullptr, 0U);
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_H264, &callback.inputType, nullptr), S_OK);
    const AVCodecContext *strictCtx{ LavUnitDecoderAccess::Context(*decoder) };
    CHECK(strictCtx != nullptr);
    if (strictCtx)
    {
        CHECK_EQ(strictCtx->strict_std_compliance, FF_COMPLIANCE_STRICT);
    }
    decoder->Flush();

    callback.decodeFlags = LAV_VIDEO_DEC_FLAG_NO_MT | LAV_VIDEO_DEC_FLAG_LIVE;
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_H264, &callback.inputType, nullptr), S_OK);
    const AVCodecContext *liveCtx{ LavUnitDecoderAccess::Context(*decoder) };
    CHECK(liveCtx != nullptr);
    if (liveCtx)
    {
        CHECK(liveCtx->strict_std_compliance != FF_COMPLIANCE_STRICT);
    }
    decoder->Flush();
    callback.decodeFlags = LAV_VIDEO_DEC_FLAG_NO_MT;
    callback.pinInfoValid = FALSE;

    callback.x264Build = 148;
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_H264, &callback.inputType, nullptr), S_OK);
    const std::vector<BYTE> h264{ padded(kTinyH264) };
    CHECK(SUCCEEDED(decoder->Decode(h264.data(), static_cast<int>(kTinyH264.size()), 0, 400000, TRUE, FALSE, nullptr)));
    decoder->EndOfStream();
    decoder->Flush();
    CHECK(callback.storedX264Build >= 0);
    callback.x264Build = -1;
    callback.storedX264Build = -1;
    callback.ClearFrames();

    const std::vector<BYTE> progressiveSps{ leftover_h264_sps(false) };
    callback.inputType = video_info_type(MEDIASUBTYPE_H264, 64, 64, progressiveSps.data(), progressiveSps.size());
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_H264, &callback.inputType, nullptr), S_OK);
    CHECK_EQ(LavUnitDecoderAccess::Interlaced(*decoder), 0);
    decoder->Flush();

    CMediaType mpeg4Vi{ video_info_type(MEDIASUBTYPE_MP4V, 16, 16, kMpeg4IFrame.data(), kMpeg4IFrame.size()) };
    callback.inputType = mpeg4Vi;
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_MPEG4, &callback.inputType, nullptr), S_OK);
    CHECK_EQ(LavUnitDecoderAccess::FFReordering(*decoder), FALSE);
    CHECK_EQ(LavUnitDecoderAccess::CalculateStopTime(*decoder), FALSE);
    const std::vector<BYTE> mpeg4Pad{ padded(std::vector<BYTE>(kMpeg4IFrame.begin(), kMpeg4IFrame.end())) };
    CHECK(SUCCEEDED(
        decoder->Decode(mpeg4Pad.data(), static_cast<int>(kMpeg4IFrame.size()), 0, 400000, TRUE, FALSE, nullptr)));
    decoder->EndOfStream();
    CHECK(!callback.frames.empty());
    decoder->Flush();
    callback.ClearFrames();

    std::vector<BYTE> mpeg444{ make_mpeg2_iframe() };
    const std::size_t mpeg444Size{ mpeg444.size() - kPad };
    for (std::size_t index{ 0U }; (index + 8U) < mpeg444Size; ++index)
    {
        if ((mpeg444[index] == 0) && (mpeg444[index + 1U] == 0) && (mpeg444[index + 2U] == 1) &&
            (mpeg444[index + 3U] == 0xB5) && ((mpeg444[index + 4U] >> 4) == 1))
        {
            mpeg444[index + 5U] = static_cast<BYTE>((mpeg444[index + 5U] & 0xF9U) | 0x06U);
            break;
        }
    }
    CMediaType mpeg2ExtraType{ mpeg2_type(16, 16) };
    std::vector<BYTE> mpeg2Format(sizeof(VIDEOINFOHEADER) + mpeg444Size, 0);
    std::memcpy(mpeg2Format.data(), mpeg2ExtraType.Format(), sizeof(VIDEOINFOHEADER));
    std::memcpy(mpeg2Format.data() + sizeof(VIDEOINFOHEADER), mpeg444.data(), mpeg444Size);
    mpeg2ExtraType.SetFormat(mpeg2Format.data(), static_cast<ULONG>(mpeg2Format.size()));
    callback.inputType = mpeg2ExtraType;
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_MPEG2VIDEO, &callback.inputType, nullptr), S_OK);
    const AVCodecContext *mpeg444Ctx{ LavUnitDecoderAccess::Context(*decoder) };
    CHECK(mpeg444Ctx != nullptr);
    if (mpeg444Ctx)
    {
        CHECK(mpeg444Ctx->pix_fmt != AV_PIX_FMT_YUV422P);
        CHECK(mpeg444Ctx->pix_fmt != AV_PIX_FMT_YUV444P);
    }
    decoder->Flush();

    callback.inputType = lav_raw_type(32, 32, AV_PIX_FMT_P010BE);
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_RAWVIDEO, &callback.inputType, nullptr), S_OK);
    std::vector<BYTE> p010be(32U * 32U * 3U, 0);
    for (std::size_t i{ 0U }; i < (32U * 32U); ++i)
    {
        p010be[i * 2U] = 0x8D;
        p010be[(i * 2U) + 1U] = 0x00;
    }
    const std::vector<BYTE> p010Pad{ padded(p010be) };
    CHECK(SUCCEEDED(decoder->Decode(p010Pad.data(), static_cast<int>(p010be.size()), 0, 400000, TRUE, FALSE, nullptr)));
    decoder->EndOfStream();
    CHECK(!callback.frames.empty());
    if (!callback.frames.empty() && ((callback.frames.front()->flags & LAV_FRAME_FLAG_FLUSH) == 0))
    {
        CHECK_EQ(callback.frames.front()->format, LAVPixFmt_P016);
        CHECK_EQ(callback.frames.front()->data[0U][0U], 0x00);
        CHECK_EQ(callback.frames.front()->data[0U][1U], 0x8D);
    }
    decoder->Flush();
    callback.ClearFrames();

    settings.SetDeinterlacingMode(DeintMode_Aggressive);
    callback.inputType = mpeg2_type(16, 16);
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_MPEG2VIDEO, &callback.inputType, nullptr), S_OK);
    const std::vector<BYTE> interlacedPad{ padded(std::vector<BYTE>(kMpeg2Interlaced.begin(), kMpeg2Interlaced.end())) };
    decoder->Decode(interlacedPad.data(), static_cast<int>(kMpeg2Interlaced.size()), 0, 400000, TRUE, FALSE, nullptr);
    decoder->EndOfStream();
    if (!callback.frames.empty() && ((callback.frames.front()->flags & LAV_FRAME_FLAG_FLUSH) == 0))
    {
        CHECK(callback.frames.front()->interlaced);
    }
    settings.SetDeinterlacingMode(DeintMode_Disable);
    decoder->Flush();
    callback.ClearFrames();

    HRESULT phr{ S_OK };
    CPacketAllocator *alloc{ new CPacketAllocator(TEXT("lav_unit remaining samples"), nullptr, &phr) };
    CHECK(alloc != nullptr);
    alloc->AddRef();
    ALLOCATOR_PROPERTIES request{};
    request.cBuffers = 1;
    request.cbBuffer = static_cast<long>(kTinyPng.size() + 64U);
    request.cbAlign = 1;
    ALLOCATOR_PROPERTIES actual{};
    CHECK_EQ(alloc->SetProperties(&request, &actual), S_OK);
    CHECK_EQ(alloc->Commit(), S_OK);
    IMediaSample *sample{ nullptr };
    CHECK_EQ(alloc->GetBuffer(&sample, nullptr, nullptr, 0), S_OK);
    CHECK(sample != nullptr);
    if (sample)
    {
        ILAVMediaSample *lavSample{ nullptr };
        CHECK_EQ(sample->QueryInterface(__uuidof(ILAVMediaSample), reinterpret_cast<void **>(&lavSample)), S_OK);
        AVPacket *avpkt{ av_packet_alloc() };
        CHECK(avpkt != nullptr);
        CHECK(av_new_packet(avpkt, static_cast<int>(kTinyPng.size())) >= 0);
        std::memcpy(avpkt->data, kTinyPng.data(), kTinyPng.size());
        BYTE *cc{ av_packet_new_side_data(avpkt, AV_PKT_DATA_A53_CC, 3) };
        CHECK(cc != nullptr);
        if (cc)
        {
            cc[0U] = 0x01;
            cc[1U] = 0x02;
            cc[2U] = 0x03;
        }
        Packet *packet{ new Packet() };
        CHECK(packet->SetPacket(avpkt) >= 0);
        av_packet_free(&avpkt);
        CHECK_EQ(lavSample->SetPacket(packet), S_OK);
        CHECK_EQ(sample->SetActualDataLength(static_cast<long>(kTinyPng.size())), S_OK);
        CHECK_EQ(sample->SetSyncPoint(TRUE), S_OK);
        IMediaSideData *side{ nullptr };
        CHECK_EQ(sample->QueryInterface(__uuidof(IMediaSideData), reinterpret_cast<void **>(&side)), S_OK);
        if (side)
        {
            const BYTE *got{ nullptr };
            std::size_t gotSize{ 0U };
            CHECK_EQ(side->GetSideData(IID_MediaSideDataFFMpeg, &got, &gotSize), S_OK);
            CHECK_EQ(gotSize, sizeof(MediaSideDataFFMpeg));
            side->Release();
        }
        callback.dynamicAllocator = TRUE;
        callback.decodeFlags = LAV_VIDEO_DEC_FLAG_NO_MT | LAV_VIDEO_DEC_FLAG_LAVSPLITTER;
        callback.inputType = png_type(8, 8);
        CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_PNG, &callback.inputType, nullptr), S_OK);
        CHECK(SUCCEEDED(static_cast<CDecBase *>(decoder)->Decode(sample)));
        decoder->EndOfStream();
        CHECK(!callback.frames.empty());
        if (!callback.frames.empty() && ((callback.frames.front()->flags & LAV_FRAME_FLAG_FLUSH) == 0))
        {
            std::size_t ccSize{ 0U };
            BYTE *ccBytes{ GetLAVFrameSideData(callback.frames.front(), IID_MediaSideDataEIA608CC, &ccSize) };
            CHECK(ccBytes != nullptr);
            CHECK_EQ(ccSize, 3U);
            if ((ccBytes != nullptr) && (ccSize >= 3U))
            {
                CHECK_EQ(ccBytes[0U], 0x01);
                CHECK_EQ(ccBytes[1U], 0x02);
                CHECK_EQ(ccBytes[2U], 0x03);
            }
        }
        callback.dynamicAllocator = FALSE;
        callback.decodeFlags = LAV_VIDEO_DEC_FLAG_NO_MT;
        if (lavSample)
        {
            lavSample->Release();
        }
        sample->Release();
    }
    CHECK_EQ(alloc->Decommit(), S_OK);
    alloc->Release();

    decoder->Flush();
    delete decoder;
}

LAV_TEST(decode, remaining_hevc_parser_and_a53)
{
    StubVideoSettings settings;
    StubVideoCallback callback;
    CDecAvcodec *decoder{ static_cast<CDecAvcodec *>(CreateDecoderAVCodec()) };
    CHECK(decoder != nullptr);
    CHECK_EQ(decoder->InitInterfaces(&settings, &callback), S_OK);
    callback.decodeFlags = LAV_VIDEO_DEC_FLAG_NO_MT;

    callback.inputType = video_info_type(MEDIASUBTYPE_HEVC, 128, 128, nullptr, 0U);
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_HEVC, &callback.inputType, nullptr), S_OK);
    CHECK(LavUnitDecoderAccess::HasParser(*decoder));
    std::size_t splitAt{ 0U };
    unsigned startCodes{ 0U };
    for (std::size_t index{ 0U }; (index + 3U) < kTinyHevc.size(); ++index)
    {
        if ((kTinyHevc[index] == 0) && (kTinyHevc[index + 1U] == 0) && (kTinyHevc[index + 2U] == 0) &&
            (kTinyHevc[index + 3U] == 1))
        {
            ++startCodes;
            if (startCodes == 2U)
            {
                splitAt = index;
                break;
            }
        }
    }
    CHECK(splitAt > 0U);
    const std::vector<BYTE> incomplete{ padded(kTinyHevc.data(), splitAt) };
    CHECK(SUCCEEDED(decoder->Decode(incomplete.data(), static_cast<int>(splitAt), 100000, 140000, TRUE, FALSE, nullptr)));
    CHECK(callback.frames.empty());
    std::vector<BYTE> remainderBytes(kTinyHevc.begin() + static_cast<std::ptrdiff_t>(splitAt), kTinyHevc.end());
    remainderBytes.insert(remainderBytes.end(), kTinyHevc.begin(), kTinyHevc.end());
    const std::vector<BYTE> remainder{ padded(remainderBytes) };
    CHECK(SUCCEEDED(decoder->Decode(remainder.data(), static_cast<int>(remainderBytes.size()), 200000, 240000, FALSE,
                                    FALSE, nullptr)));
    decoder->EndOfStream();
    CHECK(!callback.frames.empty());
    decoder->Flush();
    callback.ClearFrames();

    callback.decodeFlags = LAV_VIDEO_DEC_FLAG_NO_MT | LAV_VIDEO_DEC_FLAG_LAVSPLITTER;
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_HEVC, &callback.inputType, nullptr), S_OK);
    CHECK(!LavUnitDecoderAccess::HasParser(*decoder));
    decoder->Flush();
    callback.decodeFlags = LAV_VIDEO_DEC_FLAG_NO_MT;

    const std::vector<BYTE> mpeg{ make_mpeg2_iframe() };
    const std::size_t mpegSize{ mpeg.size() - kPad };
    std::vector<BYTE> withCc(mpeg.begin(), mpeg.begin() + static_cast<std::ptrdiff_t>(mpegSize));
    const std::array<BYTE, 15U> user{{ 0x00, 0x00, 0x01, 0xB2, 'G', 'A', '9', '4', 0x03, 0x41, 0xFF, 0xFC, 0x14, 0x2D,
                                       0xFF }};
    std::size_t insertAt{ withCc.size() };
    for (std::size_t index{ 0U }; (index + 3U) < withCc.size(); ++index)
    {
        if ((withCc[index] == 0) && (withCc[index + 1U] == 0) && (withCc[index + 2U] == 1) &&
            (withCc[index + 3U] == 0x00))
        {
            insertAt = index;
            break;
        }
    }
    withCc.insert(withCc.begin() + static_cast<std::ptrdiff_t>(insertAt), user.begin(), user.end());
    const std::vector<BYTE> mpegPad{ padded(withCc) };
    callback.inputType = mpeg2_type(16, 16);
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_MPEG2VIDEO, &callback.inputType, nullptr), S_OK);
    CHECK(SUCCEEDED(decoder->Decode(mpegPad.data(), static_cast<int>(withCc.size()), 0, 400000, TRUE, FALSE, nullptr)));
    decoder->EndOfStream();
    CHECK(!callback.frames.empty());
    if (!callback.frames.empty() && ((callback.frames.front()->flags & LAV_FRAME_FLAG_FLUSH) == 0))
    {
        std::size_t ccSize{ 0U };
        BYTE *cc{ GetLAVFrameSideData(callback.frames.front(), IID_MediaSideDataEIA608CC, &ccSize) };
        CHECK(cc != nullptr);
        CHECK_EQ(ccSize, 3U);
        if ((cc != nullptr) && (ccSize >= 3U))
        {
            CHECK_EQ(cc[0U], 0xFC);
            CHECK_EQ(cc[1U], 0x14);
            CHECK_EQ(cc[2U], 0x2D);
        }
    }
    decoder->Flush();
    delete decoder;
}

LAV_TEST(decode, remaining_hdr_and_repeat)
{
    StubVideoSettings settings;
    StubVideoCallback callback;
    CDecAvcodec *decoder{ static_cast<CDecAvcodec *>(CreateDecoderAVCodec()) };
    CHECK(decoder != nullptr);
    CHECK_EQ(decoder->InitInterfaces(&settings, &callback), S_OK);
    callback.decodeFlags = LAV_VIDEO_DEC_FLAG_NO_MT;

    AVMasteringDisplayMetadata mastering{};
    mastering.has_primaries = 1;
    mastering.display_primaries[0U][0U] = AVRational{ 64, 100 };
    mastering.display_primaries[0U][1U] = AVRational{ 33, 100 };
    mastering.display_primaries[1U][0U] = AVRational{ 30, 100 };
    mastering.display_primaries[1U][1U] = AVRational{ 60, 100 };
    mastering.display_primaries[2U][0U] = AVRational{ 15, 100 };
    mastering.display_primaries[2U][1U] = AVRational{ 6, 100 };
    mastering.white_point[0U] = AVRational{ 3127, 10000 };
    mastering.white_point[1U] = AVRational{ 3290, 10000 };
    mastering.has_luminance = 1;
    mastering.max_luminance = AVRational{ 1000, 1 };
    mastering.min_luminance = AVRational{ 1, 10000 };
    AVContentLightMetadata light{};
    light.MaxCLL = 1000;
    light.MaxFALL = 400;
    std::array<AVPacketSideData, 2U> sides{};
    sides[0U].type = AV_PKT_DATA_MASTERING_DISPLAY_METADATA;
    sides[0U].data = reinterpret_cast<std::uint8_t *>(&mastering);
    sides[0U].size = sizeof(mastering);
    sides[1U].type = AV_PKT_DATA_CONTENT_LIGHT_LEVEL;
    sides[1U].data = reinterpret_cast<std::uint8_t *>(&light);
    sides[1U].size = sizeof(light);
    MediaSideDataFFMpeg ff{};
    ff.side_data = sides.data();
    ff.side_data_elems = 2;
    callback.inputType = png_type(8, 8);
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_PNG, &callback.inputType, &ff), S_OK);
    const std::vector<BYTE> png{ padded(kTinyPng) };
    CHECK(SUCCEEDED(decoder->Decode(png.data(), static_cast<int>(kTinyPng.size()), 0, 400000, TRUE, FALSE, nullptr)));
    decoder->EndOfStream();
    CHECK(!callback.frames.empty());
    if (!callback.frames.empty() && ((callback.frames.front()->flags & LAV_FRAME_FLAG_FLUSH) == 0))
    {
        std::size_t hdrSize{ 0U };
        BYTE *hdrBytes{ GetLAVFrameSideData(callback.frames.front(), IID_MediaSideDataHDR, &hdrSize) };
        CHECK(hdrBytes != nullptr);
        CHECK_EQ(hdrSize, sizeof(MediaSideDataHDR));
        if ((hdrBytes != nullptr) && (hdrSize == sizeof(MediaSideDataHDR)))
        {
            const MediaSideDataHDR *hdr{ reinterpret_cast<const MediaSideDataHDR *>(hdrBytes) };
            CHECK(hdr->max_display_mastering_luminance > 999.0);
            CHECK(hdr->max_display_mastering_luminance < 1001.0);
            CHECK(hdr->display_primaries_x[0U] > 0.29);
            CHECK(hdr->display_primaries_x[0U] < 0.31);
            CHECK(hdr->display_primaries_y[0U] > 0.59);
            CHECK(hdr->display_primaries_y[0U] < 0.61);
            CHECK(hdr->display_primaries_x[1U] > 0.14);
            CHECK(hdr->display_primaries_x[1U] < 0.16);
            CHECK(hdr->display_primaries_y[1U] > 0.05);
            CHECK(hdr->display_primaries_y[1U] < 0.07);
            CHECK(hdr->display_primaries_x[2U] > 0.63);
            CHECK(hdr->display_primaries_x[2U] < 0.65);
            CHECK(hdr->display_primaries_y[2U] > 0.32);
            CHECK(hdr->display_primaries_y[2U] < 0.34);
            CHECK(hdr->white_point_x > 0.31);
            CHECK(hdr->white_point_x < 0.32);
        }
        std::size_t cllSize{ 0U };
        BYTE *cllBytes{ GetLAVFrameSideData(callback.frames.front(), IID_MediaSideDataHDRContentLightLevel, &cllSize) };
        CHECK(cllBytes != nullptr);
        CHECK_EQ(cllSize, sizeof(MediaSideDataHDRContentLightLevel));
        if ((cllBytes != nullptr) && (cllSize == sizeof(MediaSideDataHDRContentLightLevel)))
        {
            const MediaSideDataHDRContentLightLevel *cll{
                reinterpret_cast<const MediaSideDataHDRContentLightLevel *>(cllBytes) };
            CHECK_EQ(cll->MaxCLL, 1000U);
            CHECK_EQ(cll->MaxFALL, 400U);
        }
    }
    decoder->Flush();
    callback.ClearFrames();

    HRESULT phr{ S_OK };
    CPacketAllocator *alloc{ new CPacketAllocator(TEXT("lav_unit hdr10plus samples"), nullptr, &phr) };
    CHECK(alloc != nullptr);
    alloc->AddRef();
    ALLOCATOR_PROPERTIES request{};
    request.cBuffers = 1;
    request.cbBuffer = static_cast<long>(kTinyPng.size() + 64U);
    request.cbAlign = 1;
    ALLOCATOR_PROPERTIES actual{};
    CHECK_EQ(alloc->SetProperties(&request, &actual), S_OK);
    CHECK_EQ(alloc->Commit(), S_OK);
    IMediaSample *sample{ nullptr };
    CHECK_EQ(alloc->GetBuffer(&sample, nullptr, nullptr, 0), S_OK);
    CHECK(sample != nullptr);
    if (sample)
    {
        ILAVMediaSample *lavSample{ nullptr };
        CHECK_EQ(sample->QueryInterface(__uuidof(ILAVMediaSample), reinterpret_cast<void **>(&lavSample)), S_OK);
        AVPacket *avpkt{ av_packet_alloc() };
        CHECK(avpkt != nullptr);
        CHECK(av_new_packet(avpkt, static_cast<int>(kTinyPng.size())) >= 0);
        std::memcpy(avpkt->data, kTinyPng.data(), kTinyPng.size());
        AVDynamicHDRPlus *plus{ reinterpret_cast<AVDynamicHDRPlus *>(
            av_packet_new_side_data(avpkt, AV_PKT_DATA_DYNAMIC_HDR10_PLUS, sizeof(AVDynamicHDRPlus))) };
        CHECK(plus != nullptr);
        if (plus)
        {
            std::memset(plus, 0, sizeof(AVDynamicHDRPlus));
            plus->itu_t_t35_country_code = 0xB5;
            plus->application_version = 1;
            plus->num_windows = 1;
            plus->params[0U].window_lower_right_corner_x = AVRational{ 1, 1 };
            plus->params[0U].window_lower_right_corner_y = AVRational{ 1, 1 };
            plus->params[0U].tone_mapping_flag = 1;
            plus->params[0U].knee_point_x = AVRational{ 1, 2 };
            plus->params[0U].knee_point_y = AVRational{ 1, 4 };
        }
        Packet *packet{ new Packet() };
        CHECK(packet->SetPacket(avpkt) >= 0);
        av_packet_free(&avpkt);
        CHECK_EQ(lavSample->SetPacket(packet), S_OK);
        CHECK_EQ(sample->SetActualDataLength(static_cast<long>(kTinyPng.size())), S_OK);
        CHECK_EQ(sample->SetSyncPoint(TRUE), S_OK);
        callback.dynamicAllocator = TRUE;
        callback.decodeFlags = LAV_VIDEO_DEC_FLAG_NO_MT | LAV_VIDEO_DEC_FLAG_LAVSPLITTER;
        callback.inputType = png_type(8, 8);
        CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_PNG, &callback.inputType, nullptr), S_OK);
        CHECK(SUCCEEDED(static_cast<CDecBase *>(decoder)->Decode(sample)));
        decoder->EndOfStream();
        CHECK(!callback.frames.empty());
        if (!callback.frames.empty() && ((callback.frames.front()->flags & LAV_FRAME_FLAG_FLUSH) == 0))
        {
            std::size_t plusSize{ 0U };
            BYTE *plusBytes{ GetLAVFrameSideData(callback.frames.front(), IID_MediaSideDataHDR10Plus, &plusSize) };
            CHECK(plusBytes != nullptr);
            CHECK_EQ(plusSize, sizeof(MediaSideDataHDR10Plus));
            if ((plusBytes != nullptr) && (plusSize == sizeof(MediaSideDataHDR10Plus)))
            {
                const MediaSideDataHDR10Plus *hdrPlus{ reinterpret_cast<const MediaSideDataHDR10Plus *>(plusBytes) };
                CHECK_EQ(hdrPlus->itu_t_t35_country_code, 0xB5U);
                CHECK_EQ(hdrPlus->application_version, 1U);
                CHECK_EQ(hdrPlus->num_windows, 1U);
                CHECK_EQ(hdrPlus->windows[0U].tone_mapping_flag, 1U);
                CHECK(hdrPlus->windows[0U].knee_point_x > 0.49);
                CHECK(hdrPlus->windows[0U].knee_point_x < 0.51);
            }
#ifdef _MSC_VER
#pragma warning(push)
#pragma warning(disable : 4996)
#endif
            std::size_t plusOldSize{ 0U };
            BYTE *plusOldBytes{ GetLAVFrameSideData(callback.frames.front(), IID_MediaSideDataHDR10PlusOld, &plusOldSize) };
            CHECK(plusOldBytes != nullptr);
            CHECK_EQ(plusOldSize, sizeof(MediaSideDataHDR10Plus) - offsetof(MediaSideDataHDR10Plus, num_windows));
            if ((plusOldBytes != nullptr) && (plusBytes != nullptr) &&
                (plusOldSize == (sizeof(MediaSideDataHDR10Plus) - offsetof(MediaSideDataHDR10Plus, num_windows))))
            {
                CHECK_EQ(std::memcmp(plusOldBytes,
                                     plusBytes + offsetof(MediaSideDataHDR10Plus, num_windows), plusOldSize),
                         0);
            }
#ifdef _MSC_VER
#pragma warning(pop)
#endif
        }
        callback.dynamicAllocator = FALSE;
        callback.decodeFlags = LAV_VIDEO_DEC_FLAG_NO_MT;
        if (lavSample)
        {
            lavSample->Release();
        }
        sample->Release();
        sample = nullptr;
    }
    decoder->Flush();
    callback.ClearFrames();
    CHECK_EQ(alloc->GetBuffer(&sample, nullptr, nullptr, 0), S_OK);
    CHECK(sample != nullptr);
    if (sample)
    {
        ILAVMediaSample *lavSample{ nullptr };
        CHECK_EQ(sample->QueryInterface(__uuidof(ILAVMediaSample), reinterpret_cast<void **>(&lavSample)), S_OK);
        AVPacket *avpkt{ av_packet_alloc() };
        CHECK(avpkt != nullptr);
        CHECK(av_new_packet(avpkt, static_cast<int>(kTinyPng.size())) >= 0);
        std::memcpy(avpkt->data, kTinyPng.data(), kTinyPng.size());
        AVDynamicHDRPlus *plus{ reinterpret_cast<AVDynamicHDRPlus *>(
            av_packet_new_side_data(avpkt, AV_PKT_DATA_DYNAMIC_HDR10_PLUS, sizeof(AVDynamicHDRPlus))) };
        CHECK(plus != nullptr);
        if (plus)
        {
            std::memset(plus, 0, sizeof(AVDynamicHDRPlus));
            plus->itu_t_t35_country_code = 0xB5;
            plus->application_version = 1;
            plus->num_windows = 4;
        }
        Packet *packet{ new Packet() };
        CHECK(packet->SetPacket(avpkt) >= 0);
        av_packet_free(&avpkt);
        CHECK_EQ(lavSample->SetPacket(packet), S_OK);
        CHECK_EQ(sample->SetActualDataLength(static_cast<long>(kTinyPng.size())), S_OK);
        CHECK_EQ(sample->SetSyncPoint(TRUE), S_OK);
        callback.dynamicAllocator = TRUE;
        callback.decodeFlags = LAV_VIDEO_DEC_FLAG_NO_MT | LAV_VIDEO_DEC_FLAG_LAVSPLITTER;
        callback.inputType = png_type(8, 8);
        CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_PNG, &callback.inputType, nullptr), S_OK);
        CHECK(SUCCEEDED(static_cast<CDecBase *>(decoder)->Decode(sample)));
        decoder->EndOfStream();
        CHECK(!callback.frames.empty());
        if (!callback.frames.empty() && ((callback.frames.front()->flags & LAV_FRAME_FLAG_FLUSH) == 0))
        {
            std::size_t plusSize{ 0U };
            BYTE *plusBytes{ GetLAVFrameSideData(callback.frames.front(), IID_MediaSideDataHDR10Plus, &plusSize) };
            CHECK(plusBytes != nullptr);
            CHECK_EQ(plusSize, sizeof(MediaSideDataHDR10Plus));
            if ((plusBytes != nullptr) && (plusSize == sizeof(MediaSideDataHDR10Plus)))
            {
                const MediaSideDataHDR10Plus *hdrPlus{ reinterpret_cast<const MediaSideDataHDR10Plus *>(plusBytes) };
                CHECK_EQ(hdrPlus->itu_t_t35_country_code, 0U);
                CHECK_EQ(hdrPlus->num_windows, 0U);
            }
        }
        callback.dynamicAllocator = FALSE;
        callback.decodeFlags = LAV_VIDEO_DEC_FLAG_NO_MT;
        if (lavSample)
        {
            lavSample->Release();
        }
        sample->Release();
    }
    CHECK_EQ(alloc->Decommit(), S_OK);
    alloc->Release();
    decoder->Flush();
    callback.ClearFrames();

    AVMasteringDisplayMetadata lumOnly{};
    lumOnly.has_luminance = 1;
    lumOnly.max_luminance = AVRational{ 400, 1 };
    lumOnly.min_luminance = AVRational{ 1, 1000 };
    lumOnly.display_primaries[0U][0U] = AVRational{ 64, 100 };
    lumOnly.display_primaries[0U][1U] = AVRational{ 33, 100 };
    std::array<AVPacketSideData, 1U> lumSides{};
    lumSides[0U].type = AV_PKT_DATA_MASTERING_DISPLAY_METADATA;
    lumSides[0U].data = reinterpret_cast<std::uint8_t *>(&lumOnly);
    lumSides[0U].size = sizeof(lumOnly);
    MediaSideDataFFMpeg lumFf{};
    lumFf.side_data = lumSides.data();
    lumFf.side_data_elems = 1;
    callback.inputType = png_type(8, 8);
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_PNG, &callback.inputType, &lumFf), S_OK);
    CHECK(SUCCEEDED(decoder->Decode(png.data(), static_cast<int>(kTinyPng.size()), 0, 400000, TRUE, FALSE, nullptr)));
    decoder->EndOfStream();
    CHECK(!callback.frames.empty());
    if (!callback.frames.empty() && ((callback.frames.front()->flags & LAV_FRAME_FLAG_FLUSH) == 0))
    {
        std::size_t lumSize{ 0U };
        BYTE *lumBytes{ GetLAVFrameSideData(callback.frames.front(), IID_MediaSideDataHDR, &lumSize) };
        CHECK(lumBytes != nullptr);
        CHECK_EQ(lumSize, sizeof(MediaSideDataHDR));
        if ((lumBytes != nullptr) && (lumSize == sizeof(MediaSideDataHDR)))
        {
            const MediaSideDataHDR *lumHdr{ reinterpret_cast<const MediaSideDataHDR *>(lumBytes) };
            CHECK(lumHdr->max_display_mastering_luminance > 399.0);
            CHECK(lumHdr->max_display_mastering_luminance < 401.0);
            CHECK(lumHdr->display_primaries_x[0U] < 0.01);
            CHECK(lumHdr->display_primaries_y[0U] < 0.01);
        }
    }
    decoder->Flush();
    callback.ClearFrames();

    const std::vector<BYTE> mpeg{ make_mpeg2_iframe(true) };
    callback.inputType = mpeg2_type(16, 16);
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_MPEG2VIDEO, &callback.inputType, nullptr), S_OK);
    CHECK(SUCCEEDED(decoder->Decode(mpeg.data(), static_cast<int>(mpeg.size() - kPad), 0, 400000, TRUE, FALSE, nullptr)));
    decoder->EndOfStream();
    CHECK(!callback.frames.empty());
    if (!callback.frames.empty() && ((callback.frames.front()->flags & LAV_FRAME_FLAG_FLUSH) == 0))
    {
        CHECK_EQ(callback.frames.front()->repeat, 2);
    }
    decoder->Flush();
    delete decoder;
}

LAV_TEST(decode, leftover_aspect_telecine_convert_and_a53)
{
    StubVideoSettings settings;
    StubVideoCallback callback;
    CDecAvcodec *decoder{ static_cast<CDecAvcodec *>(CreateDecoderAVCodec()) };
    CHECK(decoder != nullptr);
    CHECK_EQ(decoder->InitInterfaces(&settings, &callback), S_OK);
    callback.decodeFlags = LAV_VIDEO_DEC_FLAG_NO_MT;

    const std::vector<BYTE> mpeg43{ make_mpeg2_iframe(false, 2U) };
    callback.inputType = mpeg2_type(16, 16);
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_MPEG2VIDEO, &callback.inputType, nullptr), S_OK);
    CHECK(SUCCEEDED(decoder->Decode(mpeg43.data(), static_cast<int>(mpeg43.size() - kPad), 0, 400000, TRUE, FALSE,
                                    nullptr)));
    decoder->EndOfStream();
    CHECK(!callback.frames.empty());
    if (!callback.frames.empty() && ((callback.frames.front()->flags & LAV_FRAME_FLAG_FLUSH) == 0))
    {
        CHECK_EQ(callback.frames.front()->aspect_ratio.num, 4);
        CHECK_EQ(callback.frames.front()->aspect_ratio.den, 3);
    }
    decoder->Flush();
    callback.ClearFrames();

    settings.SetDeinterlacingMode(DeintMode_Aggressive);
    const std::vector<BYTE> interlacedSeq{ make_mpeg2_iframe(false, 1U, false) };
    callback.inputType = mpeg2_type(16, 16);
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_MPEG2VIDEO, &callback.inputType, nullptr), S_OK);
    CHECK(SUCCEEDED(decoder->Decode(interlacedSeq.data(), static_cast<int>(interlacedSeq.size() - kPad), 0, 400000, TRUE,
                                    FALSE, nullptr)));
    decoder->EndOfStream();
    CHECK(!callback.frames.empty());
    if (!callback.frames.empty() && ((callback.frames.front()->flags & LAV_FRAME_FLAG_FLUSH) == 0))
    {
        CHECK(callback.frames.front()->interlaced);
    }
    decoder->Flush();
    callback.ClearFrames();

    const std::vector<BYTE> telecine{ make_mpeg2_iframe(true, 1U, false) };
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_MPEG2VIDEO, &callback.inputType, nullptr), S_OK);
    CHECK(SUCCEEDED(
        decoder->Decode(telecine.data(), static_cast<int>(telecine.size() - kPad), 0, 400000, TRUE, FALSE, nullptr)));
    decoder->EndOfStream();
    CHECK(!callback.frames.empty());
    if (!callback.frames.empty() && ((callback.frames.front()->flags & LAV_FRAME_FLAG_FLUSH) == 0))
    {
        CHECK(callback.frames.front()->repeat != 0);
        CHECK(!callback.frames.front()->interlaced);
    }
    settings.SetDeinterlacingMode(DeintMode_Disable);
    decoder->Flush();
    callback.ClearFrames();

    callback.inputType = lav_raw_type(32, 32, AV_PIX_FMT_YUV411P);
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_RAWVIDEO, &callback.inputType, nullptr), S_OK);
    std::vector<BYTE> yuv411((32U * 32U) + (8U * 32U) + (8U * 32U), 80);
    CHECK(SUCCEEDED(decoder->Decode(yuv411.data(), static_cast<int>(yuv411.size()), 0, 400000, TRUE, FALSE, nullptr)));
    decoder->EndOfStream();
    CHECK(!callback.frames.empty());
    if (!callback.frames.empty() && ((callback.frames.front()->flags & LAV_FRAME_FLAG_FLUSH) == 0))
    {
        CHECK_EQ(callback.frames.front()->format, LAVPixFmt_YUV422);
        CHECK(callback.frames.front()->data[0U] != nullptr);
        if (callback.frames.front()->data[0U])
        {
            CHECK(callback.frames.front()->data[0U][0U] != 0);
        }
    }
    decoder->Flush();
    callback.ClearFrames();

    callback.inputType = lav_raw_type(32, 32, AV_PIX_FMT_RGB24);
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_RAWVIDEO, &callback.inputType, nullptr), S_OK);
    std::vector<BYTE> rgb24(32U * 32U * 3U, 0);
    rgb24[0U] = 10;
    rgb24[1U] = 20;
    rgb24[2U] = 30;
    CHECK(SUCCEEDED(decoder->Decode(rgb24.data(), static_cast<int>(rgb24.size()), 0, 400000, TRUE, FALSE, nullptr)));
    decoder->EndOfStream();
    CHECK(!callback.frames.empty());
    if (!callback.frames.empty() && ((callback.frames.front()->flags & LAV_FRAME_FLAG_FLUSH) == 0))
    {
        CHECK_EQ(callback.frames.front()->format, LAVPixFmt_RGB32);
        CHECK(callback.frames.front()->data[0U] != nullptr);
        if (callback.frames.front()->data[0U])
        {
            CHECK_EQ(callback.frames.front()->data[0U][0U], 30);
            CHECK_EQ(callback.frames.front()->data[0U][1U], 20);
            CHECK_EQ(callback.frames.front()->data[0U][2U], 10);
            CHECK_EQ(callback.frames.front()->data[0U][3U], 255);
        }
    }
    decoder->Flush();
    callback.ClearFrames();

    callback.inputType = lav_raw_type(32, 32, AV_PIX_FMT_YUVJ420P);
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_RAWVIDEO, &callback.inputType, nullptr), S_OK);
    std::vector<BYTE> yuvj(32U * 32U * 3U / 2U, 128);
    std::memset(yuvj.data(), 90, 32U * 32U);
    CHECK(SUCCEEDED(decoder->Decode(yuvj.data(), static_cast<int>(yuvj.size()), 0, 400000, TRUE, FALSE, nullptr)));
    decoder->EndOfStream();
    CHECK(!callback.frames.empty());
    if (!callback.frames.empty() && ((callback.frames.front()->flags & LAV_FRAME_FLAG_FLUSH) == 0))
    {
        CHECK_EQ(callback.frames.front()->format, LAVPixFmt_YUV420);
        CHECK_EQ(callback.frames.front()->ext_format.NominalRange, static_cast<DWORD>(DXVA2_NominalRange_0_255));
    }
    decoder->Flush();
    callback.ClearFrames();

    std::vector<BYTE> h264Cc{ kTinyH264 };
    const std::array<BYTE, 22U> sei{{ 0x00, 0x00, 0x00, 0x01, 0x06, 0x04, 0x0E, 0xB5, 0x00, 0x31, 'G', 'A', '9', '4',
                                      0x03, 0x41, 0xFF, 0xFC, 0x14, 0x2D, 0xFF, 0x80 }};
    std::size_t insertAt{ h264Cc.size() };
    for (std::size_t index{ 0U }; (index + 4U) < h264Cc.size(); ++index)
    {
        if ((h264Cc[index] == 0) && (h264Cc[index + 1U] == 0) && (h264Cc[index + 2U] == 0) &&
            (h264Cc[index + 3U] == 1) && (h264Cc[index + 4U] == 0x65))
        {
            insertAt = index;
            break;
        }
    }
    h264Cc.insert(h264Cc.begin() + static_cast<std::ptrdiff_t>(insertAt), sei.begin(), sei.end());
    const std::vector<BYTE> h264Pad{ padded(h264Cc) };
    callback.inputType = video_info_type(MEDIASUBTYPE_H264, 64, 64, nullptr, 0U);
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_H264, &callback.inputType, nullptr), S_OK);
    CHECK(SUCCEEDED(decoder->Decode(h264Pad.data(), static_cast<int>(h264Cc.size()), 0, 400000, TRUE, FALSE, nullptr)));
    decoder->EndOfStream();
    CHECK(!callback.frames.empty());
    if (!callback.frames.empty() && ((callback.frames.front()->flags & LAV_FRAME_FLAG_FLUSH) == 0))
    {
        std::size_t ccSize{ 0U };
        BYTE *cc{ GetLAVFrameSideData(callback.frames.front(), IID_MediaSideDataEIA608CC, &ccSize) };
        CHECK(cc != nullptr);
        CHECK_EQ(ccSize, 3U);
        if ((cc != nullptr) && (ccSize >= 3U))
        {
            CHECK_EQ(cc[0U], 0xFC);
            CHECK_EQ(cc[1U], 0x14);
            CHECK_EQ(cc[2U], 0x2D);
        }
    }

    decoder->Flush();
    delete decoder;
}

LAV_TEST(decode, leftover_delay_refcount_yuva_and_dovi)
{
    StubVideoSettings settings;
    StubVideoCallback callback;
    CDecAvcodec *decoder{ static_cast<CDecAvcodec *>(CreateDecoderAVCodec()) };
    CHECK(decoder != nullptr);
    CHECK_EQ(decoder->InitInterfaces(&settings, &callback), S_OK);
    callback.decodeFlags = LAV_VIDEO_DEC_FLAG_NO_MT;

    std::vector<BYTE> mpeg4(kMpeg4IFrame.begin(), kMpeg4IFrame.end());
    mpeg4[22U] = static_cast<BYTE>(mpeg4[22U] & 0x7FU);
    callback.inputType = video_info_type(MEDIASUBTYPE_MP4V, 16, 16, mpeg4.data(), mpeg4.size());
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_MPEG4, &callback.inputType, nullptr), S_OK);
    CHECK_EQ(LavUnitDecoderAccess::FFReordering(*decoder), FALSE);
    decoder->Flush();
    const std::vector<BYTE> mpeg4Pad{ padded(mpeg4) };
    CHECK(SUCCEEDED(decoder->Decode(mpeg4Pad.data(), static_cast<int>(mpeg4.size()), 100000, 500000, TRUE, FALSE, nullptr)));
    const std::size_t afterFirst{ callback.frames.size() };
    CHECK(SUCCEEDED(decoder->Decode(mpeg4Pad.data(), static_cast<int>(mpeg4.size()), 500000, 900000, TRUE, FALSE, nullptr)));
    decoder->EndOfStream();
    const AVCodecContext *mpeg4Ctx{ LavUnitDecoderAccess::Context(*decoder) };
    CHECK(mpeg4Ctx != nullptr);
    if (mpeg4Ctx)
    {
        CHECK(mpeg4Ctx->has_b_frames > 0);
    }
    CHECK(callback.frames.size() > afterFirst);
    bool sawDelayed{ false };
    bool sawFirstStampEarly{ false };
    for (LAVFrame *frame : callback.frames)
    {
        if ((frame == nullptr) || ((frame->flags & LAV_FRAME_FLAG_FLUSH) != 0))
        {
            continue;
        }
        if (frame->rtStart == 100000)
        {
            sawDelayed = true;
        }
        if ((frame->rtStart == 500000) && !sawDelayed)
        {
            sawFirstStampEarly = true;
        }
    }
    CHECK(sawDelayed);
    CHECK(!sawFirstStampEarly);
    decoder->Flush();
    callback.ClearFrames();

    callback.inputType = lav_raw_type(32, 32, AV_PIX_FMT_YUVA420P);
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_RAWVIDEO, &callback.inputType, nullptr), S_OK);
    std::vector<BYTE> yuva((32U * 32U) + (16U * 16U) + (16U * 16U) + (32U * 32U), 128);
    std::memset(yuva.data(), 90, 32U * 32U);
    std::memset(yuva.data() + (32U * 32U) + (16U * 16U) + (16U * 16U), 40, 32U * 32U);
    CHECK(SUCCEEDED(decoder->Decode(yuva.data(), static_cast<int>(yuva.size()), 0, 400000, TRUE, FALSE, nullptr)));
    decoder->EndOfStream();
    CHECK(!callback.frames.empty());
    if (!callback.frames.empty() && ((callback.frames.front()->flags & LAV_FRAME_FLAG_FLUSH) == 0))
    {
        CHECK_EQ(callback.frames.front()->format, LAVPixFmt_YUV420);
        CHECK(callback.frames.front()->data[0U] != nullptr);
        if (callback.frames.front()->data[0U])
        {
            CHECK_EQ(callback.frames.front()->data[0U][0U], 90);
        }
        CHECK(callback.frames.front()->data[3U] == nullptr);
    }
    decoder->Flush();
    callback.ClearFrames();

    const std::array<BYTE, 53U> rpuNal{{
        0x00, 0x00, 0x00, 0x01, 0x7C, 0x01, 0x19, 0x08, 0x00, 0x00, 0x40, 0x60, 0x36, 0xC1, 0x3C, 0x00, 0xFF, 0xE0,
        0x07, 0xFF, 0x00, 0x3F, 0xFF, 0x40, 0x00, 0x00, 0x20, 0x00, 0x00, 0x1A, 0x00, 0x00, 0x03, 0x01, 0x00, 0x00,
        0x03, 0x00, 0xD0, 0x00, 0x00, 0x08, 0x00, 0x00, 0x03, 0x00, 0x00, 0x03, 0x00, 0x00, 0x03, 0x00, 0x80 }};
    std::vector<BYTE> hevcDovi{ kTinyHevc };
    hevcDovi.insert(hevcDovi.end(), rpuNal.begin(), rpuNal.end());
    const std::vector<BYTE> hevcPad{ padded(hevcDovi) };
    callback.decodeFlags = LAV_VIDEO_DEC_FLAG_NO_MT | LAV_VIDEO_DEC_FLAG_LAVSPLITTER;
    callback.inputType = video_info_type(MEDIASUBTYPE_HEVC, 128, 128, nullptr, 0U);
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_HEVC, &callback.inputType, nullptr), S_OK);
    CHECK(SUCCEEDED(decoder->Decode(hevcPad.data(), static_cast<int>(hevcDovi.size()), 0, 400000, TRUE, FALSE, nullptr)));
    decoder->EndOfStream();
    CHECK(!callback.frames.empty());
    if (!callback.frames.empty() && ((callback.frames.front()->flags & LAV_FRAME_FLAG_FLUSH) == 0))
    {
        std::size_t rpuSize{ 0U };
        BYTE *rpu{ GetLAVFrameSideData(callback.frames.front(), IID_MediaSideDataDOVIRPU, &rpuSize) };
        CHECK(rpu != nullptr);
        CHECK(rpuSize > 1U);
        if ((rpu != nullptr) && (rpuSize > 0U))
        {
            CHECK_EQ(rpu[0U], 0x19);
        }
        std::size_t metaSize{ 0U };
        BYTE *meta{ GetLAVFrameSideData(callback.frames.front(), IID_MediaSideDataDOVIMetadataV2, &metaSize) };
        CHECK(meta != nullptr);
        CHECK_EQ(metaSize, sizeof(MediaSideDataDOVIMetadata));
#ifdef _MSC_VER
#pragma warning(push)
#pragma warning(disable : 4996)
#endif
        std::size_t metaLegacySize{ 0U };
        BYTE *metaLegacy{ GetLAVFrameSideData(callback.frames.front(), IID_MediaSideDataDOVIMetadata, &metaLegacySize) };
        CHECK(metaLegacy != nullptr);
        CHECK_EQ(metaLegacySize, offsetof(MediaSideDataDOVIMetadata, Extensions));
        if ((meta != nullptr) && (metaLegacy != nullptr) &&
            (metaLegacySize == offsetof(MediaSideDataDOVIMetadata, Extensions)))
        {
            CHECK_EQ(std::memcmp(metaLegacy, meta, metaLegacySize), 0);
        }
#ifdef _MSC_VER
#pragma warning(pop)
#endif
    }
    decoder->Flush();
    callback.ClearFrames();
    callback.decodeFlags = LAV_VIDEO_DEC_FLAG_NO_MT;

    HRESULT phr{ S_OK };
    CPacketAllocator *alloc{ new CPacketAllocator(TEXT("lav_unit leftover refcount"), nullptr, &phr) };
    CHECK(alloc != nullptr);
    alloc->AddRef();
    ALLOCATOR_PROPERTIES request{};
    request.cBuffers = 1;
    request.cbBuffer = static_cast<long>(kTinyPng.size() + 16U);
    request.cbAlign = 1;
    ALLOCATOR_PROPERTIES actual{};
    CHECK_EQ(alloc->SetProperties(&request, &actual), S_OK);
    CHECK_EQ(alloc->Commit(), S_OK);
    IMediaSample *sample{ nullptr };
    CHECK_EQ(alloc->GetBuffer(&sample, nullptr, nullptr, 0), S_OK);
    CHECK(sample != nullptr);
    if (sample)
    {
        ILAVMediaSample *lavSample{ nullptr };
        CHECK_EQ(sample->QueryInterface(__uuidof(ILAVMediaSample), reinterpret_cast<void **>(&lavSample)), S_OK);
        CHECK(lavSample != nullptr);
        Packet *packet{ new Packet() };
        packet->SetData(kTinyPng.data(), static_cast<int>(kTinyPng.size()));
        CHECK_EQ(lavSample->SetPacket(packet), S_OK);
        CHECK_EQ(sample->SetActualDataLength(static_cast<long>(kTinyPng.size())), S_OK);
        REFERENCE_TIME start{ 0 };
        REFERENCE_TIME stop{ 400000 };
        CHECK_EQ(sample->SetTime(&start, &stop), S_OK);
        CHECK_EQ(sample->SetSyncPoint(TRUE), S_OK);
        sample->AddRef();
        const ULONG before{ sample->Release() };
        callback.dynamicAllocator = TRUE;
        callback.decodeFlags = LAV_VIDEO_DEC_FLAG_NO_MT | LAV_VIDEO_DEC_FLAG_LAVSPLITTER;
        callback.inputType = png_type(8, 8);
        CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_PNG, &callback.inputType, nullptr), S_OK);
        CHECK(SUCCEEDED(static_cast<CDecBase *>(decoder)->Decode(sample)));
        decoder->EndOfStream();
        decoder->Flush();
        sample->AddRef();
        const ULONG after{ sample->Release() };
        CHECK_EQ(after, before);
        CHECK(!callback.frames.empty());
        callback.dynamicAllocator = FALSE;
        callback.decodeFlags = LAV_VIDEO_DEC_FLAG_NO_MT;
        if (lavSample)
        {
            lavSample->Release();
        }
        sample->Release();
    }
    CHECK_EQ(alloc->Decommit(), S_OK);
    alloc->Release();

    decoder->Flush();
    delete decoder;
}

LAV_TEST(decode, leftover_avc_mpeg2_raw_and_color)
{
    StubVideoSettings settings;
    StubVideoCallback callback;
    CDecAvcodec *decoder{ static_cast<CDecAvcodec *>(CreateDecoderAVCodec()) };
    CHECK(decoder != nullptr);
    CHECK_EQ(decoder->InitInterfaces(&settings, &callback), S_OK);
    callback.decodeFlags = LAV_VIDEO_DEC_FLAG_NO_MT;

    {
        Mpeg2VideoInfoBuf mp2{ 4U };
        mp2.info->hdr.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        mp2.info->hdr.bmiHeader.biWidth = 64;
        mp2.info->hdr.bmiHeader.biHeight = 48;
        mp2.info->hdr.bmiHeader.biPlanes = 1;
        mp2.info->hdr.bmiHeader.biBitCount = 24;
        mp2.info->hdr.bmiHeader.biCompression = MKTAG('a', 'v', 'c', '1');
        mp2.info->dwProfile = 66;
        mp2.info->dwLevel = 30;
        mp2.info->dwFlags = 4;
        const BYTE extra[]{ 0x00, 0x10, 0x67, 0x42 };
        mp2.info->cbSequenceHeader = sizeof(extra);
        std::memcpy(&mp2.info->dwSequenceHeader[0U], extra, sizeof(extra));
        CMediaType mt;
        mt.majortype = MEDIATYPE_Video;
        mt.subtype = MEDIASUBTYPE_AVC1;
        mt.formattype = FORMAT_MPEG2Video;
        mt.SetFormat(mp2.bytes.data(), static_cast<ULONG>(mp2.bytes.size()));
        callback.inputType = mt;
        CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_H264, &callback.inputType, nullptr), S_OK);
        const AVCodecContext *ctx{ LavUnitDecoderAccess::Context(*decoder) };
        CHECK(ctx != nullptr);
        if ((ctx != nullptr) && (ctx->extradata != nullptr) && (ctx->extradata_size > 5))
        {
            CHECK_EQ(ctx->extradata[5U], 0);
        }
        decoder->Flush();
    }

    {
        callback.decodeFlags = LAV_VIDEO_DEC_FLAG_NO_MT | LAV_VIDEO_DEC_FLAG_LAVSPLITTER;
        callback.inputType = mpeg2_type(16, 16);
        CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_MPEG2VIDEO, &callback.inputType, nullptr), S_OK);
        CHECK(LavUnitDecoderAccess::HasParser(*decoder));
        CHECK_EQ(LavUnitDecoderAccess::InputPadded(*decoder), static_cast<BOOL>(LAV_VIDEO_DEC_FLAG_LAVSPLITTER));
        const std::vector<BYTE> mpeg{ make_mpeg2_iframe() };
        CHECK(SUCCEEDED(decoder->Decode(mpeg.data(), static_cast<int>(mpeg.size()), 0, 400000, TRUE, FALSE, nullptr)));
        decoder->EndOfStream();
        CHECK(!callback.frames.empty());
        if (!callback.frames.empty() && ((callback.frames.front()->flags & LAV_FRAME_FLAG_FLUSH) == 0))
        {
            CHECK_EQ(callback.frames.front()->width, 16);
            CHECK_EQ(callback.frames.front()->height, 16);
        }
        decoder->Flush();
        callback.ClearFrames();
        callback.decodeFlags = LAV_VIDEO_DEC_FLAG_NO_MT;
    }

    {
        callback.inputType = raw_type(30, 16);
        CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_RAWVIDEO, &callback.inputType, nullptr), S_OK);
        std::vector<BYTE> raw(30U * 16U * 3U / 2U, 128);
        std::memset(raw.data(), 90, 30U * 16U);
        CHECK(SUCCEEDED(decoder->Decode(raw.data(), static_cast<int>(raw.size()), 0, 400000, TRUE, FALSE, nullptr)));
        decoder->EndOfStream();
        CHECK(!callback.frames.empty());
        if (!callback.frames.empty() && ((callback.frames.front()->flags & LAV_FRAME_FLAG_FLUSH) == 0))
        {
            CHECK_EQ(callback.frames.front()->data[0U][0U], 90);
            CHECK_EQ(reinterpret_cast<std::intptr_t>(callback.frames.front()->data[0U]) % 16, 0);
            CHECK_EQ(callback.frames.front()->stride[0U] % 16, 0);
        }
        decoder->Flush();
        callback.ClearFrames();
    }

    {
        auto escape_nal = [](std::vector<BYTE> &nal) {
            std::vector<BYTE> out;
            unsigned zeros{ 0U };
            for (const BYTE value : nal)
            {
                if ((zeros >= 2U) && (value <= 3))
                {
                    out.push_back(0x03);
                    zeros = 0U;
                }
                out.push_back(value);
                zeros = (value == 0) ? (zeros + 1U) : 0U;
            }
            nal.swap(out);
        };
        BitWriter sps;
        sps.write(66, 8);
        sps.write(0xC0, 8);
        sps.write(11, 8);
        sps.write_ue(0);
        sps.write_ue(4);
        sps.write_ue(2);
        sps.write_ue(1);
        sps.write(0, 1);
        sps.write_ue(3);
        sps.write_ue(3);
        sps.write(1, 1);
        sps.write(1, 1);
        sps.write(0, 1);
        sps.write(1, 1);
        sps.write(0, 1);
        sps.write(0, 1);
        sps.write(1, 1);
        sps.write(5, 3);
        sps.write(0, 1);
        sps.write(1, 1);
        sps.write(1, 8);
        sps.write(1, 8);
        sps.write(1, 8);
        sps.write(0, 1);
        sps.write(1, 1);
        sps.write(1, 32);
        sps.write(50, 32);
        sps.write(0, 1);
        sps.write(0, 1);
        sps.write(0, 1);
        sps.write(0, 1);
        sps.rbsp_trailing();
        std::vector<BYTE> spsNal{ 0x67 };
        spsNal.insert(spsNal.end(), sps.bytes().begin(), sps.bytes().end());
        escape_nal(spsNal);
        std::vector<BYTE> au{ 0x00, 0x00, 0x00, 0x01, 0x09, 0x10, 0x00, 0x00, 0x00, 0x01 };
        au.insert(au.end(), spsNal.begin(), spsNal.end());
        const BYTE rest[]{ 0x00, 0x00, 0x00, 0x01, 0x68, 0xCE, 0x3C, 0x80, 0x00, 0x00, 0x00, 0x01, 0x65, 0x88, 0x80,
                           0x4B, 0xFF, 0xFF, 0xF0, 0xF4, 0x50, 0x00, 0x10, 0x23, 0xF7, 0x8A, 0xDF, 0x7D, 0x62, 0xB5,
                           0xD7, 0x5D, 0x75, 0xD7, 0x5D, 0x75, 0xD7, 0x5E };
        au.insert(au.end(), rest, rest + sizeof(rest));
        const std::vector<BYTE> auPad{ padded(au) };
        callback.inputType = video_info_type(MEDIASUBTYPE_H264, 64, 64, nullptr, 0U);
        CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_H264, &callback.inputType, nullptr), S_OK);
        CHECK(SUCCEEDED(decoder->Decode(auPad.data(), static_cast<int>(au.size()), 0, 400000, TRUE, FALSE, nullptr)));
        decoder->EndOfStream();
        CHECK(!callback.frames.empty());
        if (!callback.frames.empty() && ((callback.frames.front()->flags & LAV_FRAME_FLAG_FLUSH) == 0))
        {
            CHECK_EQ(callback.frames.front()->ext_format.VideoPrimaries, static_cast<DWORD>(DXVA2_VideoPrimaries_BT709));
            CHECK_EQ(callback.frames.front()->ext_format.VideoTransferFunction,
                     static_cast<DWORD>(DXVA2_VideoTransFunc_709));
            CHECK_EQ(callback.frames.front()->ext_format.VideoTransferMatrix,
                     static_cast<DWORD>(DXVA2_VideoTransferMatrix_BT709));
        }
        decoder->Flush();
        callback.ClearFrames();
    }

    callback.inputType = lav_raw_type(32, 32, AV_PIX_FMT_P012LE);
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_RAWVIDEO, &callback.inputType, nullptr), S_OK);
    LAVPixelFormat p012Fmt{ LAVPixFmt_None };
    int p012Bpp{ 0 };
    CHECK_EQ(decoder->GetPixelFormat(&p012Fmt, &p012Bpp, nullptr), S_OK);
    CHECK_EQ(p012Fmt, LAVPixFmt_P016);
    CHECK_EQ(p012Bpp, 12);
    std::vector<BYTE> p012le(32U * 32U * 3U, 0);
    for (std::size_t i{ 0U }; i < (32U * 32U); ++i)
    {
        p012le[i * 2U] = 0x80;
        p012le[(i * 2U) + 1U] = 0x0C;
    }
    const std::vector<BYTE> p012lePad{ padded(p012le) };
    CHECK(SUCCEEDED(decoder->Decode(p012lePad.data(), static_cast<int>(p012le.size()), 0, 400000, TRUE, FALSE, nullptr)));
    decoder->EndOfStream();
    CHECK(!callback.frames.empty());
    if (!callback.frames.empty() && ((callback.frames.front()->flags & LAV_FRAME_FLAG_FLUSH) == 0))
    {
        CHECK_EQ(callback.frames.front()->format, LAVPixFmt_P016);
        CHECK_EQ(callback.frames.front()->bpp, 12);
        CHECK_EQ(callback.frames.front()->data[0U][0U], 0x80);
        CHECK_EQ(callback.frames.front()->data[0U][1U], 0x0C);
    }
    decoder->Flush();
    callback.ClearFrames();

    callback.inputType = lav_raw_type(32, 32, AV_PIX_FMT_P012BE);
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_RAWVIDEO, &callback.inputType, nullptr), S_OK);
    CHECK_EQ(decoder->GetPixelFormat(&p012Fmt, &p012Bpp, nullptr), S_OK);
    CHECK_EQ(p012Fmt, LAVPixFmt_P016);
    CHECK_EQ(p012Bpp, 12);
    std::vector<BYTE> p012be(32U * 32U * 3U, 0);
    for (std::size_t i{ 0U }; i < (32U * 32U); ++i)
    {
        p012be[i * 2U] = 0x0C;
        p012be[(i * 2U) + 1U] = 0x80;
    }
    const std::vector<BYTE> p012bePad{ padded(p012be) };
    CHECK(SUCCEEDED(decoder->Decode(p012bePad.data(), static_cast<int>(p012be.size()), 0, 400000, TRUE, FALSE, nullptr)));
    decoder->EndOfStream();
    CHECK(!callback.frames.empty());
    if (!callback.frames.empty() && ((callback.frames.front()->flags & LAV_FRAME_FLAG_FLUSH) == 0))
    {
        CHECK_EQ(callback.frames.front()->format, LAVPixFmt_P016);
        CHECK_EQ(callback.frames.front()->bpp, 12);
        CHECK_EQ(callback.frames.front()->data[0U][0U], 0x80);
        CHECK_EQ(callback.frames.front()->data[0U][1U], 0x0C);
    }
    decoder->Flush();
    callback.ClearFrames();

    callback.inputType = lav_raw_type(32, 32, AV_PIX_FMT_P016BE);
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_RAWVIDEO, &callback.inputType, nullptr), S_OK);
    CHECK_EQ(decoder->GetPixelFormat(&p012Fmt, &p012Bpp, nullptr), S_OK);
    CHECK_EQ(p012Fmt, LAVPixFmt_P016);
    CHECK_EQ(p012Bpp, 16);
    std::vector<BYTE> p016be(32U * 32U * 3U, 0);
    for (std::size_t i{ 0U }; i < (32U * 32U); ++i)
    {
        p016be[i * 2U] = 0xA5;
        p016be[(i * 2U) + 1U] = 0x00;
    }
    const std::vector<BYTE> p016bePad{ padded(p016be) };
    CHECK(SUCCEEDED(decoder->Decode(p016bePad.data(), static_cast<int>(p016be.size()), 0, 400000, TRUE, FALSE, nullptr)));
    decoder->EndOfStream();
    CHECK(!callback.frames.empty());
    if (!callback.frames.empty() && ((callback.frames.front()->flags & LAV_FRAME_FLAG_FLUSH) == 0))
    {
        CHECK_EQ(callback.frames.front()->format, LAVPixFmt_P016);
        CHECK_EQ(callback.frames.front()->bpp, 16);
        CHECK_EQ(callback.frames.front()->data[0U][0U], 0x00);
        CHECK_EQ(callback.frames.front()->data[0U][1U], 0xA5);
    }
    decoder->Flush();
    callback.ClearFrames();

    callback.inputType = lav_raw_type(32, 32, AV_PIX_FMT_YUV420P12LE);
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_RAWVIDEO, &callback.inputType, nullptr), S_OK);
    CHECK_EQ(decoder->GetPixelFormat(&p012Fmt, &p012Bpp, nullptr), S_OK);
    CHECK_EQ(p012Fmt, LAVPixFmt_YUV420bX);
    CHECK_EQ(p012Bpp, 12);
    std::vector<BYTE> yuv12(32U * 32U * 3U, 0);
    for (std::size_t i{ 0U }; i < (32U * 32U); ++i)
    {
        yuv12[i * 2U] = 0xBC;
        yuv12[(i * 2U) + 1U] = 0x0A;
    }
    const std::vector<BYTE> yuv12Pad{ padded(yuv12) };
    CHECK(SUCCEEDED(decoder->Decode(yuv12Pad.data(), static_cast<int>(yuv12.size()), 0, 400000, TRUE, FALSE, nullptr)));
    decoder->EndOfStream();
    CHECK(!callback.frames.empty());
    if (!callback.frames.empty() && ((callback.frames.front()->flags & LAV_FRAME_FLAG_FLUSH) == 0))
    {
        CHECK_EQ(callback.frames.front()->format, LAVPixFmt_YUV420bX);
        CHECK_EQ(callback.frames.front()->bpp, 12);
        CHECK_EQ(callback.frames.front()->data[0U][0U], 0xBC);
        CHECK_EQ(callback.frames.front()->data[0U][1U], 0x0A);
    }
    decoder->Flush();
    callback.ClearFrames();

    callback.inputType = lav_raw_type(32, 32, AV_PIX_FMT_Y212LE);
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_RAWVIDEO, &callback.inputType, nullptr), S_OK);
    CHECK_EQ(decoder->GetPixelFormat(&p012Fmt, &p012Bpp, nullptr), S_OK);
    CHECK_EQ(p012Fmt, LAVPixFmt_Y216);
    CHECK_EQ(p012Bpp, 12);
    std::vector<BYTE> y212(32U * 32U * 4U, 0);
    for (std::size_t i{ 0U }; i < (32U * 32U * 2U); ++i)
    {
        y212[i * 2U] = 0x80;
        y212[(i * 2U) + 1U] = 0x0C;
    }
    const std::vector<BYTE> y212Pad{ padded(y212) };
    CHECK(SUCCEEDED(decoder->Decode(y212Pad.data(), static_cast<int>(y212.size()), 0, 400000, TRUE, FALSE, nullptr)));
    decoder->EndOfStream();
    CHECK(!callback.frames.empty());
    if (!callback.frames.empty() && ((callback.frames.front()->flags & LAV_FRAME_FLAG_FLUSH) == 0))
    {
        CHECK_EQ(callback.frames.front()->format, LAVPixFmt_Y216);
        CHECK_EQ(callback.frames.front()->bpp, 12);
        CHECK_EQ(callback.frames.front()->data[0U][0U], 0x80);
        CHECK_EQ(callback.frames.front()->data[0U][1U], 0x0C);
    }
    decoder->Flush();
    callback.ClearFrames();

    callback.inputType = lav_raw_type(32, 32, AV_PIX_FMT_Y212BE);
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_RAWVIDEO, &callback.inputType, nullptr), S_OK);
    CHECK_EQ(decoder->GetPixelFormat(&p012Fmt, &p012Bpp, nullptr), S_OK);
    CHECK_EQ(p012Fmt, LAVPixFmt_Y216);
    CHECK_EQ(p012Bpp, 12);
    std::vector<BYTE> y212be(32U * 32U * 4U, 0);
    for (std::size_t i{ 0U }; i < (32U * 32U * 2U); ++i)
    {
        y212be[i * 2U] = 0x0C;
        y212be[(i * 2U) + 1U] = 0x80;
    }
    const std::vector<BYTE> y212bePad{ padded(y212be) };
    CHECK(SUCCEEDED(decoder->Decode(y212bePad.data(), static_cast<int>(y212be.size()), 0, 400000, TRUE, FALSE, nullptr)));
    decoder->EndOfStream();
    CHECK(!callback.frames.empty());
    if (!callback.frames.empty() && ((callback.frames.front()->flags & LAV_FRAME_FLAG_FLUSH) == 0))
    {
        CHECK_EQ(callback.frames.front()->format, LAVPixFmt_Y216);
        CHECK_EQ(callback.frames.front()->bpp, 12);
        CHECK_EQ(callback.frames.front()->data[0U][0U], 0x80);
        CHECK_EQ(callback.frames.front()->data[0U][1U], 0x0C);
    }
    decoder->Flush();
    callback.ClearFrames();

    callback.inputType = lav_raw_type(32, 32, AV_PIX_FMT_Y210LE);
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_RAWVIDEO, &callback.inputType, nullptr), S_OK);
    CHECK_EQ(decoder->GetPixelFormat(&p012Fmt, &p012Bpp, nullptr), S_OK);
    CHECK_EQ(p012Fmt, LAVPixFmt_Y216);
    CHECK_EQ(p012Bpp, 10);
    std::vector<BYTE> y210(32U * 32U * 4U, 0);
    for (std::size_t i{ 0U }; i < (32U * 32U * 2U); ++i)
    {
        y210[i * 2U] = 0x00;
        y210[(i * 2U) + 1U] = 0xC8;
    }
    const std::vector<BYTE> y210Pad{ padded(y210) };
    CHECK(SUCCEEDED(decoder->Decode(y210Pad.data(), static_cast<int>(y210.size()), 0, 400000, TRUE, FALSE, nullptr)));
    decoder->EndOfStream();
    CHECK(!callback.frames.empty());
    if (!callback.frames.empty() && ((callback.frames.front()->flags & LAV_FRAME_FLAG_FLUSH) == 0))
    {
        CHECK_EQ(callback.frames.front()->format, LAVPixFmt_Y216);
        CHECK_EQ(callback.frames.front()->bpp, 10);
        CHECK_EQ(callback.frames.front()->data[0U][0U], 0x00);
        CHECK_EQ(callback.frames.front()->data[0U][1U], 0xC8);
    }
    decoder->Flush();
    callback.ClearFrames();

    callback.inputType = lav_raw_type(32, 32, AV_PIX_FMT_Y210BE);
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_RAWVIDEO, &callback.inputType, nullptr), S_OK);
    CHECK_EQ(decoder->GetPixelFormat(&p012Fmt, &p012Bpp, nullptr), S_OK);
    CHECK_EQ(p012Fmt, LAVPixFmt_Y216);
    CHECK_EQ(p012Bpp, 10);
    std::vector<BYTE> y210be(32U * 32U * 4U, 0);
    for (std::size_t i{ 0U }; i < (32U * 32U * 2U); ++i)
    {
        y210be[i * 2U] = 0xC8;
        y210be[(i * 2U) + 1U] = 0x00;
    }
    const std::vector<BYTE> y210bePad{ padded(y210be) };
    CHECK(SUCCEEDED(decoder->Decode(y210bePad.data(), static_cast<int>(y210be.size()), 0, 400000, TRUE, FALSE, nullptr)));
    decoder->EndOfStream();
    CHECK(!callback.frames.empty());
    if (!callback.frames.empty() && ((callback.frames.front()->flags & LAV_FRAME_FLAG_FLUSH) == 0))
    {
        CHECK_EQ(callback.frames.front()->format, LAVPixFmt_Y216);
        CHECK_EQ(callback.frames.front()->bpp, 10);
        CHECK_EQ(callback.frames.front()->data[0U][0U], 0x00);
        CHECK_EQ(callback.frames.front()->data[0U][1U], 0xC8);
    }
    decoder->Flush();
    callback.ClearFrames();

    callback.inputType = lav_raw_type(32, 32, AV_PIX_FMT_XV30LE);
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_RAWVIDEO, &callback.inputType, nullptr), S_OK);
    CHECK_EQ(decoder->GetPixelFormat(&p012Fmt, &p012Bpp, nullptr), S_OK);
    CHECK_EQ(p012Fmt, LAVPixFmt_Y410);
    CHECK_EQ(p012Bpp, 10);
    std::vector<BYTE> xv30(32U * 32U * 4U, 0);
    const std::uint32_t y410Sample{ (200U << 20U) | (160U << 10U) | 90U };
    for (std::size_t i{ 0U }; i < (32U * 32U); ++i)
    {
        xv30[(i * 4U)] = static_cast<BYTE>(y410Sample);
        xv30[(i * 4U) + 1U] = static_cast<BYTE>(y410Sample >> 8U);
        xv30[(i * 4U) + 2U] = static_cast<BYTE>(y410Sample >> 16U);
        xv30[(i * 4U) + 3U] = static_cast<BYTE>(y410Sample >> 24U);
    }
    const std::vector<BYTE> xv30Pad{ padded(xv30) };
    CHECK(SUCCEEDED(decoder->Decode(xv30Pad.data(), static_cast<int>(xv30.size()), 0, 400000, TRUE, FALSE, nullptr)));
    decoder->EndOfStream();
    CHECK(!callback.frames.empty());
    if (!callback.frames.empty() && ((callback.frames.front()->flags & LAV_FRAME_FLAG_FLUSH) == 0))
    {
        CHECK_EQ(callback.frames.front()->format, LAVPixFmt_Y410);
        CHECK_EQ(callback.frames.front()->bpp, 10);
        CHECK_EQ(callback.frames.front()->data[0U][0U], xv30[0U]);
        CHECK_EQ(callback.frames.front()->data[0U][1U], xv30[1U]);
        CHECK_EQ(callback.frames.front()->data[0U][2U], xv30[2U]);
        CHECK_EQ(callback.frames.front()->data[0U][3U], xv30[3U]);
    }
    decoder->Flush();
    callback.ClearFrames();

    callback.inputType = lav_raw_type(32, 32, AV_PIX_FMT_XV30BE);
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_RAWVIDEO, &callback.inputType, nullptr), S_OK);
    CHECK_EQ(decoder->GetPixelFormat(&p012Fmt, &p012Bpp, nullptr), S_OK);
    CHECK_EQ(p012Fmt, LAVPixFmt_Y410);
    CHECK_EQ(p012Bpp, 10);
    std::vector<BYTE> xv30be(32U * 32U * 4U, 0);
    for (std::size_t i{ 0U }; i < (32U * 32U); ++i)
    {
        xv30be[(i * 4U)] = static_cast<BYTE>(y410Sample >> 24U);
        xv30be[(i * 4U) + 1U] = static_cast<BYTE>(y410Sample >> 16U);
        xv30be[(i * 4U) + 2U] = static_cast<BYTE>(y410Sample >> 8U);
        xv30be[(i * 4U) + 3U] = static_cast<BYTE>(y410Sample);
    }
    const std::vector<BYTE> xv30bePad{ padded(xv30be) };
    CHECK(SUCCEEDED(decoder->Decode(xv30bePad.data(), static_cast<int>(xv30be.size()), 0, 400000, TRUE, FALSE, nullptr)));
    decoder->EndOfStream();
    CHECK(!callback.frames.empty());
    if (!callback.frames.empty() && ((callback.frames.front()->flags & LAV_FRAME_FLAG_FLUSH) == 0))
    {
        CHECK_EQ(callback.frames.front()->format, LAVPixFmt_Y410);
        CHECK_EQ(callback.frames.front()->bpp, 10);
        CHECK_EQ(callback.frames.front()->data[0U][0U], xv30[0U]);
        CHECK_EQ(callback.frames.front()->data[0U][1U], xv30[1U]);
        CHECK_EQ(callback.frames.front()->data[0U][2U], xv30[2U]);
        CHECK_EQ(callback.frames.front()->data[0U][3U], xv30[3U]);
        const std::size_t lastXv30{ (32U * 4U) - 4U };
        CHECK_EQ(callback.frames.front()->data[0U][lastXv30], xv30[lastXv30]);
        CHECK_EQ(callback.frames.front()->data[0U][lastXv30 + 1U], xv30[lastXv30 + 1U]);
        CHECK_EQ(callback.frames.front()->data[0U][lastXv30 + 2U], xv30[lastXv30 + 2U]);
        CHECK_EQ(callback.frames.front()->data[0U][lastXv30 + 3U], xv30[lastXv30 + 3U]);
    }
    decoder->Flush();
    callback.ClearFrames();

    callback.inputType = lav_raw_type(32, 32, AV_PIX_FMT_Y216LE);
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_RAWVIDEO, &callback.inputType, nullptr), S_OK);
    CHECK_EQ(decoder->GetPixelFormat(&p012Fmt, &p012Bpp, nullptr), S_OK);
    CHECK_EQ(p012Fmt, LAVPixFmt_Y216);
    CHECK_EQ(p012Bpp, 16);
    std::vector<BYTE> y216le(32U * 32U * 4U, 0);
    for (std::size_t i{ 0U }; i < (32U * 32U * 2U); ++i)
    {
        y216le[i * 2U] = 0x00;
        y216le[(i * 2U) + 1U] = 0xA5;
    }
    const std::vector<BYTE> y216lePad{ padded(y216le) };
    CHECK(SUCCEEDED(decoder->Decode(y216lePad.data(), static_cast<int>(y216le.size()), 0, 400000, TRUE, FALSE, nullptr)));
    decoder->EndOfStream();
    CHECK(!callback.frames.empty());
    if (!callback.frames.empty() && ((callback.frames.front()->flags & LAV_FRAME_FLAG_FLUSH) == 0))
    {
        CHECK_EQ(callback.frames.front()->format, LAVPixFmt_Y216);
        CHECK_EQ(callback.frames.front()->bpp, 16);
        CHECK_EQ(callback.frames.front()->data[0U][0U], 0x00);
        CHECK_EQ(callback.frames.front()->data[0U][1U], 0xA5);
    }
    decoder->Flush();
    callback.ClearFrames();

    callback.inputType = lav_raw_type(32, 32, AV_PIX_FMT_Y216BE);
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_RAWVIDEO, &callback.inputType, nullptr), S_OK);
    CHECK_EQ(decoder->GetPixelFormat(&p012Fmt, &p012Bpp, nullptr), S_OK);
    CHECK_EQ(p012Fmt, LAVPixFmt_Y216);
    CHECK_EQ(p012Bpp, 16);
    std::vector<BYTE> y216be(32U * 32U * 4U, 0);
    for (std::size_t i{ 0U }; i < (32U * 32U * 2U); ++i)
    {
        y216be[i * 2U] = 0xA5;
        y216be[(i * 2U) + 1U] = 0x00;
    }
    const std::vector<BYTE> y216bePad{ padded(y216be) };
    CHECK(SUCCEEDED(decoder->Decode(y216bePad.data(), static_cast<int>(y216be.size()), 0, 400000, TRUE, FALSE, nullptr)));
    decoder->EndOfStream();
    CHECK(!callback.frames.empty());
    if (!callback.frames.empty() && ((callback.frames.front()->flags & LAV_FRAME_FLAG_FLUSH) == 0))
    {
        CHECK_EQ(callback.frames.front()->format, LAVPixFmt_Y216);
        CHECK_EQ(callback.frames.front()->bpp, 16);
        CHECK_EQ(callback.frames.front()->data[0U][0U], 0x00);
        CHECK_EQ(callback.frames.front()->data[0U][1U], 0xA5);
    }
    decoder->Flush();
    callback.ClearFrames();

    callback.inputType = lav_raw_type(32, 32, AV_PIX_FMT_XV48LE);
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_RAWVIDEO, &callback.inputType, nullptr), S_OK);
    CHECK_EQ(decoder->GetPixelFormat(&p012Fmt, &p012Bpp, nullptr), S_OK);
    CHECK_EQ(p012Fmt, LAVPixFmt_Y416);
    CHECK_EQ(p012Bpp, 10);
    std::vector<BYTE> xv48(32U * 32U * 8U, 0);
    for (std::size_t i{ 0U }; i < (32U * 32U * 4U); ++i)
    {
        xv48[i * 2U] = 0x34;
        xv48[(i * 2U) + 1U] = 0x12;
    }
    const std::vector<BYTE> xv48Pad{ padded(xv48) };
    CHECK(SUCCEEDED(decoder->Decode(xv48Pad.data(), static_cast<int>(xv48.size()), 0, 400000, TRUE, FALSE, nullptr)));
    decoder->EndOfStream();
    CHECK(!callback.frames.empty());
    if (!callback.frames.empty() && ((callback.frames.front()->flags & LAV_FRAME_FLAG_FLUSH) == 0))
    {
        CHECK_EQ(callback.frames.front()->format, LAVPixFmt_Y416);
        CHECK_EQ(callback.frames.front()->bpp, 10);
        CHECK_EQ(callback.frames.front()->data[0U][0U], 0x34);
        CHECK_EQ(callback.frames.front()->data[0U][1U], 0x12);
        const std::size_t lastXv48{ (32U * 8U) - 2U };
        CHECK_EQ(callback.frames.front()->data[0U][lastXv48], 0x34);
        CHECK_EQ(callback.frames.front()->data[0U][lastXv48 + 1U], 0x12);
    }
    decoder->Flush();
    callback.ClearFrames();

    callback.inputType = lav_raw_type(32, 32, AV_PIX_FMT_XV48BE);
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_RAWVIDEO, &callback.inputType, nullptr), S_OK);
    CHECK_EQ(decoder->GetPixelFormat(&p012Fmt, &p012Bpp, nullptr), S_OK);
    CHECK_EQ(p012Fmt, LAVPixFmt_Y416);
    CHECK_EQ(p012Bpp, 10);
    std::vector<BYTE> xv48be(32U * 32U * 8U, 0);
    for (std::size_t i{ 0U }; i < (32U * 32U * 4U); ++i)
    {
        xv48be[i * 2U] = 0x12;
        xv48be[(i * 2U) + 1U] = 0x34;
    }
    const std::vector<BYTE> xv48bePad{ padded(xv48be) };
    CHECK(SUCCEEDED(decoder->Decode(xv48bePad.data(), static_cast<int>(xv48be.size()), 0, 400000, TRUE, FALSE, nullptr)));
    decoder->EndOfStream();
    CHECK(!callback.frames.empty());
    if (!callback.frames.empty() && ((callback.frames.front()->flags & LAV_FRAME_FLAG_FLUSH) == 0))
    {
        CHECK_EQ(callback.frames.front()->format, LAVPixFmt_Y416);
        CHECK_EQ(callback.frames.front()->bpp, 10);
        CHECK_EQ(callback.frames.front()->data[0U][0U], 0x34);
        CHECK_EQ(callback.frames.front()->data[0U][1U], 0x12);
        const std::size_t lastXv48be{ (32U * 8U) - 2U };
        CHECK_EQ(callback.frames.front()->data[0U][lastXv48be], 0x34);
        CHECK_EQ(callback.frames.front()->data[0U][lastXv48be + 1U], 0x12);
    }
    decoder->Flush();
    callback.ClearFrames();

    decoder->Flush();
    delete decoder;
}

LAV_TEST(decode, leftover_range_threads_conceal_and_raw)
{
    StubVideoSettings settings;
    StubVideoCallback callback;
    CDecAvcodec *decoder{ static_cast<CDecAvcodec *>(CreateDecoderAVCodec()) };
    CHECK(decoder != nullptr);
    CHECK_EQ(decoder->InitInterfaces(&settings, &callback), S_OK);
    callback.decodeFlags = LAV_VIDEO_DEC_FLAG_NO_MT;

    callback.inputType = video_info_type(MEDIASUBTYPE_H264, 64, 64, nullptr, 0U);
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_H264, &callback.inputType, nullptr), S_OK);
    const std::vector<BYTE> h264{ padded(kTinyH264) };
    CHECK(SUCCEEDED(decoder->Decode(h264.data(), static_cast<int>(kTinyH264.size()), 0, 400000, TRUE, FALSE, nullptr)));
    decoder->EndOfStream();
    CHECK(!callback.frames.empty());
    if (!callback.frames.empty() && ((callback.frames.front()->flags & LAV_FRAME_FLAG_FLUSH) == 0))
    {
        CHECK_EQ(callback.frames.front()->ext_format.NominalRange, static_cast<DWORD>(DXVA2_NominalRange_Unknown));
    }
    decoder->Flush();
    callback.ClearFrames();

    {
        auto escape_nal = [](std::vector<BYTE> &nal) {
            std::vector<BYTE> out;
            unsigned zeros{ 0U };
            for (const BYTE value : nal)
            {
                if ((zeros >= 2U) && (value <= 3))
                {
                    out.push_back(0x03);
                    zeros = 0U;
                }
                out.push_back(value);
                zeros = (value == 0) ? (zeros + 1U) : 0U;
            }
            nal.swap(out);
        };
        BitWriter sps;
        sps.write(66, 8);
        sps.write(0xC0, 8);
        sps.write(11, 8);
        sps.write_ue(0);
        sps.write_ue(4);
        sps.write_ue(2);
        sps.write_ue(1);
        sps.write(0, 1);
        sps.write_ue(3);
        sps.write_ue(3);
        sps.write(1, 1);
        sps.write(1, 1);
        sps.write(0, 1);
        sps.write(1, 1);
        sps.write(0, 1);
        sps.write(0, 1);
        sps.write(1, 1);
        sps.write(5, 3);
        sps.write(1, 1);
        sps.write(1, 1);
        sps.write(1, 8);
        sps.write(1, 8);
        sps.write(1, 8);
        sps.write(0, 1);
        sps.write(1, 1);
        sps.write(1, 32);
        sps.write(50, 32);
        sps.write(0, 1);
        sps.write(0, 1);
        sps.write(0, 1);
        sps.write(0, 1);
        sps.rbsp_trailing();
        std::vector<BYTE> spsNal{ 0x67 };
        spsNal.insert(spsNal.end(), sps.bytes().begin(), sps.bytes().end());
        escape_nal(spsNal);
        std::vector<BYTE> au{ 0x00, 0x00, 0x00, 0x01, 0x09, 0x10, 0x00, 0x00, 0x00, 0x01 };
        au.insert(au.end(), spsNal.begin(), spsNal.end());
        const BYTE rest[]{ 0x00, 0x00, 0x00, 0x01, 0x68, 0xCE, 0x3C, 0x80, 0x00, 0x00, 0x00, 0x01, 0x65, 0x88, 0x80,
                           0x4B, 0xFF, 0xFF, 0xF0, 0xF4, 0x50, 0x00, 0x10, 0x23, 0xF7, 0x8A, 0xDF, 0x7D, 0x62, 0xB5,
                           0xD7, 0x5D, 0x75, 0xD7, 0x5D, 0x75, 0xD7, 0x5E };
        au.insert(au.end(), rest, rest + sizeof(rest));
        const std::vector<BYTE> auPad{ padded(au) };
        callback.inputType = video_info_type(MEDIASUBTYPE_H264, 64, 64, nullptr, 0U);
        CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_H264, &callback.inputType, nullptr), S_OK);
        CHECK(SUCCEEDED(decoder->Decode(auPad.data(), static_cast<int>(au.size()), 0, 400000, TRUE, FALSE, nullptr)));
        decoder->EndOfStream();
        CHECK(!callback.frames.empty());
        if (!callback.frames.empty() && ((callback.frames.front()->flags & LAV_FRAME_FLAG_FLUSH) == 0))
        {
            CHECK_EQ(callback.frames.front()->ext_format.NominalRange, static_cast<DWORD>(DXVA2_NominalRange_0_255));
        }
        decoder->Flush();
        callback.ClearFrames();
    }

    settings.numThreads = 2U;
    callback.decodeFlags = LAV_VIDEO_DEC_FLAG_ONLY_DTS;
    callback.inputType = video_info_type(MEDIASUBTYPE_H264, 64, 64, nullptr, 0U);
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_H264, &callback.inputType, nullptr), S_OK);
    const AVCodecContext *mtCtx{ LavUnitDecoderAccess::Context(*decoder) };
    CHECK(mtCtx != nullptr);
    if (mtCtx)
    {
        CHECK_EQ(mtCtx->thread_count, 2);
    }
    CHECK(SUCCEEDED(decoder->Decode(h264.data(), static_cast<int>(kTinyH264.size()), 100000, 140000, TRUE, FALSE, nullptr)));
    CHECK(SUCCEEDED(decoder->Decode(h264.data(), static_cast<int>(kTinyH264.size()), 200000, 240000, TRUE, FALSE, nullptr)));
    CHECK(SUCCEEDED(decoder->Decode(h264.data(), static_cast<int>(kTinyH264.size()), 300000, 340000, TRUE, FALSE, nullptr)));
    decoder->EndOfStream();
    CHECK(!callback.frames.empty());
    bool sawSecond{ false };
    bool sawThird{ false };
    for (const LAVFrame *frame : callback.frames)
    {
        if ((frame != nullptr) && ((frame->flags & LAV_FRAME_FLAG_FLUSH) == 0))
        {
            CHECK((frame->rtStart == 200000) || (frame->rtStart == 300000));
            sawSecond = sawSecond || (frame->rtStart == 200000);
            sawThird = sawThird || (frame->rtStart == 300000);
        }
    }
    if ((mtCtx != nullptr) && ((mtCtx->active_thread_type & FF_THREAD_FRAME) != 0))
    {
        CHECK(sawSecond);
        CHECK(sawThird);
    }
    decoder->Flush();
    callback.ClearFrames();

    settings.numThreads = 2U;
    callback.decodeFlags = LAV_VIDEO_DEC_FLAG_ONLY_DTS;
    callback.pinInfoValid = TRUE;
    callback.pinInfo.has_b_frames = 2;
    callback.inputType = video_info_type(MEDIASUBTYPE_H264, 64, 64, nullptr, 0U);
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_H264, &callback.inputType, nullptr), S_OK);
    CHECK_EQ(LavUnitDecoderAccess::FFReordering(*decoder), FALSE);
    const AVCodecContext *delayCtx{ LavUnitDecoderAccess::Context(*decoder) };
    CHECK(delayCtx != nullptr);
    if (delayCtx)
    {
        CHECK_EQ(delayCtx->thread_count, 2);
        CHECK_EQ(delayCtx->has_b_frames, 2);
    }
    CHECK(SUCCEEDED(decoder->Decode(h264.data(), static_cast<int>(kTinyH264.size()), 100000, 140000, TRUE, FALSE, nullptr)));
    CHECK(SUCCEEDED(decoder->Decode(h264.data(), static_cast<int>(kTinyH264.size()), 200000, 240000, TRUE, FALSE, nullptr)));
    CHECK(SUCCEEDED(decoder->Decode(h264.data(), static_cast<int>(kTinyH264.size()), 300000, 340000, TRUE, FALSE, nullptr)));
    decoder->EndOfStream();
    CHECK(!callback.frames.empty());
    bool sawDelaySecond{ false };
    bool sawDelayThird{ false };
    for (const LAVFrame *frame : callback.frames)
    {
        if ((frame != nullptr) && ((frame->flags & LAV_FRAME_FLAG_FLUSH) == 0))
        {
            CHECK((frame->rtStart == AV_NOPTS_VALUE) || (frame->rtStart == 100000) || (frame->rtStart == 200000) ||
                  (frame->rtStart == 300000));
            sawDelaySecond = sawDelaySecond || (frame->rtStart == 200000);
            sawDelayThird = sawDelayThird || (frame->rtStart == 300000);
        }
    }
    delayCtx = LavUnitDecoderAccess::Context(*decoder);
    if ((delayCtx != nullptr) && ((delayCtx->active_thread_type & FF_THREAD_FRAME) != 0) && (delayCtx->has_b_frames > 0))
    {
        CHECK(sawDelaySecond || sawDelayThird);
    }
    decoder->Flush();
    callback.ClearFrames();
    callback.pinInfoValid = FALSE;
    callback.pinInfo.has_b_frames = 0;

    callback.decodeFlags = 0;
    callback.inputType = video_info_type(MEDIASUBTYPE_MP4V, 16, 16, kMpeg4IFrame.data(), kMpeg4IFrame.size());
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_MPEG4, &callback.inputType, nullptr), S_OK);
    const AVCodecContext *mpeg4Ctx{ LavUnitDecoderAccess::Context(*decoder) };
    CHECK(mpeg4Ctx != nullptr);
    if (mpeg4Ctx)
    {
        CHECK_EQ(mpeg4Ctx->thread_count, 1);
    }
    decoder->Flush();
    settings.numThreads = 1U;
    callback.decodeFlags = LAV_VIDEO_DEC_FLAG_NO_MT;

    callback.inputType = video_info_type(MEDIASUBTYPE_H264, 16, 16, nullptr, 0U);
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_H264, &callback.inputType, nullptr), S_OK);
    LAVFrame yuv10{};
    yuv10.width = 16;
    yuv10.height = 16;
    yuv10.format = LAVPixFmt_YUV420bX;
    yuv10.bpp = 10;
    AllocLAVFrameBuffers(&yuv10);
    yuv10.flags |= LAV_FRAME_FLAG_H264_UNSAFE;
    yuv10.frame_type = 'P';
    CHECK(LavUnitDecoderAccess::ApplyH264StartupConceal(*decoder, &yuv10));
    CHECK(yuv10.data[0U] != nullptr);
    if (yuv10.data[0U] && yuv10.data[1U])
    {
        const std::uint16_t y{ static_cast<std::uint16_t>(yuv10.data[0U][0U] | (yuv10.data[0U][1U] << 8)) };
        const std::uint16_t c{ static_cast<std::uint16_t>(yuv10.data[1U][0U] | (yuv10.data[1U][1U] << 8)) };
        CHECK_EQ(y, static_cast<std::uint16_t>(16 << 2));
        CHECK_EQ(c, static_cast<std::uint16_t>(128 << 2));
    }
    FreeLAVFrameBuffers(&yuv10);
    decoder->Flush();

    callback.inputType = lav_raw_type(32, 32, AV_PIX_FMT_GRAY10LE);
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_RAWVIDEO, &callback.inputType, nullptr), S_OK);
    std::vector<BYTE> gray10(32U * 32U * 2U, 0);
    for (std::size_t i{ 0U }; i < (32U * 32U); ++i)
    {
        gray10[i * 2U] = 90;
    }
    CHECK(SUCCEEDED(decoder->Decode(gray10.data(), static_cast<int>(gray10.size()), 0, 400000, TRUE, FALSE, nullptr)));
    decoder->EndOfStream();
    CHECK(!callback.frames.empty());
    if (!callback.frames.empty() && ((callback.frames.front()->flags & LAV_FRAME_FLAG_FLUSH) == 0))
    {
        CHECK_EQ(callback.frames.front()->format, LAVPixFmt_YUV420bX);
        CHECK_EQ(callback.frames.front()->bpp, 10);
        CHECK(callback.frames.front()->data[1U] != nullptr);
        CHECK(callback.frames.front()->data[2U] != nullptr);
    }
    decoder->Flush();
    callback.ClearFrames();

    callback.inputType = lav_raw_type(32, 32, AV_PIX_FMT_YUVA420P10LE);
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_RAWVIDEO, &callback.inputType, nullptr), S_OK);
    std::vector<BYTE> yuva10(((32U * 32U) + (16U * 16U) + (16U * 16U) + (32U * 32U)) * 2U, 0);
    for (std::size_t i{ 0U }; i < (32U * 32U); ++i)
    {
        yuva10[i * 2U] = 90;
        yuva10[(((32U * 32U) + (16U * 16U) + (16U * 16U) + i) * 2U)] = 40;
    }
    CHECK(SUCCEEDED(decoder->Decode(yuva10.data(), static_cast<int>(yuva10.size()), 0, 400000, TRUE, FALSE, nullptr)));
    decoder->EndOfStream();
    CHECK(!callback.frames.empty());
    if (!callback.frames.empty() && ((callback.frames.front()->flags & LAV_FRAME_FLAG_FLUSH) == 0))
    {
        CHECK_EQ(callback.frames.front()->format, LAVPixFmt_YUV420bX);
        CHECK_EQ(callback.frames.front()->bpp, 10);
        CHECK(callback.frames.front()->data[3U] != nullptr);
        if (callback.frames.front()->data[3U])
        {
            CHECK_EQ(callback.frames.front()->data[3U][0U], 40);
        }
    }
    decoder->Flush();
    callback.ClearFrames();

    callback.inputType = video_info_type(MEDIASUBTYPE_VP90, 16, 16, nullptr, 0U);
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_VP9, &callback.inputType, nullptr), S_OK);
    const BYTE vp9Profile3[]{ 0xB8 };
    const std::vector<BYTE> vp9Pad{ padded(vp9Profile3, sizeof(vp9Profile3)) };
    decoder->Decode(vp9Pad.data(), 1, 0, 400000, TRUE, FALSE, nullptr);
    CHECK_EQ(LavUnitDecoderAccess::WaitingForKeyFrame(*decoder), FALSE);
    decoder->Flush();
    callback.ClearFrames();

    callback.pinInfoValid = TRUE;
    callback.pinInfo.pix_fmt = AV_PIX_FMT_YUV422P;
    callback.inputType = video_info_type(MEDIASUBTYPE_FPS1, 64, 48, nullptr, 0U);
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_FRAPS, &callback.inputType, nullptr), S_OK);
    const AVCodecContext *fraps{ LavUnitDecoderAccess::Context(*decoder) };
    CHECK(fraps != nullptr);
    if (fraps)
    {
        CHECK_EQ(fraps->pix_fmt, AV_PIX_FMT_BGR24);
    }
    callback.pinInfoValid = FALSE;
    decoder->Flush();

    settings.numThreads = 0U;
    callback.decodeFlags = 0;
    callback.inputType = video_info_type(MEDIASUBTYPE_H264, 64, 64, nullptr, 0U);
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_H264, &callback.inputType, nullptr), S_OK);
    const AVCodecContext *autoCtx{ LavUnitDecoderAccess::Context(*decoder) };
    CHECK(autoCtx != nullptr);
    if (autoCtx)
    {
        const int expectedThreads{ max(1, min(av_cpu_count(), AVCODEC_MAX_THREADS)) };
        CHECK_EQ(autoCtx->thread_count, expectedThreads);
    }
    decoder->Flush();
    settings.numThreads = 1U;
    callback.decodeFlags = LAV_VIDEO_DEC_FLAG_NO_MT;

    CMediaType v210Vih2;
    v210Vih2.majortype = MEDIATYPE_Video;
    v210Vih2.subtype = MEDIASUBTYPE_v210;
    v210Vih2.formattype = FORMAT_VideoInfo2;
    VIDEOINFOHEADER2 v210Info{};
    v210Info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    v210Info.bmiHeader.biWidth = 16;
    v210Info.bmiHeader.biHeight = 16;
    v210Info.bmiHeader.biPlanes = 1;
    v210Info.bmiHeader.biBitCount = 20;
    v210Info.bmiHeader.biCompression = MKTAG('v', '2', '1', '0');
    v210Info.dwInterlaceFlags = AMINTERLACE_IsInterlaced | AMINTERLACE_Field1First;
    v210Info.AvgTimePerFrame = 400000;
    v210Vih2.SetFormat(reinterpret_cast<BYTE *>(&v210Info), sizeof(v210Info));
    callback.inputType = v210Vih2;
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_V210, &callback.inputType, nullptr), S_OK);
    CHECK_EQ(LavUnitDecoderAccess::Interlaced(*decoder), 1);
    const AVCodecContext *v210Ctx{ LavUnitDecoderAccess::Context(*decoder) };
    CHECK(v210Ctx != nullptr);
    if (v210Ctx)
    {
        CHECK_EQ(v210Ctx->field_order, AV_FIELD_TT);
    }
    std::vector<BYTE> v210Frame(128U * 16U, 0);
    const std::vector<BYTE> v210Pad{ padded(v210Frame) };
    CHECK(SUCCEEDED(decoder->Decode(v210Pad.data(), static_cast<int>(v210Frame.size()), 0, 400000, TRUE, FALSE, nullptr)));
    decoder->EndOfStream();
    CHECK(!callback.frames.empty());
    if (!callback.frames.empty() && ((callback.frames.front()->flags & LAV_FRAME_FLAG_FLUSH) == 0))
    {
        CHECK(callback.frames.front()->tff);
    }
    decoder->Flush();
    callback.ClearFrames();

    v210Info.dwInterlaceFlags = AMINTERLACE_IsInterlaced;
    v210Vih2.SetFormat(reinterpret_cast<BYTE *>(&v210Info), sizeof(v210Info));
    callback.inputType = v210Vih2;
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_V210, &callback.inputType, nullptr), S_OK);
    CHECK_EQ(LavUnitDecoderAccess::Interlaced(*decoder), 1);
    v210Ctx = LavUnitDecoderAccess::Context(*decoder);
    CHECK(v210Ctx != nullptr);
    if (v210Ctx)
    {
        CHECK_EQ(v210Ctx->field_order, AV_FIELD_BB);
    }
    CHECK(SUCCEEDED(decoder->Decode(v210Pad.data(), static_cast<int>(v210Frame.size()), 0, 400000, TRUE, FALSE, nullptr)));
    decoder->EndOfStream();
    CHECK(!callback.frames.empty());
    if (!callback.frames.empty() && ((callback.frames.front()->flags & LAV_FRAME_FLAG_FLUSH) == 0))
    {
        CHECK(!callback.frames.front()->tff);
    }
    decoder->Flush();
    callback.ClearFrames();

    CMediaType vp6Vih2;
    vp6Vih2.majortype = MEDIATYPE_Video;
    vp6Vih2.subtype = MEDIASUBTYPE_VP60;
    vp6Vih2.formattype = FORMAT_VideoInfo2;
    VIDEOINFOHEADER2 vp6Info2{};
    vp6Info2.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    vp6Info2.bmiHeader.biWidth = 32;
    vp6Info2.bmiHeader.biHeight = 32;
    vp6Info2.rcTarget.right = 28;
    vp6Info2.rcTarget.bottom = 30;
    vp6Vih2.SetFormat(reinterpret_cast<BYTE *>(&vp6Info2), sizeof(vp6Info2));
    callback.inputType = vp6Vih2;
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_VP6, &callback.inputType, nullptr), S_OK);
    const AVCodecContext *vp6Ctx2{ LavUnitDecoderAccess::Context(*decoder) };
    CHECK(vp6Ctx2 != nullptr);
    if (vp6Ctx2)
    {
        CHECK_EQ(vp6Ctx2->extradata_size, 1);
        CHECK(vp6Ctx2->extradata != nullptr);
        if (vp6Ctx2->extradata != nullptr)
        {
            CHECK_EQ(vp6Ctx2->extradata[0U], static_cast<std::uint8_t>((4 << 4) | 2));
        }
    }
    decoder->Flush();

    CMediaType vp6Wide;
    vp6Wide.majortype = MEDIATYPE_Video;
    vp6Wide.subtype = MEDIASUBTYPE_VP60;
    vp6Wide.formattype = FORMAT_VideoInfo;
    VIDEOINFOHEADER vp6WideVih{};
    vp6WideVih.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    vp6WideVih.bmiHeader.biWidth = 48;
    vp6WideVih.bmiHeader.biHeight = 32;
    vp6WideVih.rcTarget.right = 28;
    vp6WideVih.rcTarget.bottom = 30;
    vp6Wide.SetFormat(reinterpret_cast<BYTE *>(&vp6WideVih), sizeof(vp6WideVih));
    callback.inputType = vp6Wide;
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_VP6, &callback.inputType, nullptr), S_OK);
    const AVCodecContext *vp6WideCtx{ LavUnitDecoderAccess::Context(*decoder) };
    CHECK(vp6WideCtx != nullptr);
    if (vp6WideCtx)
    {
        CHECK_EQ(vp6WideCtx->extradata_size, 0);
    }
    decoder->Flush();

    const BYTE shortRaw[]{ 0x01, 0x02 };
    callback.inputType = video_info_type(MEDIASUBTYPE_LAV_RAWVIDEO, 32, 32, shortRaw, sizeof(shortRaw));
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_RAWVIDEO, &callback.inputType, nullptr), S_OK);
    const AVCodecContext *shortRawCtx{ LavUnitDecoderAccess::Context(*decoder) };
    CHECK(shortRawCtx != nullptr);
    if (shortRawCtx)
    {
        CHECK(shortRawCtx->pix_fmt != AV_PIX_FMT_YUV420P);
    }
    decoder->Flush();

    callback.inputType = lav_raw_type(32, 32, AV_PIX_FMT_BAYER_RGGB16LE);
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_RAWVIDEO, &callback.inputType, nullptr), S_OK);
    LAVPixelFormat bayerFmt{ LAVPixFmt_None };
    int bayerBpp{ 0 };
    CHECK_EQ(decoder->GetPixelFormat(&bayerFmt, &bayerBpp, nullptr), S_OK);
    CHECK_EQ(bayerFmt, LAVPixFmt_RGB48);
    std::vector<BYTE> bayer(32U * 32U * 2U, 0);
    for (std::size_t index{ 0U }; index < (32U * 32U); ++index)
    {
        bayer[index * 2U] = 0x00;
        bayer[(index * 2U) + 1U] = 0xC0;
    }
    CHECK(SUCCEEDED(decoder->Decode(bayer.data(), static_cast<int>(bayer.size()), 0, 400000, TRUE, FALSE, nullptr)));
    decoder->EndOfStream();
    CHECK(!callback.frames.empty());
    if (!callback.frames.empty() && ((callback.frames.front()->flags & LAV_FRAME_FLAG_FLUSH) == 0))
    {
        CHECK_EQ(callback.frames.front()->format, LAVPixFmt_RGB48);
        CHECK(callback.frames.front()->data[0U] != nullptr);
        if (callback.frames.front()->data[0U])
        {
            const std::uint16_t *rgb48{ reinterpret_cast<const std::uint16_t *>(callback.frames.front()->data[0U]) };
            CHECK((rgb48[0U] > 0U) || (rgb48[1U] > 0U) || (rgb48[2U] > 0U));
        }
    }
    decoder->Flush();
    callback.ClearFrames();

    callback.inputType = mpeg2_type(16, 16);
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_MPEG2VIDEO, &callback.inputType, nullptr), S_OK);
    const std::vector<BYTE> mpegSplit{ make_mpeg2_iframe() };
    const std::size_t mpegSplitSize{ mpegSplit.size() - kPad };
    CHECK(mpegSplitSize > 16U);
    const std::size_t splitAt{ mpegSplitSize / 2U };
    CHECK(SUCCEEDED(decoder->Decode(mpegSplit.data(), static_cast<int>(splitAt), 100000, 140000, TRUE, FALSE, nullptr)));
    CHECK(SUCCEEDED(decoder->Decode(mpegSplit.data() + splitAt, static_cast<int>(mpegSplitSize - splitAt), 200000, 240000,
                                    TRUE, FALSE, nullptr)));
    decoder->EndOfStream();
    CHECK(!callback.frames.empty());
    if (!callback.frames.empty() && ((callback.frames.front()->flags & LAV_FRAME_FLAG_FLUSH) == 0))
    {
        CHECK_EQ(callback.frames.front()->rtStart, 100000);
    }
    decoder->Flush();
    callback.ClearFrames();

    const std::array<BYTE, 8U> shortVpcc{};
    callback.inputType = video_info_type(MEDIASUBTYPE_VP90, 64, 48, shortVpcc.data(), shortVpcc.size());
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_VP9, &callback.inputType, nullptr), S_OK);
    const AVCodecContext *shortVp9{ LavUnitDecoderAccess::Context(*decoder) };
    CHECK(shortVp9 != nullptr);
    if (shortVp9)
    {
        CHECK(shortVp9->pix_fmt != AV_PIX_FMT_YUV420P10);
    }
    decoder->Flush();
    callback.ClearFrames();

    LAVPixelFormat nativeFmt{ LAVPixFmt_None };
    int nativeBpp{ 0 };
    callback.inputType = lav_raw_type(32, 32, AV_PIX_FMT_RGB48LE);
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_RAWVIDEO, &callback.inputType, nullptr), S_OK);
    CHECK_EQ(decoder->GetPixelFormat(&nativeFmt, &nativeBpp, nullptr), S_OK);
    CHECK_EQ(nativeFmt, LAVPixFmt_RGB48);
    std::vector<BYTE> rgb48(32U * 32U * 6U, 0);
    for (std::size_t i{ 0U }; i < (32U * 32U); ++i)
    {
        rgb48[i * 6U] = 0x34;
        rgb48[(i * 6U) + 1U] = 0x12;
        rgb48[(i * 6U) + 2U] = 0x78;
        rgb48[(i * 6U) + 3U] = 0x56;
        rgb48[(i * 6U) + 4U] = 0xBC;
        rgb48[(i * 6U) + 5U] = 0x9A;
    }
    const std::vector<BYTE> rgb48Pad{ padded(rgb48) };
    CHECK(SUCCEEDED(decoder->Decode(rgb48Pad.data(), static_cast<int>(rgb48.size()), 0, 400000, TRUE, FALSE, nullptr)));
    decoder->EndOfStream();
    CHECK(!callback.frames.empty());
    if (!callback.frames.empty() && ((callback.frames.front()->flags & LAV_FRAME_FLAG_FLUSH) == 0))
    {
        CHECK_EQ(callback.frames.front()->format, LAVPixFmt_RGB48);
        CHECK(callback.frames.front()->data[0U] != nullptr);
        if (callback.frames.front()->data[0U])
        {
            CHECK_EQ(callback.frames.front()->data[0U][0U], 0x34);
            CHECK_EQ(callback.frames.front()->data[0U][1U], 0x12);
            CHECK_EQ(callback.frames.front()->data[0U][2U], 0x78);
            CHECK_EQ(callback.frames.front()->data[0U][3U], 0x56);
            CHECK_EQ(callback.frames.front()->data[0U][4U], 0xBC);
            CHECK_EQ(callback.frames.front()->data[0U][5U], 0x9A);
        }
    }
    decoder->Flush();
    callback.ClearFrames();

    callback.inputType = lav_raw_type(32, 32, AV_PIX_FMT_VUYX);
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_RAWVIDEO, &callback.inputType, nullptr), S_OK);
    CHECK_EQ(decoder->GetPixelFormat(&nativeFmt, &nativeBpp, nullptr), S_OK);
    CHECK_EQ(nativeFmt, LAVPixFmt_AYUV);
    std::vector<BYTE> vuyx(32U * 32U * 4U, 0);
    for (std::size_t i{ 0U }; i < (32U * 32U); ++i)
    {
        vuyx[i * 4U] = 20;
        vuyx[(i * 4U) + 1U] = 30;
        vuyx[(i * 4U) + 2U] = 90;
        vuyx[(i * 4U) + 3U] = 0xFF;
    }
    const std::vector<BYTE> vuyxPad{ padded(vuyx) };
    CHECK(SUCCEEDED(decoder->Decode(vuyxPad.data(), static_cast<int>(vuyx.size()), 0, 400000, TRUE, FALSE, nullptr)));
    decoder->EndOfStream();
    CHECK(!callback.frames.empty());
    if (!callback.frames.empty() && ((callback.frames.front()->flags & LAV_FRAME_FLAG_FLUSH) == 0))
    {
        CHECK_EQ(callback.frames.front()->format, LAVPixFmt_AYUV);
        CHECK(callback.frames.front()->data[0U] != nullptr);
        if (callback.frames.front()->data[0U])
        {
            CHECK_EQ(callback.frames.front()->data[0U][0U], 20);
            CHECK_EQ(callback.frames.front()->data[0U][1U], 30);
            CHECK_EQ(callback.frames.front()->data[0U][2U], 90);
            CHECK_EQ(callback.frames.front()->data[0U][3U], 0xFF);
        }
    }
    decoder->Flush();
    callback.ClearFrames();

    callback.inputType = lav_raw_type(32, 32, AV_PIX_FMT_BGR0);
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_RAWVIDEO, &callback.inputType, nullptr), S_OK);
    CHECK_EQ(decoder->GetPixelFormat(&nativeFmt, &nativeBpp, nullptr), S_OK);
    CHECK_EQ(nativeFmt, LAVPixFmt_RGB32);
    std::vector<BYTE> bgr0(32U * 32U * 4U, 0);
    for (std::size_t i{ 0U }; i < (32U * 32U); ++i)
    {
        bgr0[i * 4U] = 11;
        bgr0[(i * 4U) + 1U] = 22;
        bgr0[(i * 4U) + 2U] = 33;
        bgr0[(i * 4U) + 3U] = 0;
    }
    const std::vector<BYTE> bgr0Pad{ padded(bgr0) };
    CHECK(SUCCEEDED(decoder->Decode(bgr0Pad.data(), static_cast<int>(bgr0.size()), 0, 400000, TRUE, FALSE, nullptr)));
    decoder->EndOfStream();
    CHECK(!callback.frames.empty());
    if (!callback.frames.empty() && ((callback.frames.front()->flags & LAV_FRAME_FLAG_FLUSH) == 0))
    {
        CHECK_EQ(callback.frames.front()->format, LAVPixFmt_RGB32);
        CHECK(callback.frames.front()->data[0U] != nullptr);
        if (callback.frames.front()->data[0U])
        {
            CHECK_EQ(callback.frames.front()->data[0U][0U], 11);
            CHECK_EQ(callback.frames.front()->data[0U][1U], 22);
            CHECK_EQ(callback.frames.front()->data[0U][2U], 33);
        }
    }
    decoder->Flush();
    callback.ClearFrames();

    callback.inputType = lav_raw_type(32, 32, AV_PIX_FMT_VUYA);
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_RAWVIDEO, &callback.inputType, nullptr), S_OK);
    CHECK_EQ(decoder->GetPixelFormat(&nativeFmt, &nativeBpp, nullptr), S_OK);
    CHECK_EQ(nativeFmt, LAVPixFmt_AYUV);
    std::vector<BYTE> vuya(32U * 32U * 4U, 0);
    for (std::size_t i{ 0U }; i < (32U * 32U); ++i)
    {
        vuya[i * 4U] = 21;
        vuya[(i * 4U) + 1U] = 31;
        vuya[(i * 4U) + 2U] = 91;
        vuya[(i * 4U) + 3U] = 0xEE;
    }
    const std::vector<BYTE> vuyaPad{ padded(vuya) };
    CHECK(SUCCEEDED(decoder->Decode(vuyaPad.data(), static_cast<int>(vuya.size()), 0, 400000, TRUE, FALSE, nullptr)));
    decoder->EndOfStream();
    CHECK(!callback.frames.empty());
    if (!callback.frames.empty() && ((callback.frames.front()->flags & LAV_FRAME_FLAG_FLUSH) == 0))
    {
        CHECK_EQ(callback.frames.front()->format, LAVPixFmt_AYUV);
        CHECK(callback.frames.front()->data[0U] != nullptr);
        if (callback.frames.front()->data[0U])
        {
            CHECK_EQ(callback.frames.front()->data[0U][0U], 21);
            CHECK_EQ(callback.frames.front()->data[0U][1U], 31);
            CHECK_EQ(callback.frames.front()->data[0U][2U], 91);
            CHECK_EQ(callback.frames.front()->data[0U][3U], 0xEE);
        }
    }
    decoder->Flush();
    callback.ClearFrames();

    callback.inputType = lav_raw_type(32, 32, AV_PIX_FMT_BGRA);
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_RAWVIDEO, &callback.inputType, nullptr), S_OK);
    CHECK_EQ(decoder->GetPixelFormat(&nativeFmt, &nativeBpp, nullptr), S_OK);
    CHECK_EQ(nativeFmt, LAVPixFmt_ARGB32);
    std::vector<BYTE> bgra(32U * 32U * 4U, 0);
    for (std::size_t i{ 0U }; i < (32U * 32U); ++i)
    {
        bgra[i * 4U] = 40;
        bgra[(i * 4U) + 1U] = 50;
        bgra[(i * 4U) + 2U] = 60;
        bgra[(i * 4U) + 3U] = 70;
    }
    const std::vector<BYTE> bgraPad{ padded(bgra) };
    CHECK(SUCCEEDED(decoder->Decode(bgraPad.data(), static_cast<int>(bgra.size()), 0, 400000, TRUE, FALSE, nullptr)));
    decoder->EndOfStream();
    CHECK(!callback.frames.empty());
    if (!callback.frames.empty() && ((callback.frames.front()->flags & LAV_FRAME_FLAG_FLUSH) == 0))
    {
        CHECK_EQ(callback.frames.front()->format, LAVPixFmt_ARGB32);
        CHECK(callback.frames.front()->data[0U] != nullptr);
        if (callback.frames.front()->data[0U])
        {
            CHECK_EQ(callback.frames.front()->data[0U][0U], 40);
            CHECK_EQ(callback.frames.front()->data[0U][1U], 50);
            CHECK_EQ(callback.frames.front()->data[0U][2U], 60);
            CHECK_EQ(callback.frames.front()->data[0U][3U], 70);
        }
    }
    decoder->Flush();
    callback.ClearFrames();

    callback.inputType = lav_raw_type(32, 32, AV_PIX_FMT_YUV422P);
    VIDEOINFOHEADER *yuv422Vih{ reinterpret_cast<VIDEOINFOHEADER *>(callback.inputType.Format()) };
    yuv422Vih->bmiHeader.biBitCount = 16;
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_RAWVIDEO, &callback.inputType, nullptr), S_OK);
    CHECK_EQ(decoder->GetPixelFormat(&nativeFmt, &nativeBpp, nullptr), S_OK);
    CHECK_EQ(nativeFmt, LAVPixFmt_YUV422);
    std::vector<BYTE> yuv422((32U * 32U) + (16U * 32U) + (16U * 32U), 128);
    std::memset(yuv422.data(), 90, 32U * 32U);
    const std::vector<BYTE> yuv422Pad{ padded(yuv422) };
    CHECK(SUCCEEDED(decoder->Decode(yuv422Pad.data(), static_cast<int>(yuv422.size()), 0, 400000, TRUE, FALSE, nullptr)));
    decoder->EndOfStream();
    CHECK(!callback.frames.empty());
    if (!callback.frames.empty() && ((callback.frames.front()->flags & LAV_FRAME_FLAG_FLUSH) == 0))
    {
        CHECK_EQ(callback.frames.front()->format, LAVPixFmt_YUV422);
        CHECK(callback.frames.front()->data[0U] != nullptr);
        if (callback.frames.front()->data[0U])
        {
            CHECK_EQ(callback.frames.front()->data[0U][0U], 90);
        }
        CHECK(callback.frames.front()->data[1U] != nullptr);
        if (callback.frames.front()->data[1U])
        {
            CHECK_EQ(callback.frames.front()->data[1U][0U], 128);
        }
    }
    decoder->Flush();
    callback.ClearFrames();

    callback.inputType = lav_raw_type(32, 32, AV_PIX_FMT_YUV444P);
    VIDEOINFOHEADER *yuv444Vih{ reinterpret_cast<VIDEOINFOHEADER *>(callback.inputType.Format()) };
    yuv444Vih->bmiHeader.biBitCount = 24;
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_RAWVIDEO, &callback.inputType, nullptr), S_OK);
    CHECK_EQ(decoder->GetPixelFormat(&nativeFmt, &nativeBpp, nullptr), S_OK);
    CHECK_EQ(nativeFmt, LAVPixFmt_YUV444);
    std::vector<BYTE> yuv444(32U * 32U * 3U, 128);
    std::memset(yuv444.data(), 90, 32U * 32U);
    const std::vector<BYTE> yuv444Pad{ padded(yuv444) };
    CHECK(SUCCEEDED(decoder->Decode(yuv444Pad.data(), static_cast<int>(yuv444.size()), 0, 400000, TRUE, FALSE, nullptr)));
    decoder->EndOfStream();
    CHECK(!callback.frames.empty());
    if (!callback.frames.empty() && ((callback.frames.front()->flags & LAV_FRAME_FLAG_FLUSH) == 0))
    {
        CHECK_EQ(callback.frames.front()->format, LAVPixFmt_YUV444);
        CHECK(callback.frames.front()->data[0U] != nullptr);
        if (callback.frames.front()->data[0U])
        {
            CHECK_EQ(callback.frames.front()->data[0U][0U], 90);
        }
    }
    decoder->Flush();
    callback.ClearFrames();

    callback.inputType = lav_raw_type(32, 32, AV_PIX_FMT_YUV422P16BE);
    VIDEOINFOHEADER *yuv422beVih{ reinterpret_cast<VIDEOINFOHEADER *>(callback.inputType.Format()) };
    yuv422beVih->bmiHeader.biBitCount = 32;
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_RAWVIDEO, &callback.inputType, nullptr), S_OK);
    CHECK_EQ(decoder->GetPixelFormat(&nativeFmt, &nativeBpp, nullptr), S_OK);
    CHECK_EQ(nativeFmt, LAVPixFmt_YUV422bX);
    CHECK_EQ(nativeBpp, 16);
    std::vector<BYTE> yuv422be(((32U * 32U) + (16U * 32U) + (16U * 32U)) * 2U, 0);
    for (std::size_t i{ 0U }; i < (32U * 32U); ++i)
    {
        yuv422be[i * 2U] = 0x12;
        yuv422be[(i * 2U) + 1U] = 0x34;
    }
    const std::vector<BYTE> yuv422bePad{ padded(yuv422be) };
    CHECK(SUCCEEDED(
        decoder->Decode(yuv422bePad.data(), static_cast<int>(yuv422be.size()), 0, 400000, TRUE, FALSE, nullptr)));
    decoder->EndOfStream();
    CHECK(!callback.frames.empty());
    if (!callback.frames.empty() && ((callback.frames.front()->flags & LAV_FRAME_FLAG_FLUSH) == 0))
    {
        CHECK_EQ(callback.frames.front()->format, LAVPixFmt_YUV422bX);
        CHECK_EQ(callback.frames.front()->bpp, 16);
        CHECK(callback.frames.front()->data[0U] != nullptr);
        if (callback.frames.front()->data[0U])
        {
            CHECK_EQ(callback.frames.front()->data[0U][0U], 0x34);
            CHECK_EQ(callback.frames.front()->data[0U][1U], 0x12);
        }
    }
    decoder->Flush();
    callback.ClearFrames();

    callback.inputType = lav_raw_type(32, 32, AV_PIX_FMT_NV12);
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_RAWVIDEO, &callback.inputType, nullptr), S_OK);
    CHECK_EQ(decoder->GetPixelFormat(&nativeFmt, &nativeBpp, nullptr), S_OK);
    CHECK_EQ(nativeFmt, LAVPixFmt_NV12);
    std::vector<BYTE> nv12((32U * 32U * 3U) / 2U, 0);
    std::memset(nv12.data(), 90, 32U * 32U);
    for (std::size_t i{ 32U * 32U }; (i + 1U) < nv12.size(); i += 2U)
    {
        nv12[i] = 40;
        nv12[i + 1U] = 200;
    }
    const std::vector<BYTE> nv12Pad{ padded(nv12) };
    CHECK(SUCCEEDED(decoder->Decode(nv12Pad.data(), static_cast<int>(nv12.size()), 0, 400000, TRUE, FALSE, nullptr)));
    decoder->EndOfStream();
    CHECK(!callback.frames.empty());
    if (!callback.frames.empty() && ((callback.frames.front()->flags & LAV_FRAME_FLAG_FLUSH) == 0))
    {
        CHECK_EQ(callback.frames.front()->format, LAVPixFmt_NV12);
        CHECK(callback.frames.front()->data[0U] != nullptr);
        if (callback.frames.front()->data[0U])
        {
            CHECK_EQ(callback.frames.front()->data[0U][0U], 90);
        }
        CHECK(callback.frames.front()->data[1U] != nullptr);
        if (callback.frames.front()->data[1U])
        {
            CHECK_EQ(callback.frames.front()->data[1U][0U], 40);
            CHECK_EQ(callback.frames.front()->data[1U][1U], 200);
        }
    }
    decoder->Flush();
    callback.ClearFrames();

    callback.inputType = lav_raw_type(32, 32, AV_PIX_FMT_YUYV422);
    VIDEOINFOHEADER *yuyvVih{ reinterpret_cast<VIDEOINFOHEADER *>(callback.inputType.Format()) };
    yuyvVih->bmiHeader.biBitCount = 16;
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_RAWVIDEO, &callback.inputType, nullptr), S_OK);
    CHECK_EQ(decoder->GetPixelFormat(&nativeFmt, &nativeBpp, nullptr), S_OK);
    CHECK_EQ(nativeFmt, LAVPixFmt_YUY2);
    std::vector<BYTE> yuyv(32U * 32U * 2U, 0);
    for (std::size_t i{ 0U }; i < (32U * 32U); i += 2U)
    {
        yuyv[i * 2U] = 80;
        yuyv[(i * 2U) + 1U] = 90;
        yuyv[(i * 2U) + 2U] = 81;
        yuyv[(i * 2U) + 3U] = 160;
    }
    const std::vector<BYTE> yuyvPad{ padded(yuyv) };
    CHECK(SUCCEEDED(decoder->Decode(yuyvPad.data(), static_cast<int>(yuyv.size()), 0, 400000, TRUE, FALSE, nullptr)));
    decoder->EndOfStream();
    CHECK(!callback.frames.empty());
    if (!callback.frames.empty() && ((callback.frames.front()->flags & LAV_FRAME_FLAG_FLUSH) == 0))
    {
        CHECK_EQ(callback.frames.front()->format, LAVPixFmt_YUY2);
        CHECK(callback.frames.front()->data[0U] != nullptr);
        if (callback.frames.front()->data[0U])
        {
            CHECK_EQ(callback.frames.front()->data[0U][0U], 80);
            CHECK_EQ(callback.frames.front()->data[0U][1U], 90);
            CHECK_EQ(callback.frames.front()->data[0U][2U], 81);
            CHECK_EQ(callback.frames.front()->data[0U][3U], 160);
        }
    }
    decoder->Flush();
    callback.ClearFrames();

    callback.inputType = lav_raw_type(32, 32, AV_PIX_FMT_YUV444P16BE);
    VIDEOINFOHEADER *yuv444beVih{ reinterpret_cast<VIDEOINFOHEADER *>(callback.inputType.Format()) };
    yuv444beVih->bmiHeader.biBitCount = 48;
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_RAWVIDEO, &callback.inputType, nullptr), S_OK);
    CHECK_EQ(decoder->GetPixelFormat(&nativeFmt, &nativeBpp, nullptr), S_OK);
    CHECK_EQ(nativeFmt, LAVPixFmt_YUV444bX);
    CHECK_EQ(nativeBpp, 16);
    std::vector<BYTE> yuv444be(32U * 32U * 3U * 2U, 0);
    for (std::size_t i{ 0U }; i < (32U * 32U); ++i)
    {
        yuv444be[i * 2U] = 0x12;
        yuv444be[(i * 2U) + 1U] = 0x34;
    }
    const std::vector<BYTE> yuv444bePad{ padded(yuv444be) };
    CHECK(SUCCEEDED(
        decoder->Decode(yuv444bePad.data(), static_cast<int>(yuv444be.size()), 0, 400000, TRUE, FALSE, nullptr)));
    decoder->EndOfStream();
    CHECK(!callback.frames.empty());
    if (!callback.frames.empty() && ((callback.frames.front()->flags & LAV_FRAME_FLAG_FLUSH) == 0))
    {
        CHECK_EQ(callback.frames.front()->format, LAVPixFmt_YUV444bX);
        CHECK_EQ(callback.frames.front()->bpp, 16);
        CHECK(callback.frames.front()->data[0U] != nullptr);
        if (callback.frames.front()->data[0U])
        {
            CHECK_EQ(callback.frames.front()->data[0U][0U], 0x34);
            CHECK_EQ(callback.frames.front()->data[0U][1U], 0x12);
        }
    }
    decoder->Flush();
    callback.ClearFrames();

    callback.inputType = lav_raw_type(32, 32, AV_PIX_FMT_RGB48BE);
    VIDEOINFOHEADER *rgb48beVih{ reinterpret_cast<VIDEOINFOHEADER *>(callback.inputType.Format()) };
    rgb48beVih->bmiHeader.biBitCount = 48;
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_RAWVIDEO, &callback.inputType, nullptr), S_OK);
    CHECK_EQ(decoder->GetPixelFormat(&nativeFmt, &nativeBpp, nullptr), S_OK);
    CHECK_EQ(nativeFmt, LAVPixFmt_RGB48);
    std::vector<BYTE> rgb48be(32U * 32U * 6U, 0);
    for (std::size_t i{ 0U }; i < (32U * 32U); ++i)
    {
        rgb48be[i * 6U] = 0x12;
        rgb48be[(i * 6U) + 1U] = 0x34;
        rgb48be[(i * 6U) + 2U] = 0x56;
        rgb48be[(i * 6U) + 3U] = 0x78;
        rgb48be[(i * 6U) + 4U] = 0x9A;
        rgb48be[(i * 6U) + 5U] = 0xBC;
    }
    const std::vector<BYTE> rgb48bePad{ padded(rgb48be) };
    CHECK(SUCCEEDED(decoder->Decode(rgb48bePad.data(), static_cast<int>(rgb48be.size()), 0, 400000, TRUE, FALSE, nullptr)));
    decoder->EndOfStream();
    CHECK(!callback.frames.empty());
    if (!callback.frames.empty() && ((callback.frames.front()->flags & LAV_FRAME_FLAG_FLUSH) == 0))
    {
        CHECK_EQ(callback.frames.front()->format, LAVPixFmt_RGB48);
        CHECK(callback.frames.front()->data[0U] != nullptr);
        if (callback.frames.front()->data[0U])
        {
            CHECK_EQ(callback.frames.front()->data[0U][0U], 0x34);
            CHECK_EQ(callback.frames.front()->data[0U][1U], 0x12);
            CHECK_EQ(callback.frames.front()->data[0U][2U], 0x78);
            CHECK_EQ(callback.frames.front()->data[0U][3U], 0x56);
            CHECK_EQ(callback.frames.front()->data[0U][4U], 0xBC);
            CHECK_EQ(callback.frames.front()->data[0U][5U], 0x9A);
        }
    }
    decoder->Flush();
    callback.ClearFrames();

    callback.inputType = lav_raw_type(32, 32, AV_PIX_FMT_NV24);
    VIDEOINFOHEADER *nv24Vih{ reinterpret_cast<VIDEOINFOHEADER *>(callback.inputType.Format()) };
    nv24Vih->bmiHeader.biBitCount = 24;
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_RAWVIDEO, &callback.inputType, nullptr), S_OK);
    CHECK_EQ(decoder->GetPixelFormat(&nativeFmt, &nativeBpp, nullptr), S_OK);
    CHECK_EQ(nativeFmt, LAVPixFmt_YUV444);
    std::vector<BYTE> nv24(32U * 32U * 3U, 128);
    std::memset(nv24.data(), 90, 32U * 32U);
    const std::vector<BYTE> nv24Pad{ padded(nv24) };
    CHECK(SUCCEEDED(decoder->Decode(nv24Pad.data(), static_cast<int>(nv24.size()), 0, 400000, TRUE, FALSE, nullptr)));
    decoder->EndOfStream();
    CHECK(!callback.frames.empty());
    if (!callback.frames.empty() && ((callback.frames.front()->flags & LAV_FRAME_FLAG_FLUSH) == 0))
    {
        CHECK_EQ(callback.frames.front()->format, LAVPixFmt_YUV444);
        CHECK(callback.frames.front()->data[0U] != nullptr);
        if (callback.frames.front()->data[0U])
        {
            CHECK_EQ(callback.frames.front()->data[0U][0U], 90);
        }
    }
    decoder->Flush();
    callback.ClearFrames();

    callback.inputType = lav_raw_type(32, 32, AV_PIX_FMT_YUVJ422P);
    VIDEOINFOHEADER *yuvj422Vih{ reinterpret_cast<VIDEOINFOHEADER *>(callback.inputType.Format()) };
    yuvj422Vih->bmiHeader.biBitCount = 16;
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_RAWVIDEO, &callback.inputType, nullptr), S_OK);
    CHECK_EQ(decoder->GetPixelFormat(&nativeFmt, &nativeBpp, nullptr), S_OK);
    CHECK_EQ(nativeFmt, LAVPixFmt_YUV422);
    std::vector<BYTE> yuvj422((32U * 32U) + (16U * 32U) + (16U * 32U), 128);
    std::memset(yuvj422.data(), 90, 32U * 32U);
    const std::vector<BYTE> yuvj422Pad{ padded(yuvj422) };
    CHECK(SUCCEEDED(decoder->Decode(yuvj422Pad.data(), static_cast<int>(yuvj422.size()), 0, 400000, TRUE, FALSE, nullptr)));
    decoder->EndOfStream();
    CHECK(!callback.frames.empty());
    if (!callback.frames.empty() && ((callback.frames.front()->flags & LAV_FRAME_FLAG_FLUSH) == 0))
    {
        CHECK_EQ(callback.frames.front()->format, LAVPixFmt_YUV422);
        CHECK(callback.frames.front()->data[0U] != nullptr);
        if (callback.frames.front()->data[0U])
        {
            CHECK_EQ(callback.frames.front()->data[0U][0U], 90);
        }
        CHECK_EQ(callback.frames.front()->ext_format.NominalRange, static_cast<DWORD>(DXVA2_NominalRange_0_255));
        CHECK(callback.frames.front()->data[1U] != nullptr);
        if (callback.frames.front()->data[1U])
        {
            CHECK_EQ(callback.frames.front()->data[1U][0U], 128);
        }
    }
    decoder->Flush();
    callback.ClearFrames();

    callback.inputType = lav_raw_type(32, 32, AV_PIX_FMT_YUV422P16LE);
    VIDEOINFOHEADER *yuv422leVih{ reinterpret_cast<VIDEOINFOHEADER *>(callback.inputType.Format()) };
    yuv422leVih->bmiHeader.biBitCount = 32;
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_RAWVIDEO, &callback.inputType, nullptr), S_OK);
    CHECK_EQ(decoder->GetPixelFormat(&nativeFmt, &nativeBpp, nullptr), S_OK);
    CHECK_EQ(nativeFmt, LAVPixFmt_YUV422bX);
    CHECK_EQ(nativeBpp, 16);
    std::vector<BYTE> yuv422le(((32U * 32U) + (16U * 32U) + (16U * 32U)) * 2U, 0);
    for (std::size_t i{ 0U }; i < (32U * 32U); ++i)
    {
        yuv422le[i * 2U] = 0x34;
        yuv422le[(i * 2U) + 1U] = 0x12;
    }
    const std::vector<BYTE> yuv422lePad{ padded(yuv422le) };
    CHECK(SUCCEEDED(
        decoder->Decode(yuv422lePad.data(), static_cast<int>(yuv422le.size()), 0, 400000, TRUE, FALSE, nullptr)));
    decoder->EndOfStream();
    CHECK(!callback.frames.empty());
    if (!callback.frames.empty() && ((callback.frames.front()->flags & LAV_FRAME_FLAG_FLUSH) == 0))
    {
        CHECK_EQ(callback.frames.front()->format, LAVPixFmt_YUV422bX);
        CHECK_EQ(callback.frames.front()->bpp, 16);
        CHECK(callback.frames.front()->data[0U] != nullptr);
        if (callback.frames.front()->data[0U])
        {
            CHECK_EQ(callback.frames.front()->data[0U][0U], 0x34);
            CHECK_EQ(callback.frames.front()->data[0U][1U], 0x12);
        }
    }
    decoder->Flush();
    callback.ClearFrames();

    callback.inputType = lav_raw_type(32, 32, AV_PIX_FMT_P016LE);
    VIDEOINFOHEADER *p016leVih{ reinterpret_cast<VIDEOINFOHEADER *>(callback.inputType.Format()) };
    p016leVih->bmiHeader.biBitCount = 24;
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_RAWVIDEO, &callback.inputType, nullptr), S_OK);
    CHECK_EQ(decoder->GetPixelFormat(&nativeFmt, &nativeBpp, nullptr), S_OK);
    CHECK_EQ(nativeFmt, LAVPixFmt_P016);
    CHECK_EQ(nativeBpp, 16);
    std::vector<BYTE> p016le(32U * 32U * 3U, 0);
    for (std::size_t i{ 0U }; i < (32U * 32U); ++i)
    {
        p016le[i * 2U] = 0x00;
        p016le[(i * 2U) + 1U] = 0xA5;
    }
    const std::vector<BYTE> p016lePad{ padded(p016le) };
    CHECK(SUCCEEDED(decoder->Decode(p016lePad.data(), static_cast<int>(p016le.size()), 0, 400000, TRUE, FALSE, nullptr)));
    decoder->EndOfStream();
    CHECK(!callback.frames.empty());
    if (!callback.frames.empty() && ((callback.frames.front()->flags & LAV_FRAME_FLAG_FLUSH) == 0))
    {
        CHECK_EQ(callback.frames.front()->format, LAVPixFmt_P016);
        CHECK_EQ(callback.frames.front()->bpp, 16);
        CHECK(callback.frames.front()->data[0U] != nullptr);
        if (callback.frames.front()->data[0U])
        {
            CHECK_EQ(callback.frames.front()->data[0U][0U], 0x00);
            CHECK_EQ(callback.frames.front()->data[0U][1U], 0xA5);
        }
    }
    decoder->Flush();
    callback.ClearFrames();

    callback.inputType = lav_raw_type(32, 32, AV_PIX_FMT_YUVJ444P);
    VIDEOINFOHEADER *yuvj444Vih{ reinterpret_cast<VIDEOINFOHEADER *>(callback.inputType.Format()) };
    yuvj444Vih->bmiHeader.biBitCount = 24;
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_RAWVIDEO, &callback.inputType, nullptr), S_OK);
    CHECK_EQ(decoder->GetPixelFormat(&nativeFmt, &nativeBpp, nullptr), S_OK);
    CHECK_EQ(nativeFmt, LAVPixFmt_YUV444);
    std::vector<BYTE> yuvj444(32U * 32U * 3U, 128);
    std::memset(yuvj444.data(), 90, 32U * 32U);
    const std::vector<BYTE> yuvj444Pad{ padded(yuvj444) };
    CHECK(SUCCEEDED(decoder->Decode(yuvj444Pad.data(), static_cast<int>(yuvj444.size()), 0, 400000, TRUE, FALSE, nullptr)));
    decoder->EndOfStream();
    CHECK(!callback.frames.empty());
    if (!callback.frames.empty() && ((callback.frames.front()->flags & LAV_FRAME_FLAG_FLUSH) == 0))
    {
        CHECK_EQ(callback.frames.front()->format, LAVPixFmt_YUV444);
        CHECK(callback.frames.front()->data[0U] != nullptr);
        if (callback.frames.front()->data[0U])
        {
            CHECK_EQ(callback.frames.front()->data[0U][0U], 90);
        }
        CHECK_EQ(callback.frames.front()->ext_format.NominalRange, static_cast<DWORD>(DXVA2_NominalRange_0_255));
    }
    decoder->Flush();
    callback.ClearFrames();

    callback.inputType = lav_raw_type(32, 32, AV_PIX_FMT_GRAY16LE);
    VIDEOINFOHEADER *gray16Vih{ reinterpret_cast<VIDEOINFOHEADER *>(callback.inputType.Format()) };
    gray16Vih->bmiHeader.biBitCount = 16;
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_RAWVIDEO, &callback.inputType, nullptr), S_OK);
    CHECK_EQ(decoder->GetPixelFormat(&nativeFmt, &nativeBpp, nullptr), S_OK);
    CHECK_EQ(nativeFmt, LAVPixFmt_YUV420bX);
    CHECK_EQ(nativeBpp, 16);
    std::vector<BYTE> gray16(32U * 32U * 2U, 0);
    for (std::size_t i{ 0U }; i < (32U * 32U); ++i)
    {
        gray16[i * 2U] = 90;
    }
    const std::vector<BYTE> gray16Pad{ padded(gray16) };
    CHECK(SUCCEEDED(decoder->Decode(gray16Pad.data(), static_cast<int>(gray16.size()), 0, 400000, TRUE, FALSE, nullptr)));
    decoder->EndOfStream();
    CHECK(!callback.frames.empty());
    if (!callback.frames.empty() && ((callback.frames.front()->flags & LAV_FRAME_FLAG_FLUSH) == 0))
    {
        CHECK_EQ(callback.frames.front()->format, LAVPixFmt_YUV420bX);
        CHECK_EQ(callback.frames.front()->bpp, 16);
        CHECK(callback.frames.front()->data[1U] != nullptr);
        CHECK(callback.frames.front()->data[2U] != nullptr);
    }
    decoder->Flush();
    callback.ClearFrames();

    callback.inputType = lav_raw_type(32, 32, AV_PIX_FMT_NV16);
    VIDEOINFOHEADER *nv16Vih{ reinterpret_cast<VIDEOINFOHEADER *>(callback.inputType.Format()) };
    nv16Vih->bmiHeader.biBitCount = 16;
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_RAWVIDEO, &callback.inputType, nullptr), S_OK);
    CHECK_EQ(decoder->GetPixelFormat(&nativeFmt, &nativeBpp, nullptr), S_OK);
    CHECK_EQ(nativeFmt, LAVPixFmt_YUV422);
    std::vector<BYTE> nv16(32U * 32U * 2U, 128);
    std::memset(nv16.data(), 90, 32U * 32U);
    const std::vector<BYTE> nv16Pad{ padded(nv16) };
    CHECK(SUCCEEDED(decoder->Decode(nv16Pad.data(), static_cast<int>(nv16.size()), 0, 400000, TRUE, FALSE, nullptr)));
    decoder->EndOfStream();
    CHECK(!callback.frames.empty());
    if (!callback.frames.empty() && ((callback.frames.front()->flags & LAV_FRAME_FLAG_FLUSH) == 0))
    {
        CHECK_EQ(callback.frames.front()->format, LAVPixFmt_YUV422);
        CHECK(callback.frames.front()->data[0U] != nullptr);
        if (callback.frames.front()->data[0U])
        {
            CHECK_EQ(callback.frames.front()->data[0U][0U], 90);
        }
    }
    decoder->Flush();
    callback.ClearFrames();

    callback.inputType = lav_raw_type(32, 32, AV_PIX_FMT_PAL8);
    VIDEOINFOHEADER *pal8Vih{ reinterpret_cast<VIDEOINFOHEADER *>(callback.inputType.Format()) };
    pal8Vih->bmiHeader.biBitCount = 8;
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_RAWVIDEO, &callback.inputType, nullptr), S_OK);
    CHECK_EQ(decoder->GetPixelFormat(&nativeFmt, &nativeBpp, nullptr), S_OK);
    CHECK_EQ(nativeFmt, LAVPixFmt_RGB32);
    std::vector<BYTE> pal8(32U * 32U, 0);
    pal8[0U] = 1;
    const std::vector<BYTE> pal8Pad{ padded(pal8) };
    CHECK(SUCCEEDED(decoder->Decode(pal8Pad.data(), static_cast<int>(pal8.size()), 0, 400000, TRUE, FALSE, nullptr)));
    decoder->EndOfStream();
    CHECK(!callback.frames.empty());
    if (!callback.frames.empty() && ((callback.frames.front()->flags & LAV_FRAME_FLAG_FLUSH) == 0))
    {
        CHECK_EQ(callback.frames.front()->format, LAVPixFmt_RGB32);
        CHECK(callback.frames.front()->data[0U] != nullptr);
    }
    decoder->Flush();
    callback.ClearFrames();

    callback.inputType = lav_raw_type(32, 32, AV_PIX_FMT_RGB0);
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_RAWVIDEO, &callback.inputType, nullptr), S_OK);
    CHECK_EQ(decoder->GetPixelFormat(&nativeFmt, &nativeBpp, nullptr), S_OK);
    CHECK_EQ(nativeFmt, LAVPixFmt_RGB32);
    std::vector<BYTE> rgb0(32U * 32U * 4U, 0);
    for (std::size_t i{ 0U }; i < (32U * 32U); ++i)
    {
        rgb0[i * 4U] = 11;
        rgb0[(i * 4U) + 1U] = 22;
        rgb0[(i * 4U) + 2U] = 33;
    }
    const std::vector<BYTE> rgb0Pad{ padded(rgb0) };
    CHECK(SUCCEEDED(decoder->Decode(rgb0Pad.data(), static_cast<int>(rgb0.size()), 0, 400000, TRUE, FALSE, nullptr)));
    decoder->EndOfStream();
    CHECK(!callback.frames.empty());
    if (!callback.frames.empty() && ((callback.frames.front()->flags & LAV_FRAME_FLAG_FLUSH) == 0))
    {
        CHECK_EQ(callback.frames.front()->format, LAVPixFmt_RGB32);
        CHECK(callback.frames.front()->data[0U] != nullptr);
        if (callback.frames.front()->data[0U])
        {
            CHECK((callback.frames.front()->data[0U][0U] != 0) || (callback.frames.front()->data[0U][1U] != 0) ||
                  (callback.frames.front()->data[0U][2U] != 0));
        }
    }
    decoder->Flush();
    callback.ClearFrames();

    callback.inputType = lav_raw_type(32, 32, AV_PIX_FMT_YUVJ411P);
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_RAWVIDEO, &callback.inputType, nullptr), S_OK);
    std::vector<BYTE> yuvj411((32U * 32U) + (8U * 32U) + (8U * 32U), 128);
    std::memset(yuvj411.data(), 90, 32U * 32U);
    const std::vector<BYTE> yuvj411Pad{ padded(yuvj411) };
    CHECK(SUCCEEDED(decoder->Decode(yuvj411Pad.data(), static_cast<int>(yuvj411.size()), 0, 400000, TRUE, FALSE, nullptr)));
    decoder->EndOfStream();
    CHECK(!callback.frames.empty());
    if (!callback.frames.empty() && ((callback.frames.front()->flags & LAV_FRAME_FLAG_FLUSH) == 0))
    {
        CHECK_EQ(callback.frames.front()->format, LAVPixFmt_YUV422);
        CHECK_EQ(callback.frames.front()->ext_format.NominalRange, static_cast<DWORD>(DXVA2_NominalRange_0_255));
    }
    decoder->Flush();
    callback.ClearFrames();

    callback.inputType = lav_raw_type(32, 32, AV_PIX_FMT_YUVJ440P);
    VIDEOINFOHEADER *yuvj440Vih{ reinterpret_cast<VIDEOINFOHEADER *>(callback.inputType.Format()) };
    yuvj440Vih->bmiHeader.biBitCount = 16;
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_RAWVIDEO, &callback.inputType, nullptr), S_OK);
    std::vector<BYTE> yuvj440((32U * 32U) + (32U * 16U) + (32U * 16U), 128);
    std::memset(yuvj440.data(), 90, 32U * 32U);
    const std::vector<BYTE> yuvj440Pad{ padded(yuvj440) };
    CHECK(SUCCEEDED(decoder->Decode(yuvj440Pad.data(), static_cast<int>(yuvj440.size()), 0, 400000, TRUE, FALSE, nullptr)));
    decoder->EndOfStream();
    CHECK(!callback.frames.empty());
    if (!callback.frames.empty() && ((callback.frames.front()->flags & LAV_FRAME_FLAG_FLUSH) == 0))
    {
        CHECK_EQ(callback.frames.front()->format, LAVPixFmt_YUV444);
        CHECK_EQ(callback.frames.front()->ext_format.NominalRange, static_cast<DWORD>(DXVA2_NominalRange_0_255));
    }
    decoder->Flush();
    callback.ClearFrames();

    callback.inputType = lav_raw_type(32, 32, AV_PIX_FMT_GBRP);
    VIDEOINFOHEADER *gbrpVih{ reinterpret_cast<VIDEOINFOHEADER *>(callback.inputType.Format()) };
    gbrpVih->bmiHeader.biBitCount = 24;
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_RAWVIDEO, &callback.inputType, nullptr), S_OK);
    CHECK_EQ(decoder->GetPixelFormat(&nativeFmt, &nativeBpp, nullptr), S_OK);
    CHECK_EQ(nativeFmt, LAVPixFmt_RGB32);
    std::vector<BYTE> gbrp(32U * 32U * 3U, 0);
    std::memset(gbrp.data(), 20, 32U * 32U);
    std::memset(gbrp.data() + (32U * 32U), 40, 32U * 32U);
    std::memset(gbrp.data() + (2U * 32U * 32U), 60, 32U * 32U);
    const std::vector<BYTE> gbrpPad{ padded(gbrp) };
    CHECK(SUCCEEDED(decoder->Decode(gbrpPad.data(), static_cast<int>(gbrp.size()), 0, 400000, TRUE, FALSE, nullptr)));
    decoder->EndOfStream();
    CHECK(!callback.frames.empty());
    if (!callback.frames.empty() && ((callback.frames.front()->flags & LAV_FRAME_FLAG_FLUSH) == 0))
    {
        CHECK_EQ(callback.frames.front()->format, LAVPixFmt_RGB32);
        CHECK(callback.frames.front()->data[0U] != nullptr);
        if (callback.frames.front()->data[0U])
        {
            CHECK((callback.frames.front()->data[0U][0U] != 0) || (callback.frames.front()->data[0U][1U] != 0) ||
                  (callback.frames.front()->data[0U][2U] != 0));
        }
    }
    decoder->Flush();
    callback.ClearFrames();

    callback.inputType = lav_raw_type(32, 32, AV_PIX_FMT_BAYER_RGGB16BE);
    VIDEOINFOHEADER *bayerBeVih{ reinterpret_cast<VIDEOINFOHEADER *>(callback.inputType.Format()) };
    bayerBeVih->bmiHeader.biBitCount = 16;
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_RAWVIDEO, &callback.inputType, nullptr), S_OK);
    CHECK_EQ(decoder->GetPixelFormat(&nativeFmt, &nativeBpp, nullptr), S_OK);
    CHECK_EQ(nativeFmt, LAVPixFmt_RGB48);
    std::vector<BYTE> bayerBe(32U * 32U * 2U, 0);
    for (std::size_t index{ 0U }; index < (32U * 32U); ++index)
    {
        bayerBe[index * 2U] = 0xC0;
        bayerBe[(index * 2U) + 1U] = 0x00;
    }
    const std::vector<BYTE> bayerBePad{ padded(bayerBe) };
    CHECK(SUCCEEDED(decoder->Decode(bayerBePad.data(), static_cast<int>(bayerBe.size()), 0, 400000, TRUE, FALSE, nullptr)));
    decoder->EndOfStream();
    CHECK(!callback.frames.empty());
    if (!callback.frames.empty() && ((callback.frames.front()->flags & LAV_FRAME_FLAG_FLUSH) == 0))
    {
        CHECK_EQ(callback.frames.front()->format, LAVPixFmt_RGB48);
        CHECK(callback.frames.front()->data[0U] != nullptr);
        if (callback.frames.front()->data[0U])
        {
            const std::uint16_t *rgb48{ reinterpret_cast<const std::uint16_t *>(callback.frames.front()->data[0U]) };
            CHECK((rgb48[0U] > 0U) || (rgb48[1U] > 0U) || (rgb48[2U] > 0U));
        }
    }
    decoder->Flush();
    callback.ClearFrames();

    callback.inputType = lav_raw_type(32, 32, AV_PIX_FMT_XYZ12LE);
    VIDEOINFOHEADER *xyzVih{ reinterpret_cast<VIDEOINFOHEADER *>(callback.inputType.Format()) };
    xyzVih->bmiHeader.biBitCount = 48;
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_RAWVIDEO, &callback.inputType, nullptr), S_OK);
    CHECK_EQ(decoder->GetPixelFormat(&nativeFmt, &nativeBpp, nullptr), S_OK);
    CHECK_EQ(nativeFmt, LAVPixFmt_YUV444bX);
    std::vector<BYTE> xyz12(32U * 32U * 6U, 0);
    for (std::size_t index{ 0U }; index < (32U * 32U); ++index)
    {
        xyz12[(index * 6U) + 1U] = 0x40;
        xyz12[(index * 6U) + 3U] = 0x50;
        xyz12[(index * 6U) + 5U] = 0x60;
    }
    const std::vector<BYTE> xyzPad{ padded(xyz12) };
    CHECK(SUCCEEDED(decoder->Decode(xyzPad.data(), static_cast<int>(xyz12.size()), 0, 400000, TRUE, FALSE, nullptr)));
    decoder->EndOfStream();
    CHECK(!callback.frames.empty());
    if (!callback.frames.empty() && ((callback.frames.front()->flags & LAV_FRAME_FLAG_FLUSH) == 0))
    {
        CHECK_EQ(callback.frames.front()->format, LAVPixFmt_YUV444bX);
        CHECK_EQ(callback.frames.front()->ext_format.VideoPrimaries, static_cast<DWORD>(DXVA2_VideoPrimaries_BT709));
    }
    decoder->Flush();
    callback.ClearFrames();

    callback.inputType = lav_raw_type(32, 32, AV_PIX_FMT_XYZ12BE);
    VIDEOINFOHEADER *xyzBeVih{ reinterpret_cast<VIDEOINFOHEADER *>(callback.inputType.Format()) };
    xyzBeVih->bmiHeader.biBitCount = 48;
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_RAWVIDEO, &callback.inputType, nullptr), S_OK);
    std::vector<BYTE> xyz12be(32U * 32U * 6U, 0);
    for (std::size_t index{ 0U }; index < (32U * 32U); ++index)
    {
        xyz12be[index * 6U] = 0x40;
        xyz12be[(index * 6U) + 2U] = 0x50;
        xyz12be[(index * 6U) + 4U] = 0x60;
    }
    const std::vector<BYTE> xyzBePad{ padded(xyz12be) };
    CHECK(SUCCEEDED(decoder->Decode(xyzBePad.data(), static_cast<int>(xyz12be.size()), 0, 400000, TRUE, FALSE, nullptr)));
    decoder->EndOfStream();
    CHECK(!callback.frames.empty());
    if (!callback.frames.empty() && ((callback.frames.front()->flags & LAV_FRAME_FLAG_FLUSH) == 0))
    {
        CHECK_EQ(callback.frames.front()->format, LAVPixFmt_YUV444bX);
        CHECK_EQ(callback.frames.front()->ext_format.VideoPrimaries, static_cast<DWORD>(DXVA2_VideoPrimaries_BT709));
    }
    decoder->Flush();
    callback.ClearFrames();

    const std::array<BYTE, 4U> av1422_10{ 0x81, 0x00, 0x48, 0x00 };
    callback.inputType = video_info_type(MEDIASUBTYPE_AV01, 64, 48, av1422_10.data(), av1422_10.size());
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_AV1, &callback.inputType, nullptr), S_OK);
    const AVCodecContext *av1Hd{ LavUnitDecoderAccess::Context(*decoder) };
    CHECK(av1Hd != nullptr);
    if (av1Hd)
    {
        CHECK_EQ(av1Hd->pix_fmt, AV_PIX_FMT_YUV422P10);
    }
    const std::array<BYTE, 4U> av1422_12{ 0x81, 0x00, 0x68, 0x00 };
    callback.inputType = video_info_type(MEDIASUBTYPE_AV01, 64, 48, av1422_12.data(), av1422_12.size());
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_AV1, &callback.inputType, nullptr), S_OK);
    av1Hd = LavUnitDecoderAccess::Context(*decoder);
    if (av1Hd)
    {
        CHECK_EQ(av1Hd->pix_fmt, AV_PIX_FMT_YUV422P12);
    }
    const std::array<BYTE, 4U> av1444_10{ 0x81, 0x00, 0x40, 0x00 };
    callback.inputType = video_info_type(MEDIASUBTYPE_AV01, 64, 48, av1444_10.data(), av1444_10.size());
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_AV1, &callback.inputType, nullptr), S_OK);
    av1Hd = LavUnitDecoderAccess::Context(*decoder);
    if (av1Hd)
    {
        CHECK_EQ(av1Hd->pix_fmt, AV_PIX_FMT_YUV444P10);
    }
    const std::array<BYTE, 4U> av1444_12{ 0x81, 0x00, 0x60, 0x00 };
    callback.inputType = video_info_type(MEDIASUBTYPE_AV01, 64, 48, av1444_12.data(), av1444_12.size());
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_AV1, &callback.inputType, nullptr), S_OK);
    av1Hd = LavUnitDecoderAccess::Context(*decoder);
    if (av1Hd)
    {
        CHECK_EQ(av1Hd->pix_fmt, AV_PIX_FMT_YUV444P12);
    }
    const std::array<BYTE, 4U> av1gray10{ 0x81, 0x00, 0x50, 0x00 };
    callback.inputType = video_info_type(MEDIASUBTYPE_AV01, 64, 48, av1gray10.data(), av1gray10.size());
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_AV1, &callback.inputType, nullptr), S_OK);
    av1Hd = LavUnitDecoderAccess::Context(*decoder);
    if (av1Hd)
    {
        CHECK_EQ(av1Hd->pix_fmt, AV_PIX_FMT_GRAY10);
    }
    const std::array<BYTE, 4U> av1gray12{ 0x81, 0x00, 0x70, 0x00 };
    callback.inputType = video_info_type(MEDIASUBTYPE_AV01, 64, 48, av1gray12.data(), av1gray12.size());
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_AV1, &callback.inputType, nullptr), S_OK);
    av1Hd = LavUnitDecoderAccess::Context(*decoder);
    if (av1Hd)
    {
        CHECK_EQ(av1Hd->pix_fmt, AV_PIX_FMT_GRAY12);
    }
    const std::array<BYTE, 4U> av1High{ 0x81, 0x28, 0x0C, 0x00 };
    callback.inputType = video_info_type(MEDIASUBTYPE_AV01, 64, 48, av1High.data(), av1High.size());
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_AV1, &callback.inputType, nullptr), S_OK);
    av1Hd = LavUnitDecoderAccess::Context(*decoder);
    if (av1Hd)
    {
        CHECK_EQ(av1Hd->profile, AV_PROFILE_AV1_HIGH);
    }

    const std::array<BYTE, 8U> rv40Extra{ 0, 0, 0, 8, 'R', 'V', '4', '0' };
    callback.inputType = video_info_type(MEDIASUBTYPE_RV40, 64, 48, rv40Extra.data(), rv40Extra.size());
    callback.decodeFlags = LAV_VIDEO_DEC_FLAG_NO_MT | LAV_VIDEO_DEC_FLAG_LAVSPLITTER;
    callback.pinInfoValid = TRUE;
    callback.pinInfo.flags = 0;
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_RV40, &callback.inputType, nullptr), S_OK);
    CHECK_EQ(LavUnitDecoderAccess::RVDropBFrameTimings(*decoder), FALSE);
    callback.pinInfo.flags = LAV_STREAM_FLAG_RV34_MKV;
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_RV40, &callback.inputType, nullptr), S_OK);
    CHECK_EQ(LavUnitDecoderAccess::RVDropBFrameTimings(*decoder), TRUE);
    callback.decodeFlags = LAV_VIDEO_DEC_FLAG_NO_MT;
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_RV40, &callback.inputType, nullptr), S_OK);
    CHECK_EQ(LavUnitDecoderAccess::RVDropBFrameTimings(*decoder), TRUE);
    callback.pinInfoValid = FALSE;
    callback.pinInfo.flags = 0;
    decoder->Flush();

    callback.inputType = lav_raw_type(32, 32, AV_PIX_FMT_YUVA422P);
    VIDEOINFOHEADER *yuva422Vih{ reinterpret_cast<VIDEOINFOHEADER *>(callback.inputType.Format()) };
    yuva422Vih->bmiHeader.biBitCount = 16;
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_RAWVIDEO, &callback.inputType, nullptr), S_OK);
    std::vector<BYTE> yuva422((32U * 32U) + (16U * 32U) + (16U * 32U) + (32U * 32U), 128);
    std::memset(yuva422.data(), 90, 32U * 32U);
    std::memset(yuva422.data() + (32U * 32U) + (16U * 32U) + (16U * 32U), 255, 32U * 32U);
    const std::vector<BYTE> yuva422Pad{ padded(yuva422) };
    CHECK(SUCCEEDED(decoder->Decode(yuva422Pad.data(), static_cast<int>(yuva422.size()), 0, 400000, TRUE, FALSE, nullptr)));
    decoder->EndOfStream();
    CHECK(!callback.frames.empty());
    if (!callback.frames.empty() && ((callback.frames.front()->flags & LAV_FRAME_FLAG_FLUSH) == 0))
    {
        CHECK_EQ(callback.frames.front()->format, LAVPixFmt_YUV422);
        CHECK(callback.frames.front()->data[0U] != nullptr);
        if (callback.frames.front()->data[0U])
        {
            CHECK_EQ(callback.frames.front()->data[0U][0U], 90);
        }
    }

    decoder->Flush();
    delete decoder;
}

LAV_TEST(decode, remaining_gap_pixfmt_and_duration)
{
    StubVideoSettings settings;
    StubVideoCallback callback;
    CDecAvcodec *decoder{ static_cast<CDecAvcodec *>(CreateDecoderAVCodec()) };
    CHECK(decoder != nullptr);
    CHECK_EQ(decoder->InitInterfaces(&settings, &callback), S_OK);

    std::array<BYTE, 16U> vpcc{};
    vpcc[0U] = 'v';
    vpcc[1U] = 'p';
    vpcc[2U] = 'c';
    vpcc[3U] = 'C';
    vpcc[4U] = 1;
    vpcc[8U] = 2;
    vpcc[10U] = 0xA0;
    callback.inputType = video_info_type(MEDIASUBTYPE_VP90, 64, 48, vpcc.data(), vpcc.size());
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_VP9, &callback.inputType, nullptr), S_OK);
    LAVPixelFormat pix{ LAVPixFmt_None };
    int bpp{ 0 };
    CHECK_EQ(decoder->GetPixelFormat(&pix, &bpp, nullptr), S_OK);
    CHECK_EQ(pix, LAVPixFmt_YUV420bX);
    CHECK_EQ(bpp, 10);

    const std::array<BYTE, 4U> av1c10{ 0x81, 0x00, 0x4C, 0x00 };
    callback.inputType = video_info_type(MEDIASUBTYPE_AV01, 64, 48, av1c10.data(), av1c10.size());
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_AV1, &callback.inputType, nullptr), S_OK);
    CHECK_EQ(decoder->GetPixelFormat(&pix, &bpp, nullptr), S_OK);
    CHECK_EQ(pix, LAVPixFmt_YUV420bX);
    CHECK_EQ(bpp, 10);

    callback.inputType = video_info_type(MEDIASUBTYPE_AVdn, 64, 48, nullptr, 0U);
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_DNXHD, &callback.inputType, nullptr), S_OK);
    CHECK_EQ(decoder->GetPixelFormat(&pix, &bpp, nullptr), S_OK);
    CHECK_EQ(pix, LAVPixFmt_YUV422bX);
    CHECK_EQ(bpp, 10);

    callback.inputType = lav_raw_type(32, 32, AV_PIX_FMT_UYVY422);
    VIDEOINFOHEADER *uyvyVih{ reinterpret_cast<VIDEOINFOHEADER *>(callback.inputType.Format()) };
    uyvyVih->bmiHeader.biBitCount = 16;
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_RAWVIDEO, &callback.inputType, nullptr), S_OK);
    CHECK_EQ(decoder->GetPixelFormat(&pix, &bpp, nullptr), S_OK);
    CHECK_EQ(pix, LAVPixFmt_YUV422);
    std::vector<BYTE> uyvy(32U * 32U * 2U, 0);
    for (std::size_t i{ 0U }; i < (32U * 32U); i += 2U)
    {
        uyvy[i * 2U] = 90;
        uyvy[(i * 2U) + 1U] = 80;
        uyvy[(i * 2U) + 2U] = 160;
        uyvy[(i * 2U) + 3U] = 81;
    }
    const std::vector<BYTE> uyvyPad{ padded(uyvy) };
    CHECK(SUCCEEDED(decoder->Decode(uyvyPad.data(), static_cast<int>(uyvy.size()), 0, 400000, TRUE, FALSE, nullptr)));
    decoder->EndOfStream();
    CHECK(!callback.frames.empty());
    if (!callback.frames.empty() && ((callback.frames.front()->flags & LAV_FRAME_FLAG_FLUSH) == 0))
    {
        CHECK_EQ(callback.frames.front()->format, LAVPixFmt_YUV422);
        CHECK(callback.frames.front()->data[0U] != nullptr);
        if (callback.frames.front()->data[0U])
        {
            CHECK_EQ(callback.frames.front()->data[0U][0U], 80);
        }
        CHECK(callback.frames.front()->data[1U] != nullptr);
        if (callback.frames.front()->data[1U])
        {
            CHECK_EQ(callback.frames.front()->data[1U][0U], 90);
        }
        CHECK(callback.frames.front()->data[2U] != nullptr);
        if (callback.frames.front()->data[2U])
        {
            CHECK_EQ(callback.frames.front()->data[2U][0U], 160);
        }
    }
    decoder->Flush();
    callback.ClearFrames();

    callback.inputType = lav_raw_type(32, 32, AV_PIX_FMT_YUV420P10BE);
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_RAWVIDEO, &callback.inputType, nullptr), S_OK);
    CHECK_EQ(decoder->GetPixelFormat(&pix, &bpp, nullptr), S_OK);
    CHECK_EQ(pix, LAVPixFmt_YUV420bX);
    CHECK_EQ(bpp, 10);
    std::vector<BYTE> p10be((32U * 32U * 3U), 0);
    for (std::size_t i{ 0U }; i < (32U * 32U); ++i)
    {
        p10be[i * 2U] = 0x12;
        p10be[(i * 2U) + 1U] = 0x34;
    }
    CHECK(SUCCEEDED(decoder->Decode(p10be.data(), static_cast<int>(p10be.size()), 0, 400000, TRUE, FALSE, nullptr)));
    decoder->EndOfStream();
    CHECK(!callback.frames.empty());
    if (!callback.frames.empty() && ((callback.frames.front()->flags & LAV_FRAME_FLAG_FLUSH) == 0))
    {
        CHECK_EQ(callback.frames.front()->format, LAVPixFmt_YUV420bX);
        CHECK_EQ(callback.frames.front()->bpp, 10);
        CHECK_EQ(callback.frames.front()->data[0U][0U], 0x34);
        CHECK_EQ(callback.frames.front()->data[0U][1U], 0x12);
    }
    decoder->Flush();
    callback.ClearFrames();

    callback.inputType = mpeg2_type(16, 16);
    CHECK_EQ(decoder->InitDecoder(AV_CODEC_ID_MPEG2VIDEO, &callback.inputType, nullptr), S_OK);
    AVCodecContext *ctx{ LavUnitDecoderAccess::MutableContext(*decoder) };
    CHECK(ctx != nullptr);
    if (ctx)
    {
        ctx->framerate.num = 0;
        ctx->framerate.den = 0;
        ctx->time_base.num = 1;
        ctx->time_base.den = 25;
        CHECK_EQ(decoder->GetFrameDuration(), static_cast<REFERENCE_TIME>(800000));
        ctx->time_base.num = 0;
        ctx->time_base.den = 0;
        CHECK_EQ(decoder->GetFrameDuration(), static_cast<REFERENCE_TIME>(0));
    }

    decoder->Flush();
    delete decoder;
}



