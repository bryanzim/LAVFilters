#include "harness.h"

#include "prefix.h"
#include "UnitStubs.h"

#include "BitWriter.h"
#include "IMediaSideDataFFmpeg.h"
#include "LAVFDemuxer.h"
#include "LAVFUtils.h"
#include "LAVFVideoHelper.h"
#include "Packet.h"
#include "UnitFixtures.h"
#include "moreuuids.h"

#include <array>
#include <cstdint>
#include <cstring>
#include <list>
#include <string>
#include <vector>


class LavUnitDemuxerAccess
{
  public:
    static HRESULT CreatePacketMediaType(CLAVFDemuxer &demuxer, Packet *packet, const AVCodecID codec, BYTE *extra,
                                         const int extraSize, BYTE *paramchange = nullptr, const int paramchangeSize = 0)
    {
        return demuxer.CreatePacketMediaType(packet, codec, extra, extraSize, paramchange, paramchangeSize);
    }

    static HRESULT QueueMVCExtension(CLAVFDemuxer &demuxer, Packet *packet)
    {
        return demuxer.QueueMVCExtension(packet);
    }

    static HRESULT CombineMVCBaseExtension(CLAVFDemuxer &demuxer, Packet *packet)
    {
        return demuxer.CombineMVCBaseExtension(packet);
    }

    static HRESULT FlushMVCExtensionQueue(CLAVFDemuxer &demuxer)
    {
        return demuxer.FlushMVCExtensionQueue();
    }
};

namespace
{
struct MemoryIo
{
    std::vector<BYTE> data;
    std::size_t pos{ 0U };
};

int mem_read(void *opaque, std::uint8_t *buf, const int size)
{
    MemoryIo *io{ static_cast<MemoryIo *>(opaque) };
    const int avail{ static_cast<int>(io->data.size() - io->pos) };
    const int got{ (size < avail) ? size : avail };
    if (got <= 0)
    {
        return AVERROR_EOF;
    }
    std::memcpy(buf, io->data.data() + io->pos, static_cast<std::size_t>(got));
    io->pos += static_cast<std::size_t>(got);
    return got;
}

std::int64_t mem_seek(void *opaque, const std::int64_t offset, const int whence)
{
    MemoryIo *io{ static_cast<MemoryIo *>(opaque) };
    if (whence == AVSEEK_SIZE)
    {
        return static_cast<std::int64_t>(io->data.size());
    }
    std::int64_t next{ offset };
    if (whence == SEEK_CUR)
    {
        next = static_cast<std::int64_t>(io->pos) + offset;
    }
    else if (whence == SEEK_END)
    {
        next = static_cast<std::int64_t>(io->data.size()) + offset;
    }
    if ((next < 0) || (next > static_cast<std::int64_t>(io->data.size())))
    {
        return -1;
    }
    io->pos = static_cast<std::size_t>(next);
    return next;
}

AVIOContext *make_avio(MemoryIo *io)
{
    constexpr int kBuf{ 4096 };
    auto *buffer{ static_cast<unsigned char *>(av_malloc(kBuf)) };
    return avio_alloc_context(buffer, kBuf, 0, io, mem_read, nullptr, mem_seek);
}

void free_avio(AVIOContext **pb)
{
    if ((pb == nullptr) || (*pb == nullptr))
    {
        return;
    }
    av_freep(&(*pb)->buffer);
    avio_context_free(pb);
}

std::uint32_t mpeg_crc32(const BYTE *data, const std::size_t size)
{
    std::uint32_t crc{ 0xFFFFFFFFU };
    for (std::size_t i{ 0U }; i < size; ++i)
    {
        crc ^= static_cast<std::uint32_t>(data[i]) << 24;
        for (int bit{ 0 }; bit < 8; ++bit)
        {
            crc = ((crc & 0x80000000U) != 0U) ? ((crc << 1) ^ 0x04C11DB7U) : (crc << 1);
        }
    }
    return crc;
}

void append_crc(std::vector<BYTE> &section)
{
    const std::uint32_t crc{ mpeg_crc32(section.data() + 1, section.size() - 1U) };
    section.push_back(static_cast<BYTE>(crc >> 24));
    section.push_back(static_cast<BYTE>(crc >> 16));
    section.push_back(static_cast<BYTE>(crc >> 8));
    section.push_back(static_cast<BYTE>(crc));
}

void append_u16(std::vector<BYTE> &out, const std::uint16_t value)
{
    out.push_back(static_cast<BYTE>(value & 0xFFU));
    out.push_back(static_cast<BYTE>(value >> 8));
}

void append_u32(std::vector<BYTE> &out, const std::uint32_t value)
{
    out.push_back(static_cast<BYTE>(value & 0xFFU));
    out.push_back(static_cast<BYTE>((value >> 8) & 0xFFU));
    out.push_back(static_cast<BYTE>((value >> 16) & 0xFFU));
    out.push_back(static_cast<BYTE>((value >> 24) & 0xFFU));
}

void append_fourcc(std::vector<BYTE> &out, const char *text)
{
    out.insert(out.end(), text, text + 4);
}

std::vector<BYTE> make_wav(const bool metadata)
{
    std::vector<BYTE> pcm(64U, 0);
    for (std::size_t i{ 0U }; i < pcm.size(); i += 2U)
    {
        pcm[i] = 0x11;
        pcm[i + 1U] = 0x22;
    }

    auto chunk = [](const char *id, const std::vector<BYTE> &payload) {
        std::vector<BYTE> out;
        append_fourcc(out, id);
        append_u32(out, static_cast<std::uint32_t>(payload.size()));
        out.insert(out.end(), payload.begin(), payload.end());
        if ((payload.size() & 1U) != 0U)
        {
            out.push_back(0);
        }
        return out;
    };

    std::vector<BYTE> body;
    append_fourcc(body, "WAVE");
    append_fourcc(body, "fmt ");
    append_u32(body, 16);
    append_u16(body, 1);
    append_u16(body, 2);
    append_u32(body, 48000);
    append_u32(body, 48000 * 4);
    append_u16(body, 4);
    append_u16(body, 16);

    if (metadata)
    {
        std::vector<BYTE> info;
        append_fourcc(info, "INFO");
        const std::vector<BYTE> title{ 'U', 'n', 'i', 't', 0 };
        const auto inam{ chunk("INAM", title) };
        info.insert(info.end(), inam.begin(), inam.end());
        append_fourcc(body, "LIST");
        append_u32(body, static_cast<std::uint32_t>(info.size()));
        body.insert(body.end(), info.begin(), info.end());

        std::vector<BYTE> cue;
        append_u32(cue, 1);
        append_u32(cue, 1);
        append_u32(cue, 0);
        append_fourcc(cue, "data");
        append_u32(cue, 0);
        append_u32(cue, 0);
        append_u32(cue, 0);
        const auto cueChunk{ chunk("cue ", cue) };
        body.insert(body.end(), cueChunk.begin(), cueChunk.end());

        std::vector<BYTE> adtl;
        append_fourcc(adtl, "adtl");
        std::vector<BYTE> labl;
        append_u32(labl, 1);
        const char label[]{ 'S', 't', 'a', 'r', 't', 0 };
        labl.insert(labl.end(), label, label + sizeof(label));
        const auto lablChunk{ chunk("labl", labl) };
        adtl.insert(adtl.end(), lablChunk.begin(), lablChunk.end());
        append_fourcc(body, "LIST");
        append_u32(body, static_cast<std::uint32_t>(adtl.size()));
        body.insert(body.end(), adtl.begin(), adtl.end());
    }

    append_fourcc(body, "data");
    append_u32(body, static_cast<std::uint32_t>(pcm.size()));
    body.insert(body.end(), pcm.begin(), pcm.end());

    std::vector<BYTE> wav;
    append_fourcc(wav, "RIFF");
    append_u32(wav, static_cast<std::uint32_t>(body.size()));
    wav.insert(wav.end(), body.begin(), body.end());
    return wav;
}

std::vector<BYTE> make_avi()
{
    const int width{ 16 };
    const int height{ 16 };
    const int frameSize{ width * height * 3 };
    std::vector<BYTE> frame(static_cast<std::size_t>(frameSize), 0x5A);

    std::vector<BYTE> strf;
    append_u32(strf, 40);
    append_u32(strf, static_cast<std::uint32_t>(width));
    append_u32(strf, static_cast<std::uint32_t>(height));
    append_u16(strf, 1);
    append_u16(strf, 24);
    append_u32(strf, 0);
    append_u32(strf, static_cast<std::uint32_t>(frameSize));
    append_u32(strf, 0);
    append_u32(strf, 0);
    append_u32(strf, 0);
    append_u32(strf, 0);

    std::vector<BYTE> strh;
    append_fourcc(strh, "vids");
    append_fourcc(strh, "DIB ");
    append_u32(strh, 0);
    append_u16(strh, 0);
    append_u16(strh, 0);
    append_u32(strh, 0);
    append_u32(strh, 1);
    append_u32(strh, 25);
    append_u32(strh, 0);
    append_u32(strh, 1);
    append_u32(strh, static_cast<std::uint32_t>(frameSize));
    append_u32(strh, 0xFFFFFFFFU);
    append_u32(strh, 0);
    append_u16(strh, 0);
    append_u16(strh, 0);
    append_u16(strh, static_cast<std::uint16_t>(width));
    append_u16(strh, static_cast<std::uint16_t>(height));

    auto list_chunk = [](const char *type, const std::vector<BYTE> &payload) {
        std::vector<BYTE> out;
        append_fourcc(out, "LIST");
        append_u32(out, static_cast<std::uint32_t>(payload.size() + 4U));
        append_fourcc(out, type);
        out.insert(out.end(), payload.begin(), payload.end());
        return out;
    };
    auto chunk = [](const char *id, const std::vector<BYTE> &payload) {
        std::vector<BYTE> out;
        append_fourcc(out, id);
        append_u32(out, static_cast<std::uint32_t>(payload.size()));
        out.insert(out.end(), payload.begin(), payload.end());
        if ((payload.size() & 1U) != 0U)
        {
            out.push_back(0);
        }
        return out;
    };

    std::vector<BYTE> strl{ chunk("strh", strh) };
    const auto strfChunk{ chunk("strf", strf) };
    strl.insert(strl.end(), strfChunk.begin(), strfChunk.end());

    std::vector<BYTE> avih(56U, 0);
    avih[0U] = 0xA0;
    avih[1U] = 0x86;
    avih[2U] = 0x01;
    avih[12U] = 0x10;
    avih[24U] = 1;
    avih[32U] = static_cast<BYTE>(width);
    avih[36U] = static_cast<BYTE>(height);

    std::vector<BYTE> hdrl{ chunk("avih", avih) };
    const auto strlList{ list_chunk("strl", strl) };
    hdrl.insert(hdrl.end(), strlList.begin(), strlList.end());

    std::vector<BYTE> movi{ chunk("00db", frame) };

    std::vector<BYTE> avi;
    append_fourcc(avi, "RIFF");
    const auto hdrlList{ list_chunk("hdrl", hdrl) };
    const auto moviList{ list_chunk("movi", movi) };
    append_u32(avi, static_cast<std::uint32_t>(4U + hdrlList.size() + moviList.size()));
    append_fourcc(avi, "AVI ");
    avi.insert(avi.end(), hdrlList.begin(), hdrlList.end());
    avi.insert(avi.end(), moviList.begin(), moviList.end());
    return avi;
}

void ts_packet(std::vector<BYTE> &out, const int pid, const bool start, std::uint8_t &cc, const BYTE *payload,
               const int payloadSize)
{
    BYTE pkt[188U];
    std::memset(pkt, 0xFF, sizeof(pkt));
    pkt[0U] = 0x47;
    pkt[1U] = static_cast<BYTE>(((start ? 0x40 : 0x00) | ((pid >> 8) & 0x1F)));
    pkt[2U] = static_cast<BYTE>(pid & 0xFF);
    pkt[3U] = static_cast<BYTE>(0x10 | (cc & 0x0F));
    cc = static_cast<std::uint8_t>((cc + 1U) & 0x0F);
    const int copy{ (payloadSize < 184) ? payloadSize : 184 };
    std::memcpy(pkt + 4, payload, static_cast<std::size_t>(copy));
    out.insert(out.end(), pkt, pkt + 188);
}

std::vector<BYTE> make_mpegts()
{
    std::vector<BYTE> out;
    std::uint8_t ccPat{ 0 };
    std::uint8_t ccPmt{ 0 };
    std::uint8_t ccVid{ 0 };

    std::vector<BYTE> pat{ 0x00, 0x00, 0xB0, 0x0D, 0x00, 0x01, 0xC1, 0x00, 0x00, 0x00, 0x01, 0xE1, 0x00 };
    append_crc(pat);
    pat.resize(184U, 0xFF);
    ts_packet(out, 0, true, ccPat, pat.data(), 184);

    std::vector<BYTE> pmt{ 0x00, 0x02, 0xB0, 0x12, 0x00, 0x01, 0xC1, 0x00, 0x00, 0xF0, 0x00, 0xF0, 0x00, 0x1B, 0xF0,
                           0x00, 0xF0, 0x00 };
    append_crc(pmt);
    pmt.resize(184U, 0xFF);
    ts_packet(out, 0x100, true, ccPmt, pmt.data(), 184);

    const BYTE sps[]{ 0x00, 0x00, 0x00, 0x01, 0x67, 0x42, 0xC0, 0x1E, 0xD9, 0x00, 0xF0, 0x11, 0x7E, 0xF0,
                      0x11, 0x00, 0x00, 0x03, 0x00, 0x01, 0x00, 0x00, 0x03, 0x00, 0x32, 0x0F, 0x18, 0x31, 0x96 };
    const BYTE pps[]{ 0x00, 0x00, 0x00, 0x01, 0x68, 0xCE, 0x3C, 0x80 };
    const BYTE idr[]{ 0x00, 0x00, 0x00, 0x01, 0x65, 0x88, 0x84, 0x00, 0x0A, 0xFF, 0xFE, 0xF6, 0xF0, 0xFE };

    std::vector<BYTE> pes;
    pes.insert(pes.end(), { 0x00, 0x00, 0x01, 0xE0, 0x00, 0x00, 0x80, 0x80, 0x05, 0x21, 0x00, 0x01, 0x00, 0x01 });
    pes.insert(pes.end(), sps, sps + sizeof(sps));
    pes.insert(pes.end(), pps, pps + sizeof(pps));
    pes.insert(pes.end(), idr, idr + sizeof(idr));
    pes.resize(184U, 0xFF);
    ts_packet(out, 0x1000, true, ccVid, pes.data(), 184);
    for (int i{ 0 }; i < 8; ++i)
    {
        ts_packet(out, 0, true, ccPat, pat.data(), 184);
        ts_packet(out, 0x100, true, ccPmt, pmt.data(), 184);
        ts_packet(out, 0x1000, true, ccVid, pes.data(), 184);
    }
    return out;
}

std::vector<BYTE> make_mpegts_start()
{
    std::vector<BYTE> out;
    std::uint8_t ccPat{ 0 };
    std::uint8_t ccPmt{ 0 };
    std::uint8_t ccVid{ 0 };

    std::vector<BYTE> pat{ 0x00, 0x00, 0xB0, 0x0D, 0x00, 0x01, 0xC1, 0x00, 0x00, 0x00, 0x01, 0xE1, 0x00 };
    append_crc(pat);
    pat.resize(184U, 0xFF);
    ts_packet(out, 0, true, ccPat, pat.data(), 184);

    std::vector<BYTE> pmt{ 0x00, 0x02, 0xB0, 0x12, 0x00, 0x01, 0xC1, 0x00, 0x00, 0xF0, 0x00, 0xF0, 0x00, 0x1B, 0xF0,
                           0x00, 0xF0, 0x00 };
    append_crc(pmt);
    pmt.resize(184U, 0xFF);
    ts_packet(out, 0x100, true, ccPmt, pmt.data(), 184);

    const BYTE sps[]{ 0x00, 0x00, 0x00, 0x01, 0x67, 0x42, 0xC0, 0x1E, 0xD9, 0x00, 0xF0, 0x11, 0x7E, 0xF0,
                      0x11, 0x00, 0x00, 0x03, 0x00, 0x01, 0x00, 0x00, 0x03, 0x00, 0x32, 0x0F, 0x18, 0x31, 0x96 };
    const BYTE pps[]{ 0x00, 0x00, 0x00, 0x01, 0x68, 0xCE, 0x3C, 0x80 };
    const BYTE idr[]{ 0x00, 0x00, 0x00, 0x01, 0x65, 0x88, 0x84, 0x00, 0x0A, 0xFF, 0xFE, 0xF6, 0xF0, 0xFE };

    std::vector<BYTE> pes;
    pes.insert(pes.end(), { 0x00, 0x00, 0x01, 0xE0, 0x00, 0x00, 0x80, 0x80, 0x05, 0x21, 0x00, 0x05, 0xBF, 0x21 });
    pes.insert(pes.end(), sps, sps + sizeof(sps));
    pes.insert(pes.end(), pps, pps + sizeof(pps));
    pes.insert(pes.end(), idr, idr + sizeof(idr));
    pes.resize(184U, 0xFF);
    ts_packet(out, 0x1000, true, ccVid, pes.data(), 184);
    for (int i{ 0 }; i < 8; ++i)
    {
        ts_packet(out, 0, true, ccPat, pat.data(), 184);
        ts_packet(out, 0x100, true, ccPmt, pmt.data(), 184);
        ts_packet(out, 0x1000, true, ccVid, pes.data(), 184);
    }
    return out;
}

HRESULT open_memory(CLAVFDemuxer &demuxer, MemoryIo &io, AVIOContext **pb, const wchar_t *name, const char *format)
{
    *pb = make_avio(&io);
    return demuxer.OpenInputStream(*pb, name, format, TRUE, FALSE, nullptr, nullptr);
}

const CBaseDemuxer::stream *select_any_subtitle(CLAVFDemuxer &demuxer)
{
    CSubtitleSelector selector;
    selector.audioLanguage = "*";
    selector.subtitleLanguage = "*";
    return demuxer.SelectSubtitleStream({ selector }, "");
}

HRESULT next_packet_retry(CLAVFDemuxer &demuxer, Packet **packet)
{
    HRESULT hr{ S_FALSE };
    for (int i{ 0 }; (i < 16) && (hr == S_FALSE); ++i)
    {
        *packet = nullptr;
        hr = demuxer.GetNextPacket(packet);
    }
    return hr;
}

void ts_payload(std::vector<BYTE> &out, const int pid, std::uint8_t &cc, const std::vector<BYTE> &payload)
{
    std::size_t offset{ 0U };
    bool start{ true };
    while (offset < payload.size())
    {
        const std::size_t remain{ payload.size() - offset };
        const int chunk{ static_cast<int>((remain < 184U) ? remain : 184U) };
        if (chunk == 184)
        {
            ts_packet(out, pid, start, cc, payload.data() + offset, chunk);
        }
        else
        {
            std::array<BYTE, 188U> pkt{};
            std::memset(pkt.data(), 0xFF, pkt.size());
            pkt[0U] = 0x47;
            pkt[1U] = static_cast<BYTE>(((start ? 0x40 : 0x00) | ((pid >> 8) & 0x1F)));
            pkt[2U] = static_cast<BYTE>(pid & 0xFF);
            pkt[3U] = static_cast<BYTE>(0x30 | (cc & 0x0F));
            cc = static_cast<std::uint8_t>((cc + 1U) & 0x0F);
            const int adaptLen{ 183 - chunk };
            pkt[4U] = static_cast<BYTE>(adaptLen);
            if (adaptLen > 0)
            {
                pkt[5U] = 0;
            }
            std::memcpy(pkt.data() + 5 + adaptLen, payload.data() + offset, static_cast<std::size_t>(chunk));
            out.insert(out.end(), pkt.begin(), pkt.end());
        }
        start = false;
        offset += static_cast<std::size_t>(chunk);
    }
}

void nal_escape(std::vector<BYTE> &nal)
{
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
}

std::vector<BYTE> make_h264_720_annexb()
{
    BitWriter sps;
    sps.write(66, 8);
    sps.write(0, 8);
    sps.write(31, 8);
    sps.write_ue(0);
    sps.write_ue(0);
    sps.write_ue(0);
    sps.write_ue(0);
    sps.write_ue(1);
    sps.write(0, 1);
    sps.write_ue(79);
    sps.write_ue(44);
    sps.write(1, 1);
    sps.write(1, 1);
    sps.write(0, 1);
    sps.write(0, 1);
    sps.rbsp_trailing();
    std::vector<BYTE> spsNal{ 0x67 };
    spsNal.insert(spsNal.end(), sps.bytes().begin(), sps.bytes().end());
    nal_escape(spsNal);

    std::vector<BYTE> annexb{ 0x00, 0x00, 0x00, 0x01 };
    annexb.insert(annexb.end(), spsNal.begin(), spsNal.end());
    const BYTE pps[]{ 0x00, 0x00, 0x00, 0x01, 0x68, 0xCE, 0x3C, 0x80 };
    const BYTE idr[]{ 0x00, 0x00, 0x00, 0x01, 0x65, 0x88, 0x84, 0x00, 0x0A, 0xFF, 0xFE, 0xF6, 0xF0, 0xFE };
    annexb.insert(annexb.end(), pps, pps + sizeof(pps));
    annexb.insert(annexb.end(), idr, idr + sizeof(idr));
    return annexb;
}

std::vector<BYTE> make_video_pes(const std::vector<BYTE> &annexb)
{
    std::vector<BYTE> pes{ 0x00, 0x00, 0x01, 0xE0, 0x00, 0x00, 0x80, 0x80, 0x05, 0x21, 0x00, 0x01, 0x00, 0x01 };
    pes.insert(pes.end(), annexb.begin(), annexb.end());
    return pes;
}

std::vector<BYTE> make_mvc_mpegts()
{
    std::vector<BYTE> out;
    std::uint8_t ccPat{ 0 };
    std::uint8_t ccPmt{ 0 };
    std::uint8_t ccBase{ 0 };
    std::uint8_t ccExt{ 0 };

    std::vector<BYTE> pat{ 0x00, 0x00, 0xB0, 0x0D, 0x00, 0x01, 0xC1, 0x00, 0x00, 0x00, 0x01, 0xE1, 0x00 };
    append_crc(pat);
    pat.resize(184U, 0xFF);

    std::vector<BYTE> pmt{ 0x00, 0x02, 0xB0, 0x17, 0x00, 0x01, 0xC1, 0x00, 0x00, 0xF0, 0x00, 0xF0, 0x00, 0x1B, 0xF0,
                           0x00, 0xF0, 0x00, 0x20, 0xF0, 0x01, 0xF0, 0x00 };
    append_crc(pmt);
    pmt.resize(184U, 0xFF);

    const std::vector<BYTE> annexb{ make_h264_720_annexb() };
    const std::vector<BYTE> basePes{ make_video_pes(annexb) };
    const std::vector<BYTE> extPes{ make_video_pes(annexb) };

    ts_packet(out, 0, true, ccPat, pat.data(), 184);
    ts_packet(out, 0x100, true, ccPmt, pmt.data(), 184);
    for (int i{ 0 }; i < 12; ++i)
    {
        ts_packet(out, 0, true, ccPat, pat.data(), 184);
        ts_packet(out, 0x100, true, ccPmt, pmt.data(), 184);
        ts_payload(out, 0x1001, ccExt, extPes);
        ts_payload(out, 0x1000, ccBase, basePes);
    }
    return out;
}

std::vector<BYTE> make_mp2_frame()
{
    std::vector<BYTE> frame(384U, 0);
    frame[0U] = 0xFF;
    frame[1U] = 0xFD;
    frame[2U] = 0x84;
    frame[3U] = 0x00;
    return frame;
}

std::vector<BYTE> make_audio_pes(const BYTE streamId, const int frames)
{
    std::vector<BYTE> pes{ 0x00, 0x00, 0x01, streamId, 0x00, 0x00, 0x80, 0x00, 0x00 };
    const std::vector<BYTE> frame{ make_mp2_frame() };
    for (int i{ 0 }; i < frames; ++i)
    {
        pes.insert(pes.end(), frame.begin(), frame.end());
    }
    const int pesLen{ static_cast<int>(pes.size() - 6U) };
    pes[4U] = static_cast<BYTE>((pesLen >> 8) & 0xFF);
    pes[5U] = static_cast<BYTE>(pesLen & 0xFF);
    return pes;
}

std::vector<BYTE> make_dual_audio_ts()
{
    std::vector<BYTE> out;
    std::uint8_t ccPat{ 0 };
    std::uint8_t ccPmt{ 0 };
    std::uint8_t ccEng{ 0 };
    std::uint8_t ccFra{ 0 };

    std::vector<BYTE> pat{ 0x00, 0x00, 0xB0, 0x0D, 0x00, 0x01, 0xC1, 0x00, 0x00, 0x00, 0x01, 0xE1, 0x00 };
    append_crc(pat);
    pat.resize(184U, 0xFF);
    ts_packet(out, 0, true, ccPat, pat.data(), 184);

    std::vector<BYTE> pmt{ 0x00, 0x02, 0xB0, 0x23, 0x00, 0x01, 0xC1, 0x00, 0x00, 0xE1, 0x01, 0xF0, 0x00, 0x04, 0xE1,
                           0x01, 0xF0, 0x06, 0x0A, 0x04, 'e',  'n',  'g',  0x00, 0x04, 0xE1, 0x02, 0xF0, 0x06, 0x0A,
                           0x04, 'f',  'r',  'a',  0x00 };
    append_crc(pmt);
    pmt.resize(184U, 0xFF);
    ts_packet(out, 0x100, true, ccPmt, pmt.data(), 184);

    const std::vector<BYTE> eng{ make_audio_pes(0xC0, 4) };
    const std::vector<BYTE> fra{ make_audio_pes(0xC1, 4) };
    ts_payload(out, 0x101, ccEng, eng);
    ts_payload(out, 0x102, ccFra, fra);
    for (int i{ 0 }; i < 8; ++i)
    {
        ts_packet(out, 0, true, ccPat, pat.data(), 184);
        ts_packet(out, 0x100, true, ccPmt, pmt.data(), 184);
        ts_payload(out, 0x101, ccEng, eng);
        ts_payload(out, 0x102, ccFra, fra);
    }
    return out;
}
}

LAV_TEST(demux, memory_containers)
{
    StubDemuxSettings settings;
    CCritSec lock;

    {
        MemoryIo io{ make_wav(false) };
        CLAVFDemuxer demuxer(&lock, &settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.wav", "wav"), S_OK);
        CHECK(demuxer.GetNumStreams() >= 1U);
        const CBaseDemuxer::stream *audio{ demuxer.SelectAudioStream({}) };
        CHECK(audio != nullptr);
        if (audio)
        {
            CHECK_EQ(demuxer.SetActiveStream(CBaseDemuxer::audio, static_cast<int>(audio->pid)), S_OK);
        }
        CHECK_EQ(demuxer.Start(), S_OK);
        Packet *packet{ nullptr };
        const HRESULT hr{ demuxer.GetNextPacket(&packet) };
        CHECK_EQ(hr, S_OK);
        CHECK(packet != nullptr);
        if (packet)
        {
            CHECK(packet->GetDataSize() > 0);
            delete packet;
        }
        free_avio(&pb);
    }

    {
        MemoryIo io{ make_avi() };
        CLAVFDemuxer demuxer(&lock, &settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.avi", "avi"), S_OK);
        CHECK(demuxer.GetNumStreams() >= 1U);
        const CBaseDemuxer::stream *video{ demuxer.SelectVideoStream() };
        CHECK(video != nullptr);
        if (video)
        {
            CHECK_EQ(demuxer.SetActiveStream(CBaseDemuxer::video, static_cast<int>(video->pid)), S_OK);
        }
        CHECK_EQ(demuxer.Start(), S_OK);
        Packet *packet{ nullptr };
        CHECK_EQ(demuxer.GetNextPacket(&packet), S_OK);
        CHECK(packet != nullptr);
        delete packet;
        free_avio(&pb);
    }

    {
        MemoryIo io{ make_mpegts() };
        CLAVFDemuxer demuxer(&lock, &settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.ts", "mpegts"), S_OK);
        CHECK(demuxer.GetNumStreams() >= 1U);
        const CBaseDemuxer::stream *video{ demuxer.SelectVideoStream() };
        CHECK(video != nullptr);
        if (video)
        {
            CHECK_EQ(demuxer.SetActiveStream(CBaseDemuxer::video, static_cast<int>(video->pid)), S_OK);
        }
        CHECK_EQ(demuxer.Start(), S_OK);
        Packet *packet{ nullptr };
        demuxer.GetNextPacket(&packet);
        if (packet)
        {
            CHECK(!packet->bDiscontinuity);
        }
        delete packet;
        free_avio(&pb);
    }

    {
        std::vector<BYTE> corrupt{ make_mpegts() };
        CHECK(corrupt.size() >= 188U);
        for (std::size_t offset{ 0U }; (offset + 188U) <= corrupt.size(); offset += 188U)
        {
            const int pid{ ((corrupt[offset + 1U] & 0x1F) << 8) | corrupt[offset + 2U] };
            if (pid == 0x1000)
            {
                corrupt[offset + 1U] = static_cast<BYTE>(corrupt[offset + 1U] | 0x80);
            }
        }
        MemoryIo io{ corrupt };
        CLAVFDemuxer demuxer(&lock, &settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.ts", "mpegts"), S_OK);
        const CBaseDemuxer::stream *video{ demuxer.SelectVideoStream() };
        CHECK(video != nullptr);
        if (video)
        {
            CHECK_EQ(demuxer.SetActiveStream(CBaseDemuxer::video, static_cast<int>(video->pid)), S_OK);
        }
        CHECK_EQ(demuxer.Start(), S_OK);
        Packet *packet{ nullptr };
        CHECK_EQ(next_packet_retry(demuxer, &packet), S_OK);
        CHECK(packet != nullptr);
        if (packet)
        {
            CHECK(packet->bDiscontinuity);
            delete packet;
        }
        free_avio(&pb);
    }

    {
        MemoryIo io{ make_mpegts_start() };
        CLAVFDemuxer demuxer(&lock, &settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.ts", "mpegts"), S_OK);
        CHECK(demuxer.GetNumStreams() >= 1U);
        const CBaseDemuxer::stream *video{ demuxer.SelectVideoStream() };
        CHECK(video != nullptr);
        if (video)
        {
            CHECK_EQ(demuxer.SetActiveStream(CBaseDemuxer::video, static_cast<int>(video->pid)), S_OK);
        }
        const REFERENCE_TIME start{ demuxer.GetStartTime() };
        CHECK(start > 9000000);
        CHECK(start < 11000000);
        CHECK_EQ(demuxer.Start(), S_OK);
        Packet *packet{ nullptr };
        CHECK_EQ(next_packet_retry(demuxer, &packet), S_OK);
        CHECK(packet != nullptr);
        if (packet)
        {
            CHECK(packet->rtStart != Packet::INVALID_TIME);
            CHECK(packet->rtStart > -100000);
            CHECK(packet->rtStart < 100000);
            delete packet;
        }
        free_avio(&pb);
    }

    {
        MemoryIo io{ std::vector<BYTE>{ 0, 1, 2, 3 } };
        CLAVFDemuxer demuxer(&lock, &settings);
        AVIOContext *pb{ nullptr };
        CHECK(FAILED(open_memory(demuxer, io, &pb, L"memory.bin", nullptr)));
        free_avio(&pb);
    }

    {
        CLAVFDemuxer demuxer(&lock, &settings);
        CMediaType mt;
        mt.majortype = MEDIATYPE_Video;
        mt.subtype = MEDIASUBTYPE_AVC1;
        mt.formattype = FORMAT_MPEG2Video;
        MPEG2VIDEOINFO mp2{};
        mp2.hdr.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        mp2.hdr.bmiHeader.biWidth = 1280;
        mp2.hdr.bmiHeader.biHeight = 720;
        mt.SetFormat(reinterpret_cast<BYTE *>(&mp2), sizeof(mp2));
        settings.mediaTypes[0] = mt;

        Packet packet;
        packet.StreamId = 0;
        const std::vector<BYTE> extra{ 1, 0x64, 0x00, 0x28, 0xFF, 0xE1, 0x00, 0x04, 0x67, 0x42, 0x00, 0x1E, 0x01, 0x00,
                                       0x04, 0x68, 0xCE, 0x3C, 0x80 };
        std::vector<BYTE> paddedExtra{ padded(extra) };
        CHECK_EQ(LavUnitDemuxerAccess::CreatePacketMediaType(demuxer, &packet, AV_CODEC_ID_H264, paddedExtra.data(),
                                                             static_cast<int>(extra.size())),
                 S_OK);
        CHECK(packet.pmt != nullptr);
        if (packet.pmt)
        {
            MPEG2VIDEOINFO *out{ reinterpret_cast<MPEG2VIDEOINFO *>(packet.pmt->pbFormat) };
            CHECK(out->cbSequenceHeader > 0U);
            CHECK_EQ(reinterpret_cast<BYTE *>(&out->dwSequenceHeader[0U])[2U], 0x67);
            DeleteMediaType(packet.pmt);
            packet.pmt = nullptr;
        }

        CMediaType mpeg;
        mpeg.majortype = MEDIATYPE_Video;
        mpeg.subtype = MEDIASUBTYPE_MPEG2_VIDEO;
        mpeg.formattype = FORMAT_MPEG2Video;
        MPEG2VIDEOINFO mpegInfo{};
        mpegInfo.hdr.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        mpegInfo.hdr.bmiHeader.biWidth = 720;
        mpegInfo.hdr.bmiHeader.biHeight = 480;
        mpeg.SetFormat(reinterpret_cast<BYTE *>(&mpegInfo), sizeof(mpegInfo));
        settings.mediaTypes[1] = mpeg;
        Packet mpegPacket;
        mpegPacket.StreamId = 1;
        const std::vector<BYTE> seq{ 0x00, 0x00, 0x01, 0xB3, 0x04, 0x00, 0x40, 0x13, 0x00, 0xFA, 0x20, 0x80 };
        std::vector<BYTE> seqPad{ padded(seq) };
        CHECK_EQ(LavUnitDemuxerAccess::CreatePacketMediaType(demuxer, &mpegPacket, AV_CODEC_ID_MPEG2VIDEO, seqPad.data(),
                                                             static_cast<int>(seq.size())),
                 S_OK);
        CHECK(mpegPacket.pmt != nullptr);

        CMediaType vc1;
        vc1.majortype = MEDIATYPE_Video;
        vc1.subtype = MEDIASUBTYPE_WVC1;
        vc1.formattype = FORMAT_VideoInfo2;
        VIDEOINFOHEADER2 vih2{};
        vih2.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        vih2.bmiHeader.biWidth = 1280;
        vih2.bmiHeader.biHeight = 720;
        vc1.SetFormat(reinterpret_cast<BYTE *>(&vih2), sizeof(vih2));
        settings.mediaTypes[2] = vc1;
        Packet vc1Packet;
        vc1Packet.StreamId = 2;
        const std::vector<BYTE> vc1Extra{ 0x00, 0x00, 0x01, 0x0F, 0x00, 0x00, 0x01, 0x0E };
        std::vector<BYTE> vc1Pad{ padded(vc1Extra) };
        CHECK_EQ(LavUnitDemuxerAccess::CreatePacketMediaType(demuxer, &vc1Packet, AV_CODEC_ID_VC1, vc1Pad.data(),
                                                             static_cast<int>(vc1Extra.size())),
                 S_OK);
        CHECK(vc1Packet.pmt != nullptr);
        if (vc1Packet.pmt)
        {
            CHECK(vc1Packet.pmt->cbFormat > sizeof(VIDEOINFOHEADER2));
        }
    }
}

LAV_TEST(demux, seek_metadata_and_types)
{
    StubDemuxSettings settings;
    CCritSec lock;

    {
        MemoryIo io{ make_wav(true) };
        CLAVFDemuxer demuxer(&lock, &settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.wav", "wav"), S_OK);
        CHECK(demuxer.GetDuration() > 0);
        const CBaseDemuxer::stream *audio{ demuxer.SelectAudioStream({}) };
        CHECK(audio != nullptr);
        if (audio)
        {
            CHECK_EQ(demuxer.SetActiveStream(CBaseDemuxer::audio, static_cast<int>(audio->pid)), S_OK);
        }
        CHECK_EQ(demuxer.Start(), S_OK);
        Packet *packet{ nullptr };
        CHECK_EQ(demuxer.GetNextPacket(&packet), S_OK);
        CHECK(packet != nullptr);
        if (packet)
        {
            CHECK(packet->GetDataSize() > 0);
            CHECK(packet->rtStart != Packet::INVALID_TIME);
            CHECK(packet->bSyncPoint);
            delete packet;
        }
        CHECK_EQ(demuxer.Seek(0), S_OK);
        packet = nullptr;
        CHECK_EQ(demuxer.GetNextPacket(&packet), S_OK);
        delete packet;

        BSTR title{ nullptr };
        CHECK_EQ(demuxer.get_Title(&title), S_OK);
        CHECK(title != nullptr);
        if (title)
        {
            CHECK(std::wstring(title).find(L"Unit") != std::wstring::npos);
            SysFreeString(title);
        }
        long markers{ 0 };
        CHECK_EQ(demuxer.get_MarkerCount(&markers), S_OK);
        CHECK(markers >= 1);
        long caps{ 0 };
        CHECK_EQ(demuxer.get_ExSeekCapabilities(&caps), S_OK);
        CHECK((caps & AM_EXSEEK_MARKERSEEK) != 0);
        free_avio(&pb);
    }

    {
        MemoryIo io{ make_avi() };
        CLAVFDemuxer demuxer(&lock, &settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.avi", "avi"), S_OK);
        CHECK_EQ(demuxer.Start(), S_OK);
        Packet *packet{ nullptr };
        const HRESULT hr{ demuxer.GetNextPacket(&packet) };
        CHECK_EQ(hr, S_FALSE);
        CHECK(packet == nullptr);
        free_avio(&pb);
    }

    {
        CLAVFDemuxer demuxer(&lock, &settings);
        CMediaType ass;
        ass.majortype = MEDIATYPE_Subtitle;
        ass.subtype = MEDIASUBTYPE_ASS;
        ass.formattype = FORMAT_SubtitleInfo;
        SUBTITLEINFO sif{};
        sif.dwOffset = sizeof(SUBTITLEINFO);
        ass.SetFormat(reinterpret_cast<BYTE *>(&sif), sizeof(sif));
        settings.mediaTypes[0] = ass;
        Packet assPacket;
        assPacket.StreamId = 0;
        const std::vector<BYTE> assExtra{ '[', 'S', 'c', 'r', 'i', 'p', 't', ']' };
        std::vector<BYTE> assPad{ padded(assExtra) };
        CHECK_EQ(LavUnitDemuxerAccess::CreatePacketMediaType(demuxer, &assPacket, AV_CODEC_ID_ASS, assPad.data(),
                                                             static_cast<int>(assExtra.size())),
                 S_OK);
        CHECK(assPacket.pmt != nullptr);
        if (assPacket.pmt)
        {
            CHECK(assPacket.pmt->cbFormat > sizeof(SUBTITLEINFO));
            DeleteMediaType(assPacket.pmt);
            assPacket.pmt = nullptr;
        }

        CMediaType vorbis;
        vorbis.majortype = MEDIATYPE_Audio;
        vorbis.subtype = MEDIASUBTYPE_Vorbis2;
        vorbis.formattype = FORMAT_VorbisFormat2;
        VORBISFORMAT2 vf2{};
        vf2.Channels = 2;
        vf2.SamplesPerSec = 44100;
        vorbis.SetFormat(reinterpret_cast<BYTE *>(&vf2), sizeof(vf2));
        settings.mediaTypes[1] = vorbis;
        Packet vorbisPacket;
        vorbisPacket.StreamId = 1;
        const std::vector<BYTE> ident(30U, 0x11);
        const std::vector<BYTE> comment(10U, 0x22);
        const std::vector<BYTE> setup(12U, 0x33);
        std::vector<BYTE> laced;
        laced.push_back(2);
        laced.push_back(static_cast<BYTE>(ident.size()));
        laced.push_back(static_cast<BYTE>(comment.size()));
        laced.insert(laced.end(), ident.begin(), ident.end());
        laced.insert(laced.end(), comment.begin(), comment.end());
        laced.insert(laced.end(), setup.begin(), setup.end());
        std::vector<BYTE> lacedPad{ padded(laced) };
        CHECK_EQ(LavUnitDemuxerAccess::CreatePacketMediaType(demuxer, &vorbisPacket, AV_CODEC_ID_VORBIS, lacedPad.data(),
                                                             static_cast<int>(laced.size())),
                 S_OK);
        CHECK(vorbisPacket.pmt != nullptr);
        if (vorbisPacket.pmt)
        {
            VORBISFORMAT2 *out{ reinterpret_cast<VORBISFORMAT2 *>(vorbisPacket.pmt->pbFormat) };
            CHECK_EQ(out->HeaderSize[0U], 30U);
            CHECK_EQ(out->HeaderSize[1U], 10U);
            CHECK_EQ(out->HeaderSize[2U], 12U);
            DeleteMediaType(vorbisPacket.pmt);
            vorbisPacket.pmt = nullptr;
        }

        CMediaType pcm;
        pcm.majortype = MEDIATYPE_Audio;
        pcm.subtype = MEDIASUBTYPE_PCM;
        pcm.formattype = FORMAT_WaveFormatEx;
        WAVEFORMATEX wfex{};
        wfex.wFormatTag = WAVE_FORMAT_PCM;
        wfex.nChannels = 2;
        wfex.nSamplesPerSec = 48000;
        wfex.wBitsPerSample = 16;
        wfex.nBlockAlign = 4;
        wfex.nAvgBytesPerSec = 192000;
        pcm.SetFormat(reinterpret_cast<BYTE *>(&wfex), sizeof(wfex));
        settings.mediaTypes[2] = pcm;
        Packet pcmPacket;
        pcmPacket.StreamId = 2;
        BYTE param[12U]{};
        const std::uint32_t flags{ AV_SIDE_DATA_PARAM_CHANGE_CHANNEL_COUNT | AV_SIDE_DATA_PARAM_CHANGE_SAMPLE_RATE };
        param[0U] = static_cast<BYTE>(flags);
        param[4U] = 1;
        param[8U] = 0x44;
        param[9U] = 0xAC;
        CHECK_EQ(LavUnitDemuxerAccess::CreatePacketMediaType(demuxer, &pcmPacket, AV_CODEC_ID_PCM_S16LE, nullptr, 0, param,
                                                             12),
                 S_OK);
        CHECK(pcmPacket.pmt != nullptr);
        if (pcmPacket.pmt)
        {
            WAVEFORMATEX *out{ reinterpret_cast<WAVEFORMATEX *>(pcmPacket.pmt->pbFormat) };
            CHECK_EQ(out->nChannels, 1);
            CHECK_EQ(out->nSamplesPerSec, 44100U);
            DeleteMediaType(pcmPacket.pmt);
            pcmPacket.pmt = nullptr;
        }

        CMediaType vihMt;
        vihMt.majortype = MEDIATYPE_Video;
        vihMt.subtype = MEDIASUBTYPE_MP4V;
        vihMt.formattype = FORMAT_VideoInfo;
        VIDEOINFOHEADER vih{};
        vih.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        vih.bmiHeader.biWidth = 64;
        vih.bmiHeader.biHeight = 48;
        vihMt.SetFormat(reinterpret_cast<BYTE *>(&vih), sizeof(vih));
        settings.mediaTypes[3] = vihMt;
        Packet vihPacket;
        vihPacket.StreamId = 3;
        const std::vector<BYTE> mp4Extra{ 0x00, 0x00, 0x01, 0xB0, 0x01 };
        std::vector<BYTE> mp4Pad{ padded(mp4Extra) };
        CHECK_EQ(LavUnitDemuxerAccess::CreatePacketMediaType(demuxer, &vihPacket, AV_CODEC_ID_MPEG4, mp4Pad.data(),
                                                             static_cast<int>(mp4Extra.size())),
                 S_OK);
        CHECK(vihPacket.pmt != nullptr);
        if (vihPacket.pmt)
        {
            VIDEOINFOHEADER *out{ reinterpret_cast<VIDEOINFOHEADER *>(vihPacket.pmt->pbFormat) };
            CHECK_EQ(out->bmiHeader.biSize, static_cast<DWORD>(sizeof(BITMAPINFOHEADER) + mp4Extra.size()));
            CHECK_EQ(*(reinterpret_cast<BYTE *>(out) + sizeof(VIDEOINFOHEADER) + 3U), 0xB0);
            DeleteMediaType(vihPacket.pmt);
            vihPacket.pmt = nullptr;
        }

        BYTE dim[12U]{};
        const std::uint32_t dimFlags{ AV_SIDE_DATA_PARAM_CHANGE_DIMENSIONS };
        dim[0U] = static_cast<BYTE>(dimFlags);
        dim[4U] = 0x40;
        dim[5U] = 0x01;
        dim[8U] = 0xF0;
        settings.mediaTypes[3] = vihMt;
        Packet dimPacket;
        dimPacket.StreamId = 3;
        CHECK_EQ(LavUnitDemuxerAccess::CreatePacketMediaType(demuxer, &dimPacket, AV_CODEC_ID_MPEG4, nullptr, 0, dim, 12),
                 S_OK);
        CHECK(dimPacket.pmt != nullptr);
        if (dimPacket.pmt)
        {
            VIDEOINFOHEADER *out{ reinterpret_cast<VIDEOINFOHEADER *>(dimPacket.pmt->pbFormat) };
            CHECK_EQ(out->bmiHeader.biWidth, 320);
            CHECK_EQ(out->bmiHeader.biHeight, 240);
            DeleteMediaType(dimPacket.pmt);
            dimPacket.pmt = nullptr;
        }

        CMediaType aac;
        aac.majortype = MEDIATYPE_Audio;
        aac.subtype = MEDIASUBTYPE_AAC;
        aac.formattype = FORMAT_WaveFormatEx;
        WAVEFORMATEX aacWfx{};
        aacWfx.wFormatTag = WAVE_FORMAT_RAW_AAC1;
        aacWfx.nChannels = 2;
        aacWfx.nSamplesPerSec = 48000;
        aac.SetFormat(reinterpret_cast<BYTE *>(&aacWfx), sizeof(aacWfx));
        settings.mediaTypes[4] = aac;
        Packet aacPacket;
        aacPacket.StreamId = 4;
        const std::vector<BYTE> asc{ 0x11, 0x90 };
        std::vector<BYTE> ascPad{ padded(asc) };
        CHECK_EQ(LavUnitDemuxerAccess::CreatePacketMediaType(demuxer, &aacPacket, AV_CODEC_ID_AAC, ascPad.data(),
                                                             static_cast<int>(asc.size())),
                 S_OK);
        CHECK(aacPacket.pmt != nullptr);
        if (aacPacket.pmt)
        {
            WAVEFORMATEX *out{ reinterpret_cast<WAVEFORMATEX *>(aacPacket.pmt->pbFormat) };
            CHECK_EQ(out->cbSize, 2);
            CHECK_EQ(*(reinterpret_cast<BYTE *>(out) + sizeof(WAVEFORMATEX)), 0x11);
            DeleteMediaType(aacPacket.pmt);
            aacPacket.pmt = nullptr;
        }
    }

    {
        MemoryIo io{ make_wav(true) };
        CLAVFDemuxer demuxer(&lock, &settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.wav", "wav"), S_OK);
        VARIANT title;
        VariantInit(&title);
        CHECK_EQ(demuxer.Read(L"TITLE", &title, nullptr), S_OK);
        CHECK_EQ(title.vt, VT_BSTR);
        CHECK(title.bstrVal != nullptr);
        if (title.bstrVal)
        {
            CHECK(std::wstring(title.bstrVal).find(L"Unit") != std::wstring::npos);
        }
        VariantClear(&title);
        double markerTime{ -1.0 };
        CHECK_EQ(demuxer.GetMarkerTime(1, &markerTime), S_OK);
        CHECK(markerTime >= 0.0);
        BSTR markerName{ nullptr };
        CHECK_EQ(demuxer.GetMarkerName(1, &markerName), S_OK);
        CHECK(markerName != nullptr);
        if (markerName)
        {
            CHECK(std::wstring(markerName).find(L"Start") != std::wstring::npos);
            SysFreeString(markerName);
        }
        free_avio(&pb);
    }

    {
        MemoryIo io{ make_avi() };
        CLAVFDemuxer demuxer(&lock, &settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.avi", "avi"), S_OK);
        const CBaseDemuxer::stream *video{ demuxer.SelectVideoStream() };
        CHECK(video != nullptr);
        if (video)
        {
            CHECK_EQ(demuxer.SetActiveStream(CBaseDemuxer::video, static_cast<int>(video->pid)), S_OK);
        }
        UINT keys{ 0U };
        CHECK_EQ(demuxer.GetKeyFrameCount(keys), S_FALSE);
        CHECK(keys >= 1U);
        std::vector<REFERENCE_TIME> keyTimes(keys, 0);
        UINT gotKeys{ keys };
        CHECK_EQ(demuxer.GetKeyFrames(&TIME_FORMAT_MEDIA_TIME, keyTimes.data(), gotKeys), S_OK);
        CHECK(gotKeys >= 1U);
        CHECK(keyTimes[0U] >= 0);
        free_avio(&pb);
    }

    {
        MemoryIo io{ make_dual_audio_ts() };
        CLAVFDemuxer demuxer(&lock, &settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.ts", "mpegts"), S_OK);
        CHECK(demuxer.GetNumStreams() >= 2U);
        const CBaseDemuxer::stream *french{ demuxer.SelectAudioStream({ "fra" }) };
        CHECK(french != nullptr);
        if (french)
        {
            CHECK(french->language == "fre");
        }
        const CBaseDemuxer::stream *english{ demuxer.SelectAudioStream({ "eng" }) };
        CHECK(english != nullptr);
        if (english)
        {
            CHECK(english->language == "eng");
        }
        if ((french != nullptr) && (english != nullptr))
        {
            CHECK(french->pid != english->pid);
        }
        const CBaseDemuxer::stream *fallback{ demuxer.SelectAudioStream({ "ger", "fra" }) };
        CHECK(fallback != nullptr);
        if ((fallback != nullptr) && (french != nullptr))
        {
            CHECK_EQ(fallback->pid, french->pid);
        }
        const CBaseDemuxer::stream *isoFrench{ demuxer.SelectAudioStream({ "fr" }) };
        CHECK(isoFrench != nullptr);
        if ((isoFrench != nullptr) && (french != nullptr))
        {
            CHECK_EQ(isoFrench->pid, french->pid);
        }
        CHECK(demuxer.GetTrackCount() >= 2U);
        bool sawEng{ false };
        bool sawFre{ false };
        for (UINT track{ 0U }; track < demuxer.GetTrackCount(); ++track)
        {
            TrackElement info{};
            CHECK(demuxer.GetTrackInfo(track, &info));
            CHECK_EQ(info.Type, TypeAudio);
            if (std::strcmp(info.Language.data(), "eng") == 0)
            {
                sawEng = true;
            }
            if (std::strcmp(info.Language.data(), "fre") == 0)
            {
                sawFre = true;
            }
        }
        CHECK(sawEng);
        CHECK(sawFre);
        free_avio(&pb);
    }
}

namespace
{
std::vector<BYTE> make_srt()
{
    const char text[]{ "1\n00:00:00,000 --> 00:00:01,000\nHello\n" };
    return std::vector<BYTE>(text, text + (sizeof(text) - 1U));
}

std::vector<BYTE> make_quality_audio_ts()
{
    std::vector<BYTE> out;
    std::uint8_t ccPat{ 0 };
    std::uint8_t ccPmt{ 0 };
    std::uint8_t ccStereo{ 0 };
    std::uint8_t ccMono{ 0 };

    std::vector<BYTE> pat{ 0x00, 0x00, 0xB0, 0x0D, 0x00, 0x01, 0xC1, 0x00, 0x00, 0x00, 0x01, 0xE1, 0x00 };
    append_crc(pat);
    pat.resize(184U, 0xFF);
    ts_packet(out, 0, true, ccPat, pat.data(), 184);

    std::vector<BYTE> pmt{ 0x00, 0x02, 0xB0, 0x17, 0x00, 0x01, 0xC1, 0x00, 0x00, 0xE1, 0x01, 0xF0, 0x00, 0x04, 0xE1,
                           0x01, 0xF0, 0x00, 0x04, 0xE1, 0x02, 0xF0, 0x00 };
    append_crc(pmt);
    pmt.resize(184U, 0xFF);
    ts_packet(out, 0x100, true, ccPmt, pmt.data(), 184);

    std::vector<BYTE> stereoFrame{ make_mp2_frame() };
    std::vector<BYTE> monoFrame{ make_mp2_frame() };
    monoFrame[3U] = 0xC0;
    auto pes_from = [](const BYTE streamId, const std::vector<BYTE> &frame) {
        std::vector<BYTE> pes{ 0x00, 0x00, 0x01, streamId, 0x00, 0x00, 0x80, 0x00, 0x00 };
        for (int i{ 0 }; i < 4; ++i)
        {
            pes.insert(pes.end(), frame.begin(), frame.end());
        }
        const int pesLen{ static_cast<int>(pes.size() - 6U) };
        pes[4U] = static_cast<BYTE>((pesLen >> 8) & 0xFF);
        pes[5U] = static_cast<BYTE>(pesLen & 0xFF);
        return pes;
    };
    const std::vector<BYTE> stereo{ pes_from(0xC0, stereoFrame) };
    const std::vector<BYTE> mono{ pes_from(0xC1, monoFrame) };
    ts_payload(out, 0x101, ccStereo, stereo);
    ts_payload(out, 0x102, ccMono, mono);
    for (int i{ 0 }; i < 8; ++i)
    {
        ts_packet(out, 0, true, ccPat, pat.data(), 184);
        ts_packet(out, 0x100, true, ccPmt, pmt.data(), 184);
        ts_payload(out, 0x101, ccStereo, stereo);
        ts_payload(out, 0x102, ccMono, mono);
    }
    return out;
}

std::vector<BYTE> make_impaired_audio_ts()
{
    std::vector<BYTE> out;
    std::uint8_t ccPat{ 0 };
    std::uint8_t ccPmt{ 0 };
    std::uint8_t ccMain{ 0 };
    std::uint8_t ccImpaired{ 0 };

    std::vector<BYTE> pat{ 0x00, 0x00, 0xB0, 0x0D, 0x00, 0x01, 0xC1, 0x00, 0x00, 0x00, 0x01, 0xE1, 0x00 };
    append_crc(pat);
    pat.resize(184U, 0xFF);
    ts_packet(out, 0, true, ccPat, pat.data(), 184);

    std::vector<BYTE> pmt{ 0x00, 0x02, 0xB0, 0x23, 0x00, 0x01, 0xC1, 0x00, 0x00, 0xE1, 0x01, 0xF0, 0x00, 0x04, 0xE1,
                           0x01, 0xF0, 0x06, 0x0A, 0x04, 'e',  'n',  'g',  0x00, 0x04, 0xE1, 0x02, 0xF0, 0x06, 0x0A,
                           0x04, 'e',  'n',  'g',  0x03 };
    append_crc(pmt);
    pmt.resize(184U, 0xFF);
    ts_packet(out, 0x100, true, ccPmt, pmt.data(), 184);

    const std::vector<BYTE> mainPes{ make_audio_pes(0xC0, 4) };
    const std::vector<BYTE> impairedPes{ make_audio_pes(0xC1, 4) };
    ts_payload(out, 0x101, ccMain, mainPes);
    ts_payload(out, 0x102, ccImpaired, impairedPes);
    for (int i{ 0 }; i < 8; ++i)
    {
        ts_packet(out, 0, true, ccPat, pat.data(), 184);
        ts_packet(out, 0x100, true, ccPmt, pmt.data(), 184);
        ts_payload(out, 0x101, ccMain, mainPes);
        ts_payload(out, 0x102, ccImpaired, impairedPes);
    }
    return out;
}
}

LAV_TEST(demux, selection_and_track_info)
{
    StubDemuxSettings settings;
    CCritSec lock;

    {
        MemoryIo io{ make_avi() };
        CLAVFDemuxer demuxer(&lock, &settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.avi", "avi"), S_OK);
        CHECK(demuxer.GetContainerFormat() != nullptr);
        CHECK(std::strstr(demuxer.GetContainerFormat(), "avi") != nullptr);
        CHECK(demuxer.GetTrackCount() >= 1U);
        TrackExtendedInfoVideo videoInfo{};
        CHECK(demuxer.GetTrackExtendedInfo(0U, &videoInfo));
        CHECK_EQ(videoInfo.PixelWidth, 16U);
        CHECK_EQ(videoInfo.PixelHeight, 16U);
        BSTR name{ demuxer.GetTrackName(0U) };
        SysFreeString(name);
        free_avio(&pb);
    }

    {
        MemoryIo io{ make_wav(false) };
        CLAVFDemuxer demuxer(&lock, &settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.wav", "wav"), S_OK);
        CHECK(demuxer.GetContainerFormat() != nullptr);
        CHECK(std::strstr(demuxer.GetContainerFormat(), "wav") != nullptr);
        TrackExtendedInfoAudio audioInfo{};
        CHECK(demuxer.GetTrackExtendedInfo(0U, &audioInfo));
        CHECK_EQ(audioInfo.Channels, 2U);
        CHECK_EQ(static_cast<int>(audioInfo.SamplingFreq), 48000);
        CHECK_EQ(audioInfo.BitDepth, 16U);
        free_avio(&pb);
    }

    {
        MemoryIo io{ make_srt() };
        CLAVFDemuxer demuxer(&lock, &settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.srt", "srt"), S_OK);
        CHECK(demuxer.GetNumStreams() >= 1U);
        CSubtitleSelector selector;
        selector.audioLanguage = "*";
        selector.subtitleLanguage = "*";
        const CBaseDemuxer::stream *sub{ demuxer.SelectSubtitleStream({ selector }, "") };
        CHECK(sub != nullptr);
        if (sub)
        {
            CHECK(sub->pid != NO_SUBTITLE_PID);
        }
        free_avio(&pb);
    }

    {
        MemoryIo io{ make_quality_audio_ts() };
        CLAVFDemuxer demuxer(&lock, &settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.ts", "mpegts"), S_OK);
        CHECK(demuxer.GetNumStreams() >= 2U);
        const CBaseDemuxer::stream *best{ demuxer.SelectAudioStream({}) };
        CHECK(best != nullptr);
        if (best)
        {
            CHECK_EQ(best->pid, 0U);
            TrackExtendedInfoAudio quality{};
            CHECK(demuxer.GetTrackExtendedInfo(best->pid, &quality));
            CHECK_EQ(quality.Channels, 2U);
        }
        free_avio(&pb);
    }

    {
        MemoryIo io{ make_avi() };
        CLAVFDemuxer demuxer(&lock, &settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.avi", "avi"), S_OK);
        CHECK(demuxer.GetStartTime() >= 0);
        CHECK_EQ(demuxer.GetStreamFlags(0U), 0U);
        CHECK(demuxer.GetPixelFormat(0U) != AV_PIX_FMT_NONE);
        CHECK(demuxer.GetHasBFrames(0U) >= 0);
        const BYTE *side{ nullptr };
        std::size_t sideSize{ 0U };
        CHECK_EQ(demuxer.GetSideData(0U, IID_MediaSideDataFFMpeg, &side, &sideSize), S_OK);
        CHECK(side != nullptr);
        CHECK_EQ(sideSize, sizeof(MediaSideDataFFMpeg));
        CHECK(FAILED(demuxer.GetSideData(0U, GUID_NULL, &side, &sideSize)));
        BSTR codecName{ demuxer.GetTrackCodecName(0U) };
        CHECK(codecName != nullptr);
        if (codecName)
        {
            CHECK(SysStringLen(codecName) > 0U);
            SysFreeString(codecName);
        }
        CHECK_EQ(demuxer.Start(), S_OK);
        Packet *packet{ nullptr };
        demuxer.GetNextPacket(&packet);
        delete packet;
        long marker{ -1 };
        CHECK_EQ(demuxer.get_CurrentMarker(&marker), E_FAIL);
        CHECK_EQ(demuxer.SeekByte(0, AVSEEK_FLAG_BACKWARD), S_OK);
        CHECK_EQ(demuxer.Reset(), S_OK);
        packet = nullptr;
        demuxer.GetNextPacket(&packet);
        delete packet;
        free_avio(&pb);
    }

    {
        MemoryIo io{ std::vector<BYTE>(kFlagsMkv.begin(), kFlagsMkv.end()) };
        CLAVFDemuxer demuxer(&lock, &settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.mkv", "matroska"), S_OK);
        CHECK(demuxer.GetNumStreams() >= 4U);
        const CBaseDemuxer::stream *audio{ demuxer.SelectAudioStream({}) };
        CHECK(audio != nullptr);
        bool sawForced{ false };
        bool sawEng{ false };
        bool sawDefaultMono{ false };
        UINT realTracks{ 0U };
        CHECK(demuxer.GetTrackCount() >= 4U);
        for (UINT track{ 0U }; track < demuxer.GetTrackCount(); ++track)
        {
            TrackElement info{};
            if (!demuxer.GetTrackInfo(track, &info))
            {
                continue;
            }
            ++realTracks;
            if (info.Type == TypeAudio)
            {
                TrackExtendedInfoAudio ext{};
                CHECK(demuxer.GetTrackExtendedInfo(track, &ext));
                if (info.FlagDefault && (ext.Channels == 1U))
                {
                    sawDefaultMono = true;
                }
            }
            if (info.Type == TypeSubtitle)
            {
                if (info.FlagForced)
                {
                    sawForced = true;
                }
                if (std::strcmp(info.Language.data(), "eng") == 0)
                {
                    sawEng = true;
                }
            }
        }
        CHECK(realTracks >= 4U);
        CHECK(sawDefaultMono);
        CHECK(sawForced);
        CHECK(sawEng);
        free_avio(&pb);
    }

    {
        MemoryIo io{ make_wav(true) };
        CLAVFDemuxer demuxer(&lock, &settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.wav", "wav"), S_OK);
        CHECK_EQ(demuxer.Start(), S_OK);
        Packet *packet{ nullptr };
        demuxer.GetNextPacket(&packet);
        delete packet;
        long marker{ -1 };
        CHECK_EQ(demuxer.get_CurrentMarker(&marker), S_OK);
        CHECK(marker >= 1);
        free_avio(&pb);
    }
}

LAV_TEST(demux, remaining_selection_and_packets)
{
    StubDemuxSettings settings;
    CCritSec lock;

    {
        MemoryIo io{ std::vector<BYTE>(kFlagsMkv.begin(), kFlagsMkv.end()) };
        CLAVFDemuxer demuxer(&lock, &settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.mkv", "matroska"), S_OK);
        const CBaseDemuxer::stream *audio{ demuxer.SelectAudioStream({}) };
        CHECK(audio != nullptr);
        if (audio)
        {
            TrackExtendedInfoAudio ext{};
            CHECK(demuxer.GetTrackExtendedInfo(static_cast<UINT>(audio->pid), &ext));
            CHECK_EQ(ext.Channels, 1U);
        }

        CSubtitleSelector eng;
        eng.audioLanguage = "*";
        eng.subtitleLanguage = "eng";
        const CBaseDemuxer::stream *engSub{ demuxer.SelectSubtitleStream({ eng }, "") };
        CHECK(engSub != nullptr);
        if (engSub)
        {
            CHECK(engSub->pid != NO_SUBTITLE_PID);
        }

        CSubtitleSelector forced;
        forced.audioLanguage = "*";
        forced.subtitleLanguage = "*";
        forced.dwFlagsSet = SUBTITLE_FLAG_FORCED;
        const CBaseDemuxer::stream *forcedSub{ demuxer.SelectSubtitleStream({ forced }, "") };
        CHECK(forcedSub != nullptr);

        CSubtitleSelector off;
        off.audioLanguage = "*";
        off.subtitleLanguage = "off";
        const CBaseDemuxer::stream *offSub{ demuxer.SelectSubtitleStream({ off }, "") };
        CHECK(offSub != nullptr);
        if (offSub)
        {
            CHECK_EQ(offSub->pid, static_cast<DWORD>(NO_SUBTITLE_PID));
        }

        CHECK_EQ(demuxer.GetNumTitles(), 0);
        double markerTime{ 0.0 };
        CHECK(FAILED(demuxer.GetMarkerTime(99, &markerTime)));
        BSTR markerName{ nullptr };
        CHECK(FAILED(demuxer.GetMarkerName(99, &markerName)));
        UINT keys{ 0U };
        REFERENCE_TIME keyTimes[4U]{};
        GUID wrong{ GUID_NULL };
        CHECK(FAILED(demuxer.GetKeyFrames(&wrong, keyTimes, keys)));
        CHECK(demuxer.GetFormatList().size() > 0U);
        CHECK_EQ(demuxer.AbortOpening(1, 0), S_OK);

        VARIANT prop;
        VariantInit(&prop);
        demuxer.Read(L"TITLE", &prop, nullptr);
        VariantClear(&prop);

        settings.pgsForced = TRUE;
        CHECK_EQ(demuxer.SetActiveStream(CBaseDemuxer::subpic, static_cast<int>(NO_SUBTITLE_PID)), S_OK);

        const CBaseDemuxer::stream *video{ demuxer.SelectVideoStream() };
        CHECK(video != nullptr);
        if (video)
        {
            CHECK_EQ(demuxer.SetActiveStream(CBaseDemuxer::video, static_cast<int>(video->pid)), S_OK);
        }
        CHECK_EQ(demuxer.Start(), S_OK);
        bool sawDrop{ false };
        Packet *dropPacket{ nullptr };
        for (int i{ 0 }; i < 32; ++i)
        {
            dropPacket = nullptr;
            const HRESULT hr{ demuxer.GetNextPacket(&dropPacket) };
            if (hr == S_FALSE)
            {
                sawDrop = true;
                continue;
            }
            if (hr != S_OK)
            {
                break;
            }
            delete dropPacket;
        }
        CHECK(sawDrop);
        free_avio(&pb);
    }

    {
        MemoryIo io{ make_srt() };
        CLAVFDemuxer demuxer(&lock, &settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.srt", "srt"), S_OK);
        const CBaseDemuxer::stream *sub{ select_any_subtitle(demuxer) };
        CHECK(sub != nullptr);
        if (sub)
        {
            CHECK_EQ(demuxer.SetActiveStream(CBaseDemuxer::subpic, static_cast<int>(sub->pid)), S_OK);
        }
        CHECK_EQ(demuxer.Start(), S_OK);
        Packet *packet{ nullptr };
        CHECK_EQ(next_packet_retry(demuxer, &packet), S_OK);
        CHECK(packet != nullptr);
        if (packet)
        {
            CHECK(packet->bDiscontinuity);
            CHECK(packet->GetDataSize() >= 5);
            CHECK_EQ(packet->GetData()[0U], static_cast<BYTE>('H'));
            delete packet;
        }
        free_avio(&pb);
    }

    {
        MemoryIo io{ make_wav(false) };
        CLAVFDemuxer demuxer(&lock, &settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"probe.wav", nullptr), S_OK);
        const CBaseDemuxer::stream *audio{ demuxer.SelectAudioStream({}) };
        CHECK(audio != nullptr);
        if (audio)
        {
            CHECK_EQ(demuxer.SetActiveStream(CBaseDemuxer::audio, static_cast<int>(audio->pid)), S_OK);
        }
        CHECK_EQ(demuxer.Start(), S_OK);
        Packet *packet{ nullptr };
        while (demuxer.GetNextPacket(&packet) == S_OK)
        {
            delete packet;
            packet = nullptr;
        }
        CHECK(FAILED(demuxer.GetNextPacket(&packet)) || (packet == nullptr));
        delete packet;
        free_avio(&pb);
    }

    {
        const char webvtt[]{ "WEBVTT\n\n00:00:00.000 --> 00:00:01.000\nHello\n" };
        MemoryIo io{ std::vector<BYTE>(webvtt, webvtt + (sizeof(webvtt) - 1U)) };
        CLAVFDemuxer demuxer(&lock, &settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.vtt", "webvtt"), S_OK);
        {
            const CBaseDemuxer::stream *sub{ select_any_subtitle(demuxer) };
            CHECK(sub != nullptr);
            if (sub)
            {
                CHECK_EQ(demuxer.SetActiveStream(CBaseDemuxer::subpic, static_cast<int>(sub->pid)), S_OK);
            }
            CHECK_EQ(demuxer.Start(), S_OK);
            Packet *packet{ nullptr };
            CHECK_EQ(next_packet_retry(demuxer, &packet), S_OK);
            CHECK(packet != nullptr);
            if (packet)
            {
                CHECK(packet->GetDataSize() >= 4);
                delete packet;
            }
        }
        free_avio(&pb);
    }

    {
        MemoryIo io{ make_quality_audio_ts() };
        StubDemuxSettings quality;
        quality.preferHighQuality = FALSE;
        CLAVFDemuxer demuxer(&lock, &quality);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.ts", "mpegts"), S_OK);
        CHECK(demuxer.SelectAudioStream({}) != nullptr);
        quality.hearingImpaired = TRUE;
        CHECK(demuxer.SelectAudioStream({ "eng" }) != nullptr);
        free_avio(&pb);
    }
}

LAV_TEST(demux, timestamps_seek_and_packet_types)
{
    StubDemuxSettings settings;
    CCritSec lock;

    {
        CLAVFDemuxer demuxer(&lock, &settings);
        CHECK_EQ(demuxer.GetNextPacket(nullptr), E_POINTER);
        CHECK(!demuxer.IsAborting());
        CHECK_EQ(demuxer.AbortOpening(1, 0), S_OK);
        CHECK(demuxer.IsAborting());
        const LONG first{ demuxer.InterruptForSeek() };
        const LONG second{ demuxer.InterruptForSeek() };
        CHECK(second > first);
        CHECK(!demuxer.BeginSeek(first));
        CHECK(demuxer.BeginSeek(second));
        demuxer.EndSeek(first);
        demuxer.EndSeek(second);
        CHECK(demuxer.SelectVideoELStream(0U) == nullptr);
    }

    {
        MemoryIo io{ make_avi() };
        CLAVFDemuxer demuxer(&lock, &settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.avi", "avi"), S_OK);
        const CBaseDemuxer::stream *video{ demuxer.SelectVideoStream() };
        CHECK(video != nullptr);
        if (video)
        {
            CHECK_EQ(demuxer.SetActiveStream(CBaseDemuxer::video, static_cast<int>(video->pid)), S_OK);
        }
        CHECK_EQ(demuxer.Start(), S_OK);
        Packet *packet{ nullptr };
        CHECK_EQ(demuxer.GetNextPacket(&packet), S_OK);
        CHECK(packet != nullptr);
        if (packet)
        {
            CHECK(packet->rtStart != Packet::INVALID_TIME);
            CHECK_EQ(packet->rtStart, packet->rtDTS);
            delete packet;
        }
        free_avio(&pb);
    }

    {
        MemoryIo io{ make_mpegts() };
        CLAVFDemuxer demuxer(&lock, &settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.ts", "mpegts"), S_OK);
        CHECK_EQ(demuxer.GetContainerFlags(), static_cast<DWORD>(LAVFMT_TS_DISCONT));
        const CBaseDemuxer::stream *video{ demuxer.SelectVideoStream() };
        CHECK(video != nullptr);
        if (video)
        {
            CHECK_EQ(demuxer.SetActiveStream(CBaseDemuxer::video, static_cast<int>(video->pid)), S_OK);
        }
        CHECK_EQ(demuxer.Start(), S_OK);
        Packet *packet{ nullptr };
        CHECK_EQ(demuxer.GetNextPacket(&packet), S_OK);
        CHECK(packet != nullptr);
        if (packet)
        {
            CHECK(packet->rtStart != Packet::INVALID_TIME);
            CHECK_EQ(packet->rtStart, packet->rtPTS);
            delete packet;
        }
        CHECK_EQ(demuxer.Seek(400000), S_OK);
        free_avio(&pb);
    }

    {
        MemoryIo io{ std::vector<BYTE>(kMpeg2Interlaced.begin(), kMpeg2Interlaced.end()) };
        CLAVFDemuxer demuxer(&lock, &settings);
        AVIOContext *pb{ nullptr };
        if (open_memory(demuxer, io, &pb, L"memory.m2v", "mpegvideo") == S_OK)
        {
            const CBaseDemuxer::stream *video{ demuxer.SelectVideoStream() };
            CHECK(video != nullptr);
            if (video)
            {
                CHECK_EQ(demuxer.SetActiveStream(CBaseDemuxer::video, static_cast<int>(video->pid)), S_OK);
            }
            CHECK_EQ(demuxer.Start(), S_OK);
            Packet *packet{ nullptr };
            if (demuxer.GetNextPacket(&packet) == S_OK)
            {
                CHECK(packet != nullptr);
                if (packet)
                {
                    if (packet->rtPTS != Packet::INVALID_TIME)
                    {
                        CHECK_EQ(packet->rtStart, packet->rtPTS);
                    }
                    else if (packet->rtDTS != Packet::INVALID_TIME)
                    {
                        CHECK_EQ(packet->rtStart, Packet::INVALID_TIME);
                    }
                    delete packet;
                }
            }
        }
        free_avio(&pb);
    }

    {
        const char webvtt[]{ "WEBVTT\n\n00:00:00.000 --> 00:00:01.000\nHello\n" };
        MemoryIo io{ std::vector<BYTE>(webvtt, webvtt + (sizeof(webvtt) - 1U)) };
        CLAVFDemuxer demuxer(&lock, &settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.vtt", "webvtt"), S_OK);
        {
            const CBaseDemuxer::stream *sub{ select_any_subtitle(demuxer) };
            CHECK(sub != nullptr);
            if (sub)
            {
                CHECK_EQ(demuxer.SetActiveStream(CBaseDemuxer::subpic, static_cast<int>(sub->pid)), S_OK);
            }
            CHECK_EQ(demuxer.Start(), S_OK);
            Packet *packet{ nullptr };
            CHECK_EQ(next_packet_retry(demuxer, &packet), S_OK);
            CHECK(packet != nullptr);
            if (packet)
            {
                CHECK(packet->GetDataSize() >= 9);
                CHECK_EQ(packet->GetData()[0U], static_cast<BYTE>('\r'));
                CHECK_EQ(packet->GetData()[1U], static_cast<BYTE>('\n'));
                CHECK_EQ(packet->GetData()[2U], static_cast<BYTE>('\r'));
                CHECK_EQ(packet->GetData()[3U], static_cast<BYTE>('\n'));
                CHECK_EQ(packet->GetData()[4U], static_cast<BYTE>('H'));
                delete packet;
            }
        }
        free_avio(&pb);
    }

    {
        MemoryIo io{ make_wav(true) };
        CLAVFDemuxer demuxer(&lock, &settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.wav", "wav"), S_OK);
        CHECK_EQ(demuxer.GetContainerFlags(), 0U);
        const CBaseDemuxer::stream *audio{ demuxer.SelectAudioStream({}) };
        CHECK(audio != nullptr);
        if (audio)
        {
            CHECK_EQ(demuxer.SetActiveStream(CBaseDemuxer::audio, static_cast<int>(audio->pid)), S_OK);
        }
        CHECK_EQ(demuxer.Start(), S_OK);
        CHECK_EQ(demuxer.Seek(100000), S_OK);
        Packet *packet{ nullptr };
        CHECK_EQ(demuxer.GetNextPacket(&packet), S_OK);
        delete packet;
        free_avio(&pb);
    }

    {
        MemoryIo io{ std::vector<BYTE>(kFlagsMkv.begin(), kFlagsMkv.end()) };
        CLAVFDemuxer demuxer(&lock, &settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.mkv", "matroska"), S_OK);
        CSubtitleSelector forced;
        forced.audioLanguage = "*";
        forced.subtitleLanguage = "*";
        forced.dwFlagsSet = SUBTITLE_FLAG_FORCED;
        const CBaseDemuxer::stream *forcedSub{ demuxer.SelectSubtitleStream({ forced }, "") };
        CHECK(forcedSub != nullptr);
        DWORD forcedPid{ NO_SUBTITLE_PID };
        if (forcedSub)
        {
            forcedPid = forcedSub->pid;
        }
        CSubtitleSelector notForced;
        notForced.audioLanguage = "*";
        notForced.subtitleLanguage = "*";
        notForced.dwFlagsNot = SUBTITLE_FLAG_FORCED;
        const CBaseDemuxer::stream *normalSub{ demuxer.SelectSubtitleStream({ notForced }, "") };
        CHECK(normalSub != nullptr);
        if (normalSub)
        {
            CHECK(normalSub->pid != forcedPid);
        }
        std::wstring trackQuery;
        for (UINT track{ 0U }; track < demuxer.GetTrackCount(); ++track)
        {
            TrackElement info{};
            if (!demuxer.GetTrackInfo(track, &info) || (info.Type != TypeSubtitle))
            {
                continue;
            }
            BSTR name{ demuxer.GetTrackName(track) };
            if (name != nullptr)
            {
                trackQuery = name;
                SysFreeString(name);
                break;
            }
        }
        if (!trackQuery.empty())
        {
            CSubtitleSelector named;
            named.audioLanguage = "*";
            named.subtitleLanguage = "*";
            named.subtitleTrackName.resize(trackQuery.size());
            for (std::size_t i{ 0U }; i < trackQuery.size(); ++i)
            {
                named.subtitleTrackName[i] = static_cast<char>(trackQuery[i]);
            }
            CHECK(demuxer.SelectSubtitleStream({ named }, "") != nullptr);
        }
        free_avio(&pb);
    }

    {
        MemoryIo io{ make_quality_audio_ts() };
        StubDemuxSettings quality;
        quality.preferHighQuality = FALSE;
        CLAVFDemuxer demuxer(&lock, &quality);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.ts", "mpegts"), S_OK);
        const CBaseDemuxer::stream *first{ demuxer.SelectAudioStream({}) };
        CHECK(first != nullptr);
        if (first)
        {
            CHECK_EQ(first->pid, 0U);
        }
        free_avio(&pb);
    }

    {
        MemoryIo io{ make_impaired_audio_ts() };
        StubDemuxSettings impaired;
        impaired.hearingImpaired = FALSE;
        CLAVFDemuxer demuxer(&lock, &impaired);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.ts", "mpegts"), S_OK);
        const CBaseDemuxer::stream *plain{ demuxer.SelectAudioStream({ "eng" }) };
        CHECK(plain != nullptr);
        DWORD plainPid{ 0U };
        if (plain)
        {
            plainPid = plain->pid;
        }
        impaired.hearingImpaired = TRUE;
        const CBaseDemuxer::stream *hi{ demuxer.SelectAudioStream({ "eng" }) };
        CHECK(hi != nullptr);
        if (hi)
        {
            CHECK(hi->pid != plainPid);
        }
        free_avio(&pb);
    }

    {
        CLAVFDemuxer demuxer(&lock, &settings);
        CMediaType mt;
        mt.majortype = MEDIATYPE_Video;
        mt.subtype = MEDIASUBTYPE_H264;
        mt.formattype = FORMAT_MPEG2Video;
        MPEG2VIDEOINFO mp2{};
        mp2.hdr.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        mp2.hdr.bmiHeader.biWidth = 64;
        mp2.hdr.bmiHeader.biHeight = 64;
        mt.SetFormat(reinterpret_cast<BYTE *>(&mp2), sizeof(mp2));
        settings.mediaTypes[0] = mt;
        Packet packet;
        packet.StreamId = 0;
        const std::vector<BYTE> extra{ 0x00, 0x00, 0x00, 0x01, 0x67, 0x42, 0x00, 0x1E, 0x00, 0x00, 0x00, 0x01, 0x68,
                                       0xCE, 0x3C, 0x80 };
        std::vector<BYTE> extraPad{ padded(extra) };
        CHECK_EQ(LavUnitDemuxerAccess::CreatePacketMediaType(demuxer, &packet, AV_CODEC_ID_H264, extraPad.data(),
                                                             static_cast<int>(extra.size())),
                 S_OK);
        CHECK(packet.pmt != nullptr);
        if (packet.pmt)
        {
            MPEG2VIDEOINFO *out{ reinterpret_cast<MPEG2VIDEOINFO *>(packet.pmt->pbFormat) };
            CHECK(out->cbSequenceHeader > 0U);
            const BYTE *seq{ reinterpret_cast<BYTE *>(&out->dwSequenceHeader[0U]) };
            CHECK_EQ(seq[0U], 0);
            CHECK_EQ(seq[1U], 0);
            CHECK_EQ(seq[2U], 0);
            CHECK_EQ(seq[3U], 1);
            CHECK_EQ(seq[4U], 0x67);
            DeleteMediaType(packet.pmt);
            packet.pmt = nullptr;
        }

        CMediaType vc1;
        vc1.majortype = MEDIATYPE_Video;
        vc1.subtype = MEDIASUBTYPE_WVC1;
        vc1.formattype = FORMAT_VideoInfo2;
        VIDEOINFOHEADER2 vih2{};
        vih2.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        vih2.bmiHeader.biWidth = 1280;
        vih2.bmiHeader.biHeight = 720;
        vc1.SetFormat(reinterpret_cast<BYTE *>(&vih2), sizeof(vih2));
        settings.mediaTypes[1] = vc1;
        Packet vc1Packet;
        vc1Packet.StreamId = 1;
        const std::vector<BYTE> vc1Extra{ 0x00, 0x00, 0x01, 0x0F, 0x00, 0x00, 0x01, 0x0E };
        std::vector<BYTE> vc1Pad{ padded(vc1Extra) };
        CHECK_EQ(LavUnitDemuxerAccess::CreatePacketMediaType(demuxer, &vc1Packet, AV_CODEC_ID_VC1, vc1Pad.data(),
                                                             static_cast<int>(vc1Extra.size())),
                 S_OK);
        CHECK(vc1Packet.pmt != nullptr);
        if (vc1Packet.pmt)
        {
            const BYTE *extraBytes{ vc1Packet.pmt->pbFormat + sizeof(VIDEOINFOHEADER2) };
            CHECK_EQ(extraBytes[0U], 0);
            CHECK_EQ(extraBytes[1U], 0);
            CHECK_EQ(extraBytes[2U], 0);
            CHECK_EQ(extraBytes[3U], 1);
            CHECK_EQ(extraBytes[4U], 0x0F);
            DeleteMediaType(vc1Packet.pmt);
            vc1Packet.pmt = nullptr;
        }

        CMediaType vih2Mt;
        vih2Mt.majortype = MEDIATYPE_Video;
        vih2Mt.subtype = MEDIASUBTYPE_MP4V;
        vih2Mt.formattype = FORMAT_VideoInfo2;
        VIDEOINFOHEADER2 vih2fmt{};
        vih2fmt.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        vih2fmt.bmiHeader.biWidth = 64;
        vih2fmt.bmiHeader.biHeight = 48;
        vih2Mt.SetFormat(reinterpret_cast<BYTE *>(&vih2fmt), sizeof(vih2fmt));
        settings.mediaTypes[2] = vih2Mt;
        Packet vih2Packet;
        vih2Packet.StreamId = 2;
        const std::vector<BYTE> vih2Extra{ 0x11, 0x22, 0x33 };
        std::vector<BYTE> vih2Pad{ padded(vih2Extra) };
        CHECK_EQ(LavUnitDemuxerAccess::CreatePacketMediaType(demuxer, &vih2Packet, AV_CODEC_ID_MPEG4, vih2Pad.data(),
                                                             static_cast<int>(vih2Extra.size())),
                 S_OK);
        CHECK(vih2Packet.pmt != nullptr);
        if (vih2Packet.pmt)
        {
            CHECK_EQ(*(vih2Packet.pmt->pbFormat + sizeof(VIDEOINFOHEADER2)), 0x11);
            CHECK_EQ(*(vih2Packet.pmt->pbFormat + sizeof(VIDEOINFOHEADER2) + 2U), 0x33);
            DeleteMediaType(vih2Packet.pmt);
            vih2Packet.pmt = nullptr;
        }

        CMediaType ffAudio;
        ffAudio.majortype = MEDIATYPE_Audio;
        ffAudio.subtype = MEDIASUBTYPE_FFMPEG_AUDIO;
        ffAudio.formattype = FORMAT_WaveFormatExFFMPEG;
        WAVEFORMATEXFFMPEG wfexff{};
        wfexff.nCodecId = AV_CODEC_ID_AAC;
        wfexff.wfex.wFormatTag = WAVE_FORMAT_RAW_AAC1;
        wfexff.wfex.nChannels = 2;
        wfexff.wfex.nSamplesPerSec = 48000;
        ffAudio.SetFormat(reinterpret_cast<BYTE *>(&wfexff), sizeof(wfexff));
        settings.mediaTypes[3] = ffAudio;
        Packet ffPacket;
        ffPacket.StreamId = 3;
        const std::vector<BYTE> asc{ 0x11, 0x90 };
        std::vector<BYTE> ascPad{ padded(asc) };
        CHECK_EQ(LavUnitDemuxerAccess::CreatePacketMediaType(demuxer, &ffPacket, AV_CODEC_ID_AAC, ascPad.data(),
                                                             static_cast<int>(asc.size())),
                 S_OK);
        CHECK(ffPacket.pmt != nullptr);
        if (ffPacket.pmt)
        {
            WAVEFORMATEXFFMPEG *out{ reinterpret_cast<WAVEFORMATEXFFMPEG *>(ffPacket.pmt->pbFormat) };
            CHECK_EQ(out->wfex.cbSize, 2);
            CHECK_EQ(*(ffPacket.pmt->pbFormat + sizeof(WAVEFORMATEXFFMPEG)), 0x11);
            DeleteMediaType(ffPacket.pmt);
            ffPacket.pmt = nullptr;
        }

        CMediaType mpeg2;
        mpeg2.majortype = MEDIATYPE_Video;
        mpeg2.subtype = MEDIASUBTYPE_MPEG2_VIDEO;
        mpeg2.formattype = FORMAT_MPEG2Video;
        MPEG2VIDEOINFO mpegInfo{};
        mpegInfo.hdr.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        mpegInfo.hdr.bmiHeader.biWidth = 720;
        mpegInfo.hdr.bmiHeader.biHeight = 480;
        mpeg2.SetFormat(reinterpret_cast<BYTE *>(&mpegInfo), sizeof(mpegInfo));
        settings.mediaTypes[4] = mpeg2;
        Packet dimPacket;
        dimPacket.StreamId = 4;
        BYTE dim[20U]{};
        const std::uint32_t dimFlags{ AV_SIDE_DATA_PARAM_CHANGE_DIMENSIONS | AV_SIDE_DATA_PARAM_CHANGE_ASPECTRATIO };
        std::memcpy(dim, &dimFlags, sizeof(dimFlags));
        dim[4U] = 0x40;
        dim[5U] = 0x01;
        dim[8U] = 0xF0;
        dim[12U] = 16;
        dim[16U] = 9;
        CHECK_EQ(LavUnitDemuxerAccess::CreatePacketMediaType(demuxer, &dimPacket, AV_CODEC_ID_MPEG2VIDEO, nullptr, 0, dim,
                                                             20),
                 S_OK);
        CHECK(dimPacket.pmt != nullptr);
        if (dimPacket.pmt)
        {
            MPEG2VIDEOINFO *out{ reinterpret_cast<MPEG2VIDEOINFO *>(dimPacket.pmt->pbFormat) };
            CHECK_EQ(out->hdr.bmiHeader.biWidth, 320);
            CHECK_EQ(out->hdr.bmiHeader.biHeight, 240);
            CHECK(out->hdr.dwPictAspectRatioX > 0U);
            CHECK(out->hdr.dwPictAspectRatioY > 0U);
            DeleteMediaType(dimPacket.pmt);
            dimPacket.pmt = nullptr;
        }
    }
}

namespace
{
void leftover_append_u16(std::vector<BYTE> &out, const std::uint16_t value)
{
    out.push_back(static_cast<BYTE>(value & 0xFFU));
    out.push_back(static_cast<BYTE>(value >> 8));
}

void leftover_append_u32(std::vector<BYTE> &out, const std::uint32_t value)
{
    out.push_back(static_cast<BYTE>(value & 0xFFU));
    out.push_back(static_cast<BYTE>((value >> 8) & 0xFFU));
    out.push_back(static_cast<BYTE>((value >> 16) & 0xFFU));
    out.push_back(static_cast<BYTE>((value >> 24) & 0xFFU));
}

void leftover_append_fourcc(std::vector<BYTE> &out, const char *text)
{
    out.insert(out.end(), text, text + 4);
}

std::vector<BYTE> leftover_chunk(const char *id, const std::vector<BYTE> &payload)
{
    std::vector<BYTE> out;
    leftover_append_fourcc(out, id);
    leftover_append_u32(out, static_cast<std::uint32_t>(payload.size()));
    out.insert(out.end(), payload.begin(), payload.end());
    if ((payload.size() & 1U) != 0U)
    {
        out.push_back(0);
    }
    return out;
}

std::vector<BYTE> leftover_list(const char *type, const std::vector<BYTE> &payload)
{
    std::vector<BYTE> out;
    leftover_append_fourcc(out, "LIST");
    leftover_append_u32(out, static_cast<std::uint32_t>(payload.size() + 4U));
    leftover_append_fourcc(out, type);
    out.insert(out.end(), payload.begin(), payload.end());
    return out;
}

std::vector<BYTE> leftover_dib_stream(const int width, const int height)
{
    const int frameSize{ width * height * 3 };
    std::vector<BYTE> strf;
    leftover_append_u32(strf, 40);
    leftover_append_u32(strf, static_cast<std::uint32_t>(width));
    leftover_append_u32(strf, static_cast<std::uint32_t>(height));
    leftover_append_u16(strf, 1);
    leftover_append_u16(strf, 24);
    leftover_append_u32(strf, 0);
    leftover_append_u32(strf, static_cast<std::uint32_t>(frameSize));
    leftover_append_u32(strf, 0);
    leftover_append_u32(strf, 0);
    leftover_append_u32(strf, 0);
    leftover_append_u32(strf, 0);

    std::vector<BYTE> strh;
    leftover_append_fourcc(strh, "vids");
    leftover_append_fourcc(strh, "DIB ");
    leftover_append_u32(strh, 0);
    leftover_append_u16(strh, 0);
    leftover_append_u16(strh, 0);
    leftover_append_u32(strh, 0);
    leftover_append_u32(strh, 1);
    leftover_append_u32(strh, 25);
    leftover_append_u32(strh, 0);
    leftover_append_u32(strh, 1);
    leftover_append_u32(strh, static_cast<std::uint32_t>(frameSize));
    leftover_append_u32(strh, 0xFFFFFFFFU);
    leftover_append_u32(strh, 0);
    leftover_append_u16(strh, 0);
    leftover_append_u16(strh, 0);
    leftover_append_u16(strh, static_cast<std::uint16_t>(width));
    leftover_append_u16(strh, static_cast<std::uint16_t>(height));

    std::vector<BYTE> strl{ leftover_chunk("strh", strh) };
    const auto strfChunk{ leftover_chunk("strf", strf) };
    strl.insert(strl.end(), strfChunk.begin(), strfChunk.end());
    return leftover_list("strl", strl);
}

const std::array<BYTE, 25U> kH264Sps{{ 0x67, 0x42, 0xC0, 0x1E, 0xD9, 0x00, 0xF0, 0x11, 0x7E, 0xF0, 0x11, 0x00, 0x00,
                                      0x03, 0x00, 0x01, 0x00, 0x00, 0x03, 0x00, 0x32, 0x0F, 0x18, 0x31, 0x96 }};
const std::array<BYTE, 4U> kH264Pps{{ 0x68, 0xCE, 0x3C, 0x80 }};
const std::array<BYTE, 10U> kH264Idr{{ 0x65, 0x88, 0x84, 0x00, 0x0A, 0xFF, 0xFE, 0xF6, 0xF0, 0xFE }};

void append_length_nal(std::vector<BYTE> &out, const BYTE *nal, const std::size_t size)
{
    out.push_back(static_cast<BYTE>((size >> 24) & 0xFFU));
    out.push_back(static_cast<BYTE>((size >> 16) & 0xFFU));
    out.push_back(static_cast<BYTE>((size >> 8) & 0xFFU));
    out.push_back(static_cast<BYTE>(size & 0xFFU));
    out.insert(out.end(), nal, nal + size);
}

std::vector<BYTE> make_avcc()
{
    std::vector<BYTE> extra{ 0x01, 0x42, 0xC0, 0x1E, 0xFF, 0xE1 };
    extra.push_back(0);
    extra.push_back(static_cast<BYTE>(kH264Sps.size()));
    extra.insert(extra.end(), kH264Sps.begin(), kH264Sps.end());
    extra.push_back(0x01);
    extra.push_back(0);
    extra.push_back(static_cast<BYTE>(kH264Pps.size()));
    extra.insert(extra.end(), kH264Pps.begin(), kH264Pps.end());
    return extra;
}

std::vector<BYTE> make_annexb_extra()
{
    std::vector<BYTE> extra{ 0x00, 0x00, 0x00, 0x01 };
    extra.insert(extra.end(), kH264Sps.begin(), kH264Sps.end());
    extra.insert(extra.end(), { 0x00, 0x00, 0x00, 0x01 });
    extra.insert(extra.end(), kH264Pps.begin(), kH264Pps.end());
    return extra;
}

void ebml_id(std::vector<BYTE> &out, const std::uint32_t id)
{
    if (id > 0xFFFFFFU)
    {
        out.push_back(static_cast<BYTE>((id >> 24) & 0xFFU));
    }
    if (id > 0xFFFFU)
    {
        out.push_back(static_cast<BYTE>((id >> 16) & 0xFFU));
    }
    if (id > 0xFFU)
    {
        out.push_back(static_cast<BYTE>((id >> 8) & 0xFFU));
    }
    out.push_back(static_cast<BYTE>(id & 0xFFU));
}

void ebml_size(std::vector<BYTE> &out, const std::size_t size)
{
    if (size < 127U)
    {
        out.push_back(static_cast<BYTE>(0x80U | size));
        return;
    }
    if (size < 16383U)
    {
        out.push_back(static_cast<BYTE>(0x40U | ((size >> 8) & 0x3FU)));
        out.push_back(static_cast<BYTE>(size & 0xFFU));
        return;
    }
    out.push_back(static_cast<BYTE>(0x20U | ((size >> 16) & 0x1FU)));
    out.push_back(static_cast<BYTE>((size >> 8) & 0xFFU));
    out.push_back(static_cast<BYTE>(size & 0xFFU));
}

void ebml_uint(std::vector<BYTE> &out, const std::uint32_t id, const std::uint64_t value, const std::size_t width)
{
    ebml_id(out, id);
    ebml_size(out, width);
    for (std::size_t index{ width }; index > 0U; --index)
    {
        out.push_back(static_cast<BYTE>((value >> ((index - 1U) * 8U)) & 0xFFU));
    }
}

void ebml_float(std::vector<BYTE> &out, const std::uint32_t id, const double value)
{
    std::uint64_t bits{ 0U };
    static_assert(sizeof(bits) == sizeof(value), "IEEE-754 double width");
    std::memcpy(&bits, &value, sizeof(bits));
    ebml_uint(out, id, bits, 8);
}

void ebml_bin(std::vector<BYTE> &out, const std::uint32_t id, const BYTE *data, const std::size_t size)
{
    ebml_id(out, id);
    ebml_size(out, size);
    out.insert(out.end(), data, data + size);
}

void ebml_master(std::vector<BYTE> &out, const std::uint32_t id, const std::vector<BYTE> &payload)
{
    ebml_id(out, id);
    ebml_size(out, payload.size());
    out.insert(out.end(), payload.begin(), payload.end());
}

std::vector<BYTE> h264_packet(const bool avcc)
{
    std::vector<BYTE> packet;
    if (avcc)
    {
        append_length_nal(packet, kH264Sps.data(), kH264Sps.size());
        append_length_nal(packet, kH264Pps.data(), kH264Pps.size());
        append_length_nal(packet, kH264Idr.data(), kH264Idr.size());
    }
    else
    {
        packet = make_annexb_extra();
        packet.insert(packet.end(), { 0x00, 0x00, 0x00, 0x01 });
        packet.insert(packet.end(), kH264Idr.begin(), kH264Idr.end());
    }
    return packet;
}

std::vector<BYTE> make_h264_mkv(const bool avcc)
{
    const std::vector<BYTE> extra{ avcc ? make_avcc() : make_annexb_extra() };
    const std::vector<BYTE> packet{ h264_packet(avcc) };

    std::vector<BYTE> ebml;
    ebml_uint(ebml, 0x4286U, 1, 1);
    ebml_uint(ebml, 0x42F7U, 1, 1);
    ebml_uint(ebml, 0x42F2U, 4, 1);
    ebml_uint(ebml, 0x42F3U, 8, 1);
    const BYTE doc[]{ 'm', 'a', 't', 'r', 'o', 's', 'k', 'a' };
    ebml_bin(ebml, 0x4282U, doc, sizeof(doc));
    ebml_uint(ebml, 0x4287U, 4, 1);
    ebml_uint(ebml, 0x4285U, 2, 1);

    std::vector<BYTE> info;
    ebml_uint(info, 0x2AD7B1U, 1000000, 3);

    std::vector<BYTE> video;
    ebml_uint(video, 0xB0U, 64, 1);
    ebml_uint(video, 0xBAU, 64, 1);

    std::vector<BYTE> entry;
    ebml_uint(entry, 0xD7U, 1, 1);
    ebml_uint(entry, 0x73C5U, 1, 1);
    ebml_uint(entry, 0x83U, 1, 1);
    const BYTE codec[]{ 'V', '_', 'M', 'P', 'E', 'G', '4', '/', 'I', 'S', 'O', '/', 'A', 'V', 'C' };
    ebml_bin(entry, 0x86U, codec, sizeof(codec));
    ebml_bin(entry, 0x63A2U, extra.data(), extra.size());
    ebml_master(entry, 0xE0U, video);

    std::vector<BYTE> tracks;
    ebml_master(tracks, 0xAEU, entry);

    std::vector<BYTE> block;
    block.push_back(0x81);
    block.push_back(0);
    block.push_back(0);
    block.push_back(0x80);
    block.insert(block.end(), packet.begin(), packet.end());

    std::vector<BYTE> cluster;
    ebml_uint(cluster, 0xE7U, 0, 1);
    ebml_bin(cluster, 0xA3U, block.data(), block.size());

    std::vector<BYTE> infoMaster;
    ebml_master(infoMaster, 0x1549A966U, info);
    std::vector<BYTE> tracksMaster;
    ebml_master(tracksMaster, 0x1654AE6BU, tracks);
    std::vector<BYTE> clusterMaster;
    ebml_master(clusterMaster, 0x1F43B675U, cluster);

    std::vector<BYTE> cueTrack;
    ebml_uint(cueTrack, 0xF7U, 1, 1);
    ebml_uint(cueTrack, 0xF1U, 0, 2);
    std::vector<BYTE> cuePoint;
    ebml_uint(cuePoint, 0xB3U, 0, 1);
    ebml_master(cuePoint, 0xB7U, cueTrack);
    std::vector<BYTE> cues;
    ebml_master(cues, 0xBBU, cuePoint);

    std::vector<BYTE> cuesMaster;
    ebml_master(cuesMaster, 0x1C53BB6BU, cues);
    const std::uint64_t clusterPos{ infoMaster.size() + tracksMaster.size() + cuesMaster.size() };
    for (std::size_t i{ 0U }; ((i + 3U) < cuesMaster.size()); ++i)
    {
        if (cuesMaster[i] == 0xF1U)
        {
            cuesMaster[i + 2U] = static_cast<BYTE>((clusterPos >> 8) & 0xFFU);
            cuesMaster[i + 3U] = static_cast<BYTE>(clusterPos & 0xFFU);
            break;
        }
    }
    std::vector<BYTE> segment{ infoMaster };
    segment.insert(segment.end(), tracksMaster.begin(), tracksMaster.end());
    segment.insert(segment.end(), cuesMaster.begin(), cuesMaster.end());
    segment.insert(segment.end(), clusterMaster.begin(), clusterMaster.end());

    std::vector<BYTE> out;
    ebml_master(out, 0x1A45DFA3U, ebml);
    ebml_id(out, 0x18538067U);
    out.push_back(0x01);
    out.push_back(0xFF);
    out.push_back(0xFF);
    out.push_back(0xFF);
    out.push_back(0xFF);
    out.push_back(0xFF);
    out.push_back(0xFF);
    out.push_back(0xFF);
    out.insert(out.end(), segment.begin(), segment.end());
    return out;
}

std::vector<BYTE> make_h264_avi()
{
    const std::vector<BYTE> extra{ make_avcc() };
    const std::vector<BYTE> frame{ h264_packet(true) };
    const int width{ 64 };
    const int height{ 64 };

    std::vector<BYTE> strf;
    leftover_append_u32(strf, 40);
    leftover_append_u32(strf, static_cast<std::uint32_t>(width));
    leftover_append_u32(strf, static_cast<std::uint32_t>(height));
    leftover_append_u16(strf, 1);
    leftover_append_u16(strf, 24);
    leftover_append_fourcc(strf, "H264");
    leftover_append_u32(strf, static_cast<std::uint32_t>(frame.size()));
    leftover_append_u32(strf, 0);
    leftover_append_u32(strf, 0);
    leftover_append_u32(strf, 0);
    leftover_append_u32(strf, 0);
    strf.insert(strf.end(), extra.begin(), extra.end());

    std::vector<BYTE> strh;
    leftover_append_fourcc(strh, "vids");
    leftover_append_fourcc(strh, "H264");
    leftover_append_u32(strh, 0);
    leftover_append_u16(strh, 0);
    leftover_append_u16(strh, 0);
    leftover_append_u32(strh, 0);
    leftover_append_u32(strh, 1);
    leftover_append_u32(strh, 25);
    leftover_append_u32(strh, 0);
    leftover_append_u32(strh, 1);
    leftover_append_u32(strh, static_cast<std::uint32_t>(frame.size()));
    leftover_append_u32(strh, 0xFFFFFFFFU);
    leftover_append_u32(strh, 0);
    leftover_append_u16(strh, 0);
    leftover_append_u16(strh, 0);
    leftover_append_u16(strh, static_cast<std::uint16_t>(width));
    leftover_append_u16(strh, static_cast<std::uint16_t>(height));

    std::vector<BYTE> strl{ leftover_chunk("strh", strh) };
    const auto strfChunk{ leftover_chunk("strf", strf) };
    strl.insert(strl.end(), strfChunk.begin(), strfChunk.end());

    std::vector<BYTE> avih(56U, 0);
    avih[0U] = 0xA0;
    avih[1U] = 0x86;
    avih[2U] = 0x01;
    avih[12U] = 0x10;
    avih[24U] = 1;
    avih[32U] = static_cast<BYTE>(width);
    avih[36U] = static_cast<BYTE>(height);

    std::vector<BYTE> hdrl{ leftover_chunk("avih", avih) };
    const auto strlList{ leftover_list("strl", strl) };
    hdrl.insert(hdrl.end(), strlList.begin(), strlList.end());

    std::vector<BYTE> movi{ leftover_chunk("00dc", frame) };

    std::vector<BYTE> avi;
    leftover_append_fourcc(avi, "RIFF");
    const auto hdrlList{ leftover_list("hdrl", hdrl) };
    const auto moviList{ leftover_list("movi", movi) };
    leftover_append_u32(avi, static_cast<std::uint32_t>(4U + hdrlList.size() + moviList.size()));
    leftover_append_fourcc(avi, "AVI ");
    avi.insert(avi.end(), hdrlList.begin(), hdrlList.end());
    avi.insert(avi.end(), moviList.begin(), moviList.end());
    return avi;
}

std::vector<BYTE> make_hevc_avi()
{
    const std::vector<BYTE> frame{ 0x00, 0x00, 0x00, 0x01, 0x26, 0x01, 0xAF };
    const int width{ 64 };
    const int height{ 64 };

    std::vector<BYTE> strf;
    leftover_append_u32(strf, 40);
    leftover_append_u32(strf, static_cast<std::uint32_t>(width));
    leftover_append_u32(strf, static_cast<std::uint32_t>(height));
    leftover_append_u16(strf, 1);
    leftover_append_u16(strf, 24);
    leftover_append_fourcc(strf, "HEVC");
    leftover_append_u32(strf, static_cast<std::uint32_t>(frame.size()));
    leftover_append_u32(strf, 0);
    leftover_append_u32(strf, 0);
    leftover_append_u32(strf, 0);
    leftover_append_u32(strf, 0);

    std::vector<BYTE> strh;
    leftover_append_fourcc(strh, "vids");
    leftover_append_fourcc(strh, "HEVC");
    leftover_append_u32(strh, 0);
    leftover_append_u16(strh, 0);
    leftover_append_u16(strh, 0);
    leftover_append_u32(strh, 0);
    leftover_append_u32(strh, 1);
    leftover_append_u32(strh, 25);
    leftover_append_u32(strh, 0);
    leftover_append_u32(strh, 1);
    leftover_append_u32(strh, static_cast<std::uint32_t>(frame.size()));
    leftover_append_u32(strh, 0xFFFFFFFFU);
    leftover_append_u32(strh, 0);
    leftover_append_u16(strh, 0);
    leftover_append_u16(strh, 0);
    leftover_append_u16(strh, static_cast<std::uint16_t>(width));
    leftover_append_u16(strh, static_cast<std::uint16_t>(height));

    std::vector<BYTE> strl{ leftover_chunk("strh", strh) };
    const auto strfChunk{ leftover_chunk("strf", strf) };
    strl.insert(strl.end(), strfChunk.begin(), strfChunk.end());

    std::vector<BYTE> avih(56U, 0);
    avih[0U] = 0xA0;
    avih[1U] = 0x86;
    avih[2U] = 0x01;
    avih[12U] = 0x10;
    avih[24U] = 1;
    avih[32U] = static_cast<BYTE>(width);
    avih[36U] = static_cast<BYTE>(height);

    std::vector<BYTE> hdrl{ leftover_chunk("avih", avih) };
    const auto strlList{ leftover_list("strl", strl) };
    hdrl.insert(hdrl.end(), strlList.begin(), strlList.end());

    std::vector<BYTE> movi{ leftover_chunk("00dc", frame) };

    std::vector<BYTE> avi;
    leftover_append_fourcc(avi, "RIFF");
    const auto hdrlList{ leftover_list("hdrl", hdrl) };
    const auto moviList{ leftover_list("movi", movi) };
    leftover_append_u32(avi, static_cast<std::uint32_t>(4U + hdrlList.size() + moviList.size()));
    leftover_append_fourcc(avi, "AVI ");
    avi.insert(avi.end(), hdrlList.begin(), hdrlList.end());
    avi.insert(avi.end(), moviList.begin(), moviList.end());
    return avi;
}

std::vector<BYTE> make_pgs_mkv()
{
    const std::array<BYTE, 22U> pgs{{ 0x16, 0x00, 0x13, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
                                      0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 }};

    std::vector<BYTE> ebml;
    ebml_uint(ebml, 0x4286U, 1, 1);
    ebml_uint(ebml, 0x42F7U, 1, 1);
    ebml_uint(ebml, 0x42F2U, 4, 1);
    ebml_uint(ebml, 0x42F3U, 8, 1);
    const BYTE doc[]{ 'm', 'a', 't', 'r', 'o', 's', 'k', 'a' };
    ebml_bin(ebml, 0x4282U, doc, sizeof(doc));
    ebml_uint(ebml, 0x4287U, 4, 1);
    ebml_uint(ebml, 0x4285U, 2, 1);

    std::vector<BYTE> info;
    ebml_uint(info, 0x2AD7B1U, 1000000, 3);

    std::vector<BYTE> entry;
    ebml_uint(entry, 0xD7U, 1, 1);
    ebml_uint(entry, 0x73C5U, 1, 1);
    ebml_uint(entry, 0x83U, 0x11, 1);
    const BYTE codec[]{ 'S', '_', 'H', 'D', 'M', 'V', '/', 'P', 'G', 'S' };
    ebml_bin(entry, 0x86U, codec, sizeof(codec));

    std::vector<BYTE> tracks;
    ebml_master(tracks, 0xAEU, entry);

    std::vector<BYTE> block;
    block.push_back(0x81);
    block.push_back(0);
    block.push_back(0);
    block.push_back(0x80);
    block.insert(block.end(), pgs.begin(), pgs.end());

    std::vector<BYTE> cluster;
    ebml_uint(cluster, 0xE7U, 0, 1);
    ebml_bin(cluster, 0xA3U, block.data(), block.size());

    std::vector<BYTE> segment;
    ebml_master(segment, 0x1549A966U, info);
    ebml_master(segment, 0x1654AE6BU, tracks);
    ebml_master(segment, 0x1F43B675U, cluster);

    std::vector<BYTE> out;
    ebml_master(out, 0x1A45DFA3U, ebml);
    ebml_id(out, 0x18538067U);
    out.push_back(0x01);
    out.push_back(0xFF);
    out.push_back(0xFF);
    out.push_back(0xFF);
    out.push_back(0xFF);
    out.push_back(0xFF);
    out.push_back(0xFF);
    out.push_back(0xFF);
    out.insert(out.end(), segment.begin(), segment.end());
    return out;
}

std::vector<BYTE> make_srt_mkv()
{
    const BYTE text[]{ 'H', 'e', 'l', 'l', 'o' };

    std::vector<BYTE> ebml;
    ebml_uint(ebml, 0x4286U, 1, 1);
    ebml_uint(ebml, 0x42F7U, 1, 1);
    ebml_uint(ebml, 0x42F2U, 4, 1);
    ebml_uint(ebml, 0x42F3U, 8, 1);
    const BYTE doc[]{ 'm', 'a', 't', 'r', 'o', 's', 'k', 'a' };
    ebml_bin(ebml, 0x4282U, doc, sizeof(doc));
    ebml_uint(ebml, 0x4287U, 4, 1);
    ebml_uint(ebml, 0x4285U, 2, 1);

    std::vector<BYTE> info;
    ebml_uint(info, 0x2AD7B1U, 1000000, 3);

    std::vector<BYTE> entry;
    ebml_uint(entry, 0xD7U, 1, 1);
    ebml_uint(entry, 0x73C5U, 1, 1);
    ebml_uint(entry, 0x83U, 0x11, 1);
    const BYTE codec[]{ 'S', '_', 'T', 'E', 'X', 'T', '/', 'U', 'T', 'F', '8' };
    ebml_bin(entry, 0x86U, codec, sizeof(codec));

    std::vector<BYTE> tracks;
    ebml_master(tracks, 0xAEU, entry);

    std::vector<BYTE> block;
    block.push_back(0x81);
    block.push_back(0);
    block.push_back(0);
    block.push_back(0x80);
    block.insert(block.end(), text, text + sizeof(text));

    std::vector<BYTE> cluster;
    ebml_uint(cluster, 0xE7U, 0, 1);
    ebml_bin(cluster, 0xA3U, block.data(), block.size());

    std::vector<BYTE> segment;
    ebml_master(segment, 0x1549A966U, info);
    ebml_master(segment, 0x1654AE6BU, tracks);
    ebml_master(segment, 0x1F43B675U, cluster);

    std::vector<BYTE> out;
    ebml_master(out, 0x1A45DFA3U, ebml);
    ebml_id(out, 0x18538067U);
    out.push_back(0x01);
    out.push_back(0xFF);
    out.push_back(0xFF);
    out.push_back(0xFF);
    out.push_back(0xFF);
    out.push_back(0xFF);
    out.push_back(0xFF);
    out.push_back(0xFF);
    out.insert(out.end(), segment.begin(), segment.end());
    return out;
}

std::vector<BYTE> make_avi_two_video()
{
    const int smallW{ 16 };
    const int smallH{ 16 };
    const int largeW{ 32 };
    const int largeH{ 32 };
    std::vector<BYTE> smallFrame(static_cast<std::size_t>(smallW * smallH * 3), 0x11);
    std::vector<BYTE> largeFrame(static_cast<std::size_t>(largeW * largeH * 3), 0x22);

    std::vector<BYTE> avih(56U, 0);
    avih[0U] = 0xA0;
    avih[1U] = 0x86;
    avih[2U] = 0x01;
    avih[12U] = 0x10;
    avih[24U] = 2;
    avih[32U] = static_cast<BYTE>(largeW);
    avih[36U] = static_cast<BYTE>(largeH);

    std::vector<BYTE> hdrl{ leftover_chunk("avih", avih) };
    const auto first{ leftover_dib_stream(smallW, smallH) };
    const auto second{ leftover_dib_stream(largeW, largeH) };
    hdrl.insert(hdrl.end(), first.begin(), first.end());
    hdrl.insert(hdrl.end(), second.begin(), second.end());

    std::vector<BYTE> movi{ leftover_chunk("00db", smallFrame) };
    const auto secondChunk{ leftover_chunk("01db", largeFrame) };
    movi.insert(movi.end(), secondChunk.begin(), secondChunk.end());

    std::vector<BYTE> avi;
    leftover_append_fourcc(avi, "RIFF");
    const auto hdrlList{ leftover_list("hdrl", hdrl) };
    const auto moviList{ leftover_list("movi", movi) };
    leftover_append_u32(avi, static_cast<std::uint32_t>(4U + hdrlList.size() + moviList.size()));
    leftover_append_fourcc(avi, "AVI ");
    avi.insert(avi.end(), hdrlList.begin(), hdrlList.end());
    avi.insert(avi.end(), moviList.begin(), moviList.end());
    return avi;
}

void be16(std::vector<BYTE> &out, const std::uint16_t value)
{
    out.push_back(static_cast<BYTE>((value >> 8) & 0xFFU));
    out.push_back(static_cast<BYTE>(value & 0xFFU));
}

void be32(std::vector<BYTE> &out, const std::uint32_t value)
{
    out.push_back(static_cast<BYTE>((value >> 24) & 0xFFU));
    out.push_back(static_cast<BYTE>((value >> 16) & 0xFFU));
    out.push_back(static_cast<BYTE>((value >> 8) & 0xFFU));
    out.push_back(static_cast<BYTE>(value & 0xFFU));
}

void mp4_box(std::vector<BYTE> &out, const char *type, const std::vector<BYTE> &payload)
{
    be32(out, static_cast<std::uint32_t>(payload.size() + 8U));
    out.push_back(static_cast<BYTE>(type[0]));
    out.push_back(static_cast<BYTE>(type[1]));
    out.push_back(static_cast<BYTE>(type[2]));
    out.push_back(static_cast<BYTE>(type[3]));
    out.insert(out.end(), payload.begin(), payload.end());
}

std::vector<BYTE> make_h264_mp4(const bool withCtts)
{
    const std::vector<BYTE> sample{ h264_packet(true) };
    const std::vector<BYTE> avcc{ make_avcc() };

    std::vector<BYTE> avcC;
    mp4_box(avcC, "avcC", avcc);

    std::vector<BYTE> avc1(78U, 0);
    avc1[6U] = 0;
    avc1[7U] = 1;
    avc1[24U] = 0;
    avc1[25U] = 64;
    avc1[26U] = 0;
    avc1[27U] = 64;
    avc1[28U] = 0x00;
    avc1[29U] = 0x48;
    avc1[32U] = 0x00;
    avc1[33U] = 0x48;
    avc1[40U] = 0;
    avc1[41U] = 1;
    avc1[74U] = 0;
    avc1[75U] = 24;
    avc1[76U] = 0xFF;
    avc1[77U] = 0xFF;
    avc1.insert(avc1.end(), avcC.begin(), avcC.end());

    std::vector<BYTE> stsd;
    be32(stsd, 0);
    be32(stsd, 1);
    mp4_box(stsd, "avc1", avc1);

    std::vector<BYTE> stts;
    be32(stts, 0);
    be32(stts, 1);
    be32(stts, 1);
    be32(stts, 1000);

    std::vector<BYTE> stsc;
    be32(stsc, 0);
    be32(stsc, 1);
    be32(stsc, 1);
    be32(stsc, 1);
    be32(stsc, 1);

    std::vector<BYTE> stsz;
    be32(stsz, 0);
    be32(stsz, 0);
    be32(stsz, 1);
    be32(stsz, static_cast<std::uint32_t>(sample.size()));

    std::vector<BYTE> stco;
    be32(stco, 0);
    be32(stco, 1);
    be32(stco, 0);

    std::vector<BYTE> stbl;
    mp4_box(stbl, "stsd", stsd);
    mp4_box(stbl, "stts", stts);
    mp4_box(stbl, "stsc", stsc);
    mp4_box(stbl, "stsz", stsz);
    mp4_box(stbl, "stco", stco);
    if (withCtts)
    {
        std::vector<BYTE> ctts;
        be32(ctts, 0);
        be32(ctts, 1);
        be32(ctts, 1);
        be32(ctts, 40);
        mp4_box(stbl, "ctts", ctts);
    }

    std::vector<BYTE> dref;
    be32(dref, 0);
    be32(dref, 1);
    std::vector<BYTE> url;
    be32(url, 1);
    mp4_box(dref, "url ", url);
    std::vector<BYTE> dinf;
    mp4_box(dinf, "dref", dref);

    std::vector<BYTE> vmhd(12U, 0);
    vmhd[3U] = 1;

    std::vector<BYTE> minf;
    mp4_box(minf, "vmhd", vmhd);
    mp4_box(minf, "dinf", dinf);
    const std::size_t stcoBoxAt{ stbl.size() };
    mp4_box(minf, "stbl", stbl);

    std::vector<BYTE> mdhd(24U, 0);
    mdhd[14U] = 0x03;
    mdhd[15U] = 0xE8;
    mdhd[18U] = 0x03;
    mdhd[19U] = 0xE8;
    mdhd[20U] = 0x55;
    mdhd[21U] = 0xC4;

    std::vector<BYTE> hdlr(25U, 0);
    hdlr[8U] = 'v';
    hdlr[9U] = 'i';
    hdlr[10U] = 'd';
    hdlr[11U] = 'e';

    std::vector<BYTE> mdia;
    mp4_box(mdia, "mdhd", mdhd);
    mp4_box(mdia, "hdlr", hdlr);
    mp4_box(mdia, "minf", minf);

    std::vector<BYTE> tkhd(84U, 0);
    tkhd[3U] = 7;
    tkhd[12U] = 1;
    tkhd[22U] = 0x03;
    tkhd[23U] = 0xE8;
    tkhd[40U] = 0x00;
    tkhd[41U] = 0x01;
    tkhd[56U] = 0x00;
    tkhd[57U] = 0x01;
    tkhd[72U] = 0x40;
    tkhd[76U] = 0;
    tkhd[77U] = 64;
    tkhd[80U] = 0;
    tkhd[81U] = 64;

    std::vector<BYTE> trak;
    mp4_box(trak, "tkhd", tkhd);
    mp4_box(trak, "mdia", mdia);

    std::vector<BYTE> mvhd(100U, 0);
    mvhd[14U] = 0x03;
    mvhd[15U] = 0xE8;
    mvhd[18U] = 0x03;
    mvhd[19U] = 0xE8;
    mvhd[20U] = 0x00;
    mvhd[21U] = 0x01;
    mvhd[36U] = 0x00;
    mvhd[37U] = 0x01;
    mvhd[52U] = 0x00;
    mvhd[53U] = 0x01;
    mvhd[68U] = 0x40;
    mvhd[96U] = 2;

    std::vector<BYTE> moovPayload;
    mp4_box(moovPayload, "mvhd", mvhd);
    mp4_box(moovPayload, "trak", trak);
    std::vector<BYTE> moov;
    mp4_box(moov, "moov", moovPayload);

    std::vector<BYTE> ftyp;
    ftyp.insert(ftyp.end(), { 'i', 's', 'o', 'm' });
    be32(ftyp, 0x200);
    ftyp.insert(ftyp.end(), { 'i', 's', 'o', 'm', 'i', 's', 'o', '2', 'a', 'v', 'c', '1', 'm', 'p', '4', '1' });
    std::vector<BYTE> ftypBox;
    mp4_box(ftypBox, "ftyp", ftyp);

    std::vector<BYTE> mdatBox;
    mp4_box(mdatBox, "mdat", sample);

    const std::uint32_t chunkOffset{ static_cast<std::uint32_t>(ftypBox.size() + 8U) };
    std::size_t stcoPayload{ 0U };
    for (std::size_t i{ 0U }; (i + 8U) < moov.size(); ++i)
    {
        if ((moov[i] == 's') && (moov[i + 1U] == 't') && (moov[i + 2U] == 'c') && (moov[i + 3U] == 'o'))
        {
            stcoPayload = i + 4U;
            break;
        }
    }
    if ((stcoPayload + 12U) <= moov.size())
    {
        moov[stcoPayload + 8U] = static_cast<BYTE>((chunkOffset >> 24) & 0xFFU);
        moov[stcoPayload + 9U] = static_cast<BYTE>((chunkOffset >> 16) & 0xFFU);
        moov[stcoPayload + 10U] = static_cast<BYTE>((chunkOffset >> 8) & 0xFFU);
        moov[stcoPayload + 11U] = static_cast<BYTE>(chunkOffset & 0xFFU);
    }
    (void)stcoBoxAt;

    std::vector<BYTE> out{ ftypBox };
    out.insert(out.end(), mdatBox.begin(), mdatBox.end());
    out.insert(out.end(), moov.begin(), moov.end());
    return out;
}

std::vector<BYTE> make_h264_mp4_trak(const std::uint32_t trackId, const std::uint16_t width, const std::uint16_t height,
                                     const std::uint32_t sampleCount, const std::uint32_t sampleSize)
{
    const std::vector<BYTE> avcc{ make_avcc() };
    std::vector<BYTE> avcC;
    mp4_box(avcC, "avcC", avcc);

    std::vector<BYTE> avc1(78U, 0);
    avc1[6U] = 0;
    avc1[7U] = 1;
    avc1[24U] = static_cast<BYTE>((width >> 8) & 0xFFU);
    avc1[25U] = static_cast<BYTE>(width & 0xFFU);
    avc1[26U] = static_cast<BYTE>((height >> 8) & 0xFFU);
    avc1[27U] = static_cast<BYTE>(height & 0xFFU);
    avc1[28U] = 0x00;
    avc1[29U] = 0x48;
    avc1[32U] = 0x00;
    avc1[33U] = 0x48;
    avc1[40U] = 0;
    avc1[41U] = 1;
    avc1[74U] = 0;
    avc1[75U] = 24;
    avc1[76U] = 0xFF;
    avc1[77U] = 0xFF;
    avc1.insert(avc1.end(), avcC.begin(), avcC.end());

    std::vector<BYTE> stsd;
    be32(stsd, 0);
    be32(stsd, 1);
    mp4_box(stsd, "avc1", avc1);

    std::vector<BYTE> stts;
    be32(stts, 0);
    be32(stts, 1);
    be32(stts, sampleCount);
    be32(stts, 1000);

    std::vector<BYTE> stsc;
    be32(stsc, 0);
    be32(stsc, 1);
    be32(stsc, 1);
    be32(stsc, sampleCount);
    be32(stsc, 1);

    std::vector<BYTE> stsz;
    be32(stsz, 0);
    be32(stsz, 0);
    be32(stsz, sampleCount);
    for (std::uint32_t index{ 0U }; index < sampleCount; ++index)
    {
        be32(stsz, sampleSize);
    }

    std::vector<BYTE> stco;
    be32(stco, 0);
    be32(stco, 1);
    be32(stco, 0);

    std::vector<BYTE> stbl;
    mp4_box(stbl, "stsd", stsd);
    mp4_box(stbl, "stts", stts);
    mp4_box(stbl, "stsc", stsc);
    mp4_box(stbl, "stsz", stsz);
    mp4_box(stbl, "stco", stco);

    std::vector<BYTE> dref;
    be32(dref, 0);
    be32(dref, 1);
    std::vector<BYTE> url;
    be32(url, 1);
    mp4_box(dref, "url ", url);
    std::vector<BYTE> dinf;
    mp4_box(dinf, "dref", dref);

    std::vector<BYTE> vmhd(12U, 0);
    vmhd[3U] = 1;

    std::vector<BYTE> minf;
    mp4_box(minf, "vmhd", vmhd);
    mp4_box(minf, "dinf", dinf);
    mp4_box(minf, "stbl", stbl);

    const std::uint32_t duration{ sampleCount * 1000U };
    std::vector<BYTE> mdhd(24U, 0);
    mdhd[14U] = 0x03;
    mdhd[15U] = 0xE8;
    mdhd[16U] = static_cast<BYTE>((duration >> 24) & 0xFFU);
    mdhd[17U] = static_cast<BYTE>((duration >> 16) & 0xFFU);
    mdhd[18U] = static_cast<BYTE>((duration >> 8) & 0xFFU);
    mdhd[19U] = static_cast<BYTE>(duration & 0xFFU);
    mdhd[20U] = 0x55;
    mdhd[21U] = 0xC4;

    std::vector<BYTE> hdlr(25U, 0);
    hdlr[8U] = 'v';
    hdlr[9U] = 'i';
    hdlr[10U] = 'd';
    hdlr[11U] = 'e';

    std::vector<BYTE> mdia;
    mp4_box(mdia, "mdhd", mdhd);
    mp4_box(mdia, "hdlr", hdlr);
    mp4_box(mdia, "minf", minf);

    std::vector<BYTE> tkhd(84U, 0);
    tkhd[3U] = 7;
    tkhd[12U] = static_cast<BYTE>((trackId >> 24) & 0xFFU);
    tkhd[13U] = static_cast<BYTE>((trackId >> 16) & 0xFFU);
    tkhd[14U] = static_cast<BYTE>((trackId >> 8) & 0xFFU);
    tkhd[15U] = static_cast<BYTE>(trackId & 0xFFU);
    tkhd[22U] = static_cast<BYTE>((duration >> 8) & 0xFFU);
    tkhd[23U] = static_cast<BYTE>(duration & 0xFFU);
    tkhd[40U] = 0x00;
    tkhd[41U] = 0x01;
    tkhd[56U] = 0x00;
    tkhd[57U] = 0x01;
    tkhd[74U] = static_cast<BYTE>((width >> 8) & 0xFFU);
    tkhd[75U] = static_cast<BYTE>(width & 0xFFU);
    tkhd[78U] = static_cast<BYTE>((height >> 8) & 0xFFU);
    tkhd[79U] = static_cast<BYTE>(height & 0xFFU);

    std::vector<BYTE> trak;
    mp4_box(trak, "tkhd", tkhd);
    mp4_box(trak, "mdia", mdia);
    return trak;
}

void patch_mp4_stco(std::vector<BYTE> &moov, const std::vector<std::uint32_t> &offsets)
{
    std::size_t found{ 0U };
    for (std::size_t i{ 4U }; (i + 16U) <= moov.size(); ++i)
    {
        if ((moov[i] == 's') && (moov[i + 1U] == 't') && (moov[i + 2U] == 'c') && (moov[i + 3U] == 'o') &&
            (found < offsets.size()))
        {
            const std::uint32_t boxSize{ (static_cast<std::uint32_t>(moov[i - 4U]) << 24) |
                                         (static_cast<std::uint32_t>(moov[i - 3U]) << 16) |
                                         (static_cast<std::uint32_t>(moov[i - 2U]) << 8) |
                                         static_cast<std::uint32_t>(moov[i - 1U]) };
            if ((boxSize < 16U) || ((i - 4U + boxSize) > moov.size()))
            {
                continue;
            }
            const std::uint32_t chunkOffset{ offsets[found] };
            moov[i + 12U] = static_cast<BYTE>((chunkOffset >> 24) & 0xFFU);
            moov[i + 13U] = static_cast<BYTE>((chunkOffset >> 16) & 0xFFU);
            moov[i + 14U] = static_cast<BYTE>((chunkOffset >> 8) & 0xFFU);
            moov[i + 15U] = static_cast<BYTE>(chunkOffset & 0xFFU);
            ++found;
        }
    }
}

std::vector<BYTE> make_h264_mp4_skip_one_frame()
{
    const std::vector<BYTE> sample{ h264_packet(true) };
    const std::uint32_t sampleSize{ static_cast<std::uint32_t>(sample.size()) };
    const std::vector<BYTE> coverTrak{ make_h264_mp4_trak(1U, 128, 128, 1U, sampleSize) };
    const std::vector<BYTE> mainTrak{ make_h264_mp4_trak(2U, 64, 64, 2U, sampleSize) };

    std::vector<BYTE> mvhd(100U, 0);
    mvhd[14U] = 0x03;
    mvhd[15U] = 0xE8;
    mvhd[18U] = 0x07;
    mvhd[19U] = 0xD0;
    mvhd[20U] = 0x00;
    mvhd[21U] = 0x01;
    mvhd[36U] = 0x00;
    mvhd[37U] = 0x01;
    mvhd[52U] = 0x00;
    mvhd[53U] = 0x01;
    mvhd[68U] = 0x40;
    mvhd[96U] = 3;

    std::vector<BYTE> moovPayload;
    mp4_box(moovPayload, "mvhd", mvhd);
    mp4_box(moovPayload, "trak", coverTrak);
    mp4_box(moovPayload, "trak", mainTrak);
    std::vector<BYTE> moov;
    mp4_box(moov, "moov", moovPayload);

    std::vector<BYTE> ftyp;
    ftyp.insert(ftyp.end(), { 'i', 's', 'o', 'm' });
    be32(ftyp, 0x200);
    ftyp.insert(ftyp.end(), { 'i', 's', 'o', 'm', 'i', 's', 'o', '2', 'a', 'v', 'c', '1', 'm', 'p', '4', '1' });
    std::vector<BYTE> ftypBox;
    mp4_box(ftypBox, "ftyp", ftyp);

    std::vector<BYTE> mdatPayload{ sample };
    mdatPayload.insert(mdatPayload.end(), sample.begin(), sample.end());
    mdatPayload.insert(mdatPayload.end(), sample.begin(), sample.end());
    std::vector<BYTE> mdatBox;
    mp4_box(mdatBox, "mdat", mdatPayload);

    const std::uint32_t coverOffset{ static_cast<std::uint32_t>(ftypBox.size() + 8U) };
    const std::uint32_t mainOffset{ coverOffset + sampleSize };
    patch_mp4_stco(moov, { coverOffset, mainOffset });

    std::vector<BYTE> out{ ftypBox };
    out.insert(out.end(), mdatBox.begin(), mdatBox.end());
    out.insert(out.end(), moov.begin(), moov.end());
    return out;
}

std::vector<BYTE> make_movtext_mp4()
{
    const std::vector<BYTE> sample{ 0x00, 0x05, 'H', 'e', 'l', 'l', 'o' };

    std::vector<BYTE> tx3g(38U, 0);
    tx3g[6U] = 0;
    tx3g[7U] = 1;
    std::vector<BYTE> stsd;
    be32(stsd, 0);
    be32(stsd, 1);
    mp4_box(stsd, "tx3g", tx3g);

    std::vector<BYTE> stts;
    be32(stts, 0);
    be32(stts, 1);
    be32(stts, 1);
    be32(stts, 1000);
    std::vector<BYTE> stsc;
    be32(stsc, 0);
    be32(stsc, 1);
    be32(stsc, 1);
    be32(stsc, 1);
    be32(stsc, 1);
    std::vector<BYTE> stsz;
    be32(stsz, 0);
    be32(stsz, 0);
    be32(stsz, 1);
    be32(stsz, static_cast<std::uint32_t>(sample.size()));
    std::vector<BYTE> stco;
    be32(stco, 0);
    be32(stco, 1);
    be32(stco, 0);

    std::vector<BYTE> stbl;
    mp4_box(stbl, "stsd", stsd);
    mp4_box(stbl, "stts", stts);
    mp4_box(stbl, "stsc", stsc);
    mp4_box(stbl, "stsz", stsz);
    mp4_box(stbl, "stco", stco);

    std::vector<BYTE> dref;
    be32(dref, 0);
    be32(dref, 1);
    std::vector<BYTE> url;
    be32(url, 1);
    mp4_box(dref, "url ", url);
    std::vector<BYTE> dinf;
    mp4_box(dinf, "dref", dref);
    std::vector<BYTE> nmhd(4U, 0);
    std::vector<BYTE> minf;
    mp4_box(minf, "nmhd", nmhd);
    mp4_box(minf, "dinf", dinf);
    mp4_box(minf, "stbl", stbl);

    std::vector<BYTE> mdhd(24U, 0);
    mdhd[14U] = 0x03;
    mdhd[15U] = 0xE8;
    mdhd[18U] = 0x03;
    mdhd[19U] = 0xE8;
    std::vector<BYTE> hdlr(25U, 0);
    hdlr[8U] = 't';
    hdlr[9U] = 'e';
    hdlr[10U] = 'x';
    hdlr[11U] = 't';
    std::vector<BYTE> mdia;
    mp4_box(mdia, "mdhd", mdhd);
    mp4_box(mdia, "hdlr", hdlr);
    mp4_box(mdia, "minf", minf);

    std::vector<BYTE> tkhd(84U, 0);
    tkhd[3U] = 7;
    tkhd[12U] = 1;
    tkhd[22U] = 0x03;
    tkhd[23U] = 0xE8;
    std::vector<BYTE> trak;
    mp4_box(trak, "tkhd", tkhd);
    mp4_box(trak, "mdia", mdia);

    std::vector<BYTE> mvhd(100U, 0);
    mvhd[14U] = 0x03;
    mvhd[15U] = 0xE8;
    mvhd[18U] = 0x03;
    mvhd[19U] = 0xE8;
    mvhd[96U] = 2;
    std::vector<BYTE> moovPayload;
    mp4_box(moovPayload, "mvhd", mvhd);
    mp4_box(moovPayload, "trak", trak);
    std::vector<BYTE> moov;
    mp4_box(moov, "moov", moovPayload);

    std::vector<BYTE> ftyp;
    ftyp.insert(ftyp.end(), { 'i', 's', 'o', 'm' });
    be32(ftyp, 0x200);
    ftyp.insert(ftyp.end(), { 'i', 's', 'o', 'm' });
    std::vector<BYTE> ftypBox;
    mp4_box(ftypBox, "ftyp", ftyp);
    std::vector<BYTE> mdatBox;
    mp4_box(mdatBox, "mdat", sample);
    const std::uint32_t chunkOffset{ static_cast<std::uint32_t>(ftypBox.size() + 8U) };
    for (std::size_t i{ 0U }; (i + 8U) < moov.size(); ++i)
    {
        if ((moov[i] == 's') && (moov[i + 1U] == 't') && (moov[i + 2U] == 'c') && (moov[i + 3U] == 'o'))
        {
            moov[i + 12U] = static_cast<BYTE>((chunkOffset >> 24) & 0xFFU);
            moov[i + 13U] = static_cast<BYTE>((chunkOffset >> 16) & 0xFFU);
            moov[i + 14U] = static_cast<BYTE>((chunkOffset >> 8) & 0xFFU);
            moov[i + 15U] = static_cast<BYTE>(chunkOffset & 0xFFU);
            break;
        }
    }
    std::vector<BYTE> out{ ftypBox };
    out.insert(out.end(), mdatBox.begin(), mdatBox.end());
    out.insert(out.end(), moov.begin(), moov.end());
    return out;
}

std::vector<BYTE> make_two_program_ts()
{
    std::vector<BYTE> out;
    std::uint8_t ccPat{ 0 };
    std::uint8_t ccPmt1{ 0 };
    std::uint8_t ccPmt2{ 0 };
    std::uint8_t ccVid{ 0 };
    std::uint8_t ccAud1{ 0 };
    std::uint8_t ccAud2{ 0 };

    std::vector<BYTE> pat{ 0x00, 0x00, 0xB0, 0x11, 0x00, 0x01, 0xC1, 0x00, 0x00, 0x00, 0x01, 0xE1, 0x00, 0x00, 0x02,
                           0xE2, 0x00 };
    append_crc(pat);
    pat.resize(184U, 0xFF);
    ts_packet(out, 0, true, ccPat, pat.data(), 184);

    std::vector<BYTE> pmt1{ 0x00, 0x02, 0xB0, 0x17, 0x00, 0x01, 0xC1, 0x00, 0x00, 0xF0, 0x00, 0xF0, 0x00, 0x1B, 0xF0,
                            0x00, 0xF0, 0x00, 0x04, 0xE1, 0x01, 0xF0, 0x00 };
    append_crc(pmt1);
    pmt1.resize(184U, 0xFF);
    ts_packet(out, 0x100, true, ccPmt1, pmt1.data(), 184);

    std::vector<BYTE> pmt2{ 0x00, 0x02, 0xB0, 0x12, 0x00, 0x02, 0xC1, 0x00, 0x00, 0xE2, 0x01, 0xF0, 0x00, 0x04, 0xE2,
                            0x01, 0xF0, 0x00 };
    append_crc(pmt2);
    pmt2.resize(184U, 0xFF);
    ts_packet(out, 0x200, true, ccPmt2, pmt2.data(), 184);

    const BYTE sps[]{ 0x00, 0x00, 0x00, 0x01, 0x67, 0x42, 0xC0, 0x1E, 0xD9, 0x00, 0xF0, 0x11, 0x7E, 0xF0,
                      0x11, 0x00, 0x00, 0x03, 0x00, 0x01, 0x00, 0x00, 0x03, 0x00, 0x32, 0x0F, 0x18, 0x31, 0x96 };
    const BYTE pps[]{ 0x00, 0x00, 0x00, 0x01, 0x68, 0xCE, 0x3C, 0x80 };
    const BYTE idr[]{ 0x00, 0x00, 0x00, 0x01, 0x65, 0x88, 0x84, 0x00, 0x0A, 0xFF, 0xFE, 0xF6, 0xF0, 0xFE };
    std::vector<BYTE> pes;
    pes.insert(pes.end(), { 0x00, 0x00, 0x01, 0xE0, 0x00, 0x00, 0x80, 0x80, 0x05, 0x21, 0x00, 0x01, 0x00, 0x01 });
    pes.insert(pes.end(), sps, sps + sizeof(sps));
    pes.insert(pes.end(), pps, pps + sizeof(pps));
    pes.insert(pes.end(), idr, idr + sizeof(idr));
    pes.resize(184U, 0xFF);
    ts_packet(out, 0x1000, true, ccVid, pes.data(), 184);

    const std::vector<BYTE> aud1{ make_audio_pes(0xC0, 4) };
    const std::vector<BYTE> aud2{ make_audio_pes(0xC0, 4) };
    ts_payload(out, 0x101, ccAud1, aud1);
    ts_payload(out, 0x201, ccAud2, aud2);
    for (int i{ 0 }; i < 8; ++i)
    {
        ts_packet(out, 0, true, ccPat, pat.data(), 184);
        ts_packet(out, 0x100, true, ccPmt1, pmt1.data(), 184);
        ts_packet(out, 0x200, true, ccPmt2, pmt2.data(), 184);
        ts_packet(out, 0x1000, true, ccVid, pes.data(), 184);
        ts_payload(out, 0x101, ccAud1, aud1);
        ts_payload(out, 0x201, ccAud2, aud2);
    }
    return out;
}

std::vector<BYTE> make_ads_planar()
{
    std::vector<BYTE> out(40U, 0);
    out[0U] = 'S';
    out[1U] = 'S';
    out[2U] = 'h';
    out[3U] = 'd';
    out[8U] = 1;
    out[12U] = 0x80;
    out[13U] = 0xBB;
    out[16U] = 2;
    out[20U] = 4;
    out[32U] = 'S';
    out[33U] = 'S';
    out[34U] = 'b';
    out[35U] = 'd';
    out[36U] = 8;
    out.insert(out.end(), { 0x11, 0x21, 0x12, 0x22, 0x13, 0x23, 0x14, 0x24 });
    return out;
}

std::uint8_t flac_crc8_local(const BYTE *data, const std::size_t size)
{
    std::uint8_t crc{ 0 };
    for (std::size_t i{ 0U }; i < size; ++i)
    {
        crc ^= data[i];
        for (int bit{ 0 }; bit < 8; ++bit)
        {
            crc = (crc & 0x80U) ? static_cast<std::uint8_t>((crc << 1) ^ 0x07U) : static_cast<std::uint8_t>(crc << 1);
        }
    }
    return crc;
}

std::uint16_t flac_crc16_local(const BYTE *data, const std::size_t size)
{
    std::uint16_t crc{ 0 };
    for (std::size_t i{ 0U }; i < size; ++i)
    {
        crc ^= static_cast<std::uint16_t>(data[i]) << 8;
        for (int bit{ 0 }; bit < 8; ++bit)
        {
            crc = (crc & 0x8000U) ? static_cast<std::uint16_t>((crc << 1) ^ 0x8005U) : static_cast<std::uint16_t>(crc << 1);
        }
    }
    return crc;
}

std::vector<BYTE> make_flac_cuesheet()
{
    std::vector<BYTE> info(34U, 0);
    info[0U] = 0;
    info[1U] = 192;
    info[2U] = 0;
    info[3U] = 192;
    info[10U] = 0x0B;
    info[11U] = 0xB8;
    info[12U] = 0x02;
    info[13U] = 0xF0;
    info[17U] = 192;

    const char cue[]{ "TITLE \"Album\"\nFILE \"a.flac\" WAVE\n  TRACK 01 AUDIO\n    TITLE \"Song\"\n    INDEX 01 00:00:00\n" };
    const std::string comment{ std::string("CUESHEET=") + cue };
    std::vector<BYTE> vorbis;
    leftover_append_u32(vorbis, 4);
    vorbis.insert(vorbis.end(), { 'u', 'n', 'i', 't' });
    leftover_append_u32(vorbis, 1);
    leftover_append_u32(vorbis, static_cast<std::uint32_t>(comment.size()));
    vorbis.insert(vorbis.end(), comment.begin(), comment.end());

    std::vector<BYTE> out{ 'f', 'L', 'a', 'C' };
    out.push_back(0x00);
    out.push_back(0x00);
    out.push_back(0x00);
    out.push_back(34);
    out.insert(out.end(), info.begin(), info.end());
    out.push_back(0x84);
    out.push_back(static_cast<BYTE>((vorbis.size() >> 16) & 0xFFU));
    out.push_back(static_cast<BYTE>((vorbis.size() >> 8) & 0xFFU));
    out.push_back(static_cast<BYTE>(vorbis.size() & 0xFFU));
    out.insert(out.end(), vorbis.begin(), vorbis.end());

    BitWriter header;
    header.write(0x3FFE, 14);
    header.write(0, 1);
    header.write(0, 1);
    header.write(1, 4);
    header.write(0xA, 4);
    header.write(1, 4);
    header.write(4, 3);
    header.write(0, 1);
    header.write(0, 8);
    header.pad();
    std::vector<BYTE> frame{ header.bytes() };
    frame.push_back(flac_crc8_local(frame.data(), frame.size()));
    BitWriter body;
    for (int ch{ 0 }; ch < 2; ++ch)
    {
        body.write(0, 1);
        body.write(0, 6);
        body.write(0, 1);
        body.write(0, 16);
    }
    body.pad();
    frame.insert(frame.end(), body.bytes().begin(), body.bytes().end());
    const std::uint16_t crc{ flac_crc16_local(frame.data(), frame.size()) };
    frame.push_back(static_cast<BYTE>(crc >> 8));
    frame.push_back(static_cast<BYTE>(crc & 0xFFU));
    out.insert(out.end(), frame.begin(), frame.end());
    return out;
}

std::vector<BYTE> make_vvc_avi()
{
    std::vector<BYTE> avi{ make_hevc_avi() };
    for (std::size_t i{ 0U }; (i + 4U) <= avi.size(); ++i)
    {
        if ((avi[i] == 'H') && (avi[i + 1U] == 'E') && (avi[i + 2U] == 'V') && (avi[i + 3U] == 'C'))
        {
            avi[i] = 'V';
            avi[i + 1U] = 'V';
            avi[i + 2U] = 'C';
            avi[i + 3U] = '1';
        }
    }
    return avi;
}

std::vector<BYTE> make_raw_h264()
{
    std::vector<BYTE> out{ make_annexb_extra() };
    out.insert(out.end(), { 0x00, 0x00, 0x00, 0x01 });
    out.insert(out.end(), kH264Idr.begin(), kH264Idr.end());
    return out;
}

std::vector<BYTE> make_mkv_header()
{
    std::vector<BYTE> ebml;
    ebml_uint(ebml, 0x4286U, 1, 1);
    ebml_uint(ebml, 0x42F7U, 1, 1);
    ebml_uint(ebml, 0x42F2U, 4, 1);
    ebml_uint(ebml, 0x42F3U, 8, 1);
    const BYTE doc[]{ 'm', 'a', 't', 'r', 'o', 's', 'k', 'a' };
    ebml_bin(ebml, 0x4282U, doc, sizeof(doc));
    ebml_uint(ebml, 0x4287U, 4, 1);
    ebml_uint(ebml, 0x4285U, 2, 1);
    return ebml;
}

std::vector<BYTE> wrap_mkv(const std::vector<BYTE> &info, const std::vector<BYTE> &tracks,
                           const std::vector<BYTE> &cluster, const std::vector<BYTE> *chapters,
                           const std::vector<BYTE> *tags);

std::vector<BYTE> wrap_mkv(const std::vector<BYTE> &info, const std::vector<BYTE> &tracks,
                           const std::vector<BYTE> &cluster)
{
    return wrap_mkv(info, tracks, cluster, nullptr, nullptr);
}

std::vector<BYTE> wrap_mkv(const std::vector<BYTE> &info, const std::vector<BYTE> &tracks,
                           const std::vector<BYTE> &cluster, const std::vector<BYTE> *chapters)
{
    return wrap_mkv(info, tracks, cluster, chapters, nullptr);
}

std::vector<BYTE> wrap_mkv(const std::vector<BYTE> &info, const std::vector<BYTE> &tracks,
                           const std::vector<BYTE> &cluster, const std::vector<BYTE> *chapters,
                           const std::vector<BYTE> *tags)
{
    std::vector<BYTE> segment;
    ebml_master(segment, 0x1549A966U, info);
    ebml_master(segment, 0x1654AE6BU, tracks);
    if (chapters != nullptr)
    {
        ebml_master(segment, 0x1043A770U, *chapters);
    }
    if (tags != nullptr)
    {
        ebml_master(segment, 0x1254C367U, *tags);
    }
    ebml_master(segment, 0x1F43B675U, cluster);

    std::vector<BYTE> out;
    const std::vector<BYTE> ebml{ make_mkv_header() };
    ebml_master(out, 0x1A45DFA3U, ebml);
    ebml_id(out, 0x18538067U);
    out.push_back(0x01);
    out.push_back(0xFF);
    out.push_back(0xFF);
    out.push_back(0xFF);
    out.push_back(0xFF);
    out.push_back(0xFF);
    out.push_back(0xFF);
    out.push_back(0xFF);
    out.insert(out.end(), segment.begin(), segment.end());
    return out;
}

std::vector<BYTE> make_h264_track(const std::uint64_t number, const std::uint64_t width, const std::uint64_t height,
                                  const bool flagDefault)
{
    const std::vector<BYTE> extra{ make_avcc() };
    std::vector<BYTE> video;
    ebml_uint(video, 0xB0U, width, 1);
    ebml_uint(video, 0xBAU, height, 1);

    std::vector<BYTE> entry;
    ebml_uint(entry, 0xD7U, number, 1);
    ebml_uint(entry, 0x73C5U, number, 1);
    ebml_uint(entry, 0x83U, 1, 1);
    ebml_uint(entry, 0x88U, flagDefault ? 1 : 0, 1);
    const BYTE codec[]{ 'V', '_', 'M', 'P', 'E', 'G', '4', '/', 'I', 'S', 'O', '/', 'A', 'V', 'C' };
    ebml_bin(entry, 0x86U, codec, sizeof(codec));
    ebml_bin(entry, 0x63A2U, extra.data(), extra.size());
    ebml_master(entry, 0xE0U, video);
    return entry;
}

std::vector<BYTE> make_two_video_mkv()
{
    std::vector<BYTE> info;
    ebml_uint(info, 0x2AD7B1U, 1000000, 3);

    std::vector<BYTE> tracks;
    const std::vector<BYTE> smallTrack{ make_h264_track(1, 16, 16, true) };
    const std::vector<BYTE> largeTrack{ make_h264_track(2, 32, 32, false) };
    ebml_master(tracks, 0xAEU, smallTrack);
    ebml_master(tracks, 0xAEU, largeTrack);

    const std::vector<BYTE> packet{ h264_packet(true) };
    std::vector<BYTE> block;
    block.push_back(0x81);
    block.push_back(0);
    block.push_back(0);
    block.push_back(0x80);
    block.insert(block.end(), packet.begin(), packet.end());

    std::vector<BYTE> cluster;
    ebml_uint(cluster, 0xE7U, 0, 1);
    ebml_bin(cluster, 0xA3U, block.data(), block.size());
    return wrap_mkv(info, tracks, cluster);
}

std::vector<BYTE> make_vc1_avi()
{
    std::vector<BYTE> avi{ make_hevc_avi() };
    for (std::size_t i{ 0U }; (i + 4U) <= avi.size(); ++i)
    {
        if ((avi[i] == 'H') && (avi[i + 1U] == 'E') && (avi[i + 2U] == 'V') && (avi[i + 3U] == 'C'))
        {
            avi[i] = 'W';
            avi[i + 1U] = 'V';
            avi[i + 2U] = 'C';
            avi[i + 3U] = '1';
        }
    }
    return avi;
}

std::vector<BYTE> make_h264_mp4_rotated()
{
    std::vector<BYTE> mp4{ make_h264_mp4(false) };
    for (std::size_t i{ 0U }; (i + 84U) <= mp4.size(); ++i)
    {
        if ((mp4[i] == 't') && (mp4[i + 1U] == 'k') && (mp4[i + 2U] == 'h') && (mp4[i + 3U] == 'd'))
        {
            const std::size_t matrix{ i + 4U + 40U };
            mp4[matrix + 0U] = 0;
            mp4[matrix + 1U] = 0;
            mp4[matrix + 2U] = 0;
            mp4[matrix + 3U] = 0;
            mp4[matrix + 4U] = 0x00;
            mp4[matrix + 5U] = 0x01;
            mp4[matrix + 6U] = 0x00;
            mp4[matrix + 7U] = 0x00;
            mp4[matrix + 8U] = 0;
            mp4[matrix + 9U] = 0;
            mp4[matrix + 10U] = 0;
            mp4[matrix + 11U] = 0;
            mp4[matrix + 12U] = 0xFF;
            mp4[matrix + 13U] = 0xFF;
            mp4[matrix + 14U] = 0x00;
            mp4[matrix + 15U] = 0x00;
            mp4[matrix + 16U] = 0;
            mp4[matrix + 17U] = 0;
            mp4[matrix + 18U] = 0;
            mp4[matrix + 19U] = 0;
            mp4[matrix + 20U] = 0;
            mp4[matrix + 21U] = 0;
            mp4[matrix + 22U] = 0;
            mp4[matrix + 23U] = 0;
            mp4[matrix + 24U] = 0;
            mp4[matrix + 25U] = 0;
            mp4[matrix + 26U] = 0;
            mp4[matrix + 27U] = 0;
            mp4[matrix + 28U] = 0;
            mp4[matrix + 29U] = 0;
            mp4[matrix + 30U] = 0;
            mp4[matrix + 31U] = 0;
            mp4[matrix + 32U] = 0x40;
            mp4[matrix + 33U] = 0;
            mp4[matrix + 34U] = 0;
            mp4[matrix + 35U] = 0;
            break;
        }
    }
    return mp4;
}

void flac_be32(std::vector<BYTE> &out, const std::uint32_t value)
{
    out.push_back(static_cast<BYTE>((value >> 24) & 0xFFU));
    out.push_back(static_cast<BYTE>((value >> 16) & 0xFFU));
    out.push_back(static_cast<BYTE>((value >> 8) & 0xFFU));
    out.push_back(static_cast<BYTE>(value & 0xFFU));
}

std::vector<BYTE> make_flac_cover()
{
    std::vector<BYTE> out{ make_flac_cuesheet() };
    const std::vector<BYTE> png{
        137, 80, 78, 71, 13, 10, 26, 10, 0, 0, 0, 13, 73, 72, 68, 82, 0, 0, 0, 8, 0, 0, 0, 8, 8, 2, 0, 0, 0, 75, 109, 41,
        220, 0, 0, 0, 20, 73, 68, 65, 84, 120, 156, 99, 60, 161, 193, 197, 128, 13, 48, 97, 21, 29, 180, 18, 0, 201, 34, 1,
        10, 221, 92, 68, 4, 0, 0, 0, 0, 73, 69, 78, 68, 174, 66, 96, 130};

    std::vector<BYTE> picture;
    flac_be32(picture, 3);
    flac_be32(picture, 9);
    picture.insert(picture.end(), { 'i', 'm', 'a', 'g', 'e', '/', 'p', 'n', 'g' });
    flac_be32(picture, 0);
    flac_be32(picture, 8);
    flac_be32(picture, 8);
    flac_be32(picture, 24);
    flac_be32(picture, 0);
    flac_be32(picture, static_cast<std::uint32_t>(png.size()));
    picture.insert(picture.end(), png.begin(), png.end());

    for (std::size_t i{ 4U }; (i + 4U) <= out.size();)
    {
        const bool last{ (out[i] & 0x80U) != 0U };
        const std::size_t len{ (static_cast<std::size_t>(out[i + 1U]) << 16) |
                               (static_cast<std::size_t>(out[i + 2U]) << 8) | out[i + 3U] };
        if (last)
        {
            out[i] = static_cast<BYTE>(out[i] & 0x7FU);
            break;
        }
        i += 4U + len;
    }

    std::size_t frameAt{ out.size() };
    for (std::size_t i{ 4U }; (i + 1U) < out.size(); ++i)
    {
        if ((out[i] == 0xFF) && ((out[i + 1U] & 0xFCU) == 0xF8U))
        {
            frameAt = i;
            break;
        }
    }
    std::vector<BYTE> block;
    block.push_back(0x86);
    block.push_back(static_cast<BYTE>((picture.size() >> 16) & 0xFFU));
    block.push_back(static_cast<BYTE>((picture.size() >> 8) & 0xFFU));
    block.push_back(static_cast<BYTE>(picture.size() & 0xFFU));
    block.insert(block.end(), picture.begin(), picture.end());
    out.insert(out.begin() + static_cast<std::ptrdiff_t>(frameAt), block.begin(), block.end());
    return out;
}

std::vector<BYTE> make_edition_chapter(const std::uint64_t uid, const char *name)
{
    std::vector<BYTE> display;
    const std::size_t nameLen{ std::strlen(name) };
    ebml_bin(display, 0x85U, reinterpret_cast<const BYTE *>(name), nameLen);

    std::vector<BYTE> atom;
    ebml_uint(atom, 0x73C4U, uid, 1);
    ebml_uint(atom, 0x91U, 0, 1);
    ebml_master(atom, 0x80U, display);

    std::vector<BYTE> edition;
    ebml_uint(edition, 0x45BCU, uid, 1);
    ebml_master(edition, 0xB6U, atom);
    return edition;
}

std::vector<BYTE> make_mkv_editions()
{
    std::vector<BYTE> info;
    ebml_uint(info, 0x2AD7B1U, 1000000, 3);

    std::vector<BYTE> tracks;
    const std::vector<BYTE> video{ make_h264_track(1, 64, 64, true) };
    ebml_master(tracks, 0xAEU, video);

    std::vector<BYTE> chapters;
    const std::vector<BYTE> cutA{ make_edition_chapter(1, "CutA") };
    const std::vector<BYTE> cutB{ make_edition_chapter(2, "CutB") };
    ebml_master(chapters, 0x45B9U, cutA);
    ebml_master(chapters, 0x45B9U, cutB);

    const auto edition_title = [](const std::uint64_t uid, const char *title) {
        std::vector<BYTE> targets;
        ebml_uint(targets, 0x63C9U, uid, 1);
        std::vector<BYTE> simple;
        const BYTE name[]{ 'T', 'I', 'T', 'L', 'E' };
        ebml_bin(simple, 0x45A3U, name, sizeof(name));
        ebml_bin(simple, 0x4487U, reinterpret_cast<const BYTE *>(title), std::strlen(title));
        std::vector<BYTE> tag;
        ebml_master(tag, 0x63C0U, targets);
        ebml_master(tag, 0x67C8U, simple);
        return tag;
    };
    std::vector<BYTE> tags;
    const std::vector<BYTE> titleA{ edition_title(1, "CutA") };
    const std::vector<BYTE> titleB{ edition_title(2, "CutB") };
    ebml_master(tags, 0x7373U, titleA);
    ebml_master(tags, 0x7373U, titleB);

    const std::vector<BYTE> packet{ h264_packet(true) };
    std::vector<BYTE> block;
    block.push_back(0x81);
    block.push_back(0);
    block.push_back(0);
    block.push_back(0x80);
    block.insert(block.end(), packet.begin(), packet.end());
    std::vector<BYTE> cluster;
    ebml_uint(cluster, 0xE7U, 0, 1);
    ebml_bin(cluster, 0xA3U, block.data(), block.size());
    return wrap_mkv(info, tracks, cluster, &chapters, &tags);
}

std::vector<BYTE> make_mkv_two_chapters()
{
    std::vector<BYTE> info;
    ebml_uint(info, 0x2AD7B1U, 1000000, 3);

    std::vector<BYTE> tracks;
    const std::vector<BYTE> video{ make_h264_track(1, 64, 64, true) };
    ebml_master(tracks, 0xAEU, video);

    const auto chapter_atom = [](const std::uint64_t uid, const std::uint64_t timeNs, const char *name) {
        std::vector<BYTE> display;
        const std::size_t nameLen{ std::strlen(name) };
        ebml_bin(display, 0x85U, reinterpret_cast<const BYTE *>(name), nameLen);
        std::vector<BYTE> atom;
        ebml_uint(atom, 0x73C4U, uid, 1);
        ebml_uint(atom, 0x91U, timeNs, 4);
        ebml_master(atom, 0x80U, display);
        return atom;
    };
    std::vector<BYTE> edition;
    ebml_uint(edition, 0x45BCU, 1, 1);
    const std::vector<BYTE> cutA{ chapter_atom(1, 0, "CutA") };
    const std::vector<BYTE> cutB{ chapter_atom(2, 1000000000ULL, "CutB") };
    ebml_master(edition, 0xB6U, cutA);
    ebml_master(edition, 0xB6U, cutB);
    std::vector<BYTE> chapters;
    ebml_master(chapters, 0x45B9U, edition);

    const std::vector<BYTE> packet{ h264_packet(true) };
    std::vector<BYTE> block;
    block.push_back(0x81);
    block.push_back(0);
    block.push_back(0);
    block.push_back(0x80);
    block.insert(block.end(), packet.begin(), packet.end());
    std::vector<BYTE> cluster;
    ebml_uint(cluster, 0xE7U, 0, 1);
    ebml_bin(cluster, 0xA3U, block.data(), block.size());
    return wrap_mkv(info, tracks, cluster, &chapters, nullptr);
}

std::vector<BYTE> make_audio_track(const std::uint64_t number, const char *codecId, const char *language,
                                   const std::vector<BYTE> *extra)
{
    std::vector<BYTE> audio;
    ebml_float(audio, 0xB5U, 48000.0);
    ebml_uint(audio, 0x9FU, 2, 1);
    ebml_uint(audio, 0x6264U, 16, 1);

    std::vector<BYTE> entry;
    ebml_uint(entry, 0xD7U, number, 1);
    ebml_uint(entry, 0x73C5U, number, 1);
    ebml_uint(entry, 0x83U, 2, 1);
    ebml_uint(entry, 0x88U, 0, 1);
    ebml_bin(entry, 0x86U, reinterpret_cast<const BYTE *>(codecId), std::strlen(codecId));
    ebml_bin(entry, 0x22B59CU, reinterpret_cast<const BYTE *>(language), std::strlen(language));
    if (extra != nullptr)
    {
        ebml_bin(entry, 0x63A2U, extra->data(), extra->size());
    }
    ebml_master(entry, 0xE1U, audio);
    return entry;
}

std::vector<BYTE> make_flac_mp2_mkv()
{
    std::vector<BYTE> info;
    ebml_uint(info, 0x2AD7B1U, 1000000, 3);

    std::vector<BYTE> flacExtra{ 'f', 'L', 'a', 'C', 0x80, 0x00, 0x00, 0x22 };
    std::vector<BYTE> streaminfo(34U, 0);
    streaminfo[0U] = 0;
    streaminfo[1U] = 192;
    streaminfo[2U] = 0;
    streaminfo[3U] = 192;
    streaminfo[10U] = 0x0B;
    streaminfo[11U] = 0xB8;
    streaminfo[12U] = 0x02;
    streaminfo[13U] = 0xF0;
    streaminfo[17U] = 192;
    flacExtra.insert(flacExtra.end(), streaminfo.begin(), streaminfo.end());

    std::vector<BYTE> tracks;
    const std::vector<BYTE> mp2{ make_audio_track(1, "A_MPEG/L2", "eng", nullptr) };
    const std::vector<BYTE> flac{ make_audio_track(2, "A_FLAC", "eng", &flacExtra) };
    ebml_master(tracks, 0xAEU, mp2);
    ebml_master(tracks, 0xAEU, flac);

    std::vector<BYTE> cluster;
    ebml_uint(cluster, 0xE7U, 0, 1);
    return wrap_mkv(info, tracks, cluster);
}

std::vector<BYTE> make_pgs_audio_mkv()
{
    std::vector<BYTE> info;
    ebml_uint(info, 0x2AD7B1U, 1000000, 3);

    std::vector<BYTE> tracks;
    const std::vector<BYTE> eng{ make_audio_track(1, "A_PCM/INT/LIT", "eng", nullptr) };
    const std::vector<BYTE> fre{ make_audio_track(2, "A_PCM/INT/LIT", "fre", nullptr) };
    ebml_master(tracks, 0xAEU, eng);
    ebml_master(tracks, 0xAEU, fre);

    const auto pgsTrack = [](const std::uint64_t number, const char *language) {
        std::vector<BYTE> entry;
        ebml_uint(entry, 0xD7U, number, 1);
        ebml_uint(entry, 0x73C5U, number, 1);
        ebml_uint(entry, 0x83U, 0x11, 1);
        ebml_uint(entry, 0x88U, 0, 1);
        const BYTE codec[]{ 'S', '_', 'H', 'D', 'M', 'V', '/', 'P', 'G', 'S' };
        ebml_bin(entry, 0x86U, codec, sizeof(codec));
        ebml_bin(entry, 0x22B59CU, reinterpret_cast<const BYTE *>(language), std::strlen(language));
        return entry;
    };
    const std::vector<BYTE> pgsEng{ pgsTrack(3, "eng") };
    const std::vector<BYTE> pgsFre{ pgsTrack(4, "fre") };
    ebml_master(tracks, 0xAEU, pgsEng);
    ebml_master(tracks, 0xAEU, pgsFre);

    std::vector<BYTE> cluster;
    ebml_uint(cluster, 0xE7U, 0, 1);
    return wrap_mkv(info, tracks, cluster);
}

std::vector<BYTE> make_h264_mp4_mixed_keys()
{
    const std::vector<BYTE> sample{ h264_packet(true) };
    const std::uint32_t sampleSize{ static_cast<std::uint32_t>(sample.size()) };
    std::vector<BYTE> trak{ make_h264_mp4_trak(1U, 64, 64, 2U, sampleSize) };

    std::vector<BYTE> stss;
    be32(stss, 0);
    be32(stss, 1);
    be32(stss, 1);
    std::vector<BYTE> stssBox;
    mp4_box(stssBox, "stss", stss);

    bool inserted{ false };
    for (std::size_t i{ 4U }; (i + 8U) < trak.size(); ++i)
    {
        if ((trak[i] == 's') && (trak[i + 1U] == 't') && (trak[i + 2U] == 'b') && (trak[i + 3U] == 'l'))
        {
            const std::uint32_t boxSize{ (static_cast<std::uint32_t>(trak[i - 4U]) << 24) |
                                         (static_cast<std::uint32_t>(trak[i - 3U]) << 16) |
                                         (static_cast<std::uint32_t>(trak[i - 2U]) << 8) |
                                         static_cast<std::uint32_t>(trak[i - 1U]) };
            trak.insert(trak.begin() + static_cast<std::ptrdiff_t>(i - 4U + boxSize), stssBox.begin(), stssBox.end());
            const std::uint32_t grown{ boxSize + static_cast<std::uint32_t>(stssBox.size()) };
            trak[i - 4U] = static_cast<BYTE>((grown >> 24) & 0xFFU);
            trak[i - 3U] = static_cast<BYTE>((grown >> 16) & 0xFFU);
            trak[i - 2U] = static_cast<BYTE>((grown >> 8) & 0xFFU);
            trak[i - 1U] = static_cast<BYTE>(grown & 0xFFU);
            inserted = true;
            break;
        }
    }
    if (!inserted)
    {
        return {};
    }

    auto grow_box = [&trak, &stssBox](const char *type) {
        for (std::size_t i{ 4U }; (i + 4U) < trak.size(); ++i)
        {
            if ((trak[i] == static_cast<BYTE>(type[0])) && (trak[i + 1U] == static_cast<BYTE>(type[1])) &&
                (trak[i + 2U] == static_cast<BYTE>(type[2])) && (trak[i + 3U] == static_cast<BYTE>(type[3])))
            {
                const std::uint32_t boxSize{ (static_cast<std::uint32_t>(trak[i - 4U]) << 24) |
                                             (static_cast<std::uint32_t>(trak[i - 3U]) << 16) |
                                             (static_cast<std::uint32_t>(trak[i - 2U]) << 8) |
                                             static_cast<std::uint32_t>(trak[i - 1U]) };
                const std::uint32_t grown{ boxSize + static_cast<std::uint32_t>(stssBox.size()) };
                trak[i - 4U] = static_cast<BYTE>((grown >> 24) & 0xFFU);
                trak[i - 3U] = static_cast<BYTE>((grown >> 16) & 0xFFU);
                trak[i - 2U] = static_cast<BYTE>((grown >> 8) & 0xFFU);
                trak[i - 1U] = static_cast<BYTE>(grown & 0xFFU);
                return;
            }
        }
    };
    grow_box("minf");
    grow_box("mdia");
    const std::uint32_t trakGrown{ static_cast<std::uint32_t>(trak.size()) };

    std::vector<BYTE> mvhd(100U, 0);
    mvhd[14U] = 0x03;
    mvhd[15U] = 0xE8;
    mvhd[18U] = 0x07;
    mvhd[19U] = 0xD0;
    mvhd[20U] = 0x00;
    mvhd[21U] = 0x01;
    mvhd[36U] = 0x00;
    mvhd[37U] = 0x01;
    mvhd[52U] = 0x00;
    mvhd[53U] = 0x01;
    mvhd[68U] = 0x40;
    mvhd[96U] = 2;

    std::vector<BYTE> moovPayload;
    mp4_box(moovPayload, "mvhd", mvhd);
    std::vector<BYTE> trakBox;
    be32(trakBox, trakGrown + 8U);
    trakBox.insert(trakBox.end(), { 't', 'r', 'a', 'k' });
    trakBox.insert(trakBox.end(), trak.begin(), trak.end());
    moovPayload.insert(moovPayload.end(), trakBox.begin(), trakBox.end());
    std::vector<BYTE> moov;
    mp4_box(moov, "moov", moovPayload);

    std::vector<BYTE> ftyp;
    ftyp.insert(ftyp.end(), { 'i', 's', 'o', 'm' });
    be32(ftyp, 0x200);
    ftyp.insert(ftyp.end(), { 'i', 's', 'o', 'm', 'i', 's', 'o', '2', 'a', 'v', 'c', '1', 'm', 'p', '4', '1' });
    std::vector<BYTE> ftypBox;
    mp4_box(ftypBox, "ftyp", ftyp);

    std::vector<BYTE> mdatPayload{ sample };
    mdatPayload.insert(mdatPayload.end(), sample.begin(), sample.end());
    std::vector<BYTE> mdatBox;
    mp4_box(mdatBox, "mdat", mdatPayload);

    const std::uint32_t chunkOffset{ static_cast<std::uint32_t>(ftypBox.size() + 8U) };
    patch_mp4_stco(moov, { chunkOffset });

    std::vector<BYTE> out{ ftypBox };
    out.insert(out.end(), mdatBox.begin(), mdatBox.end());
    out.insert(out.end(), moov.begin(), moov.end());
    return out;
}

std::vector<BYTE> make_h264_mp4_pasp()
{
    std::vector<BYTE> mp4{ make_h264_mp4(false) };
    std::vector<BYTE> pasp;
    be32(pasp, 64);
    be32(pasp, 45);
    std::vector<BYTE> paspBox;
    mp4_box(paspBox, "pasp", pasp);

    for (std::size_t i{ 4U }; (i + 4U) < mp4.size(); ++i)
    {
        if ((mp4[i] == 'a') && (mp4[i + 1U] == 'v') && (mp4[i + 2U] == 'c') && (mp4[i + 3U] == 'C'))
        {
            const std::uint32_t boxSize{ (static_cast<std::uint32_t>(mp4[i - 4U]) << 24) |
                                         (static_cast<std::uint32_t>(mp4[i - 3U]) << 16) |
                                         (static_cast<std::uint32_t>(mp4[i - 2U]) << 8) |
                                         static_cast<std::uint32_t>(mp4[i - 1U]) };
            mp4.insert(mp4.begin() + static_cast<std::ptrdiff_t>(i - 4U + boxSize), paspBox.begin(), paspBox.end());
            auto grow_parent = [&mp4](const char *type, const std::uint32_t delta) {
                for (std::size_t p{ 4U }; (p + 4U) < mp4.size(); ++p)
                {
                    if ((mp4[p] == static_cast<BYTE>(type[0])) && (mp4[p + 1U] == static_cast<BYTE>(type[1])) &&
                        (mp4[p + 2U] == static_cast<BYTE>(type[2])) && (mp4[p + 3U] == static_cast<BYTE>(type[3])))
                    {
                        const std::uint32_t parentSize{ (static_cast<std::uint32_t>(mp4[p - 4U]) << 24) |
                                                        (static_cast<std::uint32_t>(mp4[p - 3U]) << 16) |
                                                        (static_cast<std::uint32_t>(mp4[p - 2U]) << 8) |
                                                        static_cast<std::uint32_t>(mp4[p - 1U]) };
                        if ((parentSize < 8U) || ((p - 4U + parentSize) > mp4.size()))
                        {
                            continue;
                        }
                        if ((std::strcmp(type, "avc1") == 0) && (parentSize < 80U))
                        {
                            continue;
                        }
                        const std::uint32_t grownParent{ parentSize + delta };
                        mp4[p - 4U] = static_cast<BYTE>((grownParent >> 24) & 0xFFU);
                        mp4[p - 3U] = static_cast<BYTE>((grownParent >> 16) & 0xFFU);
                        mp4[p - 2U] = static_cast<BYTE>((grownParent >> 8) & 0xFFU);
                        mp4[p - 1U] = static_cast<BYTE>(grownParent & 0xFFU);
                        return;
                    }
                }
            };
            const std::uint32_t delta{ static_cast<std::uint32_t>(paspBox.size()) };
            grow_parent("avc1", delta);
            grow_parent("stsd", delta);
            grow_parent("stbl", delta);
            grow_parent("minf", delta);
            grow_parent("mdia", delta);
            grow_parent("trak", delta);
            grow_parent("moov", delta);
            break;
        }
    }
    return mp4;
}

std::vector<BYTE> make_h264_mkv_stereo()
{
    const std::vector<BYTE> extra{ make_avcc() };
    const std::vector<BYTE> packet{ h264_packet(true) };

    std::vector<BYTE> info;
    ebml_uint(info, 0x2AD7B1U, 1000000, 3);

    std::vector<BYTE> video;
    ebml_uint(video, 0xB0U, 64, 1);
    ebml_uint(video, 0xBAU, 64, 1);
    ebml_uint(video, 0x53B8U, 1, 1);

    std::vector<BYTE> entry;
    ebml_uint(entry, 0xD7U, 1, 1);
    ebml_uint(entry, 0x73C5U, 1, 1);
    ebml_uint(entry, 0x83U, 1, 1);
    const BYTE codec[]{ 'V', '_', 'M', 'P', 'E', 'G', '4', '/', 'I', 'S', 'O', '/', 'A', 'V', 'C' };
    ebml_bin(entry, 0x86U, codec, sizeof(codec));
    ebml_bin(entry, 0x63A2U, extra.data(), extra.size());
    ebml_master(entry, 0xE0U, video);

    std::vector<BYTE> tracks;
    ebml_master(tracks, 0xAEU, entry);

    std::vector<BYTE> block;
    block.push_back(0x81);
    block.push_back(0);
    block.push_back(0);
    block.push_back(0x80);
    block.insert(block.end(), packet.begin(), packet.end());

    std::vector<BYTE> cluster;
    ebml_uint(cluster, 0xE7U, 0, 1);
    ebml_bin(cluster, 0xA3U, block.data(), block.size());
    return wrap_mkv(info, tracks, cluster);
}

std::vector<BYTE> make_eac3_ac3_mkv()
{
    std::vector<BYTE> info;
    ebml_uint(info, 0x2AD7B1U, 1000000, 3);
    std::vector<BYTE> tracks;
    const std::vector<BYTE> ac3{ make_audio_track(1, "A_AC3", "eng", nullptr) };
    const std::vector<BYTE> eac3{ make_audio_track(2, "A_EAC3", "eng", nullptr) };
    ebml_master(tracks, 0xAEU, ac3);
    ebml_master(tracks, 0xAEU, eac3);
    std::vector<BYTE> cluster;
    ebml_uint(cluster, 0xE7U, 0, 1);
    return wrap_mkv(info, tracks, cluster);
}
}

LAV_TEST(demux, leftover_packets_streams_and_retry)
{
    StubDemuxSettings settings;
    CCritSec lock;

    {
        MemoryIo io{ make_wav(false) };
        CLAVFDemuxer demuxer(&lock, &settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.wav", "wav"), S_OK);
        const CBaseDemuxer::stream *audio{ demuxer.SelectAudioStream({}) };
        CHECK(audio != nullptr);
        if (audio)
        {
            CHECK_EQ(demuxer.SetActiveStream(CBaseDemuxer::audio, static_cast<int>(audio->pid)), S_OK);
        }
        CHECK_EQ(demuxer.Start(), S_OK);
        Packet *packet{ nullptr };
        CHECK_EQ(demuxer.GetNextPacket(&packet), S_OK);
        CHECK(packet != nullptr);
        if (packet)
        {
            CHECK(packet->rtStart != Packet::INVALID_TIME);
            CHECK(packet->rtStop > packet->rtStart);
            delete packet;
        }
        free_avio(&pb);
    }

    {
        MemoryIo io{ make_wav(false) };
        CLAVFDemuxer demuxer(&lock, &settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.wav", "wav"), S_OK);
        UINT keys{ 0U };
        CHECK_EQ(demuxer.GetKeyFrameCount(keys), E_NOTIMPL);
        free_avio(&pb);
    }

    {
        MemoryIo io{ make_mpegts() };
        CLAVFDemuxer demuxer(&lock, &settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.ts", "mpegts"), S_OK);
        const CBaseDemuxer::stream *video{ demuxer.SelectVideoStream() };
        CHECK(video != nullptr);
        if (video)
        {
            CHECK_EQ(demuxer.SetActiveStream(CBaseDemuxer::video, static_cast<int>(video->pid)), S_OK);
        }
        UINT keys{ 0U };
        CHECK_EQ(demuxer.GetKeyFrameCount(keys), E_FAIL);
        free_avio(&pb);
    }

    {
        MemoryIo io{ make_srt() };
        CLAVFDemuxer demuxer(&lock, &settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.srt", "srt"), S_OK);
        const CBaseDemuxer::stream *sub{ select_any_subtitle(demuxer) };
        CHECK(sub != nullptr);
        if (sub)
        {
            CHECK_EQ(demuxer.SetActiveStream(CBaseDemuxer::subpic, static_cast<int>(sub->pid)), S_OK);
        }
        CHECK_EQ(demuxer.Start(), S_OK);
        Packet *packet{ nullptr };
        CHECK_EQ(next_packet_retry(demuxer, &packet), S_OK);
        CHECK(packet != nullptr);
        if (packet)
        {
            CHECK(packet->bDiscontinuity);
            CHECK(packet->GetDataSize() >= 5);
            CHECK_EQ(packet->GetData()[0U], static_cast<BYTE>('H'));
            delete packet;
        }
        free_avio(&pb);
    }

    {
        MemoryIo io{ make_wav(false) };
        CLAVFDemuxer demuxer(&lock, &settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.wav", "avi"), S_OK);
        const char *retryFmt{ demuxer.GetContainerFormat() };
        CHECK(retryFmt != nullptr);
        if (retryFmt)
        {
            CHECK(std::strstr(retryFmt, "wav") != nullptr);
        }
        free_avio(&pb);
    }

    {
        MemoryIo io{ make_avi_two_video() };
        CLAVFDemuxer demuxer(&lock, &settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.avi", "avi"), S_OK);
        CHECK(demuxer.GetNumStreams() >= 2U);
        const CBaseDemuxer::stream *video{ demuxer.SelectVideoStream() };
        CHECK(video != nullptr);
        if (video)
        {
            TrackExtendedInfoVideo info{};
            CHECK(demuxer.GetTrackExtendedInfo(static_cast<UINT>(video->pid), &info));
            CHECK_EQ(info.PixelWidth, 32U);
            CHECK_EQ(info.PixelHeight, 32U);
        }
        free_avio(&pb);
    }

    {
        MemoryIo io{ make_srt() };
        CLAVFDemuxer demuxer(&lock, &settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.srt", "srt"), S_OK);
        const CBaseDemuxer::stream *empty{ demuxer.SelectSubtitleStream({}, "") };
        CHECK(empty != nullptr);
        CSubtitleSelector off;
        off.subtitleLanguage = "off";
        const CBaseDemuxer::stream *disabled{ demuxer.SelectSubtitleStream({ off }, "") };
        CHECK((disabled == nullptr) || (disabled->pid == NO_SUBTITLE_PID));
        CBaseDemuxer::CStreamList *subs{ demuxer.GetStreams(CBaseDemuxer::subpic) };
        CHECK(subs != nullptr);
        if (subs)
        {
            bool sawVirtual{ false };
            for (const CBaseDemuxer::stream &item : *subs)
            {
                sawVirtual = sawVirtual || (item.pid == NO_SUBTITLE_PID);
            }
            CHECK(sawVirtual);
        }
        free_avio(&pb);
    }

    {
        MemoryIo io{ make_mpegts() };
        CLAVFDemuxer demuxer(&lock, &settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.ts", "mpegts"), S_OK);
        const CBaseDemuxer::stream *video{ demuxer.SelectVideoStream() };
        CHECK(video != nullptr);
        if (video)
        {
            CHECK((demuxer.GetStreamFlags(static_cast<DWORD>(video->pid)) & LAV_STREAM_FLAG_ONLY_DTS) == 0U);
        }
        free_avio(&pb);
    }

    {
        const char webvtt[]{ "WEBVTT\n\n00:00:00.000 --> 00:00:01.000\nHello\n" };
        MemoryIo io{ std::vector<BYTE>(webvtt, webvtt + (sizeof(webvtt) - 1U)) };
        CLAVFDemuxer demuxer(&lock, &settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.vtt", "webvtt"), S_OK);
        const CBaseDemuxer::stream *sub{ select_any_subtitle(demuxer) };
        CHECK(sub != nullptr);
        if (sub)
        {
            CHECK_EQ(demuxer.SetActiveStream(CBaseDemuxer::subpic, static_cast<int>(sub->pid)), S_OK);
        }
        CHECK_EQ(demuxer.Start(), S_OK);
        Packet *packet{ nullptr };
        CHECK_EQ(next_packet_retry(demuxer, &packet), S_OK);
        CHECK(packet != nullptr);
        if (packet)
        {
            CHECK(packet->bDiscontinuity);
            CHECK(packet->GetDataSize() >= 4);
            const std::string text(reinterpret_cast<const char *>(packet->GetData()),
                                   static_cast<std::size_t>(packet->GetDataSize()));
            CHECK(text.find("Hello") != std::string::npos);
            delete packet;
        }
        free_avio(&pb);
    }

    {
        MemoryIo io{ std::vector<BYTE>(kFlagsMkv.begin(), kFlagsMkv.end()) };
        StubDemuxSettings pgsSettings;
        pgsSettings.pgsOnlyForced = FALSE;
        pgsSettings.pgsForced = TRUE;
        CLAVFDemuxer demuxer(&lock, &pgsSettings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.mkv", "matroska"), S_OK);
        CBaseDemuxer::CStreamList *subs{ demuxer.GetStreams(CBaseDemuxer::subpic) };
        CHECK(subs != nullptr);
        if (subs)
        {
            bool sawForced{ false };
            for (const CBaseDemuxer::stream &item : *subs)
            {
                sawForced = sawForced || (item.pid == FORCED_SUBTITLE_PID);
            }
            CHECK(sawForced || !subs->empty());
        }
        free_avio(&pb);
    }
}

LAV_TEST(demux, remaining_h264_planar_and_flags)
{
    StubDemuxSettings settings;
    CCritSec lock;

    {
        MemoryIo io{ make_h264_mkv(false) };
        CHECK(!io.data.empty());
        CLAVFDemuxer demuxer(&lock, &settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.mkv", "matroska"), S_OK);
        const CBaseDemuxer::stream *video{ demuxer.SelectVideoStream() };
        CHECK(video != nullptr);
        if (video)
        {
            CHECK_EQ(demuxer.SetActiveStream(CBaseDemuxer::video, static_cast<int>(video->pid)), S_OK);
            CHECK((demuxer.GetStreamFlags(static_cast<DWORD>(video->pid)) & LAV_STREAM_FLAG_ONLY_DTS) != 0U);
        }
        CHECK_EQ(demuxer.Start(), S_OK);
        Packet *packet{ nullptr };
        if (demuxer.GetNextPacket(&packet) == S_OK)
        {
            CHECK(packet != nullptr);
            if (packet)
            {
                CHECK((packet->dwFlags & LAV_PACKET_H264_ANNEXB) != 0U);
                delete packet;
            }
        }
        free_avio(&pb);
    }

    {
        MemoryIo io{ make_h264_mkv(true) };
        CHECK(!io.data.empty());
        CLAVFDemuxer demuxer(&lock, &settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.mkv", "matroska"), S_OK);
        const CBaseDemuxer::stream *video{ demuxer.SelectVideoStream() };
        CHECK(video != nullptr);
        if (video)
        {
            CHECK_EQ(demuxer.SetActiveStream(CBaseDemuxer::video, static_cast<int>(video->pid)), S_OK);
            CHECK((demuxer.GetStreamFlags(static_cast<DWORD>(video->pid)) & LAV_STREAM_FLAG_ONLY_DTS) == 0U);
        }
        CHECK_EQ(demuxer.Start(), S_OK);
        Packet *packet{ nullptr };
        if (demuxer.GetNextPacket(&packet) == S_OK)
        {
            CHECK(packet != nullptr);
            if (packet)
            {
                CHECK((packet->dwFlags & LAV_PACKET_H264_ANNEXB) == 0U);
                CHECK_EQ(packet->rtDTS, Packet::INVALID_TIME);
                delete packet;
            }
        }
        free_avio(&pb);
    }

    {
        MemoryIo io{ make_h264_avi() };
        CHECK(!io.data.empty());
        CLAVFDemuxer demuxer(&lock, &settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.avi", "avi"), S_OK);
        const CBaseDemuxer::stream *video{ demuxer.SelectVideoStream() };
        CHECK(video != nullptr);
        if (video)
        {
            CHECK((demuxer.GetStreamFlags(static_cast<DWORD>(video->pid)) & LAV_STREAM_FLAG_ONLY_DTS) != 0U);
            CHECK_EQ(demuxer.SetActiveStream(CBaseDemuxer::video, static_cast<int>(video->pid)), S_OK);
        }
        CHECK_EQ(demuxer.Start(), S_OK);
        Packet *packet{ nullptr };
        if (demuxer.GetNextPacket(&packet) == S_OK)
        {
            CHECK(packet != nullptr);
            if (packet)
            {
                CHECK_EQ(packet->rtPTS, Packet::INVALID_TIME);
                CHECK(packet->rtDTS != Packet::INVALID_TIME);
                delete packet;
            }
        }
        free_avio(&pb);
    }

    {
        MemoryIo io{ make_pgs_mkv() };
        StubDemuxSettings pgsSettings;
        pgsSettings.pgsOnlyForced = FALSE;
        CLAVFDemuxer demuxer(&lock, &pgsSettings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.mkv", "matroska"), S_OK);
        demuxer.SettingsChanged(&pgsSettings);
        const CBaseDemuxer::stream *sub{ select_any_subtitle(demuxer) };
        CHECK(sub != nullptr);
        if (sub)
        {
            CHECK(sub->pid != NO_SUBTITLE_PID);
            CHECK_EQ(demuxer.SetActiveStream(CBaseDemuxer::subpic, static_cast<int>(sub->pid)), S_OK);
        }
        CHECK_EQ(demuxer.Start(), S_OK);
        Packet *packet{ nullptr };
        CHECK_EQ(next_packet_retry(demuxer, &packet), S_OK);
        CHECK(packet != nullptr);
        if (packet)
        {
            CHECK((packet->dwFlags & LAV_PACKET_PARSED) != 0U);
            CHECK(packet->bDiscontinuity);
            delete packet;
        }
        free_avio(&pb);
    }

    {
        MemoryIo io{ make_pgs_mkv() };
        StubDemuxSettings pgsSettings;
        pgsSettings.pgsOnlyForced = TRUE;
        CLAVFDemuxer demuxer(&lock, &pgsSettings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.mkv", "matroska"), S_OK);
        demuxer.SettingsChanged(&pgsSettings);
        const CBaseDemuxer::stream *sub{ select_any_subtitle(demuxer) };
        CHECK(sub != nullptr);
        if (sub)
        {
            CHECK(sub->pid != NO_SUBTITLE_PID);
            CHECK_EQ(demuxer.SetActiveStream(CBaseDemuxer::subpic, static_cast<int>(sub->pid)), S_OK);
        }
        CHECK_EQ(demuxer.Start(), S_OK);
        Packet *packet{ nullptr };
        CHECK_EQ(next_packet_retry(demuxer, &packet), S_OK);
        CHECK(packet != nullptr);
        if (packet)
        {
            CHECK((packet->dwFlags & LAV_PACKET_PARSED) == 0U);
            CHECK(packet->bDiscontinuity);
            delete packet;
        }
        free_avio(&pb);
    }

    {
        MemoryIo io{ make_mpegts() };
        CLAVFDemuxer demuxer(&lock, &settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.ts", "mpegts"), S_OK);
        CHECK_EQ(demuxer.GetStreamFlags(99U), 0U);
        CHECK_EQ(demuxer.GetPixelFormat(99U), static_cast<int>(AV_PIX_FMT_NONE));
        CHECK_EQ(demuxer.GetHasBFrames(99U), -1);
        const CBaseDemuxer::stream *video{ demuxer.SelectVideoStream() };
        CHECK(video != nullptr);
        if (video)
        {
            CHECK_EQ(demuxer.SetActiveStream(CBaseDemuxer::video, static_cast<int>(video->pid)), S_OK);
        }
        CHECK_EQ(demuxer.Start(), S_OK);
        Packet *packet{ nullptr };
        if (demuxer.GetNextPacket(&packet) == S_OK)
        {
            CHECK(packet != nullptr);
            if (packet)
            {
                CHECK(packet->rtDTS != Packet::INVALID_TIME);
                delete packet;
            }
        }
        free_avio(&pb);
    }

    {
        MemoryIo io{ make_hevc_avi() };
        CHECK(!io.data.empty());
        CLAVFDemuxer demuxer(&lock, &settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.avi", "avi"), S_OK);
        const CBaseDemuxer::stream *video{ demuxer.SelectVideoStream() };
        CHECK(video != nullptr);
        if (video)
        {
            CHECK((demuxer.GetStreamFlags(static_cast<DWORD>(video->pid)) & LAV_STREAM_FLAG_ONLY_DTS) != 0U);
        }
        free_avio(&pb);
    }
}

class DisabledWavSettings : public StubDemuxSettings
{
  public:
    STDMETHODIMP_(BOOL) IsFormatEnabled(LPCSTR format) override
    {
        return (format == nullptr) || (std::strcmp(format, "wav") != 0);
    }
};

LAV_TEST(demux, remaining_settings_containers_and_flags)
{
    CCritSec lock;
    StubDemuxSettings settings;

    {
        MemoryIo io{ make_pgs_mkv() };
        StubDemuxSettings pgsSettings;
        pgsSettings.pgsOnlyForced = FALSE;
        CLAVFDemuxer demuxer(&lock, &pgsSettings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.mkv", "matroska"), S_OK);
        demuxer.SettingsChanged(&pgsSettings);
        CSubtitleSelector selector;
        selector.audioLanguage = "*";
        selector.subtitleLanguage = "*";
        const CBaseDemuxer::stream *sub{ demuxer.SelectSubtitleStream({ selector }, "") };
        CHECK(sub != nullptr);
        if (sub)
        {
            CHECK(sub->pid != NO_SUBTITLE_PID);
            CHECK_EQ(demuxer.SetActiveStream(CBaseDemuxer::subpic, static_cast<int>(sub->pid)), S_OK);
        }
        CHECK_EQ(demuxer.Start(), S_OK);
        Packet *packet{ nullptr };
        CHECK_EQ(next_packet_retry(demuxer, &packet), S_OK);
        CHECK(packet != nullptr);
        if (packet)
        {
            CHECK((packet->dwFlags & LAV_PACKET_PARSED) != 0U);
            CHECK(packet->bDiscontinuity);
            delete packet;
        }
        free_avio(&pb);
    }

    {
        MemoryIo io{ make_raw_h264() };
        CLAVFDemuxer demuxer(&lock, &settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.h264", "h264"), S_OK);
        const CBaseDemuxer::stream *video{ demuxer.SelectVideoStream() };
        CHECK(video != nullptr);
        if (video)
        {
            CHECK((demuxer.GetStreamFlags(static_cast<DWORD>(video->pid)) & LAV_STREAM_FLAG_ONLY_DTS) != 0U);
        }
        free_avio(&pb);
    }

    {
        MemoryIo io{ make_h264_mp4(false) };
        CHECK(!io.data.empty());
        CLAVFDemuxer demuxer(&lock, &settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.mp4", "mp4"), S_OK);
        const CBaseDemuxer::stream *video{ demuxer.SelectVideoStream() };
        CHECK(video != nullptr);
        if (video)
        {
            CHECK((demuxer.GetStreamFlags(static_cast<DWORD>(video->pid)) & LAV_STREAM_FLAG_ONLY_DTS) != 0U);
        }
        free_avio(&pb);
    }

    {
        MemoryIo io{ make_h264_mp4(true) };
        CLAVFDemuxer demuxer(&lock, &settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.mp4", "mp4"), S_OK);
        const CBaseDemuxer::stream *video{ demuxer.SelectVideoStream() };
        CHECK(video != nullptr);
        if (video)
        {
            CHECK((demuxer.GetStreamFlags(static_cast<DWORD>(video->pid)) & LAV_STREAM_FLAG_ONLY_DTS) == 0U);
        }
        free_avio(&pb);
    }

    {
        MemoryIo io{ make_two_program_ts() };
        CLAVFDemuxer demuxer(&lock, &settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.ts", "mpegts"), S_OK);
        CHECK(demuxer.SelectVideoStream() != nullptr);
        CBaseDemuxer::CStreamList *audio{ demuxer.GetStreams(CBaseDemuxer::audio) };
        CHECK(audio != nullptr);
        if (audio)
        {
            CHECK_EQ(audio->size(), 1U);
        }
        free_avio(&pb);
    }

    {
        const char webvtt[]{ "WEBVTT\n\ncue1\n00:00:00.000 --> 00:00:01.000 align:start\nHello\n" };
        MemoryIo io{ std::vector<BYTE>(webvtt, webvtt + (sizeof(webvtt) - 1U)) };
        CLAVFDemuxer demuxer(&lock, &settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.vtt", "webvtt"), S_OK);
        const CBaseDemuxer::stream *sub{ select_any_subtitle(demuxer) };
        CHECK(sub != nullptr);
        if (sub)
        {
            CHECK(sub->pid != NO_SUBTITLE_PID);
            CHECK_EQ(demuxer.SetActiveStream(CBaseDemuxer::subpic, static_cast<int>(sub->pid)), S_OK);
        }
        CHECK_EQ(demuxer.Start(), S_OK);
        Packet *packet{ nullptr };
        CHECK_EQ(next_packet_retry(demuxer, &packet), S_OK);
        CHECK(packet != nullptr);
        if (packet)
        {
            CHECK(packet->bDiscontinuity);
            const std::string text(reinterpret_cast<const char *>(packet->GetData()),
                                   static_cast<std::size_t>(packet->GetDataSize()));
            CHECK(text.find("cue1") != std::string::npos);
            CHECK(text.find("align:start") != std::string::npos);
            CHECK(text.find("Hello") != std::string::npos);
            delete packet;
        }
        free_avio(&pb);
    }

    {
        MemoryIo io{ make_pgs_mkv() };
        StubDemuxSettings pgsSettings;
        pgsSettings.pgsForced = TRUE;
        CLAVFDemuxer demuxer(&lock, &pgsSettings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.mkv", "matroska"), S_OK);
        CHECK_EQ(demuxer.SetActiveStream(CBaseDemuxer::subpic, FORCED_SUBTITLE_PID), S_OK);
        CHECK_EQ(demuxer.Start(), S_OK);
        Packet *packet{ nullptr };
        CHECK_EQ(next_packet_retry(demuxer, &packet), S_OK);
        CHECK(packet != nullptr);
        if (packet)
        {
            CHECK((packet->dwFlags & LAV_PACKET_FORCED_SUBTITLE) != 0U);
            CHECK((packet->dwFlags & LAV_PACKET_PARSED) == 0U);
            delete packet;
        }
        free_avio(&pb);
    }

    {
        MemoryIo io{ make_movtext_mp4() };
        CLAVFDemuxer demuxer(&lock, &settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.mp4", "mp4"), S_OK);
        const CBaseDemuxer::stream *sub{ select_any_subtitle(demuxer) };
        CHECK(sub != nullptr);
        if (sub)
        {
            CHECK(sub->pid != NO_SUBTITLE_PID);
            CHECK_EQ(demuxer.SetActiveStream(CBaseDemuxer::subpic, static_cast<int>(sub->pid)), S_OK);
        }
        CHECK_EQ(demuxer.Start(), S_OK);
        Packet *packet{ nullptr };
        CHECK_EQ(next_packet_retry(demuxer, &packet), S_OK);
        CHECK(packet != nullptr);
        if (packet)
        {
            CHECK((packet->dwFlags & LAV_PACKET_MOV_TEXT) != 0U);
            delete packet;
        }
        free_avio(&pb);
    }

    {
        MemoryIo io{ make_ads_planar() };
        CLAVFDemuxer demuxer(&lock, &settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.ads", "ads"), S_OK);
        const CBaseDemuxer::stream *audio{ demuxer.SelectAudioStream({}) };
        CHECK(audio != nullptr);
        if (audio)
        {
            CHECK_EQ(demuxer.SetActiveStream(CBaseDemuxer::audio, static_cast<int>(audio->pid)), S_OK);
        }
        CHECK_EQ(demuxer.Start(), S_OK);
        Packet *packet{ nullptr };
        CHECK_EQ(next_packet_retry(demuxer, &packet), S_OK);
        CHECK(packet != nullptr);
        if (packet)
        {
            CHECK((packet->dwFlags & LAV_PACKET_PLANAR_PCM) != 0U);
            delete packet;
        }
        free_avio(&pb);
    }

    {
        MemoryIo io{ make_flac_cuesheet() };
        CLAVFDemuxer demuxer(&lock, &settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.flac", "flac"), S_OK);
        {
            long markers{ 0 };
            CHECK_EQ(demuxer.get_MarkerCount(&markers), S_OK);
            CHECK(markers >= 1U);
            if (markers >= 1U)
            {
                BSTR markerName{ nullptr };
                CHECK_EQ(demuxer.GetMarkerName(1, &markerName), S_OK);
                CHECK(markerName != nullptr);
                if (markerName)
                {
                    CHECK(std::wstring(markerName).find(L"Song") != std::wstring::npos);
                    SysFreeString(markerName);
                }
            }
        }
        free_avio(&pb);
    }

    {
        MemoryIo io{ make_wav(false) };
        CLAVFDemuxer demuxer(&lock, &settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"http://memory/unit.wav", "wav"), S_OK);
        const CBaseDemuxer::stream *audio{ demuxer.SelectAudioStream({}) };
        CHECK(audio != nullptr);
        if (audio)
        {
            CHECK((demuxer.GetStreamFlags(static_cast<DWORD>(audio->pid)) & LAV_STREAM_FLAG_LIVE) != 0U);
        }
        free_avio(&pb);
    }

    {
        MemoryIo io{ make_wav(false) };
        DisabledWavSettings disabled;
        CLAVFDemuxer demuxer(&lock, &disabled);
        AVIOContext *pb{ make_avio(&io) };
        CHECK(FAILED(demuxer.OpenInputStream(pb, L"memory.wav", "wav", FALSE, FALSE, nullptr, nullptr)));
        free_avio(&pb);
    }

    {
        MemoryIo io{ make_vvc_avi() };
        CLAVFDemuxer demuxer(&lock, &settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.avi", "avi"), S_OK);
        const CBaseDemuxer::stream *video{ demuxer.SelectVideoStream() };
        CHECK(video != nullptr);
        if (video)
        {
            CHECK((demuxer.GetStreamFlags(static_cast<DWORD>(video->pid)) & LAV_STREAM_FLAG_ONLY_DTS) != 0U);
        }
        free_avio(&pb);
    }

    {
        CLAVFDemuxer demuxer(&lock, &settings);
        CMediaType vc1;
        vc1.majortype = MEDIATYPE_Video;
        vc1.subtype = MEDIASUBTYPE_WVC1;
        vc1.formattype = FORMAT_VideoInfo2;
        VIDEOINFOHEADER2 vih2{};
        vih2.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        vih2.bmiHeader.biWidth = 1280;
        vih2.bmiHeader.biHeight = 720;
        vc1.SetFormat(reinterpret_cast<BYTE *>(&vih2), sizeof(vih2));
        settings.mediaTypes[1] = vc1;
        Packet vc1Packet;
        vc1Packet.StreamId = 1;
        const std::vector<BYTE> shifted{ 0x01, 0x00, 0x00, 0x01, 0x0F, 0x11 };
        std::vector<BYTE> shiftedPad{ padded(shifted) };
        CHECK_EQ(LavUnitDemuxerAccess::CreatePacketMediaType(demuxer, &vc1Packet, AV_CODEC_ID_VC1, shiftedPad.data(),
                                                             static_cast<int>(shifted.size())),
                 S_OK);
        CHECK(vc1Packet.pmt != nullptr);
        if (vc1Packet.pmt)
        {
            const BYTE *extraBytes{ vc1Packet.pmt->pbFormat + sizeof(VIDEOINFOHEADER2) };
            CHECK_EQ(extraBytes[0U], 0x01);
            DeleteMediaType(vc1Packet.pmt);
            vc1Packet.pmt = nullptr;
        }
    }
}

LAV_TEST(demux, remaining_seek_selection_and_metadata)
{
    CCritSec lock;
    StubDemuxSettings settings;

    {
        MemoryIo io{ make_wav(false) };
        CLAVFDemuxer demuxer(&lock, &settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.wav", "wav"), S_OK);
        const CBaseDemuxer::stream *audio{ demuxer.SelectAudioStream({}) };
        CHECK(audio != nullptr);
        if (audio)
        {
            CHECK_EQ(demuxer.SetActiveStream(CBaseDemuxer::audio, static_cast<int>(audio->pid)), S_OK);
        }
        CHECK_EQ(demuxer.Start(), S_OK);
        const LONG serial{ demuxer.InterruptForSeek() };
        Packet *interrupted{ nullptr };
        const HRESULT interruptHr{ demuxer.GetNextPacket(&interrupted) };
        if (interruptHr == E_FAIL)
        {
            CHECK(interrupted == nullptr);
        }
        else
        {
            CHECK_EQ(interruptHr, S_OK);
            delete interrupted;
        }
        CHECK(demuxer.BeginSeek(serial));
        CHECK_EQ(demuxer.Seek(0), S_OK);
        demuxer.EndSeek(serial);
        Packet *packet{ nullptr };
        CHECK_EQ(next_packet_retry(demuxer, &packet), S_OK);
        CHECK(packet != nullptr);
        delete packet;
        free_avio(&pb);
    }

    {
        MemoryIo io{ make_dual_audio_ts() };
        CLAVFDemuxer demuxer(&lock, &settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.ts", "mpegts"), S_OK);
        const CBaseDemuxer::stream *english{ demuxer.SelectAudioStream({ "eng" }) };
        const CBaseDemuxer::stream *french{ demuxer.SelectAudioStream({ "fra" }) };
        CHECK(english != nullptr);
        CHECK(french != nullptr);
        if (english)
        {
            CHECK_EQ(demuxer.SetActiveStream(CBaseDemuxer::audio, static_cast<int>(english->pid)), S_OK);
        }
        CHECK_EQ(demuxer.Start(), S_OK);
        Packet *packet{ nullptr };
        CHECK_EQ(next_packet_retry(demuxer, &packet), S_OK);
        CHECK(packet != nullptr);
        if (packet && english)
        {
            CHECK_EQ(packet->StreamId, english->pid);
            delete packet;
        }
        if (french)
        {
            CHECK_EQ(demuxer.SetActiveStream(CBaseDemuxer::audio, static_cast<int>(french->pid)), S_OK);
        }
        packet = nullptr;
        CHECK_EQ(next_packet_retry(demuxer, &packet), S_OK);
        CHECK(packet != nullptr);
        if (packet && french)
        {
            CHECK_EQ(packet->StreamId, french->pid);
            delete packet;
        }
        const CBaseDemuxer::stream *fallback{ demuxer.SelectAudioStream({ "deu", "fra" }) };
        CHECK(fallback != nullptr);
        if (fallback)
        {
            CHECK((fallback->language == "fre") || (fallback->language == "fra"));
        }
        free_avio(&pb);
    }

    {
        MemoryIo io{ make_two_video_mkv() };
        CLAVFDemuxer demuxer(&lock, &settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.mkv", "matroska"), S_OK);
        const CBaseDemuxer::stream *video{ demuxer.SelectVideoStream() };
        CHECK(video != nullptr);
        if (video)
        {
            TrackExtendedInfoVideo ext{};
            CHECK(demuxer.GetTrackExtendedInfo(video->pid, &ext));
            CHECK_EQ(ext.PixelWidth, 16U);
            CHECK_EQ(ext.PixelHeight, 16U);
        }
        free_avio(&pb);
    }

    {
        MemoryIo io{ make_h264_mp4(false) };
        CLAVFDemuxer demuxer(&lock, &settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.mp4", "mp4"), S_OK);
        const CBaseDemuxer::stream *video{ demuxer.SelectVideoStream() };
        CHECK(video != nullptr);
        if (video)
        {
            CHECK_EQ(demuxer.SetActiveStream(CBaseDemuxer::video, static_cast<int>(video->pid)), S_OK);
        }
        CHECK_EQ(demuxer.Start(), S_OK);
        Packet *dtsPacket{ nullptr };
        CHECK_EQ(next_packet_retry(demuxer, &dtsPacket), S_OK);
        delete dtsPacket;
        UINT keys{ 0U };
        CHECK_EQ(demuxer.GetKeyFrameCount(keys), S_FALSE);
        CHECK(keys >= 1U);
        std::vector<REFERENCE_TIME> dtsKeys(keys, 0);
        UINT got{ keys };
        CHECK_EQ(demuxer.GetKeyFrames(&TIME_FORMAT_MEDIA_TIME, dtsKeys.data(), got), S_OK);
        free_avio(&pb);

        MemoryIo cttsIo{ make_h264_mp4(true) };
        CLAVFDemuxer cttsDemuxer(&lock, &settings);
        AVIOContext *cttsPb{ nullptr };
        CHECK_EQ(open_memory(cttsDemuxer, cttsIo, &cttsPb, L"memory.mp4", "mp4"), S_OK);
        const CBaseDemuxer::stream *cttsVideo{ cttsDemuxer.SelectVideoStream() };
        CHECK(cttsVideo != nullptr);
        if (cttsVideo)
        {
            CHECK_EQ(cttsDemuxer.SetActiveStream(CBaseDemuxer::video, static_cast<int>(cttsVideo->pid)), S_OK);
        }
        CHECK_EQ(cttsDemuxer.Start(), S_OK);
        Packet *cttsPacket{ nullptr };
        CHECK_EQ(next_packet_retry(cttsDemuxer, &cttsPacket), S_OK);
        REFERENCE_TIME cttsPts{ 0 };
        REFERENCE_TIME cttsDts{ 0 };
        if (cttsPacket)
        {
            cttsPts = cttsPacket->rtPTS;
            cttsDts = cttsPacket->rtDTS;
            CHECK(cttsPts > cttsDts);
        }
        delete cttsPacket;
        UINT cttsKeys{ 0U };
        const HRESULT cttsHr{ cttsDemuxer.GetKeyFrameCount(cttsKeys) };
        CHECK((cttsHr == S_OK) || (cttsHr == S_FALSE));
        CHECK(cttsKeys >= 1U);
        std::vector<REFERENCE_TIME> ptsKeys(cttsKeys, 0);
        UINT cttsGot{ cttsKeys };
        CHECK_EQ(cttsDemuxer.GetKeyFrames(&TIME_FORMAT_MEDIA_TIME, ptsKeys.data(), cttsGot), S_OK);
        CHECK(!ptsKeys.empty());
        if (!ptsKeys.empty())
        {
            CHECK_EQ(ptsKeys[0U], cttsPts);
        }
        free_avio(&cttsPb);
    }

    {
        MemoryIo io{ make_h264_mkv(true) };
        CLAVFDemuxer demuxer(&lock, &settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.mkv", "matroska"), S_OK);
        const CBaseDemuxer::stream *video{ demuxer.SelectVideoStream() };
        CHECK(video != nullptr);
        if (video)
        {
            CHECK_EQ(demuxer.SetActiveStream(CBaseDemuxer::video, static_cast<int>(video->pid)), S_OK);
        }
        CHECK_EQ(demuxer.Start(), S_OK);
        Packet *mkvPacket{ nullptr };
        CHECK_EQ(next_packet_retry(demuxer, &mkvPacket), S_OK);
        delete mkvPacket;
        UINT keys{ 0U };
        const HRESULT keyHr{ demuxer.GetKeyFrameCount(keys) };
        CHECK((keyHr == S_OK) || (keyHr == S_FALSE));
        CHECK(keys >= 1U);
        std::vector<REFERENCE_TIME> keyTimes(keys, 0);
        UINT got{ keys };
        CHECK_EQ(demuxer.GetKeyFrames(&TIME_FORMAT_MEDIA_TIME, keyTimes.data(), got), S_OK);
        CHECK(got >= 1U);
        free_avio(&pb);
    }

    {
        MemoryIo io{ make_vc1_avi() };
        StubDemuxSettings vc1Settings;
        vc1Settings.vc1TimestampMode = 1;
        CLAVFDemuxer demuxer(&lock, &vc1Settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.avi", "avi"), S_OK);
        demuxer.SettingsChanged(&vc1Settings);
        const CBaseDemuxer::stream *video{ demuxer.SelectVideoStream() };
        CHECK(video != nullptr);
        if (video)
        {
            CHECK_EQ(demuxer.SetActiveStream(CBaseDemuxer::video, static_cast<int>(video->pid)), S_OK);
        }
        CHECK_EQ(demuxer.Start(), S_OK);
        Packet *packet{ nullptr };
        CHECK_EQ(next_packet_retry(demuxer, &packet), S_OK);
        CHECK(packet != nullptr);
        if (packet)
        {
            CHECK((packet->dwFlags & LAV_PACKET_PARSED) != 0U);
            delete packet;
        }
        free_avio(&pb);
    }

    {
        MemoryIo io{ make_vc1_avi() };
        StubDemuxSettings vc1Settings;
        vc1Settings.vc1TimestampMode = 0;
        CLAVFDemuxer demuxer(&lock, &vc1Settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.avi", "avi"), S_OK);
        demuxer.SettingsChanged(&vc1Settings);
        const CBaseDemuxer::stream *video{ demuxer.SelectVideoStream() };
        if (video)
        {
            CHECK_EQ(demuxer.SetActiveStream(CBaseDemuxer::video, static_cast<int>(video->pid)), S_OK);
        }
        CHECK_EQ(demuxer.Start(), S_OK);
        Packet *packet{ nullptr };
        CHECK_EQ(next_packet_retry(demuxer, &packet), S_OK);
        CHECK(packet != nullptr);
        if (packet)
        {
            CHECK((packet->dwFlags & LAV_PACKET_PARSED) == 0U);
            delete packet;
        }
        free_avio(&pb);
    }

    {
        MemoryIo io{ make_flac_cover() };
        CLAVFDemuxer demuxer(&lock, &settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.flac", "flac"), S_OK);
        CHECK(demuxer.ResGetCount() >= 1U);
        CHECK(demuxer.GetStreams(CBaseDemuxer::video) != nullptr);
        if (demuxer.GetStreams(CBaseDemuxer::video))
        {
            CHECK(demuxer.GetStreams(CBaseDemuxer::video)->empty());
        }
        CHECK(demuxer.SelectAudioStream({}) != nullptr);
        free_avio(&pb);
    }

    {
        MemoryIo io{ make_h264_mp4_rotated() };
        CLAVFDemuxer demuxer(&lock, &settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.mp4", "mp4"), S_OK);
        const CBaseDemuxer::stream *video{ demuxer.SelectVideoStream() };
        CHECK(video != nullptr);
        if (video)
        {
            CHECK_EQ(demuxer.SetActiveStream(CBaseDemuxer::video, static_cast<int>(video->pid)), S_OK);
        }
        VARIANT rotation;
        VariantInit(&rotation);
        CHECK_EQ(demuxer.Read(L"rotation", &rotation, nullptr), S_OK);
        CHECK_EQ(rotation.vt, VT_BSTR);
        if ((rotation.vt == VT_BSTR) && rotation.bstrVal)
        {
            const std::wstring text(rotation.bstrVal);
            CHECK((text == L"90") || (text == L"270"));
        }
        VariantClear(&rotation);
        free_avio(&pb);
    }

    {
        const std::vector<BYTE> png{
            137, 80, 78, 71, 13, 10, 26, 10, 0, 0, 0, 13, 73, 72, 68, 82, 0, 0, 0, 8, 0, 0, 0, 8, 8, 2, 0, 0, 0, 75, 109,
            41, 220, 0, 0, 0, 20, 73, 68, 65, 84, 120, 156, 99, 60, 161, 193, 197, 128, 13, 48, 97, 21, 29, 180, 18, 0, 201,
            34, 1, 10, 221, 92, 68, 4, 0, 0, 0, 0, 73, 69, 78, 68, 174, 66, 96, 130};
        MemoryIo io{ png };
        CLAVFDemuxer demuxer(&lock, &settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.png", nullptr), S_OK);
        CHECK(demuxer.SelectVideoStream() != nullptr);
        free_avio(&pb);
    }

    {
        MemoryIo io{ make_mkv_editions() };
        CLAVFDemuxer demuxer(&lock, &settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.mkv", "matroska"), S_OK);
        CHECK_EQ(demuxer.GetNumTitles(), 2);
        WCHAR *name{ nullptr };
        REFERENCE_TIME duration{ 0 };
        CHECK_EQ(demuxer.GetTitleInfo(0, &duration, &name), S_OK);
        CHECK(name != nullptr);
        if (name)
        {
            CHECK(std::wstring(name).find(L"CutA") != std::wstring::npos);
            CoTaskMemFree(name);
        }
        CHECK_EQ(demuxer.SetTitle(1), S_OK);
        CHECK_EQ(demuxer.Start(), S_OK);
        CHECK_EQ(demuxer.Seek(0), S_OK);
        CHECK_EQ(demuxer.GetTitle(), 1);
        free_avio(&pb);
    }

    {
        MemoryIo io{ make_flac_mp2_mkv() };
        StubDemuxSettings quality;
        quality.preferHighQuality = TRUE;
        CLAVFDemuxer demuxer(&lock, &quality);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.mkv", "matroska"), S_OK);
        const CBaseDemuxer::stream *best{ demuxer.SelectAudioStream({}) };
        CHECK(best != nullptr);
        if (best)
        {
            CHECK_EQ(best->pid, 1U);
        }
        free_avio(&pb);
    }

    {
        MemoryIo io{ make_pgs_audio_mkv() };
        StubDemuxSettings pgsSettings;
        pgsSettings.pgsForced = TRUE;
        CLAVFDemuxer demuxer(&lock, &pgsSettings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.mkv", "matroska"), S_OK);
        demuxer.SettingsChanged(&pgsSettings);
        const CBaseDemuxer::stream *french{ demuxer.SelectAudioStream({ "fra" }) };
        CHECK(french != nullptr);
        if (french)
        {
            CHECK_EQ(demuxer.SetActiveStream(CBaseDemuxer::audio, static_cast<int>(french->pid)), S_OK);
        }
        CBaseDemuxer::CStreamList *subs{ demuxer.GetStreams(CBaseDemuxer::subpic) };
        CHECK(subs != nullptr);
        if (subs)
        {
            CBaseDemuxer::stream *forced{ subs->FindStream(FORCED_SUBTITLE_PID) };
            CHECK(forced != nullptr);
            if (forced)
            {
                CHECK((forced->language == "fre") || (forced->language == "fra"));
            }
        }
        free_avio(&pb);
    }
}

namespace
{
const std::vector<BYTE> kDemuxTinyHevc{
    0x00, 0x00, 0x00, 0x01, 0x40, 0x01, 0x0C, 0x01, 0xFF, 0xFF, 0x01, 0x60, 0x00, 0x00, 0x03, 0x00, 0xB0, 0x00, 0x00,
    0x03, 0x00, 0x00, 0x03, 0x00, 0x1E, 0x35, 0x03, 0x00, 0x00, 0x03, 0x00, 0x01, 0x00, 0x00, 0x03, 0x00, 0x19, 0xE8,
    0x00, 0x00, 0x00, 0x01, 0x42, 0x01, 0x01, 0x01, 0x60, 0x00, 0x00, 0x03, 0x00, 0xB0, 0x00, 0x00, 0x03, 0x00, 0x00,
    0x03, 0x00, 0x1E, 0xA0, 0x10, 0x20, 0x20, 0x59, 0x0D, 0x64, 0x91, 0xB6, 0x8C, 0x04, 0x04, 0x00, 0x00, 0x03, 0x00,
    0x04, 0x00, 0x00, 0x03, 0x00, 0x67, 0x5F, 0x08, 0x04, 0x10, 0x00, 0x00, 0x00, 0x01, 0x44, 0x01, 0xC0, 0xF7, 0xE0,
    0x4C, 0x90, 0x00, 0x00, 0x01, 0x26, 0x01, 0xAF, 0x7C, 0xED, 0x83, 0x8F, 0xFF, 0x25, 0x5F, 0x52, 0x18, 0x77, 0xD3,
    0xFB, 0xDB, 0xEB, 0x56, 0xBB, 0xEB, 0x88, 0xBE, 0x09, 0x18};

void append_length_nal(std::vector<BYTE> &out, const std::vector<BYTE> &nal)
{
    out.push_back(static_cast<BYTE>((nal.size() >> 24) & 0xFFU));
    out.push_back(static_cast<BYTE>((nal.size() >> 16) & 0xFFU));
    out.push_back(static_cast<BYTE>((nal.size() >> 8) & 0xFFU));
    out.push_back(static_cast<BYTE>(nal.size() & 0xFFU));
    out.insert(out.end(), nal.begin(), nal.end());
}

std::vector<BYTE> make_hvcc_from_tiny()
{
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
    std::size_t index{ 0U };
    while ((index + 4U) <= kDemuxTinyHevc.size())
    {
        std::size_t start{ kDemuxTinyHevc.size() };
        for (std::size_t i{ index }; (i + 3U) <= kDemuxTinyHevc.size(); ++i)
        {
            if ((kDemuxTinyHevc[i] == 0) && (kDemuxTinyHevc[i + 1U] == 0) && (kDemuxTinyHevc[i + 2U] == 1))
            {
                start = i + 3U;
                break;
            }
            if (((i + 4U) <= kDemuxTinyHevc.size()) && (kDemuxTinyHevc[i] == 0) && (kDemuxTinyHevc[i + 1U] == 0) &&
                (kDemuxTinyHevc[i + 2U] == 0) && (kDemuxTinyHevc[i + 3U] == 1))
            {
                start = i + 4U;
                break;
            }
        }
        if (start >= kDemuxTinyHevc.size())
        {
            break;
        }
        std::size_t next{ kDemuxTinyHevc.size() };
        for (std::size_t i{ start }; (i + 3U) <= kDemuxTinyHevc.size(); ++i)
        {
            if ((kDemuxTinyHevc[i] == 0) && (kDemuxTinyHevc[i + 1U] == 0) &&
                ((kDemuxTinyHevc[i + 2U] == 1) ||
                 (((i + 3U) < kDemuxTinyHevc.size()) && (kDemuxTinyHevc[i + 2U] == 0) && (kDemuxTinyHevc[i + 3U] == 1))))
            {
                next = i;
                break;
            }
        }
        const std::vector<BYTE> nal(kDemuxTinyHevc.begin() + static_cast<std::ptrdiff_t>(start),
                                    kDemuxTinyHevc.begin() + static_cast<std::ptrdiff_t>(next));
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
        index = next;
    }
    appendArray(0x20, vps);
    appendArray(0x21, sps);
    appendArray(0x22, pps);
    return hvcc;
}

std::vector<BYTE> make_hevc_length_packet()
{
    std::vector<BYTE> packet;
    std::size_t index{ 0U };
    while ((index + 4U) <= kDemuxTinyHevc.size())
    {
        std::size_t start{ kDemuxTinyHevc.size() };
        for (std::size_t i{ index }; (i + 3U) <= kDemuxTinyHevc.size(); ++i)
        {
            if ((kDemuxTinyHevc[i] == 0) && (kDemuxTinyHevc[i + 1U] == 0) && (kDemuxTinyHevc[i + 2U] == 1))
            {
                start = i + 3U;
                break;
            }
            if (((i + 4U) <= kDemuxTinyHevc.size()) && (kDemuxTinyHevc[i] == 0) && (kDemuxTinyHevc[i + 1U] == 0) &&
                (kDemuxTinyHevc[i + 2U] == 0) && (kDemuxTinyHevc[i + 3U] == 1))
            {
                start = i + 4U;
                break;
            }
        }
        if (start >= kDemuxTinyHevc.size())
        {
            break;
        }
        std::size_t next{ kDemuxTinyHevc.size() };
        for (std::size_t i{ start }; (i + 3U) <= kDemuxTinyHevc.size(); ++i)
        {
            if ((kDemuxTinyHevc[i] == 0) && (kDemuxTinyHevc[i + 1U] == 0) &&
                ((kDemuxTinyHevc[i + 2U] == 1) ||
                 (((i + 3U) < kDemuxTinyHevc.size()) && (kDemuxTinyHevc[i + 2U] == 0) && (kDemuxTinyHevc[i + 3U] == 1))))
            {
                next = i;
                break;
            }
        }
        const std::vector<BYTE> nal(kDemuxTinyHevc.begin() + static_cast<std::ptrdiff_t>(start),
                                    kDemuxTinyHevc.begin() + static_cast<std::ptrdiff_t>(next));
        if (!nal.empty())
        {
            append_length_nal(packet, nal);
        }
        index = next;
    }
    return packet;
}

std::vector<BYTE> make_dovi_mapping()
{
    const BYTE dvcc[]{ 0x01, 0x00, 0x0E, 0x37, 0x00 };
    std::vector<BYTE> mapping;
    ebml_uint(mapping, 0x41F0U, 1, 1);
    ebml_uint(mapping, 0x41E7U, 0x64766343ULL, 4);
    ebml_bin(mapping, 0x41EDU, dvcc, sizeof(dvcc));
    std::vector<BYTE> master;
    ebml_master(master, 0x41E4U, mapping);
    return master;
}

std::vector<BYTE> make_hevc_dovi_track(const std::uint64_t number, const bool enhancement)
{
    const std::vector<BYTE> extra{ make_hvcc_from_tiny() };
    std::vector<BYTE> video;
    ebml_uint(video, 0xB0U, 128, 1);
    ebml_uint(video, 0xBAU, 128, 1);

    std::vector<BYTE> entry;
    ebml_uint(entry, 0xD7U, number, 1);
    ebml_uint(entry, 0x73C5U, number, 1);
    ebml_uint(entry, 0x83U, 1, 1);
    const BYTE codec[]{ 'V', '_', 'M', 'P', 'E', 'G', 'H', '/', 'I', 'S', 'O', '/', 'H', 'E', 'V', 'C' };
    ebml_bin(entry, 0x86U, codec, sizeof(codec));
    ebml_bin(entry, 0x63A2U, extra.data(), extra.size());
    if (enhancement)
    {
        const std::vector<BYTE> mapping{ make_dovi_mapping() };
        entry.insert(entry.end(), mapping.begin(), mapping.end());
    }
    ebml_master(entry, 0xE0U, video);
    return entry;
}

void append_mkv_block(std::vector<BYTE> &cluster, const BYTE track, const std::int16_t timestamp,
                      const std::vector<BYTE> &packet)
{
    std::vector<BYTE> block;
    block.push_back(track);
    block.push_back(static_cast<BYTE>((static_cast<std::uint16_t>(timestamp) >> 8) & 0xFFU));
    block.push_back(static_cast<BYTE>(static_cast<std::uint16_t>(timestamp) & 0xFFU));
    block.push_back(0x80);
    block.insert(block.end(), packet.begin(), packet.end());
    ebml_bin(cluster, 0xA3U, block.data(), block.size());
}

std::vector<BYTE> make_dovi_rpu_length()
{
    std::vector<BYTE> rpu;
    append_length_nal(rpu, { 0x7C, 0x01, 0x19, 0x08, 0x00 });
    return rpu;
}

bool packet_has_hevc_nal(const Packet *packet, const BYTE nalType)
{
    if ((packet == nullptr) || (packet->GetData() == nullptr) || (packet->GetDataSize() < 6))
    {
        return false;
    }
    const BYTE *data{ packet->GetData() };
    const int size{ packet->GetDataSize() };
    int offset{ 0 };
    while ((offset + 5) <= size)
    {
        const int nalSize{ (static_cast<int>(data[offset]) << 24) | (static_cast<int>(data[offset + 1]) << 16) |
                           (static_cast<int>(data[offset + 2]) << 8) | static_cast<int>(data[offset + 3]) };
        offset += 4;
        if ((nalSize <= 0) || ((offset + nalSize) > size))
        {
            return false;
        }
        if (((data[offset] >> 1) & 0x3F) == nalType)
        {
            return true;
        }
        offset += nalSize;
    }
    return false;
}

bool packet_contains_bytes(const Packet *packet, const BYTE *needle, const std::size_t needleSize)
{
    if ((packet == nullptr) || (packet->GetData() == nullptr) || (needle == nullptr) || (needleSize == 0U))
    {
        return false;
    }
    const BYTE *data{ packet->GetData() };
    const std::size_t size{ static_cast<std::size_t>(packet->GetDataSize()) };
    if (size < needleSize)
    {
        return false;
    }
    for (std::size_t index{ 0U }; (index + needleSize) <= size; ++index)
    {
        if (std::memcmp(data + index, needle, needleSize) == 0)
        {
            return true;
        }
    }
    return false;
}

std::vector<BYTE> make_dovi_dual_mkv()
{
    std::vector<BYTE> info;
    ebml_uint(info, 0x2AD7B1U, 1000000, 3);
    std::vector<BYTE> tracks;
    const std::vector<BYTE> base{ make_hevc_dovi_track(1, false) };
    const std::vector<BYTE> enhancement{ make_hevc_dovi_track(2, true) };
    ebml_master(tracks, 0xAEU, base);
    ebml_master(tracks, 0xAEU, enhancement);

    std::vector<BYTE> cluster;
    ebml_uint(cluster, 0xE7U, 0, 1);
    const std::vector<BYTE> bl{ make_hevc_length_packet() };
    const std::vector<BYTE> rpu{ make_dovi_rpu_length() };
    for (int frame{ 0 }; frame < 8; ++frame)
    {
        const std::int16_t timestamp{ static_cast<std::int16_t>(frame * 40) };
        append_mkv_block(cluster, 0x81, timestamp, bl);
        append_mkv_block(cluster, 0x82, timestamp, rpu);
    }
    return wrap_mkv(info, tracks, cluster);
}

std::vector<BYTE> make_dovi_split_mkv()
{
    std::vector<BYTE> info;
    ebml_uint(info, 0x2AD7B1U, 1000000, 3);
    std::vector<BYTE> tracks;
    const std::vector<BYTE> base{ make_hevc_dovi_track(1, true) };
    ebml_master(tracks, 0xAEU, base);

    std::vector<BYTE> packet{ make_hevc_length_packet() };
    append_length_nal(packet, { 0x7E, 0x01, 0x26, 0x01, 0xAF });
    append_length_nal(packet, { 0x7C, 0x01, 0x19, 0x08, 0x00 });

    std::vector<BYTE> cluster;
    ebml_uint(cluster, 0xE7U, 0, 1);
    for (int frame{ 0 }; frame < 8; ++frame)
    {
        append_mkv_block(cluster, 0x81, static_cast<std::int16_t>(frame * 40), packet);
    }
    return wrap_mkv(info, tracks, cluster);
}

std::vector<BYTE> make_hevc_dovi_track_annexb(const std::uint64_t number, const bool enhancement)
{
    std::vector<BYTE> video;
    ebml_uint(video, 0xB0U, 128, 1);
    ebml_uint(video, 0xBAU, 128, 1);

    std::vector<BYTE> entry;
    ebml_uint(entry, 0xD7U, number, 1);
    ebml_uint(entry, 0x73C5U, number, 1);
    ebml_uint(entry, 0x83U, 1, 1);
    const BYTE codec[]{ 'V', '_', 'M', 'P', 'E', 'G', 'H', '/', 'I', 'S', 'O', '/', 'H', 'E', 'V', 'C' };
    ebml_bin(entry, 0x86U, codec, sizeof(codec));
    if (enhancement)
    {
        const std::vector<BYTE> mapping{ make_dovi_mapping() };
        entry.insert(entry.end(), mapping.begin(), mapping.end());
    }
    ebml_master(entry, 0xE0U, video);
    return entry;
}

std::vector<BYTE> make_dovi_dual_annexb_mkv()
{
    std::vector<BYTE> info;
    ebml_uint(info, 0x2AD7B1U, 1000000, 3);
    std::vector<BYTE> tracks;
    const std::vector<BYTE> base{ make_hevc_dovi_track_annexb(1, false) };
    const std::vector<BYTE> enhancement{ make_hevc_dovi_track_annexb(2, true) };
    ebml_master(tracks, 0xAEU, base);
    ebml_master(tracks, 0xAEU, enhancement);

    std::vector<BYTE> cluster;
    ebml_uint(cluster, 0xE7U, 0, 1);
    const std::vector<BYTE> bl{ kDemuxTinyHevc };
    const std::vector<BYTE> rpu{ 0x00, 0x00, 0x00, 0x01, 0x7C, 0x01, 0x19, 0x08, 0x00 };
    for (int frame{ 0 }; frame < 8; ++frame)
    {
        const std::int16_t timestamp{ static_cast<std::int16_t>(frame * 40) };
        append_mkv_block(cluster, 0x81, timestamp, bl);
        append_mkv_block(cluster, 0x82, timestamp, rpu);
    }
    return wrap_mkv(info, tracks, cluster);
}

bool packet_has_annexb_hevc_nal(const Packet *packet, const BYTE nalType)
{
    if ((packet == nullptr) || (packet->GetData() == nullptr) || (packet->GetDataSize() < 6))
    {
        return false;
    }
    const BYTE *data{ packet->GetData() };
    const int size{ packet->GetDataSize() };
    for (int offset{ 0 }; (offset + 5) <= size; ++offset)
    {
        if ((data[offset] == 0x00) && (data[offset + 1] == 0x00) && (data[offset + 2] == 0x00) &&
            (data[offset + 3] == 0x01) && (((data[offset + 4] >> 1) & 0x3F) == nalType))
        {
            return true;
        }
        if ((data[offset] == 0x00) && (data[offset + 1] == 0x00) && (data[offset + 2] == 0x01) &&
            (((data[offset + 3] >> 1) & 0x3F) == nalType))
        {
            return true;
        }
    }
    return false;
}

std::vector<BYTE> make_dovi_split_mp4()
{
    std::vector<BYTE> sample{ make_hevc_length_packet() };
    append_length_nal(sample, { 0x7E, 0x01, 0x26, 0x01, 0xAF });
    append_length_nal(sample, { 0x7C, 0x01, 0x19, 0x08, 0x00 });
    const std::uint32_t sampleSize{ static_cast<std::uint32_t>(sample.size()) };
    const std::vector<BYTE> hvcc{ make_hvcc_from_tiny() };
    std::vector<BYTE> hvcC;
    mp4_box(hvcC, "hvcC", hvcc);
    const BYTE dvcc[]{ 0x01, 0x00, 0x0E, 0x37, 0x00 };
    std::vector<BYTE> dvcCPayload(dvcc, dvcc + sizeof(dvcc));
    std::vector<BYTE> dvcC;
    mp4_box(dvcC, "dvcC", dvcCPayload);

    std::vector<BYTE> hvc1(78U, 0);
    hvc1[6U] = 0;
    hvc1[7U] = 1;
    hvc1[24U] = 0;
    hvc1[25U] = 128;
    hvc1[26U] = 0;
    hvc1[27U] = 128;
    hvc1[28U] = 0x00;
    hvc1[29U] = 0x48;
    hvc1[32U] = 0x00;
    hvc1[33U] = 0x48;
    hvc1[40U] = 0;
    hvc1[41U] = 1;
    hvc1[74U] = 0;
    hvc1[75U] = 24;
    hvc1[76U] = 0xFF;
    hvc1[77U] = 0xFF;
    hvc1.insert(hvc1.end(), hvcC.begin(), hvcC.end());
    hvc1.insert(hvc1.end(), dvcC.begin(), dvcC.end());

    std::vector<BYTE> stsd;
    be32(stsd, 0);
    be32(stsd, 1);
    mp4_box(stsd, "hvc1", hvc1);

    std::vector<BYTE> stts;
    be32(stts, 0);
    be32(stts, 1);
    be32(stts, 8);
    be32(stts, 1000);

    std::vector<BYTE> stsc;
    be32(stsc, 0);
    be32(stsc, 1);
    be32(stsc, 1);
    be32(stsc, 8);
    be32(stsc, 1);

    std::vector<BYTE> stsz;
    be32(stsz, 0);
    be32(stsz, 0);
    be32(stsz, 8);
    for (int sampleIndex{ 0 }; sampleIndex < 8; ++sampleIndex)
    {
        be32(stsz, sampleSize);
    }

    std::vector<BYTE> stco;
    be32(stco, 0);
    be32(stco, 1);
    be32(stco, 0);

    std::vector<BYTE> stbl;
    mp4_box(stbl, "stsd", stsd);
    mp4_box(stbl, "stts", stts);
    mp4_box(stbl, "stsc", stsc);
    mp4_box(stbl, "stsz", stsz);
    mp4_box(stbl, "stco", stco);

    std::vector<BYTE> dref;
    be32(dref, 0);
    be32(dref, 1);
    std::vector<BYTE> url;
    be32(url, 1);
    mp4_box(dref, "url ", url);
    std::vector<BYTE> dinf;
    mp4_box(dinf, "dref", dref);

    std::vector<BYTE> vmhd(12U, 0);
    vmhd[3U] = 1;

    std::vector<BYTE> minf;
    mp4_box(minf, "vmhd", vmhd);
    mp4_box(minf, "dinf", dinf);
    mp4_box(minf, "stbl", stbl);

    std::vector<BYTE> mdhd(24U, 0);
    mdhd[14U] = 0x03;
    mdhd[15U] = 0xE8;
    mdhd[18U] = 0x1F;
    mdhd[19U] = 0x40;
    mdhd[20U] = 0x55;
    mdhd[21U] = 0xC4;

    std::vector<BYTE> hdlr(25U, 0);
    hdlr[8U] = 'v';
    hdlr[9U] = 'i';
    hdlr[10U] = 'd';
    hdlr[11U] = 'e';

    std::vector<BYTE> mdia;
    mp4_box(mdia, "mdhd", mdhd);
    mp4_box(mdia, "hdlr", hdlr);
    mp4_box(mdia, "minf", minf);

    std::vector<BYTE> tkhd(84U, 0);
    tkhd[3U] = 7;
    tkhd[12U] = 1;
    tkhd[22U] = 0x1F;
    tkhd[23U] = 0x40;
    tkhd[40U] = 0x00;
    tkhd[41U] = 0x01;
    tkhd[56U] = 0x00;
    tkhd[57U] = 0x01;
    tkhd[72U] = 0x40;
    tkhd[76U] = 0;
    tkhd[77U] = 128;
    tkhd[80U] = 0;
    tkhd[81U] = 128;

    std::vector<BYTE> trakPayload;
    mp4_box(trakPayload, "tkhd", tkhd);
    mp4_box(trakPayload, "mdia", mdia);

    std::vector<BYTE> mvhd(100U, 0);
    mvhd[14U] = 0x03;
    mvhd[15U] = 0xE8;
    mvhd[18U] = 0x1F;
    mvhd[19U] = 0x40;
    mvhd[20U] = 0x00;
    mvhd[21U] = 0x01;
    mvhd[36U] = 0x00;
    mvhd[37U] = 0x01;
    mvhd[52U] = 0x00;
    mvhd[53U] = 0x01;
    mvhd[68U] = 0x40;
    mvhd[96U] = 2;

    std::vector<BYTE> moovPayload;
    mp4_box(moovPayload, "mvhd", mvhd);
    mp4_box(moovPayload, "trak", trakPayload);
    std::vector<BYTE> moov;
    mp4_box(moov, "moov", moovPayload);

    std::vector<BYTE> ftyp;
    ftyp.insert(ftyp.end(), { 'i', 's', 'o', 'm' });
    be32(ftyp, 0x200);
    ftyp.insert(ftyp.end(), { 'i', 's', 'o', 'm', 'i', 's', 'o', '2', 'h', 'v', 'c', '1', 'm', 'p', '4', '1' });
    std::vector<BYTE> ftypBox;
    mp4_box(ftypBox, "ftyp", ftyp);

    std::vector<BYTE> mdatPayload;
    for (int sampleIndex{ 0 }; sampleIndex < 8; ++sampleIndex)
    {
        mdatPayload.insert(mdatPayload.end(), sample.begin(), sample.end());
    }
    std::vector<BYTE> mdatBox;
    mp4_box(mdatBox, "mdat", mdatPayload);

    const std::uint32_t chunkOffset{ static_cast<std::uint32_t>(ftypBox.size() + 8U) };
    patch_mp4_stco(moov, { chunkOffset });

    std::vector<BYTE> out{ ftypBox };
    out.insert(out.end(), mdatBox.begin(), mdatBox.end());
    out.insert(out.end(), moov.begin(), moov.end());
    return out;
}

std::vector<BYTE> make_hevc_mp4(const bool withCtts = false)
{
    std::vector<BYTE> mp4{ make_h264_mp4(withCtts) };
    bool skippedFtyp{ false };
    for (std::size_t i{ 0U }; (i + 4U) <= mp4.size(); ++i)
    {
        if ((mp4[i] == 'a') && (mp4[i + 1U] == 'v') && (mp4[i + 2U] == 'c') && (mp4[i + 3U] == '1'))
        {
            if (!skippedFtyp)
            {
                skippedFtyp = true;
                continue;
            }
            mp4[i] = 'h';
            mp4[i + 1U] = 'v';
            mp4[i + 2U] = 'c';
            mp4[i + 3U] = '1';
        }
        if ((mp4[i] == 'a') && (mp4[i + 1U] == 'v') && (mp4[i + 2U] == 'c') && (mp4[i + 3U] == 'C'))
        {
            mp4[i] = 'h';
            mp4[i + 1U] = 'v';
            mp4[i + 2U] = 'c';
            mp4[i + 3U] = 'C';
        }
    }
    return mp4;
}

std::vector<BYTE> make_mpegts_dts_only()
{
    std::vector<BYTE> ts{ make_mpegts() };
    for (std::size_t i{ 0U }; (i + 14U) < ts.size(); ++i)
    {
        if ((ts[i] == 0x00) && (ts[i + 1U] == 0x00) && (ts[i + 2U] == 0x01) && (ts[i + 3U] == 0xE0) &&
            (ts[i + 6U] == 0x80) && (ts[i + 7U] == 0x80) && (ts[i + 8U] == 0x05))
        {
            ts[i + 7U] = 0x40;
        }
    }
    return ts;
}

std::vector<BYTE> make_h264_avi_annexb()
{
    const std::vector<BYTE> extra{ make_annexb_extra() };
    const std::vector<BYTE> frame{ h264_packet(false) };
    const int width{ 64 };
    const int height{ 64 };

    std::vector<BYTE> strf;
    leftover_append_u32(strf, 40);
    leftover_append_u32(strf, static_cast<std::uint32_t>(width));
    leftover_append_u32(strf, static_cast<std::uint32_t>(height));
    leftover_append_u16(strf, 1);
    leftover_append_u16(strf, 24);
    leftover_append_fourcc(strf, "H264");
    leftover_append_u32(strf, static_cast<std::uint32_t>(frame.size()));
    leftover_append_u32(strf, 0);
    leftover_append_u32(strf, 0);
    leftover_append_u32(strf, 0);
    leftover_append_u32(strf, 0);
    strf.insert(strf.end(), extra.begin(), extra.end());

    std::vector<BYTE> strh;
    leftover_append_fourcc(strh, "vids");
    leftover_append_fourcc(strh, "H264");
    leftover_append_u32(strh, 0);
    leftover_append_u16(strh, 0);
    leftover_append_u16(strh, 0);
    leftover_append_u32(strh, 0);
    leftover_append_u32(strh, 1);
    leftover_append_u32(strh, 25);
    leftover_append_u32(strh, 0);
    leftover_append_u32(strh, 1);
    leftover_append_u32(strh, static_cast<std::uint32_t>(frame.size()));
    leftover_append_u32(strh, 0xFFFFFFFFU);
    leftover_append_u32(strh, 0);
    leftover_append_u16(strh, 0);
    leftover_append_u16(strh, 0);
    leftover_append_u16(strh, static_cast<std::uint16_t>(width));
    leftover_append_u16(strh, static_cast<std::uint16_t>(height));

    std::vector<BYTE> strl{ leftover_chunk("strh", strh) };
    const auto strfChunk{ leftover_chunk("strf", strf) };
    strl.insert(strl.end(), strfChunk.begin(), strfChunk.end());

    std::vector<BYTE> avih(56U, 0);
    avih[0U] = 0xA0;
    avih[1U] = 0x86;
    avih[2U] = 0x01;
    avih[12U] = 0x10;
    avih[24U] = 1;
    avih[32U] = static_cast<BYTE>(width);
    avih[36U] = static_cast<BYTE>(height);

    std::vector<BYTE> hdrl{ leftover_chunk("avih", avih) };
    const auto strlList{ leftover_list("strl", strl) };
    hdrl.insert(hdrl.end(), strlList.begin(), strlList.end());

    std::vector<BYTE> movi{ leftover_chunk("00dc", frame) };

    std::vector<BYTE> avi;
    leftover_append_fourcc(avi, "RIFF");
    const auto hdrlList{ leftover_list("hdrl", hdrl) };
    const auto moviList{ leftover_list("movi", movi) };
    leftover_append_u32(avi, static_cast<std::uint32_t>(4U + hdrlList.size() + moviList.size()));
    leftover_append_fourcc(avi, "AVI ");
    avi.insert(avi.end(), hdrlList.begin(), hdrlList.end());
    avi.insert(avi.end(), moviList.begin(), moviList.end());
    return avi;
}

std::vector<BYTE> make_3dplane_mkv()
{
    const std::array<BYTE, 22U> pgs{{ 0x16, 0x00, 0x13, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
                                      0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 }};

    std::vector<BYTE> info;
    ebml_uint(info, 0x2AD7B1U, 1000000, 3);

    std::vector<BYTE> entry;
    ebml_uint(entry, 0xD7U, 1, 1);
    ebml_uint(entry, 0x73C5U, 1, 1);
    ebml_uint(entry, 0x83U, 0x11, 1);
    const BYTE codec[]{ 'S', '_', 'H', 'D', 'M', 'V', '/', 'P', 'G', 'S' };
    ebml_bin(entry, 0x86U, codec, sizeof(codec));

    std::vector<BYTE> tracks;
    ebml_master(tracks, 0xAEU, entry);

    std::vector<BYTE> block;
    block.push_back(0x81);
    block.push_back(0);
    block.push_back(0);
    block.push_back(0x80);
    block.insert(block.end(), pgs.begin(), pgs.end());

    std::vector<BYTE> cluster;
    ebml_uint(cluster, 0xE7U, 0, 1);
    ebml_bin(cluster, 0xA3U, block.data(), block.size());

    std::vector<BYTE> targets;
    ebml_uint(targets, 0x63C5U, 1, 1);
    const BYTE tagName[]{ '3', 'd', '-', 'p', 'l', 'a', 'n', 'e' };
    const BYTE tagValue[]{ '0' };
    std::vector<BYTE> simple;
    ebml_bin(simple, 0x45A3U, tagName, sizeof(tagName));
    ebml_bin(simple, 0x4487U, tagValue, sizeof(tagValue));
    std::vector<BYTE> tag;
    ebml_master(tag, 0x63C0U, targets);
    ebml_master(tag, 0x67C8U, simple);
    std::vector<BYTE> tags;
    ebml_master(tags, 0x7373U, tag);
    return wrap_mkv(info, tracks, cluster, nullptr, &tags);
}

std::vector<BYTE> make_truehd_mkv()
{
    std::vector<BYTE> info;
    ebml_uint(info, 0x2AD7B1U, 1000000, 3);

    std::vector<BYTE> tracks;
    const std::vector<BYTE> audio{ make_audio_track(1, "A_TRUEHD", "eng", nullptr) };
    ebml_master(tracks, 0xAEU, audio);

    std::vector<BYTE> cluster;
    ebml_uint(cluster, 0xE7U, 0, 1);
    const std::vector<BYTE> frames(kTrueHdFrames.begin(), kTrueHdFrames.end());
    append_mkv_block(cluster, 0x81, 0, frames);
    return wrap_mkv(info, tracks, cluster);
}

std::vector<BYTE> make_vvc_mp4(const bool withCtts = false)
{
    std::vector<BYTE> mp4{ make_hevc_mp4(withCtts) };
    for (std::size_t i{ 0U }; (i + 4U) <= mp4.size(); ++i)
    {
        if ((mp4[i] == 'h') && (mp4[i + 1U] == 'v') && (mp4[i + 2U] == 'c') && (mp4[i + 3U] == '1'))
        {
            mp4[i] = 'v';
            mp4[i + 1U] = 'v';
            mp4[i + 2U] = 'c';
            mp4[i + 3U] = '1';
        }
        if ((mp4[i] == 'h') && (mp4[i + 1U] == 'v') && (mp4[i + 2U] == 'c') && (mp4[i + 3U] == 'C'))
        {
            mp4[i] = 'v';
            mp4[i + 1U] = 'v';
            mp4[i + 2U] = 'c';
            mp4[i + 3U] = 'C';
        }
    }
    return mp4;
}

std::vector<BYTE> make_fd_pes(const BYTE *payload, const std::size_t payloadSize, const bool ac3Substream)
{
    std::vector<BYTE> pes{ 0x00, 0x00, 0x01, 0xFD, 0x00, 0x00, 0x80, static_cast<BYTE>(ac3Substream ? 0x01 : 0x00),
                           static_cast<BYTE>(ac3Substream ? 0x03 : 0x00) };
    if (ac3Substream)
    {
        pes.push_back(0x01);
        pes.push_back(0x01);
        pes.push_back(0x76);
    }
    pes.insert(pes.end(), payload, payload + payloadSize);
    const int pesLen{ static_cast<int>(pes.size() - 6U) };
    pes[4U] = static_cast<BYTE>((pesLen >> 8) & 0xFF);
    pes[5U] = static_cast<BYTE>(pesLen & 0xFF);
    return pes;
}

std::vector<BYTE> make_hdmv_truehd_ts()
{
    std::vector<BYTE> out;
    std::uint8_t ccPat{ 0 };
    std::uint8_t ccPmt{ 0 };
    std::uint8_t ccAudio{ 0 };

    std::vector<BYTE> pat{ 0x00, 0x00, 0xB0, 0x0D, 0x00, 0x01, 0xC1, 0x00, 0x00, 0x00, 0x01, 0xE1, 0x00 };
    append_crc(pat);
    pat.resize(184U, 0xFF);

    std::vector<BYTE> pmtBody{ 0x00, 0x01, 0xC1, 0x00, 0x00, 0xF1, 0x00, 0xF0, 0x06, 0x05, 0x04, 'H', 'D', 'M', 'V',
                               0x83, 0xF1, 0x00, 0xF0, 0x06, 0x0A, 0x04, 'e',  'n',  'g',  0x00 };
    std::vector<BYTE> pmt{ 0x00, 0x02, 0xB0, static_cast<BYTE>(pmtBody.size() + 4U) };
    pmt.insert(pmt.end(), pmtBody.begin(), pmtBody.end());
    append_crc(pmt);
    pmt.resize(184U, 0xFF);

    const std::vector<BYTE> truehdPes{ make_fd_pes(kTrueHdFrames.data(), kTrueHdFrames.size(), false) };
    const std::vector<BYTE> ac3Pes{ make_fd_pes(kAc3Frame.data(), kAc3Frame.size(), true) };

    ts_packet(out, 0, true, ccPat, pat.data(), 184);
    ts_packet(out, 0x100, true, ccPmt, pmt.data(), 184);
    for (int i{ 0 }; i < 8; ++i)
    {
        ts_packet(out, 0, true, ccPat, pat.data(), 184);
        ts_packet(out, 0x100, true, ccPmt, pmt.data(), 184);
        ts_payload(out, 0x1100, ccAudio, truehdPes);
        ts_payload(out, 0x1100, ccAudio, ac3Pes);
    }
    return out;
}

std::vector<BYTE> make_vc1_mkv()
{
    std::vector<BYTE> info;
    ebml_uint(info, 0x2AD7B1U, 1000000, 3);

    std::vector<BYTE> bitmap(40U, 0);
    bitmap[0U] = 40;
    bitmap[4U] = 16;
    bitmap[8U] = 16;
    bitmap[12U] = 1;
    bitmap[14U] = 24;
    bitmap[16U] = 'W';
    bitmap[17U] = 'V';
    bitmap[18U] = 'C';
    bitmap[19U] = '1';

    std::vector<BYTE> video;
    ebml_uint(video, 0xB0U, 16, 1);
    ebml_uint(video, 0xBAU, 16, 1);

    std::vector<BYTE> entry;
    ebml_uint(entry, 0xD7U, 1, 1);
    ebml_uint(entry, 0x73C5U, 1, 1);
    ebml_uint(entry, 0x83U, 1, 1);
    const BYTE codec[]{ 'V', '_', 'M', 'S', '/', 'V', 'F', 'W', '/', 'F', 'O', 'U', 'R', 'C', 'C' };
    ebml_bin(entry, 0x86U, codec, sizeof(codec));
    ebml_bin(entry, 0x63A2U, bitmap.data(), bitmap.size());
    ebml_master(entry, 0xE0U, video);

    std::vector<BYTE> tracks;
    ebml_master(tracks, 0xAEU, entry);

    std::vector<BYTE> cluster;
    ebml_uint(cluster, 0xE7U, 0, 1);
    const std::vector<BYTE> frame{ 0x00, 0x00, 0x01, 0x0D, 0x00 };
    append_mkv_block(cluster, 0x81, 40, frame);
    return wrap_mkv(info, tracks, cluster);
}

std::vector<BYTE> make_mkv_attachment()
{
    std::vector<BYTE> info;
    ebml_uint(info, 0x2AD7B1U, 1000000, 3);

    std::vector<BYTE> tracks;
    ebml_master(tracks, 0xAEU, make_h264_track(1, 64, 64, true));

    std::vector<BYTE> cluster;
    ebml_uint(cluster, 0xE7U, 0, 1);
    append_mkv_block(cluster, 0x81, 0, h264_packet(true));

    const BYTE name[]{ 'c', 'o', 'v', 'e', 'r', '.', 'p', 'n', 'g' };
    const BYTE mime[]{ 'i', 'm', 'a', 'g', 'e', '/', 'p', 'n', 'g' };
    const BYTE data[]{ 0x89, 0x50, 0x4E, 0x47 };
    std::vector<BYTE> file;
    ebml_bin(file, 0x466EU, name, sizeof(name));
    ebml_bin(file, 0x4660U, mime, sizeof(mime));
    ebml_bin(file, 0x465CU, data, sizeof(data));
    std::vector<BYTE> attached;
    ebml_master(attached, 0x61A7U, file);

    std::vector<BYTE> segment;
    ebml_master(segment, 0x1549A966U, info);
    ebml_master(segment, 0x1654AE6BU, tracks);
    ebml_master(segment, 0x1941A469U, attached);
    ebml_master(segment, 0x1F43B675U, cluster);

    std::vector<BYTE> out;
    const std::vector<BYTE> ebml{ make_mkv_header() };
    ebml_master(out, 0x1A45DFA3U, ebml);
    ebml_id(out, 0x18538067U);
    out.push_back(0x01);
    out.push_back(0xFF);
    out.push_back(0xFF);
    out.push_back(0xFF);
    out.push_back(0xFF);
    out.push_back(0xFF);
    out.push_back(0xFF);
    out.push_back(0xFF);
    out.insert(out.end(), segment.begin(), segment.end());
    return out;
}

void append_mpeg_start(std::vector<BYTE> &out, const BYTE code)
{
    out.push_back(0);
    out.push_back(0);
    out.push_back(1);
    out.push_back(code);
}

std::vector<BYTE> make_mpeg1_es()
{
    std::vector<BYTE> out;
    append_mpeg_start(out, 0xB3);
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

    append_mpeg_start(out, 0xB8);
    BitWriter gop;
    gop.write(0, 25);
    gop.write(1, 1);
    gop.write(0, 1);
    gop.pad();
    out.insert(out.end(), gop.bytes().begin(), gop.bytes().end());

    append_mpeg_start(out, 0x00);
    BitWriter pic;
    pic.write(0, 10);
    pic.write(1, 3);
    pic.write(0xFFFF, 16);
    pic.write(0, 1);
    pic.pad();
    out.insert(out.end(), pic.bytes().begin(), pic.bytes().end());

    append_mpeg_start(out, 0x01);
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

    append_mpeg_start(out, 0xB7);
    return out;
}

std::vector<BYTE> make_mpeg2_dts_ts()
{
    std::vector<BYTE> out;
    std::uint8_t ccPat{ 0 };
    std::uint8_t ccPmt{ 0 };
    std::uint8_t ccVid{ 0 };

    std::vector<BYTE> pat{ 0x00, 0x00, 0xB0, 0x0D, 0x00, 0x01, 0xC1, 0x00, 0x00, 0x00, 0x01, 0xE1, 0x00 };
    append_crc(pat);
    pat.resize(184U, 0xFF);
    ts_packet(out, 0, true, ccPat, pat.data(), 184);

    std::vector<BYTE> pmt{ 0x00, 0x02, 0xB0, 0x12, 0x00, 0x01, 0xC1, 0x00, 0x00, 0xF0, 0x00, 0xF0, 0x00, 0x02, 0xF1,
                           0x00, 0xF0, 0x00 };
    append_crc(pmt);
    pmt.resize(184U, 0xFF);
    ts_packet(out, 0x100, true, ccPmt, pmt.data(), 184);

    std::vector<BYTE> pes{ 0x00, 0x00, 0x01, 0xE0, 0x00, 0x00, 0x80, 0x40, 0x05, 0x21, 0x00, 0x01, 0x00, 0x01 };
    pes.insert(pes.end(), kMpeg2Interlaced.begin(), kMpeg2Interlaced.end());
    for (int i{ 0 }; i < 8; ++i)
    {
        ts_packet(out, 0, true, ccPat, pat.data(), 184);
        ts_packet(out, 0x100, true, ccPmt, pmt.data(), 184);
        ts_payload(out, 0x1100, ccVid, pes);
    }
    return out;
}

std::vector<BYTE> make_frag_h264_mp4()
{
    const std::vector<BYTE> sample{ h264_packet(true) };
    const std::vector<BYTE> avcc{ make_avcc() };

    std::vector<BYTE> avcC;
    mp4_box(avcC, "avcC", avcc);

    std::vector<BYTE> avc1(78U, 0);
    avc1[6U] = 0;
    avc1[7U] = 1;
    avc1[24U] = 0;
    avc1[25U] = 64;
    avc1[26U] = 0;
    avc1[27U] = 64;
    avc1[28U] = 0x00;
    avc1[29U] = 0x48;
    avc1[32U] = 0x00;
    avc1[33U] = 0x48;
    avc1[40U] = 0;
    avc1[41U] = 1;
    avc1[74U] = 0;
    avc1[75U] = 24;
    avc1[76U] = 0xFF;
    avc1[77U] = 0xFF;
    avc1.insert(avc1.end(), avcC.begin(), avcC.end());

    std::vector<BYTE> stsd;
    be32(stsd, 0);
    be32(stsd, 1);
    mp4_box(stsd, "avc1", avc1);

    std::vector<BYTE> stts;
    be32(stts, 0);
    be32(stts, 0);

    std::vector<BYTE> stsc;
    be32(stsc, 0);
    be32(stsc, 0);

    std::vector<BYTE> stsz;
    be32(stsz, 0);
    be32(stsz, 0);
    be32(stsz, 0);

    std::vector<BYTE> stco;
    be32(stco, 0);
    be32(stco, 0);

    std::vector<BYTE> stbl;
    mp4_box(stbl, "stsd", stsd);
    mp4_box(stbl, "stts", stts);
    mp4_box(stbl, "stsc", stsc);
    mp4_box(stbl, "stsz", stsz);
    mp4_box(stbl, "stco", stco);

    std::vector<BYTE> dref;
    be32(dref, 0);
    be32(dref, 1);
    std::vector<BYTE> url;
    be32(url, 1);
    mp4_box(dref, "url ", url);
    std::vector<BYTE> dinf;
    mp4_box(dinf, "dref", dref);

    std::vector<BYTE> vmhd(12U, 0);
    vmhd[3U] = 1;

    std::vector<BYTE> minf;
    mp4_box(minf, "vmhd", vmhd);
    mp4_box(minf, "dinf", dinf);
    mp4_box(minf, "stbl", stbl);

    std::vector<BYTE> mdhd(24U, 0);
    mdhd[14U] = 0x03;
    mdhd[15U] = 0xE8;
    mdhd[18U] = 0x03;
    mdhd[19U] = 0xE8;
    mdhd[20U] = 0x55;
    mdhd[21U] = 0xC4;

    std::vector<BYTE> hdlr(25U, 0);
    hdlr[8U] = 'v';
    hdlr[9U] = 'i';
    hdlr[10U] = 'd';
    hdlr[11U] = 'e';

    std::vector<BYTE> mdia;
    mp4_box(mdia, "mdhd", mdhd);
    mp4_box(mdia, "hdlr", hdlr);
    mp4_box(mdia, "minf", minf);

    std::vector<BYTE> tkhd(84U, 0);
    tkhd[3U] = 7;
    tkhd[12U] = 1;
    tkhd[22U] = 0x03;
    tkhd[23U] = 0xE8;
    tkhd[40U] = 0x00;
    tkhd[41U] = 0x01;
    tkhd[56U] = 0x00;
    tkhd[57U] = 0x01;
    tkhd[72U] = 0x40;
    tkhd[76U] = 0;
    tkhd[77U] = 64;
    tkhd[80U] = 0;
    tkhd[81U] = 64;

    std::vector<BYTE> trak;
    mp4_box(trak, "tkhd", tkhd);
    mp4_box(trak, "mdia", mdia);

    std::vector<BYTE> mvhd(100U, 0);
    mvhd[14U] = 0x03;
    mvhd[15U] = 0xE8;
    mvhd[18U] = 0x03;
    mvhd[19U] = 0xE8;
    mvhd[20U] = 0x00;
    mvhd[21U] = 0x01;
    mvhd[36U] = 0x00;
    mvhd[37U] = 0x01;
    mvhd[52U] = 0x00;
    mvhd[53U] = 0x01;
    mvhd[68U] = 0x40;
    mvhd[96U] = 2;

    std::vector<BYTE> trex;
    be32(trex, 0);
    be32(trex, 1);
    be32(trex, 1);
    be32(trex, 0);
    be32(trex, 0);
    be32(trex, 0);
    std::vector<BYTE> trexBox;
    mp4_box(trexBox, "trex", trex);
    std::vector<BYTE> mvex;
    mp4_box(mvex, "mvex", trexBox);

    std::vector<BYTE> moovPayload;
    mp4_box(moovPayload, "mvhd", mvhd);
    mp4_box(moovPayload, "trak", trak);
    moovPayload.insert(moovPayload.end(), mvex.begin(), mvex.end());
    std::vector<BYTE> moov;
    mp4_box(moov, "moov", moovPayload);

    std::vector<BYTE> mfhd;
    be32(mfhd, 0);
    be32(mfhd, 1);

    std::vector<BYTE> tfhd;
    be32(tfhd, 0x020000U);
    be32(tfhd, 1);

    std::vector<BYTE> tfdt;
    be32(tfdt, 0);
    be32(tfdt, 0);

    std::vector<BYTE> trun;
    be32(trun, 0x000705U);
    be32(trun, 1);
    be32(trun, 0);
    be32(trun, 0x02000000U);
    be32(trun, 1000);
    be32(trun, static_cast<std::uint32_t>(sample.size()));

    std::vector<BYTE> trafPayload;
    mp4_box(trafPayload, "tfhd", tfhd);
    mp4_box(trafPayload, "tfdt", tfdt);
    mp4_box(trafPayload, "trun", trun);

    std::vector<BYTE> moofPayload;
    mp4_box(moofPayload, "mfhd", mfhd);
    mp4_box(moofPayload, "traf", trafPayload);
    std::vector<BYTE> moof;
    mp4_box(moof, "moof", moofPayload);

    const std::uint32_t dataOffset{ static_cast<std::uint32_t>(moof.size() + 8U) };
    for (std::size_t i{ 0U }; (i + 12U) < moof.size(); ++i)
    {
        if ((moof[i] == 't') && (moof[i + 1U] == 'r') && (moof[i + 2U] == 'u') && (moof[i + 3U] == 'n'))
        {
            moof[i + 12U] = static_cast<BYTE>((dataOffset >> 24) & 0xFFU);
            moof[i + 13U] = static_cast<BYTE>((dataOffset >> 16) & 0xFFU);
            moof[i + 14U] = static_cast<BYTE>((dataOffset >> 8) & 0xFFU);
            moof[i + 15U] = static_cast<BYTE>(dataOffset & 0xFFU);
            break;
        }
    }

    std::vector<BYTE> ftyp;
    ftyp.insert(ftyp.end(), { 'i', 's', 'o', 'm' });
    be32(ftyp, 0x200);
    ftyp.insert(ftyp.end(), { 'i', 's', 'o', 'm', 'i', 's', 'o', '2', 'a', 'v', 'c', '1', 'm', 'p', '4', '1' });
    std::vector<BYTE> ftypBox;
    mp4_box(ftypBox, "ftyp", ftyp);

    std::vector<BYTE> mdatBox;
    mp4_box(mdatBox, "mdat", sample);

    std::vector<BYTE> out;
    out.insert(out.end(), ftypBox.begin(), ftypBox.end());
    out.insert(out.end(), moov.begin(), moov.end());
    out.insert(out.end(), moof.begin(), moof.end());
    out.insert(out.end(), mdatBox.begin(), mdatBox.end());
    return out;
}

void ogg_le32(std::vector<BYTE> &out, const std::uint32_t value)
{
    out.push_back(static_cast<BYTE>(value & 0xFFU));
    out.push_back(static_cast<BYTE>((value >> 8) & 0xFFU));
    out.push_back(static_cast<BYTE>((value >> 16) & 0xFFU));
    out.push_back(static_cast<BYTE>((value >> 24) & 0xFFU));
}

void ogg_le64(std::vector<BYTE> &out, const std::uint64_t value)
{
    ogg_le32(out, static_cast<std::uint32_t>(value & 0xFFFFFFFFU));
    ogg_le32(out, static_cast<std::uint32_t>(value >> 32));
}

std::uint32_t ogg_crc(const BYTE *data, const std::size_t size)
{
    std::uint32_t crc{ 0U };
    for (std::size_t i{ 0U }; i < size; ++i)
    {
        crc ^= static_cast<std::uint32_t>(data[i]) << 24;
        for (int bit{ 0 }; bit < 8; ++bit)
        {
            crc = ((crc & 0x80000000U) != 0U) ? ((crc << 1) ^ 0x04C11DB7U) : (crc << 1);
        }
    }
    return crc;
}

void append_ogg_page(std::vector<BYTE> &out, const BYTE headerType, const std::uint64_t granule, const std::uint32_t serial,
                     const std::uint32_t sequence, const std::vector<BYTE> &payload)
{
    std::vector<BYTE> page{ 'O', 'g', 'g', 'S', 0, headerType };
    ogg_le64(page, granule);
    ogg_le32(page, serial);
    ogg_le32(page, sequence);
    ogg_le32(page, 0);
    page.push_back(static_cast<BYTE>((payload.size() + 254U) / 255U));
    std::size_t remain{ payload.size() };
    while (remain >= 255U)
    {
        page.push_back(255);
        remain -= 255U;
    }
    page.push_back(static_cast<BYTE>(remain));
    page.insert(page.end(), payload.begin(), payload.end());
    const std::uint32_t crc{ ogg_crc(page.data(), page.size()) };
    page[22U] = static_cast<BYTE>(crc & 0xFFU);
    page[23U] = static_cast<BYTE>((crc >> 8) & 0xFFU);
    page[24U] = static_cast<BYTE>((crc >> 16) & 0xFFU);
    page[25U] = static_cast<BYTE>((crc >> 24) & 0xFFU);
    out.insert(out.end(), page.begin(), page.end());
}

std::vector<BYTE> make_h264_ogg()
{
    std::vector<BYTE> header{ 1, 'v', 'i', 'd', 'e', 'o', 0, 0, 0, 'H', '2', '6', '4' };
    ogg_le32(header, 36);
    ogg_le64(header, 400000);
    ogg_le64(header, 1);
    ogg_le32(header, 1);
    ogg_le32(header, 0);
    header.push_back(24);
    header.push_back(0);
    header.push_back(0);
    header.push_back(0);
    ogg_le32(header, 64);
    ogg_le32(header, 64);

    const std::vector<BYTE> comment{ 3, 0, 0, 0, 0, 0, 0, 0 };
    std::vector<BYTE> packet{ 0x08 };
    const std::vector<BYTE> annexb{ h264_packet(false) };
    packet.insert(packet.end(), annexb.begin(), annexb.end());

    std::vector<BYTE> out;
    append_ogg_page(out, 0x02, 0, 1, 0, header);
    append_ogg_page(out, 0x00, 0, 1, 1, comment);
    append_ogg_page(out, 0x04, 1, 1, 2, packet);
    return out;
}

std::vector<BYTE> make_rv40_mkv()
{
    std::vector<BYTE> ebml;
    ebml_uint(ebml, 0x4286U, 1, 1);
    ebml_uint(ebml, 0x42F7U, 1, 1);
    ebml_uint(ebml, 0x42F2U, 4, 1);
    ebml_uint(ebml, 0x42F3U, 8, 1);
    const BYTE doc[]{ 'm', 'a', 't', 'r', 'o', 's', 'k', 'a' };
    ebml_bin(ebml, 0x4282U, doc, sizeof(doc));
    ebml_uint(ebml, 0x4287U, 4, 1);
    ebml_uint(ebml, 0x4285U, 2, 1);

    std::vector<BYTE> info;
    ebml_uint(info, 0x2AD7B1U, 1000000, 3);

    std::vector<BYTE> video;
    ebml_uint(video, 0xB0U, 64, 1);
    ebml_uint(video, 0xBAU, 48, 1);

    std::vector<BYTE> extra(34U, 0);
    extra[3U] = 34;
    extra[4U] = 'V';
    extra[5U] = 'I';
    extra[6U] = 'D';
    extra[7U] = 'O';
    extra[8U] = 'R';
    extra[9U] = 'V';
    extra[10U] = '4';
    extra[11U] = '0';

    std::vector<BYTE> entry;
    ebml_uint(entry, 0xD7U, 1, 1);
    ebml_uint(entry, 0x73C5U, 1, 1);
    ebml_uint(entry, 0x83U, 1, 1);
    const BYTE codec[]{ 'V', '_', 'R', 'E', 'A', 'L', '/', 'R', 'V', '4', '0' };
    ebml_bin(entry, 0x86U, codec, sizeof(codec));
    ebml_bin(entry, 0x63A2U, extra.data(), extra.size());
    ebml_master(entry, 0xE0U, video);

    std::vector<BYTE> tracks;
    ebml_master(tracks, 0xAEU, entry);

    std::vector<BYTE> block;
    block.push_back(0x81);
    block.push_back(0);
    block.push_back(0);
    block.push_back(0x80);
    block.insert(block.end(), extra.begin(), extra.end());

    std::vector<BYTE> cluster;
    ebml_uint(cluster, 0xE7U, 0, 1);
    ebml_bin(cluster, 0xA3U, block.data(), block.size());

    std::vector<BYTE> infoMaster;
    ebml_master(infoMaster, 0x1549A966U, info);
    std::vector<BYTE> tracksMaster;
    ebml_master(tracksMaster, 0x1654AE6BU, tracks);
    std::vector<BYTE> clusterMaster;
    ebml_master(clusterMaster, 0x1F43B675U, cluster);
    std::vector<BYTE> segment{ infoMaster };
    segment.insert(segment.end(), tracksMaster.begin(), tracksMaster.end());
    segment.insert(segment.end(), clusterMaster.begin(), clusterMaster.end());

    std::vector<BYTE> out;
    ebml_master(out, 0x1A45DFA3U, ebml);
    ebml_id(out, 0x18538067U);
    out.push_back(0x01);
    out.push_back(0xFF);
    out.push_back(0xFF);
    out.push_back(0xFF);
    out.push_back(0xFF);
    out.push_back(0xFF);
    out.push_back(0xFF);
    out.push_back(0xFF);
    out.insert(out.end(), segment.begin(), segment.end());
    return out;
}

void flv_be24(std::vector<BYTE> &out, const std::uint32_t value)
{
    out.push_back(static_cast<BYTE>((value >> 16) & 0xFFU));
    out.push_back(static_cast<BYTE>((value >> 8) & 0xFFU));
    out.push_back(static_cast<BYTE>(value & 0xFFU));
}

void append_flv_tag(std::vector<BYTE> &out, const BYTE type, const std::uint32_t timestamp, const std::vector<BYTE> &payload)
{
    out.push_back(type);
    flv_be24(out, static_cast<std::uint32_t>(payload.size()));
    flv_be24(out, timestamp & 0xFFFFFFU);
    out.push_back(static_cast<BYTE>((timestamp >> 24) & 0xFFU));
    flv_be24(out, 0);
    out.insert(out.end(), payload.begin(), payload.end());
    be32(out, static_cast<std::uint32_t>(payload.size() + 11U));
}

std::vector<BYTE> make_h264_flv_extradata_change()
{
    std::vector<BYTE> extra1{ make_avcc() };
    std::vector<BYTE> extra2{ extra1 };
    extra2.back() ^= 0x01U;

    std::vector<BYTE> seq1{ 0x17, 0x00, 0x00, 0x00, 0x00 };
    seq1.insert(seq1.end(), extra1.begin(), extra1.end());
    std::vector<BYTE> seq2{ 0x17, 0x00, 0x00, 0x00, 0x00 };
    seq2.insert(seq2.end(), extra2.begin(), extra2.end());
    std::vector<BYTE> nalu{ 0x17, 0x01, 0x00, 0x00, 0x00 };
    const std::vector<BYTE> sample{ h264_packet(true) };
    nalu.insert(nalu.end(), sample.begin(), sample.end());

    std::vector<BYTE> out{ 'F', 'L', 'V', 1, 0x01, 0, 0, 0, 9, 0, 0, 0, 0 };
    append_flv_tag(out, 9, 0, seq1);
    append_flv_tag(out, 9, 0, nalu);
    append_flv_tag(out, 9, 40, seq2);
    append_flv_tag(out, 9, 40, nalu);
    append_flv_tag(out, 9, 80, nalu);
    return out;
}
}

class HiddenSubstreamSettings : public StubDemuxSettings
{
  public:
    STDMETHODIMP_(BOOL) GetSubstreamsEnabled() override { return FALSE; }
};

LAV_TEST(demux, remaining_flags_and_selection)
{
    StubDemuxSettings settings;
    CCritSec lock;

    {
        MemoryIo io{ make_hevc_mp4() };
        CLAVFDemuxer demuxer(&lock, &settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.mp4", "mp4"), S_OK);
        const CBaseDemuxer::stream *video{ demuxer.SelectVideoStream() };
        CHECK(video != nullptr);
        if (video)
        {
            CHECK((demuxer.GetStreamFlags(static_cast<DWORD>(video->pid)) & LAV_STREAM_FLAG_ONLY_DTS) != 0U);
        }
        free_avio(&pb);
    }

    {
        MemoryIo io{ make_hevc_mp4(true) };
        CLAVFDemuxer demuxer(&lock, &settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.mp4", "mp4"), S_OK);
        const CBaseDemuxer::stream *video{ demuxer.SelectVideoStream() };
        CHECK(video != nullptr);
        if (video)
        {
            CHECK((demuxer.GetStreamFlags(static_cast<DWORD>(video->pid)) & LAV_STREAM_FLAG_ONLY_DTS) == 0U);
            CHECK_EQ(demuxer.SetActiveStream(CBaseDemuxer::video, static_cast<int>(video->pid)), S_OK);
            CHECK_EQ(demuxer.Start(), S_OK);
            Packet *packet{ nullptr };
            CHECK_EQ(next_packet_retry(demuxer, &packet), S_OK);
            CHECK(packet != nullptr);
            if (packet)
            {
                CHECK(packet->rtPTS > packet->rtDTS);
                delete packet;
            }
        }
        free_avio(&pb);
    }

    {
        MemoryIo io{ make_mpegts_dts_only() };
        CLAVFDemuxer demuxer(&lock, &settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.ts", "mpegts"), S_OK);
        const CBaseDemuxer::stream *video{ demuxer.SelectVideoStream() };
        CHECK(video != nullptr);
        if (video)
        {
            CHECK_EQ(demuxer.SetActiveStream(CBaseDemuxer::video, static_cast<int>(video->pid)), S_OK);
        }
        CHECK_EQ(demuxer.Start(), S_OK);
        Packet *packet{ nullptr };
        if (demuxer.GetNextPacket(&packet) == S_OK)
        {
            CHECK(packet != nullptr);
            if (packet)
            {
                CHECK_EQ(packet->rtStart, Packet::INVALID_TIME);
                delete packet;
            }
        }
        free_avio(&pb);
    }

    {
        MemoryIo io{ make_h264_avi_annexb() };
        CLAVFDemuxer demuxer(&lock, &settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.avi", "avi"), S_OK);
        const CBaseDemuxer::stream *video{ demuxer.SelectVideoStream() };
        CHECK(video != nullptr);
        free_avio(&pb);
    }

    {
        MemoryIo io{ make_pgs_mkv() };
        CLAVFDemuxer demuxer(&lock, &settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.mkv", "matroska"), S_OK);
        CSubtitleSelector def;
        def.audioLanguage = "*";
        def.subtitleLanguage = "*";
        def.dwFlagsSet = SUBTITLE_FLAG_DEFAULT;
        const CBaseDemuxer::stream *defSub{ demuxer.SelectSubtitleStream({ def }, "") };
        CSubtitleSelector normal;
        normal.audioLanguage = "*";
        normal.subtitleLanguage = "*";
        normal.dwFlagsSet = SUBTITLE_FLAG_NORMAL;
        const CBaseDemuxer::stream *normalSub{ demuxer.SelectSubtitleStream({ normal }, "") };
        CSubtitleSelector virt;
        virt.audioLanguage = "*";
        virt.subtitleLanguage = "*";
        virt.dwFlagsSet = SUBTITLE_FLAG_VIRTUAL;
        const CBaseDemuxer::stream *virtSub{ demuxer.SelectSubtitleStream({ virt }, "") };
        CHECK((defSub != nullptr) || (normalSub != nullptr));
        CHECK((virtSub != nullptr) || (defSub != nullptr) || (normalSub != nullptr));
        free_avio(&pb);
    }

    {
        MemoryIo io{ make_3dplane_mkv() };
        CLAVFDemuxer demuxer(&lock, &settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.mkv", "matroska"), S_OK);
        VARIANT offsets;
        VariantInit(&offsets);
        CHECK_EQ(demuxer.Read(L"stereo_subtitle_offset_ids", &offsets, nullptr), S_OK);
        CHECK_EQ(offsets.vt, VT_BSTR);
        CHECK(offsets.bstrVal != nullptr);
        if (offsets.bstrVal)
        {
            CHECK(std::wstring(offsets.bstrVal) == L"0");
        }
        VariantClear(&offsets);
        free_avio(&pb);
    }

    {
        MemoryIo io{ make_two_video_mkv() };
        CLAVFDemuxer demuxer(&lock, &settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.mkv", "matroska"), S_OK);
        CHECK(demuxer.SelectVideoStream() != nullptr);
        free_avio(&pb);
    }

    {
        MemoryIo io{ make_vc1_avi() };
        StubDemuxSettings vc1Settings;
        vc1Settings.vc1TimestampMode = 2;
        CLAVFDemuxer demuxer(&lock, &vc1Settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.avi", "avi"), S_OK);
        demuxer.SettingsChanged(&vc1Settings);
        const CBaseDemuxer::stream *video{ demuxer.SelectVideoStream() };
        CHECK(video != nullptr);
        free_avio(&pb);
    }

    {
        MemoryIo io{ make_srt() };
        CLAVFDemuxer demuxer(&lock, &settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.srt", "srt"), S_OK);
        const CBaseDemuxer::stream *sub{ select_any_subtitle(demuxer) };
        CHECK(sub != nullptr);
        if (sub)
        {
            CHECK_EQ(demuxer.SetActiveStream(CBaseDemuxer::subpic, static_cast<int>(sub->pid)), S_OK);
        }
        CHECK_EQ(demuxer.Start(), S_OK);
        Packet *packet{ nullptr };
        CHECK_EQ(next_packet_retry(demuxer, &packet), S_OK);
        CHECK(packet != nullptr);
        if (packet)
        {
            CHECK((packet->dwFlags & LAV_PACKET_SRT) != 0U);
            delete packet;
        }
        free_avio(&pb);
    }

    {
        MemoryIo io{ make_mvc_mpegts() };
        CLAVFDemuxer demuxer(&lock, &settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.ts", "mpegts"), S_OK);
        CHECK(demuxer.GetNumStreams() >= 2U);
        const CBaseDemuxer::stream *video{ demuxer.SelectVideoStream() };
        CHECK(video != nullptr);
        long combinedSize{ 0 };
        if (video)
        {
            CHECK_EQ(demuxer.SetActiveStream(CBaseDemuxer::video, static_cast<int>(video->pid)), S_OK);
            CHECK_EQ(demuxer.Start(), S_OK);
            Packet *packet{ nullptr };
            CHECK_EQ(next_packet_retry(demuxer, &packet), S_OK);
            CHECK(packet != nullptr);
            if (packet)
            {
                CHECK_EQ(packet->StreamId, static_cast<DWORD>(video->pid));
                combinedSize = packet->GetDataSize();
                CHECK(combinedSize > 0);
                delete packet;
            }
        }
        free_avio(&pb);

        MemoryIo ioPlain{ make_mvc_mpegts() };
        StubDemuxSettings plainSettings;
        if (video)
        {
            CMediaType mt;
            mt.majortype = MEDIATYPE_Video;
            mt.subtype = MEDIASUBTYPE_H264;
            plainSettings.mediaTypes[static_cast<int>(video->pid)] = mt;
        }
        CLAVFDemuxer plain(&lock, &plainSettings);
        pb = nullptr;
        CHECK_EQ(open_memory(plain, ioPlain, &pb, L"memory.ts", "mpegts"), S_OK);
        const CBaseDemuxer::stream *plainVideo{ plain.SelectVideoStream() };
        CHECK(plainVideo != nullptr);
        if (plainVideo)
        {
            CHECK_EQ(plain.SetActiveStream(CBaseDemuxer::video, static_cast<int>(plainVideo->pid)), S_OK);
            CHECK_EQ(plain.Start(), S_OK);
            Packet *packet{ nullptr };
            long baseSize{ 0 };
            for (int attempt{ 0 }; (attempt < 16) && (baseSize == 0); ++attempt)
            {
                packet = nullptr;
                const HRESULT hr{ plain.GetNextPacket(&packet) };
                if ((hr == S_OK) && (packet != nullptr) && (packet->StreamId == static_cast<DWORD>(plainVideo->pid)))
                {
                    baseSize = packet->GetDataSize();
                }
                delete packet;
            }
            CHECK(baseSize > 0);
            CHECK(combinedSize > baseSize);
        }
        free_avio(&pb);
    }

    {
        MemoryIo io{ make_dovi_dual_mkv() };
        CLAVFDemuxer demuxer(&lock, &settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.mkv", "matroska"), S_OK);
        CHECK(demuxer.GetNumStreams() >= 2U);
        const CBaseDemuxer::stream *video{ demuxer.SelectVideoStream() };
        CHECK(video != nullptr);
        CHECK(demuxer.SelectVideoELStream(0U) != nullptr);
        if (video)
        {
            CHECK_EQ(demuxer.SetActiveStream(CBaseDemuxer::video, static_cast<int>(video->pid)), S_OK);
            CHECK_EQ(demuxer.Start(), S_OK);
            const long blSize{ static_cast<long>(make_hevc_length_packet().size()) };
            bool merged{ false };
            for (int attempt{ 0 }; attempt < 16; ++attempt)
            {
                Packet *packet{ nullptr };
                const HRESULT hr{ next_packet_retry(demuxer, &packet) };
                if ((hr != S_OK) || (packet == nullptr))
                {
                    break;
                }
                if ((packet->StreamId == static_cast<DWORD>(video->pid)) && (packet->GetDataSize() > blSize) &&
                    packet_has_hevc_nal(packet, 62))
                {
                    merged = true;
                }
                delete packet;
                if (merged)
                {
                    break;
                }
            }
            CHECK(merged);
        }
        free_avio(&pb);
    }

    {
        MemoryIo io{ make_dovi_split_mkv() };
        StubDemuxElSettings elSettings;
        CLAVFDemuxer demuxer(&lock, &elSettings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.mkv", "matroska"), S_OK);
        CHECK(demuxer.GetNumStreams() >= 2U);
        const CBaseDemuxer::stream *el{ demuxer.SelectVideoELStream(0U) };
        CHECK(el != nullptr);
        const CBaseDemuxer::stream *video{ demuxer.SelectVideoStream() };
        CHECK(video != nullptr);
        if ((video != nullptr) && (el != nullptr))
        {
            CHECK_EQ(demuxer.SetActiveStream(CBaseDemuxer::video, static_cast<int>(video->pid)), S_OK);
            CHECK_EQ(demuxer.SetActiveStream(CBaseDemuxer::video_el, static_cast<int>(el->pid)), S_OK);
            CHECK_EQ(demuxer.Start(), S_OK);
            bool sawEl{ false };
            for (int attempt{ 0 }; attempt < 16; ++attempt)
            {
                Packet *packet{ nullptr };
                const HRESULT hr{ demuxer.GetNextPacket(&packet) };
                if ((hr == S_OK) && (packet != nullptr) && (packet->StreamId == static_cast<DWORD>(el->pid)))
                {
                    const BYTE elPayload[]{ 0x26, 0x01, 0xAF };
                    sawEl = packet_has_hevc_nal(packet, 62) && packet_contains_bytes(packet, elPayload, sizeof(elPayload));
                }
                delete packet;
                if (sawEl)
                {
                    break;
                }
            }
            CHECK(sawEl);
        }
        free_avio(&pb);
    }

    {
        MemoryIo io{ make_dovi_split_mkv() };
        CLAVFDemuxer demuxer(&lock, &settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.mkv", "matroska"), S_OK);
        CHECK(demuxer.SelectVideoStream() != nullptr);
        CHECK(demuxer.SelectVideoELStream(0U) == nullptr);
        CBaseDemuxer::CStreamList *videos{ demuxer.GetStreams(CBaseDemuxer::video) };
        CHECK(videos != nullptr);
        if (videos)
        {
            CHECK_EQ(videos->size(), 1U);
        }
        free_avio(&pb);
    }

    {
        MemoryIo io{ make_dovi_split_mkv() };
        StubDemuxElSettings elOff;
        CHECK_EQ(elOff.SetDemuxVideoEnhancementLayers(FALSE), S_OK);
        CLAVFDemuxer demuxer(&lock, &elOff);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.mkv", "matroska"), S_OK);
        CHECK(demuxer.SelectVideoStream() != nullptr);
        CHECK(demuxer.SelectVideoELStream(0U) == nullptr);
        CBaseDemuxer::CStreamList *videos{ demuxer.GetStreams(CBaseDemuxer::video) };
        CHECK(videos != nullptr);
        if (videos)
        {
            CHECK_EQ(videos->size(), 1U);
        }
        free_avio(&pb);
    }

    {
        MemoryIo io{ make_truehd_mkv() };
        CLAVFDemuxer demuxer(&lock, &settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.mkv", "matroska"), S_OK);
        const CBaseDemuxer::stream *audio{ demuxer.SelectAudioStream({}) };
        CHECK(audio != nullptr);
        if (audio)
        {
            CHECK(audio->streamInfo != nullptr);
            if (audio->streamInfo)
            {
                bool sawTrueHd{ false };
                for (const CMediaType &mt : audio->streamInfo->mtypes)
                {
                    sawTrueHd = sawTrueHd || (mt.subtype == MEDIASUBTYPE_DOLBY_TRUEHD) ||
                                (mt.subtype == MEDIASUBTYPE_DOLBY_TRUEHD_ARCSOFT);
                }
                CHECK(sawTrueHd);
            }
            CHECK_EQ(demuxer.SetActiveStream(CBaseDemuxer::audio, static_cast<int>(audio->pid)), S_OK);
        }
        CHECK_EQ(demuxer.Start(), S_OK);
        Packet *packet{ nullptr };
        CHECK_EQ(next_packet_retry(demuxer, &packet), S_OK);
        CHECK(packet != nullptr);
        if (packet)
        {
            CHECK(packet->GetDataSize() > 0);
            CHECK(packet->rtStart != Packet::INVALID_TIME);
            CHECK_EQ(packet->rtStop, packet->rtStart);
            delete packet;
        }
        free_avio(&pb);
    }

    {
        MemoryIo io{ make_vvc_mp4() };
        CLAVFDemuxer demuxer(&lock, &settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.mp4", "mp4"), S_OK);
        const CBaseDemuxer::stream *video{ demuxer.SelectVideoStream() };
        CHECK(video != nullptr);
        if (video)
        {
            CHECK(video->streamInfo != nullptr);
            if (video->streamInfo && !video->streamInfo->mtypes.empty())
            {
                CHECK(video->streamInfo->mtypes.front().subtype == MEDIASUBTYPE_VVC1);
            }
            CHECK((demuxer.GetStreamFlags(static_cast<DWORD>(video->pid)) & LAV_STREAM_FLAG_ONLY_DTS) != 0U);
        }
        free_avio(&pb);
    }

    {
        MemoryIo io{ make_vvc_mp4(true) };
        CLAVFDemuxer demuxer(&lock, &settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.mp4", "mp4"), S_OK);
        const CBaseDemuxer::stream *video{ demuxer.SelectVideoStream() };
        CHECK(video != nullptr);
        if (video)
        {
            CHECK(video->streamInfo != nullptr);
            if (video->streamInfo && !video->streamInfo->mtypes.empty())
            {
                CHECK(video->streamInfo->mtypes.front().subtype == MEDIASUBTYPE_VVC1);
            }
            CHECK((demuxer.GetStreamFlags(static_cast<DWORD>(video->pid)) & LAV_STREAM_FLAG_ONLY_DTS) == 0U);
        }
        free_avio(&pb);
    }

    {
        MemoryIo io{ make_hdmv_truehd_ts() };
        HiddenSubstreamSettings hidden;
        CLAVFDemuxer demuxer(&lock, &hidden);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.ts", "mpegts"), S_OK);
        CBaseDemuxer::CStreamList *audio{ demuxer.GetStreams(CBaseDemuxer::audio) };
        CHECK(audio != nullptr);
        if (audio)
        {
            CHECK_EQ(audio->size(), 1U);
        }
        const CBaseDemuxer::stream *selected{ demuxer.SelectAudioStream({}) };
        CHECK(selected != nullptr);
        if (selected && selected->streamInfo)
        {
            bool sawTrueHd{ false };
            for (const CMediaType &mt : selected->streamInfo->mtypes)
            {
                sawTrueHd = sawTrueHd || (mt.subtype == MEDIASUBTYPE_DOLBY_TRUEHD) ||
                            (mt.subtype == MEDIASUBTYPE_DOLBY_TRUEHD_ARCSOFT);
            }
            CHECK(sawTrueHd);
        }
        free_avio(&pb);
    }

    {
        MemoryIo io{ make_hdmv_truehd_ts() };
        CLAVFDemuxer demuxer(&lock, &settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.ts", "mpegts"), S_OK);
        CBaseDemuxer::CStreamList *audio{ demuxer.GetStreams(CBaseDemuxer::audio) };
        CHECK(audio != nullptr);
        if (audio)
        {
            CHECK_EQ(audio->size(), 2U);
            bool sawTrueHd{ false };
            bool sawAc3{ false };
            for (const CBaseDemuxer::stream &item : *audio)
            {
                if (item.streamInfo == nullptr)
                {
                    continue;
                }
                for (const CMediaType &mt : item.streamInfo->mtypes)
                {
                    sawTrueHd = sawTrueHd || (mt.subtype == MEDIASUBTYPE_DOLBY_TRUEHD) ||
                                (mt.subtype == MEDIASUBTYPE_DOLBY_TRUEHD_ARCSOFT);
                    sawAc3 = sawAc3 || (mt.subtype == MEDIASUBTYPE_DOLBY_AC3);
                }
            }
            CHECK(sawTrueHd);
            CHECK(sawAc3);
        }
        free_avio(&pb);
    }

    {
        MemoryIo io{ make_vc1_mkv() };
        StubDemuxSettings vc1Settings;
        vc1Settings.vc1TimestampMode = 1;
        CLAVFDemuxer demuxer(&lock, &vc1Settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.mkv", "matroska"), S_OK);
        demuxer.SettingsChanged(&vc1Settings);
        const CBaseDemuxer::stream *video{ demuxer.SelectVideoStream() };
        CHECK(video != nullptr);
        if (video)
        {
            CHECK(video->streamInfo != nullptr);
            if (video->streamInfo && !video->streamInfo->mtypes.empty())
            {
                CHECK(video->streamInfo->mtypes.front().subtype == MEDIASUBTYPE_WVC1);
            }
            CHECK_EQ(demuxer.SetActiveStream(CBaseDemuxer::video, static_cast<int>(video->pid)), S_OK);
        }
        CHECK_EQ(demuxer.Start(), S_OK);
        Packet *packet{ nullptr };
        CHECK_EQ(next_packet_retry(demuxer, &packet), S_OK);
        CHECK(packet != nullptr);
        if (packet)
        {
            CHECK((packet->dwFlags & LAV_PACKET_PARSED) == 0U);
            CHECK(packet->rtStart != Packet::INVALID_TIME);
            delete packet;
        }
        free_avio(&pb);
    }

    {
        MemoryIo io{ make_pgs_mkv() };
        CLAVFDemuxer demuxer(&lock, &settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.mkv", "matroska"), S_OK);
        CBaseDemuxer::CStreamList *subs{ demuxer.GetStreams(CBaseDemuxer::subpic) };
        CHECK(subs != nullptr);
        if (subs)
        {
            for (const CBaseDemuxer::stream &item : *subs)
            {
                CHECK(item.pid != FORCED_SUBTITLE_PID);
            }
        }
        free_avio(&pb);
    }

    {
        MemoryIo io{ make_pgs_mkv() };
        StubDemuxSettings pgsSettings;
        pgsSettings.pgsForced = TRUE;
        CLAVFDemuxer demuxer(&lock, &pgsSettings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.mkv", "matroska"), S_OK);
        CBaseDemuxer::stream *forced{ nullptr };
        CBaseDemuxer::CStreamList *subs{ demuxer.GetStreams(CBaseDemuxer::subpic) };
        CHECK(subs != nullptr);
        if (subs)
        {
            forced = subs->FindStream(FORCED_SUBTITLE_PID);
        }
        CHECK(forced != nullptr);
        if (forced && forced->streamInfo && !forced->streamInfo->mtypes.empty())
        {
            CHECK(forced->streamInfo->mtypes.front().subtype == MEDIASUBTYPE_HDMVSUB);
            CHECK(forced->streamInfo->mtypes.front().formattype == FORMAT_SubtitleInfo);
            if (forced->streamInfo->mtypes.front().pbFormat)
            {
                const SUBTITLEINFO *subInfo{
                    reinterpret_cast<const SUBTITLEINFO *>(forced->streamInfo->mtypes.front().pbFormat) };
                CHECK(std::wcscmp(subInfo->TrackName.data(), L"Forced Subtitles (auto)") == 0);
            }
        }
        free_avio(&pb);
    }

    {
        MemoryIo io{ make_flac_cover() };
        CLAVFDemuxer demuxer(&lock, &settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.flac", "flac"), S_OK);
        CHECK(demuxer.ResGetCount() >= 1U);
        if (demuxer.ResGetCount() >= 1U)
        {
            BSTR name{ nullptr };
            BSTR desc{ nullptr };
            BSTR mime{ nullptr };
            BYTE *data{ nullptr };
            DWORD len{ 0U };
            DWORD_PTR tag{ 0 };
            CHECK_EQ(demuxer.ResGet(0, &name, &desc, &mime, &data, &len, &tag), S_OK);
            CHECK(mime != nullptr);
            if (mime)
            {
                CHECK(std::wcscmp(mime, L"image/png") == 0);
            }
            CHECK(name != nullptr);
            if (name)
            {
                CHECK(std::wcsstr(name, L".png") != nullptr);
            }
            CHECK(len > 0U);
            SysFreeString(name);
            SysFreeString(desc);
            SysFreeString(mime);
            CoTaskMemFree(data);
        }
        free_avio(&pb);
    }

    {
        MemoryIo io{ make_mkv_attachment() };
        CLAVFDemuxer demuxer(&lock, &settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.mkv", "matroska"), S_OK);
        CHECK(demuxer.ResGetCount() >= 1U);
        if (demuxer.ResGetCount() >= 1U)
        {
            BSTR name{ nullptr };
            BSTR desc{ nullptr };
            BSTR mime{ nullptr };
            BYTE *data{ nullptr };
            DWORD len{ 0U };
            DWORD_PTR tag{ 0 };
            CHECK_EQ(demuxer.ResGet(0, &name, &desc, &mime, &data, &len, &tag), S_OK);
            CHECK(mime != nullptr);
            if (mime)
            {
                CHECK(std::wcscmp(mime, L"image/png") == 0);
            }
            CHECK_EQ(len, 4U);
            SysFreeString(name);
            SysFreeString(desc);
            SysFreeString(mime);
            CoTaskMemFree(data);
        }
        free_avio(&pb);
    }

    {
        MemoryIo io{ make_mpeg2_dts_ts() };
        CLAVFDemuxer demuxer(&lock, &settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.ts", "mpegts"), S_OK);
        const CBaseDemuxer::stream *video{ demuxer.SelectVideoStream() };
        CHECK(video != nullptr);
        if (video)
        {
            CHECK_EQ(demuxer.SetActiveStream(CBaseDemuxer::video, static_cast<int>(video->pid)), S_OK);
        }
        CHECK_EQ(demuxer.Start(), S_OK);
        Packet *packet{ nullptr };
        CHECK_EQ(next_packet_retry(demuxer, &packet), S_OK);
        CHECK(packet != nullptr);
        if (packet)
        {
            CHECK_EQ(packet->rtStart, Packet::INVALID_TIME);
            CHECK_EQ(packet->rtDTS, Packet::INVALID_TIME);
            delete packet;
        }
        free_avio(&pb);
    }

    {
        MemoryIo io{ make_h264_mp4(false) };
        CLAVFDemuxer demuxer(&lock, &settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.mp4", "mp4"), S_OK);
        CMediaType ffAudio;
        ffAudio.majortype = MEDIATYPE_Audio;
        ffAudio.subtype = MEDIASUBTYPE_FFMPEG_AUDIO;
        ffAudio.formattype = FORMAT_WaveFormatExFFMPEG;
        WAVEFORMATEXFFMPEG wfexff{};
        wfexff.nCodecId = AV_CODEC_ID_PCM_S16LE;
        wfexff.wfex.wFormatTag = WAVE_FORMAT_PCM;
        wfexff.wfex.nChannels = 2;
        wfexff.wfex.nSamplesPerSec = 48000;
        wfexff.wfex.wBitsPerSample = 16;
        wfexff.wfex.nBlockAlign = 4;
        ffAudio.SetFormat(reinterpret_cast<BYTE *>(&wfexff), sizeof(wfexff));
        settings.mediaTypes[7] = ffAudio;
        Packet ffPacket;
        ffPacket.StreamId = 7;
        BYTE param[12U]{};
        const std::uint32_t flags{ AV_SIDE_DATA_PARAM_CHANGE_CHANNEL_COUNT | AV_SIDE_DATA_PARAM_CHANGE_SAMPLE_RATE };
        param[0U] = static_cast<BYTE>(flags);
        param[4U] = 1;
        param[8U] = 0x44;
        param[9U] = 0xAC;
        CHECK_EQ(LavUnitDemuxerAccess::CreatePacketMediaType(demuxer, &ffPacket, AV_CODEC_ID_PCM_S16LE, nullptr, 0, param,
                                                             12),
                 S_OK);
        CHECK(ffPacket.pmt != nullptr);
        if (ffPacket.pmt)
        {
            WAVEFORMATEXFFMPEG *out{ reinterpret_cast<WAVEFORMATEXFFMPEG *>(ffPacket.pmt->pbFormat) };
            CHECK_EQ(out->wfex.nChannels, 1);
            CHECK_EQ(out->wfex.nSamplesPerSec, 44100U);
            DeleteMediaType(ffPacket.pmt);
            ffPacket.pmt = nullptr;
        }
        free_avio(&pb);
    }

    {
        MemoryIo io{ make_frag_h264_mp4() };
        CHECK(!io.data.empty());
        CLAVFDemuxer demuxer(&lock, &settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.mp4", "mp4"), S_OK);
        const CBaseDemuxer::stream *video{ demuxer.SelectVideoStream() };
        CHECK(video != nullptr);
        if (video)
        {
            CHECK_EQ(demuxer.SetActiveStream(CBaseDemuxer::video, static_cast<int>(video->pid)), S_OK);
        }
        CHECK_EQ(demuxer.Start(), S_OK);
        UINT keys{ 0U };
        CHECK_EQ(demuxer.GetKeyFrameCount(keys), S_FALSE);
        REFERENCE_TIME keyTime{ 0 };
        UINT got{ 1U };
        CHECK_EQ(demuxer.GetKeyFrames(&TIME_FORMAT_MEDIA_TIME, &keyTime, got), S_FALSE);
        free_avio(&pb);
    }

    {
        MemoryIo io{ make_h264_ogg() };
        CHECK(!io.data.empty());
        CLAVFDemuxer demuxer(&lock, &settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.ogg", "ogg"), S_OK);
        const CBaseDemuxer::stream *video{ demuxer.SelectVideoStream() };
        CHECK(video != nullptr);
        if (video)
        {
            CHECK_EQ(demuxer.SetActiveStream(CBaseDemuxer::video, static_cast<int>(video->pid)), S_OK);
        }
        CHECK_EQ(demuxer.Start(), S_OK);
        Packet *oggPacket{ nullptr };
        CHECK_EQ(next_packet_retry(demuxer, &oggPacket), S_OK);
        CHECK(oggPacket != nullptr);
        if (oggPacket)
        {
            CHECK((oggPacket->dwFlags & LAV_PACKET_H264_ANNEXB) != 0U);
        }
        delete oggPacket;
        free_avio(&pb);
    }

    {
        MemoryIo io{ make_h264_flv_extradata_change() };
        CHECK(!io.data.empty());
        CLAVFDemuxer demuxer(&lock, &settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.flv", "flv"), S_OK);
        const CBaseDemuxer::stream *video{ demuxer.SelectVideoStream() };
        CHECK(video != nullptr);
        if (video)
        {
            CHECK_EQ(demuxer.SetActiveStream(CBaseDemuxer::video, static_cast<int>(video->pid)), S_OK);
            if (video->streamInfo && !video->streamInfo->mtypes.empty())
            {
                settings.mediaTypes[static_cast<int>(video->pid)] = video->streamInfo->mtypes.front();
            }
        }
        CHECK_EQ(demuxer.Start(), S_OK);
        bool sawNewType{ false };
        for (int i{ 0 }; (i < 8) && !sawNewType; ++i)
        {
            Packet *flvPacket{ nullptr };
            const HRESULT hr{ next_packet_retry(demuxer, &flvPacket) };
            if (FAILED(hr) || (flvPacket == nullptr))
            {
                delete flvPacket;
                break;
            }
            if (flvPacket->pmt)
            {
                sawNewType = true;
                DeleteMediaType(flvPacket->pmt);
                flvPacket->pmt = nullptr;
            }
            delete flvPacket;
        }
        CHECK(sawNewType);
        free_avio(&pb);
    }

    {
        MemoryIo io{ make_h264_mp4_skip_one_frame() };
        CHECK(!io.data.empty());
        CLAVFDemuxer demuxer(&lock, &settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.mp4", "mp4"), S_OK);
        CBaseDemuxer::CStreamList *videos{ demuxer.GetStreams(CBaseDemuxer::video) };
        CHECK(videos != nullptr);
        if (videos)
        {
            CHECK(videos->size() >= 2U);
        }
        const CBaseDemuxer::stream *video{ demuxer.SelectVideoStream() };
        CHECK(video != nullptr);
        if (video)
        {
            TrackExtendedInfoVideo info{};
            CHECK(demuxer.GetTrackExtendedInfo(static_cast<DWORD>(video->pid), &info));
            CHECK_EQ(info.PixelWidth, 64U);
            CHECK_EQ(info.PixelHeight, 64U);
        }
        free_avio(&pb);
    }

    {
        MemoryIo io{ make_h264_mp4_mixed_keys() };
        CHECK(!io.data.empty());
        CLAVFDemuxer demuxer(&lock, &settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.mp4", "mp4"), S_OK);
        const CBaseDemuxer::stream *video{ demuxer.SelectVideoStream() };
        CHECK(video != nullptr);
        if (video)
        {
            CHECK_EQ(demuxer.SetActiveStream(CBaseDemuxer::video, static_cast<int>(video->pid)), S_OK);
        }
        CHECK_EQ(demuxer.Start(), S_OK);
        Packet *packet{ nullptr };
        CHECK_EQ(next_packet_retry(demuxer, &packet), S_OK);
        delete packet;
        UINT keys{ 0U };
        CHECK_EQ(demuxer.GetKeyFrameCount(keys), S_OK);
        CHECK_EQ(keys, 1U);
        std::vector<REFERENCE_TIME> keyTimes(keys, 0);
        UINT got{ keys };
        CHECK_EQ(demuxer.GetKeyFrames(&TIME_FORMAT_MEDIA_TIME, keyTimes.data(), got), S_OK);
        CHECK_EQ(got, 1U);
        free_avio(&pb);
    }

    {
        MemoryIo io{ make_h264_mp4_pasp() };
        CLAVFDemuxer demuxer(&lock, &settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.mp4", "mp4"), S_OK);
        const CBaseDemuxer::stream *video{ demuxer.SelectVideoStream() };
        CHECK(video != nullptr);
        if (video && video->streamInfo && !video->streamInfo->mtypes.empty())
        {
            const CMediaType &mt{ video->streamInfo->mtypes.front() };
            CHECK(mt.formattype == FORMAT_MPEG2Video);
            const MPEG2VIDEOINFO *mp2{ reinterpret_cast<const MPEG2VIDEOINFO *>(mt.pbFormat) };
            CHECK(mp2 != nullptr);
            if (mp2)
            {
                CHECK_EQ(mp2->hdr.dwPictAspectRatioX, 64U);
                CHECK_EQ(mp2->hdr.dwPictAspectRatioY, 45U);
            }
        }
        free_avio(&pb);
    }

    {
        MemoryIo io{ make_mkv_two_chapters() };
        CLAVFDemuxer demuxer(&lock, &settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.mkv", "matroska"), S_OK);
        long markers{ 0 };
        CHECK_EQ(demuxer.get_MarkerCount(&markers), S_OK);
        CHECK_EQ(markers, 2);
        long caps{ 0 };
        CHECK_EQ(demuxer.get_ExSeekCapabilities(&caps), S_OK);
        CHECK((caps & AM_EXSEEK_MARKERSEEK) != 0);
        BSTR markerName{ nullptr };
        CHECK_EQ(demuxer.GetMarkerName(1, &markerName), S_OK);
        CHECK(markerName != nullptr);
        if (markerName)
        {
            CHECK(std::wstring(markerName).find(L"CutA") != std::wstring::npos);
            SysFreeString(markerName);
        }
        double markerTime{ -1.0 };
        CHECK_EQ(demuxer.GetMarkerTime(1, &markerTime), S_OK);
        CHECK_EQ(markerTime, 0.0);
        BSTR secondName{ nullptr };
        CHECK_EQ(demuxer.GetMarkerName(2, &secondName), S_OK);
        CHECK(secondName != nullptr);
        if (secondName)
        {
            CHECK(std::wstring(secondName).find(L"CutB") != std::wstring::npos);
            SysFreeString(secondName);
        }
        double secondTime{ -1.0 };
        CHECK_EQ(demuxer.GetMarkerTime(2, &secondTime), S_OK);
        CHECK_EQ(secondTime, 1.0);
        free_avio(&pb);
    }

    {
        MemoryIo io{ make_h264_mp4(true) };
        CLAVFDemuxer demuxer(&lock, &settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.mp4", "mp4"), S_OK);
        const CBaseDemuxer::stream *video{ demuxer.SelectVideoStream() };
        CHECK(video != nullptr);
        if (video)
        {
            CHECK_EQ(demuxer.SetActiveStream(CBaseDemuxer::video, static_cast<int>(video->pid)), S_OK);
        }
        CHECK_EQ(demuxer.Start(), S_OK);
        Packet *packet{ nullptr };
        CHECK_EQ(next_packet_retry(demuxer, &packet), S_OK);
        CHECK(packet != nullptr);
        if (packet)
        {
            CHECK(packet->rtPTS > packet->rtDTS);
            CHECK_EQ(packet->rtStart, packet->rtPTS);
            delete packet;
        }
        free_avio(&pb);
    }

    {
        MemoryIo io{ make_vc1_avi() };
        StubDemuxSettings vc1Settings;
        vc1Settings.vc1TimestampMode = 2;
        CLAVFDemuxer demuxer(&lock, &vc1Settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.avi", "avi"), S_OK);
        demuxer.SettingsChanged(&vc1Settings);
        const CBaseDemuxer::stream *video{ demuxer.SelectVideoStream() };
        CHECK(video != nullptr);
        if (video)
        {
            CHECK_EQ(demuxer.SetActiveStream(CBaseDemuxer::video, static_cast<int>(video->pid)), S_OK);
        }
        CHECK_EQ(demuxer.Start(), S_OK);
        Packet *packet{ nullptr };
        CHECK_EQ(next_packet_retry(demuxer, &packet), S_OK);
        CHECK(packet != nullptr);
        if (packet)
        {
            CHECK((packet->dwFlags & LAV_PACKET_PARSED) == 0U);
            delete packet;
        }
        free_avio(&pb);
    }

    {
        MemoryIo io{ make_vc1_mkv() };
        StubDemuxSettings vc1Settings;
        vc1Settings.vc1TimestampMode = 2;
        CLAVFDemuxer demuxer(&lock, &vc1Settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.mkv", "matroska"), S_OK);
        demuxer.SettingsChanged(&vc1Settings);
        const CBaseDemuxer::stream *video{ demuxer.SelectVideoStream() };
        CHECK(video != nullptr);
        if (video)
        {
            CHECK_EQ(demuxer.SetActiveStream(CBaseDemuxer::video, static_cast<int>(video->pid)), S_OK);
        }
        CHECK_EQ(demuxer.Start(), S_OK);
        Packet *packet{ nullptr };
        CHECK_EQ(next_packet_retry(demuxer, &packet), S_OK);
        CHECK(packet != nullptr);
        if (packet)
        {
            CHECK((packet->dwFlags & LAV_PACKET_PARSED) == 0U);
            CHECK(packet->rtStart != Packet::INVALID_TIME);
            delete packet;
        }
        free_avio(&pb);
    }

    {
        MemoryIo io{ make_pgs_audio_mkv() };
        CLAVFDemuxer demuxer(&lock, &settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.mkv", "matroska"), S_OK);
        CSubtitleSelector eng;
        eng.audioLanguage = "eng";
        eng.subtitleLanguage = "eng";
        const CBaseDemuxer::stream *engSub{ demuxer.SelectSubtitleStream({ eng }, "eng") };
        CHECK(engSub != nullptr);
        if (engSub)
        {
            CHECK((engSub->language == "eng") || (engSub->language == "en"));
        }
        const CBaseDemuxer::stream *mismatch{ demuxer.SelectSubtitleStream({ eng }, "fre") };
        CHECK(mismatch != nullptr);
        if (mismatch)
        {
            CHECK_EQ(mismatch->pid, static_cast<DWORD>(NO_SUBTITLE_PID));
        }
        CSubtitleSelector fre;
        fre.audioLanguage = "fre";
        fre.subtitleLanguage = "fre";
        const CBaseDemuxer::stream *freSub{ demuxer.SelectSubtitleStream({ eng, fre }, "fre") };
        CHECK(freSub != nullptr);
        if (freSub)
        {
            CHECK((freSub->language == "fre") || (freSub->language == "fra"));
        }
        free_avio(&pb);
    }

    {
        MemoryIo io{ make_eac3_ac3_mkv() };
        CLAVFDemuxer demuxer(&lock, &settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.mkv", "matroska"), S_OK);
        const CBaseDemuxer::stream *best{ demuxer.SelectAudioStream({}) };
        CHECK(best != nullptr);
        if (best && best->streamInfo && !best->streamInfo->mtypes.empty())
        {
            CHECK(best->streamInfo->mtypes.front().subtype == MEDIASUBTYPE_DOLBY_DDPLUS);
        }
        free_avio(&pb);
    }

    {
        MemoryIo io{ make_h264_mkv_stereo() };
        CLAVFDemuxer demuxer(&lock, &settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.mkv", "matroska"), S_OK);
        const CBaseDemuxer::stream *video{ demuxer.SelectVideoStream() };
        CHECK(video != nullptr);
        if (video)
        {
            CHECK_EQ(demuxer.SetActiveStream(CBaseDemuxer::video, static_cast<int>(video->pid)), S_OK);
        }
        VARIANT stereo;
        VariantInit(&stereo);
        CHECK_EQ(demuxer.Read(L"stereo_mode", &stereo, nullptr), S_OK);
        CHECK_EQ(stereo.vt, VT_BSTR);
        if ((stereo.vt == VT_BSTR) && stereo.bstrVal)
        {
            CHECK(std::wstring(stereo.bstrVal) == L"sbs_lr");
        }
        VariantClear(&stereo);
        free_avio(&pb);
    }

    {
        MemoryIo io{ make_dovi_dual_annexb_mkv() };
        CLAVFDemuxer demuxer(&lock, &settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.mkv", "matroska"), S_OK);
        CHECK(demuxer.GetNumStreams() >= 2U);
        const CBaseDemuxer::stream *video{ demuxer.SelectVideoStream() };
        CHECK(video != nullptr);
        CHECK(demuxer.SelectVideoELStream(0U) != nullptr);
        if (video)
        {
            CHECK_EQ(demuxer.SetActiveStream(CBaseDemuxer::video, static_cast<int>(video->pid)), S_OK);
            CHECK_EQ(demuxer.Start(), S_OK);
            const long blSize{ static_cast<long>(kDemuxTinyHevc.size()) };
            bool merged{ false };
            for (int attempt{ 0 }; attempt < 16; ++attempt)
            {
                Packet *packet{ nullptr };
                const HRESULT hr{ next_packet_retry(demuxer, &packet) };
                if ((hr != S_OK) || (packet == nullptr))
                {
                    break;
                }
                if ((packet->StreamId == static_cast<DWORD>(video->pid)) && (packet->GetDataSize() > blSize) &&
                    packet_has_annexb_hevc_nal(packet, 62))
                {
                    merged = true;
                }
                delete packet;
                if (merged)
                {
                    break;
                }
            }
            CHECK(merged);
        }
        free_avio(&pb);
    }

    {
        MemoryIo io{ make_dovi_split_mp4() };
        StubDemuxElSettings elSettings;
        CLAVFDemuxer demuxer(&lock, &elSettings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.mp4", "mp4"), S_OK);
        CHECK(demuxer.GetNumStreams() >= 2U);
        const CBaseDemuxer::stream *el{ demuxer.SelectVideoELStream(0U) };
        CHECK(el != nullptr);
        const CBaseDemuxer::stream *video{ demuxer.SelectVideoStream() };
        CHECK(video != nullptr);
        if ((video != nullptr) && (el != nullptr))
        {
            CHECK_EQ(demuxer.GetStreamFlags(static_cast<DWORD>(el->pid)),
                     demuxer.GetStreamFlags(static_cast<DWORD>(video->pid)));
            CHECK_EQ(demuxer.SetActiveStream(CBaseDemuxer::video, static_cast<int>(video->pid)), S_OK);
            CHECK_EQ(demuxer.SetActiveStream(CBaseDemuxer::video_el, static_cast<int>(el->pid)), S_OK);
            CHECK_EQ(demuxer.Start(), S_OK);
            bool sawEl{ false };
            for (int attempt{ 0 }; attempt < 24; ++attempt)
            {
                Packet *packet{ nullptr };
                const HRESULT hr{ next_packet_retry(demuxer, &packet) };
                if ((hr != S_OK) || (packet == nullptr))
                {
                    break;
                }
                if (packet->StreamId == static_cast<DWORD>(el->pid))
                {
                    const BYTE elPayload[]{ 0x26, 0x01, 0xAF };
                    sawEl = (packet_has_hevc_nal(packet, 62) || packet_has_annexb_hevc_nal(packet, 62)) &&
                            packet_contains_bytes(packet, elPayload, sizeof(elPayload));
                }
                delete packet;
                if (sawEl)
                {
                    break;
                }
            }
            CHECK(sawEl);
        }
        free_avio(&pb);
    }

    {
        MemoryIo io{ make_dovi_split_mp4() };
        CLAVFDemuxer demuxer(&lock, &settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.mp4", "mp4"), S_OK);
        CHECK(demuxer.SelectVideoStream() != nullptr);
        CHECK(demuxer.SelectVideoELStream(0U) == nullptr);
        CBaseDemuxer::CStreamList *videos{ demuxer.GetStreams(CBaseDemuxer::video) };
        CHECK(videos != nullptr);
        if (videos)
        {
            CHECK_EQ(videos->size(), 1U);
        }
        free_avio(&pb);
    }

    {
        MemoryIo io{ make_dovi_split_mp4() };
        StubDemuxElSettings elOff;
        CHECK_EQ(elOff.SetDemuxVideoEnhancementLayers(FALSE), S_OK);
        CLAVFDemuxer demuxer(&lock, &elOff);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.mp4", "mp4"), S_OK);
        CHECK(demuxer.SelectVideoStream() != nullptr);
        CHECK(demuxer.SelectVideoELStream(0U) == nullptr);
        CBaseDemuxer::CStreamList *videos{ demuxer.GetStreams(CBaseDemuxer::video) };
        CHECK(videos != nullptr);
        if (videos)
        {
            CHECK_EQ(videos->size(), 1U);
        }
        free_avio(&pb);
    }
}

std::vector<BYTE> make_dvb_sub_ts()
{
    std::vector<BYTE> out;
    std::uint8_t ccPat{ 0 };
    std::uint8_t ccPmt{ 0 };
    std::uint8_t ccVid{ 0 };
    std::uint8_t ccSub{ 0 };

    std::vector<BYTE> pat{ 0x00, 0x00, 0xB0, 0x0D, 0x00, 0x01, 0xC1, 0x00, 0x00, 0x00, 0x01, 0xE1, 0x00 };
    append_crc(pat);
    pat.resize(184U, 0xFF);

    std::vector<BYTE> pmtBody{ 0x00, 0x01, 0xC1, 0x00, 0x00, 0xF0, 0x00, 0xF0, 0x00, 0x1B, 0xF0, 0x00, 0xF0, 0x00, 0x06,
                               0xE1, 0x20, 0xF0, 0x0A, 0x59, 0x08, 'e',  'n',  'g',  0x10, 0x00, 0x01, 0x00, 0x01 };
    std::vector<BYTE> pmt{ 0x00, 0x02, 0xB0, static_cast<BYTE>(pmtBody.size() + 4U) };
    pmt.insert(pmt.end(), pmtBody.begin(), pmtBody.end());
    append_crc(pmt);
    pmt.resize(184U, 0xFF);

    const BYTE sps[]{ 0x00, 0x00, 0x00, 0x01, 0x67, 0x42, 0xC0, 0x1E, 0xD9, 0x00, 0xF0, 0x11, 0x7E, 0xF0,
                      0x11, 0x00, 0x00, 0x03, 0x00, 0x01, 0x00, 0x00, 0x03, 0x00, 0x32, 0x0F, 0x18, 0x31, 0x96 };
    const BYTE pps[]{ 0x00, 0x00, 0x00, 0x01, 0x68, 0xCE, 0x3C, 0x80 };
    const BYTE idr[]{ 0x00, 0x00, 0x00, 0x01, 0x65, 0x88, 0x84, 0x00, 0x0A, 0xFF, 0xFE, 0xF6, 0xF0, 0xFE };
    std::vector<BYTE> vidPes;
    vidPes.insert(vidPes.end(), { 0x00, 0x00, 0x01, 0xE0, 0x00, 0x00, 0x80, 0x80, 0x05, 0x21, 0x00, 0x01, 0x00, 0x01 });
    vidPes.insert(vidPes.end(), sps, sps + sizeof(sps));
    vidPes.insert(vidPes.end(), pps, pps + sizeof(pps));
    vidPes.insert(vidPes.end(), idr, idr + sizeof(idr));

    std::vector<BYTE> payload{ 0x20, 0x00, 0x0F, 0x10, 0x00, 0x01, 0x00, 0x05, 0x00, 0x00, 0x00, 0x00, 0x00, 0xFF };
    std::vector<BYTE> pes{ 0x00, 0x00, 0x01, 0xBD, 0x00, 0x00, 0x80, 0x80, 0x05, 0x21, 0x00, 0x01, 0x00, 0x01 };
    pes.insert(pes.end(), payload.begin(), payload.end());
    const int pesLen{ static_cast<int>(pes.size() - 6U) };
    pes[4U] = static_cast<BYTE>((pesLen >> 8) & 0xFF);
    pes[5U] = static_cast<BYTE>(pesLen & 0xFF);
    vidPes.resize(184U, 0xFF);
    pes.resize(184U, 0xFF);

    for (int i{ 0 }; i < 16; ++i)
    {
        ts_packet(out, 0, true, ccPat, pat.data(), 184);
        ts_packet(out, 0x100, true, ccPmt, pmt.data(), 184);
        ts_packet(out, 0x1000, true, ccVid, vidPes.data(), 184);
        ts_packet(out, 0x120, true, ccSub, pes.data(), 184);
    }
    return out;
}

std::vector<BYTE> make_two_hd_program_ts()
{
    std::vector<BYTE> out;
    std::uint8_t ccPat{ 0 };
    std::uint8_t ccPmt1{ 0 };
    std::uint8_t ccPmt2{ 0 };
    std::uint8_t ccVid1{ 0 };
    std::uint8_t ccVid2{ 0 };
    std::uint8_t ccAud1{ 0 };
    std::uint8_t ccAud2{ 0 };

    std::vector<BYTE> pat{ 0x00, 0x00, 0xB0, 0x11, 0x00, 0x01, 0xC1, 0x00, 0x00, 0x00, 0x01, 0xE1, 0x00, 0x00, 0x02,
                           0xE2, 0x00 };
    append_crc(pat);
    pat.resize(184U, 0xFF);

    std::vector<BYTE> pmt1{ 0x00, 0x02, 0xB0, 0x17, 0x00, 0x01, 0xC1, 0x00, 0x00, 0xF0, 0x00, 0xF0, 0x00, 0x1B, 0xF0,
                            0x00, 0xF0, 0x00, 0x04, 0xE1, 0x01, 0xF0, 0x00 };
    append_crc(pmt1);
    pmt1.resize(184U, 0xFF);

    std::vector<BYTE> pmt2{ 0x00, 0x02, 0xB0, 0x17, 0x00, 0x02, 0xC1, 0x00, 0x00, 0xF0, 0x01, 0xF0, 0x00, 0x1B, 0xF0,
                            0x01, 0xF0, 0x00, 0x04, 0xE2, 0x01, 0xF0, 0x00 };
    append_crc(pmt2);
    pmt2.resize(184U, 0xFF);

    const BYTE sps[]{ 0x00, 0x00, 0x00, 0x01, 0x67, 0x42, 0xC0, 0x1E, 0xD9, 0x00, 0xF0, 0x11, 0x7E, 0xF0,
                      0x11, 0x00, 0x00, 0x03, 0x00, 0x01, 0x00, 0x00, 0x03, 0x00, 0x32, 0x0F, 0x18, 0x31, 0x96 };
    const BYTE pps[]{ 0x00, 0x00, 0x00, 0x01, 0x68, 0xCE, 0x3C, 0x80 };
    const BYTE idr[]{ 0x00, 0x00, 0x00, 0x01, 0x65, 0x88, 0x84, 0x00, 0x0A, 0xFF, 0xFE, 0xF6, 0xF0, 0xFE };
    std::vector<BYTE> sdPes;
    sdPes.insert(sdPes.end(), { 0x00, 0x00, 0x01, 0xE0, 0x00, 0x00, 0x80, 0x80, 0x05, 0x21, 0x00, 0x01, 0x00, 0x01 });
    sdPes.insert(sdPes.end(), sps, sps + sizeof(sps));
    sdPes.insert(sdPes.end(), pps, pps + sizeof(pps));
    sdPes.insert(sdPes.end(), idr, idr + sizeof(idr));
    const std::vector<BYTE> hdPes{ make_video_pes(make_h264_720_annexb()) };
    const std::vector<BYTE> aud1{ make_audio_pes(0xC0, 4) };
    const std::vector<BYTE> aud2{ make_audio_pes(0xC0, 4) };

    for (int i{ 0 }; i < 12; ++i)
    {
        ts_packet(out, 0, true, ccPat, pat.data(), 184);
        ts_packet(out, 0x100, true, ccPmt1, pmt1.data(), 184);
        ts_packet(out, 0x200, true, ccPmt2, pmt2.data(), 184);
        ts_payload(out, 0x1000, ccVid1, sdPes);
        ts_payload(out, 0x1001, ccVid2, hdPes);
        ts_payload(out, 0x101, ccAud1, aud1);
        ts_payload(out, 0x201, ccAud2, aud2);
    }
    return out;
}

std::vector<BYTE> make_dts_ac3_mkv()
{
    std::vector<BYTE> info;
    ebml_uint(info, 0x2AD7B1U, 1000000, 3);
    std::vector<BYTE> tracks;
    const std::vector<BYTE> ac3{ make_audio_track(1, "A_AC3", "eng", nullptr) };
    const std::vector<BYTE> dts{ make_audio_track(2, "A_DTS", "eng", nullptr) };
    ebml_master(tracks, 0xAEU, ac3);
    ebml_master(tracks, 0xAEU, dts);
    std::vector<BYTE> cluster;
    ebml_uint(cluster, 0xE7U, 0, 1);
    return wrap_mkv(info, tracks, cluster);
}

std::vector<BYTE> make_quality_audio_ts_mono_first()
{
    std::vector<BYTE> out;
    std::uint8_t ccPat{ 0 };
    std::uint8_t ccPmt{ 0 };
    std::uint8_t ccMono{ 0 };
    std::uint8_t ccStereo{ 0 };

    std::vector<BYTE> pat{ 0x00, 0x00, 0xB0, 0x0D, 0x00, 0x01, 0xC1, 0x00, 0x00, 0x00, 0x01, 0xE1, 0x00 };
    append_crc(pat);
    pat.resize(184U, 0xFF);
    ts_packet(out, 0, true, ccPat, pat.data(), 184);

    std::vector<BYTE> pmt{ 0x00, 0x02, 0xB0, 0x17, 0x00, 0x01, 0xC1, 0x00, 0x00, 0xE1, 0x01, 0xF0, 0x00, 0x04, 0xE1,
                           0x01, 0xF0, 0x00, 0x04, 0xE1, 0x02, 0xF0, 0x00 };
    append_crc(pmt);
    pmt.resize(184U, 0xFF);
    ts_packet(out, 0x100, true, ccPmt, pmt.data(), 184);

    std::vector<BYTE> stereoFrame{ make_mp2_frame() };
    std::vector<BYTE> monoFrame{ make_mp2_frame() };
    monoFrame[3U] = 0xC0;
    auto pes_from = [](const BYTE streamId, const std::vector<BYTE> &frame) {
        std::vector<BYTE> pes{ 0x00, 0x00, 0x01, streamId, 0x00, 0x00, 0x80, 0x00, 0x00 };
        for (int i{ 0 }; i < 4; ++i)
        {
            pes.insert(pes.end(), frame.begin(), frame.end());
        }
        const int pesLen{ static_cast<int>(pes.size() - 6U) };
        pes[4U] = static_cast<BYTE>((pesLen >> 8) & 0xFF);
        pes[5U] = static_cast<BYTE>(pesLen & 0xFF);
        return pes;
    };
    const std::vector<BYTE> mono{ pes_from(0xC0, monoFrame) };
    const std::vector<BYTE> stereo{ pes_from(0xC1, stereoFrame) };
    ts_payload(out, 0x101, ccMono, mono);
    ts_payload(out, 0x102, ccStereo, stereo);
    for (int i{ 0 }; i < 8; ++i)
    {
        ts_packet(out, 0, true, ccPat, pat.data(), 184);
        ts_packet(out, 0x100, true, ccPmt, pmt.data(), 184);
        ts_payload(out, 0x101, ccMono, mono);
        ts_payload(out, 0x102, ccStereo, stereo);
    }
    return out;
}

std::vector<BYTE> make_dovi_dual_mismatch_mkv()
{
    std::vector<BYTE> info;
    ebml_uint(info, 0x2AD7B1U, 1000000, 3);
    std::vector<BYTE> tracks;
    const std::vector<BYTE> base{ make_hevc_dovi_track(1, false) };
    const std::vector<BYTE> enhancement{ make_hevc_dovi_track(2, true) };
    ebml_master(tracks, 0xAEU, base);
    ebml_master(tracks, 0xAEU, enhancement);

    std::vector<BYTE> cluster;
    ebml_uint(cluster, 0xE7U, 0, 1);
    const std::vector<BYTE> bl{ make_hevc_length_packet() };
    const std::vector<BYTE> rpu{ make_dovi_rpu_length() };
    append_mkv_block(cluster, 0x81, 0, bl);
    append_mkv_block(cluster, 0x82, 40, rpu);
    for (int frame{ 1 }; frame < 8; ++frame)
    {
        const std::int16_t timestamp{ static_cast<std::int16_t>(frame * 40) };
        append_mkv_block(cluster, 0x81, timestamp, bl);
        append_mkv_block(cluster, 0x82, timestamp, rpu);
    }
    return wrap_mkv(info, tracks, cluster);
}

std::vector<BYTE> make_impaired_pgs_mkv()
{
    std::vector<BYTE> info;
    ebml_uint(info, 0x2AD7B1U, 1000000, 3);

    const auto pgsTrack = [](const std::uint64_t number, const bool impaired) {
        std::vector<BYTE> entry;
        ebml_uint(entry, 0xD7U, number, 1);
        ebml_uint(entry, 0x73C5U, number, 1);
        ebml_uint(entry, 0x83U, 0x11, 1);
        ebml_uint(entry, 0x88U, 0, 1);
        ebml_uint(entry, 0x55ABU, impaired ? 1 : 0, 1);
        const BYTE codec[]{ 'S', '_', 'H', 'D', 'M', 'V', '/', 'P', 'G', 'S' };
        ebml_bin(entry, 0x86U, codec, sizeof(codec));
        return entry;
    };

    std::vector<BYTE> tracks;
    ebml_master(tracks, 0xAEU, pgsTrack(1, false));
    ebml_master(tracks, 0xAEU, pgsTrack(2, true));

    std::vector<BYTE> cluster;
    ebml_uint(cluster, 0xE7U, 0, 1);
    return wrap_mkv(info, tracks, cluster);
}

std::vector<BYTE> make_h264_mp4_bitrate_tiebreak()
{
    const std::vector<BYTE> sample{ h264_packet(true) };
    const std::uint32_t lowSize{ static_cast<std::uint32_t>(sample.size()) };
    const std::uint32_t highSize{ lowSize + 32U };
    const std::vector<BYTE> lowTrak{ make_h264_mp4_trak(1U, 64, 64, 2U, lowSize) };
    const std::vector<BYTE> highTrak{ make_h264_mp4_trak(2U, 64, 64, 2U, highSize) };

    std::vector<BYTE> mvhd(100U, 0);
    mvhd[14U] = 0x03;
    mvhd[15U] = 0xE8;
    mvhd[18U] = 0x07;
    mvhd[19U] = 0xD0;
    mvhd[20U] = 0x00;
    mvhd[21U] = 0x01;
    mvhd[36U] = 0x00;
    mvhd[37U] = 0x01;
    mvhd[52U] = 0x00;
    mvhd[53U] = 0x01;
    mvhd[68U] = 0x40;
    mvhd[96U] = 3;

    std::vector<BYTE> moovPayload;
    mp4_box(moovPayload, "mvhd", mvhd);
    mp4_box(moovPayload, "trak", lowTrak);
    mp4_box(moovPayload, "trak", highTrak);
    std::vector<BYTE> moov;
    mp4_box(moov, "moov", moovPayload);

    std::vector<BYTE> ftyp;
    ftyp.insert(ftyp.end(), { 'i', 's', 'o', 'm' });
    be32(ftyp, 0x200);
    ftyp.insert(ftyp.end(), { 'i', 's', 'o', 'm', 'i', 's', 'o', '2', 'a', 'v', 'c', '1', 'm', 'p', '4', '1' });
    std::vector<BYTE> ftypBox;
    mp4_box(ftypBox, "ftyp", ftyp);

    std::vector<BYTE> mdatPayload;
    mdatPayload.insert(mdatPayload.end(), sample.begin(), sample.end());
    mdatPayload.insert(mdatPayload.end(), sample.begin(), sample.end());
    std::vector<BYTE> highSample(highSize, 0);
    std::memcpy(highSample.data(), sample.data(), sample.size());
    mdatPayload.insert(mdatPayload.end(), highSample.begin(), highSample.end());
    mdatPayload.insert(mdatPayload.end(), highSample.begin(), highSample.end());
    std::vector<BYTE> mdatBox;
    mp4_box(mdatBox, "mdat", mdatPayload);

    const std::uint32_t lowOffset{ static_cast<std::uint32_t>(ftypBox.size() + 8U) };
    const std::uint32_t highOffset{ lowOffset + (lowSize * 2U) };
    patch_mp4_stco(moov, { lowOffset, highOffset });

    std::vector<BYTE> out{ ftypBox };
    out.insert(out.end(), mdatBox.begin(), mdatBox.end());
    out.insert(out.end(), moov.begin(), moov.end());
    return out;
}

LAV_TEST(demux, leftover_programs_seek_and_packets)
{
    StubDemuxSettings settings;
    CCritSec lock;

    {
        MemoryIo io{ make_dvb_sub_ts() };
        CLAVFDemuxer demuxer(&lock, &settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.ts", "mpegts"), S_OK);
        const CBaseDemuxer::stream *sub{ select_any_subtitle(demuxer) };
        CHECK(sub != nullptr);
        if (sub)
        {
            CHECK(sub->pid != NO_SUBTITLE_PID);
            CHECK(sub->streamInfo != nullptr);
            if (sub->streamInfo && !sub->streamInfo->mtypes.empty())
            {
                CHECK(sub->streamInfo->mtypes.front().subtype == MEDIASUBTYPE_DVB_SUBTITLES);
            }
            CHECK_EQ(demuxer.SetActiveStream(CBaseDemuxer::subpic, static_cast<int>(sub->pid)), S_OK);
            CHECK_EQ(demuxer.Start(), S_OK);
            Packet *packet{ nullptr };
            HRESULT dvbHr{ S_FALSE };
            for (int attempt{ 0 }; (attempt < 64) && (dvbHr == S_FALSE); ++attempt)
            {
                packet = nullptr;
                dvbHr = demuxer.GetNextPacket(&packet);
            }
            CHECK_EQ(dvbHr, S_OK);
            CHECK(packet != nullptr);
            if (packet)
            {
                CHECK(packet->GetDataSize() >= 2);
                if ((packet->GetData() != nullptr) && (packet->GetDataSize() >= 2))
                {
                    CHECK_EQ(packet->GetData()[0U], 0x20);
                    CHECK_EQ(packet->GetData()[1U], 0x00);
                }
                delete packet;
            }
        }
        free_avio(&pb);
    }

    {
        MemoryIo io{ make_two_hd_program_ts() };
        CLAVFDemuxer demuxer(&lock, &settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.ts", "mpegts"), S_OK);
        const CBaseDemuxer::stream *video{ demuxer.SelectVideoStream() };
        CHECK(video != nullptr);
        bool sawHd{ false };
        for (UINT track{ 0U }; track < demuxer.GetTrackCount(); ++track)
        {
            TrackElement info{};
            if (!demuxer.GetTrackInfo(track, &info) || (info.Type != TypeVideo))
            {
                continue;
            }
            TrackExtendedInfoVideo ext{};
            CHECK(demuxer.GetTrackExtendedInfo(track, &ext));
            sawHd = sawHd || (ext.PixelWidth == 1280U);
        }
        CHECK(sawHd);
        free_avio(&pb);
    }

    {
        MemoryIo io{ make_dts_ac3_mkv() };
        CLAVFDemuxer demuxer(&lock, &settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.mkv", "matroska"), S_OK);
        const CBaseDemuxer::stream *best{ demuxer.SelectAudioStream({}) };
        CHECK(best != nullptr);
        if (best && best->streamInfo && !best->streamInfo->mtypes.empty())
        {
            bool sawDts{ false };
            for (const CMediaType &mt : best->streamInfo->mtypes)
            {
                sawDts = sawDts || (mt.subtype == MEDIASUBTYPE_WAVE_DTS) || (mt.subtype == MEDIASUBTYPE_DTS) ||
                         (mt.subtype == MEDIASUBTYPE_DTS_HD);
            }
            CHECK(sawDts);
        }
        free_avio(&pb);
    }

    {
        MemoryIo io{ make_raw_h264() };
        CLAVFDemuxer demuxer(&lock, &settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.h264", "h264"), S_OK);
        CHECK_EQ(demuxer.GetDuration(), -1);
        const CBaseDemuxer::stream *video{ demuxer.SelectVideoStream() };
        CHECK(video != nullptr);
        if (video)
        {
            CHECK_EQ(demuxer.SetActiveStream(CBaseDemuxer::video, static_cast<int>(video->pid)), S_OK);
        }
        CHECK_EQ(demuxer.Start(), S_OK);
        Packet *first{ nullptr };
        CHECK_EQ(next_packet_retry(demuxer, &first), S_OK);
        CHECK(first != nullptr);
        std::vector<BYTE> firstBytes;
        if (first)
        {
            firstBytes.assign(first->GetData(), first->GetData() + first->GetDataSize());
            delete first;
        }
        CHECK_EQ(demuxer.Seek(0), S_OK);
        Packet *again{ nullptr };
        CHECK_EQ(next_packet_retry(demuxer, &again), S_OK);
        CHECK(again != nullptr);
        if (again)
        {
            CHECK_EQ(again->GetDataSize(), static_cast<long>(firstBytes.size()));
            if ((again->GetData() != nullptr) && (again->GetDataSize() == static_cast<long>(firstBytes.size())) &&
                !firstBytes.empty())
            {
                CHECK(std::memcmp(again->GetData(), firstBytes.data(), firstBytes.size()) == 0);
            }
            delete again;
        }
        free_avio(&pb);
    }

    {
        MemoryIo io{ make_quality_audio_ts_mono_first() };
        StubDemuxSettings plain;
        plain.preferHighQuality = FALSE;
        CLAVFDemuxer demuxer(&lock, &plain);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.ts", "mpegts"), S_OK);
        const CBaseDemuxer::stream *first{ demuxer.SelectAudioStream({}) };
        CHECK(first != nullptr);
        if (first)
        {
            CHECK_EQ(first->pid, 0U);
        }
        free_avio(&pb);

        StubDemuxSettings quality;
        quality.preferHighQuality = TRUE;
        CLAVFDemuxer ranked(&lock, &quality);
        AVIOContext *rankedPb{ nullptr };
        CHECK_EQ(open_memory(ranked, io, &rankedPb, L"memory.ts", "mpegts"), S_OK);
        const CBaseDemuxer::stream *best{ ranked.SelectAudioStream({}) };
        CHECK(best != nullptr);
        if (best)
        {
            TrackExtendedInfoAudio ext{};
            CHECK(ranked.GetTrackExtendedInfo(static_cast<UINT>(best->pid), &ext));
            CHECK_EQ(ext.Channels, 2U);
        }
        free_avio(&rankedPb);
    }

    {
        MemoryIo io{ make_flac_cuesheet() };
        CLAVFDemuxer demuxer(&lock, &settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.flac", "flac"), S_OK);
        BSTR title{ nullptr };
        CHECK_EQ(demuxer.get_Title(&title), S_OK);
        CHECK(title != nullptr);
        if (title)
        {
            CHECK(std::wstring(title).find(L"Album") != std::wstring::npos);
            SysFreeString(title);
        }
        free_avio(&pb);
    }

    {
        CLAVFDemuxer demuxer(&lock, &settings);
        CMediaType vorbis;
        vorbis.majortype = MEDIATYPE_Audio;
        vorbis.subtype = MEDIASUBTYPE_Vorbis2;
        vorbis.formattype = FORMAT_VorbisFormat2;
        VORBISFORMAT2 vf2{};
        vf2.Channels = 2;
        vf2.SamplesPerSec = 44100;
        vorbis.SetFormat(reinterpret_cast<BYTE *>(&vf2), sizeof(vf2));
        settings.mediaTypes[1] = vorbis;
        Packet vorbisPacket;
        vorbisPacket.StreamId = 1;
        const std::vector<BYTE> truncated{ 2, 30, 10 };
        std::vector<BYTE> truncatedPad{ padded(truncated) };
        CHECK_EQ(LavUnitDemuxerAccess::CreatePacketMediaType(demuxer, &vorbisPacket, AV_CODEC_ID_VORBIS,
                                                             truncatedPad.data(), static_cast<int>(truncated.size())),
                 S_OK);
        CHECK(vorbisPacket.pmt != nullptr);
        if (vorbisPacket.pmt)
        {
            CHECK_EQ(vorbisPacket.pmt->cbFormat, static_cast<ULONG>(sizeof(VORBISFORMAT2)));
            DeleteMediaType(vorbisPacket.pmt);
            vorbisPacket.pmt = nullptr;
        }
    }

    {
        MemoryIo io{ make_hdmv_truehd_ts() };
        CLAVFDemuxer demuxer(&lock, &settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.ts", "mpegts"), S_OK);
        CBaseDemuxer::CStreamList *audio{ demuxer.GetStreams(CBaseDemuxer::audio) };
        CHECK(audio != nullptr);
        const CBaseDemuxer::stream *truehd{ nullptr };
        const CBaseDemuxer::stream *ac3{ nullptr };
        if (audio)
        {
            for (const CBaseDemuxer::stream &item : *audio)
            {
                if (item.streamInfo == nullptr)
                {
                    continue;
                }
                for (const CMediaType &mt : item.streamInfo->mtypes)
                {
                    if ((mt.subtype == MEDIASUBTYPE_DOLBY_TRUEHD) || (mt.subtype == MEDIASUBTYPE_DOLBY_TRUEHD_ARCSOFT))
                    {
                        truehd = &item;
                    }
                    if (mt.subtype == MEDIASUBTYPE_DOLBY_AC3)
                    {
                        ac3 = &item;
                    }
                }
            }
        }
        CHECK(truehd != nullptr);
        CHECK(ac3 != nullptr);
        if (truehd)
        {
            CHECK_EQ(demuxer.SetActiveStream(CBaseDemuxer::audio, static_cast<int>(truehd->pid)), S_OK);
            CHECK_EQ(demuxer.Start(), S_OK);
            Packet *packet{ nullptr };
            CHECK_EQ(next_packet_retry(demuxer, &packet), S_OK);
            CHECK(packet != nullptr);
            if (packet)
            {
                CHECK(packet->GetDataSize() > 0);
                CHECK_EQ(packet->StreamId, static_cast<DWORD>(truehd->pid));
                delete packet;
            }
        }
        if (ac3 && truehd)
        {
            CHECK_EQ(demuxer.SetActiveStream(CBaseDemuxer::audio, static_cast<int>(ac3->pid)), S_OK);
            CHECK_EQ(demuxer.Seek(0), S_OK);
            CHECK_EQ(demuxer.Start(), S_OK);
            Packet *ac3Packet{ nullptr };
            HRESULT ac3Hr{ S_FALSE };
            for (int attempt{ 0 }; (attempt < 64) && (ac3Hr == S_FALSE); ++attempt)
            {
                ac3Packet = nullptr;
                ac3Hr = demuxer.GetNextPacket(&ac3Packet);
            }
            CHECK_EQ(ac3Hr, S_OK);
            CHECK(ac3Packet != nullptr);
            if (ac3Packet)
            {
                CHECK_EQ(ac3Packet->StreamId, static_cast<DWORD>(ac3->pid));
                delete ac3Packet;
            }
            CHECK_EQ(demuxer.SetActiveStream(CBaseDemuxer::audio, static_cast<int>(truehd->pid)), S_OK);
            CHECK_EQ(demuxer.Seek(0), S_OK);
            Packet *thdPacket{ nullptr };
            CHECK_EQ(next_packet_retry(demuxer, &thdPacket), S_OK);
            CHECK(thdPacket != nullptr);
            if (thdPacket)
            {
                CHECK_EQ(thdPacket->StreamId, static_cast<DWORD>(truehd->pid));
                CHECK(thdPacket->GetDataSize() > 0);
                delete thdPacket;
            }
        }
        free_avio(&pb);
    }

    {
        MemoryIo io{ make_dovi_dual_mismatch_mkv() };
        CLAVFDemuxer demuxer(&lock, &settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.mkv", "matroska"), S_OK);
        const CBaseDemuxer::stream *video{ demuxer.SelectVideoStream() };
        CHECK(video != nullptr);
        CHECK(demuxer.SelectVideoELStream(0U) != nullptr);
        if (video)
        {
            CHECK_EQ(demuxer.SetActiveStream(CBaseDemuxer::video, static_cast<int>(video->pid)), S_OK);
            CHECK_EQ(demuxer.Start(), S_OK);
            bool sawUnmerged{ false };
            bool sawMerged{ false };
            for (int attempt{ 0 }; attempt < 24; ++attempt)
            {
                Packet *packet{ nullptr };
                const HRESULT hr{ next_packet_retry(demuxer, &packet) };
                if ((hr != S_OK) || (packet == nullptr))
                {
                    break;
                }
                if (packet->StreamId == static_cast<DWORD>(video->pid))
                {
                    if (!packet_has_hevc_nal(packet, 62))
                    {
                        sawUnmerged = true;
                    }
                    else
                    {
                        sawMerged = true;
                    }
                }
                delete packet;
            }
            CHECK(sawUnmerged);
            CHECK(sawMerged);
        }
        free_avio(&pb);
    }

    {
        StubDemuxSettings settings;
        CCritSec lock;
        CLAVFDemuxer demuxer(&lock, &settings);
        const BYTE baseBytes[]{ 0x00, 0x00, 0x00, 0x01, 0x65 };
        const BYTE extBytes[]{ 0x00, 0x00, 0x00, 0x01, 0x14 };
        Packet *matchedBase{ new Packet() };
        Packet *matchedExt{ new Packet() };
        CHECK(matchedBase->SetData(baseBytes, static_cast<int>(sizeof(baseBytes))) >= 0);
        CHECK(matchedExt->SetData(extBytes, static_cast<int>(sizeof(extBytes))) >= 0);
        matchedBase->rtDTS = 1000;
        matchedExt->rtDTS = 1000;
        CHECK_EQ(LavUnitDemuxerAccess::QueueMVCExtension(demuxer, matchedExt), S_OK);
        CHECK_EQ(LavUnitDemuxerAccess::CombineMVCBaseExtension(demuxer, matchedBase), S_OK);
        CHECK_EQ(matchedBase->GetDataSize(), static_cast<int>(sizeof(baseBytes) + sizeof(extBytes)));
        CHECK_EQ(matchedBase->GetData()[5U], 0x00);
        CHECK_EQ(matchedBase->GetData()[9U], 0x14);
        delete matchedBase;

        Packet *lateBase{ new Packet() };
        Packet *earlyExt{ new Packet() };
        CHECK(lateBase->SetData(baseBytes, static_cast<int>(sizeof(baseBytes))) >= 0);
        CHECK(earlyExt->SetData(extBytes, static_cast<int>(sizeof(extBytes))) >= 0);
        lateBase->rtDTS = 2000;
        earlyExt->rtDTS = 1000;
        CHECK_EQ(LavUnitDemuxerAccess::QueueMVCExtension(demuxer, earlyExt), S_OK);
        CHECK_EQ(LavUnitDemuxerAccess::CombineMVCBaseExtension(demuxer, lateBase), S_FALSE);
        CHECK_EQ(lateBase->GetDataSize(), static_cast<int>(sizeof(baseBytes)));
        delete lateBase;

        Packet *earlyBase{ new Packet() };
        Packet *lateExt{ new Packet() };
        CHECK(earlyBase->SetData(baseBytes, static_cast<int>(sizeof(baseBytes))) >= 0);
        CHECK(lateExt->SetData(extBytes, static_cast<int>(sizeof(extBytes))) >= 0);
        earlyBase->rtDTS = 1000;
        lateExt->rtDTS = 2000;
        CHECK_EQ(LavUnitDemuxerAccess::QueueMVCExtension(demuxer, lateExt), S_OK);
        CHECK_EQ(LavUnitDemuxerAccess::CombineMVCBaseExtension(demuxer, earlyBase), S_FALSE);
        CHECK_EQ(earlyBase->GetDataSize(), static_cast<int>(sizeof(baseBytes)));
        CHECK_EQ(LavUnitDemuxerAccess::FlushMVCExtensionQueue(demuxer), S_OK);
        delete earlyBase;

        Packet *untimedBase{ new Packet() };
        Packet *untimedExt{ new Packet() };
        CHECK(untimedBase->SetData(baseBytes, static_cast<int>(sizeof(baseBytes))) >= 0);
        CHECK(untimedExt->SetData(extBytes, static_cast<int>(sizeof(extBytes))) >= 0);
        untimedBase->rtDTS = Packet::INVALID_TIME;
        untimedExt->rtDTS = 3000;
        CHECK_EQ(LavUnitDemuxerAccess::QueueMVCExtension(demuxer, untimedExt), S_OK);
        CHECK_EQ(LavUnitDemuxerAccess::CombineMVCBaseExtension(demuxer, untimedBase), S_OK);
        CHECK_EQ(untimedBase->GetDataSize(), static_cast<int>(sizeof(baseBytes) + sizeof(extBytes)));
        delete untimedBase;
    }

    {
        MemoryIo io{ std::vector<BYTE>(kMpeg4IFrame.begin(), kMpeg4IFrame.end()) };
        CLAVFDemuxer demuxer(&lock, &settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.m4v", "m4v"), S_OK);
        const CBaseDemuxer::stream *video{ demuxer.SelectVideoStream() };
        CHECK(video != nullptr);
        if (video)
        {
            CHECK_EQ(demuxer.SetActiveStream(CBaseDemuxer::video, static_cast<int>(video->pid)), S_OK);
            CHECK(demuxer.GetHasBFrames(static_cast<DWORD>(video->pid)) >= 0);
            CHECK(demuxer.GetPixelFormat(static_cast<DWORD>(video->pid)) != AV_PIX_FMT_NONE);
        }
        CHECK_EQ(demuxer.Start(), S_OK);
        Packet *packet{ nullptr };
        CHECK_EQ(next_packet_retry(demuxer, &packet), S_OK);
        CHECK(packet != nullptr);
        if (packet)
        {
            CHECK(packet->GetDataSize() > 0);
            delete packet;
        }
        free_avio(&pb);
    }

    {
        std::vector<BYTE> mpeg4B{ kMpeg4IFrame.begin(), kMpeg4IFrame.end() };
        mpeg4B[22U] = static_cast<BYTE>(mpeg4B[22U] & 0x7FU);
        MemoryIo io{ mpeg4B };
        CLAVFDemuxer demuxer(&lock, &settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.m4v", "m4v"), S_OK);
        const CBaseDemuxer::stream *video{ demuxer.SelectVideoStream() };
        CHECK(video != nullptr);
        if (video)
        {
            CHECK_EQ(demuxer.SetActiveStream(CBaseDemuxer::video, static_cast<int>(video->pid)), S_OK);
        }
        CHECK_EQ(demuxer.Start(), S_OK);
        Packet *packet{ nullptr };
        CHECK_EQ(next_packet_retry(demuxer, &packet), S_OK);
        CHECK(packet != nullptr);
        if (packet)
        {
            CHECK(packet->GetDataSize() > 0);
            delete packet;
        }
        if (video)
        {
            CHECK(demuxer.GetHasBFrames(static_cast<DWORD>(video->pid)) > 0);
        }
        free_avio(&pb);
    }

    {
        MemoryIo io{ make_mpeg1_es() };
        CLAVFDemuxer demuxer(&lock, &settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.m1v", "mpegvideo"), S_OK);
        const CBaseDemuxer::stream *video{ demuxer.SelectVideoStream() };
        CHECK(video != nullptr);
        if (video)
        {
            CHECK_EQ(demuxer.SetActiveStream(CBaseDemuxer::video, static_cast<int>(video->pid)), S_OK);
        }
        CHECK_EQ(demuxer.Start(), S_OK);
        Packet *packet{ nullptr };
        CHECK_EQ(next_packet_retry(demuxer, &packet), S_OK);
        CHECK(packet != nullptr);
        if (packet)
        {
            CHECK(packet->GetDataSize() > 0);
            if (packet->rtPTS != Packet::INVALID_TIME)
            {
                CHECK_EQ(packet->rtStart, packet->rtPTS);
            }
            else
            {
                CHECK_EQ(packet->rtStart, Packet::INVALID_TIME);
            }
            delete packet;
        }
        free_avio(&pb);
    }

    {
        MemoryIo io{ make_h264_mp4(false) };
        CLAVFDemuxer demuxer(&lock, &settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.mp4", "mp4"), S_OK);
        CMediaType pcm;
        pcm.majortype = MEDIATYPE_Audio;
        pcm.subtype = MEDIASUBTYPE_PCM;
        pcm.formattype = FORMAT_WaveFormatEx;
        WAVEFORMATEX wfex{};
        wfex.wFormatTag = WAVE_FORMAT_PCM;
        wfex.nChannels = 2;
        wfex.nSamplesPerSec = 48000;
        wfex.wBitsPerSample = 16;
        wfex.nBlockAlign = 4;
        wfex.nAvgBytesPerSec = 192000;
        pcm.SetFormat(reinterpret_cast<BYTE *>(&wfex), sizeof(wfex));
        settings.mediaTypes[8] = pcm;
        Packet pcmPacket;
        pcmPacket.StreamId = 8;
        BYTE param[16U]{};
        const std::uint32_t flags{ AV_SIDE_DATA_PARAM_CHANGE_CHANNEL_LAYOUT | AV_SIDE_DATA_PARAM_CHANGE_SAMPLE_RATE };
        param[0U] = static_cast<BYTE>(flags);
        param[12U] = 0x44;
        param[13U] = 0xAC;
        CHECK_EQ(LavUnitDemuxerAccess::CreatePacketMediaType(demuxer, &pcmPacket, AV_CODEC_ID_PCM_S16LE, nullptr, 0, param,
                                                             16),
                 S_OK);
        CHECK(pcmPacket.pmt != nullptr);
        if (pcmPacket.pmt)
        {
            WAVEFORMATEX *out{ reinterpret_cast<WAVEFORMATEX *>(pcmPacket.pmt->pbFormat) };
            CHECK_EQ(out->nSamplesPerSec, 44100U);
            DeleteMediaType(pcmPacket.pmt);
            pcmPacket.pmt = nullptr;
        }
        free_avio(&pb);
    }

    {
        MemoryIo io{ make_impaired_pgs_mkv() };
        CLAVFDemuxer demuxer(&lock, &settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.mkv", "matroska"), S_OK);
        CSubtitleSelector impaired;
        impaired.audioLanguage = "*";
        impaired.subtitleLanguage = "*";
        impaired.dwFlagsSet = SUBTITLE_FLAG_IMPAIRED;
        const CBaseDemuxer::stream *sub{ demuxer.SelectSubtitleStream({ impaired }, "") };
        CHECK(sub != nullptr);
        if (sub)
        {
            CHECK_EQ(sub->pid, 1U);
        }
        free_avio(&pb);
    }

    {
        MemoryIo io{ make_h264_mp4_bitrate_tiebreak() };
        CHECK(!io.data.empty());
        CLAVFDemuxer demuxer(&lock, &settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.mp4", "mp4"), S_OK);
        CBaseDemuxer::CStreamList *videos{ demuxer.GetStreams(CBaseDemuxer::video) };
        CHECK(videos != nullptr);
        if (videos)
        {
            CHECK(videos->size() >= 2U);
        }
        const CBaseDemuxer::stream *video{ demuxer.SelectVideoStream() };
        CHECK(video != nullptr);
        if (video)
        {
            CHECK_EQ(video->pid, 1U);
        }
        free_avio(&pb);
    }

    {
        MemoryIo io{ make_wav(false) };
        CLAVFDemuxer demuxer(&lock, &settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.wav", "wav"), S_OK);
        CMediaType vih2Mt;
        vih2Mt.majortype = MEDIATYPE_Video;
        vih2Mt.subtype = MEDIASUBTYPE_MP4V;
        vih2Mt.formattype = FORMAT_VideoInfo2;
        VIDEOINFOHEADER2 vih2fmt{};
        vih2fmt.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        vih2fmt.bmiHeader.biWidth = 64;
        vih2fmt.bmiHeader.biHeight = 48;
        vih2Mt.SetFormat(reinterpret_cast<BYTE *>(&vih2fmt), sizeof(vih2fmt));
        settings.mediaTypes[9] = vih2Mt;
        Packet dimPacket;
        dimPacket.StreamId = 9;
        BYTE dim[20U]{};
        const std::uint32_t dimFlags{ AV_SIDE_DATA_PARAM_CHANGE_DIMENSIONS | AV_SIDE_DATA_PARAM_CHANGE_ASPECTRATIO };
        std::memcpy(dim, &dimFlags, sizeof(dimFlags));
        dim[4U] = 0x40;
        dim[5U] = 0x01;
        dim[8U] = 0xF0;
        dim[12U] = 16;
        dim[16U] = 9;
        CHECK_EQ(LavUnitDemuxerAccess::CreatePacketMediaType(demuxer, &dimPacket, AV_CODEC_ID_MPEG4, nullptr, 0, dim, 20),
                 S_OK);
        CHECK(dimPacket.pmt != nullptr);
        if (dimPacket.pmt)
        {
            VIDEOINFOHEADER2 *out{ reinterpret_cast<VIDEOINFOHEADER2 *>(dimPacket.pmt->pbFormat) };
            CHECK_EQ(out->bmiHeader.biWidth, 320);
            CHECK_EQ(out->bmiHeader.biHeight, 240);
            CHECK(out->dwPictAspectRatioX > 0U);
            CHECK(out->dwPictAspectRatioY > 0U);
            DeleteMediaType(dimPacket.pmt);
            dimPacket.pmt = nullptr;
        }
        free_avio(&pb);
    }

    {
        MemoryIo io{ make_pgs_mkv() };
        StubDemuxSettings pgsSettings;
        pgsSettings.pgsForced = TRUE;
        CLAVFDemuxer demuxer(&lock, &pgsSettings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.mkv", "matroska"), S_OK);
        bool sawForcedInfo{ false };
        for (UINT track{ 0U }; track < demuxer.GetTrackCount(); ++track)
        {
            TrackElement info{};
            if (!demuxer.GetTrackInfo(track, &info) || (info.Type != TypeSubtitle) || !info.FlagForced)
            {
                continue;
            }
            sawForcedInfo = true;
            CHECK_EQ(info.FlagDefault, 0);
        }
        CHECK(sawForcedInfo);
        free_avio(&pb);
    }

    {
        MemoryIo io{ make_srt_mkv() };
        CLAVFDemuxer demuxer(&lock, &settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.mkv", "matroska"), S_OK);
        const CBaseDemuxer::stream *sub{ select_any_subtitle(demuxer) };
        CHECK(sub != nullptr);
        if (sub)
        {
            CHECK_EQ(demuxer.SetActiveStream(CBaseDemuxer::subpic, static_cast<int>(sub->pid)), S_OK);
        }
        CHECK_EQ(demuxer.Start(), S_OK);
        Packet *packet{ nullptr };
        CHECK_EQ(next_packet_retry(demuxer, &packet), S_OK);
        CHECK(packet != nullptr);
        if (packet)
        {
            CHECK((packet->dwFlags & LAV_PACKET_SRT) != 0U);
            delete packet;
        }
        free_avio(&pb);
    }

    {
        MemoryIo io{ make_rv40_mkv() };
        CHECK(!io.data.empty());
        CLAVFDemuxer demuxer(&lock, &settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.mkv", "matroska"), S_OK);
        const CBaseDemuxer::stream *video{ demuxer.SelectVideoStream() };
        CHECK(video != nullptr);
        if (video)
        {
            CHECK((demuxer.GetStreamFlags(static_cast<DWORD>(video->pid)) & LAV_STREAM_FLAG_RV34_MKV) != 0U);
            CHECK_EQ(demuxer.SetActiveStream(CBaseDemuxer::video, static_cast<int>(video->pid)), S_OK);
        }
        CHECK_EQ(demuxer.Start(), S_OK);
        Packet *packet{ nullptr };
        CHECK_EQ(next_packet_retry(demuxer, &packet), S_OK);
        CHECK(packet != nullptr);
        if (packet)
        {
            CHECK(packet->rtPTS != Packet::INVALID_TIME);
            CHECK(packet->rtDTS != Packet::INVALID_TIME);
            CHECK_EQ(packet->rtStart, packet->rtDTS);
            delete packet;
        }
        free_avio(&pb);
    }
}

namespace
{
void gap_append_be16(std::vector<BYTE> &out, const std::uint16_t value)
{
    out.push_back(static_cast<BYTE>((value >> 8) & 0xFFU));
    out.push_back(static_cast<BYTE>(value & 0xFFU));
}

void gap_append_be32(std::vector<BYTE> &out, const std::uint32_t value)
{
    out.push_back(static_cast<BYTE>((value >> 24) & 0xFFU));
    out.push_back(static_cast<BYTE>((value >> 16) & 0xFFU));
    out.push_back(static_cast<BYTE>((value >> 8) & 0xFFU));
    out.push_back(static_cast<BYTE>(value & 0xFFU));
}

void gap_append_str8(std::vector<BYTE> &out, const char *text)
{
    const std::size_t size{ std::strlen(text) };
    out.push_back(static_cast<BYTE>(size));
    out.insert(out.end(), text, text + size);
}

std::vector<BYTE> gap_dts_core(const bool es)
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
    w.write(es ? 1U : 0U, 1);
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
    std::memcpy(frame.data(), bytes.data(), (bytes.size() < frame.size()) ? bytes.size() : frame.size());
    return frame;
}

void gap_pad_writer(BitWriter &writer, const std::size_t bytes)
{
    writer.pad();
    while (writer.bytes().size() < bytes)
    {
        writer.write(0, 8);
    }
}

std::vector<BYTE> gap_dts_xll()
{
    BitWriter w;
    w.write(0x41A29547U, 32);
    w.write(0, 4);
    w.write(15, 8);
    w.write(15, 5);
    w.write(32, 16);
    w.write(0, 4);
    w.write(4, 4);
    w.write(4, 4);
    gap_pad_writer(w, 48U);
    return std::vector<BYTE>(w.bytes().begin(), w.bytes().end());
}

std::vector<BYTE> gap_dts_lbr()
{
    std::vector<BYTE> out{ 0x0A, 0x80, 0x19, 0x21, 0x02, 0x0C };
    out.resize(32U, 0);
    return out;
}

std::vector<BYTE> gap_dts_exss_frame(const unsigned codingMode, const unsigned extensionMask,
                                     const std::vector<BYTE> &component)
{
    constexpr std::size_t kHeader{ 32U };
    const std::size_t total{ kHeader + component.size() };
    BitWriter w;
    w.write(0x64582025U, 32);
    w.write(0, 8);
    w.write(0, 2);
    w.write(0, 1);
    w.write(static_cast<std::uint32_t>(kHeader - 1U), 8);
    w.write(static_cast<std::uint32_t>(total - 1U), 16);
    w.write(1, 1);
    w.write(0, 2);
    w.write(0, 3);
    w.write(0, 1);
    w.write(0, 3);
    w.write(0, 3);
    w.write(0, 1);
    w.write(0, 1);
    w.write(static_cast<std::uint32_t>(component.size() - 1U), 16);
    w.write(11, 9);
    w.write(0, 3);
    w.write(0, 1);
    w.write(0, 1);
    w.write(0, 1);
    w.write(16, 5);
    w.write(12, 4);
    w.write(1, 8);
    w.write(0, 1);
    w.write(0, 3);
    w.write(0, 1);
    w.write(0, 1);
    w.write(codingMode, 2);
    if (codingMode == 0U)
    {
        w.write(extensionMask, 12);
        if ((extensionMask & 0x080U) != 0U)
        {
            w.write(static_cast<std::uint32_t>(component.size() - 1U), 12);
        }
    }
    else if (codingMode == 1U)
    {
        w.write(static_cast<std::uint32_t>(component.size() - 1U), 16);
        w.write(0, 1);
        w.write(0, 3);
    }
    else if (codingMode == 2U)
    {
        w.write(static_cast<std::uint32_t>(component.size() - 1U), 14);
        w.write(0, 1);
    }
    gap_pad_writer(w, kHeader);
    std::vector<BYTE> out(w.bytes().begin(), w.bytes().end());
    out.insert(out.end(), component.begin(), component.end());
    return out;
}

std::vector<BYTE> gap_dts_ma()
{
    std::vector<BYTE> out{ gap_dts_core(false) };
    const std::vector<BYTE> exss{ gap_dts_exss_frame(1U, 0U, gap_dts_xll()) };
    out.insert(out.end(), exss.begin(), exss.end());
    return out;
}

std::vector<BYTE> gap_dts_exss(const unsigned codingMode, const unsigned extensionMask)
{
    if (codingMode == 2U)
    {
        return gap_dts_exss_frame(2U, 0U, gap_dts_lbr());
    }
    std::vector<BYTE> component(16U, 0);
    std::vector<BYTE> out{ gap_dts_core(false) };
    const std::vector<BYTE> exss{ gap_dts_exss_frame(codingMode, extensionMask, component) };
    out.insert(out.end(), exss.begin(), exss.end());
    return out;
}

std::vector<BYTE> gap_make_audio_mkv(const char *firstCodec, const char *secondCodec, const std::vector<BYTE> *firstExtra,
                                     const std::vector<BYTE> *secondExtra, const std::vector<BYTE> *firstPacket,
                                     const std::vector<BYTE> *secondPacket)
{
    std::vector<BYTE> info;
    ebml_uint(info, 0x2AD7B1U, 1000000, 3);

    std::vector<BYTE> tracks;
    const std::vector<BYTE> first{ make_audio_track(1, firstCodec, "eng", firstExtra) };
    const std::vector<BYTE> second{ make_audio_track(2, secondCodec, "eng", secondExtra) };
    ebml_master(tracks, 0xAEU, first);
    ebml_master(tracks, 0xAEU, second);

    std::vector<BYTE> cluster;
    ebml_uint(cluster, 0xE7U, 0, 1);
    if (firstPacket != nullptr)
    {
        append_mkv_block(cluster, 0x81, 0, *firstPacket);
        append_mkv_block(cluster, 0x81, 20, *firstPacket);
    }
    if (secondPacket != nullptr)
    {
        append_mkv_block(cluster, 0x82, 0, *secondPacket);
        append_mkv_block(cluster, 0x82, 20, *secondPacket);
    }
    return wrap_mkv(info, tracks, cluster);
}

std::vector<BYTE> gap_make_pmp()
{
    const std::vector<BYTE> video{ h264_packet(false) };
    const std::vector<BYTE> audio{ make_mp2_frame() };
    const std::uint32_t packetSize{ 17U + static_cast<std::uint32_t>(video.size()) +
                                    static_cast<std::uint32_t>(audio.size()) };

    std::vector<BYTE> out{ 'p', 'm', 'p', 'm' };
    leftover_append_u32(out, 1);
    leftover_append_u32(out, 1);
    leftover_append_u32(out, 1);
    leftover_append_u32(out, 64);
    leftover_append_u32(out, 64);
    leftover_append_u32(out, 1);
    leftover_append_u32(out, 25);
    leftover_append_u32(out, 0);
    leftover_append_u16(out, 1);
    out.insert(out.end(), 10U, 0);
    leftover_append_u32(out, 48000);
    leftover_append_u32(out, 1);
    leftover_append_u32(out, (packetSize << 1) | 1U);

    out.push_back(1);
    out.insert(out.end(), 8U, 0);
    leftover_append_u32(out, static_cast<std::uint32_t>(video.size()));
    leftover_append_u32(out, static_cast<std::uint32_t>(audio.size()));
    out.insert(out.end(), video.begin(), video.end());
    out.insert(out.end(), audio.begin(), audio.end());
    return out;
}

std::vector<BYTE> gap_make_mpeg2_avi()
{
    const std::vector<BYTE> frame{ 0x00, 0x00, 0x01, 0xB3, 0x10, 0x00, 0x10, 0x13, 0xFF, 0xFF, 0xE0, 0x18 };
    const int width{ 16 };
    const int height{ 16 };

    std::vector<BYTE> strf;
    leftover_append_u32(strf, 40);
    leftover_append_u32(strf, static_cast<std::uint32_t>(width));
    leftover_append_u32(strf, static_cast<std::uint32_t>(height));
    leftover_append_u16(strf, 1);
    leftover_append_u16(strf, 12);
    leftover_append_fourcc(strf, "mpg2");
    leftover_append_u32(strf, static_cast<std::uint32_t>(frame.size()));
    leftover_append_u32(strf, 0);
    leftover_append_u32(strf, 0);
    leftover_append_u32(strf, 0);
    leftover_append_u32(strf, 0);

    std::vector<BYTE> strh;
    leftover_append_fourcc(strh, "vids");
    leftover_append_fourcc(strh, "mpg2");
    leftover_append_u32(strh, 0);
    leftover_append_u16(strh, 0);
    leftover_append_u16(strh, 0);
    leftover_append_u32(strh, 0);
    leftover_append_u32(strh, 1);
    leftover_append_u32(strh, 25);
    leftover_append_u32(strh, 0);
    leftover_append_u32(strh, 1);
    leftover_append_u32(strh, static_cast<std::uint32_t>(frame.size()));
    leftover_append_u32(strh, 0xFFFFFFFFU);
    leftover_append_u32(strh, 0);
    leftover_append_u16(strh, 0);
    leftover_append_u16(strh, 0);
    leftover_append_u16(strh, static_cast<std::uint16_t>(width));
    leftover_append_u16(strh, static_cast<std::uint16_t>(height));

    std::vector<BYTE> strl{ leftover_chunk("strh", strh) };
    const auto strfChunk{ leftover_chunk("strf", strf) };
    strl.insert(strl.end(), strfChunk.begin(), strfChunk.end());

    std::vector<BYTE> avih(56U, 0);
    avih[0U] = 0xA0;
    avih[1U] = 0x86;
    avih[2U] = 0x01;
    avih[12U] = 0x10;
    avih[24U] = 1;
    avih[32U] = static_cast<BYTE>(width);
    avih[36U] = static_cast<BYTE>(height);

    std::vector<BYTE> hdrl{ leftover_chunk("avih", avih) };
    const auto strlList{ leftover_list("strl", strl) };
    hdrl.insert(hdrl.end(), strlList.begin(), strlList.end());

    std::vector<BYTE> movi{ leftover_chunk("00dc", frame) };

    std::vector<BYTE> avi;
    leftover_append_fourcc(avi, "RIFF");
    const auto hdrlList{ leftover_list("hdrl", hdrl) };
    const auto moviList{ leftover_list("movi", movi) };
    leftover_append_u32(avi, static_cast<std::uint32_t>(4U + hdrlList.size() + moviList.size()));
    leftover_append_fourcc(avi, "AVI ");
    avi.insert(avi.end(), hdrlList.begin(), hdrlList.end());
    avi.insert(avi.end(), moviList.begin(), moviList.end());
    return avi;
}

std::vector<BYTE> gap_make_extensible_avi()
{
    const std::vector<BYTE> mp2{ make_mp2_frame() };
    const std::vector<BYTE> pcm(64U, 0x11);

    std::vector<BYTE> mp2Strf;
    leftover_append_u16(mp2Strf, 0x0050);
    leftover_append_u16(mp2Strf, 2);
    leftover_append_u32(mp2Strf, 48000);
    leftover_append_u32(mp2Strf, 16000);
    leftover_append_u16(mp2Strf, 1);
    leftover_append_u16(mp2Strf, 0);
    leftover_append_u16(mp2Strf, 0);

    std::vector<BYTE> pcmStrf;
    leftover_append_u16(pcmStrf, 0xFFFE);
    leftover_append_u16(pcmStrf, 2);
    leftover_append_u32(pcmStrf, 48000);
    leftover_append_u32(pcmStrf, 192000);
    leftover_append_u16(pcmStrf, 4);
    leftover_append_u16(pcmStrf, 16);
    leftover_append_u16(pcmStrf, 22);
    leftover_append_u16(pcmStrf, 16);
    leftover_append_u32(pcmStrf, 3);
    leftover_append_u32(pcmStrf, 1);
    leftover_append_u16(pcmStrf, 0);
    leftover_append_u16(pcmStrf, 0x0010);
    pcmStrf.push_back(0x80);
    pcmStrf.push_back(0x00);
    pcmStrf.push_back(0x00);
    pcmStrf.push_back(0xAA);
    pcmStrf.push_back(0x00);
    pcmStrf.push_back(0x38);
    pcmStrf.push_back(0x9B);
    pcmStrf.push_back(0x71);

    auto audioStream = [](const std::vector<BYTE> &strf, const std::uint32_t sampleSize) {
        std::vector<BYTE> strh;
        leftover_append_fourcc(strh, "auds");
        leftover_append_fourcc(strh, "\0\0\0\0");
        leftover_append_u32(strh, 0);
        leftover_append_u16(strh, 0);
        leftover_append_u16(strh, 0);
        leftover_append_u32(strh, 0);
        leftover_append_u32(strh, 1);
        leftover_append_u32(strh, 48000);
        leftover_append_u32(strh, 0);
        leftover_append_u32(strh, 1);
        leftover_append_u32(strh, sampleSize);
        leftover_append_u32(strh, 0xFFFFFFFFU);
        leftover_append_u32(strh, sampleSize);
        leftover_append_u16(strh, 0);
        leftover_append_u16(strh, 0);
        leftover_append_u16(strh, 0);
        leftover_append_u16(strh, 0);
        std::vector<BYTE> strl{ leftover_chunk("strh", strh) };
        const auto strfChunk{ leftover_chunk("strf", strf) };
        strl.insert(strl.end(), strfChunk.begin(), strfChunk.end());
        return leftover_list("strl", strl);
    };

    std::vector<BYTE> avih(56U, 0);
    avih[0U] = 0xA0;
    avih[1U] = 0x86;
    avih[2U] = 0x01;
    avih[12U] = 0x10;
    avih[24U] = 2;
    avih[32U] = 16;
    avih[36U] = 16;

    std::vector<BYTE> hdrl{ leftover_chunk("avih", avih) };
    const auto mp2List{ audioStream(mp2Strf, static_cast<std::uint32_t>(mp2.size())) };
    const auto pcmList{ audioStream(pcmStrf, 4) };
    hdrl.insert(hdrl.end(), mp2List.begin(), mp2List.end());
    hdrl.insert(hdrl.end(), pcmList.begin(), pcmList.end());

    std::vector<BYTE> movi{ leftover_chunk("00wb", mp2) };
    const auto pcmChunk{ leftover_chunk("01wb", pcm) };
    movi.insert(movi.end(), pcmChunk.begin(), pcmChunk.end());

    std::vector<BYTE> avi;
    leftover_append_fourcc(avi, "RIFF");
    const auto hdrlList{ leftover_list("hdrl", hdrl) };
    const auto moviList{ leftover_list("movi", movi) };
    leftover_append_u32(avi, static_cast<std::uint32_t>(4U + hdrlList.size() + moviList.size()));
    leftover_append_fourcc(avi, "AVI ");
    avi.insert(avi.end(), hdrlList.begin(), hdrlList.end());
    avi.insert(avi.end(), moviList.begin(), moviList.end());
    return avi;
}

std::vector<BYTE> gap_make_s302m_frame()
{
    constexpr std::uint32_t kPayload{ 16U };
    const std::uint32_t header{ kPayload << 16 };
    std::vector<BYTE> frame(4U + kPayload, 0);
    frame[0U] = static_cast<BYTE>((header >> 24) & 0xFFU);
    frame[1U] = static_cast<BYTE>((header >> 16) & 0xFFU);
    frame[2U] = static_cast<BYTE>((header >> 8) & 0xFFU);
    frame[3U] = static_cast<BYTE>(header & 0xFFU);
    return frame;
}

std::vector<BYTE> gap_make_s302m_ts()
{
    std::vector<BYTE> out;
    std::uint8_t ccPat{ 0 };
    std::uint8_t ccPmt{ 0 };
    std::uint8_t ccS302{ 0 };
    std::uint8_t ccMp2{ 0 };

    std::vector<BYTE> pat{ 0x00, 0x00, 0xB0, 0x0D, 0x00, 0x01, 0xC1, 0x00, 0x00, 0x00, 0x01, 0xE1, 0x00 };
    append_crc(pat);
    pat.resize(184U, 0xFF);
    ts_packet(out, 0, true, ccPat, pat.data(), 184);

    std::vector<BYTE> pmt{ 0x00, 0x02, 0xB0, 0x1D, 0x00, 0x01, 0xC1, 0x00, 0x00, 0xE1, 0x01, 0xF0, 0x00, 0x06, 0xE1,
                           0x01, 0xF0, 0x06, 0x05, 0x04, 'B',  'S',  'S',  'D',  0x04, 0xE1, 0x02, 0xF0, 0x00 };
    append_crc(pmt);
    pmt.resize(184U, 0xFF);
    ts_packet(out, 0x100, true, ccPmt, pmt.data(), 184);

    const std::vector<BYTE> s302{ gap_make_s302m_frame() };
    std::vector<BYTE> s302Pes{ 0x00, 0x00, 0x01, 0xBD, 0x00, 0x00, 0x80, 0x00, 0x00 };
    s302Pes.insert(s302Pes.end(), s302.begin(), s302.end());
    const int s302Len{ static_cast<int>(s302Pes.size() - 6U) };
    s302Pes[4U] = static_cast<BYTE>((s302Len >> 8) & 0xFF);
    s302Pes[5U] = static_cast<BYTE>(s302Len & 0xFF);

    const std::vector<BYTE> mp2Pes{ make_audio_pes(0xC0, 4) };
    ts_payload(out, 0x101, ccS302, s302Pes);
    ts_payload(out, 0x102, ccMp2, mp2Pes);
    for (int i{ 0 }; i < 8; ++i)
    {
        ts_packet(out, 0, true, ccPat, pat.data(), 184);
        ts_packet(out, 0x100, true, ccPmt, pmt.data(), 184);
        ts_payload(out, 0x101, ccS302, s302Pes);
        ts_payload(out, 0x102, ccMp2, mp2Pes);
    }
    return out;
}

void gap_append_rm_chunk(std::vector<BYTE> &out, const char *tag, const std::uint16_t version,
                         const std::vector<BYTE> &payload)
{
    leftover_append_fourcc(out, tag);
    gap_append_be32(out, static_cast<std::uint32_t>(payload.size() + 10U));
    gap_append_be16(out, version);
    out.insert(out.end(), payload.begin(), payload.end());
}

std::vector<BYTE> gap_make_bd_pes(const BYTE *payload, const std::size_t payloadSize)
{
    std::vector<BYTE> pes{ 0x00, 0x00, 0x01, 0xBD, 0x00, 0x00, 0x80, 0x00, 0x00 };
    pes.insert(pes.end(), payload, payload + payloadSize);
    const int pesLen{ static_cast<int>(pes.size() - 6U) };
    pes[4U] = static_cast<BYTE>((pesLen >> 8) & 0xFF);
    pes[5U] = static_cast<BYTE>(pesLen & 0xFF);
    return pes;
}

std::vector<BYTE> gap_make_hdmv_audio_ts(const BYTE primaryType, const int primaryPid, const BYTE *primaryPayload,
                                         const std::size_t primarySize, const BYTE secondaryType, const int secondaryPid,
                                         const BYTE *secondaryPayload, const std::size_t secondarySize,
                                         const BYTE extraType = 0, const int extraPid = 0,
                                         const BYTE *extraPayload = nullptr, const std::size_t extraSize = 0U)
{
    std::vector<BYTE> out;
    std::uint8_t ccPat{ 0 };
    std::uint8_t ccPmt{ 0 };
    std::uint8_t ccPrimary{ 0 };
    std::uint8_t ccSecondary{ 0 };
    std::uint8_t ccExtra{ 0 };

    std::vector<BYTE> pat{ 0x00, 0x00, 0xB0, 0x0D, 0x00, 0x01, 0xC1, 0x00, 0x00, 0x00, 0x01, 0xE1, 0x00 };
    append_crc(pat);
    pat.resize(184U, 0xFF);

    std::vector<BYTE> pmtBody{ 0x00, 0x01, 0xC1, 0x00, 0x00, static_cast<BYTE>(0xE0U | ((primaryPid >> 8) & 0x1F)),
                               static_cast<BYTE>(primaryPid & 0xFF), 0xF0, 0x06, 0x05, 0x04, 'H', 'D', 'M', 'V',
                               primaryType, static_cast<BYTE>(0xE0U | ((primaryPid >> 8) & 0x1F)),
                               static_cast<BYTE>(primaryPid & 0xFF), 0xF0, 0x00, secondaryType,
                               static_cast<BYTE>(0xE0U | ((secondaryPid >> 8) & 0x1F)),
                               static_cast<BYTE>(secondaryPid & 0xFF), 0xF0, 0x00 };
    if (extraType != 0)
    {
        pmtBody.push_back(extraType);
        pmtBody.push_back(static_cast<BYTE>(0xE0U | ((extraPid >> 8) & 0x1F)));
        pmtBody.push_back(static_cast<BYTE>(extraPid & 0xFF));
        pmtBody.push_back(0xF0);
        pmtBody.push_back(0x00);
    }
    std::vector<BYTE> pmt{ 0x00, 0x02, 0xB0, static_cast<BYTE>(pmtBody.size() + 4U) };
    pmt.insert(pmt.end(), pmtBody.begin(), pmtBody.end());
    append_crc(pmt);
    pmt.resize(184U, 0xFF);

    const std::vector<BYTE> primaryPes{ gap_make_bd_pes(primaryPayload, primarySize) };
    const std::vector<BYTE> secondaryPes{ gap_make_bd_pes(secondaryPayload, secondarySize) };
    std::vector<BYTE> extraPes;
    if (extraType != 0)
    {
        extraPes = gap_make_bd_pes(extraPayload, extraSize);
    }

    for (int i{ 0 }; i < 8; ++i)
    {
        ts_packet(out, 0, true, ccPat, pat.data(), 184);
        ts_packet(out, 0x100, true, ccPmt, pmt.data(), 184);
        ts_payload(out, primaryPid, ccPrimary, primaryPes);
        ts_payload(out, secondaryPid, ccSecondary, secondaryPes);
        if (extraType != 0)
        {
            ts_payload(out, extraPid, ccExtra, extraPes);
        }
    }
    return out;
}

std::vector<BYTE> gap_make_rm_video_mdpr(const std::uint16_t id, const std::uint32_t bitrate)
{
    std::vector<BYTE> codec;
    gap_append_be32(codec, 34);
    leftover_append_fourcc(codec, "VIDO");
    leftover_append_fourcc(codec, "RV20");
    gap_append_be16(codec, 16);
    gap_append_be16(codec, 16);
    gap_append_be16(codec, 24);
    gap_append_be32(codec, 0);
    gap_append_be16(codec, 24);
    gap_append_be32(codec, 0);
    gap_append_be16(codec, 8);
    gap_append_be32(codec, 0x20103001U);

    std::vector<BYTE> mdpr;
    gap_append_be16(mdpr, id);
    gap_append_be32(mdpr, bitrate);
    gap_append_be32(mdpr, bitrate);
    gap_append_be32(mdpr, 1024);
    gap_append_be32(mdpr, 1024);
    gap_append_be32(mdpr, 0);
    gap_append_be32(mdpr, 0);
    gap_append_be32(mdpr, 1000);
    gap_append_str8(mdpr, "video");
    gap_append_str8(mdpr, "video/x-pn-realvideo");
    gap_append_be32(mdpr, static_cast<std::uint32_t>(codec.size()));
    mdpr.insert(mdpr.end(), codec.begin(), codec.end());
    return mdpr;
}

void gap_append_rm_packet(std::vector<BYTE> &out, const std::uint16_t stream, const std::uint32_t timestamp)
{
    const std::vector<BYTE> payload{ 0xC0, 0x80, 0x08, 0x80, 0x00, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88 };
    gap_append_be16(out, 0);
    gap_append_be16(out, static_cast<std::uint16_t>(12U + payload.size()));
    gap_append_be16(out, stream);
    gap_append_be32(out, timestamp);
    out.push_back(0);
    out.push_back(2);
    out.insert(out.end(), payload.begin(), payload.end());
}

std::vector<BYTE> gap_make_rm()
{
    std::vector<BYTE> out;
    leftover_append_fourcc(out, ".RMF");
    gap_append_be32(out, 18);
    gap_append_be16(out, 0);
    gap_append_be32(out, 0);
    gap_append_be32(out, 4);

    std::vector<BYTE> prop;
    gap_append_be32(prop, 100000);
    gap_append_be32(prop, 100000);
    gap_append_be32(prop, 1024);
    gap_append_be32(prop, 1024);
    gap_append_be32(prop, 4);
    gap_append_be32(prop, 1000);
    gap_append_be32(prop, 0);
    gap_append_be32(prop, 0);
    gap_append_be32(prop, 0);
    gap_append_be16(prop, 2);
    gap_append_be16(prop, 0);
    gap_append_rm_chunk(out, "PROP", 0, prop);

    const std::vector<BYTE> first{ gap_make_rm_video_mdpr(0, 200000) };
    const std::vector<BYTE> second{ gap_make_rm_video_mdpr(1, 100000) };
    gap_append_rm_chunk(out, "MDPR", 0, first);
    gap_append_rm_chunk(out, "MDPR", 0, second);

    std::vector<BYTE> dataHead;
    gap_append_be32(dataHead, 4);
    gap_append_be32(dataHead, 0);
    leftover_append_fourcc(out, "DATA");
    gap_append_be32(out, static_cast<std::uint32_t>(10U + dataHead.size() + (4U * 25U)));
    gap_append_be16(out, 0);
    out.insert(out.end(), dataHead.begin(), dataHead.end());

    for (std::uint16_t i{ 0 }; i < 4U; ++i)
    {
        gap_append_rm_packet(out, 1, static_cast<std::uint32_t>(i) * 40U);
    }
    return out;
}
}

LAV_TEST(demux, remaining_gap_selection_and_flags)
{
    CCritSec lock;

    {
        MemoryIo io{ make_vc1_avi() };
        StubDemuxSettings vc1Settings;
        vc1Settings.vc1TimestampMode = 2;
        vc1Settings.vc1CorrectionRequired = TRUE;
        CLAVFDemuxer demuxer(&lock, &vc1Settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.avi", "avi"), S_OK);
        demuxer.SettingsChanged(&vc1Settings);
        const CBaseDemuxer::stream *video{ demuxer.SelectVideoStream() };
        CHECK(video != nullptr);
        if (video)
        {
            CHECK_EQ(demuxer.SetActiveStream(CBaseDemuxer::video, static_cast<int>(video->pid)), S_OK);
        }
        CHECK_EQ(demuxer.Start(), S_OK);
        Packet *packet{ nullptr };
        CHECK_EQ(next_packet_retry(demuxer, &packet), S_OK);
        CHECK(packet != nullptr);
        if (packet)
        {
            CHECK((packet->dwFlags & LAV_PACKET_PARSED) != 0U);
            CHECK(packet->rtDTS != Packet::INVALID_TIME);
            CHECK_EQ(packet->rtStart, packet->rtDTS);
            delete packet;
        }
        free_avio(&pb);
    }

    {
        MemoryIo io{ make_vc1_mkv() };
        StubDemuxSettings vc1Settings;
        vc1Settings.vc1TimestampMode = 2;
        vc1Settings.vc1CorrectionRequired = TRUE;
        CLAVFDemuxer demuxer(&lock, &vc1Settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.mkv", "matroska"), S_OK);
        demuxer.SettingsChanged(&vc1Settings);
        const CBaseDemuxer::stream *video{ demuxer.SelectVideoStream() };
        CHECK(video != nullptr);
        if (video)
        {
            CHECK_EQ(demuxer.SetActiveStream(CBaseDemuxer::video, static_cast<int>(video->pid)), S_OK);
        }
        CHECK_EQ(demuxer.Start(), S_OK);
        Packet *packet{ nullptr };
        CHECK_EQ(next_packet_retry(demuxer, &packet), S_OK);
        CHECK(packet != nullptr);
        if (packet)
        {
            CHECK((packet->dwFlags & LAV_PACKET_PARSED) == 0U);
            CHECK(packet->rtStart != Packet::INVALID_TIME);
            delete packet;
        }
        free_avio(&pb);
    }

    {
        const std::vector<BYTE> aacExtra{ 0x11, 0x90 };
        MemoryIo io{ gap_make_audio_mkv("A_MPEG/L3", "A_AAC", nullptr, &aacExtra, nullptr, nullptr) };
        StubDemuxSettings quality;
        quality.preferHighQuality = TRUE;
        CLAVFDemuxer demuxer(&lock, &quality);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.mkv", "matroska"), S_OK);
        const CBaseDemuxer::stream *best{ demuxer.SelectAudioStream({}) };
        CHECK(best != nullptr);
        if (best)
        {
            CHECK_EQ(best->pid, 1U);
        }
        free_avio(&pb);
    }

    {
        MemoryIo io{ gap_make_pmp() };
        StubDemuxSettings settings;
        CLAVFDemuxer demuxer(&lock, &settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.pmp", "pmp"), S_OK);
        const CBaseDemuxer::stream *video{ demuxer.SelectVideoStream() };
        CHECK(video != nullptr);
        if (video)
        {
            CHECK_EQ(demuxer.GetStreamFlags(static_cast<DWORD>(video->pid)) & LAV_STREAM_FLAG_ONLY_DTS,
                     static_cast<DWORD>(LAV_STREAM_FLAG_ONLY_DTS));
            CHECK_EQ(demuxer.SetActiveStream(CBaseDemuxer::video, static_cast<int>(video->pid)), S_OK);
        }
        CHECK_EQ(demuxer.Start(), S_OK);
        Packet *packet{ nullptr };
        CHECK_EQ(next_packet_retry(demuxer, &packet), S_OK);
        CHECK(packet != nullptr);
        if (packet)
        {
            delete packet;
        }
        free_avio(&pb);
    }

    {
        MemoryIo io{ gap_make_mpeg2_avi() };
        StubDemuxSettings settings;
        CLAVFDemuxer demuxer(&lock, &settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.avi", "avi"), S_OK);
        const CBaseDemuxer::stream *video{ demuxer.SelectVideoStream() };
        CHECK(video != nullptr);
        if (video)
        {
            CHECK_EQ(demuxer.SetActiveStream(CBaseDemuxer::video, static_cast<int>(video->pid)), S_OK);
        }
        CHECK_EQ(demuxer.Start(), S_OK);
        Packet *packet{ nullptr };
        CHECK_EQ(next_packet_retry(demuxer, &packet), S_OK);
        CHECK(packet != nullptr);
        if (packet)
        {
            CHECK(packet->rtDTS != Packet::INVALID_TIME);
            delete packet;
        }
        free_avio(&pb);
    }

    {
        const std::vector<BYTE> core{ gap_dts_core(false) };
        const std::vector<BYTE> es{ gap_dts_core(true) };
        MemoryIo io{ gap_make_audio_mkv("A_DTS", "A_DTS", nullptr, nullptr, &core, &es) };
        StubDemuxSettings quality;
        quality.preferHighQuality = TRUE;
        CLAVFDemuxer demuxer(&lock, &quality);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.mkv", "matroska"), S_OK);
        const CBaseDemuxer::stream *best{ demuxer.SelectAudioStream({}) };
        CHECK(best != nullptr);
        if (best)
        {
            CHECK_EQ(best->pid, 1U);
        }
        free_avio(&pb);
    }

    {
        const std::vector<BYTE> core{ gap_dts_core(false) };
        const std::vector<BYTE> hd{ gap_dts_ma() };
        MemoryIo io{ gap_make_audio_mkv("A_DTS", "A_DTS", nullptr, nullptr, &core, &hd) };
        StubDemuxSettings quality;
        quality.preferHighQuality = TRUE;
        CLAVFDemuxer demuxer(&lock, &quality);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.mkv", "matroska"), S_OK);
        AVStream *coreSt{ demuxer.GetAVStreamByPID(1) };
        AVStream *hdSt{ demuxer.GetAVStreamByPID(2) };
        CHECK(coreSt != nullptr);
        CHECK(hdSt != nullptr);
        if (coreSt)
        {
            CHECK_EQ(coreSt->codecpar->profile, AV_PROFILE_DTS);
        }
        if (hdSt)
        {
            CHECK_EQ(hdSt->codecpar->profile, AV_PROFILE_DTS_HD_MA);
        }
        const CBaseDemuxer::stream *best{ demuxer.SelectAudioStream({}) };
        CHECK(best != nullptr);
        if (best)
        {
            CHECK_EQ(best->pid, 1U);
        }
        free_avio(&pb);
    }

    {
        const std::vector<BYTE> core{ gap_dts_core(false) };
        const std::vector<BYTE> hra{ gap_dts_exss(0, 0x080U) };
        MemoryIo io{ gap_make_audio_mkv("A_DTS", "A_DTS", nullptr, nullptr, &core, &hra) };
        StubDemuxSettings quality;
        quality.preferHighQuality = TRUE;
        CLAVFDemuxer demuxer(&lock, &quality);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.mkv", "matroska"), S_OK);
        AVStream *hraSt{ demuxer.GetAVStreamByPID(2) };
        CHECK(hraSt != nullptr);
        if (hraSt)
        {
            CHECK_EQ(hraSt->codecpar->profile, AV_PROFILE_DTS_HD_HRA);
        }
        const CBaseDemuxer::stream *best{ demuxer.SelectAudioStream({}) };
        CHECK(best != nullptr);
        if (best)
        {
            CHECK_EQ(best->pid, 1U);
        }
        free_avio(&pb);
    }

    {
        const std::vector<BYTE> core{ gap_dts_core(false) };
        const std::vector<BYTE> express{ gap_dts_exss(2, 0) };
        MemoryIo io{ gap_make_audio_mkv("A_DTS", "A_DTS", nullptr, nullptr, &core, &express) };
        StubDemuxSettings quality;
        quality.preferHighQuality = TRUE;
        CLAVFDemuxer demuxer(&lock, &quality);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.mkv", "matroska"), S_OK);
        AVStream *expressSt{ demuxer.GetAVStreamByPID(2) };
        CHECK(expressSt != nullptr);
        if (expressSt)
        {
            CHECK_EQ(expressSt->codecpar->profile, AV_PROFILE_DTS_EXPRESS);
        }
        const CBaseDemuxer::stream *best{ demuxer.SelectAudioStream({}) };
        CHECK(best != nullptr);
        if (best)
        {
            CHECK_EQ(best->pid, 0U);
        }
        free_avio(&pb);
    }

    {
        MemoryIo io{ gap_make_extensible_avi() };
        StubDemuxSettings quality;
        quality.preferHighQuality = TRUE;
        CLAVFDemuxer demuxer(&lock, &quality);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.avi", "avi"), S_OK);
        const CBaseDemuxer::stream *best{ demuxer.SelectAudioStream({}) };
        CHECK(best != nullptr);
        if (best)
        {
            CHECK_EQ(best->pid, 1U);
        }
        free_avio(&pb);
    }

    {
        MemoryIo io{ gap_make_s302m_ts() };
        StubDemuxSettings quality;
        quality.preferHighQuality = TRUE;
        CLAVFDemuxer demuxer(&lock, &quality);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.ts", "mpegts"), S_OK);
        const CBaseDemuxer::stream *best{ demuxer.SelectAudioStream({}) };
        CHECK(best != nullptr);
        if (best)
        {
            CHECK_EQ(best->pid, 1U);
            TrackExtendedInfoAudio ext{};
            CHECK(demuxer.GetTrackExtendedInfo(static_cast<UINT>(best->pid), &ext));
            CHECK_EQ(ext.Channels, 2U);
            AVStream *selected{ demuxer.GetAVStreamByPID(0x102) };
            CHECK(selected != nullptr);
            if (selected)
            {
                CHECK_EQ(selected->codecpar->codec_id, AV_CODEC_ID_MP2);
            }
        }
        AVStream *s302{ demuxer.GetAVStreamByPID(0x101) };
        CHECK(s302 != nullptr);
        if (s302)
        {
            CHECK_EQ(s302->codecpar->codec_id, AV_CODEC_ID_S302M);
            CHECK(s302->codecpar->codec_tag != -1);
        }
        free_avio(&pb);
    }

    {
        MemoryIo io{ gap_make_rm() };
        StubDemuxSettings settings;
        CLAVFDemuxer demuxer(&lock, &settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.rm", "rm"), S_OK);
        CHECK(demuxer.GetNumStreams() >= 2U);
        AVStream *rm0{ demuxer.GetAVStreamByPID(0) };
        AVStream *rm1{ demuxer.GetAVStreamByPID(1) };
        CHECK(rm0 != nullptr);
        CHECK(rm1 != nullptr);
        if (rm0)
        {
            CHECK_EQ(rm0->codecpar->codec_id, AV_CODEC_ID_RV20);
        }
        if (rm1)
        {
            CHECK_EQ(rm1->codecpar->codec_id, AV_CODEC_ID_RV20);
            CHECK(av_lav_stream_codec_info_nb_frames(rm1) > 0);
        }
        const CBaseDemuxer::stream *video{ demuxer.SelectVideoStream() };
        CHECK(video != nullptr);
        if (video)
        {
            CHECK_EQ(video->pid, 1U);
        }
        free_avio(&pb);
    }

    {
        const std::vector<BYTE> dts{ gap_dts_core(false) };
        MemoryIo io{ gap_make_hdmv_audio_ts(0x81, 0x1100, kAc3Frame.data(), kAc3Frame.size(), 0xA2, 0x1101, dts.data(),
                                            dts.size(), 0x82, 0x1102, dts.data(), dts.size()) };
        StubDemuxSettings settings;
        CLAVFDemuxer demuxer(&lock, &settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.ts", "mpegts"), S_OK);
        AVStream *ac3{ demuxer.GetAVStreamByPID(0x1100) };
        AVStream *secondaryDts{ demuxer.GetAVStreamByPID(0x1101) };
        AVStream *primaryDts{ demuxer.GetAVStreamByPID(0x1102) };
        CHECK(ac3 != nullptr);
        CHECK(secondaryDts != nullptr);
        CHECK(primaryDts != nullptr);
        if (ac3)
        {
            CHECK_EQ(ac3->codecpar->codec_id, AV_CODEC_ID_AC3);
            CHECK((ac3->disposition & LAVF_DISPOSITION_SECONDARY_AUDIO) == 0);
        }
        if (secondaryDts)
        {
            CHECK_EQ(secondaryDts->codecpar->codec_id, AV_CODEC_ID_DTS);
            CHECK_EQ(secondaryDts->codecpar->codec_tag, 0xA2);
            CHECK((secondaryDts->disposition & LAVF_DISPOSITION_SECONDARY_AUDIO) != 0);
            CHECK(lavf_get_stream_description(secondaryDts, false).find("secondary") != std::string::npos);
        }
        if (primaryDts)
        {
            CHECK_EQ(primaryDts->codecpar->codec_id, AV_CODEC_ID_DTS);
            CHECK_EQ(primaryDts->codecpar->codec_tag, 0x82);
            CHECK((primaryDts->disposition & LAVF_DISPOSITION_SECONDARY_AUDIO) == 0);
        }
        free_avio(&pb);
    }

    {
        MemoryIo io{ gap_make_hdmv_audio_ts(0x84, 0x1100, kEac3Frame.data(), kEac3Frame.size(), 0xA1, 0x1101,
                                            kEac3Frame.data(), kEac3Frame.size()) };
        StubDemuxSettings settings;
        CLAVFDemuxer demuxer(&lock, &settings);
        AVIOContext *pb{ nullptr };
        CHECK_EQ(open_memory(demuxer, io, &pb, L"memory.ts", "mpegts"), S_OK);
        AVStream *primaryEac3{ demuxer.GetAVStreamByPID(0x1100) };
        AVStream *secondaryEac3{ demuxer.GetAVStreamByPID(0x1101) };
        CHECK(primaryEac3 != nullptr);
        CHECK(secondaryEac3 != nullptr);
        if (primaryEac3)
        {
            CHECK_EQ(primaryEac3->codecpar->codec_id, AV_CODEC_ID_EAC3);
            CHECK((primaryEac3->disposition & LAVF_DISPOSITION_SECONDARY_AUDIO) == 0);
        }
        if (secondaryEac3)
        {
            CHECK_EQ(secondaryEac3->codecpar->codec_id, AV_CODEC_ID_EAC3);
            CHECK_EQ(secondaryEac3->codecpar->codec_tag, 0xA1);
            CHECK((secondaryEac3->disposition & LAVF_DISPOSITION_SECONDARY_AUDIO) != 0);
            CHECK(lavf_get_stream_description(secondaryEac3, false).find("secondary") != std::string::npos);
        }
        free_avio(&pb);
    }
}
