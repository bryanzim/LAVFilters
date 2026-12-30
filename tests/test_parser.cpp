#include "harness.h"

#include "prefix.h"

#ifdef _WIN32
#include <Commctrl.h>
#endif

#include "IMediaSideDataFFmpeg.h"
#include "OutputPin.h"
#include "Packet.h"
#include "PacketAllocator.h"
#include "moreuuids.h"

#include <deque>
#include <vector>

CBaseFilter *lav_unit_create_test_filter(CCritSec *lock);

struct LavUnitPinAccess
{
    static Packet *Pop(CLAVOutputPin &pin)
    {
        return pin.m_queue.Get();
    }
};

namespace
{
Packet *make_packet(const std::vector<BYTE> &data)
{
    Packet *packet{ new Packet() };
    packet->SetData(data.data(), static_cast<int>(data.size()));
    packet->rtStart = 0;
    packet->bSyncPoint = TRUE;
    return packet;
}

std::vector<BYTE> annexb_nal(const BYTE nal, const std::vector<BYTE> &payload)
{
    std::vector<BYTE> out{ 0, 0, 0, 1, nal };
    out.insert(out.end(), payload.begin(), payload.end());
    return out;
}
}

LAV_TEST(streamparser, h264_aac_pgs)
{
    CCritSec lock;
    CBaseFilter *filter{ lav_unit_create_test_filter(&lock) };
    {
    std::deque<CMediaType> types;
    CMediaType mt;
    mt.majortype = MEDIATYPE_Video;
    mt.subtype = MEDIASUBTYPE_AVC1;
    types.push_back(mt);
    HRESULT phr{ S_OK };
    CLAVOutputPin pin(types, L"Video", filter, &lock, &phr, CBaseDemuxer::video, "mpegts");
    CStreamParser parser(&pin, "mpegts");

    std::vector<BYTE> first{ annexb_nal(0x67, { 0x42, 0x00, 0x1E }) };
    const auto idr{ annexb_nal(0x65, { 0x80, 0x11, 0x22 }) };
    first.insert(first.end(), idr.begin(), idr.end());
    CHECK_EQ(parser.Parse(MEDIASUBTYPE_AVC1, make_packet(first)), S_OK);

    std::vector<BYTE> second{ annexb_nal(0x41, { 0x80, 0x33 }) };
    CHECK_EQ(parser.Parse(MEDIASUBTYPE_AVC1, make_packet(second)), S_OK);
    CHECK_EQ(parser.Parse(MEDIASUBTYPE_AVC1, nullptr), S_OK);

    int samples{ 0 };
    int bytes{ 0 };
    pin.GetQueueSize(samples, bytes);
    CHECK(samples >= 1);
    Packet *firstAu{ LavUnitPinAccess::Pop(pin) };
    CHECK(firstAu != nullptr);
    if (firstAu)
    {
        CHECK_EQ(firstAu->rtStart, 0);
        CHECK(firstAu->bSyncPoint);
        CHECK(firstAu->GetDataSize() > 0);
        delete firstAu;
    }
    while (Packet *got{ LavUnitPinAccess::Pop(pin) })
    {
        CHECK(got->GetDataSize() > 0);
        delete got;
    }

    CMediaType amt;
    amt.majortype = MEDIATYPE_Audio;
    amt.subtype = MEDIASUBTYPE_AAC;
    types[0U] = amt;
    CLAVOutputPin apin(types, L"Audio", filter, &lock, &phr, CBaseDemuxer::audio, "mpegts");
    CStreamParser aparaser(&apin, "mpegts");
    std::vector<BYTE> adts{ 0xFF, 0xF1, 0x50, 0x80, 0x02, 0x1F, 0xFC, 0x11, 0x22, 0x33 };
    CHECK_EQ(aparaser.Parse(MEDIASUBTYPE_AAC, make_packet(adts)), S_OK);
    Packet *audio{ LavUnitPinAccess::Pop(apin) };
    CHECK(audio != nullptr);
    if (audio)
    {
        CHECK_EQ(audio->GetDataSize(), 3);
        CHECK_EQ(audio->GetData()[0U], 0x11);
        delete audio;
    }

    CMediaType smt;
    smt.majortype = MEDIATYPE_Video;
    smt.subtype = MEDIASUBTYPE_HDMVSUB;
    types[0U] = smt;
    CLAVOutputPin spin(types, L"Sub", filter, &lock, &phr, CBaseDemuxer::subpic, "mpegts");
    CStreamParser sparser(&spin, "mpegts");
    std::vector<BYTE> pgs{ 0x16, 0x00, 0x13, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
                           0x00, 0x00, 0x00, 0x00, 0x00, 0x00 };
    CHECK_EQ(sparser.Parse(MEDIASUBTYPE_HDMVSUB, make_packet(pgs)), S_OK);
    Packet *sub{ LavUnitPinAccess::Pop(spin) };
    CHECK(sub != nullptr);
    delete sub;

    CStreamParser shortAac(&apin, "mpegts");
    std::vector<BYTE> tiny{ 0x11, 0x22 };
    CHECK_EQ(shortAac.Parse(MEDIASUBTYPE_AAC, make_packet(tiny)), S_OK);
    Packet *passthru{ LavUnitPinAccess::Pop(apin) };
    delete passthru;
    }
    delete filter;
}

LAV_TEST(streamparser, leftover_formats)
{
    CCritSec lock;
    CBaseFilter *filter{ lav_unit_create_test_filter(&lock) };
    {
        std::deque<CMediaType> types;
        CMediaType mt;
        mt.majortype = MEDIATYPE_Subtitle;
        mt.subtype = MEDIASUBTYPE_UTF8;
        types.push_back(mt);
        HRESULT phr{ S_OK };
        CLAVOutputPin pin(types, L"Sub", filter, &lock, &phr, CBaseDemuxer::subpic, "matroska");
        CStreamParser parser(&pin, "matroska");

        const char srt[]{ "1\n00:00:01,000 --> 00:00:02,000\nHello\n\n" };
        Packet *srtPacket{ make_packet(std::vector<BYTE>(srt, srt + sizeof(srt) - 1U)) };
        srtPacket->dwFlags = LAV_PACKET_SRT;
        CHECK_EQ(parser.Parse(MEDIASUBTYPE_UTF8, srtPacket), S_OK);
        Packet *srtOut{ LavUnitPinAccess::Pop(pin) };
        CHECK(srtOut != nullptr);
        if (srtOut)
        {
            CHECK(srtOut->GetDataSize() >= 5);
            CHECK_EQ(srtOut->GetData()[0U], 'H');
            delete srtOut;
        }

        CMediaType mmt;
        mmt.majortype = MEDIATYPE_Subtitle;
        mmt.subtype = MEDIASUBTYPE_UTF8;
        types[0U] = mmt;
        CLAVOutputPin mpin(types, L"Mov", filter, &lock, &phr, CBaseDemuxer::subpic, "mp4");
        CStreamParser mparser(&mpin, "mp4");
        std::vector<BYTE> mov{ 0x00, 0x05, 'H', 'e', 'l', 'l', 'o' };
        Packet *movPacket{ make_packet(mov) };
        movPacket->dwFlags = LAV_PACKET_MOV_TEXT;
        CHECK_EQ(mparser.Parse(MEDIASUBTYPE_UTF8, movPacket), S_OK);
        Packet *movOut{ LavUnitPinAccess::Pop(mpin) };
        CHECK(movOut != nullptr);
        if (movOut)
        {
            CHECK_EQ(movOut->GetDataSize(), 5);
            CHECK_EQ(movOut->GetData()[0U], 'H');
            delete movOut;
        }

        CMediaType pmt;
        pmt.majortype = MEDIATYPE_Audio;
        pmt.subtype = MEDIASUBTYPE_PCM;
        pmt.formattype = FORMAT_WaveFormatEx;
        WAVEFORMATEX wfex{};
        wfex.wFormatTag = WAVE_FORMAT_PCM;
        wfex.nChannels = 2;
        wfex.nSamplesPerSec = 48000;
        wfex.wBitsPerSample = 16;
        wfex.nBlockAlign = 4;
        wfex.nAvgBytesPerSec = 192000;
        pmt.SetFormat(reinterpret_cast<BYTE *>(&wfex), sizeof(wfex));
        types[0U] = pmt;
        CLAVOutputPin ppin(types, L"PCM", filter, &lock, &phr, CBaseDemuxer::audio, "avi");
        ppin.GetActiveMediaType() = pmt;
        CStreamParser pparser(&ppin, "avi");
        const std::int16_t planar[]{ 1, 2, 3, 4 };
        Packet *pcmPacket{ make_packet(std::vector<BYTE>(reinterpret_cast<const BYTE *>(planar),
                                                         reinterpret_cast<const BYTE *>(planar) + sizeof(planar))) };
        pcmPacket->dwFlags = LAV_PACKET_PLANAR_PCM;
        CHECK_EQ(pparser.Parse(MEDIASUBTYPE_PCM, pcmPacket), S_OK);
        Packet *pcmOut{ LavUnitPinAccess::Pop(ppin) };
        CHECK(pcmOut != nullptr);
        if (pcmOut)
        {
            const std::int16_t *interleaved{ reinterpret_cast<const std::int16_t *>(pcmOut->GetData()) };
            CHECK_EQ(interleaved[0U], 1);
            CHECK_EQ(interleaved[1U], 3);
            CHECK_EQ(interleaved[2U], 2);
            CHECK_EQ(interleaved[3U], 4);
            delete pcmOut;
        }

        CMediaType smt;
        smt.majortype = MEDIATYPE_Video;
        smt.subtype = MEDIASUBTYPE_HDMVSUB;
        types[0U] = smt;
        CLAVOutputPin spin(types, L"PGS", filter, &lock, &phr, CBaseDemuxer::subpic, "mpegts");
        CStreamParser sparser(&spin, "mpegts");
        std::vector<BYTE> forced{ 0x16, 0x00, 0x13, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01,
                                  0x00, 0x00, 0x00, 0x40, 0x00, 0x00, 0x00, 0x00 };
        CHECK_EQ(sparser.Parse(MEDIASUBTYPE_HDMVSUB, make_packet(forced)), S_OK);
        Packet *forcedOut{ LavUnitPinAccess::Pop(spin) };
        CHECK(forcedOut != nullptr);
        delete forcedOut;

        std::vector<BYTE> dropped{ 0x16, 0x00, 0x13, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01,
                                   0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 };
        CHECK_EQ(sparser.Parse(MEDIASUBTYPE_HDMVSUB, make_packet(dropped)), S_OK);
        CHECK(LavUnitPinAccess::Pop(spin) == nullptr);

        std::vector<BYTE> twoSeg{ 0x16, 0x00, 0x13, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
                                  0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x80, 0x00, 0x00 };
        CHECK_EQ(sparser.Parse(MEDIASUBTYPE_HDMVSUB, make_packet(twoSeg)), S_OK);
        Packet *assembled{ LavUnitPinAccess::Pop(spin) };
        CHECK(assembled != nullptr);
        if (assembled)
        {
            CHECK_EQ(assembled->GetDataSize(), 25);
            delete assembled;
        }

        CMediaType amt;
        amt.majortype = MEDIATYPE_Audio;
        amt.subtype = MEDIASUBTYPE_AAC;
        types[0U] = amt;
        CLAVOutputPin apin(types, L"AAC", filter, &lock, &phr, CBaseDemuxer::audio, "mpegts");
        CStreamParser aparaser(&apin, "mpegts");
        std::vector<BYTE> adtsCrc{ 0xFF, 0xF0, 0x50, 0x80, 0x02, 0x3F, 0xFC, 0x12, 0x34, 0x11, 0x22, 0x33 };
        CHECK_EQ(aparaser.Parse(MEDIASUBTYPE_AAC, make_packet(adtsCrc)), S_OK);
        Packet *aac{ LavUnitPinAccess::Pop(apin) };
        CHECK(aac != nullptr);
        if (aac)
        {
            CHECK_EQ(aac->GetDataSize(), 3);
            CHECK_EQ(aac->GetData()[0U], 0x11);
            delete aac;
        }

        CMediaType lmt;
        lmt.majortype = MEDIATYPE_Audio;
        lmt.subtype = MEDIASUBTYPE_HDMV_LPCM_AUDIO;
        types[0U] = lmt;
        CLAVOutputPin lpin(types, L"LPCM", filter, &lock, &phr, CBaseDemuxer::audio, "mpegts");
        CStreamParser lparser(&lpin, "mpegts");
        std::vector<BYTE> lpcm{ 0x11, 0x22, 0x33, 0x44, 0x55, 0x66 };
        CHECK_EQ(lparser.Parse(MEDIASUBTYPE_HDMV_LPCM_AUDIO, make_packet(lpcm)), S_OK);
        Packet *lout{ LavUnitPinAccess::Pop(lpin) };
        CHECK(lout != nullptr);
        if (lout)
        {
            CHECK_EQ(lout->GetDataSize(), 2);
            CHECK_EQ(lout->GetData()[0U], 0x55);
            delete lout;
        }

        CMediaType dmt;
        dmt.majortype = MEDIATYPE_Audio;
        dmt.subtype = MEDIASUBTYPE_DVD_LPCM_AUDIO;
        types[0U] = dmt;
        CLAVOutputPin dpin(types, L"DLPCM", filter, &lock, &phr, CBaseDemuxer::audio, "mpeg");
        CStreamParser dparser(&dpin, "mpeg");
        std::vector<BYTE> dvd{ 0x11, 0x22, 0x33, 0x44, 0x55 };
        CHECK_EQ(dparser.Parse(MEDIASUBTYPE_DVD_LPCM_AUDIO, make_packet(dvd)), S_OK);
        Packet *dout{ LavUnitPinAccess::Pop(dpin) };
        CHECK(dout != nullptr);
        if (dout)
        {
            CHECK_EQ(dout->GetDataSize(), 2);
            CHECK_EQ(dout->GetData()[0U], 0x44);
            delete dout;
        }
    }
    delete filter;
}

LAV_TEST(allocator, packet_samples)
{
    HRESULT phr{ S_OK };
    CPacketAllocator *alloc{ new CPacketAllocator(TEXT("lav_unit packets"), nullptr, &phr) };
    CHECK(alloc != nullptr);
    CHECK_EQ(phr, S_OK);
    alloc->AddRef();
    CHECK_EQ(alloc->IsDynamicAllocator(), TRUE);

    ALLOCATOR_PROPERTIES request{};
    request.cBuffers = 1;
    request.cbBuffer = 16;
    request.cbAlign = 1;
    ALLOCATOR_PROPERTIES actual{};
    CHECK_EQ(alloc->SetProperties(&request, &actual), S_OK);
    CHECK_EQ(alloc->Commit(), S_OK);

    IMediaSample *first{ nullptr };
    CHECK_EQ(alloc->GetBuffer(&first, nullptr, nullptr, 0), S_OK);
    CHECK(first != nullptr);
    IMediaSample *second{ nullptr };
    CHECK_EQ(alloc->GetBuffer(&second, nullptr, nullptr, AM_GBF_NOWAIT), S_OK);
    CHECK(second != nullptr);

    ILAVMediaSample *lavSample{ nullptr };
    CHECK_EQ(first->QueryInterface(__uuidof(ILAVMediaSample), reinterpret_cast<void **>(&lavSample)), S_OK);
    Packet *packet{ new Packet() };
    const BYTE data[]{ 9, 8, 7, 6 };
    packet->SetData(data, 4);
    CHECK_EQ(lavSample->SetPacket(packet), S_OK);
    BYTE *ptr{ nullptr };
    CHECK_EQ(first->GetPointer(&ptr), S_OK);
    CHECK_EQ(first->GetActualDataLength(), 4);
    CHECK_EQ(ptr[0U], 9);
    if (lavSample)
    {
        lavSample->Release();
    }

    first->Release();
    second->Release();
    CHECK_EQ(alloc->Decommit(), S_OK);
    alloc->Release();
}

LAV_TEST(streamparser, h264_no_aud_and_flush)
{
    CCritSec lock;
    CBaseFilter *filter{ lav_unit_create_test_filter(&lock) };
    {
        std::deque<CMediaType> types;
        CMediaType mt;
        mt.majortype = MEDIATYPE_Video;
        mt.subtype = MEDIASUBTYPE_AVC1;
        types.push_back(mt);
        HRESULT phr{ S_OK };
        CLAVOutputPin pin(types, L"Video", filter, &lock, &phr, CBaseDemuxer::video, "mpegts");
        CStreamParser parser(&pin, "mpegts");

        std::vector<BYTE> first{ annexb_nal(0x67, { 0x42, 0x00, 0x1E }) };
        const auto idr{ annexb_nal(0x65, { 0x80, 0x11, 0x22 }) };
        first.insert(first.end(), idr.begin(), idr.end());
        Packet *firstPacket{ make_packet(first) };
        firstPacket->rtStart = Packet::INVALID_TIME;
        firstPacket->rtStop = Packet::INVALID_TIME;
        CHECK_EQ(parser.Parse(MEDIASUBTYPE_AVC1, firstPacket), S_OK);

        int samples{ 0 };
        int bytes{ 0 };
        pin.GetQueueSize(samples, bytes);
        CHECK_EQ(samples, 0);

        std::vector<BYTE> second{ annexb_nal(0x65, { 0x80, 0x33, 0x44 }) };
        Packet *secondPacket{ make_packet(second) };
        secondPacket->rtStart = Packet::INVALID_TIME;
        secondPacket->rtStop = Packet::INVALID_TIME;
        CHECK_EQ(parser.Parse(MEDIASUBTYPE_AVC1, secondPacket), S_OK);
        CHECK_EQ(parser.Parse(MEDIASUBTYPE_AVC1, nullptr), S_OK);
        pin.GetQueueSize(samples, bytes);
        CHECK(samples >= 1);

        while (Packet *got{ LavUnitPinAccess::Pop(pin) })
        {
            delete got;
        }

        CHECK_EQ(parser.Parse(MEDIASUBTYPE_AAC, make_packet({ 0x11, 0x22, 0x33 })), S_OK);
        pin.GetQueueSize(samples, bytes);
        CHECK(samples >= 1);
        while (Packet *got{ LavUnitPinAccess::Pop(pin) })
        {
            delete got;
        }

        CHECK_EQ(parser.Flush(), S_OK);
        pin.GetQueueSize(samples, bytes);
        CHECK_EQ(samples, 0);
    }

    {
        std::deque<CMediaType> types;
        CMediaType mt;
        mt.majortype = MEDIATYPE_Video;
        mt.subtype = MEDIASUBTYPE_AVC1;
        types.push_back(mt);
        HRESULT phr{ S_OK };
        CLAVOutputPin pin(types, L"Parsed", filter, &lock, &phr, CBaseDemuxer::video, "mpegts");
        CStreamParser parser(&pin, "mpegts");
        std::vector<BYTE> parsed{ 0x00, 0x00, 0x00, 0x03, 0x65, 0x80, 0x11 };
        Packet *parsedPacket{ make_packet(parsed) };
        parsedPacket->dwFlags = LAV_PACKET_PARSED;
        CHECK_EQ(parser.Parse(MEDIASUBTYPE_AVC1, parsedPacket), S_OK);
        Packet *parsedOut{ LavUnitPinAccess::Pop(pin) };
        CHECK(parsedOut != nullptr);
        if (parsedOut)
        {
            CHECK_EQ(parsedOut->GetDataSize(), 7);
            CHECK_EQ(parsedOut->GetData()[4U], 0x65);
            delete parsedOut;
        }

        CLAVOutputPin annexPin(types, L"Annex", filter, &lock, &phr, CBaseDemuxer::video, "mp4");
        CStreamParser annexParser(&annexPin, "mp4");
        std::vector<BYTE> annex{ annexb_nal(0x67, { 0x42, 0x00, 0x1E }) };
        const auto idr{ annexb_nal(0x65, { 0x80, 0x11, 0x22 }) };
        annex.insert(annex.end(), idr.begin(), idr.end());
        Packet *annexPacket{ make_packet(annex) };
        annexPacket->dwFlags = LAV_PACKET_H264_ANNEXB;
        CHECK_EQ(annexParser.Parse(MEDIASUBTYPE_AVC1, annexPacket), S_OK);
        CHECK_EQ(annexParser.Parse(MEDIASUBTYPE_AVC1, nullptr), S_OK);
        Packet *annexOut{ LavUnitPinAccess::Pop(annexPin) };
        CHECK(annexOut != nullptr);
        if (annexOut)
        {
            CHECK(annexOut->GetDataSize() > 8);
            CHECK_EQ(annexOut->GetData()[0U], 0);
            delete annexOut;
        }
        while (Packet *got{ LavUnitPinAccess::Pop(annexPin) })
        {
            delete got;
        }

        CLAVOutputPin audPin(types, L"AUD", filter, &lock, &phr, CBaseDemuxer::video, "mpegts");
        CStreamParser audParser(&audPin, "mpegts");
        std::vector<BYTE> first{ annexb_nal(0x09, { 0xF0 }) };
        const auto sps{ annexb_nal(0x67, { 0x42, 0x00, 0x1E }) };
        const auto audIdr{ annexb_nal(0x65, { 0x80, 0x11, 0x22 }) };
        first.insert(first.end(), sps.begin(), sps.end());
        first.insert(first.end(), audIdr.begin(), audIdr.end());
        CHECK_EQ(audParser.Parse(MEDIASUBTYPE_AVC1, make_packet(first)), S_OK);
        std::vector<BYTE> second{ annexb_nal(0x09, { 0xF0 }) };
        const auto pSlice{ annexb_nal(0x41, { 0x80, 0x33 }) };
        second.insert(second.end(), pSlice.begin(), pSlice.end());
        CHECK_EQ(audParser.Parse(MEDIASUBTYPE_AVC1, make_packet(second)), S_OK);
        int samples{ 0 };
        int bytes{ 0 };
        audPin.GetQueueSize(samples, bytes);
        CHECK(samples >= 1);
        while (Packet *got{ LavUnitPinAccess::Pop(audPin) })
        {
            delete got;
        }
        CHECK_EQ(audParser.Parse(MEDIASUBTYPE_AVC1, nullptr), S_OK);
        while (Packet *got{ LavUnitPinAccess::Pop(audPin) })
        {
            delete got;
        }

        CMediaType lmt;
        lmt.majortype = MEDIATYPE_Audio;
        lmt.subtype = MEDIASUBTYPE_HDMV_LPCM_AUDIO;
        types[0U] = lmt;
        CLAVOutputPin lpin(types, L"ShortLPCM", filter, &lock, &phr, CBaseDemuxer::audio, "mpegts");
        CStreamParser lparser(&lpin, "mpegts");
        CHECK_EQ(lparser.Parse(MEDIASUBTYPE_HDMV_LPCM_AUDIO, make_packet({ 0x11, 0x22 })), S_FALSE);

        CMediaType umt;
        umt.majortype = MEDIATYPE_Subtitle;
        umt.subtype = MEDIASUBTYPE_UTF8;
        types[0U] = umt;
        CLAVOutputPin mpin(types, L"BadMov", filter, &lock, &phr, CBaseDemuxer::subpic, "mp4");
        CStreamParser mparser(&mpin, "mp4");
        Packet *badMov{ make_packet({ 0x00, 0x10, 'H', 'i' }) };
        badMov->dwFlags = LAV_PACKET_MOV_TEXT;
        CHECK_EQ(mparser.Parse(MEDIASUBTYPE_UTF8, badMov), S_OK);
        CHECK(LavUnitPinAccess::Pop(mpin) == nullptr);
    }
    delete filter;
}

LAV_TEST(streamparser, remaining_formats)
{
    CCritSec lock;
    CBaseFilter *filter{ lav_unit_create_test_filter(&lock) };
    {
        std::deque<CMediaType> types;
        CMediaType mt;
        mt.majortype = MEDIATYPE_Audio;
        mt.subtype = MEDIASUBTYPE_AAC;
        types.push_back(mt);
        HRESULT phr{ S_OK };

        CLAVOutputPin mkvPin(types, L"AacMkv", filter, &lock, &phr, CBaseDemuxer::audio, "matroska");
        CStreamParser mkvParser(&mkvPin, "matroska");
        std::vector<BYTE> adts{ 0xFF, 0xF1, 0x50, 0x80, 0x02, 0x1F, 0xFC, 0x11, 0x22, 0x33 };
        CHECK_EQ(mkvParser.Parse(MEDIASUBTYPE_AAC, make_packet(adts)), S_OK);
        Packet *mkvOut{ LavUnitPinAccess::Pop(mkvPin) };
        CHECK(mkvOut != nullptr);
        if (mkvOut)
        {
            CHECK_EQ(mkvOut->GetDataSize(), static_cast<int>(adts.size()));
            delete mkvOut;
        }

        CLAVOutputPin mp4Pin(types, L"AacMp4", filter, &lock, &phr, CBaseDemuxer::audio, "mp4");
        CStreamParser mp4Parser(&mp4Pin, "mp4");
        CHECK_EQ(mp4Parser.Parse(MEDIASUBTYPE_AAC, make_packet(adts)), S_OK);
        Packet *mp4Out{ LavUnitPinAccess::Pop(mp4Pin) };
        CHECK(mp4Out != nullptr);
        delete mp4Out;

        CLAVOutputPin tsPin(types, L"AacTs", filter, &lock, &phr, CBaseDemuxer::audio, "mpegts");
        CStreamParser tsParser(&tsPin, "mpegts");
        std::vector<BYTE> truncated{ 0xFF, 0xF0, 0x50, 0x80, 0x02, 0x1F, 0xFC, 0x11 };
        CHECK_EQ(tsParser.Parse(MEDIASUBTYPE_AAC, make_packet(truncated)), S_OK);
        CHECK(LavUnitPinAccess::Pop(tsPin) == nullptr);

        CMediaType pgs;
        pgs.majortype = MEDIATYPE_Video;
        pgs.subtype = MEDIASUBTYPE_HDMVSUB;
        types[0U] = pgs;
        CLAVOutputPin pgsPin(types, L"PgsShort", filter, &lock, &phr, CBaseDemuxer::subpic, "mpegts");
        CStreamParser pgsParser(&pgsPin, "mpegts");
        CHECK_EQ(pgsParser.Parse(MEDIASUBTYPE_HDMVSUB, make_packet({ 0x16, 0x00 })), S_OK);
        Packet *shortPgs{ LavUnitPinAccess::Pop(pgsPin) };
        CHECK(shortPgs != nullptr);
        if (shortPgs)
        {
            CHECK_EQ(shortPgs->GetDataSize(), 2);
            delete shortPgs;
        }
        std::vector<BYTE> truncatedPgs{ 0x16, 0x00, 0x20, 0x00 };
        CHECK_EQ(pgsParser.Parse(MEDIASUBTYPE_HDMVSUB, make_packet(truncatedPgs)), S_OK);

        CMediaType dvd;
        dvd.majortype = MEDIATYPE_Audio;
        dvd.subtype = MEDIASUBTYPE_DVD_LPCM_AUDIO;
        types[0U] = dvd;
        CLAVOutputPin dvdPin(types, L"DvdShort", filter, &lock, &phr, CBaseDemuxer::audio, "mpeg");
        CStreamParser dvdParser(&dvdPin, "mpeg");
        CHECK_EQ(dvdParser.Parse(MEDIASUBTYPE_DVD_LPCM_AUDIO, make_packet({ 0x11, 0x22 })), S_FALSE);

        CMediaType pcm;
        pcm.majortype = MEDIATYPE_Audio;
        pcm.subtype = MEDIASUBTYPE_PCM;
        pcm.formattype = FORMAT_WaveFormatEx;
        WAVEFORMATEX wfex{};
        wfex.wFormatTag = WAVE_FORMAT_PCM;
        wfex.nChannels = 1;
        wfex.nSamplesPerSec = 48000;
        wfex.wBitsPerSample = 16;
        wfex.nBlockAlign = 2;
        wfex.nAvgBytesPerSec = 96000;
        pcm.SetFormat(reinterpret_cast<BYTE *>(&wfex), sizeof(wfex));
        types[0U] = pcm;
        CLAVOutputPin monoPin(types, L"PlanarMono", filter, &lock, &phr, CBaseDemuxer::audio, "avi");
        monoPin.GetActiveMediaType() = pcm;
        CStreamParser monoParser(&monoPin, "avi");
        const std::int16_t mono[]{ 7, 8 };
        Packet *monoPacket{ make_packet(std::vector<BYTE>(reinterpret_cast<const BYTE *>(mono),
                                                          reinterpret_cast<const BYTE *>(mono) + sizeof(mono))) };
        monoPacket->dwFlags = LAV_PACKET_PLANAR_PCM;
        CHECK_EQ(monoParser.Parse(MEDIASUBTYPE_PCM, monoPacket), S_OK);
        Packet *monoOut{ LavUnitPinAccess::Pop(monoPin) };
        CHECK(monoOut != nullptr);
        if (monoOut)
        {
            CHECK_EQ(monoOut->GetDataSize(), static_cast<int>(sizeof(mono)));
            delete monoOut;
        }

        CMediaType utf;
        utf.majortype = MEDIATYPE_Subtitle;
        utf.subtype = MEDIASUBTYPE_UTF8;
        types[0U] = utf;
        CLAVOutputPin srtPin(types, L"SrtMulti", filter, &lock, &phr, CBaseDemuxer::subpic, "srt");
        CStreamParser srtParser(&srtPin, "srt");
        const char multi[]{ "00:00:01,000 --> 00:00:02,000\nOne\n\n00:00:03,000 --> 00:00:04,000\nTwo\n\n" };
        Packet *srtPacket{ make_packet(std::vector<BYTE>(multi, multi + (sizeof(multi) - 1U))) };
        srtPacket->dwFlags = LAV_PACKET_SRT;
        CHECK_EQ(srtParser.Parse(MEDIASUBTYPE_UTF8, srtPacket), S_OK);
        int cues{ 0 };
        while (Packet *got{ LavUnitPinAccess::Pop(srtPin) })
        {
            ++cues;
            delete got;
        }
        CHECK_EQ(cues, 2);
        Packet *emptySrt{ make_packet({}) };
        emptySrt->dwFlags = LAV_PACKET_SRT;
        CHECK_EQ(srtParser.Parse(MEDIASUBTYPE_UTF8, emptySrt), S_OK);
        CHECK(LavUnitPinAccess::Pop(srtPin) == nullptr);

        CMediaType avc;
        avc.majortype = MEDIATYPE_Video;
        avc.subtype = MEDIASUBTYPE_AVC1;
        types[0U] = avc;
        CLAVOutputPin slicePin(types, L"MultiSlice", filter, &lock, &phr, CBaseDemuxer::video, "mpegts");
        CStreamParser sliceParser(&slicePin, "mpegts");
        std::vector<BYTE> slices{ annexb_nal(0x09, { 0xF0 }) };
        const auto idr{ annexb_nal(0x65, { 0x80, 0x11 }) };
        const auto next{ annexb_nal(0x65, { 0x80, 0x22 }) };
        slices.insert(slices.end(), idr.begin(), idr.end());
        slices.insert(slices.end(), next.begin(), next.end());
        CHECK_EQ(sliceParser.Parse(MEDIASUBTYPE_AVC1, make_packet(slices)), S_OK);
        CHECK_EQ(sliceParser.Parse(MEDIASUBTYPE_AVC1, nullptr), S_OK);
        CHECK_EQ(sliceParser.Flush(), S_OK);

        CMediaType aac;
        aac.majortype = MEDIATYPE_Audio;
        aac.subtype = MEDIASUBTYPE_AAC;
        types[0U] = aac;
        CLAVOutputPin changePin(types, L"SubtypeChange", filter, &lock, &phr, CBaseDemuxer::audio, "mpegts");
        CStreamParser changeParser(&changePin, "mpegts");
        CHECK_EQ(changeParser.Parse(MEDIASUBTYPE_PCM, make_packet({ 1, 2, 3, 4 })), S_OK);
        Packet *changed{ LavUnitPinAccess::Pop(changePin) };
        delete changed;
    }
    delete filter;
}

LAV_TEST(packet, append_and_allocator_sidedata)
{
    Packet first;
    const BYTE a[]{ 1, 2 };
    const BYTE b[]{ 3, 4, 5 };
    CHECK_EQ(first.SetData(a, 2), 0);
    Packet second;
    CHECK_EQ(second.SetData(b, 3), 0);
    CHECK_EQ(first.Append(&second), 0);
    CHECK_EQ(first.GetDataSize(), 5);
    CHECK_EQ(first.GetData()[4U], 5);

    HRESULT phr{ S_OK };
    CPacketAllocator *alloc{ new CPacketAllocator(TEXT("lav_unit packets leftover"), nullptr, &phr) };
    CHECK(alloc != nullptr);
    alloc->AddRef();
    ALLOCATOR_PROPERTIES request{};
    request.cBuffers = 1;
    request.cbBuffer = 16;
    request.cbAlign = 1;
    ALLOCATOR_PROPERTIES actual{};
    CHECK_EQ(alloc->SetProperties(&request, &actual), S_OK);
    CHECK_EQ(alloc->Commit(), S_OK);
    IMediaSample *sample{ nullptr };
    CHECK_EQ(alloc->GetBuffer(&sample, nullptr, nullptr, 0), S_OK);
    ILAVMediaSample *lavSample{ nullptr };
    CHECK_EQ(sample->QueryInterface(__uuidof(ILAVMediaSample), reinterpret_cast<void **>(&lavSample)), S_OK);
    AVPacket *avpkt{ av_packet_alloc() };
    av_new_packet(avpkt, 4);
    std::uint8_t *sd{ av_packet_new_side_data(avpkt, AV_PKT_DATA_PALETTE, 4) };
    CHECK(sd != nullptr);
    Packet *packet{ new Packet() };
    CHECK_EQ(packet->SetPacket(avpkt), 0);
    CHECK_EQ(lavSample->SetPacket(packet), S_OK);
    IMediaSideData *side{ nullptr };
    CHECK_EQ(sample->QueryInterface(__uuidof(IMediaSideData), reinterpret_cast<void **>(&side)), S_OK);
    const BYTE *got{ nullptr };
    std::size_t gotSize{ 0U };
    CHECK_EQ(side->GetSideData(IID_MediaSideDataFFMpeg, &got, &gotSize), S_OK);
    CHECK(got != nullptr);
    CHECK(gotSize >= sizeof(MediaSideDataFFMpeg));
    side->Release();
    lavSample->Release();
    sample->Release();
    av_packet_free(&avpkt);
    CHECK_EQ(alloc->Decommit(), S_OK);
    alloc->Release();
}

LAV_TEST(streamparser, split_nal_and_short_aac)
{
    CCritSec lock;
    CBaseFilter *filter{ lav_unit_create_test_filter(&lock) };
    {
        std::deque<CMediaType> types;
        CMediaType mt;
        mt.majortype = MEDIATYPE_Video;
        mt.subtype = MEDIASUBTYPE_AVC1;
        types.push_back(mt);
        HRESULT phr{ S_OK };
        CLAVOutputPin pin(types, L"Split", filter, &lock, &phr, CBaseDemuxer::video, "mpegts");
        CStreamParser parser(&pin, "mpegts");

        std::vector<BYTE> first{ annexb_nal(0x67, { 0x42, 0x00, 0x1E }) };
        first.insert(first.end(), { 0x00, 0x00, 0x00, 0x01, 0x65, 0x80 });
        CHECK_EQ(parser.Parse(MEDIASUBTYPE_AVC1, make_packet(first)), S_OK);
        std::vector<BYTE> rest{ 0x11, 0x22, 0x00, 0x00, 0x00, 0x01, 0x41, 0x80, 0x33 };
        CHECK_EQ(parser.Parse(MEDIASUBTYPE_AVC1, make_packet(rest)), S_OK);
        CHECK_EQ(parser.Parse(MEDIASUBTYPE_AVC1, nullptr), S_OK);

        int samples{ 0 };
        int bytes{ 0 };
        pin.GetQueueSize(samples, bytes);
        CHECK(samples >= 1);
        bool sawIdr{ false };
        while (Packet *got{ LavUnitPinAccess::Pop(pin) })
        {
            const BYTE *data{ got->GetData() };
            int remaining{ got->GetDataSize() };
            while ((data != nullptr) && (remaining >= 5))
            {
                const int nalSize{ (static_cast<int>(data[0U]) << 24) | (static_cast<int>(data[1U]) << 16) |
                                   (static_cast<int>(data[2U]) << 8) | static_cast<int>(data[3U]) };
                if ((nalSize <= 0) || ((nalSize + 4) > remaining))
                {
                    break;
                }
                if ((data[4U] & 0x1FU) == 5U)
                {
                    sawIdr = true;
                }
                data += nalSize + 4;
                remaining -= (nalSize + 4);
            }
            delete got;
        }
        CHECK(sawIdr);

        CStreamParser threeParser(&pin, "mpegts");
        std::vector<BYTE> three{ 0x00, 0x00, 0x01, 0x67, 0x42, 0x00, 0x1E, 0x00, 0x00, 0x01, 0x68, 0xCE, 0x3C, 0x80,
                                 0x00, 0x00, 0x01, 0x65, 0x80, 0x11 };
        CHECK_EQ(threeParser.Parse(MEDIASUBTYPE_AVC1, make_packet(three)), S_OK);
        CHECK_EQ(threeParser.Parse(MEDIASUBTYPE_AVC1, nullptr), S_OK);
        int threeSamples{ 0 };
        pin.GetQueueSize(threeSamples, bytes);
        CHECK(threeSamples >= 1);
        while (Packet *got{ LavUnitPinAccess::Pop(pin) })
        {
            delete got;
        }

        CMediaType amt;
        amt.majortype = MEDIATYPE_Audio;
        amt.subtype = MEDIASUBTYPE_AAC;
        types[0U] = amt;
        CLAVOutputPin apin(types, L"AACRaw", filter, &lock, &phr, CBaseDemuxer::audio, "mpegts");
        CStreamParser aparaser(&apin, "mpegts");
        std::vector<BYTE> rawAac{ 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88 };
        CHECK_EQ(aparaser.Parse(MEDIASUBTYPE_AAC, make_packet(rawAac)), S_OK);
        Packet *aac{ LavUnitPinAccess::Pop(apin) };
        CHECK(aac != nullptr);
        if (aac)
        {
            CHECK_EQ(aac->GetDataSize(), static_cast<int>(rawAac.size()));
            CHECK_EQ(aac->GetData()[0U], 0x11);
            delete aac;
        }
    }

    HRESULT phr{ S_OK };
    CPacketAllocator *alloc{ new CPacketAllocator(TEXT("lav_unit packets remaining"), nullptr, &phr) };
    CHECK(alloc != nullptr);
    alloc->AddRef();
    IMediaSample *uncommitted{ nullptr };
    CHECK_EQ(alloc->GetBuffer(&uncommitted, nullptr, nullptr, 0), VFW_E_NOT_COMMITTED);
    ALLOCATOR_PROPERTIES request{};
    request.cBuffers = 1;
    request.cbBuffer = 16;
    request.cbAlign = 1;
    ALLOCATOR_PROPERTIES actual{};
    CHECK_EQ(alloc->SetProperties(&request, &actual), S_OK);
    CHECK_EQ(alloc->Commit(), S_OK);
    CHECK_EQ(alloc->SetProperties(&request, &actual), VFW_E_ALREADY_COMMITTED);
    CHECK_EQ(alloc->Decommit(), S_OK);
    request.cbAlign = 0;
    CHECK_EQ(alloc->SetProperties(&request, &actual), VFW_E_BADALIGN);
    alloc->Release();
    delete filter;
}

LAV_TEST(streamparser, leftover_avc_adts_and_slices)
{
    CCritSec lock;
    CBaseFilter *filter{ lav_unit_create_test_filter(&lock) };
    std::deque<CMediaType> types;
    CMediaType mt;
    mt.majortype = MEDIATYPE_Video;
    mt.subtype = MEDIASUBTYPE_AVC1;
    types.push_back(mt);
    HRESULT phr{ S_OK };

    {
        CLAVOutputPin pin(types, L"AvcMkv", filter, &lock, &phr, CBaseDemuxer::video, "matroska");
        CStreamParser parser(&pin, "matroska");
        std::vector<BYTE> prefixed{ 0x00, 0x00, 0x00, 0x03, 0x65, 0x80, 0x11 };
        CHECK_EQ(parser.Parse(MEDIASUBTYPE_AVC1, make_packet(prefixed)), S_OK);
        Packet *got{ LavUnitPinAccess::Pop(pin) };
        CHECK(got != nullptr);
        if (got)
        {
            CHECK_EQ(got->GetDataSize(), static_cast<int>(prefixed.size()));
            CHECK_EQ(got->GetData()[4U], 0x65);
            delete got;
        }
    }

    {
        CLAVOutputPin pin(types, L"AvcMp4", filter, &lock, &phr, CBaseDemuxer::video, "mp4");
        CStreamParser parser(&pin, "mp4");
        std::vector<BYTE> prefixed{ 0x00, 0x00, 0x00, 0x03, 0x65, 0x80, 0x11 };
        CHECK_EQ(parser.Parse(MEDIASUBTYPE_AVC1, make_packet(prefixed)), S_OK);
        Packet *got{ LavUnitPinAccess::Pop(pin) };
        CHECK(got != nullptr);
        if (got)
        {
            CHECK_EQ(got->GetDataSize(), static_cast<int>(prefixed.size()));
            delete got;
        }
    }

    {
        CLAVOutputPin pin(types, L"AvcCont", filter, &lock, &phr, CBaseDemuxer::video, "mpegts");
        CStreamParser parser(&pin, "mpegts");
        std::vector<BYTE> first{ annexb_nal(0x65, { 0x80, 0x11, 0x22 }) };
        Packet *startPacket{ make_packet(first) };
        startPacket->rtStart = Packet::INVALID_TIME;
        startPacket->rtStop = Packet::INVALID_TIME;
        CHECK_EQ(parser.Parse(MEDIASUBTYPE_AVC1, startPacket), S_OK);
        Packet *firstPacket{ make_packet(annexb_nal(0x41, { 0x00, 0x33 })) };
        firstPacket->rtStart = Packet::INVALID_TIME;
        CHECK_EQ(parser.Parse(MEDIASUBTYPE_AVC1, firstPacket), S_OK);
        CHECK_EQ(parser.Parse(MEDIASUBTYPE_AVC1, nullptr), S_OK);
        Packet *got{ LavUnitPinAccess::Pop(pin) };
        CHECK(got != nullptr);
        if (got)
        {
            CHECK(got->GetDataSize() > static_cast<int>(first.size()));
            delete got;
        }
        CHECK(LavUnitPinAccess::Pop(pin) == nullptr);
    }

    {
        CLAVOutputPin pin(types, L"AvcNoAud", filter, &lock, &phr, CBaseDemuxer::video, "mpegts");
        CStreamParser parser(&pin, "mpegts");
        std::vector<BYTE> first{ annexb_nal(0x65, { 0x80, 0x11, 0x22 }) };
        Packet *startPacket{ make_packet(first) };
        startPacket->rtStart = Packet::INVALID_TIME;
        startPacket->rtStop = Packet::INVALID_TIME;
        CHECK_EQ(parser.Parse(MEDIASUBTYPE_AVC1, startPacket), S_OK);
        Packet *secondPacket{ make_packet(annexb_nal(0x41, { 0x80, 0x33 })) };
        secondPacket->rtStart = Packet::INVALID_TIME;
        secondPacket->rtStop = Packet::INVALID_TIME;
        CHECK_EQ(parser.Parse(MEDIASUBTYPE_AVC1, secondPacket), S_OK);
        Packet *thirdPacket{ make_packet(annexb_nal(0x41, { 0x80, 0x44 })) };
        thirdPacket->rtStart = Packet::INVALID_TIME;
        thirdPacket->rtStop = Packet::INVALID_TIME;
        CHECK_EQ(parser.Parse(MEDIASUBTYPE_AVC1, thirdPacket), S_OK);
        int samples{ 0 };
        int bytes{ 0 };
        pin.GetQueueSize(samples, bytes);
        CHECK(samples >= 1);
        Packet *got{ LavUnitPinAccess::Pop(pin) };
        CHECK(got != nullptr);
        if (got)
        {
            bool sawIdr{ false };
            bool sawNext{ false };
            const BYTE *data{ got->GetData() };
            int remaining{ got->GetDataSize() };
            while ((data != nullptr) && (remaining >= 5))
            {
                const int nalSize{ (static_cast<int>(data[0U]) << 24) | (static_cast<int>(data[1U]) << 16) |
                                   (static_cast<int>(data[2U]) << 8) | static_cast<int>(data[3U]) };
                if ((nalSize <= 0) || ((nalSize + 4) > remaining))
                {
                    break;
                }
                sawIdr = sawIdr || ((data[4U] & 0x1FU) == 5U);
                sawNext = sawNext || ((data[4U] & 0x1FU) == 1U);
                data += nalSize + 4;
                remaining -= (nalSize + 4);
            }
            CHECK(sawIdr);
            CHECK(!sawNext);
            delete got;
        }
    }

    {
        CMediaType amt;
        amt.majortype = MEDIATYPE_Audio;
        amt.subtype = MEDIASUBTYPE_AAC;
        types[0U] = amt;
        CLAVOutputPin pin(types, L"AacTwo", filter, &lock, &phr, CBaseDemuxer::audio, "mpegts");
        CStreamParser parser(&pin, "mpegts");
        std::vector<BYTE> two{ 0xFF, 0xF1, 0x50, 0x80, 0x02, 0x1F, 0xFC, 0x11, 0x22, 0x33, 0xFF, 0xF1, 0x50,
                               0x80, 0x02, 0x1F, 0xFC, 0x44, 0x55, 0x66 };
        CHECK_EQ(parser.Parse(MEDIASUBTYPE_AAC, make_packet(two)), S_OK);
        int samples{ 0 };
        int bytes{ 0 };
        pin.GetQueueSize(samples, bytes);
        CHECK(samples >= 1);
        while (Packet *got{ LavUnitPinAccess::Pop(pin) })
        {
            delete got;
        }
    }

    {
        CMediaType twos;
        twos.majortype = MEDIATYPE_Audio;
        twos.subtype = MEDIASUBTYPE_PCM_TWOS;
        twos.formattype = FORMAT_WaveFormatEx;
        WAVEFORMATEX wfex{};
        wfex.wFormatTag = WAVE_FORMAT_PCM;
        wfex.nChannels = 2;
        wfex.nSamplesPerSec = 48000;
        wfex.wBitsPerSample = 16;
        wfex.nBlockAlign = 4;
        wfex.nAvgBytesPerSec = 192000;
        twos.SetFormat(reinterpret_cast<BYTE *>(&wfex), sizeof(wfex));
        types[0U] = twos;
        CLAVOutputPin pin(types, L"TwosPlanar", filter, &lock, &phr, CBaseDemuxer::audio, "avi");
        pin.GetActiveMediaType() = twos;
        CStreamParser parser(&pin, "avi");
        const std::int16_t planar[]{ 1, 2, 3, 4 };
        Packet *pcmPacket{ make_packet(std::vector<BYTE>(reinterpret_cast<const BYTE *>(planar),
                                                         reinterpret_cast<const BYTE *>(planar) + sizeof(planar))) };
        pcmPacket->dwFlags = LAV_PACKET_PLANAR_PCM;
        CHECK_EQ(parser.Parse(MEDIASUBTYPE_PCM_TWOS, pcmPacket), S_OK);
        Packet *got{ LavUnitPinAccess::Pop(pin) };
        CHECK(got != nullptr);
        if (got)
        {
            const std::int16_t *interleaved{ reinterpret_cast<const std::int16_t *>(got->GetData()) };
            CHECK_EQ(interleaved[0U], 1);
            CHECK_EQ(interleaved[1U], 3);
            CHECK_EQ(interleaved[2U], 2);
            CHECK_EQ(interleaved[3U], 4);
            delete got;
        }
    }

    {
        CMediaType pmt;
        pmt.majortype = MEDIATYPE_Audio;
        pmt.subtype = MEDIASUBTYPE_PCM;
        pmt.formattype = FORMAT_WaveFormatEx;
        WAVEFORMATEX wfex{};
        wfex.wFormatTag = WAVE_FORMAT_PCM;
        wfex.nChannels = 2;
        wfex.nSamplesPerSec = 48000;
        wfex.wBitsPerSample = 24;
        wfex.nBlockAlign = 6;
        wfex.nAvgBytesPerSec = 288000;
        pmt.SetFormat(reinterpret_cast<BYTE *>(&wfex), sizeof(wfex));
        types[0U] = pmt;
        CLAVOutputPin pin(types, L"Pcm24Planar", filter, &lock, &phr, CBaseDemuxer::audio, "avi");
        pin.GetActiveMediaType() = pmt;
        CStreamParser parser(&pin, "avi");
        const std::vector<BYTE> planar{ 0x11, 0x12, 0x13, 0x21, 0x22, 0x23 };
        Packet *pcmPacket{ make_packet(planar) };
        pcmPacket->dwFlags = LAV_PACKET_PLANAR_PCM;
        CHECK_EQ(parser.Parse(MEDIASUBTYPE_PCM, pcmPacket), S_OK);
        Packet *got{ LavUnitPinAccess::Pop(pin) };
        CHECK(got != nullptr);
        if (got)
        {
            CHECK_EQ(got->GetDataSize(), 6);
            CHECK_EQ(got->GetData()[0U], 0x11);
            CHECK_EQ(got->GetData()[3U], 0x21);
            CHECK_EQ(got->GetData()[5U], 0x23);
            delete got;
        }
    }

    {
        CMediaType amt;
        amt.majortype = MEDIATYPE_Audio;
        amt.subtype = MEDIASUBTYPE_AAC;
        types[0U] = amt;
        CLAVOutputPin apin(types, L"AacExact", filter, &lock, &phr, CBaseDemuxer::audio, "mpegts");
        CStreamParser aparaser(&apin, "mpegts");
        std::vector<BYTE> headerOnly{ 0xFF, 0xF1, 0x50, 0x80, 0x00, 0x1F, 0xFC };
        headerOnly.resize(headerOnly.size() + 16U, 0);
        Packet *headerPacket{ new Packet() };
        headerPacket->SetData(headerOnly.data(), 7);
        headerPacket->rtStart = 0;
        headerPacket->bSyncPoint = TRUE;
        CHECK_EQ(aparaser.Parse(MEDIASUBTYPE_AAC, headerPacket), S_OK);
        Packet *audio{ LavUnitPinAccess::Pop(apin) };
        CHECK(audio != nullptr);
        if (audio)
        {
            CHECK_EQ(audio->GetDataSize(), 0);
            delete audio;
        }
    }

    {
        CMediaType mmt;
        mmt.majortype = MEDIATYPE_Subtitle;
        mmt.subtype = MEDIASUBTYPE_UTF8;
        types[0U] = mmt;
        CLAVOutputPin mpin(types, L"MovShort", filter, &lock, &phr, CBaseDemuxer::subpic, "mp4");
        CStreamParser mparser(&mpin, "mp4");
        std::vector<BYTE> shortMov{ 0x00, 0x05 };
        Packet *movPacket{ make_packet(shortMov) };
        movPacket->dwFlags = LAV_PACKET_MOV_TEXT;
        CHECK_EQ(mparser.Parse(MEDIASUBTYPE_UTF8, movPacket), S_OK);
        CHECK(LavUnitPinAccess::Pop(mpin) == nullptr);
    }

    {
        CMediaType smt;
        smt.majortype = MEDIATYPE_Subtitle;
        smt.subtype = MEDIASUBTYPE_UTF8;
        types[0U] = smt;
        CLAVOutputPin pin(types, L"SrtDot", filter, &lock, &phr, CBaseDemuxer::subpic, "matroska");
        CStreamParser parser(&pin, "matroska");
        const char srt[]{ "1\n00:00:01.000 --> 00:00:02.000\nHello\n\n" };
        Packet *srtPacket{ make_packet(std::vector<BYTE>(srt, srt + sizeof(srt) - 1U)) };
        srtPacket->dwFlags = LAV_PACKET_SRT;
        CHECK_EQ(parser.Parse(MEDIASUBTYPE_UTF8, srtPacket), S_OK);
        Packet *srtOut{ LavUnitPinAccess::Pop(pin) };
        CHECK(srtOut != nullptr);
        if (srtOut)
        {
            CHECK(srtOut->GetDataSize() >= 5);
            CHECK_EQ(srtOut->GetData()[0U], 'H');
            delete srtOut;
        }
    }

    {
        std::deque<CMediaType> types;
        CMediaType pgs;
        pgs.majortype = MEDIATYPE_Video;
        pgs.subtype = MEDIASUBTYPE_HDMVSUB;
        types.push_back(pgs);
        HRESULT phr{ S_OK };
        CLAVOutputPin pin(types, L"PgsFlush", filter, &lock, &phr, CBaseDemuxer::subpic, "mpegts");
        CStreamParser parser(&pin, "mpegts");
        std::vector<BYTE> dropped{ 0x16, 0x00, 0x13, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01,
                                   0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 };
        CHECK_EQ(parser.Parse(MEDIASUBTYPE_HDMVSUB, make_packet(dropped)), S_OK);
        CHECK(LavUnitPinAccess::Pop(pin) == nullptr);
        const std::vector<BYTE> objectOnly{ 0x15, 0x00, 0x04, 0x00, 0x00, 0x00, 0x00 };
        CHECK_EQ(parser.Parse(MEDIASUBTYPE_HDMVSUB, make_packet(objectOnly)), S_OK);
        CHECK(LavUnitPinAccess::Pop(pin) == nullptr);
        CHECK_EQ(parser.Flush(), S_OK);
        CHECK_EQ(parser.Parse(MEDIASUBTYPE_HDMVSUB, make_packet(objectOnly)), S_OK);
        Packet *afterFlush{ LavUnitPinAccess::Pop(pin) };
        CHECK(afterFlush != nullptr);
        delete afterFlush;

        CHECK_EQ(parser.Parse(MEDIASUBTYPE_HDMVSUB, make_packet(dropped)), S_OK);
        CHECK(LavUnitPinAccess::Pop(pin) == nullptr);
        std::vector<BYTE> objectZero{ 0x16, 0x00, 0x13, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
                                      0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 };
        CHECK_EQ(parser.Parse(MEDIASUBTYPE_HDMVSUB, make_packet(objectZero)), S_OK);
        Packet *resumed{ LavUnitPinAccess::Pop(pin) };
        CHECK(resumed != nullptr);
        delete resumed;
    }

    {
        std::deque<CMediaType> types;
        CMediaType mt;
        mt.majortype = MEDIATYPE_Video;
        mt.subtype = MEDIASUBTYPE_AVC1;
        types.push_back(mt);
        HRESULT phr{ S_OK };
        CLAVOutputPin pin(types, L"AvcTime", filter, &lock, &phr, CBaseDemuxer::video, "mpegts");
        CStreamParser parser(&pin, "mpegts");
        std::vector<BYTE> first{ annexb_nal(0x65, { 0x80, 0x11, 0x22 }) };
        Packet *startPacket{ make_packet(first) };
        startPacket->rtStart = Packet::INVALID_TIME;
        startPacket->rtStop = Packet::INVALID_TIME;
        CHECK_EQ(parser.Parse(MEDIASUBTYPE_AVC1, startPacket), S_OK);
        Packet *secondPacket{ make_packet(annexb_nal(0x41, { 0x00, 0x33 })) };
        secondPacket->rtStart = 800000;
        secondPacket->rtStop = 1200000;
        CHECK_EQ(parser.Parse(MEDIASUBTYPE_AVC1, secondPacket), S_OK);
        CHECK_EQ(parser.Parse(MEDIASUBTYPE_AVC1, nullptr), S_OK);
        Packet *got{ LavUnitPinAccess::Pop(pin) };
        CHECK(got != nullptr);
        if (got)
        {
            CHECK((got->rtStart == 800000) || (got->rtStart == Packet::INVALID_TIME) || (got->rtStart == 0));
            delete got;
        }
        while (Packet *rest{ LavUnitPinAccess::Pop(pin) })
        {
            delete rest;
        }
    }

    {
        std::deque<CMediaType> types;
        CMediaType mt;
        mt.majortype = MEDIATYPE_Subtitle;
        mt.subtype = MEDIASUBTYPE_UTF8;
        types.push_back(mt);
        HRESULT phr{ S_OK };
        CLAVOutputPin pin(types, L"MovDrop", filter, &lock, &phr, CBaseDemuxer::subpic, "mp4");
        CStreamParser parser(&pin, "mp4");
        std::vector<BYTE> oversized{ 0x00, 0x09, 'H', 'e', 'l', 'l', 'o' };
        Packet *packet{ make_packet(oversized) };
        packet->dwFlags = LAV_PACKET_MOV_TEXT;
        CHECK_EQ(parser.Parse(MEDIASUBTYPE_UTF8, packet), S_OK);
        CHECK(LavUnitPinAccess::Pop(pin) == nullptr);
    }

    {
        std::deque<CMediaType> types;
        CMediaType mt;
        mt.majortype = MEDIATYPE_Video;
        mt.subtype = MEDIASUBTYPE_AVC1;
        types.push_back(mt);
        HRESULT phr{ S_OK };
        CLAVOutputPin pin(types, L"SubtypeFlush", filter, &lock, &phr, CBaseDemuxer::video, "mpegts");
        CStreamParser parser(&pin, "mpegts");
        std::vector<BYTE> first{ annexb_nal(0x67, { 0x42, 0x00, 0x1E }) };
        const auto idr{ annexb_nal(0x65, { 0x80, 0x11, 0x22 }) };
        first.insert(first.end(), idr.begin(), idr.end());
        Packet *firstPacket{ make_packet(first) };
        firstPacket->rtStart = Packet::INVALID_TIME;
        firstPacket->rtStop = Packet::INVALID_TIME;
        CHECK_EQ(parser.Parse(MEDIASUBTYPE_AVC1, firstPacket), S_OK);
        int samples{ 0 };
        int bytes{ 0 };
        pin.GetQueueSize(samples, bytes);
        CHECK_EQ(samples, 0);

        std::vector<BYTE> aac{ 0x11, 0x22, 0x33 };
        CHECK_EQ(parser.Parse(MEDIASUBTYPE_AAC, make_packet(aac)), S_OK);
        Packet *got{ LavUnitPinAccess::Pop(pin) };
        CHECK(got != nullptr);
        if (got)
        {
            CHECK_EQ(got->GetDataSize(), 3);
            CHECK_EQ(got->GetData()[0U], 0x11);
            delete got;
        }
        CHECK(LavUnitPinAccess::Pop(pin) == nullptr);
        CHECK_EQ(parser.Parse(MEDIASUBTYPE_AAC, nullptr), S_OK);
        while (Packet *rest{ LavUnitPinAccess::Pop(pin) })
        {
            CHECK_EQ(rest->GetDataSize(), 0);
            delete rest;
        }
    }

    delete filter;
}
