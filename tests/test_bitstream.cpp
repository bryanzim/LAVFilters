#include "harness.h"

#include "BitWriter.h"
#include "prefix.h"

#include "AnnexBConverter.h"
#include "ByteParser.h"
#include "ExtradataParser.h"
#include "H264Nalu.h"
#include "H264SequenceParser.h"
#include "HEVCSequenceParser.h"
#include "LAVFVideoHelper.h"
#include "MPEG2HeaderParser.h"
#include "VC1HeaderParser.h"

#include "BitstreamParser.h"
#include "UnitFixtures.h"
#include "parser/dts.h"
#include "parser/parser.h"

#include <array>
#include <vector>

namespace
{
std::vector<BYTE> annexb_nal(const BYTE nal, const std::vector<BYTE> &payload, const bool four_byte)
{
    std::vector<BYTE> out;
    if (four_byte)
    {
        out.push_back(0);
    }
    out.push_back(0);
    out.push_back(0);
    out.push_back(1);
    out.push_back(nal);
    out.insert(out.end(), payload.begin(), payload.end());
    return out;
}

std::vector<BYTE> length_nal(const int nal_size, const BYTE nal, const std::vector<BYTE> &payload)
{
    std::vector<BYTE> out(static_cast<std::size_t>(nal_size), 0);
    const unsigned len{ static_cast<unsigned>(payload.size() + 1U) };
    for (int i{ 0 }; i < nal_size; ++i)
    {
        out[static_cast<std::size_t>(nal_size - 1 - i)] = static_cast<BYTE>((len >> (8 * i)) & 0xffU);
    }
    out.push_back(nal);
    out.insert(out.end(), payload.begin(), payload.end());
    return out;
}

std::vector<BYTE> h264_sps(const int profile, const int level, const int chroma, const int luma_minus8,
                           const int chroma_minus8, const int refs, const bool interlaced, const bool vui,
                           const int ar_idc, const int primaries, const int trc, const int matrix, const int full_range)
{
    BitWriter w;
    w.write(static_cast<std::uint32_t>(profile), 8);
    w.write(0, 8);
    w.write(static_cast<std::uint32_t>(level), 8);
    w.write_ue(0);
    if ((profile == 100) || (profile == 110) || (profile == 122) || (profile == 244) || (profile == 44) ||
        (profile == 83) || (profile == 86) || (profile == 118) || (profile == 128) || (profile == 144))
    {
        w.write_ue(static_cast<std::uint32_t>(chroma));
        if (chroma == 3)
        {
            w.write(0, 1);
        }
        w.write_ue(static_cast<std::uint32_t>(luma_minus8));
        w.write_ue(static_cast<std::uint32_t>(chroma_minus8));
        w.write(0, 1);
        w.write(0, 1);
    }
    w.write_ue(0);
    w.write_ue(0);
    w.write_ue(0);
    w.write_ue(static_cast<std::uint32_t>(refs));
    w.write(0, 1);
    w.write_ue(9);
    w.write_ue(7);
    w.write(interlaced ? 0U : 1U, 1);
    if (interlaced)
    {
        w.write(0, 1);
    }
    w.write(1, 1);
    w.write(0, 1);
    w.write(vui ? 1U : 0U, 1);
    if (vui)
    {
        w.write(1, 1);
        w.write(static_cast<std::uint32_t>(ar_idc), 8);
        if (ar_idc == 255)
        {
            w.write(4, 16);
            w.write(3, 16);
        }
        w.write(0, 1);
        w.write(1, 1);
        w.write(5, 3);
        w.write(static_cast<std::uint32_t>(full_range), 1);
        w.write(1, 1);
        w.write(static_cast<std::uint32_t>(primaries), 8);
        w.write(static_cast<std::uint32_t>(trc), 8);
        w.write(static_cast<std::uint32_t>(matrix), 8);
    }
    w.rbsp_trailing();
    return std::vector<BYTE>(w.bytes().begin(), w.bytes().end());
}

std::vector<BYTE> hevc_sps(const int profile, const int level, const int chroma, const int bitdepth_minus8,
                           const int max_sub_layers, const int rext, const bool conf_window, const bool compat_upgrade)
{
    BitWriter w;
    w.write(0, 4);
    w.write(static_cast<std::uint32_t>(max_sub_layers), 3);
    w.write(1, 1);
    w.write(0, 2);
    w.write(0, 1);
    w.write(static_cast<std::uint32_t>(profile), 5);
    for (int i{ 0 }; i < 32; ++i)
    {
        const bool flag{ (compat_upgrade && (i == 1)) || ((profile != 0) && (i == profile)) };
        w.write(flag ? 1U : 0U, 1);
    }
    w.write(1, 1);
    w.write(0, 1);
    w.write(1, 1);
    w.write(1, 1);
    if (profile == 4)
    {
        w.write(static_cast<std::uint32_t>(rext), 8);
        w.write(0, 1);
        w.write(0, 17);
        w.write(0, 17);
    }
    else
    {
        w.write(0, 21);
        w.write(0, 22);
    }
    w.write(0, 1);
    w.write(static_cast<std::uint32_t>(level), 8);
    for (int i{ 0 }; i < max_sub_layers; ++i)
    {
        w.write(0, 1);
        w.write(0, 1);
    }
    if (max_sub_layers > 0)
    {
        for (int i{ max_sub_layers }; i < 8; ++i)
        {
            w.write(0, 2);
        }
    }
    w.write_ue(0);
    w.write_ue(static_cast<std::uint32_t>(chroma));
    if (chroma == 3)
    {
        w.write(0, 1);
    }
    w.write_ue(64);
    w.write_ue(64);
    w.write(conf_window ? 1U : 0U, 1);
    if (conf_window)
    {
        w.write_ue(0);
        w.write_ue(1);
        w.write_ue(0);
        w.write_ue(1);
    }
    w.write_ue(static_cast<std::uint32_t>(bitdepth_minus8));
    w.write_ue(static_cast<std::uint32_t>(bitdepth_minus8));
    w.rbsp_trailing();
    return std::vector<BYTE>(w.bytes().begin(), w.bytes().end());
}

std::vector<BYTE> hevc_nal(const std::vector<BYTE> &payload)
{
    std::vector<BYTE> out{ 0, 0, 0, 1, 0x42, 0x01 };
    out.insert(out.end(), payload.begin(), payload.end());
    return out;
}

std::vector<BYTE> mpeg_seq(const bool matrices)
{
    BitWriter w;
    w.write(64, 12);
    w.write(64, 12);
    w.write(1, 4);
    w.write(3, 4);
    w.write(1000, 18);
    w.write(1, 1);
    w.write(16, 10);
    w.write(0, 1);
    w.write(matrices ? 1U : 0U, 1);
    if (matrices)
    {
        for (int i{ 0 }; i < 64; ++i)
        {
            w.write(16, 8);
        }
    }
    w.write(0, 1);
    w.rbsp_trailing();
    std::vector<BYTE> out{ 0, 0, 1, 0xB3 };
    out.insert(out.end(), w.bytes().begin(), w.bytes().end());
    return out;
}

std::vector<BYTE> mpeg_seq_nonintra()
{
    BitWriter w;
    w.write(64, 12);
    w.write(64, 12);
    w.write(1, 4);
    w.write(3, 4);
    w.write(1000, 18);
    w.write(1, 1);
    w.write(16, 10);
    w.write(0, 1);
    w.write(0, 1);
    w.write(1, 1);
    for (int i{ 0 }; i < 64; ++i)
    {
        w.write(16, 8);
    }
    w.rbsp_trailing();
    std::vector<BYTE> out{ 0, 0, 1, 0xB3 };
    out.insert(out.end(), w.bytes().begin(), w.bytes().end());
    return out;
}

std::vector<BYTE> mpeg_ext(const bool interlaced = false, const int chroma = 1)
{
    BitWriter w;
    w.write(1, 4);
    w.write(0, 1);
    w.write(4, 3);
    w.write(8, 4);
    w.write(interlaced ? 0U : 1U, 1);
    w.write(static_cast<std::uint32_t>(chroma), 2);
    w.write(0, 2);
    w.write(0, 2);
    w.write(0, 12);
    w.write(1, 1);
    w.write(0, 8);
    w.write(0, 1);
    w.write(0, 2);
    w.write(0, 5);
    w.rbsp_trailing();
    std::vector<BYTE> out{ 0, 0, 1, 0xB5 };
    out.insert(out.end(), w.bytes().begin(), w.bytes().end());
    return out;
}

std::vector<BYTE> avcc_record()
{
    const std::vector<BYTE> sps{ 0x67, 0x42, 0x00, 0x1E };
    const std::vector<BYTE> pps{ 0x68, 0xCE, 0x3C, 0x80 };
    std::vector<BYTE> extra{ 1, 0x64, 0x00, 0x28, 0xFF, 0xE1 };
    extra.push_back(0);
    extra.push_back(static_cast<BYTE>(sps.size()));
    extra.insert(extra.end(), sps.begin(), sps.end());
    extra.push_back(1);
    extra.push_back(0);
    extra.push_back(static_cast<BYTE>(pps.size()));
    extra.insert(extra.end(), pps.begin(), pps.end());
    return extra;
}

std::vector<BYTE> dts_core_be()
{
    BitWriter w;
    w.write(0x7FFE8001U, 32);
    w.write(1, 1);
    w.write(31, 5);
    w.write(0, 1);
    w.write(15, 7);
    w.write(95, 14);
    w.write(2, 6);
    w.write(13, 4);
    w.write(0, 5);
    w.write(0, 1);
    w.write(0, 1);
    w.write(0, 1);
    w.write(0, 1);
    w.write(0, 1);
    w.write(0, 3);
    w.write(0, 1);
    w.write(0, 1);
    w.write(0, 2);
    w.write(0, 1);
    w.write(0, 4);
    w.write(0, 2);
    w.write(0, 1);
    w.write(0, 2);
    w.write(0, 1);
    w.write(0, 1);
    w.write(0, 4);
    w.rbsp_trailing();
    std::vector<BYTE> frame(96U, 0);
    const auto &bytes{ w.bytes() };
    std::memcpy(frame.data(), bytes.data(), bytes.size() < frame.size() ? bytes.size() : frame.size());
    return frame;
}

void write_ac3(BitWriter &w, const unsigned bsid)
{
    w.write(0x0B77, 16);
    w.write(0, 16);
    w.write(0, 2);
    w.write(20, 6);
    w.write(bsid, 5);
    w.write(0, 3);
    w.write(2, 3);
    w.write(0, 2);
    w.write(0, 1);
    w.write(16, 5);
    w.write(0, 1);
    w.write(0, 1);
    w.write(0, 1);
    w.write(0, 2);
    w.write(0, 1);
    w.write(0, 1);
    w.write(0, 1);
}

void write_eac3(BitWriter &w, const unsigned numblkscod = 3U)
{
    w.write(0x0B77, 16);
    w.write(0, 2);
    w.write(0, 3);
    w.write(63, 11);
    w.write(0, 2);
    w.write(numblkscod, 2);
    w.write(2, 3);
    w.write(0, 1);
    w.write(16, 5);
    w.write(11, 5);
    w.write(0, 1);
    w.write(0, 1);
    w.write(0, 1);
    w.write(0, 1);
    w.write(0, 1);
    w.write(0, 1);
}
}

LAV_TEST(byteparser, bits_and_golomb)
{
    const std::array<BYTE, 8U> raw{ 0xA5, 0x3C, 0x80, 0x01, 0x40, 0x00, 0x00, 0x00 };
    const std::vector<BYTE> buf{ padded(raw.data(), raw.size()) };
    CByteParser parser(buf.data(), raw.size());
    CHECK_EQ(parser.BitRead(4), 0xAU);
    CHECK_EQ(parser.BitRead(4, true), 0x5U);
    CHECK_EQ(parser.BitRead(4), 0x5U);
    parser.BitSkip(4);
    CHECK_EQ(parser.BitRead(4), 0xCU);
    parser.BitSkip(0);
    CHECK_EQ(parser.BitRead(0), 0U);
    parser.BitByteAlign();
    CHECK(parser.Remaining() >= 1U);
    CHECK(parser.Start() == buf.data());
    CHECK(parser.End() == (buf.data() + raw.size()));

    const std::array<BYTE, 4U> golomb{ 0xA6, 0x00, 0x00, 0x00 };
    const std::vector<BYTE> gbuf{ padded(golomb.data(), golomb.size()) };
    CByteParser g(gbuf.data(), golomb.size());
    CHECK_EQ(g.UExpGolombRead(), 0U);
    CHECK_EQ(g.UExpGolombRead(), 1U);
    CHECK_EQ(g.UExpGolombRead(), 2U);

    const std::array<BYTE, 4U> sgolomb{ 0xA6, 0x00, 0x00, 0x00 };
    CByteParser s(gbuf.data(), sgolomb.size());
    CHECK_EQ(s.SExpGolombRead(), 0);
    CHECK_EQ(s.SExpGolombRead(), 1);
    CHECK_EQ(s.SExpGolombRead(), -1);

    const std::vector<BYTE> empty{ padded(nullptr, 0) };
    CByteParser trunc(empty.data(), 0);
    CHECK_EQ(trunc.RemainingBits(), 0U);
    CHECK_EQ(trunc.UExpGolombRead(), 0U);

    std::vector<BYTE> zeros(8U + kPad, 0);
    zeros[4U] = 0x80;
    CByteParser longz(zeros.data(), 8);
    CHECK_EQ(longz.UExpGolombRead(), 0U);
}

LAV_TEST(nalu, annexb_and_length)
{
    const std::vector<BYTE> sps_payload{ 0x42, 0x00, 0x1E };
    std::vector<BYTE> annex;
    const std::vector<BYTE> junk{ 0x11, 0x22 };
    annex.insert(annex.end(), junk.begin(), junk.end());
    const auto n1{ annexb_nal(0x67, sps_payload, false) };
    const auto n2{ annexb_nal(0x68, std::vector<BYTE>{ 0xCE, 0x3C }, true) };
    annex.insert(annex.end(), n1.begin(), n1.end());
    annex.insert(annex.end(), n2.begin(), n2.end());
    const std::vector<BYTE> buf{ padded(annex) };

    CH264Nalu nalu;
    nalu.SetBuffer(buf.data(), annex.size(), 0);
    CHECK(nalu.ReadNext());
    CHECK_EQ(nalu.GetType(), NALU_TYPE_SPS);
    CHECK(nalu.GetRoundedDataLength() >= nalu.GetDataLength());
    CHECK(nalu.GetDataBuffer() != nullptr);
    CHECK_EQ(nalu.GetDataBuffer()[0U], 0x67);
    CHECK(nalu.IsRefFrame());
    CHECK(nalu.ReadNext());
    CHECK_EQ(nalu.GetType(), NALU_TYPE_PPS);
    CHECK(!nalu.ReadNext());

    const std::vector<BYTE> threeLenRaw{ length_nal(3, 0x67, sps_payload) };
    const std::vector<BYTE> threeLen{ padded(threeLenRaw) };
    CH264Nalu threeNalu;
    threeNalu.SetBuffer(threeLen.data(), threeLenRaw.size(), 3);
    CHECK(threeNalu.ReadNext());
    CHECK_EQ(threeNalu.GetType(), NALU_TYPE_SPS);
    CHECK_EQ(threeNalu.GetDataLength(), sps_payload.size() + 1U);

    for (const int nal_size : { 1, 2, 4 })
    {
        const auto lenbuf_raw{ length_nal(nal_size, 0x67, sps_payload) };
        const std::vector<BYTE> lenbuf{ padded(lenbuf_raw) };
        CH264Nalu ln;
        ln.SetBuffer(lenbuf.data(), lenbuf_raw.size(), nal_size);
        CHECK(ln.ReadNext());
        CHECK_EQ(ln.GetType(), NALU_TYPE_SPS);
    }

    const std::vector<BYTE> hevc_raw{ 0, 0, 0, 1, 0x42, 0x01, 0x11, 0x22 };
    const std::vector<BYTE> hevc{ padded(hevc_raw) };
    CH265Nalu h265;
    h265.SetBuffer(hevc.data(), hevc_raw.size(), 0);
    CHECK(h265.ReadNext());
    CHECK_EQ(h265.GetType(), HEVC_NAL_SPS);

    const std::vector<BYTE> hevcLenRaw{ 0x00, 0x00, 0x00, 0x04, 0x42, 0x01, 0x11, 0x22 };
    const std::vector<BYTE> hevcLen{ padded(hevcLenRaw) };
    CH265Nalu h265len;
    h265len.SetBuffer(hevcLen.data(), hevcLenRaw.size(), 4);
    CHECK(h265len.ReadNext());
    CHECK_EQ(h265len.GetType(), HEVC_NAL_SPS);

    const std::vector<BYTE> trunc_raw{ 0x00 };
    const std::vector<BYTE> trunc{ padded(trunc_raw) };
    CH264Nalu tn;
    tn.SetBuffer(trunc.data(), trunc_raw.size(), 2);
    CHECK(!tn.ReadNext());

    CH264Nalu empty;
    empty.SetBuffer(nullptr, 0, 0);
    CHECK(!empty.ReadNext());
}

LAV_TEST(nalu, unescape)
{
    const std::array<BYTE, 7U> escaped{ 0x00, 0x00, 0x03, 0x01, 0x00, 0x00, 0x03 };
    CH264NALUnescape u1(escaped.data(), escaped.size());
    CHECK_EQ(u1.GetSize(), 5U);
    CHECK_EQ(u1.GetBuffer()[0U], 0);
    CHECK_EQ(u1.GetBuffer()[1U], 0);
    CHECK_EQ(u1.GetBuffer()[2U], 1);
    CHECK_EQ(u1.GetBuffer()[3U], 0);
    CHECK_EQ(u1.GetBuffer()[4U], 0);

    const std::array<BYTE, 4U> plain{ 0x67, 0x42, 0x00, 0x1E };
    CH264NALUnescape u2(plain.data(), plain.size());
    CHECK_EQ(u2.GetSize(), plain.size());
    CHECK_BYTES(u2.GetBuffer(), plain.data(), plain.size());

    const std::array<BYTE, 2U> trail{ 0x11, 0x22 };
    CH264NALUnescape u3(trail.data(), trail.size());
    CHECK_EQ(u3.GetSize(), 2U);

    const std::array<BYTE, 4U> keep{ 0x00, 0x00, 0x03, 0x00 };
    CH264NALUnescape u4(keep.data(), keep.size());
    CHECK_EQ(u4.GetSize(), 3U);
    CHECK_EQ(u4.GetBuffer()[0U], 0);
    CHECK_EQ(u4.GetBuffer()[1U], 0);
    CHECK_EQ(u4.GetBuffer()[2U], 0);
}

LAV_TEST(extradata, avc_and_annexb)
{
    const std::vector<BYTE> extra_raw{ avcc_record() };
    const std::vector<BYTE> extra{ padded(extra_raw) };
    std::vector<BYTE> dst(extra_raw.size() + 8U, 0);
    const DWORD cb{ avc_quant(const_cast<BYTE *>(extra.data()), dst.data(), static_cast<int>(extra_raw.size())) };
    CHECK(cb > 0U);
    CHECK_EQ(dst[0U], 0);
    CHECK_EQ(dst[2U], 0x67);

    std::vector<BYTE> multi{ 1, 0x64, 0x00, 0x28, 0xFF, 0xE2 };
    const std::vector<BYTE> sps1{ 0x67, 0x42 };
    const std::vector<BYTE> sps2{ 0x67, 0x4D };
    multi.push_back(0);
    multi.push_back(static_cast<BYTE>(sps1.size()));
    multi.insert(multi.end(), sps1.begin(), sps1.end());
    multi.push_back(0);
    multi.push_back(static_cast<BYTE>(sps2.size()));
    multi.insert(multi.end(), sps2.begin(), sps2.end());
    multi.push_back(1);
    multi.push_back(0);
    multi.push_back(2);
    multi.push_back(0x68);
    multi.push_back(0xCE);
    const std::vector<BYTE> multi_pad{ padded(multi) };
    std::vector<BYTE> dst2(multi.size() + 8U, 0);
    CHECK(avc_quant(const_cast<BYTE *>(multi_pad.data()), dst2.data(), static_cast<int>(multi.size())) > 0U);

    std::vector<BYTE> highbits{ extra };
    highbits[5U] = 0xE1;
    std::vector<BYTE> dst3(extra_raw.size() + 8U, 0);
    CHECK(avc_quant(highbits.data(), dst3.data(), static_cast<int>(extra_raw.size())) > 0U);

    std::vector<BYTE> truncated{ padded(extra_raw) };
    truncated.resize(8U + kPad);
    std::vector<BYTE> dst4(16U, 0);
    avc_quant(truncated.data(), dst4.data(), 8);

    std::vector<BYTE> small_dst(2U, 0xAB);
    avc_quant(const_cast<BYTE *>(extra.data()), small_dst.data(), 2);

    std::vector<BYTE> annex{ 0, 0, 1, 0x09, 0x10, 0, 0, 0, 1, 0x67, 0x42, 0x00, 0x1E, 0, 0, 1, 0x68, 0xCE };
    const std::vector<BYTE> annex_pad{ padded(annex) };
    std::vector<BYTE> parsed(64U, 0);
    const std::size_t psz{ avc_parse_annexb(const_cast<BYTE *>(annex_pad.data()), static_cast<int>(annex.size()), parsed.data()) };
    CHECK(psz > 0U);
    CHECK_EQ(parsed[2U], 0x67);

    Mpeg2VideoInfoBuf mp2{ 256U };
    CHECK_EQ(g_VideoHelper.ProcessH264Extradata(const_cast<BYTE *>(extra.data()), static_cast<int>(extra_raw.size()), mp2.info, FALSE), 0);
    CHECK_EQ(mp2.info->dwProfile, 0x64U);
    CHECK_EQ(mp2.info->dwLevel, 0x28U);
    CHECK(mp2.info->dwFlags >= 1U);

    Mpeg2VideoInfoBuf mp2b{ 256U };
    CHECK_EQ(g_VideoHelper.ProcessH264Extradata(const_cast<BYTE *>(annex_pad.data()), static_cast<int>(annex.size()), mp2b.info, TRUE), 0);
    Mpeg2VideoInfoBuf mp2c{ 256U };
    CHECK(g_VideoHelper.ProcessH264Extradata(const_cast<BYTE *>(annex_pad.data()), static_cast<int>(annex.size()), mp2c.info, FALSE) < 0);
    std::vector<BYTE> unknown_raw{ 0x55, 0, 0, 1, 0x67 };
    const std::vector<BYTE> unknown{ padded(unknown_raw) };
    Mpeg2VideoInfoBuf mp2d{ 256U };
    CHECK(g_VideoHelper.ProcessH264Extradata(const_cast<BYTE *>(unknown.data()), static_cast<int>(unknown_raw.size()), mp2d.info, FALSE) < 0);

    std::vector<BYTE> mvc{ extra_raw };
    mvc.resize(mvc.size() + 8U + extra_raw.size());
    const int atom_size{ static_cast<int>(4 + extra_raw.size()) };
    mvc[extra_raw.size() + 0U] = static_cast<BYTE>((atom_size >> 24) & 0xff);
    mvc[extra_raw.size() + 1U] = static_cast<BYTE>((atom_size >> 16) & 0xff);
    mvc[extra_raw.size() + 2U] = static_cast<BYTE>((atom_size >> 8) & 0xff);
    mvc[extra_raw.size() + 3U] = static_cast<BYTE>(atom_size & 0xff);
    mvc[extra_raw.size() + 4U] = 'm';
    mvc[extra_raw.size() + 5U] = 'v';
    mvc[extra_raw.size() + 6U] = 'c';
    mvc[extra_raw.size() + 7U] = 'C';
    std::memcpy(mvc.data() + extra_raw.size() + 8U, extra_raw.data(), extra_raw.size());
    const std::vector<BYTE> mvc_pad{ padded(mvc) };
    Mpeg2VideoInfoBuf mp2m{ 256U };
    CHECK_EQ(g_VideoHelper.ProcessH264MVCExtradata(const_cast<BYTE *>(mvc_pad.data()), static_cast<int>(mvc.size()), mp2m.info), S_OK);
    Mpeg2VideoInfoBuf mp2s{ 256U };
    CHECK(FAILED(g_VideoHelper.ProcessH264MVCExtradata(const_cast<BYTE *>(extra.data()), static_cast<int>(extra_raw.size()), mp2s.info)));
    std::vector<BYTE> short_mvc_raw(6U, 1);
    const std::vector<BYTE> short_mvc{ padded(short_mvc_raw) };
    CHECK(FAILED(g_VideoHelper.ProcessH264MVCExtradata(const_cast<BYTE *>(short_mvc.data()), static_cast<int>(short_mvc_raw.size()), mp2s.info)));

    std::vector<BYTE> hvcc_raw(26U, 0);
    hvcc_raw[0U] = 1;
    hvcc_raw[21U] = 3;
    const std::vector<BYTE> hvcc{ padded(hvcc_raw) };
    Mpeg2VideoInfoBuf mp2h{ 256U };
    CHECK(g_VideoHelper.ProcessHEVCExtradata(const_cast<BYTE *>(hvcc.data()), static_cast<int>(hvcc_raw.size()), mp2h.info) < 0);
    CHECK_EQ(mp2h.info->dwFlags, 4U);
    Mpeg2VideoInfoBuf mp2v{ 256U };
    CHECK(g_VideoHelper.ProcessVVCExtradata(const_cast<BYTE *>(hvcc.data()), static_cast<int>(hvcc_raw.size()), mp2v.info) < 0);
    CHECK_EQ(mp2v.info->dwFlags, 4U);
}

LAV_TEST(extradata, annexb_converter_and_mpeg)
{
    CAnnexBConverter conv;
    const std::vector<BYTE> nal{ 0x67, 0x42, 0x00, 0x1E };
    for (const int nal_size : { 1, 2, 3, 4 })
    {
        const auto raw{ length_nal(nal_size, 0x67, std::vector<BYTE>{ 0x42, 0x00, 0x1E }) };
        BYTE *out{ nullptr };
        int out_size{ 0 };
        conv.SetNALUSize(nal_size);
        CHECK_EQ(conv.Convert(&out, &out_size, raw.data(), static_cast<int>(raw.size())), S_OK);
        CHECK(out != nullptr);
        CHECK_EQ(out[0U], 0);
        CHECK_EQ(out[1U], 0);
        CHECK_EQ(out[2U], 0);
        CHECK_EQ(out[3U], 1);
        av_freep(&out);
        (void)nal;
    }

    {
        std::vector<BYTE> twoNals{ length_nal(4, 0x67, std::vector<BYTE>{ 0x42, 0x00, 0x1E }) };
        const auto ppsNal{ length_nal(4, 0x68, std::vector<BYTE>{ 0xCE, 0x3C, 0x80 }) };
        twoNals.insert(twoNals.end(), ppsNal.begin(), ppsNal.end());
        BYTE *out{ nullptr };
        int out_size{ 0 };
        conv.SetNALUSize(4);
        CHECK_EQ(conv.Convert(&out, &out_size, twoNals.data(), static_cast<int>(twoNals.size())), S_OK);
        CHECK(out != nullptr);
        CHECK(out_size > 8);
        bool sawThree{ false };
        for (int i{ 4 }; ((i + 2) < out_size); ++i)
        {
            if ((out[i] == 0) && (out[i + 1] == 0) && (out[i + 2] == 1) && (out[i - 1] != 0))
            {
                sawThree = true;
            }
        }
        CHECK(sawThree);
        av_freep(&out);
    }

    std::vector<BYTE> overrun{ 0x00, 0x10, 0x67 };
    BYTE *bad{ nullptr };
    int bad_size{ 0 };
    conv.SetNALUSize(2);
    CHECK(FAILED(conv.Convert(&bad, &bad_size, overrun.data(), static_cast<int>(overrun.size()))));
    std::vector<BYTE> shortPrefix{ 0x00, 0x00, 0x04 };
    conv.SetNALUSize(4);
    CHECK(FAILED(conv.Convert(&bad, &bad_size, shortPrefix.data(), static_cast<int>(shortPrefix.size()))));

    std::vector<BYTE> hvcc(23U, 0);
    hvcc[22U] = 1;
    hvcc.push_back(0x21);
    hvcc.push_back(0);
    hvcc.push_back(1);
    hvcc.push_back(0);
    hvcc.push_back(2);
    hvcc.push_back(0x42);
    hvcc.push_back(0x01);
    BYTE *hout{ nullptr };
    int hsize{ 0 };
    CHECK_EQ(conv.ConvertHEVCExtradata(&hout, &hsize, hvcc.data(), static_cast<int>(hvcc.size())), S_OK);
    CHECK(hsize > 0);
    av_freep(&hout);
    CHECK(FAILED(conv.ConvertHEVCExtradata(&hout, &hsize, hvcc.data(), 10)));
    std::vector<BYTE> truncHvcc{ hvcc };
    truncHvcc[truncHvcc.size() - 3U] = 0;
    truncHvcc[truncHvcc.size() - 2U] = 8;
    hout = nullptr;
    hsize = 0;
    CHECK_EQ(conv.ConvertHEVCExtradata(&hout, &hsize, truncHvcc.data(), static_cast<int>(truncHvcc.size())), S_OK);
    av_freep(&hout);

    const std::vector<BYTE> seq_raw{ mpeg_seq(false) };
    const std::vector<BYTE> seq{ padded(seq_raw) };
    std::vector<BYTE> target(256U, 0);
    CExtradataParser p1(const_cast<BYTE *>(seq.data()), seq_raw.size());
    const std::size_t seq_len{ p1.ParseMPEGSequenceHeader(target.data()) };
    CHECK(seq_len > 0U);

    const std::vector<BYTE> seqm_raw{ mpeg_seq(true) };
    const std::vector<BYTE> seqm{ padded(seqm_raw) };
    CExtradataParser p2(const_cast<BYTE *>(seqm.data()), seqm_raw.size());
    CHECK(p2.ParseMPEGSequenceHeader(target.data()) > seq_len);

    const std::vector<BYTE> seqn_raw{ mpeg_seq_nonintra() };
    const std::vector<BYTE> seqn{ padded(seqn_raw) };
    CExtradataParser p2n(const_cast<BYTE *>(seqn.data()), seqn_raw.size());
    CHECK(p2n.ParseMPEGSequenceHeader(target.data()) > seq_len);

    std::vector<BYTE> seqext_raw{ mpeg_seq(false) };
    const auto ext{ mpeg_ext() };
    seqext_raw.insert(seqext_raw.end(), ext.begin(), ext.end());
    const std::vector<BYTE> seqext{ padded(seqext_raw) };
    CExtradataParser p3(const_cast<BYTE *>(seqext.data()), seqext_raw.size());
    CHECK(p3.ParseMPEGSequenceHeader(target.data()) > 0U);

    std::vector<BYTE> junk_raw{ 0x11, 0x22 };
    junk_raw.insert(junk_raw.end(), seq_raw.begin(), seq_raw.end());
    const std::vector<BYTE> junk{ padded(junk_raw) };
    CExtradataParser p4(const_cast<BYTE *>(junk.data()), junk_raw.size());
    CHECK(p4.ParseMPEGSequenceHeader(target.data()) > 0U);

    std::vector<BYTE> missing_raw(16U, 0);
    const std::vector<BYTE> missing{ padded(missing_raw) };
    CExtradataParser p5(const_cast<BYTE *>(missing.data()), missing_raw.size());
    CHECK_EQ(p5.ParseMPEGSequenceHeader(target.data()), 0U);

    std::vector<BYTE> trunc_raw{ 0, 0, 1, 0xB3, 0x00 };
    const std::vector<BYTE> trunc{ padded(trunc_raw) };
    CExtradataParser p6(const_cast<BYTE *>(trunc.data()), trunc_raw.size());
    p6.ParseMPEGSequenceHeader(target.data());
}

LAV_TEST(sequence, h264_hevc_mpeg_vc1)
{
    const auto baseline{ h264_sps(66, 30, 1, 0, 0, 2, false, false, 1, 2, 2, 2, 0) };
    auto annex{ annexb_nal(0x67, baseline, true) };
    std::vector<BYTE> annex_pad{ padded(annex) };
    CH264SequenceParser hp;
    CHECK_EQ(hp.ParseNALs(annex_pad.data(), annex.size(), 0), S_OK);
    CHECK(hp.sps.valid);
    CHECK_EQ(hp.sps.profile, 66);
    CHECK_EQ(hp.sps.level, 30);
    CHECK_EQ(hp.sps.chroma, 1);
    CHECK_EQ(hp.sps.luma_bitdepth, 8);
    CHECK_EQ(hp.sps.chroma_bitdepth, 8);
    CHECK_EQ(hp.sps.ref_frames, 2);
    CHECK_EQ(hp.sps.interlaced, 0);

    const auto mainp{ h264_sps(77, 31, 1, 0, 0, 3, false, false, 1, 2, 2, 2, 0) };
    annex = annexb_nal(0x67, mainp, true);
    annex_pad = padded(annex);
    CHECK_EQ(hp.ParseNALs(annex_pad.data(), annex.size(), 0), S_OK);
    CHECK_EQ(hp.sps.profile, 77);

    const auto high{ h264_sps(100, 40, 1, 0, 0, 4, false, true, 255, 1, 1, 1, 0) };
    annex = annexb_nal(0x67, high, true);
    annex_pad = padded(annex);
    CHECK_EQ(hp.ParseNALs(annex_pad.data(), annex.size(), 0), S_OK);
    CHECK_EQ(hp.sps.profile, 100);
    CHECK(hp.sps.ar_present);
    CHECK_EQ(hp.sps.primaries, 1);
    CHECK_EQ(hp.sps.trc, 1);
    CHECK_EQ(hp.sps.colorspace, 1);

    const auto high10{ h264_sps(110, 40, 1, 2, 2, 4, true, true, 1, 1, 1, 1, 1) };
    annex = annexb_nal(0x67, high10, true);
    annex_pad = padded(annex);
    CHECK_EQ(hp.ParseNALs(annex_pad.data(), annex.size(), 0), S_OK);
    CHECK_EQ(hp.sps.luma_bitdepth, 10);
    CHECK_EQ(hp.sps.interlaced, 1);
    CHECK_EQ(hp.sps.full_range, 1);

    const auto high422{ h264_sps(122, 40, 2, 0, 0, 2, false, false, 1, 2, 2, 2, 0) };
    annex = annexb_nal(0x67, high422, true);
    annex_pad = padded(annex);
    CHECK_EQ(hp.ParseNALs(annex_pad.data(), annex.size(), 0), S_OK);
    CHECK(hp.sps.valid);
    CHECK_EQ(hp.sps.chroma, 2);

    auto lenpref{ length_nal(2, 0x67, high) };
    annex_pad = padded(lenpref);
    CHECK_EQ(hp.ParseNALs(annex_pad.data(), lenpref.size(), 2), S_OK);
    CHECK(hp.sps.valid);

    const auto pps{ annexb_nal(0x68, std::vector<BYTE>{ 0xCE, 0x3C, 0x80 }, true) };
    annex_pad = padded(pps);
    CH264SequenceParser hpps;
    CHECK_EQ(hpps.ParseNALs(annex_pad.data(), pps.size(), 0), S_OK);
    std::vector<BYTE> ppsThenSps{ pps };
    ppsThenSps.insert(ppsThenSps.end(), annex.begin(), annex.end());
    annex_pad = padded(ppsThenSps);
    CHECK_EQ(hp.ParseNALs(annex_pad.data(), ppsThenSps.size(), 0), S_OK);
    CHECK(hp.sps.valid);
    CHECK_EQ(hpps.sps.valid, 0);

    std::vector<BYTE> escaped_sps{ baseline };
    if (escaped_sps.size() > 3U)
    {
        escaped_sps.insert(escaped_sps.begin() + 2, 0x03);
        escaped_sps[0U] = 0;
        escaped_sps[1U] = 0;
    }
    annex = annexb_nal(0x67, escaped_sps, true);
    annex_pad = padded(annex);
    CHECK_EQ(hp.ParseNALs(annex_pad.data(), annex.size(), 0), S_OK);

    CHEVCSequenceParser hevc;
    auto hsps{ hevc_sps(1, 120, 1, 0, 0, 0, false, false) };
    auto hnal{ hevc_nal(hsps) };
    annex_pad = padded(hnal);
    CHECK_EQ(hevc.ParseNALs(annex_pad.data(), hnal.size(), 0), S_OK);
    CHECK(hevc.sps.valid);
    CHECK_EQ(hevc.sps.profile, 1);

    std::vector<BYTE> vpsFirst{ 0x00, 0x00, 0x00, 0x01, 0x40, 0x01, 0x0C };
    vpsFirst.insert(vpsFirst.end(), hnal.begin(), hnal.end());
    annex_pad = padded(vpsFirst);
    CHECK_EQ(hevc.ParseNALs(annex_pad.data(), vpsFirst.size(), 0), S_OK);
    CHECK(hevc.sps.valid);
    CHECK_EQ(hevc.sps.chroma, 1);
    CHECK_EQ(hevc.sps.level, 120);
    CHECK_EQ(hevc.sps.bitdepth, 8);
    CHECK_EQ(hevc.sps.chroma, 1);

    hsps = hevc_sps(2, 123, 1, 2, 0, 0, true, false);
    hnal = hevc_nal(hsps);
    annex_pad = padded(hnal);
    CHECK_EQ(hevc.ParseNALs(annex_pad.data(), hnal.size(), 0), S_OK);
    CHECK_EQ(hevc.sps.profile, 2);
    CHECK_EQ(hevc.sps.bitdepth, 10);

    hsps = hevc_sps(4, 150, 3, 4, 0, 0x98, false, false);
    hnal = hevc_nal(hsps);
    annex_pad = padded(hnal);
    CHECK_EQ(hevc.ParseNALs(annex_pad.data(), hnal.size(), 0), S_OK);
    CHECK_EQ(hevc.sps.rext_profile, 0x98);
    CHECK_EQ(hevc.sps.chroma, 3);

    hsps = hevc_sps(0, 90, 0, 0, 0, 0, false, true);
    hnal = hevc_nal(hsps);
    annex_pad = padded(hnal);
    CHECK_EQ(hevc.ParseNALs(annex_pad.data(), hnal.size(), 0), S_OK);
    CHECK_EQ(hevc.sps.profile, 1);
    CHECK_EQ(hevc.sps.chroma, 0);

    hsps = hevc_sps(1, 120, 1, 0, 1, 0, false, false);
    hnal = hevc_nal(hsps);
    annex_pad = padded(hnal);
    CHECK_EQ(hevc.ParseNALs(annex_pad.data(), hnal.size(), 0), S_OK);
    CHECK(hevc.sps.valid);
    CHECK_EQ(hevc.sps.chroma, 1);
    CHECK_EQ(hevc.sps.bitdepth, 8);

    hsps = hevc_sps(1, 120, 2, 0, 7, 0, false, false);
    hnal = hevc_nal(hsps);
    annex_pad = padded(hnal);
    CHECK_EQ(hevc.ParseNALs(annex_pad.data(), hnal.size(), 0), S_OK);
    CHECK_EQ(hevc.sps.chroma, 2);

    std::vector<BYTE> hesc{ 0x00, 0x00, 0x03, 0x01 };
    hesc.insert(hesc.end(), hsps.begin(), hsps.end());
    hnal = hevc_nal(hesc);
    annex_pad = padded(hnal);
    CHECK_EQ(hevc.ParseNALs(annex_pad.data(), hnal.size(), 0), S_OK);

    hsps = hevc_sps(1, 120, 1, 0, 0, 0, false, false);
    std::vector<BYTE> hevcLen(4U, 0);
    const unsigned hevcNalLen{ static_cast<unsigned>(hsps.size() + 2U) };
    hevcLen[0U] = static_cast<BYTE>((hevcNalLen >> 24) & 0xffU);
    hevcLen[1U] = static_cast<BYTE>((hevcNalLen >> 16) & 0xffU);
    hevcLen[2U] = static_cast<BYTE>((hevcNalLen >> 8) & 0xffU);
    hevcLen[3U] = static_cast<BYTE>(hevcNalLen & 0xffU);
    hevcLen.push_back(0x42);
    hevcLen.push_back(0x01);
    hevcLen.insert(hevcLen.end(), hsps.begin(), hsps.end());
    annex_pad = padded(hevcLen);
    CHEVCSequenceParser hevcLenParser;
    CHECK_EQ(hevcLenParser.ParseNALs(annex_pad.data(), hevcLen.size(), 4), S_OK);
    CHECK(hevcLenParser.sps.valid);
    CHECK_EQ(hevcLenParser.sps.profile, 1);

    const std::vector<BYTE> seq_raw{ mpeg_seq(false) };
    const std::vector<BYTE> seq{ padded(seq_raw) };
    CMPEG2HeaderParser m1(seq.data(), seq_raw.size() < 16U ? 16U : seq_raw.size());
    CHECK_EQ(m1.hdr.valid, 0);

    std::vector<BYTE> mpeg2_raw{ mpeg_seq(false) };
    const auto ext{ mpeg_ext() };
    mpeg2_raw.insert(mpeg2_raw.end(), ext.begin(), ext.end());
    while (mpeg2_raw.size() < 16U)
    {
        mpeg2_raw.push_back(0);
    }
    const std::vector<BYTE> mpeg2{ padded(mpeg2_raw) };
    CMPEG2HeaderParser m2(mpeg2.data(), mpeg2_raw.size());
    CHECK(m2.hdr.valid);
    CHECK_EQ(m2.hdr.profile, 4);
    CHECK_EQ(m2.hdr.level, 8);
    CHECK_EQ(m2.hdr.chroma, 1);
    CHECK_EQ(m2.hdr.interlaced, 0);

    std::vector<BYTE> display_raw{ mpeg_seq(false) };
    display_raw.insert(display_raw.end(), { 0x00, 0x00, 0x01, 0xB5, 0x20, 0x00, 0x00, 0x00 });
    while (display_raw.size() < 16U)
    {
        display_raw.push_back(0);
    }
    const std::vector<BYTE> display{ padded(display_raw) };
    CMPEG2HeaderParser mdisp(display.data(), display_raw.size());
    CHECK_EQ(mdisp.hdr.valid, 0);

    std::vector<BYTE> mpeg422_raw{ mpeg_seq(false) };
    const auto ext422{ mpeg_ext(true, 2) };
    mpeg422_raw.insert(mpeg422_raw.end(), ext422.begin(), ext422.end());
    while (mpeg422_raw.size() < 16U)
    {
        mpeg422_raw.push_back(0);
    }
    const std::vector<BYTE> mpeg422{ padded(mpeg422_raw) };
    CMPEG2HeaderParser m422(mpeg422.data(), mpeg422_raw.size());
    CHECK(m422.hdr.valid);
    CHECK_EQ(m422.hdr.chroma, 2);
    CHECK_EQ(m422.hdr.interlaced, 1);

    std::vector<BYTE> short_mpeg(8U, 0);
    CMPEG2HeaderParser m3(short_mpeg.data(), short_mpeg.size());
    CHECK_EQ(m3.hdr.valid, 0);

    BitWriter vc1;
    vc1.write(3, 2);
    vc1.write(1, 3);
    vc1.write(1, 2);
    vc1.write(0, 3);
    vc1.write(0, 5);
    vc1.write(0, 1);
    vc1.write(79, 12);
    vc1.write(59, 12);
    vc1.write(0, 1);
    vc1.write(0, 1);
    vc1.write(0, 4);
    vc1.write(1, 1);
    vc1.write(319, 14);
    vc1.write(239, 14);
    vc1.write(1, 1);
    vc1.write(1, 4);
    vc1.rbsp_trailing();
    std::vector<BYTE> vc1buf{ 0, 0, 1, 0x0F };
    vc1buf.insert(vc1buf.end(), vc1.bytes().begin(), vc1.bytes().end());
    while (vc1buf.size() < 16U)
    {
        vc1buf.push_back(0);
    }
    CVC1HeaderParser vp(vc1buf.data(), vc1buf.size(), AV_CODEC_ID_VC1);
    CHECK(vp.hdr.valid);
    CHECK_EQ(vp.hdr.profile, 3);
    CHECK_EQ(vp.hdr.level, 1);
    CHECK_EQ(vp.hdr.width, 160);
    CHECK_EQ(vp.hdr.height, 120);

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
    std::vector<BYTE> vc1ibuf{ 0, 0, 1, 0x0F };
    vc1ibuf.insert(vc1ibuf.end(), vc1i.bytes().begin(), vc1i.bytes().end());
    while (vc1ibuf.size() < 16U)
    {
        vc1ibuf.push_back(0);
    }
    CVC1HeaderParser vpi(vc1ibuf.data(), vc1ibuf.size(), AV_CODEC_ID_VC1);
    CHECK(vpi.hdr.valid);
    CHECK_EQ(vpi.hdr.interlaced, 1);
    CHECK_EQ(vpi.hdr.ar.num, 4);
    CHECK_EQ(vpi.hdr.ar.den, 3);

    BitWriter escaped;
    escaped.write(3, 2);
    escaped.write(0, 3);
    escaped.write(1, 2);
    escaped.write(0, 3);
    escaped.write(0, 5);
    escaped.write(0, 1);
    escaped.write(79, 12);
    escaped.write(59, 12);
    escaped.write(0, 8);
    escaped.rbsp_trailing();
    std::vector<BYTE> escbuf{ 0, 0, 1, 0x0F, 0x00, 0x00, 0x03, 0x01 };
    escbuf.insert(escbuf.end(), escaped.bytes().begin(), escaped.bytes().end());
    while (escbuf.size() < 16U)
    {
        escbuf.push_back(0);
    }
    CVC1HeaderParser vpe(escbuf.data(), escbuf.size(), AV_CODEC_ID_VC1);
    CHECK(vpe.hdr.valid);

    BitWriter wmv;
    wmv.write(0, 2);
    wmv.write(0, 1);
    wmv.write(0, 1);
    wmv.write(0, 3);
    wmv.write(0, 5);
    wmv.write(0, 1);
    wmv.write(0, 1);
    wmv.write(0, 1);
    wmv.write(0, 1);
    wmv.write(0, 1);
    wmv.write(0, 1);
    wmv.write(0, 2);
    wmv.write(0, 1);
    wmv.write(0, 1);
    wmv.write(0, 1);
    wmv.write(0, 1);
    wmv.write(1, 1);
    wmv.write(3, 3);
    wmv.write(0, 2);
    wmv.write(1, 1);
    wmv.rbsp_trailing();
    std::vector<BYTE> wmvbuf{ padded(std::vector<BYTE>(wmv.bytes().begin(), wmv.bytes().end())) };
    CVC1HeaderParser wmv3(wmvbuf.data(), wmv.bytes().size(), AV_CODEC_ID_WMV3);
    CHECK(wmv3.hdr.valid);
    CHECK_EQ(wmv3.hdr.rangered, 1);
    CHECK_EQ(wmv3.hdr.bframes, 3);
    CHECK_EQ(wmv3.hdr.finterp, 1);

    CVC1HeaderParser pic(vc1buf.data(), vc1buf.size(), AV_CODEC_ID_VC1);
    const std::array<BYTE, 8U> iframe{ 0xC0, 0, 0, 0, 0, 0, 0, 0 };
    CHECK_EQ(pic.ParseVC1PictureType(iframe.data(), static_cast<int>(iframe.size())), AV_PICTURE_TYPE_I);
    const std::array<BYTE, 8U> pframe{ 0x00, 0, 0, 0, 0, 0, 0, 0 };
    CHECK_EQ(pic.ParseVC1PictureType(pframe.data(), static_cast<int>(pframe.size())), AV_PICTURE_TYPE_P);
    const std::array<BYTE, 8U> bframe{ 0x80, 0, 0, 0, 0, 0, 0, 0 };
    CHECK_EQ(pic.ParseVC1PictureType(bframe.data(), static_cast<int>(bframe.size())), AV_PICTURE_TYPE_B);
    const std::array<BYTE, 8U> bif{ 0xE0, 0, 0, 0, 0, 0, 0, 0 };
    CHECK_EQ(pic.ParseVC1PictureType(bif.data(), static_cast<int>(bif.size())), AV_PICTURE_TYPE_BI);
}

LAV_TEST(audio_bitstream, dts_ac3_truehd)
{
    DTSParserContext *ctx{ nullptr };
    CHECK_EQ(init_dts_parser(&ctx), 0);
    DTSHeader hdr{};
    std::vector<BYTE> core{ dts_core_be() };
    std::vector<BYTE> core_pad{ padded(core) };
    CHECK(parse_dts_header(ctx, &hdr, core_pad.data(), static_cast<unsigned>(core.size())) >= 0);
    CHECK(hdr.HasCore);
    CHECK_EQ(hdr.Blocks, 16U);
    CHECK_EQ(hdr.SampleRate, 48000U);
    CHECK_EQ(hdr.CRCPresent, 0U);
    CHECK_EQ(hdr.FrameSize, 96U);
    BitWriter crcWriter;
    crcWriter.write(0x7FFE8001U, 32);
    crcWriter.write(1, 1);
    crcWriter.write(31, 5);
    crcWriter.write(1, 1);
    crcWriter.write(15, 7);
    crcWriter.write(95, 14);
    crcWriter.write(2, 6);
    crcWriter.write(13, 4);
    crcWriter.write(0, 5);
    crcWriter.write(0, 1);
    crcWriter.write(0, 1);
    crcWriter.write(0, 1);
    crcWriter.write(0, 1);
    crcWriter.write(0, 1);
    crcWriter.write(0, 3);
    crcWriter.write(0, 1);
    crcWriter.write(0, 1);
    crcWriter.write(0, 2);
    crcWriter.write(0, 1);
    crcWriter.write(0, 16);
    crcWriter.write(0, 4);
    crcWriter.write(0, 2);
    crcWriter.write(0, 1);
    crcWriter.write(0, 2);
    crcWriter.write(0, 1);
    crcWriter.write(0, 1);
    crcWriter.write(0, 4);
    crcWriter.rbsp_trailing();
    std::vector<BYTE> crcCore(96U, 0);
    const auto &crcBytes{ crcWriter.bytes() };
    std::memcpy(crcCore.data(), crcBytes.data(), (crcBytes.size() < crcCore.size()) ? crcBytes.size() : crcCore.size());
    std::vector<BYTE> crcPad{ padded(crcCore) };
    DTSHeader crcHdr{};
    CHECK(parse_dts_header(ctx, &crcHdr, crcPad.data(), static_cast<unsigned>(crcCore.size())) >= 0);
    CHECK_EQ(crcHdr.CRCPresent, 1U);
    CHECK_EQ(crcHdr.SampleRate, 48000U);
    CHECK_EQ(crcHdr.Blocks, 16U);
    CHECK_EQ(crcHdr.LFE, 0U);
    CHECK_EQ(hdr.ChannelLayout, 2U);
    CHECK_EQ(hdr.SamplesPerBlock, 32U);
    CHECK_EQ(hdr.LFE, 0U);
    CHECK_EQ(hdr.IsHD, 0U);

    std::vector<BYTE> le{ core };
    for (std::size_t i{ 0U }; i + 1U < le.size(); i += 2U)
    {
        const BYTE tmp{ le[i] };
        le[i] = le[i + 1U];
        le[i + 1U] = tmp;
    }
    le[0U] = 0xFE;
    le[1U] = 0x7F;
    le[2U] = 0x01;
    le[3U] = 0x80;
    std::vector<BYTE> le_pad{ padded(le) };
    DTSHeader hdrle{};
    CHECK(parse_dts_header(ctx, &hdrle, le_pad.data(), static_cast<unsigned>(le.size())) >= 0);
    CHECK(hdrle.HasCore);
    CHECK_EQ(hdrle.SampleRate, 48000U);

    auto pack14{ [](const std::vector<BYTE> &src, const bool little) {
        std::vector<BYTE> out;
        std::uint32_t acc{ 0U };
        unsigned filled{ 0U };
        for (const BYTE byte : src)
        {
            acc = (acc << 8) | byte;
            filled += 8U;
            while (filled >= 14U)
            {
                filled -= 14U;
                const std::uint16_t word{ static_cast<std::uint16_t>((acc >> filled) & 0x3FFFU) };
                if (little)
                {
                    out.push_back(static_cast<BYTE>(word & 0xFFU));
                    out.push_back(static_cast<BYTE>(word >> 8));
                }
                else
                {
                    out.push_back(static_cast<BYTE>(word >> 8));
                    out.push_back(static_cast<BYTE>(word & 0xFFU));
                }
            }
        }
        if (out.size() >= 4U)
        {
            if (little)
            {
                out[0U] = 0xFF;
                out[1U] = 0x1F;
                out[2U] = 0x00;
                out[3U] = 0xE8;
            }
            else
            {
                out[0U] = 0x1F;
                out[1U] = 0xFF;
                out[2U] = 0xE8;
                out[3U] = 0x00;
            }
        }
        return out;
    } };
    const std::vector<BYTE> core14be_raw{ pack14(core, false) };
    const std::vector<BYTE> core14be{ padded(core14be_raw) };
    DTSHeader hdr14be{};
    CHECK(parse_dts_header(ctx, &hdr14be, const_cast<BYTE *>(core14be.data()), static_cast<unsigned>(core14be_raw.size())) >= 0);
    CHECK(hdr14be.HasCore);
    CHECK_EQ(hdr14be.SampleRate, 48000U);
    CHECK_EQ(core14be[0U], 0x1F);
    CHECK_EQ(core14be[1U], 0xFF);
    CHECK_EQ(core14be[2U], 0xE8);
    CHECK_EQ(core14be[3U], 0x00);

    const std::vector<BYTE> core14le_raw{ pack14(core, true) };
    const std::vector<BYTE> core14le{ padded(core14le_raw) };
    DTSHeader hdr14le{};
    CHECK(parse_dts_header(ctx, &hdr14le, const_cast<BYTE *>(core14le.data()), static_cast<unsigned>(core14le_raw.size())) >= 0);
    CHECK(hdr14le.HasCore);
    CHECK_EQ(hdr14le.SampleRate, 48000U);

    DTSHeader trunc{};
    CHECK(parse_dts_header(ctx, &trunc, core_pad.data(), 8U) < 0);

    std::vector<BYTE> hd{ core };
    hd.resize(core.size() + 8U, 0);
    hd[core.size() + 0U] = 0x64;
    hd[core.size() + 1U] = 0x58;
    hd[core.size() + 2U] = 0x20;
    hd[core.size() + 3U] = 0x25;
    std::vector<BYTE> hd_pad{ padded(hd) };
    DTSHeader hdrhd{};
    parse_dts_header(ctx, &hdrhd, hd_pad.data(), static_cast<unsigned>(hd.size()));

    const std::array<std::uint8_t, 8U> marker_buf{ 0, 1, 0x64, 0x58, 0x20, 0x25, 0, 0 };
    CHECK(find_marker32_position(marker_buf.data(), marker_buf.size(), DCA_HD_MARKER) != nullptr);
    CHECK(find_marker32_position(marker_buf.data(), 2U, DCA_HD_MARKER) == nullptr);

    CBitstreamParser parser;
    CHECK_EQ(parser.Parse(AV_CODEC_ID_DTS, core_pad.data(), static_cast<DWORD>(core.size())), S_OK);
    CHECK_EQ(parser.m_dwSamples, 32U * parser.m_dwBlocks);
    const DWORD good_samples{ parser.m_dwSamples };
    BYTE bad[8U]{};
    parser.Parse(AV_CODEC_ID_DTS, bad, 8U);
    CHECK_EQ(parser.m_dwSamples, good_samples);
    CHECK_EQ(parser.Parse(AV_CODEC_ID_DTS, core_pad.data(), 40U), E_FAIL);
    CHECK_EQ(parser.m_dwSamples, good_samples);
    parser.Reset();
    CHECK_EQ(parser.m_bDTSHD, FALSE);
    CHECK_EQ(parser.m_dwSamples, 0U);

    BitWriter ac3;
    write_ac3(ac3, 8);
    std::vector<BYTE> ac3buf{ padded(std::vector<BYTE>(ac3.bytes().begin(), ac3.bytes().end())) };
    while (ac3buf.size() < 32U + kPad)
    {
        ac3buf.push_back(0);
    }
    CBitstreamParser ac3p;
    CHECK_EQ(ac3p.Parse(AV_CODEC_ID_AC3, ac3buf.data(), 32U), S_OK);
    CHECK_EQ(ac3p.m_dwSamples, 1536U);
    const DWORD ac3Rate{ ac3p.m_dwSampleRate };
    std::array<BYTE, 8U> ac3Junk{};
    CBitstreamParser ac3First;
    CHECK_EQ(ac3First.Parse(AV_CODEC_ID_AC3, ac3Junk.data(), static_cast<DWORD>(ac3Junk.size())), E_FAIL);
    CHECK_EQ(ac3p.Parse(AV_CODEC_ID_AC3, ac3Junk.data(), static_cast<DWORD>(ac3Junk.size())), S_OK);
    CHECK_EQ(ac3p.m_dwSamples, 1536U);
    CHECK_EQ(ac3p.m_dwSampleRate, ac3Rate);

    BitWriter eac3;
    write_eac3(eac3);
    std::vector<BYTE> ebuf{ padded(std::vector<BYTE>(eac3.bytes().begin(), eac3.bytes().end())) };
    while (ebuf.size() < 32U + kPad)
    {
        ebuf.push_back(0);
    }
    CBitstreamParser ep;
    CHECK_EQ(ep.Parse(AV_CODEC_ID_EAC3, ebuf.data(), 32U), S_OK);
    CHECK_EQ(ep.m_dwSamples, 1536U);
    CHECK_EQ(ep.m_dwSampleRate, 48000U);
    CBitstreamParser epShort;
    std::array<BYTE, 4U> eac3Short{};
    CHECK_EQ(epShort.Parse(AV_CODEC_ID_EAC3, eac3Short.data(), 4U), E_FAIL);

    std::array<BYTE, 16U> thd{};
    thd[4U] = 0xF8;
    thd[5U] = 0x72;
    thd[6U] = 0x6F;
    thd[7U] = 0xBA;
    thd[8U] = 0x00;
    CBitstreamParser tp;
    CHECK_EQ(tp.Parse(AV_CODEC_ID_TRUEHD, thd.data(), 9U), S_OK);
    CHECK_EQ(tp.m_dwSampleRate, 48000U);
    CHECK_EQ(tp.m_dwSamples, 960U);
    thd[8U] = 0x80;
    CBitstreamParser tp44;
    CHECK_EQ(tp44.Parse(AV_CODEC_ID_TRUEHD, thd.data(), 9U), S_OK);
    CHECK_EQ(tp44.m_dwSampleRate, 44100U);
    CHECK_EQ(tp44.m_dwSamples, 960U);
    thd[8U] = 0x10;
    CBitstreamParser tp96;
    CHECK_EQ(tp96.Parse(AV_CODEC_ID_TRUEHD, thd.data(), 9U), S_OK);
    CHECK_EQ(tp96.m_dwSampleRate, 96000U);
    CHECK_EQ(tp96.m_dwSamples, 1920U);
    thd[8U] = 0x20;
    CBitstreamParser tp192;
    CHECK_EQ(tp192.Parse(AV_CODEC_ID_TRUEHD, thd.data(), 9U), S_OK);
    CHECK_EQ(tp192.m_dwSampleRate, 192000U);
    CHECK_EQ(tp192.m_dwSamples, 3840U);
    std::array<BYTE, 16U> thdHold{ thd };
    thdHold[4U] = 0;
    CHECK_EQ(tp192.Parse(AV_CODEC_ID_TRUEHD, thdHold.data(), 9U), S_OK);
    CHECK_EQ(tp192.m_dwSampleRate, 192000U);
    CHECK_EQ(tp192.m_dwSamples, 3840U);
    CBitstreamParser tp2;
    tp2.Parse(AV_CODEC_ID_TRUEHD, thd.data(), 4U);

    CBitstreamParser other;
    CHECK_EQ(other.Parse(AV_CODEC_ID_AAC, ac3buf.data(), 32U), S_OK);
    CHECK_EQ(other.m_dwSamples, 0U);

    close_dts_parser(&ctx);
}

LAV_TEST(sequence, leftover_sps_and_byteparser)
{
    const std::array<BYTE, 4U> raw{ 0xA5, 0x3C, 0x80, 0x01 };
    const std::vector<BYTE> buf{ padded(raw.data(), raw.size()) };
    CByteParser parser(buf.data(), raw.size());
    CHECK_EQ(parser.Pos(), 0U);
    CHECK_EQ(parser.BitRead(0), 0U);
    parser.BitRead(4);
    CHECK_EQ(parser.RemainingBits(), 28U);
    CHECK_EQ(parser.Pos(), 1U);
    parser.BitRead(4);
    CHECK_EQ(parser.Pos(), 1U);

    std::vector<BYTE> manyZeros(40U + kPad, 0);
    CByteParser golomb(manyZeros.data(), 40);
    CHECK_EQ(golomb.UExpGolombRead(), 0U);

    const auto chroma3{ h264_sps(244, 40, 3, 0, 0, 4, false, false, 1, 2, 2, 2, 0) };
    auto annex{ annexb_nal(0x67, chroma3, true) };
    std::vector<BYTE> annex_pad{ padded(annex) };
    CH264SequenceParser hp;
    CHECK_EQ(hp.ParseNALs(annex_pad.data(), annex.size(), 0), S_OK);
    CHECK(hp.sps.valid);
    CHECK_EQ(hp.sps.chroma, 3);
    CHECK_EQ(hp.sps.profile, 244);

    BitWriter scaled;
    scaled.write(100, 8);
    scaled.write(0, 8);
    scaled.write(40, 8);
    scaled.write_ue(0);
    scaled.write_ue(1);
    scaled.write_ue(0);
    scaled.write_ue(0);
    scaled.write(0, 1);
    scaled.write(1, 1);
    for (int list{ 0 }; list < 6; ++list)
    {
        scaled.write(1, 1);
        scaled.write_se(0);
    }
    scaled.write_ue(0);
    scaled.write_ue(0);
    scaled.write_ue(0);
    scaled.write_ue(4);
    scaled.write(0, 1);
    scaled.write_ue(9);
    scaled.write_ue(7);
    scaled.write(1, 1);
    scaled.write(1, 1);
    scaled.write(1, 1);
    scaled.write_ue(0);
    scaled.write_ue(0);
    scaled.write_ue(0);
    scaled.write_ue(0);
    scaled.write(0, 1);
    scaled.rbsp_trailing();
    const std::vector<BYTE> scaledSps(scaled.bytes().begin(), scaled.bytes().end());
    annex = annexb_nal(0x67, scaledSps, true);
    annex_pad = padded(annex);
    CHECK_EQ(hp.ParseNALs(annex_pad.data(), annex.size(), 0), S_OK);
    CHECK(hp.sps.valid);

    BitWriter scaled444;
    scaled444.write(244, 8);
    scaled444.write(0, 8);
    scaled444.write(40, 8);
    scaled444.write_ue(0);
    scaled444.write_ue(3);
    scaled444.write(0, 1);
    scaled444.write_ue(0);
    scaled444.write_ue(0);
    scaled444.write(0, 1);
    scaled444.write(1, 1);
    for (int list{ 0 }; list < 12; ++list)
    {
        scaled444.write(0, 1);
    }
    scaled444.write_ue(0);
    scaled444.write_ue(0);
    scaled444.write_ue(0);
    scaled444.write_ue(4);
    scaled444.write(0, 1);
    scaled444.write_ue(9);
    scaled444.write_ue(7);
    scaled444.write(0, 1);
    scaled444.write(0, 1);
    scaled444.write(1, 1);
    scaled444.write(0, 1);
    scaled444.write(1, 1);
    scaled444.write(1, 1);
    scaled444.write(1, 8);
    scaled444.write(0, 1);
    scaled444.write(1, 1);
    scaled444.write(5, 3);
    scaled444.write(1, 1);
    scaled444.write(1, 1);
    scaled444.write(1, 8);
    scaled444.write(1, 8);
    scaled444.write(1, 8);
    scaled444.rbsp_trailing();
    const std::vector<BYTE> scaled444Sps(scaled444.bytes().begin(), scaled444.bytes().end());
    annex = annexb_nal(0x67, scaled444Sps, true);
    annex_pad = padded(annex);
    CHECK_EQ(hp.ParseNALs(annex_pad.data(), annex.size(), 0), S_OK);
    CHECK(hp.sps.valid);
    CHECK_EQ(hp.sps.profile, 244);
    CHECK_EQ(hp.sps.chroma, 3);
    CHECK_EQ(hp.sps.interlaced, 1);
    CHECK(hp.sps.ar_present);
    CHECK_EQ(hp.sps.primaries, 1);
    CHECK_EQ(hp.sps.trc, 1);
    CHECK_EQ(hp.sps.colorspace, 1);

    BitWriter matrixDefault;
    matrixDefault.write(100, 8);
    matrixDefault.write(0, 8);
    matrixDefault.write(40, 8);
    matrixDefault.write_ue(0);
    matrixDefault.write_ue(1);
    matrixDefault.write_ue(0);
    matrixDefault.write_ue(0);
    matrixDefault.write(0, 1);
    matrixDefault.write(1, 1);
    for (int list{ 0 }; list < 8; ++list)
    {
        matrixDefault.write(1, 1);
        matrixDefault.write_se(-8);
    }
    matrixDefault.write_ue(0);
    matrixDefault.write_ue(0);
    matrixDefault.write_ue(0);
    matrixDefault.write_ue(4);
    matrixDefault.write(0, 1);
    matrixDefault.write_ue(9);
    matrixDefault.write_ue(7);
    matrixDefault.write(1, 1);
    matrixDefault.write(1, 1);
    matrixDefault.write_ue(0);
    matrixDefault.write_ue(0);
    matrixDefault.write_ue(0);
    matrixDefault.write_ue(0);
    matrixDefault.write(0, 1);
    matrixDefault.rbsp_trailing();
    const std::vector<BYTE> matrixDefaultSps(matrixDefault.bytes().begin(), matrixDefault.bytes().end());
    annex = annexb_nal(0x67, matrixDefaultSps, true);
    annex_pad = padded(annex);
    CHECK_EQ(hp.ParseNALs(annex_pad.data(), annex.size(), 0), S_OK);
    CHECK(hp.sps.valid);
    CHECK_EQ(hp.sps.profile, 100);
    CHECK_EQ(hp.sps.level, 40);

    BitWriter poc1;
    poc1.write(66, 8);
    poc1.write(0, 8);
    poc1.write(30, 8);
    poc1.write_ue(0);
    poc1.write_ue(0);
    poc1.write_ue(1);
    poc1.write(1, 1);
    poc1.write_se(0);
    poc1.write_se(0);
    poc1.write_ue(1);
    poc1.write_se(1);
    poc1.write_ue(2);
    poc1.write(0, 1);
    poc1.write_ue(9);
    poc1.write_ue(7);
    poc1.write(1, 1);
    poc1.write(1, 1);
    poc1.write(0, 1);
    poc1.write(0, 1);
    poc1.rbsp_trailing();
    const std::vector<BYTE> pocSps(poc1.bytes().begin(), poc1.bytes().end());
    annex = annexb_nal(0x67, pocSps, true);
    annex_pad = padded(annex);
    CHECK_EQ(hp.ParseNALs(annex_pad.data(), annex.size(), 0), S_OK);
    CHECK(hp.sps.valid);
    CHECK_EQ(hp.sps.ref_frames, 2);

    BitWriter poc2;
    poc2.write(66, 8);
    poc2.write(0, 8);
    poc2.write(30, 8);
    poc2.write_ue(0);
    poc2.write_ue(0);
    poc2.write_ue(2);
    poc2.write_ue(3);
    poc2.write(0, 1);
    poc2.write_ue(9);
    poc2.write_ue(7);
    poc2.write(1, 1);
    poc2.write(1, 1);
    poc2.write(0, 1);
    poc2.write(0, 1);
    poc2.rbsp_trailing();
    const std::vector<BYTE> poc2Sps(poc2.bytes().begin(), poc2.bytes().end());
    annex = annexb_nal(0x67, poc2Sps, true);
    annex_pad = padded(annex);
    CHECK_EQ(hp.ParseNALs(annex_pad.data(), annex.size(), 0), S_OK);
    CHECK(hp.sps.valid);
    CHECK_EQ(hp.sps.ref_frames, 3);

    BitWriter crop;
    crop.write(66, 8);
    crop.write(0, 8);
    crop.write(30, 8);
    crop.write_ue(0);
    crop.write_ue(0);
    crop.write_ue(0);
    crop.write_ue(0);
    crop.write_ue(2);
    crop.write(0, 1);
    crop.write_ue(9);
    crop.write_ue(7);
    crop.write(1, 1);
    crop.write(1, 1);
    crop.write(1, 1);
    crop.write_ue(0);
    crop.write_ue(0);
    crop.write_ue(0);
    crop.write_ue(0);
    crop.write(0, 1);
    crop.rbsp_trailing();
    const std::vector<BYTE> cropSps(crop.bytes().begin(), crop.bytes().end());
    annex = annexb_nal(0x67, cropSps, true);
    annex_pad = padded(annex);
    CHECK_EQ(hp.ParseNALs(annex_pad.data(), annex.size(), 0), S_OK);
    CHECK(hp.sps.valid);

    const std::array<BYTE, 8U> skipped{ 0xF8, 0, 0, 0, 0, 0, 0, 0 };
    BitWriter vc1;
    vc1.write(3, 2);
    vc1.write(1, 3);
    vc1.write(1, 2);
    vc1.write(0, 3);
    vc1.write(0, 5);
    vc1.write(0, 1);
    vc1.write(79, 12);
    vc1.write(59, 12);
    vc1.write(0, 1);
    vc1.write(0, 1);
    vc1.write(0, 4);
    vc1.write(1, 1);
    vc1.write(319, 14);
    vc1.write(239, 14);
    vc1.write(1, 1);
    vc1.write(1, 4);
    vc1.rbsp_trailing();
    std::vector<BYTE> vc1buf{ 0, 0, 1, 0x0F };
    vc1buf.insert(vc1buf.end(), vc1.bytes().begin(), vc1.bytes().end());
    while (vc1buf.size() < 16U)
    {
        vc1buf.push_back(0);
    }
    CVC1HeaderParser pic(vc1buf.data(), vc1buf.size(), AV_CODEC_ID_VC1);
    CHECK_EQ(pic.ParseVC1PictureType(skipped.data(), static_cast<int>(skipped.size())), AV_PICTURE_TYPE_P);

    BitWriter simple;
    simple.write(0, 2);
    simple.write(0, 1);
    simple.write(0, 1);
    simple.write(0, 3);
    simple.write(0, 5);
    simple.write(0, 1);
    simple.write(0, 1);
    simple.write(0, 1);
    simple.write(0, 1);
    simple.write(0, 1);
    simple.write(0, 1);
    simple.write(0, 2);
    simple.write(0, 1);
    simple.write(0, 1);
    simple.write(0, 1);
    simple.write(0, 1);
    simple.write(0, 1);
    simple.write(0, 3);
    simple.write(0, 2);
    simple.write(0, 1);
    simple.rbsp_trailing();
    std::vector<BYTE> simpleBuf{ padded(std::vector<BYTE>(simple.bytes().begin(), simple.bytes().end())) };
    CVC1HeaderParser simplePic(simpleBuf.data(), simple.bytes().size(), AV_CODEC_ID_WMV3);
    CHECK(simplePic.hdr.valid);
    CHECK_EQ(simplePic.hdr.profile, 0);
    const std::array<BYTE, 8U> simpleI{ 0x00, 0, 0, 0, 0, 0, 0, 0 };
    CHECK_EQ(simplePic.ParseVC1PictureType(simpleI.data(), static_cast<int>(simpleI.size())), AV_PICTURE_TYPE_I);
    const std::array<BYTE, 8U> simpleP{ 0x20, 0, 0, 0, 0, 0, 0, 0 };
    CHECK_EQ(simplePic.ParseVC1PictureType(simpleP.data(), static_cast<int>(simpleP.size())), AV_PICTURE_TYPE_P);

    BitWriter mainProf;
    mainProf.write(1, 2);
    mainProf.write(0, 1);
    mainProf.write(0, 1);
    mainProf.write(0, 3);
    mainProf.write(0, 5);
    mainProf.write(0, 1);
    mainProf.write(0, 1);
    mainProf.write(0, 1);
    mainProf.write(0, 1);
    mainProf.write(0, 1);
    mainProf.write(0, 1);
    mainProf.write(0, 2);
    mainProf.write(0, 1);
    mainProf.write(0, 1);
    mainProf.write(0, 1);
    mainProf.write(0, 1);
    mainProf.write(0, 1);
    mainProf.write(0, 3);
    mainProf.write(0, 2);
    mainProf.write(0, 1);
    mainProf.rbsp_trailing();
    std::vector<BYTE> mainBuf{ padded(std::vector<BYTE>(mainProf.bytes().begin(), mainProf.bytes().end())) };
    CVC1HeaderParser mainPic(mainBuf.data(), mainProf.bytes().size(), AV_CODEC_ID_WMV3);
    CHECK(mainPic.hdr.valid);
    CHECK_EQ(mainPic.hdr.profile, 1);
    CHECK_EQ(mainPic.ParseVC1PictureType(simpleI.data(), static_cast<int>(simpleI.size())), AV_PICTURE_TYPE_I);
    CHECK_EQ(mainPic.ParseVC1PictureType(simpleP.data(), static_cast<int>(simpleP.size())), AV_PICTURE_TYPE_P);

    BitWriter wmvB;
    wmvB.write(0, 2);
    wmvB.write(0, 1);
    wmvB.write(0, 1);
    wmvB.write(0, 3);
    wmvB.write(0, 5);
    wmvB.write(0, 1);
    wmvB.write(0, 1);
    wmvB.write(0, 1);
    wmvB.write(0, 1);
    wmvB.write(0, 1);
    wmvB.write(0, 1);
    wmvB.write(0, 2);
    wmvB.write(0, 1);
    wmvB.write(0, 1);
    wmvB.write(0, 1);
    wmvB.write(0, 1);
    wmvB.write(1, 1);
    wmvB.write(3, 3);
    wmvB.write(0, 2);
    wmvB.write(1, 1);
    wmvB.rbsp_trailing();
    std::vector<BYTE> wmvBBuf{ padded(std::vector<BYTE>(wmvB.bytes().begin(), wmvB.bytes().end())) };
    CVC1HeaderParser wmvBPic(wmvBBuf.data(), wmvB.bytes().size(), AV_CODEC_ID_WMV3);
    CHECK(wmvBPic.hdr.valid);
    CHECK_EQ(wmvBPic.hdr.bframes, 3);
    const std::array<BYTE, 8U> wmvI{ 0x04, 0, 0, 0, 0, 0, 0, 0 };
    const std::array<BYTE, 8U> wmvBFrame{ 0x00, 0, 0, 0, 0, 0, 0, 0 };
    const std::array<BYTE, 8U> wmvP{ 0x08, 0, 0, 0, 0, 0, 0, 0 };
    CHECK_EQ(wmvBPic.ParseVC1PictureType(wmvI.data(), static_cast<int>(wmvI.size())), AV_PICTURE_TYPE_I);
    CHECK_EQ(wmvBPic.ParseVC1PictureType(wmvBFrame.data(), static_cast<int>(wmvBFrame.size())), AV_PICTURE_TYPE_B);
    CHECK_EQ(wmvBPic.ParseVC1PictureType(wmvP.data(), static_cast<int>(wmvP.size())), AV_PICTURE_TYPE_P);

    BitWriter vc1Field;
    vc1Field.write(3, 2);
    vc1Field.write(1, 3);
    vc1Field.write(1, 2);
    vc1Field.write(0, 3);
    vc1Field.write(0, 5);
    vc1Field.write(0, 1);
    vc1Field.write(79, 12);
    vc1Field.write(59, 12);
    vc1Field.write(0, 1);
    vc1Field.write(1, 1);
    vc1Field.write(0, 4);
    vc1Field.write(1, 1);
    vc1Field.write(319, 14);
    vc1Field.write(239, 14);
    vc1Field.write(1, 1);
    vc1Field.write(15, 4);
    vc1Field.write(3, 8);
    vc1Field.write(2, 8);
    vc1Field.rbsp_trailing();
    std::vector<BYTE> vc1FieldBuf{ 0, 0, 1, 0x0F };
    vc1FieldBuf.insert(vc1FieldBuf.end(), vc1Field.bytes().begin(), vc1Field.bytes().end());
    while (vc1FieldBuf.size() < 16U)
    {
        vc1FieldBuf.push_back(0);
    }
    CVC1HeaderParser fieldPic(vc1FieldBuf.data(), vc1FieldBuf.size(), AV_CODEC_ID_VC1);
    CHECK_EQ(fieldPic.hdr.interlaced, 1);
    const std::array<BYTE, 8U> fieldI{ 0xC0, 0, 0, 0, 0, 0, 0, 0 };
    const std::array<BYTE, 8U> fieldP{ 0xD0, 0, 0, 0, 0, 0, 0, 0 };
    const std::array<BYTE, 8U> fieldB{ 0xE0, 0, 0, 0, 0, 0, 0, 0 };
    const std::array<BYTE, 8U> fieldBI{ 0xF0, 0, 0, 0, 0, 0, 0, 0 };
    CHECK_EQ(fieldPic.ParseVC1PictureType(fieldI.data(), static_cast<int>(fieldI.size())), AV_PICTURE_TYPE_I);
    CHECK_EQ(fieldPic.ParseVC1PictureType(fieldP.data(), static_cast<int>(fieldP.size())), AV_PICTURE_TYPE_P);
    CHECK_EQ(fieldPic.ParseVC1PictureType(fieldB.data(), static_cast<int>(fieldB.size())), AV_PICTURE_TYPE_B);
    CHECK_EQ(fieldPic.ParseVC1PictureType(fieldBI.data(), static_cast<int>(fieldBI.size())), AV_PICTURE_TYPE_BI);
}

namespace
{
std::vector<BYTE> leftover_coreless_hd(const unsigned durationCode = 0U, const bool blownUp = false,
                                      const unsigned rateCode = 12U)
{
    BitWriter w;
    w.write(0x64, 8);
    w.write(0x58, 8);
    w.write(0x20, 8);
    w.write(0x25, 8);
    w.write(0, 8);
    w.write(0, 2);
    w.write(blownUp ? 1U : 0U, 1);
    if (blownUp)
    {
        w.write(16, 12);
        w.write(64, 20);
    }
    else
    {
        w.write(16, 8);
        w.write(64, 16);
    }
    w.write(1, 1);
    w.write(0, 2);
    w.write(durationCode, 3);
    w.write(0, 1);
    w.write(0, 3);
    w.write(0, 3);
    w.write(0, 1);
    w.write(0, 1);
    w.write(64, blownUp ? 20U : 16U);
    w.write(0, 9);
    w.write(0, 3);
    w.write(0, 1);
    w.write(0, 1);
    w.write(0, 1);
    w.write(16, 5);
    w.write(rateCode, 4);
    w.write(1, 8);
    w.write(0, 1);
    w.rbsp_trailing();
    std::vector<BYTE> out{ 0x00, 0x00 };
    out.insert(out.end(), w.bytes().begin(), w.bytes().end());
    out.resize(out.size() + 64U, 0);
    return out;
}

std::vector<BYTE> leftover_coreless_hd_optional()
{
    BitWriter w;
    w.write(0x64, 8);
    w.write(0x58, 8);
    w.write(0x20, 8);
    w.write(0x25, 8);
    w.write(0, 8);
    w.write(0, 2);
    w.write(0, 1);
    w.write(16, 8);
    w.write(64, 16);
    w.write(1, 1);
    w.write(0, 2);
    w.write(0, 3);
    w.write(1, 1);
    w.write(0, 4);
    w.write(0, 32);
    w.write(0, 3);
    w.write(0, 3);
    w.write(0, 1);
    w.write(1, 1);
    w.write(0, 2);
    w.write(0, 2);
    w.write(0, 2);
    w.write(0, 4);
    w.write(64, 16);
    w.write(0, 9);
    w.write(0, 3);
    w.write(1, 1);
    w.write(0, 4);
    w.write(1, 1);
    w.write(0, 24);
    w.write(1, 1);
    w.write(0, 10);
    w.write(0x41, 8);
    w.write(16, 5);
    w.write(12, 4);
    w.write(1, 8);
    w.write(1, 1);
    w.write(1, 1);
    w.write(0, 2);
    w.write(0x3, 4);
    w.write(0, 3);
    w.rbsp_trailing();
    std::vector<BYTE> out{ 0x00, 0x00 };
    out.insert(out.end(), w.bytes().begin(), w.bytes().end());
    out.resize(out.size() + 64U, 0);
    return out;
}
}

LAV_TEST(nalu, leftover_clamp_ref_and_hevc)
{
    const std::vector<BYTE> claimed{ 0x00, 0x00, 0x00, 0x10, 0x65, 0x80, 0x11, 0x22 };
    const std::vector<BYTE> claimedPad{ padded(claimed) };
    CH264Nalu nalu;
    nalu.SetBuffer(claimedPad.data(), claimed.size(), 4);
    CHECK(nalu.ReadNext());
    CHECK_EQ(nalu.GetDataLength(), 4U);
    CHECK_EQ(nalu.GetType(), NALU_TYPE_IDR);

    const std::vector<BYTE> nonref{ 0x00, 0x00, 0x00, 0x01, 0x01, 0x80, 0x11 };
    const std::vector<BYTE> nonrefPad{ padded(nonref) };
    CH264Nalu slice;
    slice.SetBuffer(nonrefPad.data(), nonref.size(), 0);
    CHECK(slice.ReadNext());
    CHECK(!slice.IsRefFrame());
    const std::vector<BYTE> idr{ 0x00, 0x00, 0x00, 0x01, 0x65, 0x80, 0x11 };
    const std::vector<BYTE> idrPad{ padded(idr) };
    CH264Nalu idrNalu;
    idrNalu.SetBuffer(idrPad.data(), idr.size(), 0);
    CHECK(idrNalu.ReadNext());
    CHECK(idrNalu.IsRefFrame());

    const std::vector<BYTE> shortHevc{ 0x00, 0x00, 0x00, 0x01, 0x42 };
    const std::vector<BYTE> shortPad{ padded(shortHevc) };
    CH265Nalu hevc;
    hevc.SetBuffer(shortPad.data(), shortHevc.size(), 0);
    CHECK(!hevc.ReadNext());
}

LAV_TEST(audio_bitstream, leftover_coreless_hd)
{
    DTSParserContext *ctx{ nullptr };
    CHECK_EQ(init_dts_parser(&ctx), 0);
    const std::vector<BYTE> hd{ leftover_coreless_hd() };
    const std::vector<BYTE> hdPad{ padded(hd) };
    DTSHeader hdr{};
    parse_dts_header(ctx, &hdr, const_cast<BYTE *>(hdPad.data()), static_cast<unsigned>(hd.size()));
    CHECK_EQ(hdr.HasCore, 0U);
    CHECK_EQ(hdr.IsHD, 1U);
    CHECK_EQ(hdr.Blocks, 16U);
    CHECK_EQ(hdr.SampleRate, 48000U);
    close_dts_parser(&ctx);

    CBitstreamParser parser;
    CHECK_EQ(parser.Parse(AV_CODEC_ID_DTS, const_cast<BYTE *>(hdPad.data()), static_cast<DWORD>(hd.size())), S_OK);
    CHECK_EQ(parser.m_bDTSHD, TRUE);
    CHECK_EQ(parser.m_dwBlocks, 16U);
    CHECK_EQ(parser.m_dwSampleRate, 48000U);

    std::vector<BYTE> leCore(kDtsCoreFrame.begin(), kDtsCoreFrame.end());
    for (std::size_t i{ 0U }; (i + 1U) < leCore.size(); i += 2U)
    {
        const BYTE tmp{ leCore[i] };
        leCore[i] = leCore[i + 1U];
        leCore[i + 1U] = tmp;
    }
    DTSParserContext *leCtx{ nullptr };
    CHECK_EQ(init_dts_parser(&leCtx), 0);
    DTSHeader beHdr{};
    const std::vector<BYTE> bePad{ padded(std::vector<BYTE>(kDtsCoreFrame.begin(), kDtsCoreFrame.end())) };
    parse_dts_header(leCtx, &beHdr, const_cast<BYTE *>(bePad.data()), static_cast<unsigned>(kDtsCoreFrame.size()));
    CHECK_EQ(beHdr.HasCore, 1U);
    CHECK(beHdr.FrameSize > 0U);
    std::vector<BYTE> leHd{ leCore };
    if (beHdr.FrameSize < leHd.size())
    {
        const std::vector<BYTE> hdTail{ leftover_coreless_hd() };
        leHd.insert(leHd.begin() + static_cast<std::ptrdiff_t>(beHdr.FrameSize), hdTail.begin(), hdTail.end());
    }
    const std::vector<BYTE> lePad{ padded(leHd) };
    DTSHeader leHdr{};
    parse_dts_header(leCtx, &leHdr, const_cast<BYTE *>(lePad.data()), static_cast<unsigned>(leHd.size()));
    CHECK_EQ(leHdr.HasCore, 1U);
    CHECK_EQ(leHdr.IsHD, 0U);
    close_dts_parser(&leCtx);

    CBitstreamParser hold;
    CHECK_EQ(hold.Parse(AV_CODEC_ID_DTS, const_cast<BYTE *>(hdPad.data()), static_cast<DWORD>(hd.size())), S_OK);
    const DWORD heldSamples{ hold.m_dwSamples };
    const DWORD heldRate{ hold.m_dwSampleRate };
    std::vector<BYTE> nodur{ 0x00, 0x00, 0x64, 0x58, 0x20, 0x25 };
    nodur.resize(32U, 0);
    const std::vector<BYTE> nodurPad{ padded(nodur) };
    hold.Parse(AV_CODEC_ID_DTS, const_cast<BYTE *>(nodurPad.data()), static_cast<DWORD>(nodur.size()));
    CHECK_EQ(hold.m_dwSamples, heldSamples);
    CHECK_EQ(hold.m_dwSampleRate, heldRate);

    DTSParserContext *durCtx{ nullptr };
    CHECK_EQ(init_dts_parser(&durCtx), 0);
    const std::vector<BYTE> hd1024{ leftover_coreless_hd(1) };
    const std::vector<BYTE> hd1024Pad{ padded(hd1024) };
    DTSHeader durHdr{};
    parse_dts_header(durCtx, &durHdr, const_cast<BYTE *>(hd1024Pad.data()), static_cast<unsigned>(hd1024.size()));
    CHECK_EQ(durHdr.HasCore, 0U);
    CHECK_EQ(durHdr.IsHD, 1U);
    CHECK_EQ(durHdr.Blocks, 32U);
    close_dts_parser(&durCtx);

    CBitstreamParser durParser;
    CHECK_EQ(durParser.Parse(AV_CODEC_ID_DTS, const_cast<BYTE *>(hd1024Pad.data()), static_cast<DWORD>(hd1024.size())),
             S_OK);
    CHECK_EQ(durParser.m_dwBlocks, 32U);
    CHECK_EQ(durParser.m_dwSamples, 1024U);

    DTSParserContext *coreHdCtx{ nullptr };
    CHECK_EQ(init_dts_parser(&coreHdCtx), 0);
    const std::vector<BYTE> beCorePad{ padded(std::vector<BYTE>(kDtsCoreFrame.begin(), kDtsCoreFrame.end())) };
    DTSHeader coreHdr{};
    parse_dts_header(coreHdCtx, &coreHdr, const_cast<BYTE *>(beCorePad.data()),
                     static_cast<unsigned>(kDtsCoreFrame.size()));
    CHECK_EQ(coreHdr.HasCore, 1U);
    CHECK(coreHdr.FrameSize > 0U);
    std::vector<BYTE> beCoreHd(kDtsCoreFrame.begin(), kDtsCoreFrame.end());
    beCoreHd.insert(beCoreHd.end(), hd.begin(), hd.end());
    const std::vector<BYTE> beCoreHdPad{ padded(beCoreHd) };
    DTSHeader coreHdHdr{};
    parse_dts_header(coreHdCtx, &coreHdHdr, const_cast<BYTE *>(beCoreHdPad.data()),
                     static_cast<unsigned>(beCoreHd.size()));
    CHECK_EQ(coreHdHdr.HasCore, 1U);
    CHECK_EQ(coreHdHdr.IsHD, 1U);
    close_dts_parser(&coreHdCtx);

    CBitstreamParser coreHdParser;
    CHECK_EQ(coreHdParser.Parse(AV_CODEC_ID_DTS, const_cast<BYTE *>(beCoreHdPad.data()),
                                static_cast<DWORD>(beCoreHd.size())),
             S_OK);
    CHECK_EQ(coreHdParser.m_bDTSHD, TRUE);

    DTSParserContext *blownCtx{ nullptr };
    CHECK_EQ(init_dts_parser(&blownCtx), 0);
    const std::vector<BYTE> blown{ leftover_coreless_hd(0U, true) };
    const std::vector<BYTE> blownPad{ padded(blown) };
    DTSHeader blownHdr{};
    parse_dts_header(blownCtx, &blownHdr, const_cast<BYTE *>(blownPad.data()), static_cast<unsigned>(blown.size()));
    CHECK_EQ(blownHdr.HasCore, 0U);
    CHECK_EQ(blownHdr.IsHD, 1U);
    CHECK_EQ(blownHdr.Blocks, 16U);
    CHECK_EQ(blownHdr.SampleRate, 48000U);
    close_dts_parser(&blownCtx);

    CBitstreamParser blownParser;
    CHECK_EQ(blownParser.Parse(AV_CODEC_ID_DTS, const_cast<BYTE *>(blownPad.data()), static_cast<DWORD>(blown.size())),
             S_OK);
    CHECK_EQ(blownParser.m_bDTSHD, TRUE);
    CHECK_EQ(blownParser.m_dwBlocks, 16U);
    CHECK_EQ(blownParser.m_dwSampleRate, 48000U);

    DTSParserContext *rateCtx{ nullptr };
    CHECK_EQ(init_dts_parser(&rateCtx), 0);
    const std::vector<BYTE> hd96{ leftover_coreless_hd(0U, false, 13U) };
    const std::vector<BYTE> hd96Pad{ padded(hd96) };
    DTSHeader rateHdr{};
    parse_dts_header(rateCtx, &rateHdr, const_cast<BYTE *>(hd96Pad.data()), static_cast<unsigned>(hd96.size()));
    CHECK_EQ(rateHdr.HasCore, 0U);
    CHECK_EQ(rateHdr.IsHD, 1U);
    CHECK_EQ(rateHdr.SampleRate, 96000U);
    close_dts_parser(&rateCtx);

    CBitstreamParser rateParser;
    CHECK_EQ(rateParser.Parse(AV_CODEC_ID_DTS, const_cast<BYTE *>(hd96Pad.data()), static_cast<DWORD>(hd96.size())), S_OK);
    CHECK_EQ(rateParser.m_dwSampleRate, 96000U);

    DTSParserContext *optCtx{ nullptr };
    CHECK_EQ(init_dts_parser(&optCtx), 0);
    const std::vector<BYTE> hdOpt{ leftover_coreless_hd_optional() };
    const std::vector<BYTE> hdOptPad{ padded(hdOpt) };
    DTSHeader optHdr{};
    parse_dts_header(optCtx, &optHdr, const_cast<BYTE *>(hdOptPad.data()), static_cast<unsigned>(hdOpt.size()));
    CHECK_EQ(optHdr.HasCore, 0U);
    CHECK_EQ(optHdr.IsHD, 1U);
    CHECK_EQ(optHdr.Blocks, 16U);
    CHECK_EQ(optHdr.SampleRate, 48000U);
    CHECK_EQ(optHdr.HDTotalChannels, 2U);
    CHECK_EQ(optHdr.HDSpeakerMask, 0x3U);
    close_dts_parser(&optCtx);

    CBitstreamParser optParser;
    CHECK_EQ(optParser.Parse(AV_CODEC_ID_DTS, const_cast<BYTE *>(hdOptPad.data()), static_cast<DWORD>(hdOpt.size())),
             S_OK);
    CHECK_EQ(optParser.m_bDTSHD, TRUE);
    CHECK_EQ(optParser.m_dwBlocks, 16U);
    CHECK_EQ(optParser.m_dwSampleRate, 48000U);

    DTSParserContext *xchCtx{ nullptr };
    CHECK_EQ(init_dts_parser(&xchCtx), 0);
    std::vector<BYTE> hdXch{ leftover_coreless_hd() };
    hdXch.push_back(0x5A);
    hdXch.push_back(0x5A);
    hdXch.push_back(0x5A);
    hdXch.push_back(0x5A);
    hdXch.resize(hdXch.size() + 16U, 0);
    const std::vector<BYTE> hdXchPad{ padded(hdXch) };
    DTSHeader hdXchHdr{};
    CHECK(parse_dts_header(xchCtx, &hdXchHdr, const_cast<BYTE *>(hdXchPad.data()), static_cast<unsigned>(hdXch.size())) >=
          0);
    CHECK_EQ(hdXchHdr.HasCore, 0U);
    CHECK_EQ(hdXchHdr.IsHD, 1U);
    CHECK_EQ(hdXchHdr.XChChannelLayout, 1U);

    BitWriter xxchHd;
    xxchHd.write(0x47004A03U, 32);
    xxchHd.write(0, 8);
    xxchHd.write(2, 2);
    xxchHd.write(0, 6);
    xxchHd.rbsp_trailing();
    std::vector<BYTE> hdXxch{ leftover_coreless_hd() };
    hdXxch.insert(hdXxch.end(), xxchHd.bytes().begin(), xxchHd.bytes().end());
    hdXxch.resize(hdXxch.size() + 16U, 0);
    const std::vector<BYTE> hdXxchPad{ padded(hdXxch) };
    DTSHeader hdXxchHdr{};
    CHECK(parse_dts_header(xchCtx, &hdXxchHdr, const_cast<BYTE *>(hdXxchPad.data()),
                           static_cast<unsigned>(hdXxch.size())) >= 0);
    CHECK_EQ(hdXxchHdr.IsHD, 1U);
    CHECK_EQ(hdXxchHdr.XChChannelLayout, 2U);

    BitWriter xchCore;
    xchCore.write(0x7FFE8001U, 32);
    xchCore.write(1, 1);
    xchCore.write(31, 5);
    xchCore.write(0, 1);
    xchCore.write(15, 7);
    xchCore.write(95, 14);
    xchCore.write(2, 6);
    xchCore.write(13, 4);
    xchCore.write(0, 5);
    xchCore.write(0, 1);
    xchCore.write(0, 1);
    xchCore.write(0, 1);
    xchCore.write(0, 1);
    xchCore.write(0, 1);
    xchCore.write(0, 3);
    xchCore.write(1, 1);
    xchCore.write(0, 1);
    xchCore.write(1, 2);
    xchCore.write(0, 1);
    xchCore.write(0, 1);
    xchCore.write(0, 4);
    xchCore.write(0, 2);
    xchCore.write(0, 1);
    xchCore.write(0, 2);
    xchCore.write(0, 1);
    xchCore.write(0, 1);
    xchCore.write(0, 4);
    xchCore.rbsp_trailing();
    std::vector<BYTE> xchCoreBuf(96U, 0);
    const auto &xchCoreBytes{ xchCore.bytes() };
    std::memcpy(xchCoreBuf.data(), xchCoreBytes.data(),
                (xchCoreBytes.size() < xchCoreBuf.size()) ? xchCoreBytes.size() : xchCoreBuf.size());
    xchCoreBuf.push_back(0x5A);
    xchCoreBuf.push_back(0x5A);
    xchCoreBuf.push_back(0x5A);
    xchCoreBuf.push_back(0x5A);
    BitWriter xchExt;
    xchExt.write(0, 10);
    xchExt.write(3, 4);
    xchExt.rbsp_trailing();
    xchCoreBuf.insert(xchCoreBuf.end(), xchExt.bytes().begin(), xchExt.bytes().end());
    xchCoreBuf.resize(xchCoreBuf.size() + 16U, 0);
    const std::vector<BYTE> xchCorePad{ padded(xchCoreBuf) };
    DTSHeader xchCoreHdr{};
    CHECK(parse_dts_header(xchCtx, &xchCoreHdr, const_cast<BYTE *>(xchCorePad.data()),
                           static_cast<unsigned>(xchCoreBuf.size())) >= 0);
    CHECK_EQ(xchCoreHdr.HasCore, 1U);
    CHECK_EQ(xchCoreHdr.LFE, 1U);
    CHECK_EQ(xchCoreHdr.XChChannelLayout, 3U);

    BitWriter xxchCore;
    xxchCore.write(0x7FFE8001U, 32);
    xxchCore.write(1, 1);
    xxchCore.write(31, 5);
    xxchCore.write(0, 1);
    xxchCore.write(15, 7);
    xxchCore.write(95, 14);
    xxchCore.write(2, 6);
    xxchCore.write(13, 4);
    xxchCore.write(0, 5);
    xxchCore.write(0, 1);
    xxchCore.write(0, 1);
    xxchCore.write(0, 1);
    xxchCore.write(0, 1);
    xxchCore.write(0, 1);
    xxchCore.write(6, 3);
    xxchCore.write(1, 1);
    xxchCore.write(0, 1);
    xxchCore.write(0, 2);
    xxchCore.write(0, 1);
    xxchCore.write(0, 1);
    xxchCore.write(0, 4);
    xxchCore.write(0, 2);
    xxchCore.write(1, 1);
    xxchCore.write(0, 2);
    xxchCore.write(0, 1);
    xxchCore.write(0, 1);
    xxchCore.write(0, 4);
    xxchCore.rbsp_trailing();
    std::vector<BYTE> xxchCoreBuf(96U, 0);
    const auto &xxchCoreBytes{ xxchCore.bytes() };
    std::memcpy(xxchCoreBuf.data(), xxchCoreBytes.data(),
                (xxchCoreBytes.size() < xxchCoreBuf.size()) ? xxchCoreBytes.size() : xxchCoreBuf.size());
    BitWriter xxchExt;
    xxchExt.write(0x47004A03U, 32);
    xxchExt.write(0, 8);
    xxchExt.write(1, 2);
    xxchExt.write(0, 6);
    xxchExt.rbsp_trailing();
    xxchCoreBuf.insert(xxchCoreBuf.end(), xxchExt.bytes().begin(), xxchExt.bytes().end());
    xxchCoreBuf.resize(xxchCoreBuf.size() + 16U, 0);
    const std::vector<BYTE> xxchCorePad{ padded(xxchCoreBuf) };
    DTSHeader xxchCoreHdr{};
    CHECK(parse_dts_header(xchCtx, &xxchCoreHdr, const_cast<BYTE *>(xxchCorePad.data()),
                           static_cast<unsigned>(xxchCoreBuf.size())) >= 0);
    CHECK_EQ(xxchCoreHdr.HasCore, 1U);
    CHECK_EQ(xxchCoreHdr.ES, 1U);
    CHECK_EQ(xxchCoreHdr.XChChannelLayout, 1U);
    close_dts_parser(&xchCtx);
}

LAV_TEST(nalu, remaining_hevc_sublayer_and_vc1)
{
    std::vector<BYTE> hsps{ hevc_sps(1, 120, 1, 0, 1, 0, false, false) };
    CHEVCSequenceParser hevc;
    std::vector<BYTE> hnal{ hevc_nal(hsps) };
    std::vector<BYTE> annex_pad{ padded(hnal) };
    CHECK_EQ(hevc.ParseNALs(annex_pad.data(), hnal.size(), 0), S_OK);
    CHECK(hevc.sps.valid);

    BitWriter layers;
    layers.write(0, 4);
    layers.write(1, 3);
    layers.write(1, 1);
    layers.write(0, 2);
    layers.write(0, 1);
    layers.write(1, 5);
    for (int i{ 0 }; i < 32; ++i)
    {
        layers.write((i == 1) ? 1U : 0U, 1);
    }
    layers.write(1, 1);
    layers.write(0, 1);
    layers.write(1, 1);
    layers.write(1, 1);
    layers.write(0, 21);
    layers.write(0, 22);
    layers.write(0, 1);
    layers.write(120, 8);
    layers.write(1, 1);
    layers.write(1, 1);
    for (int i{ 1 }; i < 8; ++i)
    {
        layers.write(0, 2);
    }
    layers.write(0, 2);
    layers.write(0, 1);
    layers.write(1, 5);
    for (int i{ 0 }; i < 32; ++i)
    {
        layers.write(0, 1);
    }
    layers.write(1, 1);
    layers.write(0, 1);
    layers.write(1, 1);
    layers.write(1, 1);
    layers.write(0, 22);
    layers.write(0, 22);
    layers.write(120, 8);
    layers.write_ue(0);
    layers.write_ue(1);
    layers.write_ue(64);
    layers.write_ue(64);
    layers.write(0, 1);
    layers.write_ue(0);
    layers.write_ue(0);
    layers.rbsp_trailing();
    std::vector<BYTE> layerNal{ hevc_nal(std::vector<BYTE>(layers.bytes().begin(), layers.bytes().end())) };
    std::vector<BYTE> layerPad{ padded(layerNal) };
    CHEVCSequenceParser layered;
    CHECK_EQ(layered.ParseNALs(layerPad.data(), layerNal.size(), 0), S_OK);
    CHECK(layered.sps.valid);
    CHECK_EQ(layered.sps.chroma, 1);

    BitWriter vc1;
    vc1.write(3, 2);
    vc1.write(1, 3);
    vc1.write(1, 2);
    vc1.write(0, 3);
    vc1.write(0, 5);
    vc1.write(0, 1);
    vc1.write(79, 12);
    vc1.write(59, 12);
    vc1.write(0, 1);
    vc1.write(0, 1);
    vc1.write(0, 4);
    vc1.write(1, 1);
    vc1.write(319, 14);
    vc1.write(239, 14);
    vc1.write(1, 1);
    vc1.write(1, 4);
    vc1.rbsp_trailing();
    std::vector<BYTE> vc1Seq{ 0, 0, 1, 0x0F };
    vc1Seq.insert(vc1Seq.end(), vc1.bytes().begin(), vc1.bytes().end());
    while (vc1Seq.size() < 16U)
    {
        vc1Seq.push_back(0);
    }
    CVC1HeaderParser pic(vc1Seq.data(), vc1Seq.size(), AV_CODEC_ID_VC1);
    CHECK(pic.hdr.valid);
    std::vector<BYTE> framed{ 0x00, 0x00, 0x01, 0x0D, 0xC0, 0, 0, 0 };
    CHECK_EQ(pic.ParseVC1PictureType(framed.data(), static_cast<int>(framed.size())), AV_PICTURE_TYPE_I);
}

LAV_TEST(audio_bitstream, leftover_eac3_short_blocks)
{
    BitWriter eac3;
    write_eac3(eac3, 0U);
    std::vector<BYTE> ebuf{ padded(std::vector<BYTE>(eac3.bytes().begin(), eac3.bytes().end())) };
    while (ebuf.size() < (32U + kPad))
    {
        ebuf.push_back(0);
    }
    CBitstreamParser ep;
    CHECK_EQ(ep.Parse(AV_CODEC_ID_EAC3, ebuf.data(), 32U), S_OK);
    CHECK_EQ(ep.m_dwSamples, 1536U);
    CHECK_EQ(ep.m_dwSampleRate, 48000U);
}

LAV_TEST(sequence, leftover_vui_scaling_hevc_and_vc1)
{
    BitWriter scaled;
    scaled.write(100, 8);
    scaled.write(0, 8);
    scaled.write(40, 8);
    scaled.write_ue(0);
    scaled.write_ue(1);
    scaled.write_ue(0);
    scaled.write_ue(0);
    scaled.write(0, 1);
    scaled.write(1, 1);
    scaled.write(1, 1);
    scaled.write_se(0);
    scaled.write_se(-8);
    for (int list{ 1 }; list < 8; ++list)
    {
        scaled.write(0, 1);
    }
    scaled.write_ue(0);
    scaled.write_ue(0);
    scaled.write_ue(0);
    scaled.write_ue(4);
    scaled.write(0, 1);
    scaled.write_ue(9);
    scaled.write_ue(7);
    scaled.write(1, 1);
    scaled.write(1, 1);
    scaled.write(1, 1);
    scaled.write_ue(0);
    scaled.write_ue(0);
    scaled.write_ue(0);
    scaled.write_ue(0);
    scaled.write(0, 1);
    scaled.rbsp_trailing();
    const std::vector<BYTE> scaledSps(scaled.bytes().begin(), scaled.bytes().end());
    auto annex{ annexb_nal(0x67, scaledSps, true) };
    std::vector<BYTE> annex_pad{ padded(annex) };
    CH264SequenceParser hp;
    CHECK_EQ(hp.ParseNALs(annex_pad.data(), annex.size(), 0), S_OK);
    CHECK(hp.sps.valid);
    CHECK_EQ(hp.sps.profile, 100);
    CHECK_EQ(hp.sps.ref_frames, 4);

    BitWriter noAr;
    noAr.write(66, 8);
    noAr.write(0, 8);
    noAr.write(30, 8);
    noAr.write_ue(0);
    noAr.write_ue(0);
    noAr.write_ue(0);
    noAr.write_ue(0);
    noAr.write_ue(2);
    noAr.write(0, 1);
    noAr.write_ue(9);
    noAr.write_ue(7);
    noAr.write(1, 1);
    noAr.write(1, 1);
    noAr.write(1, 1);
    noAr.write_ue(0);
    noAr.write_ue(0);
    noAr.write_ue(0);
    noAr.write_ue(0);
    noAr.write(1, 1);
    noAr.write(0, 1);
    noAr.write(0, 1);
    noAr.write(1, 1);
    noAr.write(5, 3);
    noAr.write(1, 1);
    noAr.write(1, 1);
    noAr.write(1, 8);
    noAr.write(1, 8);
    noAr.write(1, 8);
    noAr.rbsp_trailing();
    const std::vector<BYTE> noArSps(noAr.bytes().begin(), noAr.bytes().end());
    annex = annexb_nal(0x67, noArSps, true);
    annex_pad = padded(annex);
    CHECK_EQ(hp.ParseNALs(annex_pad.data(), annex.size(), 0), S_OK);
    CHECK(hp.sps.valid);
    CHECK(!hp.sps.ar_present);
    CHECK_EQ(hp.sps.full_range, 1);
    CHECK_EQ(hp.sps.primaries, 1);

    BitWriter overscan;
    overscan.write(66, 8);
    overscan.write(0, 8);
    overscan.write(30, 8);
    overscan.write_ue(0);
    overscan.write_ue(0);
    overscan.write_ue(0);
    overscan.write_ue(0);
    overscan.write_ue(2);
    overscan.write(0, 1);
    overscan.write_ue(9);
    overscan.write_ue(7);
    overscan.write(1, 1);
    overscan.write(1, 1);
    overscan.write(1, 1);
    overscan.write_ue(0);
    overscan.write_ue(0);
    overscan.write_ue(0);
    overscan.write_ue(0);
    overscan.write(1, 1);
    overscan.write(1, 1);
    overscan.write(1, 8);
    overscan.write(1, 1);
    overscan.write(1, 1);
    overscan.write(1, 1);
    overscan.write(5, 3);
    overscan.write(0, 1);
    overscan.write(1, 1);
    overscan.write(2, 8);
    overscan.write(2, 8);
    overscan.write(2, 8);
    overscan.rbsp_trailing();
    const std::vector<BYTE> overscanSps(overscan.bytes().begin(), overscan.bytes().end());
    annex = annexb_nal(0x67, overscanSps, true);
    annex_pad = padded(annex);
    CHECK_EQ(hp.ParseNALs(annex_pad.data(), annex.size(), 0), S_OK);
    CHECK(hp.sps.valid);
    CHECK(hp.sps.ar_present);
    CHECK_EQ(hp.sps.full_range, 0);
    CHECK_EQ(hp.sps.primaries, 2);

    BitWriter noSig;
    noSig.write(66, 8);
    noSig.write(0, 8);
    noSig.write(30, 8);
    noSig.write_ue(0);
    noSig.write_ue(0);
    noSig.write_ue(0);
    noSig.write_ue(0);
    noSig.write_ue(2);
    noSig.write(0, 1);
    noSig.write_ue(9);
    noSig.write_ue(7);
    noSig.write(1, 1);
    noSig.write(1, 1);
    noSig.write(1, 1);
    noSig.write_ue(0);
    noSig.write_ue(0);
    noSig.write_ue(0);
    noSig.write_ue(0);
    noSig.write(1, 1);
    noSig.write(1, 1);
    noSig.write(1, 8);
    noSig.write(0, 1);
    noSig.write(0, 1);
    noSig.rbsp_trailing();
    const std::vector<BYTE> noSigSps(noSig.bytes().begin(), noSig.bytes().end());
    annex = annexb_nal(0x67, noSigSps, true);
    annex_pad = padded(annex);
    CHECK_EQ(hp.ParseNALs(annex_pad.data(), annex.size(), 0), S_OK);
    CHECK(hp.sps.valid);
    CHECK_EQ(hp.sps.full_range, -1);
    CHECK_EQ(hp.sps.primaries, AVCOL_PRI_UNSPECIFIED);

    BitWriter noColor;
    noColor.write(66, 8);
    noColor.write(0, 8);
    noColor.write(30, 8);
    noColor.write_ue(0);
    noColor.write_ue(0);
    noColor.write_ue(0);
    noColor.write_ue(0);
    noColor.write_ue(2);
    noColor.write(0, 1);
    noColor.write_ue(9);
    noColor.write_ue(7);
    noColor.write(1, 1);
    noColor.write(1, 1);
    noColor.write(1, 1);
    noColor.write_ue(0);
    noColor.write_ue(0);
    noColor.write_ue(0);
    noColor.write_ue(0);
    noColor.write(1, 1);
    noColor.write(1, 1);
    noColor.write(1, 8);
    noColor.write(0, 1);
    noColor.write(1, 1);
    noColor.write(5, 3);
    noColor.write(1, 1);
    noColor.write(0, 1);
    noColor.rbsp_trailing();
    const std::vector<BYTE> noColorSps(noColor.bytes().begin(), noColor.bytes().end());
    annex = annexb_nal(0x67, noColorSps, true);
    annex_pad = padded(annex);
    CHECK_EQ(hp.ParseNALs(annex_pad.data(), annex.size(), 0), S_OK);
    CHECK(hp.sps.valid);
    CHECK_EQ(hp.sps.full_range, 1);
    CHECK_EQ(hp.sps.primaries, AVCOL_PRI_UNSPECIFIED);
    CHECK_EQ(hp.sps.trc, AVCOL_TRC_UNSPECIFIED);
    CHECK_EQ(hp.sps.colorspace, AVCOL_SPC_UNSPECIFIED);

    std::vector<BYTE> hvcc(23U, 0);
    hvcc[22U] = 2;
    hvcc.push_back(0x20);
    hvcc.push_back(0);
    hvcc.push_back(1);
    hvcc.push_back(0);
    hvcc.push_back(2);
    hvcc.push_back(0x40);
    hvcc.push_back(0x01);
    hvcc.push_back(0x21);
    hvcc.push_back(0);
    hvcc.push_back(1);
    hvcc.push_back(0);
    hvcc.push_back(2);
    hvcc.push_back(0x42);
    hvcc.push_back(0x01);
    CAnnexBConverter conv;
    BYTE *hout{ nullptr };
    int hsize{ 0 };
    CHECK_EQ(conv.ConvertHEVCExtradata(&hout, &hsize, hvcc.data(), static_cast<int>(hvcc.size())), S_OK);
    CHECK(hout != nullptr);
    bool sawVps{ false };
    bool sawSps{ false };
    for (int i{ 0 }; (i + 4) < hsize; ++i)
    {
        if ((hout[i] == 0) && (hout[i + 1] == 0) && (hout[i + 2] == 1) && (hout[i + 3] == 0x40))
        {
            sawVps = true;
        }
        if ((hout[i] == 0) && (hout[i + 1] == 0) && (hout[i + 2] == 1) && (hout[i + 3] == 0x42))
        {
            sawSps = true;
        }
    }
    CHECK(sawVps);
    CHECK(sawSps);
    av_freep(&hout);

    BitWriter ac344;
    ac344.write(0x0B77, 16);
    ac344.write(0, 16);
    ac344.write(1, 2);
    ac344.write(20, 6);
    ac344.write(8, 5);
    ac344.write(0, 3);
    ac344.write(2, 3);
    ac344.write(0, 2);
    ac344.write(0, 1);
    ac344.write(16, 5);
    ac344.write(0, 1);
    ac344.write(0, 1);
    ac344.write(0, 1);
    ac344.write(0, 2);
    ac344.write(0, 1);
    ac344.write(0, 1);
    ac344.write(0, 1);
    std::vector<BYTE> ac3buf{ padded(std::vector<BYTE>(ac344.bytes().begin(), ac344.bytes().end())) };
    while (ac3buf.size() < (32U + kPad))
    {
        ac3buf.push_back(0);
    }
    CBitstreamParser ac3p;
    CHECK_EQ(ac3p.Parse(AV_CODEC_ID_AC3, ac3buf.data(), 32U), S_OK);
    CHECK_EQ(ac3p.m_dwSampleRate, 44100U);

    BitWriter eac344;
    eac344.write(0x0B77, 16);
    eac344.write(0, 2);
    eac344.write(0, 3);
    eac344.write(63, 11);
    eac344.write(1, 2);
    eac344.write(3, 2);
    eac344.write(2, 3);
    eac344.write(0, 1);
    eac344.write(16, 5);
    eac344.write(11, 5);
    eac344.write(0, 1);
    eac344.write(0, 1);
    eac344.write(0, 1);
    eac344.write(0, 1);
    eac344.write(0, 1);
    eac344.write(0, 1);
    std::vector<BYTE> ebuf{ padded(std::vector<BYTE>(eac344.bytes().begin(), eac344.bytes().end())) };
    while (ebuf.size() < (32U + kPad))
    {
        ebuf.push_back(0);
    }
    CBitstreamParser ep44;
    CHECK_EQ(ep44.Parse(AV_CODEC_ID_EAC3, ebuf.data(), 32U), S_OK);
    CHECK_EQ(ep44.m_dwSampleRate, 44100U);

    BitWriter vc1;
    vc1.write(3, 2);
    vc1.write(0, 3);
    vc1.write(0, 2);
    vc1.write(0, 3);
    vc1.write(0, 5);
    vc1.write(0, 1);
    vc1.write(0, 1);
    vc1.write(0, 1);
    vc1.write(0, 1);
    vc1.write(0, 1);
    vc1.write(0, 1);
    vc1.write(79, 12);
    vc1.write(59, 12);
    vc1.write(0, 1);
    vc1.write(0, 1);
    vc1.write(0, 4);
    vc1.write(1, 1);
    vc1.write(319, 14);
    vc1.write(239, 14);
    vc1.write(1, 1);
    vc1.write(1, 4);
    vc1.rbsp_trailing();
    std::vector<BYTE> vc1Seq{ 0, 0, 1, 0x0F };
    vc1Seq.insert(vc1Seq.end(), vc1.bytes().begin(), vc1.bytes().end());
    while (vc1Seq.size() < 16U)
    {
        vc1Seq.push_back(0);
    }
    CVC1HeaderParser pic(vc1Seq.data(), vc1Seq.size(), AV_CODEC_ID_VC1);
    CHECK(pic.hdr.valid);
    const std::vector<BYTE> seqOnly{ 0x00, 0x00, 0x01, 0x0F, 0x00, 0x00, 0x01, 0x0E, 0x00, 0x00 };
    CHECK_EQ(pic.ParseVC1PictureType(seqOnly.data(), static_cast<int>(seqOnly.size())), AV_PICTURE_TYPE_NONE);

    BitWriter plane;
    plane.write(244, 8);
    plane.write(0, 8);
    plane.write(40, 8);
    plane.write_ue(0);
    plane.write_ue(3);
    plane.write(1, 1);
    plane.write_ue(0);
    plane.write_ue(0);
    plane.write(0, 1);
    plane.write(0, 1);
    plane.write_ue(0);
    plane.write_ue(0);
    plane.write_ue(0);
    plane.write_ue(2);
    plane.write(0, 1);
    plane.write_ue(9);
    plane.write_ue(7);
    plane.write(1, 1);
    plane.write(1, 1);
    plane.write(0, 1);
    plane.rbsp_trailing();
    const std::vector<BYTE> planeSps(plane.bytes().begin(), plane.bytes().end());
    annex = annexb_nal(0x67, planeSps, true);
    annex_pad = padded(annex);
    CH264SequenceParser planeParser;
    CHECK_EQ(planeParser.ParseNALs(annex_pad.data(), annex.size(), 0), S_OK);
    CHECK(planeParser.sps.valid);
    CHECK_EQ(planeParser.sps.chroma, 3);
    CHECK_EQ(planeParser.sps.ref_frames, 2);

    BitWriter disp;
    disp.write(3, 2);
    disp.write(1, 3);
    disp.write(1, 2);
    disp.write(0, 3);
    disp.write(0, 5);
    disp.write(0, 1);
    disp.write(79, 12);
    disp.write(59, 12);
    disp.write(0, 1);
    disp.write(0, 1);
    disp.write(0, 4);
    disp.write(1, 1);
    disp.write(159, 14);
    disp.write(119, 14);
    disp.write(0, 1);
    disp.rbsp_trailing();
    std::vector<BYTE> dispBuf{ 0, 0, 1, 0x0F };
    dispBuf.insert(dispBuf.end(), disp.bytes().begin(), disp.bytes().end());
    while (dispBuf.size() < 16U)
    {
        dispBuf.push_back(0);
    }
    CVC1HeaderParser dispParser(dispBuf.data(), dispBuf.size(), AV_CODEC_ID_VC1);
    CHECK(dispParser.hdr.valid);
    CHECK_EQ(dispParser.hdr.ar.num, 1);
    CHECK_EQ(dispParser.hdr.ar.den, 1);

    const std::array<BYTE, 2U> shortWmv{{ 0x00, 0x00 }};
    CVC1HeaderParser shortWmvParser(shortWmv.data(), shortWmv.size(), AV_CODEC_ID_WMV3);
    CHECK_EQ(shortWmvParser.hdr.valid, 0);
}

LAV_TEST(sequence, remaining_gap_h264_444_present_list)
{
    CH264SequenceParser hp;
    BitWriter scaled444;
    scaled444.write(244, 8);
    scaled444.write(0, 8);
    scaled444.write(40, 8);
    scaled444.write_ue(0);
    scaled444.write_ue(3);
    scaled444.write(0, 1);
    scaled444.write_ue(0);
    scaled444.write_ue(0);
    scaled444.write(0, 1);
    scaled444.write(1, 1);
    for (int list{ 0 }; list < 8; ++list)
    {
        scaled444.write(0, 1);
    }
    scaled444.write(1, 1);
    scaled444.write_se(0);
    for (int i{ 0 }; i < 63; ++i)
    {
        scaled444.write_se(0);
    }
    for (int list{ 0 }; list < 3; ++list)
    {
        scaled444.write(0, 1);
    }
    scaled444.write_ue(0);
    scaled444.write_ue(0);
    scaled444.write_ue(0);
    scaled444.write_ue(4);
    scaled444.write(0, 1);
    scaled444.write_ue(9);
    scaled444.write_ue(7);
    scaled444.write(0, 1);
    scaled444.write(0, 1);
    scaled444.write(1, 1);
    scaled444.write(0, 1);
    scaled444.write(1, 1);
    scaled444.write(1, 1);
    scaled444.write(1, 8);
    scaled444.write(0, 1);
    scaled444.write(1, 1);
    scaled444.write(5, 3);
    scaled444.write(1, 1);
    scaled444.write(1, 1);
    scaled444.write(1, 8);
    scaled444.write(1, 8);
    scaled444.write(1, 8);
    scaled444.rbsp_trailing();
    const std::vector<BYTE> scaled444Sps(scaled444.bytes().begin(), scaled444.bytes().end());
    const std::vector<BYTE> annex{ annexb_nal(0x67, scaled444Sps, true) };
    const std::vector<BYTE> annexPad{ padded(annex) };
    CHECK_EQ(hp.ParseNALs(annexPad.data(), annex.size(), 0), S_OK);
    CHECK(hp.sps.valid);
    CHECK_EQ(hp.sps.profile, 244);
    CHECK_EQ(hp.sps.chroma, 3);
    CHECK(hp.sps.ar_present);
    CHECK_EQ(hp.sps.primaries, 1);
    CHECK_EQ(hp.sps.trc, 1);
    CHECK_EQ(hp.sps.colorspace, 1);
    CHECK_EQ(hp.sps.full_range, 1);
}
