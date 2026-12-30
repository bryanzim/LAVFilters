#include "harness.h"

#include "FakeStream.h"
#include "prefix.h"

#include "LAVFAudioHelper.h"
#include "LAVFStreamInfo.h"
#include "LAVFVideoHelper.h"
#include "moreuuids.h"

#ifdef _WIN32
#include <ks.h>
#include <ksmedia.h>
#endif

#include <array>
#include <cstring>
#include <string>
#include <vector>

namespace
{
std::vector<BYTE> laced_vorbis()
{
    const std::vector<BYTE> ident(30U, 0x11);
    const std::vector<BYTE> comment(10U, 0x22);
    const std::vector<BYTE> setup(12U, 0x33);
    std::vector<BYTE> extra;
    extra.push_back(2);
    extra.push_back(static_cast<BYTE>(ident.size()));
    extra.push_back(static_cast<BYTE>(comment.size()));
    extra.insert(extra.end(), ident.begin(), ident.end());
    extra.insert(extra.end(), comment.begin(), comment.end());
    extra.insert(extra.end(), setup.begin(), setup.end());
    return extra;
}

std::vector<BYTE> avcc()
{
    return { 1, 0x64, 0x00, 0x28, 0xFF, 0xE1, 0x00, 0x04, 0x67, 0x42, 0x00, 0x1E, 0x01, 0x00, 0x04, 0x68, 0xCE, 0x3C, 0x80 };
}

std::vector<BYTE> annexb_h264()
{
    return { 0, 0, 0, 1, 0x67, 0x42, 0x00, 0x1E, 0, 0, 1, 0x68, 0xCE, 0x3C, 0x80 };
}
}

LAV_TEST(vorbis, xiph_and_create)
{
    BYTE lace[8U]{};
    CHECK_EQ(lav_xiphlacing(lace, 0), 1U);
    CHECK_EQ(lace[0U], 0);
    CHECK_EQ(lav_xiphlacing(lace, 254), 1U);
    CHECK_EQ(lace[0U], 254);
    CHECK_EQ(lav_xiphlacing(lace, 255), 2U);
    CHECK_EQ(lace[0U], 255);
    CHECK_EQ(lace[1U], 0);
    CHECK_EQ(lav_xiphlacing(lace, 510), 3U);

    FakeStream stream;
    stream.set_audio(AV_CODEC_ID_VORBIS, 2, 44100);
    const auto extra{ laced_vorbis() };
    stream.set_extradata(extra.data(), extra.size());
    ULONG size{ 0U };
    VORBISFORMAT2 *vf2{ g_AudioHelper.CreateVorbis2(&stream.stream, &size) };
    CHECK(vf2 != nullptr);
    CHECK_EQ(vf2->Channels, 2U);
    CHECK_EQ(vf2->SamplesPerSec, 44100U);
    CHECK_EQ(vf2->HeaderSize[0U], 30U);
    CHECK_EQ(vf2->HeaderSize[1U], 10U);
    CHECK_EQ(vf2->HeaderSize[2U], 12U);
    const BYTE *payload{ reinterpret_cast<BYTE *>(vf2) + sizeof(VORBISFORMAT2) };
    CHECK_EQ(payload[0U], 0x11);
    CHECK_EQ(payload[30U], 0x22);
    CHECK_EQ(payload[40U], 0x33);

    std::vector<BYTE> rebuilt(128U, 0);
    std::size_t rebuilt_len{ 0U };
    getExtraData(reinterpret_cast<BYTE *>(vf2), &FORMAT_VorbisFormat2, size, rebuilt.data(), &rebuilt_len);
    CHECK(rebuilt_len > extra.size() - 1U);
    CHECK_EQ(rebuilt[0U], 2);
    getExtraData(reinterpret_cast<BYTE *>(vf2), &FORMAT_VorbisFormat2, size, nullptr, &rebuilt_len);
    CHECK(rebuilt_len > 0U);
    CoTaskMemFree(vf2);

    std::vector<BYTE> cont{ 2, 0xFF, 0x01, 10 };
    cont.insert(cont.end(), 256U, 0x11);
    cont.insert(cont.end(), 10U, 0x22);
    cont.insert(cont.end(), 8U, 0x33);
    stream.set_extradata(cont.data(), cont.size());
    VORBISFORMAT2 *vf2b{ g_AudioHelper.CreateVorbis2(&stream.stream, &size) };
    CHECK(vf2b != nullptr);
    CHECK_EQ(vf2b->HeaderSize[0U], 256U);
    CoTaskMemFree(vf2b);

    std::vector<BYTE> bad{ 0, 1, 2, 3 };
    stream.set_extradata(bad.data(), bad.size());
    CHECK(g_AudioHelper.CreateVorbis2(&stream.stream, &size) == nullptr);

    std::vector<BYTE> truncated{ 2, 30, 10 };
    stream.set_extradata(truncated.data(), truncated.size());
    CHECK(g_AudioHelper.CreateVorbis2(&stream.stream, &size) == nullptr);

    stream.set_extradata(nullptr, 0);
    CHECK(g_AudioHelper.CreateVorbis2(&stream.stream, &size) == nullptr);
}

LAV_TEST(videotype, builders)
{
    unsigned tag{ 0U };
    CMediaType h264{ g_VideoHelper.initVideoType(AV_CODEC_ID_H264, tag, "mp4") };
    CHECK(h264.subtype == MEDIASUBTYPE_AVC1);
    CHECK(h264.formattype == FORMAT_MPEG2Video);

    CMediaType hevc{ g_VideoHelper.initVideoType(AV_CODEC_ID_HEVC, tag, "matroska") };
    CHECK(hevc.formattype == FORMAT_MPEG2Video);

    CMediaType vvc{ g_VideoHelper.initVideoType(AV_CODEC_ID_VVC, tag, "mp4") };
    CHECK(vvc.subtype == MEDIASUBTYPE_VVC1);

    CMediaType mp4v{ g_VideoHelper.initVideoType(AV_CODEC_ID_MPEG4, tag, "mp4") };
    CHECK(mp4v.formattype == FORMAT_MPEG2Video);
    CMediaType ts4{ g_VideoHelper.initVideoType(AV_CODEC_ID_MPEG4, tag, "mpegts") };
    CHECK(ts4.formattype == FORMAT_VideoInfo2);
    CHECK(ts4.subtype == MEDIASUBTYPE_MP4V);

    unsigned vc1tag{ 0U };
    CMediaType vc1{ g_VideoHelper.initVideoType(AV_CODEC_ID_VC1, vc1tag, "avi") };
    CHECK_EQ(vc1tag, static_cast<unsigned>(MKTAG('W', 'V', 'C', '1')));

    unsigned dvtag{ 0U };
    CMediaType dv{ g_VideoHelper.initVideoType(AV_CODEC_ID_DVVIDEO, dvtag, "avi") };
    CHECK(dv.subtype == MEDIASUBTYPE_DVCP);

    CMediaType vp8{ g_VideoHelper.initVideoType(AV_CODEC_ID_VP8, tag, "webm") };
    CHECK(vp8.subtype == MEDIASUBTYPE_VP80);
    CMediaType vp9{ g_VideoHelper.initVideoType(AV_CODEC_ID_VP9, tag, "webm") };
    CHECK(vp9.subtype == MEDIASUBTYPE_VP90);
    CMediaType av1{ g_VideoHelper.initVideoType(AV_CODEC_ID_AV1, tag, "mp4") };
    CHECK(av1.subtype == MEDIASUBTYPE_AV01);

    unsigned unknown_tag{ MKTAG('X', 'Y', 'Z', 'W') };
    CMediaType unk{ g_VideoHelper.initVideoType(AV_CODEC_ID_NONE, unknown_tag, "raw") };
    CHECK(unk.formattype == FORMAT_VideoInfo);

    FakeStream stream;
    stream.set_video(AV_CODEC_ID_RAWVIDEO, 1280, 720);
    stream.par->codec_tag = MKTAG('I', '4', '2', '0');
    ULONG size{ 0U };
    VIDEOINFOHEADER *vih{ g_VideoHelper.CreateVIH(&stream.stream, &size, "avi") };
    CHECK(vih != nullptr);
    CHECK_EQ(vih->bmiHeader.biWidth, 1280);
    CHECK_EQ(vih->bmiHeader.biHeight, 720);
    CHECK(vih->AvgTimePerFrame > 0);
    CHECK(vih->bmiHeader.biBitCount > 0);
    CoTaskMemFree(vih);

    stream.stream.r_frame_rate = AVRational{ 50, 1 };
    stream.stream.avg_frame_rate = AVRational{ 25, 1 };
    stream.par->codec_id = AV_CODEC_ID_H264;
    stream.par->framerate = AVRational{ 25, 1 };
    vih = g_VideoHelper.CreateVIH(&stream.stream, &size, "matroska");
    CHECK(vih != nullptr);
    if (vih)
    {
        CHECK_EQ(vih->AvgTimePerFrame, 400000);
        CoTaskMemFree(vih);
    }

    stream.par->codec_id = AV_CODEC_ID_RAWVIDEO;
    stream.par->field_order = AV_FIELD_TT;
    VIDEOINFOHEADER2 *vih2{ g_VideoHelper.CreateVIH2(&stream.stream, &size, "avi") };
    CHECK(vih2 != nullptr);
    CHECK(vih2->dwInterlaceFlags & AMINTERLACE_IsInterlaced);
    CHECK(vih2->dwPictAspectRatioX > 0);
    CoTaskMemFree(vih2);

    stream.stream.sample_aspect_ratio = AVRational{ 4, 3 };
    vih2 = g_VideoHelper.CreateVIH2(&stream.stream, &size, "avi");
    CHECK(vih2 != nullptr);
    CoTaskMemFree(vih2);

    stream.par->codec_id = AV_CODEC_ID_VC1;
    stream.par->field_order = AV_FIELD_PROGRESSIVE;
    const std::array<BYTE, 8U> vc1extra{ 0, 0, 1, 0x0F, 1, 2, 3, 4 };
    stream.set_extradata(vc1extra.data(), vc1extra.size());
    vih2 = g_VideoHelper.CreateVIH2(&stream.stream, &size, "mkv");
    CHECK(vih2 != nullptr);
    CHECK_EQ(*(reinterpret_cast<BYTE *>(vih2) + sizeof(VIDEOINFOHEADER2)), 0);
    CoTaskMemFree(vih2);

    FakeStream mpeg1;
    mpeg1.set_video(AV_CODEC_ID_MPEG1VIDEO, 352, 288);
    const std::vector<BYTE> seq{ 0, 0, 1, 0xB3, 0x16, 0x00, 0xF0, 0x03, 0xFF, 0xFF, 0xE0, 0x00 };
    mpeg1.set_extradata(seq.data(), seq.size());
    MPEG1VIDEOINFO *mp1{ g_VideoHelper.CreateMPEG1VI(&mpeg1.stream, &size, "mpeg") };
    CHECK(mp1 != nullptr);
    if (mp1)
    {
        CHECK(mp1->cbSequenceHeader > 0U);
        CHECK_EQ(mp1->bSequenceHeader[3U], 0xB3);
        CHECK_EQ(mp1->cbSequenceHeader, static_cast<DWORD>(seq.size()));
    }
    CoTaskMemFree(mp1);

    FakeStream h264s;
    h264s.set_video(AV_CODEC_ID_H264, 1280, 720);
    const auto extra{ avcc() };
    h264s.set_extradata(extra.data(), extra.size());
    h264s.par->profile = 100;
    h264s.par->level = 40;
    MPEG2VIDEOINFO *mp2{ g_VideoHelper.CreateMPEG2VI(&h264s.stream, &size, "mp4", FALSE) };
    CHECK(mp2 != nullptr);
    CHECK(mp2->cbSequenceHeader > 0U);
    CHECK_EQ(reinterpret_cast<BYTE *>(&mp2->dwSequenceHeader[0U])[2U], 0x67);
    CoTaskMemFree(mp2);

    FakeStream mpeg2s;
    mpeg2s.set_video(AV_CODEC_ID_MPEG2VIDEO, 720, 576);
    mpeg2s.set_extradata(seq.data(), seq.size());
    mp2 = g_VideoHelper.CreateMPEG2VI(&mpeg2s.stream, &size, "mpeg", FALSE);
    CHECK(mp2 != nullptr);
    if (mp2)
    {
        CHECK(mp2->cbSequenceHeader > 0U);
        CHECK_EQ(reinterpret_cast<BYTE *>(&mp2->dwSequenceHeader[0U])[3U], 0xB3);
    }
    CoTaskMemFree(mp2);

    FakeStream hevcs;
    hevcs.set_video(AV_CODEC_ID_HEVC, 1280, 720);
    std::vector<BYTE> hvcc(26U, 0);
    hvcc[0U] = 1;
    hvcc[21U] = 3;
    hevcs.set_extradata(hvcc.data(), hvcc.size());
    mp2 = g_VideoHelper.CreateMPEG2VI(&hevcs.stream, &size, "mp4", FALSE);
    CHECK(mp2 != nullptr);
    CHECK_EQ(mp2->cbSequenceHeader, 26U);
    CHECK_EQ(mp2->dwFlags, 4U);
    CoTaskMemFree(mp2);

    FakeStream vvcs;
    vvcs.set_video(AV_CODEC_ID_VVC, 1280, 720);
    vvcs.set_extradata(hvcc.data(), hvcc.size());
    mp2 = g_VideoHelper.CreateMPEG2VI(&vvcs.stream, &size, "mp4", FALSE);
    CHECK(mp2 != nullptr);
    CHECK_EQ(mp2->dwFlags, 4U);
    CoTaskMemFree(mp2);

    FakeStream annex;
    annex.set_video(AV_CODEC_ID_H264, 64, 64);
    const auto annexExtra{ annexb_h264() };
    annex.set_extradata(annexExtra.data(), annexExtra.size());
    mp2 = g_VideoHelper.CreateMPEG2VI(&annex.stream, &size, "mpegts", TRUE);
    CHECK(mp2 != nullptr);
    CHECK(mp2->cbSequenceHeader > 0U);
    CHECK_EQ(mp2->dwFlags, 4U);
    CHECK_EQ(reinterpret_cast<BYTE *>(&mp2->dwSequenceHeader[0U])[2U], 0x67);
    CoTaskMemFree(mp2);
}

LAV_TEST(audiotype, builders)
{
    FakeStream stream;
    stream.set_audio(AV_CODEC_ID_AAC, 2, 48000);
    unsigned tag{ 0U };
    CMediaType aac{ g_AudioHelper.initAudioType(stream.par, tag, "mp4") };
    CHECK(aac.subtype == MEDIASUBTYPE_AAC);

    stream.set_audio(AV_CODEC_ID_PCM_F64LE, 2, 48000);
    tag = MKTAG('f', 'l', '6', '4');
    CMediaType f64{ g_AudioHelper.initAudioType(stream.par, tag, "mov") };
    CHECK(f64.subtype == MEDIASUBTYPE_PCM_FL64_le);

    stream.set_audio(AV_CODEC_ID_VORBIS, 2, 44100);
    tag = 0;
    CMediaType vor{ g_AudioHelper.initAudioType(stream.par, tag, "ogg") };
    CHECK(vor.formattype == FORMAT_VorbisFormat2);

    stream.set_audio(AV_CODEC_ID_AC3, 0, 0);
    stream.par->ch_layout.nb_channels = 0;
    stream.par->sample_rate = 0;
    ULONG size{ 0U };
    WAVEFORMATEX *wfx{ g_AudioHelper.CreateWVFMTEX(&stream.stream, &size) };
    CHECK(wfx != nullptr);
    CHECK_EQ(wfx->nChannels, 2);
    CHECK_EQ(wfx->nSamplesPerSec, 48000U);
    CoTaskMemFree(wfx);

    stream.set_audio(AV_CODEC_ID_AAC, 2, 44100);
    const std::array<BYTE, 2U> asc{ 0x12, 0x10 };
    stream.set_extradata(asc.data(), asc.size());
    wfx = g_AudioHelper.CreateWVFMTEX(&stream.stream, &size);
    CHECK(wfx != nullptr);
    CHECK_EQ(wfx->cbSize, 2);
    CHECK_EQ(wfx->nBlockAlign, 1);
    CHECK_EQ(wfx->wBitsPerSample, 0);
    CHECK_EQ(*(reinterpret_cast<BYTE *>(wfx) + sizeof(WAVEFORMATEX)), 0x12);
    CoTaskMemFree(wfx);

    WAVEFORMATEXFFMPEG *ff{ g_AudioHelper.CreateWVFMTEX_FF(&stream.stream, &size) };
    CHECK(ff != nullptr);
    CHECK_EQ(ff->nCodecId, AV_CODEC_ID_AAC);
    CoTaskMemFree(ff);

    stream.set_audio(AV_CODEC_ID_PCM_S16LE, 6, 48000);
    av_channel_layout_from_mask(&stream.par->ch_layout, AV_CH_LAYOUT_5POINT1);
    stream.par->format = AV_SAMPLE_FMT_S16;
    WAVEFORMATEX_HDMV_LPCM *lpcm{ g_AudioHelper.CreateWVFMTEX_LPCM(&stream.stream, &size) };
    CHECK(lpcm != nullptr);
    CHECK_EQ(lpcm->channel_conf, 9);
    CoTaskMemFree(lpcm);

    stream.set_audio(AV_CODEC_ID_PCM_S24LE, 2, 96000);
    stream.par->format = AV_SAMPLE_FMT_S32;
    stream.par->bits_per_raw_sample = 24;
    ULONG samplesize{ 0U };
    WAVEFORMATEXTENSIBLE *ext{ g_AudioHelper.CreateWFMTEX_RAW_PCM(&stream.stream, &size, MEDIASUBTYPE_PCM, &samplesize) };
    CHECK(ext != nullptr);
    CHECK_EQ(ext->Format.wFormatTag, WAVE_FORMAT_EXTENSIBLE);
    CHECK_EQ(ext->Samples.wValidBitsPerSample, 24);
    CoTaskMemFree(ext);

    stream.set_audio(AV_CODEC_ID_MP2, 2, 48000);
    stream.par->bit_rate = 192000;
    MPEG1WAVEFORMAT *mp1{ g_AudioHelper.CreateMP1WVFMT(&stream.stream, &size) };
    CHECK(mp1 != nullptr);
    CHECK_EQ(mp1->wfx.wFormatTag, WAVE_FORMAT_MPEG);
    CHECK_EQ(mp1->fwHeadLayer, static_cast<WORD>(ACM_MPEG_LAYER2));
    CHECK_EQ(mp1->wfx.nBlockAlign, 576);
    CoTaskMemFree(mp1);

    stream.set_audio(AV_CODEC_ID_MP1, 1, 48000);
    stream.par->bit_rate = 64000;
    mp1 = g_AudioHelper.CreateMP1WVFMT(&stream.stream, &size);
    CHECK(mp1 != nullptr);
    if (mp1)
    {
        CHECK_EQ(mp1->fwHeadLayer, static_cast<WORD>(ACM_MPEG_LAYER1));
        CHECK_EQ(mp1->fwHeadMode, static_cast<WORD>(ACM_MPEG_SINGLECHANNEL));
        CoTaskMemFree(mp1);
    }

    stream.set_audio(AV_CODEC_ID_VORBIS, 2, 44100);
    VORBISFORMAT *vf{ g_AudioHelper.CreateVorbis(&stream.stream, &size) };
    CHECK(vf != nullptr);
    CHECK_EQ(vf->nChannels, 2);
    CoTaskMemFree(vf);
}

LAV_TEST(streaminfo, assemble)
{
    {
        FakeContext ctx(1U);
        ctx.params[0U]->codec_type = AVMEDIA_TYPE_AUDIO;
        ctx.params[0U]->codec_id = AV_CODEC_ID_AAC;
        ctx.params[0U]->sample_rate = 48000;
        av_channel_layout_default(&ctx.params[0U]->ch_layout, 2);
        const std::array<BYTE, 2U> asc{ 0x12, 0x10 };
        ctx.params[0U]->extradata = static_cast<std::uint8_t *>(av_mallocz(2U + AV_INPUT_BUFFER_PADDING_SIZE));
        std::memcpy(ctx.params[0U]->extradata, asc.data(), asc.size());
        ctx.params[0U]->extradata_size = 2;
        HRESULT hr{ E_FAIL };
        CLAVFStreamInfo info(ctx.fmt, ctx.streams[0U], "mp4", hr, false);
        CHECK_EQ(hr, S_OK);
        CHECK(!info.mtypes.empty());
        bool saw_aac{ false };
        for (const CMediaType &mt : info.mtypes)
        {
            if (mt.subtype == MEDIASUBTYPE_AAC)
            {
                saw_aac = true;
            }
        }
        CHECK(saw_aac);
        bool saw_adts{ false };
        for (const CMediaType &mt : info.mtypes)
        {
            if (mt.subtype == MEDIASUBTYPE_AAC_ADTS)
            {
                saw_adts = true;
            }
        }
        CHECK(saw_adts);
    }
    {
        FakeContext ctx(1U);
        ctx.params[0U]->codec_type = AVMEDIA_TYPE_AUDIO;
        ctx.params[0U]->codec_id = AV_CODEC_ID_AAC;
        ctx.params[0U]->sample_rate = 48000;
        av_channel_layout_default(&ctx.params[0U]->ch_layout, 2);
        HRESULT hr{ E_FAIL };
        CLAVFStreamInfo info(ctx.fmt, ctx.streams[0U], "mpegts", hr, false);
        CHECK_EQ(hr, S_OK);
        bool saw_adts_aac{ false };
        for (const CMediaType &mt : info.mtypes)
        {
            if (mt.subtype == MEDIASUBTYPE_MPEG_ADTS_AAC)
            {
                saw_adts_aac = true;
            }
        }
        CHECK(saw_adts_aac);
    }
    {
        FakeContext ctx(1U);
        ctx.params[0U]->codec_type = AVMEDIA_TYPE_AUDIO;
        ctx.params[0U]->codec_id = AV_CODEC_ID_AAC_LATM;
        ctx.params[0U]->sample_rate = 48000;
        av_channel_layout_default(&ctx.params[0U]->ch_layout, 2);
        HRESULT hr{ E_FAIL };
        CLAVFStreamInfo info(ctx.fmt, ctx.streams[0U], "mpegts", hr, false);
        CHECK_EQ(hr, S_OK);
        bool saw_loas{ false };
        for (const CMediaType &mt : info.mtypes)
        {
            if (mt.subtype == MEDIASUBTYPE_MPEG_LOAS)
            {
                saw_loas = true;
            }
        }
        CHECK(saw_loas);
    }
    {
        FakeContext ctx(1U);
        ctx.params[0U]->codec_type = AVMEDIA_TYPE_AUDIO;
        ctx.params[0U]->codec_id = AV_CODEC_ID_OPUS;
        ctx.params[0U]->sample_rate = 48000;
        av_channel_layout_default(&ctx.params[0U]->ch_layout, 2);
        HRESULT hr{ E_FAIL };
        CLAVFStreamInfo info(ctx.fmt, ctx.streams[0U], "matroska", hr, false);
        CHECK_EQ(hr, S_OK);
        bool saw_opus_old{ false };
        for (const CMediaType &mt : info.mtypes)
        {
            if (mt.subtype == MEDIASUBTYPE_OPUS_OLD)
            {
                saw_opus_old = true;
            }
        }
        CHECK(saw_opus_old);
    }
    {
        FakeContext ctx(1U);
        ctx.params[0U]->codec_type = AVMEDIA_TYPE_AUDIO;
        ctx.params[0U]->codec_id = AV_CODEC_ID_DTS;
        ctx.params[0U]->profile = AV_PROFILE_DTS_HD_HRA;
        ctx.params[0U]->sample_rate = 48000;
        av_channel_layout_default(&ctx.params[0U]->ch_layout, 6);
        HRESULT hr{ E_FAIL };
        CLAVFStreamInfo info(ctx.fmt, ctx.streams[0U], "mpegts", hr, false);
        CHECK_EQ(hr, S_OK);
        bool saw_hd{ false };
        bool saw_core{ false };
        for (const CMediaType &mt : info.mtypes)
        {
            if (mt.subtype == MEDIASUBTYPE_DTS_HD)
            {
                saw_hd = true;
            }
            if (mt.subtype == MEDIASUBTYPE_WAVE_DTS)
            {
                saw_core = true;
            }
            if (mt.formattype == FORMAT_WaveFormatEx)
            {
                const WAVEFORMATEX *wfex{ reinterpret_cast<const WAVEFORMATEX *>(mt.Format()) };
                CHECK(wfex != nullptr);
                if (wfex)
                {
                    CHECK_EQ(wfex->wFormatTag, static_cast<WORD>(WAVE_FORMAT_DTS2));
                }
            }
        }
        CHECK(saw_hd);
        CHECK(saw_core);
    }
    {
        FakeContext ctx(1U);
        ctx.params[0U]->codec_type = AVMEDIA_TYPE_AUDIO;
        ctx.params[0U]->codec_id = AV_CODEC_ID_EAC3;
        ctx.params[0U]->sample_rate = 48000;
        av_channel_layout_default(&ctx.params[0U]->ch_layout, 6);
        HRESULT hr{ E_FAIL };
        CLAVFStreamInfo info(ctx.fmt, ctx.streams[0U], "mpegts", hr, false);
        CHECK_EQ(hr, S_OK);
        bool saw_arcsoft{ false };
        for (const CMediaType &mt : info.mtypes)
        {
            if (mt.subtype == MEDIASUBTYPE_DOLBY_DDPLUS_ARCSOFT)
            {
                saw_arcsoft = true;
            }
        }
        CHECK(saw_arcsoft);
    }
    {
        FakeContext ctx(1U);
        ctx.params[0U]->codec_type = AVMEDIA_TYPE_AUDIO;
        ctx.params[0U]->codec_id = AV_CODEC_ID_TRUEHD;
        ctx.params[0U]->sample_rate = 48000;
        av_channel_layout_default(&ctx.params[0U]->ch_layout, 6);
        HRESULT hr{ E_FAIL };
        CLAVFStreamInfo info(ctx.fmt, ctx.streams[0U], "mpegts", hr, false);
        CHECK_EQ(hr, S_OK);
        bool saw_truehd{ false };
        for (const CMediaType &mt : info.mtypes)
        {
            if (mt.subtype == MEDIASUBTYPE_DOLBY_TRUEHD_ARCSOFT)
            {
                saw_truehd = true;
            }
        }
        CHECK(saw_truehd);
    }
    {
        FakeContext ctx(1U);
        ctx.params[0U]->codec_type = AVMEDIA_TYPE_AUDIO;
        ctx.params[0U]->codec_id = AV_CODEC_ID_AAC;
        ctx.params[0U]->sample_rate = 0;
        ctx.params[0U]->ch_layout.nb_channels = 0;
        ctx.params[0U]->bit_rate = 128000;
        HRESULT hr{ E_FAIL };
        CLAVFStreamInfo info(ctx.fmt, ctx.streams[0U], "mpegts", hr, false);
        CHECK_EQ(hr, S_OK);
        CHECK_EQ(ctx.params[0U]->sample_rate, 48000);
        CHECK_EQ(ctx.params[0U]->ch_layout.nb_channels, 2);
    }
    {
        FakeContext ctx(1U);
        ctx.params[0U]->codec_type = AVMEDIA_TYPE_AUDIO;
        ctx.params[0U]->codec_id = AV_CODEC_ID_VORBIS;
        ctx.params[0U]->sample_rate = 44100;
        av_channel_layout_default(&ctx.params[0U]->ch_layout, 2);
        const auto extra{ laced_vorbis() };
        ctx.params[0U]->extradata = static_cast<std::uint8_t *>(av_mallocz(extra.size() + AV_INPUT_BUFFER_PADDING_SIZE));
        std::memcpy(ctx.params[0U]->extradata, extra.data(), extra.size());
        ctx.params[0U]->extradata_size = static_cast<int>(extra.size());
        HRESULT hr{ E_FAIL };
        CLAVFStreamInfo mkv(ctx.fmt, ctx.streams[0U], "matroska", hr, false);
        CHECK_EQ(hr, S_OK);
        bool saw_v2{ false };
        for (const CMediaType &mt : mkv.mtypes)
        {
            if (mt.formattype == FORMAT_VorbisFormat2)
            {
                saw_v2 = true;
            }
        }
        CHECK(saw_v2);
        HRESULT hr2{ E_FAIL };
        CLAVFStreamInfo other(ctx.fmt, ctx.streams[0U], "avi", hr2, false);
        CHECK_EQ(hr2, S_OK);
    }
    {
        FakeContext ctx(1U);
        ctx.params[0U]->codec_type = AVMEDIA_TYPE_AUDIO;
        ctx.params[0U]->codec_id = AV_CODEC_ID_FLAC;
        ctx.params[0U]->sample_rate = 44100;
        av_channel_layout_default(&ctx.params[0U]->ch_layout, 2);
        HRESULT hr{ E_FAIL };
        CLAVFStreamInfo info(ctx.fmt, ctx.streams[0U], "flac", hr, false);
        CHECK_EQ(hr, S_OK);
        bool framed{ false };
        bool flac{ false };
        for (const CMediaType &mt : info.mtypes)
        {
            framed = framed || (mt.subtype == MEDIASUBTYPE_FLAC_FRAMED);
            flac = flac || (mt.subtype == MEDIASUBTYPE_FLAC);
        }
        CHECK(framed);
        CHECK(flac);
    }
    {
        FakeContext ctx(1U);
        ctx.params[0U]->codec_type = AVMEDIA_TYPE_VIDEO;
        ctx.params[0U]->codec_id = AV_CODEC_ID_H264;
        ctx.params[0U]->width = 1280;
        ctx.params[0U]->height = 720;
        const auto extra{ avcc() };
        ctx.params[0U]->extradata = static_cast<std::uint8_t *>(av_mallocz(extra.size() + AV_INPUT_BUFFER_PADDING_SIZE));
        std::memcpy(ctx.params[0U]->extradata, extra.data(), extra.size());
        ctx.params[0U]->extradata_size = static_cast<int>(extra.size());
        HRESULT hr{ E_FAIL };
        CLAVFStreamInfo info(ctx.fmt, ctx.streams[0U], "mp4", hr, false);
        CHECK_EQ(hr, S_OK);
        CHECK(info.mtypes.front().subtype == MEDIASUBTYPE_AVC1);
    }
    {
        FakeContext ctx(1U);
        ctx.params[0U]->codec_type = AVMEDIA_TYPE_VIDEO;
        ctx.params[0U]->codec_id = AV_CODEC_ID_H264;
        ctx.params[0U]->width = 1280;
        ctx.params[0U]->height = 720;
        const auto extra{ annexb_h264() };
        ctx.params[0U]->extradata = static_cast<std::uint8_t *>(av_mallocz(extra.size() + AV_INPUT_BUFFER_PADDING_SIZE));
        std::memcpy(ctx.params[0U]->extradata, extra.data(), extra.size());
        ctx.params[0U]->extradata_size = static_cast<int>(extra.size());
        HRESULT hr{ E_FAIL };
        CLAVFStreamInfo info(ctx.fmt, ctx.streams[0U], "mpegts", hr, false);
        CHECK_EQ(hr, S_OK);
        bool saw_h264{ false };
        bool saw_avc1{ false };
        for (const CMediaType &mt : info.mtypes)
        {
            saw_h264 = saw_h264 || (mt.subtype == MEDIASUBTYPE_H264);
            saw_avc1 = saw_avc1 || (mt.subtype == MEDIASUBTYPE_AVC1);
        }
        CHECK(saw_h264);
        CHECK(saw_avc1);
    }
    {
        FakeContext ctx(1U);
        ctx.params[0U]->codec_type = AVMEDIA_TYPE_VIDEO;
        ctx.params[0U]->codec_id = AV_CODEC_ID_HEVC;
        ctx.params[0U]->width = 1280;
        ctx.params[0U]->height = 720;
        std::vector<BYTE> hvcc(26U, 0);
        hvcc[0U] = 1;
        hvcc[21U] = 3;
        ctx.params[0U]->extradata = static_cast<std::uint8_t *>(av_mallocz(hvcc.size() + AV_INPUT_BUFFER_PADDING_SIZE));
        std::memcpy(ctx.params[0U]->extradata, hvcc.data(), hvcc.size());
        ctx.params[0U]->extradata_size = static_cast<int>(hvcc.size());
        HRESULT hr{ E_FAIL };
        CLAVFStreamInfo info(ctx.fmt, ctx.streams[0U], "mp4", hr, false);
        CHECK_EQ(hr, S_OK);
        CHECK(info.mtypes.back().subtype == MEDIASUBTYPE_HVC1);
    }
    {
        FakeContext ctx(1U);
        ctx.params[0U]->codec_type = AVMEDIA_TYPE_VIDEO;
        ctx.params[0U]->codec_id = AV_CODEC_ID_HEVC;
        ctx.params[0U]->width = 1280;
        ctx.params[0U]->height = 720;
        std::vector<BYTE> annex{ 0, 0, 0, 1, 0x40, 0x01, 0x0C, 0x01, 0xFF, 0xFF, 0, 0, 1, 0x42, 0x01 };
        annex.resize(23U, 0);
        ctx.params[0U]->extradata = static_cast<std::uint8_t *>(av_mallocz(annex.size() + AV_INPUT_BUFFER_PADDING_SIZE));
        std::memcpy(ctx.params[0U]->extradata, annex.data(), annex.size());
        ctx.params[0U]->extradata_size = static_cast<int>(annex.size());
        HRESULT hr{ E_FAIL };
        CLAVFStreamInfo info(ctx.fmt, ctx.streams[0U], "mpegts", hr, false);
        CHECK_EQ(hr, S_OK);
        CHECK(!info.mtypes.empty());
        CHECK(info.mtypes.front().subtype == MEDIASUBTYPE_HEVC);
        bool saw_hvc1{ false };
        for (const CMediaType &mt : info.mtypes)
        {
            saw_hvc1 = saw_hvc1 || (mt.subtype == MEDIASUBTYPE_HVC1);
        }
        CHECK(!saw_hvc1);
        const MPEG2VIDEOINFO *hevcVi{ reinterpret_cast<const MPEG2VIDEOINFO *>(info.mtypes.front().Format()) };
        CHECK(hevcVi != nullptr);
        if (hevcVi)
        {
            const BYTE *seq{ reinterpret_cast<const BYTE *>(&hevcVi->dwSequenceHeader[0U]) };
            CHECK_EQ(seq[0U], 0);
            CHECK_EQ(seq[1U], 0);
        }
    }
    {
        FakeContext ctx(1U);
        ctx.params[0U]->codec_type = AVMEDIA_TYPE_VIDEO;
        ctx.params[0U]->codec_id = AV_CODEC_ID_VP9;
        ctx.params[0U]->width = 1280;
        ctx.params[0U]->height = 720;
        ctx.params[0U]->format = AV_PIX_FMT_YUV420P;
        ctx.params[0U]->profile = 0;
        HRESULT hr{ E_FAIL };
        CLAVFStreamInfo info(ctx.fmt, ctx.streams[0U], "webm", hr, false);
        CHECK_EQ(hr, S_OK);
        const CMediaType &mt{ info.mtypes.back() };
        CHECK(mt.cbFormat >= sizeof(VIDEOINFOHEADER2) + 16U);
        CHECK_EQ(mt.pbFormat[sizeof(VIDEOINFOHEADER2) + 0U], 'v');
    }
    {
        FakeContext ctx(1U);
        ctx.params[0U]->codec_type = AVMEDIA_TYPE_VIDEO;
        ctx.params[0U]->codec_id = AV_CODEC_ID_AV1;
        ctx.params[0U]->width = 1280;
        ctx.params[0U]->height = 720;
        ctx.params[0U]->format = AV_PIX_FMT_YUV420P;
        ctx.params[0U]->profile = 0;
        ctx.params[0U]->level = 8;
        HRESULT hr{ E_FAIL };
        CLAVFStreamInfo info(ctx.fmt, ctx.streams[0U], "mp4", hr, false);
        CHECK_EQ(hr, S_OK);
        CHECK_EQ(info.mtypes.back().pbFormat[sizeof(VIDEOINFOHEADER2)], 0x81);
    }
    {
        FakeContext ctx(1U);
        ctx.params[0U]->codec_type = AVMEDIA_TYPE_VIDEO;
        ctx.params[0U]->codec_id = AV_CODEC_ID_AV1;
        ctx.params[0U]->width = 1280;
        ctx.params[0U]->height = 720;
        ctx.params[0U]->format = AV_PIX_FMT_YUV420P;
        ctx.params[0U]->profile = 0;
        ctx.params[0U]->level = 8;
        const std::array<BYTE, 8U> av1c{{ 0x81, 0x08, 0x0C, 0x00, 0x0A, 0x0B, 0x0C, 0x0D }};
        ctx.params[0U]->extradata = static_cast<std::uint8_t *>(av_mallocz(av1c.size() + AV_INPUT_BUFFER_PADDING_SIZE));
        std::memcpy(ctx.params[0U]->extradata, av1c.data(), av1c.size());
        ctx.params[0U]->extradata_size = static_cast<int>(av1c.size());
        HRESULT hr{ E_FAIL };
        CLAVFStreamInfo info(ctx.fmt, ctx.streams[0U], "mp4", hr, false);
        CHECK_EQ(hr, S_OK);
        CHECK(info.mtypes.back().cbFormat >= sizeof(VIDEOINFOHEADER2) + av1c.size());
        const BYTE *extra{ info.mtypes.back().pbFormat + sizeof(VIDEOINFOHEADER2) };
        CHECK_EQ(extra[0U], 0x81);
        CHECK_EQ(extra[4U], 0x0A);
        CHECK_EQ(extra[7U], 0x0D);
    }
    {
        FakeContext ctx(1U);
        ctx.params[0U]->codec_type = AVMEDIA_TYPE_VIDEO;
        ctx.params[0U]->codec_id = AV_CODEC_ID_VP9;
        ctx.params[0U]->width = 1280;
        ctx.params[0U]->height = 720;
        ctx.params[0U]->format = AV_PIX_FMT_YUV420P10;
        ctx.params[0U]->profile = 2;
        HRESULT hr{ E_FAIL };
        CLAVFStreamInfo info(ctx.fmt, ctx.streams[0U], "webm", hr, false);
        CHECK_EQ(hr, S_OK);
        CHECK(info.mtypes.back().cbFormat >= sizeof(VIDEOINFOHEADER2) + 16U);
        const BYTE *extra{ info.mtypes.back().pbFormat + sizeof(VIDEOINFOHEADER2) };
        CHECK_EQ(extra[8U], 2);
        CHECK_EQ(static_cast<unsigned>(extra[10U] >> 4), 10U);
    }
    {
        FakeContext ctx(1U);
        ctx.params[0U]->codec_type = AVMEDIA_TYPE_VIDEO;
        ctx.params[0U]->codec_id = AV_CODEC_ID_AV1;
        ctx.params[0U]->width = 1280;
        ctx.params[0U]->height = 720;
        ctx.params[0U]->format = AV_PIX_FMT_YUV420P10;
        ctx.params[0U]->profile = 0;
        ctx.params[0U]->level = 8;
        HRESULT hr{ E_FAIL };
        CLAVFStreamInfo info(ctx.fmt, ctx.streams[0U], "mp4", hr, false);
        CHECK_EQ(hr, S_OK);
        const BYTE *extra{ info.mtypes.back().pbFormat + sizeof(VIDEOINFOHEADER2) };
        CHECK_EQ(extra[0U], 0x81);
        CHECK((extra[2U] & 0x40U) != 0U);
        CHECK((extra[2U] & 0x08U) != 0U);
        CHECK((extra[2U] & 0x04U) != 0U);
    }
    {
        FakeContext ctx(1U);
        ctx.params[0U]->codec_type = AVMEDIA_TYPE_VIDEO;
        ctx.params[0U]->codec_id = AV_CODEC_ID_AV1;
        ctx.params[0U]->width = 1280;
        ctx.params[0U]->height = 720;
        ctx.params[0U]->format = AV_PIX_FMT_YUV422P;
        ctx.params[0U]->profile = 2;
        ctx.params[0U]->level = 8;
        HRESULT hr{ E_FAIL };
        CLAVFStreamInfo info(ctx.fmt, ctx.streams[0U], "mp4", hr, false);
        CHECK_EQ(hr, S_OK);
        const BYTE *extra{ info.mtypes.back().pbFormat + sizeof(VIDEOINFOHEADER2) };
        CHECK((extra[2U] & 0x08U) != 0U);
        CHECK_EQ(extra[2U] & 0x04U, 0);
    }
    {
        FakeContext ctx(1U);
        ctx.params[0U]->codec_type = AVMEDIA_TYPE_VIDEO;
        ctx.params[0U]->codec_id = AV_CODEC_ID_RAWVIDEO;
        ctx.params[0U]->width = 64;
        ctx.params[0U]->height = 64;
        ctx.params[0U]->format = AV_PIX_FMT_BGRA;
        HRESULT hr{ E_FAIL };
        CLAVFStreamInfo info(ctx.fmt, ctx.streams[0U], "avi", hr, false);
        CHECK_EQ(hr, S_OK);
        CHECK(info.mtypes.size() >= 2U);
    }
    {
        FakeContext ctx(1U);
        ctx.params[0U]->codec_type = AVMEDIA_TYPE_VIDEO;
        ctx.params[0U]->codec_id = AV_CODEC_ID_MJPEG;
        ctx.params[0U]->width = 64;
        ctx.params[0U]->height = 64;
        ctx.params[0U]->codec_tag = MKTAG('A', 'V', 'R', 'n');
        HRESULT hr{ E_FAIL };
        CLAVFStreamInfo info(ctx.fmt, ctx.streams[0U], "avi", hr, false);
        CHECK_EQ(hr, S_OK);
        CHECK(info.mtypes.size() >= 2U);
        bool sawAvrn{ false };
        bool sawMjpg{ false };
        for (const CMediaType &mt : info.mtypes)
        {
            sawAvrn = sawAvrn || (mt.subtype == FOURCCMap(MKTAG('A', 'V', 'R', 'n')));
            if (mt.subtype == FOURCCMap(MKTAG('M', 'J', 'P', 'G')))
            {
                sawMjpg = true;
                BITMAPINFOHEADER *bmi{ nullptr };
                videoFormatTypeHandler(const_cast<BYTE *>(mt.Format()), const_cast<GUID *>(&mt.formattype), &bmi, nullptr,
                                       nullptr, nullptr);
                CHECK(bmi != nullptr);
                if (bmi)
                {
                    CHECK_EQ(bmi->biCompression, static_cast<DWORD>(MKTAG('M', 'J', 'P', 'G')));
                }
            }
        }
        CHECK(sawAvrn);
        CHECK(sawMjpg);
    }
    {
        FakeContext ctx(1U);
        ctx.params[0U]->codec_type = AVMEDIA_TYPE_SUBTITLE;
        ctx.params[0U]->codec_id = AV_CODEC_ID_SUBRIP;
        HRESULT hr{ E_FAIL };
        CLAVFStreamInfo info(ctx.fmt, ctx.streams[0U], "matroska", hr, false);
        CHECK_EQ(hr, S_OK);
        CHECK(info.mtypes.front().subtype == MEDIASUBTYPE_UTF8);
        if (info.mtypes.front().pbFormat)
        {
            const SUBTITLEINFO *sub{ reinterpret_cast<const SUBTITLEINFO *>(info.mtypes.front().pbFormat) };
            CHECK(std::string(sub->IsoLang.data()) == "und");
        }
    }
    {
        FakeContext ctx(2U);
        ctx.params[0U]->codec_type = AVMEDIA_TYPE_VIDEO;
        ctx.params[0U]->codec_id = AV_CODEC_ID_H264;
        ctx.params[0U]->width = 720;
        ctx.params[0U]->height = 480;
        ctx.params[1U]->codec_type = AVMEDIA_TYPE_SUBTITLE;
        ctx.params[1U]->codec_id = AV_CODEC_ID_DVD_SUBTITLE;
        const char pal[]{ "palette: 0" };
        ctx.params[1U]->extradata = static_cast<std::uint8_t *>(av_mallocz(sizeof(pal) + AV_INPUT_BUFFER_PADDING_SIZE));
        std::memcpy(ctx.params[1U]->extradata, pal, sizeof(pal));
        ctx.params[1U]->extradata_size = static_cast<int>(sizeof(pal));
        HRESULT hr{ E_FAIL };
        CLAVFStreamInfo info(ctx.fmt, ctx.streams[1U], "mp4", hr, false);
        CHECK_EQ(hr, S_OK);
        CHECK(info.mtypes.front().cbFormat > sizeof(SUBTITLEINFO));
        const char *header{ reinterpret_cast<const char *>(info.mtypes.front().pbFormat + sizeof(SUBTITLEINFO)) };
        CHECK(std::strstr(header, "size:") != nullptr);
        CHECK(std::strstr(header, "palette:") != nullptr);
    }
    {
        FakeContext ctx(2U);
        ctx.params[0U]->codec_type = AVMEDIA_TYPE_VIDEO;
        ctx.params[0U]->codec_id = AV_CODEC_ID_H264;
        ctx.params[0U]->width = 720;
        ctx.params[0U]->height = 480;
        ctx.params[1U]->codec_type = AVMEDIA_TYPE_SUBTITLE;
        ctx.params[1U]->codec_id = AV_CODEC_ID_DVD_SUBTITLE;
        const char pal[]{ "size: 720x480\npalette: 0" };
        ctx.params[1U]->extradata = static_cast<std::uint8_t *>(av_mallocz(sizeof(pal) + AV_INPUT_BUFFER_PADDING_SIZE));
        std::memcpy(ctx.params[1U]->extradata, pal, sizeof(pal));
        ctx.params[1U]->extradata_size = static_cast<int>(sizeof(pal));
        HRESULT hr{ E_FAIL };
        CLAVFStreamInfo info(ctx.fmt, ctx.streams[1U], "mp4", hr, false);
        CHECK_EQ(hr, S_OK);
        CHECK(info.mtypes.front().cbFormat > sizeof(SUBTITLEINFO));
        const char *header{ reinterpret_cast<const char *>(info.mtypes.front().pbFormat + sizeof(SUBTITLEINFO)) };
        const char *firstSize{ std::strstr(header, "size:") };
        CHECK(firstSize != nullptr);
        if (firstSize)
        {
            CHECK(std::strstr(firstSize + 5, "size:") == nullptr);
        }
        CHECK(std::strstr(header, "palette:") != nullptr);
    }
    {
        FakeContext ctx(2U);
        ctx.params[0U]->codec_type = AVMEDIA_TYPE_VIDEO;
        ctx.params[0U]->codec_id = AV_CODEC_ID_H264;
        ctx.params[0U]->width = 1920;
        ctx.params[0U]->height = 1080;
        const auto extra{ annexb_h264() };
        ctx.params[0U]->extradata = static_cast<std::uint8_t *>(av_mallocz(extra.size() + AV_INPUT_BUFFER_PADDING_SIZE));
        std::memcpy(ctx.params[0U]->extradata, extra.data(), extra.size());
        ctx.params[0U]->extradata_size = static_cast<int>(extra.size());
        ctx.params[1U]->codec_type = AVMEDIA_TYPE_VIDEO;
        ctx.params[1U]->codec_id = AV_CODEC_ID_H264_MVC;
        ctx.params[1U]->width = 1920;
        ctx.params[1U]->height = 1080;
        const std::vector<BYTE> mvc_extra{ 0, 0, 0, 1, 0x6F, 0x80, 0x00, 0x1E, 0, 0, 1, 0x68, 0xCE };
        ctx.params[1U]->extradata = static_cast<std::uint8_t *>(av_mallocz(mvc_extra.size() + AV_INPUT_BUFFER_PADDING_SIZE));
        std::memcpy(ctx.params[1U]->extradata, mvc_extra.data(), mvc_extra.size());
        ctx.params[1U]->extradata_size = static_cast<int>(mvc_extra.size());
        HRESULT hr{ E_FAIL };
        CLAVFStreamInfo info(ctx.fmt, ctx.streams[0U], "mpegts", hr, false);
        CHECK_EQ(hr, S_OK);
        CHECK(info.mtypes.front().subtype == MEDIASUBTYPE_AMVC);
        const MPEG2VIDEOINFO *mvcVi{ reinterpret_cast<const MPEG2VIDEOINFO *>(info.mtypes.front().Format()) };
        CHECK(mvcVi != nullptr);
        if (mvcVi)
        {
            const BYTE *seq{ reinterpret_cast<const BYTE *>(&mvcVi->dwSequenceHeader[0U]) };
            bool sawSps{ false };
            bool sawSub{ false };
            for (DWORD i{ 0U }; i < mvcVi->cbSequenceHeader; ++i)
            {
                sawSps = sawSps || (seq[i] == 0x67);
                sawSub = sawSub || (seq[i] == 0x6F);
            }
            CHECK(sawSps);
            CHECK(sawSub);
        }
    }
    {
        FakeContext ctx(1U);
        ctx.params[0U]->codec_type = AVMEDIA_TYPE_VIDEO;
        ctx.params[0U]->codec_id = AV_CODEC_ID_VC1;
        ctx.params[0U]->width = 720;
        ctx.params[0U]->height = 480;
        HRESULT hr{ E_FAIL };
        CLAVFStreamInfo info(ctx.fmt, ctx.streams[0U], "mpegts", hr, false);
        CHECK_EQ(hr, S_OK);
        CHECK(!info.mtypes.empty());
        CHECK(info.mtypes.front().subtype == MEDIASUBTYPE_WVC1);
    }
    {
        FakeContext ctx(1U);
        ctx.params[0U]->codec_type = AVMEDIA_TYPE_VIDEO;
        ctx.params[0U]->codec_id = AV_CODEC_ID_MPEG2VIDEO;
        ctx.params[0U]->width = 720;
        ctx.params[0U]->height = 480;
        HRESULT hr{ E_FAIL };
        CLAVFStreamInfo info(ctx.fmt, ctx.streams[0U], "mpeg", hr, false);
        CHECK_EQ(hr, S_OK);
        CHECK(!info.mtypes.empty());
    }
    {
        FakeContext ctx(1U);
        ctx.params[0U]->codec_type = AVMEDIA_TYPE_VIDEO;
        ctx.params[0U]->codec_id = AV_CODEC_ID_VVC;
        ctx.params[0U]->width = 1280;
        ctx.params[0U]->height = 720;
        HRESULT hr{ E_FAIL };
        CLAVFStreamInfo info(ctx.fmt, ctx.streams[0U], "mp4", hr, false);
        CHECK_EQ(hr, S_OK);
        CHECK(info.mtypes.front().subtype == MEDIASUBTYPE_VVC1);
    }
    {
        FakeContext ctx(1U);
        ctx.params[0U]->codec_type = AVMEDIA_TYPE_VIDEO;
        ctx.params[0U]->codec_id = AV_CODEC_ID_MPEG4;
        ctx.params[0U]->width = 64;
        ctx.params[0U]->height = 48;
        av_dict_set(&ctx.streams[0U]->metadata, "mkv-codec-id", "V_MPEG4/ISO/ASP", 0);
        HRESULT hr{ E_FAIL };
        CLAVFStreamInfo info(ctx.fmt, ctx.streams[0U], "matroska", hr, false);
        CHECK_EQ(hr, S_OK);
        CHECK(info.mtypes.front().formattype == FORMAT_MPEG2Video);
    }
    {
        FakeContext ctx(2U);
        ctx.params[0U]->codec_type = AVMEDIA_TYPE_VIDEO;
        ctx.params[0U]->codec_id = AV_CODEC_ID_MPEG2VIDEO;
        ctx.params[0U]->width = 720;
        ctx.params[0U]->height = 576;
        ctx.params[1U]->codec_type = AVMEDIA_TYPE_SUBTITLE;
        ctx.params[1U]->codec_id = AV_CODEC_ID_DVD_SUBTITLE;
        HRESULT hr{ E_FAIL };
        CLAVFStreamInfo info(ctx.fmt, ctx.streams[1U], "mpeg", hr, false);
        CHECK_EQ(hr, S_OK);
        CHECK(info.mtypes.front().subtype == MEDIASUBTYPE_VOBSUB);
        CHECK(info.mtypes.front().cbFormat > sizeof(SUBTITLEINFO));
        bool sawDvd{ false };
        for (const CMediaType &mt : info.mtypes)
        {
            sawDvd = sawDvd || (mt.subtype == MEDIASUBTYPE_DVD_SUBPICTURE);
        }
        CHECK(sawDvd);
    }
    {
        FakeContext ctx(1U);
        ctx.params[0U]->codec_type = AVMEDIA_TYPE_SUBTITLE;
        ctx.params[0U]->codec_id = AV_CODEC_ID_HDMV_PGS_SUBTITLE;
        HRESULT hr{ E_FAIL };
        CLAVFStreamInfo info(ctx.fmt, ctx.streams[0U], "mpegts", hr, false);
        CHECK_EQ(hr, S_OK);
        CHECK(info.mtypes.front().subtype == MEDIASUBTYPE_HDMVSUB);
    }
    {
        FakeContext ctx(1U);
        ctx.params[0U]->codec_type = AVMEDIA_TYPE_SUBTITLE;
        ctx.params[0U]->codec_id = AV_CODEC_ID_DVB_SUBTITLE;
        HRESULT hr{ E_FAIL };
        CLAVFStreamInfo info(ctx.fmt, ctx.streams[0U], "mpegts", hr, false);
        CHECK_EQ(hr, S_OK);
        CHECK(info.mtypes.front().subtype == MEDIASUBTYPE_DVB_SUBTITLES);
    }
    {
        FakeContext ctx(1U);
        ctx.params[0U]->codec_type = AVMEDIA_TYPE_AUDIO;
        ctx.params[0U]->codec_id = AV_CODEC_ID_PCM_S16LE;
        ctx.params[0U]->sample_rate = 48000;
        av_channel_layout_default(&ctx.params[0U]->ch_layout, 2);
        ctx.params[0U]->format = AV_SAMPLE_FMT_S16;
        HRESULT hr{ E_FAIL };
        CLAVFStreamInfo info(ctx.fmt, ctx.streams[0U], "wav", hr, false);
        CHECK_EQ(hr, S_OK);
        bool sawRaw{ false };
        for (const CMediaType &mt : info.mtypes)
        {
            if (mt.subtype == MEDIASUBTYPE_FFMPEG_AUDIO)
            {
                sawRaw = true;
                CHECK(mt.cbFormat > sizeof(WAVEFORMATEX));
            }
        }
        CHECK(sawRaw);
    }
}

LAV_TEST(formats, handlers_and_extradata)
{
    VIDEOINFOHEADER vih{};
    vih.AvgTimePerFrame = 400000;
    vih.bmiHeader.biWidth = 64;
    vih.bmiHeader.biHeight = 48;
    BITMAPINFOHEADER *bmi{ nullptr };
    REFERENCE_TIME avg{ 0 };
    videoFormatTypeHandler(reinterpret_cast<BYTE *>(&vih), &FORMAT_VideoInfo, &bmi, &avg, nullptr, nullptr);
    CHECK(bmi == &vih.bmiHeader);
    CHECK_EQ(avg, 400000);

    VIDEOINFOHEADER2 vih2{};
    vih2.AvgTimePerFrame = 333333;
    vih2.dwPictAspectRatioX = 16;
    vih2.dwPictAspectRatioY = 9;
    DWORD ax{ 0U };
    DWORD ay{ 0U };
    videoFormatTypeHandler(reinterpret_cast<BYTE *>(&vih2), &FORMAT_VideoInfo2, &bmi, &avg, &ax, &ay);
    CHECK_EQ(ax, 16U);
    CHECK_EQ(ay, 9U);

    std::vector<BYTE> mp1buf(sizeof(MPEG1VIDEOINFO) + 4U, 0);
    MPEG1VIDEOINFO *mp1{ reinterpret_cast<MPEG1VIDEOINFO *>(mp1buf.data()) };
    mp1->hdr.AvgTimePerFrame = 400000;
    mp1->cbSequenceHeader = 4;
    videoFormatTypeHandler(mp1buf.data(), &FORMAT_MPEGVideo, &bmi, &avg, nullptr, nullptr);
    CHECK(bmi != nullptr);

    std::vector<BYTE> mp2buf(sizeof(MPEG2VIDEOINFO) + 8U, 0);
    MPEG2VIDEOINFO *mp2{ reinterpret_cast<MPEG2VIDEOINFO *>(mp2buf.data()) };
    mp2->hdr.AvgTimePerFrame = 400000;
    mp2->cbSequenceHeader = 4;
    videoFormatTypeHandler(mp2buf.data(), &FORMAT_MPEG2Video, &bmi, &avg, nullptr, nullptr);

    videoFormatTypeHandler(nullptr, &FORMAT_VideoInfo, &bmi, &avg, nullptr, nullptr);
    CHECK(bmi == nullptr);

    WAVEFORMATEX wfx{};
    wfx.nSamplesPerSec = 48000;
    wfx.nChannels = 2;
    wfx.wBitsPerSample = 16;
    wfx.nBlockAlign = 4;
    wfx.nAvgBytesPerSec = 192000;
    DWORD samples{ 0U };
    WORD ch{ 0U };
    WORD bits{ 0U };
    WORD align{ 0U };
    DWORD bps{ 0U };
    DWORD mask{ 0U };
    audioFormatTypeHandler(reinterpret_cast<BYTE *>(&wfx), &FORMAT_WaveFormatEx, &samples, &ch, &bits, &align, &bps, &mask);
    CHECK_EQ(samples, 48000U);
    CHECK_EQ(ch, 2);

    WAVEFORMATEXTENSIBLE wfex{};
    wfex.Format = wfx;
    wfex.Format.wFormatTag = WAVE_FORMAT_EXTENSIBLE;
    wfex.Format.cbSize = 22;
    wfex.dwChannelMask = 3;
    audioFormatTypeHandler(reinterpret_cast<BYTE *>(&wfex), &FORMAT_WaveFormatEx, &samples, &ch, &bits, &align, &bps, &mask);
    CHECK_EQ(mask, 3U);

    VORBISFORMAT2 vf2{};
    vf2.SamplesPerSec = 44100;
    vf2.Channels = 2;
    vf2.BitsPerSample = 16;
    audioFormatTypeHandler(reinterpret_cast<BYTE *>(&vf2), &FORMAT_VorbisFormat2, &samples, &ch, &bits, &align, &bps, &mask);
    CHECK_EQ(samples, 44100U);

    audioFormatTypeHandler(nullptr, &FORMAT_WaveFormatEx, &samples, &ch, &bits, &align, &bps, &mask);
    CHECK_EQ(samples, 0U);

    std::vector<BYTE> vih_extra(sizeof(VIDEOINFOHEADER) + 3U, 0);
    vih_extra[sizeof(VIDEOINFOHEADER)] = 1;
    vih_extra[sizeof(VIDEOINFOHEADER) + 1U] = 2;
    vih_extra[sizeof(VIDEOINFOHEADER) + 2U] = 3;
    BYTE extra[8U]{};
    std::size_t extra_len{ 0U };
    getExtraData(vih_extra.data(), &FORMAT_VideoInfo, vih_extra.size(), extra, &extra_len);
    CHECK_EQ(extra_len, 3U);
    CHECK_EQ(extra[1U], 2);

    getExtraData(mp2buf.data(), &FORMAT_MPEG2Video, mp2buf.size(), extra, &extra_len);
    CHECK_EQ(extra_len, 4U);

    std::vector<BYTE> sub(sizeof(SUBTITLEINFO) + 4U, 0);
    SUBTITLEINFO *si{ reinterpret_cast<SUBTITLEINFO *>(sub.data()) };
    si->dwOffset = sizeof(SUBTITLEINFO);
    sub[sizeof(SUBTITLEINFO)] = 9;
    getExtraData(sub.data(), &FORMAT_SubtitleInfo, sub.size(), extra, &extra_len);
    CHECK_EQ(extra_len, 4U);
    CHECK_EQ(extra[0U], 9);

    std::vector<BYTE> wfex_extra(sizeof(WAVEFORMATEX) + 3U, 0);
    WAVEFORMATEX *aacWfx{ reinterpret_cast<WAVEFORMATEX *>(wfex_extra.data()) };
    aacWfx->wFormatTag = WAVE_FORMAT_RAW_AAC1;
    aacWfx->nChannels = 2;
    aacWfx->nSamplesPerSec = 48000;
    aacWfx->cbSize = 3;
    wfex_extra[sizeof(WAVEFORMATEX)] = 0x11;
    wfex_extra[sizeof(WAVEFORMATEX) + 1U] = 0x90;
    wfex_extra[sizeof(WAVEFORMATEX) + 2U] = 0x00;
    getExtraData(wfex_extra.data(), &FORMAT_WaveFormatEx, wfex_extra.size(), extra, &extra_len);
    CHECK_EQ(extra_len, 3U);
    CHECK_EQ(extra[0U], 0x11);
    CHECK_EQ(extra[1U], 0x90);

    CMediaType waveMt;
    waveMt.majortype = MEDIATYPE_Audio;
    waveMt.subtype = MEDIASUBTYPE_AAC;
    waveMt.formattype = FORMAT_WaveFormatEx;
    waveMt.SetFormat(wfex_extra.data(), static_cast<ULONG>(wfex_extra.size()));
    extra_len = 0U;
    getExtraData(waveMt, extra, &extra_len);
    CHECK_EQ(extra_len, 3U);
    CHECK_EQ(extra[0U], 0x11);
}

LAV_TEST(streaminfo, remaining_assemble)
{
    {
        FakeContext ctx(1U);
        ctx.params[0U]->codec_type = AVMEDIA_TYPE_AUDIO;
        ctx.params[0U]->codec_id = AV_CODEC_ID_PCM_S16LE;
        ctx.params[0U]->sample_rate = 48000;
        ctx.params[0U]->ch_layout.nb_channels = 0;
        HRESULT hr{ E_FAIL };
        CLAVFStreamInfo info(ctx.fmt, ctx.streams[0U], "wav", hr, false);
        CHECK_EQ(hr, E_FAIL);
    }
    {
        FakeContext ctx(1U);
        ctx.params[0U]->codec_type = AVMEDIA_TYPE_AUDIO;
        ctx.params[0U]->codec_id = AV_CODEC_ID_AAC;
        ctx.params[0U]->sample_rate = 0;
        ctx.params[0U]->bit_rate = 0;
        av_channel_layout_default(&ctx.params[0U]->ch_layout, 2);
        HRESULT aacHr{ E_FAIL };
        CLAVFStreamInfo aacInfo(ctx.fmt, ctx.streams[0U], "mpegts", aacHr, false);
        CHECK_EQ(aacHr, E_FAIL);
    }
    {
        FakeContext ctx(1U);
        ctx.params[0U]->codec_type = AVMEDIA_TYPE_VIDEO;
        ctx.params[0U]->codec_id = AV_CODEC_ID_H264;
        ctx.params[0U]->width = 0;
        ctx.params[0U]->height = 0;
        HRESULT hr{ E_FAIL };
        CLAVFStreamInfo info(ctx.fmt, ctx.streams[0U], "matroska", hr, false);
        CHECK_EQ(hr, E_FAIL);
    }
    {
        FakeContext ctx(1U);
        ctx.params[0U]->codec_type = AVMEDIA_TYPE_VIDEO;
        ctx.params[0U]->codec_id = AV_CODEC_ID_H264_MVC;
        ctx.params[0U]->width = 1920;
        ctx.params[0U]->height = 1080;
        HRESULT hr{ E_FAIL };
        CLAVFStreamInfo info(ctx.fmt, ctx.streams[0U], "mpegts", hr, false);
        CHECK_EQ(hr, S_FALSE);
        CHECK(info.mtypes.empty());
    }
    {
        FakeContext ctx(1U);
        ctx.params[0U]->codec_type = AVMEDIA_TYPE_SUBTITLE;
        ctx.params[0U]->codec_id = AV_CODEC_ID_ASS;
        HRESULT hr{ E_FAIL };
        CLAVFStreamInfo info(ctx.fmt, ctx.streams[0U], "matroska", hr, false);
        CHECK_EQ(hr, S_OK);
        CHECK(info.mtypes.front().subtype == MEDIASUBTYPE_ASS);
    }
    {
        FakeContext ctx(1U);
        ctx.params[0U]->codec_type = AVMEDIA_TYPE_SUBTITLE;
        ctx.params[0U]->codec_id = AV_CODEC_ID_SSA;
        HRESULT hr{ E_FAIL };
        CLAVFStreamInfo info(ctx.fmt, ctx.streams[0U], "matroska", hr, false);
        CHECK_EQ(hr, S_OK);
        CHECK(info.mtypes.front().subtype == MEDIASUBTYPE_ASS);
    }
    {
        FakeContext ctx(1U);
        ctx.params[0U]->codec_type = AVMEDIA_TYPE_SUBTITLE;
        ctx.params[0U]->codec_id = AV_CODEC_ID_MOV_TEXT;
        ctx.params[0U]->codec_tag = MKTAG('t', 'x', '3', 'g');
        ctx.params[0U]->extradata = static_cast<std::uint8_t *>(av_mallocz(4U + AV_INPUT_BUFFER_PADDING_SIZE));
        ctx.params[0U]->extradata[0U] = 0x80;
        ctx.params[0U]->extradata_size = 4;
        HRESULT hr{ E_FAIL };
        CLAVFStreamInfo info(ctx.fmt, ctx.streams[0U], "mp4", hr, false);
        CHECK_EQ(hr, S_OK);
        CHECK(info.mtypes.front().subtype == MEDIASUBTYPE_UTF8);
        CHECK((ctx.streams[0U]->disposition & AV_DISPOSITION_FORCED) != 0);
    }
    {
        FakeContext ctx(1U);
        ctx.params[0U]->codec_type = AVMEDIA_TYPE_SUBTITLE;
        ctx.params[0U]->codec_id = AV_CODEC_ID_TEXT;
        HRESULT hr{ E_FAIL };
        CLAVFStreamInfo info(ctx.fmt, ctx.streams[0U], "matroska", hr, false);
        CHECK_EQ(hr, S_OK);
        CHECK(info.mtypes.front().subtype == MEDIASUBTYPE_UTF8);
    }
    {
        FakeContext ctx(1U);
        ctx.params[0U]->codec_type = AVMEDIA_TYPE_SUBTITLE;
        ctx.params[0U]->codec_id = AV_CODEC_ID_WEBVTT;
        HRESULT hr{ E_FAIL };
        CLAVFStreamInfo info(ctx.fmt, ctx.streams[0U], "matroska", hr, false);
        CHECK_EQ(hr, S_OK);
        CHECK(info.mtypes.front().subtype == MEDIASUBTYPE_WEBVTT);
    }
    {
        FakeContext ctx(1U);
        ctx.params[0U]->codec_type = AVMEDIA_TYPE_AUDIO;
        ctx.params[0U]->codec_id = AV_CODEC_ID_PCM_BLURAY;
        ctx.params[0U]->sample_rate = 48000;
        av_channel_layout_default(&ctx.params[0U]->ch_layout, 2);
        ctx.params[0U]->bits_per_coded_sample = 16;
        HRESULT hr{ E_FAIL };
        CLAVFStreamInfo info(ctx.fmt, ctx.streams[0U], "mpegts", hr, false);
        CHECK_EQ(hr, S_OK);
        bool sawBd{ false };
        bool sawHdmv{ false };
        for (const CMediaType &mt : info.mtypes)
        {
            sawBd = sawBd || (mt.subtype == MEDIASUBTYPE_BD_LPCM_AUDIO);
            sawHdmv = sawHdmv || (mt.subtype == MEDIASUBTYPE_HDMV_LPCM_AUDIO);
        }
        CHECK(sawBd);
        CHECK(sawHdmv);
    }
    {
        FakeContext ctx(1U);
        ctx.params[0U]->codec_type = AVMEDIA_TYPE_AUDIO;
        ctx.params[0U]->codec_id = AV_CODEC_ID_PCM_DVD;
        ctx.params[0U]->sample_rate = 48000;
        av_channel_layout_default(&ctx.params[0U]->ch_layout, 2);
        ctx.params[0U]->bits_per_coded_sample = 16;
        HRESULT hr{ E_FAIL };
        CLAVFStreamInfo info(ctx.fmt, ctx.streams[0U], "mpeg", hr, false);
        CHECK_EQ(hr, S_OK);
        bool sawDvd{ false };
        for (const CMediaType &mt : info.mtypes)
        {
            sawDvd = sawDvd || (mt.subtype == MEDIASUBTYPE_DVD_LPCM_AUDIO);
        }
        CHECK(sawDvd);
    }
    {
        FakeContext ctx(1U);
        ctx.params[0U]->codec_type = AVMEDIA_TYPE_VIDEO;
        ctx.params[0U]->codec_id = AV_CODEC_ID_MPEG4;
        ctx.params[0U]->width = 64;
        ctx.params[0U]->height = 48;
        HRESULT hr{ E_FAIL };
        CLAVFStreamInfo info(ctx.fmt, ctx.streams[0U], "mp4", hr, false);
        CHECK_EQ(hr, S_OK);
        CHECK(info.mtypes.front().formattype == FORMAT_MPEG2Video);
    }
    {
        FakeContext ctx(1U);
        ctx.params[0U]->codec_type = AVMEDIA_TYPE_VIDEO;
        ctx.params[0U]->codec_id = AV_CODEC_ID_HEVC;
        ctx.params[0U]->width = 1280;
        ctx.params[0U]->height = 720;
        const std::vector<BYTE> annex{ 0, 0, 0, 1, 0x40, 0x01, 0x0C, 0x01 };
        ctx.params[0U]->extradata = static_cast<std::uint8_t *>(av_mallocz(annex.size() + AV_INPUT_BUFFER_PADDING_SIZE));
        std::memcpy(ctx.params[0U]->extradata, annex.data(), annex.size());
        ctx.params[0U]->extradata_size = static_cast<int>(annex.size());
        HRESULT hr{ E_FAIL };
        CLAVFStreamInfo info(ctx.fmt, ctx.streams[0U], "mpegts", hr, false);
        CHECK_EQ(hr, S_OK);
        CHECK((info.mtypes.back().subtype == MEDIASUBTYPE_HEVC) || (info.mtypes.back().subtype == MEDIASUBTYPE_H265) ||
              (info.mtypes.front().subtype == MEDIASUBTYPE_HEVC) || (info.mtypes.front().subtype == MEDIASUBTYPE_H265));
    }
    {
        FakeContext ctx(1U);
        ctx.params[0U]->codec_type = AVMEDIA_TYPE_VIDEO;
        ctx.params[0U]->codec_id = AV_CODEC_ID_VC1;
        ctx.params[0U]->width = 720;
        ctx.params[0U]->height = 480;
        HRESULT hr{ E_FAIL };
        CLAVFStreamInfo info(ctx.fmt, ctx.streams[0U], "avi", hr, false);
        CHECK_EQ(hr, S_OK);
        CHECK(!info.mtypes.empty());
        CHECK(info.mtypes.front().formattype == FORMAT_VideoInfo);
    }
    {
        FakeContext ctx(1U);
        ctx.params[0U]->codec_type = AVMEDIA_TYPE_VIDEO;
        ctx.params[0U]->codec_id = AV_CODEC_ID_MPEG2VIDEO;
        ctx.params[0U]->width = 720;
        ctx.params[0U]->height = 480;
        HRESULT hr{ E_FAIL };
        CLAVFStreamInfo info(ctx.fmt, ctx.streams[0U], "avi", hr, false);
        CHECK_EQ(hr, S_OK);
        CHECK(info.mtypes.front().formattype == FORMAT_VideoInfo);
    }
    {
        FakeContext ctx(1U);
        ctx.params[0U]->codec_type = AVMEDIA_TYPE_VIDEO;
        ctx.params[0U]->codec_id = AV_CODEC_ID_MPEG2VIDEO;
        ctx.params[0U]->width = 720;
        ctx.params[0U]->height = 480;
        ctx.streams[0U]->sample_aspect_ratio = AVRational{ 16, 15 };
        ctx.params[0U]->sample_aspect_ratio = AVRational{ 16, 15 };
        HRESULT hr{ E_FAIL };
        CLAVFStreamInfo info(ctx.fmt, ctx.streams[0U], "avi", hr, false);
        CHECK_EQ(hr, S_OK);
        CHECK(info.mtypes.front().formattype == FORMAT_VideoInfo2);
    }
    {
        FakeContext ctx(1U);
        ctx.params[0U]->codec_type = AVMEDIA_TYPE_VIDEO;
        ctx.params[0U]->codec_id = AV_CODEC_ID_RAWVIDEO;
        ctx.params[0U]->width = 64;
        ctx.params[0U]->height = 48;
        ctx.params[0U]->format = AV_PIX_FMT_BGR24;
        HRESULT hr{ E_FAIL };
        CLAVFStreamInfo info(ctx.fmt, ctx.streams[0U], "avi", hr, false);
        CHECK_EQ(hr, S_OK);
        bool sawRgb{ false };
        bool sawLavRaw{ false };
        for (const CMediaType &mt : info.mtypes)
        {
            sawRgb = sawRgb || (mt.subtype == MEDIASUBTYPE_RGB24);
            if (mt.subtype == MEDIASUBTYPE_LAV_RAWVIDEO)
            {
                sawLavRaw = true;
                BITMAPINFOHEADER *bmi{ nullptr };
                videoFormatTypeHandler(mt.pbFormat, const_cast<GUID *>(&mt.formattype), &bmi, nullptr, nullptr, nullptr);
                CHECK(bmi != nullptr);
                if (bmi)
                {
                    const std::size_t hdrsize{ (mt.formattype == FORMAT_VideoInfo2) ? sizeof(VIDEOINFOHEADER2)
                                                                                    : sizeof(VIDEOINFOHEADER) };
                    CHECK(mt.cbFormat >= (hdrsize + sizeof(int)));
                    if (mt.cbFormat >= (hdrsize + sizeof(int)))
                    {
                        CHECK_EQ(*reinterpret_cast<const int *>(mt.pbFormat + hdrsize),
                                 static_cast<int>(AV_PIX_FMT_BGR24));
                    }
                }
            }
        }
        CHECK(sawRgb);
        CHECK(sawLavRaw);
    }
    {
        FakeContext ctx(1U);
        ctx.params[0U]->codec_type = AVMEDIA_TYPE_AUDIO;
        ctx.params[0U]->codec_id = AV_CODEC_ID_VORBIS;
        ctx.params[0U]->sample_rate = 44100;
        av_channel_layout_default(&ctx.params[0U]->ch_layout, 2);
        const auto extra{ laced_vorbis() };
        ctx.params[0U]->extradata = static_cast<std::uint8_t *>(av_mallocz(extra.size() + AV_INPUT_BUFFER_PADDING_SIZE));
        std::memcpy(ctx.params[0U]->extradata, extra.data(), extra.size());
        ctx.params[0U]->extradata_size = static_cast<int>(extra.size());
        HRESULT hr{ E_FAIL };
        CLAVFStreamInfo info(ctx.fmt, ctx.streams[0U], "avi", hr, false);
        CHECK_EQ(hr, S_OK);
        CHECK(!info.mtypes.empty());
    }
    {
        FakeContext ctx(1U);
        ctx.params[0U]->codec_type = AVMEDIA_TYPE_AUDIO;
        ctx.params[0U]->codec_id = AV_CODEC_ID_FLAC;
        ctx.params[0U]->sample_rate = 44100;
        ctx.params[0U]->bits_per_coded_sample = 16;
        ctx.params[0U]->bit_rate = 64000;
        av_channel_layout_default(&ctx.params[0U]->ch_layout, 2);
        HRESULT hr{ E_FAIL };
        CLAVFStreamInfo info(ctx.fmt, ctx.streams[0U], "flac", hr, false);
        CHECK_EQ(hr, S_OK);
        bool sawAlign{ false };
        bool sawAvg{ false };
        for (const CMediaType &mt : info.mtypes)
        {
            if (mt.formattype == FORMAT_WaveFormatEx)
            {
                const WAVEFORMATEX *wfex{ reinterpret_cast<const WAVEFORMATEX *>(mt.Format()) };
                if ((wfex != nullptr) && (wfex->nBlockAlign == 1))
                {
                    sawAlign = true;
                    sawAvg = sawAvg || (wfex->nAvgBytesPerSec == ((44100U * 2U * 16U) >> 3));
                    CHECK(wfex->nAvgBytesPerSec != 8000U);
                }
            }
        }
        CHECK(sawAlign);
        CHECK(sawAvg);
    }
    {
        FakeContext ctx(1U);
        ctx.params[0U]->codec_type = AVMEDIA_TYPE_AUDIO;
        ctx.params[0U]->codec_id = AV_CODEC_ID_AC3;
        ctx.params[0U]->sample_rate = 48000;
        av_channel_layout_default(&ctx.params[0U]->ch_layout, 2);
        HRESULT hr{ E_FAIL };
        CLAVFStreamInfo info(ctx.fmt, ctx.streams[0U], "mpegts", hr, false);
        CHECK_EQ(hr, S_OK);
        bool sawAc3{ false };
        for (const CMediaType &mt : info.mtypes)
        {
            sawAc3 = sawAc3 || (mt.subtype == MEDIASUBTYPE_DOLBY_AC3);
        }
        CHECK(sawAc3);
    }
    {
        FakeContext ctx(1U);
        ctx.params[0U]->codec_type = AVMEDIA_TYPE_AUDIO;
        ctx.params[0U]->codec_id = AV_CODEC_ID_MP3;
        ctx.params[0U]->sample_rate = 44100;
        av_channel_layout_default(&ctx.params[0U]->ch_layout, 2);
        HRESULT hr{ E_FAIL };
        CLAVFStreamInfo info(ctx.fmt, ctx.streams[0U], "mp3", hr, false);
        CHECK_EQ(hr, S_OK);
        bool sawMp3{ false };
        for (const CMediaType &mt : info.mtypes)
        {
            sawMp3 = sawMp3 || (mt.subtype == MEDIASUBTYPE_MP3);
        }
        CHECK(sawMp3);
    }
}

LAV_TEST(formats, leftover_extradata_and_builders)
{
    std::vector<BYTE> vih2_extra(sizeof(VIDEOINFOHEADER2) + 3U, 0);
    vih2_extra[sizeof(VIDEOINFOHEADER2)] = 4;
    vih2_extra[sizeof(VIDEOINFOHEADER2) + 1U] = 5;
    vih2_extra[sizeof(VIDEOINFOHEADER2) + 2U] = 6;
    BYTE extra[8U]{};
    std::size_t extra_len{ 0U };
    getExtraData(vih2_extra.data(), &FORMAT_VideoInfo2, vih2_extra.size(), extra, &extra_len);
    CHECK_EQ(extra_len, 3U);
    CHECK_EQ(extra[0U], 4);

    std::vector<BYTE> mp1buf(sizeof(MPEG1VIDEOINFO) + 3U, 0);
    MPEG1VIDEOINFO *mp1{ reinterpret_cast<MPEG1VIDEOINFO *>(mp1buf.data()) };
    mp1->cbSequenceHeader = 3;
    mp1->bSequenceHeader[0U] = 7;
    mp1->bSequenceHeader[1U] = 8;
    mp1->bSequenceHeader[2U] = 9;
    getExtraData(mp1buf.data(), &FORMAT_MPEGVideo, mp1buf.size(), extra, &extra_len);
    CHECK_EQ(extra_len, 3U);
    CHECK_EQ(extra[2U], 9);

    BYTE lace[8U]{};
    CHECK_EQ(lav_xiphlacing(lace, 765), 4U);
    CHECK_EQ(lace[0U], 255);
    CHECK_EQ(lace[1U], 255);
    CHECK_EQ(lace[2U], 255);
    CHECK_EQ(lace[3U], 0);

    VIDEOINFOHEADER2 vih2{};
    vih2.AvgTimePerFrame = 333333;
    vih2.dwPictAspectRatioX = 16;
    vih2.dwPictAspectRatioY = 9;
    CMediaType mt;
    mt.majortype = MEDIATYPE_Video;
    mt.subtype = MEDIASUBTYPE_YUY2;
    mt.formattype = FORMAT_VideoInfo2;
    mt.SetFormat(reinterpret_cast<BYTE *>(&vih2), sizeof(vih2));
    BITMAPINFOHEADER *bmi{ nullptr };
    REFERENCE_TIME avg{ 0 };
    DWORD ax{ 0U };
    DWORD ay{ 0U };
    videoFormatTypeHandler(mt, &bmi, &avg, &ax, &ay);
    CHECK_EQ(ax, 16U);
    CHECK_EQ(ay, 9U);

    MPEG2VIDEOINFO mp2{};
    mp2.hdr.AvgTimePerFrame = 400000;
    mp2.hdr.dwPictAspectRatioX = 4;
    mp2.hdr.dwPictAspectRatioY = 3;
    videoFormatTypeHandler(reinterpret_cast<BYTE *>(&mp2), &FORMAT_MPEG2Video, &bmi, &avg, &ax, &ay);
    CHECK_EQ(ax, 4U);
    CHECK_EQ(ay, 3U);

    WAVEFORMATEXTENSIBLE wfex{};
    wfex.Format.nSamplesPerSec = 48000;
    wfex.Format.nChannels = 2;
    wfex.Format.wBitsPerSample = 16;
    wfex.Format.nBlockAlign = 4;
    wfex.Format.wFormatTag = WAVE_FORMAT_EXTENSIBLE;
    wfex.Format.cbSize = 20;
    wfex.dwChannelMask = 3;
    DWORD samples{ 0U };
    WORD ch{ 0U };
    WORD bits{ 0U };
    WORD align{ 0U };
    DWORD bps{ 0U };
    DWORD mask{ 99U };
    audioFormatTypeHandler(reinterpret_cast<BYTE *>(&wfex), &FORMAT_WaveFormatEx, &samples, &ch, &bits, &align, &bps, &mask);
    CHECK_EQ(mask, 0U);

    FakeStream stream;
    stream.set_video(AV_CODEC_ID_RAWVIDEO, 1280, 720);
    stream.par->field_order = AV_FIELD_TT;
    ULONG size{ 0U };
    VIDEOINFOHEADER2 *vih2p{ g_VideoHelper.CreateVIH2(&stream.stream, &size, "avi") };
    CHECK(vih2p != nullptr);
    if (vih2p)
    {
        CHECK(vih2p->dwInterlaceFlags & AMINTERLACE_Field1First);
        CoTaskMemFree(vih2p);
    }

    stream.par->codec_id = AV_CODEC_ID_H264;
    stream.stream.r_frame_rate = AVRational{ 25, 1 };
    stream.par->framerate = AVRational{ 50, 1 };
    VIDEOINFOHEADER *vih{ g_VideoHelper.CreateVIH(&stream.stream, &size, "mp4") };
    CHECK(vih != nullptr);
    if (vih)
    {
        CHECK_EQ(vih->AvgTimePerFrame, 200000);
        CoTaskMemFree(vih);
    }

    stream.set_audio(AV_CODEC_ID_PCM_S16LE, 6, 48000);
    av_channel_layout_from_mask(&stream.par->ch_layout, AV_CH_LAYOUT_5POINT1);
    stream.par->format = AV_SAMPLE_FMT_S16;
    ULONG samplesize{ 0U };
    WAVEFORMATEXTENSIBLE *pcm{ g_AudioHelper.CreateWFMTEX_RAW_PCM(&stream.stream, &size, MEDIASUBTYPE_PCM, &samplesize) };
    CHECK(pcm != nullptr);
    if (pcm)
    {
        CHECK_EQ(pcm->Format.nChannels, 6);
        CHECK_EQ(pcm->dwChannelMask, static_cast<DWORD>(AV_CH_LAYOUT_5POINT1));
        CoTaskMemFree(pcm);
    }

    av_channel_layout_uninit(&stream.par->ch_layout);
    stream.par->ch_layout.order = AV_CHANNEL_ORDER_UNSPEC;
    stream.par->ch_layout.nb_channels = 6;
    pcm = g_AudioHelper.CreateWFMTEX_RAW_PCM(&stream.stream, &size, MEDIASUBTYPE_PCM, &samplesize);
    CHECK(pcm != nullptr);
    if (pcm)
    {
        CHECK_EQ(pcm->Format.nChannels, 6);
        AVChannelLayout fallback{};
        av_channel_layout_default(&fallback, 6);
        CHECK_EQ(pcm->dwChannelMask, static_cast<DWORD>(fallback.u.mask));
        av_channel_layout_uninit(&fallback);
        CoTaskMemFree(pcm);
    }

    stream.set_audio(AV_CODEC_ID_PCM_S16LE_PLANAR, 2, 48000);
    stream.par->format = AV_SAMPLE_FMT_S16P;
    pcm = g_AudioHelper.CreateWFMTEX_RAW_PCM(&stream.stream, &size, MEDIASUBTYPE_PCM, &samplesize);
    CHECK(pcm != nullptr);
    if (pcm)
    {
        CoTaskMemFree(pcm);
    }
    WAVEFORMATEXFFMPEG *pcmFf{ g_AudioHelper.CreateWFMTEX_RAW_PCM_FF(&stream.stream, &size, MEDIASUBTYPE_PCM, &samplesize) };
    CHECK(pcmFf != nullptr);
    if (pcmFf)
    {
        CHECK_EQ(pcmFf->nCodecId, static_cast<unsigned>(AV_CODEC_ID_PCM_S16LE_PLANAR));
        CoTaskMemFree(pcmFf);
    }

    FakeStream vc1Pad;
    vc1Pad.set_video(AV_CODEC_ID_VC1, 1280, 720);
    const BYTE markerExtra[]{ 0x00, 0x00, 0x01, 0x0F, 0x11, 0x22 };
    vc1Pad.set_extradata(markerExtra, sizeof(markerExtra));
    VIDEOINFOHEADER2 *vihPad{ g_VideoHelper.CreateVIH2(&vc1Pad.stream, &size, "mkv") };
    CHECK(vihPad != nullptr);
    if (vihPad)
    {
        CHECK_EQ(size, static_cast<ULONG>(sizeof(VIDEOINFOHEADER2) + sizeof(markerExtra) + 1U));
        const BYTE *padExtra{ reinterpret_cast<const BYTE *>(vihPad) + sizeof(VIDEOINFOHEADER2) };
        CHECK_EQ(padExtra[0U], 0);
        CHECK_EQ(padExtra[1U], 0x00);
        CHECK_EQ(padExtra[4U], 0x0F);
        CoTaskMemFree(vihPad);
    }

    FakeStream vc1Shift;
    vc1Shift.set_video(AV_CODEC_ID_VC1, 1280, 720);
    const BYTE shiftedExtra[]{ 0xAA, 0xBB, 0x00, 0x00, 0x01, 0x0F };
    vc1Shift.set_extradata(shiftedExtra, sizeof(shiftedExtra));
    VIDEOINFOHEADER2 *vihShift{ g_VideoHelper.CreateVIH2(&vc1Shift.stream, &size, "mkv") };
    CHECK(vihShift != nullptr);
    if (vihShift)
    {
        CHECK_EQ(size, static_cast<ULONG>(sizeof(VIDEOINFOHEADER2) + sizeof(shiftedExtra)));
        CoTaskMemFree(vihShift);
    }

    FakeStream vc1Offset1;
    vc1Offset1.set_video(AV_CODEC_ID_VC1, 1280, 720);
    const BYTE offset1Extra[]{ 0xAA, 0x00, 0x00, 0x01, 0x0F };
    vc1Offset1.set_extradata(offset1Extra, sizeof(offset1Extra));
    VIDEOINFOHEADER2 *vihOffset1{ g_VideoHelper.CreateVIH2(&vc1Offset1.stream, &size, "mkv") };
    CHECK(vihOffset1 != nullptr);
    if (vihOffset1)
    {
        CHECK_EQ(size, static_cast<ULONG>(sizeof(VIDEOINFOHEADER2) + sizeof(offset1Extra)));
        const BYTE *offset1Out{ reinterpret_cast<const BYTE *>(vihOffset1) + sizeof(VIDEOINFOHEADER2) };
        CHECK_EQ(offset1Out[0U], 0xAA);
        CHECK_EQ(offset1Out[1U], 0x00);
        CHECK_EQ(offset1Out[4U], 0x0F);
        CoTaskMemFree(vihOffset1);
    }

    MPEG2VIDEOINFO clamp{};
    clamp.cbSequenceHeader = 8;
    const std::size_t seqOff{ FIELD_OFFSET(MPEG2VIDEOINFO, dwSequenceHeader) };
    std::vector<BYTE> clampBuf(seqOff + 2U, 0);
    std::memcpy(clampBuf.data(), &clamp, seqOff);
    clampBuf[seqOff] = 0x11;
    clampBuf[seqOff + 1U] = 0x22;
    BYTE clampExtra[8U]{};
    std::size_t clampLen{ 0U };
    getExtraData(clampBuf.data(), &FORMAT_MPEG2Video, clampBuf.size(), clampExtra, &clampLen);
    CHECK_EQ(clampLen, 2U);
    CHECK_EQ(clampExtra[0U], 0x11);
    CHECK_EQ(clampExtra[1U], 0x22);

    MPEG1VIDEOINFO clamp1{};
    clamp1.cbSequenceHeader = 8;
    const std::size_t seqOff1{ FIELD_OFFSET(MPEG1VIDEOINFO, bSequenceHeader) };
    std::vector<BYTE> clampBuf1(seqOff1 + 2U, 0);
    std::memcpy(clampBuf1.data(), &clamp1, seqOff1);
    clampBuf1[seqOff1] = 0x33;
    clampBuf1[seqOff1 + 1U] = 0x44;
    getExtraData(clampBuf1.data(), &FORMAT_MPEGVideo, clampBuf1.size(), clampExtra, &clampLen);
    CHECK_EQ(clampLen, 2U);
    CHECK_EQ(clampExtra[0U], 0x33);
    CHECK_EQ(clampExtra[1U], 0x44);

    FakeStream bottom;
    bottom.set_video(AV_CODEC_ID_RAWVIDEO, 1280, 720);
    bottom.par->field_order = AV_FIELD_BB;
    VIDEOINFOHEADER2 *vihBottom{ g_VideoHelper.CreateVIH2(&bottom.stream, &size, "avi") };
    CHECK(vihBottom != nullptr);
    if (vihBottom)
    {
        CHECK(vihBottom->dwInterlaceFlags & AMINTERLACE_IsInterlaced);
        CHECK_EQ(vihBottom->dwInterlaceFlags & AMINTERLACE_Field1First, 0U);
        CoTaskMemFree(vihBottom);
    }

    FakeStream v210;
    v210.set_video(AV_CODEC_ID_V210, 1280, 720);
    v210.par->field_order = AV_FIELD_TT;
    VIDEOINFOHEADER2 *vih210{ g_VideoHelper.CreateVIH2(&v210.stream, &size, "avi") };
    CHECK(vih210 != nullptr);
    if (vih210)
    {
        CHECK(vih210->dwInterlaceFlags & AMINTERLACE_Field1First);
        CoTaskMemFree(vih210);
    }

    FakeStream stereoPcm;
    stereoPcm.set_audio(AV_CODEC_ID_PCM_S16LE, 2, 48000);
    stereoPcm.par->format = AV_SAMPLE_FMT_S16;
    ULONG stereoSize{ 0U };
    ULONG stereoSamples{ 0U };
    WAVEFORMATEXTENSIBLE *stereo{
        g_AudioHelper.CreateWFMTEX_RAW_PCM(&stereoPcm.stream, &stereoSize, MEDIASUBTYPE_PCM, &stereoSamples) };
    CHECK(stereo != nullptr);
    CHECK_EQ(stereoSize, static_cast<ULONG>(sizeof(WAVEFORMATEX)));
    CHECK_EQ(stereo->Format.wFormatTag, static_cast<WORD>(WAVE_FORMAT_PCM));
    CoTaskMemFree(stereo);

    FakeStream mismatch;
    mismatch.set_audio(AV_CODEC_ID_PCM_S16LE, 6, 48000);
    av_channel_layout_from_mask(&mismatch.par->ch_layout, AV_CH_LAYOUT_STEREO);
    mismatch.par->ch_layout.nb_channels = 6;
    mismatch.par->format = AV_SAMPLE_FMT_S16;
    WAVEFORMATEXTENSIBLE *cleared{
        g_AudioHelper.CreateWFMTEX_RAW_PCM(&mismatch.stream, &size, MEDIASUBTYPE_PCM, &samplesize) };
    CHECK(cleared != nullptr);
    if (cleared)
    {
        CHECK_EQ(cleared->dwChannelMask, 0U);
        CoTaskMemFree(cleared);
    }

    FakeStream lpcmStereo;
    lpcmStereo.set_audio(AV_CODEC_ID_PCM_S16BE, 2, 48000);
    av_channel_layout_from_mask(&lpcmStereo.par->ch_layout, AV_CH_LAYOUT_STEREO);
    WAVEFORMATEX_HDMV_LPCM *lpcmSt{ g_AudioHelper.CreateWVFMTEX_LPCM(&lpcmStereo.stream, &size) };
    CHECK(lpcmSt != nullptr);
    if (lpcmSt)
    {
        CHECK_EQ(lpcmSt->channel_conf, 3);
        CoTaskMemFree(lpcmSt);
    }

    FakeStream mp2zero;
    mp2zero.set_audio(AV_CODEC_ID_MP2, 2, 0);
    mp2zero.par->bit_rate = 192000;
    MPEG1WAVEFORMAT *mp2z{ g_AudioHelper.CreateMP1WVFMT(&mp2zero.stream, &size) };
    CHECK(mp2z != nullptr);
    if (mp2z)
    {
        CHECK_EQ(mp2z->wfx.nSamplesPerSec, 48000U);
        CHECK_EQ(mp2z->wfx.nBlockAlign, 576);
        CoTaskMemFree(mp2z);
    }

    unsigned aviTag{ 0U };
    CMediaType aviMpeg4{ g_VideoHelper.initVideoType(AV_CODEC_ID_MPEG4, aviTag, "avi") };
    CHECK(aviMpeg4.formattype == FORMAT_VideoInfo2);

    unsigned wmva{ static_cast<unsigned>(MKTAG('W', 'M', 'V', 'A')) };
    CMediaType vc1Wmva{ g_VideoHelper.initVideoType(AV_CODEC_ID_VC1, wmva, "avi") };
    CHECK_EQ(wmva, static_cast<unsigned>(MKTAG('W', 'M', 'V', 'A')));
    CHECK(vc1Wmva.subtype == FOURCCMap(MKTAG('W', 'M', 'V', 'A')));

    FakeStream sar;
    sar.set_video(AV_CODEC_ID_MPEG2VIDEO, 720, 480);
    sar.stream.sample_aspect_ratio = AVRational{ 0, 1 };
    sar.par->sample_aspect_ratio = AVRational{ 4, 3 };
    VIDEOINFOHEADER2 *sarVih{ g_VideoHelper.CreateVIH2(&sar.stream, &size, "avi") };
    CHECK(sarVih != nullptr);
    if (sarVih)
    {
        CHECK_EQ(sarVih->dwPictAspectRatioX, 2U);
        CHECK_EQ(sarVih->dwPictAspectRatioY, 1U);
        CoTaskMemFree(sarVih);
    }

    FakeContext extCtx(1U);
    extCtx.params[0U]->codec_type = AVMEDIA_TYPE_AUDIO;
    extCtx.params[0U]->codec_id = AV_CODEC_ID_PCM_S16LE;
    extCtx.params[0U]->codec_tag = WAVE_FORMAT_EXTENSIBLE;
    extCtx.params[0U]->sample_rate = 48000;
    extCtx.params[0U]->format = AV_SAMPLE_FMT_S16;
    av_channel_layout_default(&extCtx.params[0U]->ch_layout, 2);
    std::vector<BYTE> extExtra(sizeof(WAVEFORMATEXTENSIBLE), 0);
    WAVEFORMATEXTENSIBLE *extHead{ reinterpret_cast<WAVEFORMATEXTENSIBLE *>(extExtra.data()) };
    extHead->Format.wFormatTag = WAVE_FORMAT_EXTENSIBLE;
    extHead->Format.nChannels = 2;
    extHead->Format.nSamplesPerSec = 48000;
    extHead->Format.wBitsPerSample = 16;
    extHead->Format.nBlockAlign = 4;
    extHead->Format.nAvgBytesPerSec = 192000;
    extHead->Format.cbSize = 22;
    extHead->Samples.wValidBitsPerSample = 16;
    extHead->dwChannelMask = SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT;
    extHead->SubFormat = KSDATAFORMAT_SUBTYPE_PCM;
    extCtx.params[0U]->extradata = static_cast<std::uint8_t *>(av_mallocz(extExtra.size() + AV_INPUT_BUFFER_PADDING_SIZE));
    std::memcpy(extCtx.params[0U]->extradata, extExtra.data(), extExtra.size());
    extCtx.params[0U]->extradata_size = static_cast<int>(extExtra.size());
    HRESULT extHr{ S_OK };
    CLAVFStreamInfo extInfo(extCtx.fmt, extCtx.streams[0U], "wav", extHr, false);
    CHECK(SUCCEEDED(extHr));
    CHECK(!extInfo.mtypes.empty());
    if (!extInfo.mtypes.empty())
    {
        CHECK(extInfo.mtypes.front().subtype == MEDIASUBTYPE_PCM);
    }
    av_freep(&extCtx.params[0U]->extradata);
}

LAV_TEST(formats, remaining_streaminfo_tags)
{
    {
        FakeContext ctx(1U);
        ctx.params[0U]->codec_type = AVMEDIA_TYPE_VIDEO;
        ctx.params[0U]->codec_id = AV_CODEC_ID_VC1;
        ctx.params[0U]->codec_tag = MKTAG('W', 'M', 'V', 'A');
        ctx.params[0U]->width = 720;
        ctx.params[0U]->height = 480;
        const BYTE extra[8U]{ 0x00, 0x00, 0x01, 0x0F, 0x00, 0x00, 0x00, 0x00 };
        ctx.params[0U]->extradata = static_cast<std::uint8_t *>(av_mallocz(sizeof(extra) + AV_INPUT_BUFFER_PADDING_SIZE));
        std::memcpy(ctx.params[0U]->extradata, extra, sizeof(extra));
        ctx.params[0U]->extradata_size = static_cast<int>(sizeof(extra));
        HRESULT hr{ E_FAIL };
        CLAVFStreamInfo info(ctx.fmt, ctx.streams[0U], "mpegts", hr, false);
        CHECK_EQ(hr, S_OK);
        bool sawWmva{ false };
        bool sawWvc1{ false };
        for (const CMediaType &mt : info.mtypes)
        {
            sawWmva = sawWmva || (mt.subtype == MEDIASUBTYPE_WMVA);
            sawWvc1 = sawWvc1 || (mt.subtype == MEDIASUBTYPE_WVC1);
        }
        CHECK(sawWmva);
        CHECK(sawWvc1);
        av_freep(&ctx.params[0U]->extradata);
    }
    {
        FakeContext ctx(1U);
        ctx.params[0U]->codec_type = AVMEDIA_TYPE_VIDEO;
        ctx.params[0U]->codec_id = AV_CODEC_ID_VC1;
        ctx.params[0U]->width = 720;
        ctx.params[0U]->height = 480;
        const BYTE extra[8U]{ 0x00, 0x00, 0x01, 0x0F, 0x11, 0x22, 0x33, 0x44 };
        ctx.params[0U]->extradata = static_cast<std::uint8_t *>(av_mallocz(sizeof(extra) + AV_INPUT_BUFFER_PADDING_SIZE));
        std::memcpy(ctx.params[0U]->extradata, extra, sizeof(extra));
        ctx.params[0U]->extradata_size = static_cast<int>(sizeof(extra));
        HRESULT hr{ E_FAIL };
        CLAVFStreamInfo info(ctx.fmt, ctx.streams[0U], "mpegts", hr, false);
        CHECK_EQ(hr, S_OK);
        bool sawCyber{ false };
        bool sawArc{ false };
        bool sawWvc1{ false };
        for (const CMediaType &mt : info.mtypes)
        {
            sawCyber = sawCyber || (mt.subtype == MEDIASUBTYPE_WVC1_CYBERLINK);
            sawArc = sawArc || (mt.subtype == MEDIASUBTYPE_WVC1_ARCSOFT);
            sawWvc1 = sawWvc1 || (mt.subtype == MEDIASUBTYPE_WVC1);
        }
        CHECK(sawWvc1);
        CHECK(sawCyber);
        CHECK(sawArc);
        av_freep(&ctx.params[0U]->extradata);
    }
    {
        FakeContext ctx(1U);
        ctx.params[0U]->codec_type = AVMEDIA_TYPE_VIDEO;
        ctx.params[0U]->codec_id = AV_CODEC_ID_VC1;
        ctx.params[0U]->width = 720;
        ctx.params[0U]->height = 480;
        const BYTE extra[8U]{ 0x01, 0x00, 0x00, 0x0F, 0x11, 0x22, 0x33, 0x44 };
        ctx.params[0U]->extradata = static_cast<std::uint8_t *>(av_mallocz(sizeof(extra) + AV_INPUT_BUFFER_PADDING_SIZE));
        std::memcpy(ctx.params[0U]->extradata, extra, sizeof(extra));
        ctx.params[0U]->extradata_size = static_cast<int>(sizeof(extra));
        HRESULT hr{ E_FAIL };
        CLAVFStreamInfo info(ctx.fmt, ctx.streams[0U], "mpegts", hr, false);
        CHECK_EQ(hr, S_OK);
        bool sawCyber{ false };
        bool sawArc{ false };
        bool sawWvc1{ false };
        for (const CMediaType &mt : info.mtypes)
        {
            sawCyber = sawCyber || (mt.subtype == MEDIASUBTYPE_WVC1_CYBERLINK);
            sawArc = sawArc || (mt.subtype == MEDIASUBTYPE_WVC1_ARCSOFT);
            sawWvc1 = sawWvc1 || (mt.subtype == MEDIASUBTYPE_WVC1);
        }
        CHECK(sawWvc1);
        CHECK(!sawCyber);
        CHECK(!sawArc);
        av_freep(&ctx.params[0U]->extradata);
    }
    {
        FakeContext ctx(1U);
        ctx.params[0U]->codec_type = AVMEDIA_TYPE_VIDEO;
        ctx.params[0U]->codec_id = AV_CODEC_ID_RAWVIDEO;
        ctx.params[0U]->width = 64;
        ctx.params[0U]->height = 48;
        ctx.params[0U]->format = AV_PIX_FMT_NONE;
        ctx.params[0U]->codec_tag = MKTAG('B', 'G', 'R', 'A');
        HRESULT hr{ E_FAIL };
        CLAVFStreamInfo info(ctx.fmt, ctx.streams[0U], "avi", hr, false);
        CHECK_EQ(hr, S_OK);
        bool sawArgb{ false };
        for (const CMediaType &mt : info.mtypes)
        {
            sawArgb = sawArgb || (mt.subtype == MEDIASUBTYPE_ARGB32) || (mt.subtype == MEDIASUBTYPE_RGB32);
            if ((mt.formattype == FORMAT_VideoInfo) || (mt.formattype == FORMAT_VideoInfo2))
            {
                BITMAPINFOHEADER *bmi{ nullptr };
                videoFormatTypeHandler(mt.pbFormat, const_cast<GUID *>(&mt.formattype), &bmi, nullptr, nullptr, nullptr);
                if (bmi)
                {
                    CHECK(bmi->biHeight < 0);
                }
            }
        }
        CHECK(sawArgb);
    }
    {
        FakeContext ctx(1U);
        ctx.params[0U]->codec_type = AVMEDIA_TYPE_VIDEO;
        ctx.params[0U]->codec_id = AV_CODEC_ID_H264;
        ctx.params[0U]->width = 64;
        ctx.params[0U]->height = 64;
        const auto extra{ avcc() };
        ctx.params[0U]->extradata = static_cast<std::uint8_t *>(av_mallocz(extra.size() + AV_INPUT_BUFFER_PADDING_SIZE));
        std::memcpy(ctx.params[0U]->extradata, extra.data(), extra.size());
        ctx.params[0U]->extradata_size = static_cast<int>(extra.size());
        HRESULT hr{ E_FAIL };
        CLAVFStreamInfo info(ctx.fmt, ctx.streams[0U], "avi", hr, false);
        CHECK_EQ(hr, S_OK);
        CHECK(!info.mtypes.empty());
        CHECK(info.mtypes.front().subtype == MEDIASUBTYPE_AVC1);
        av_freep(&ctx.params[0U]->extradata);
    }
    {
        FakeContext ctx(1U);
        ctx.params[0U]->codec_type = AVMEDIA_TYPE_VIDEO;
        ctx.params[0U]->codec_id = AV_CODEC_ID_H264;
        ctx.params[0U]->width = 64;
        ctx.params[0U]->height = 64;
        const auto extra{ annexb_h264() };
        ctx.params[0U]->extradata = static_cast<std::uint8_t *>(av_mallocz(extra.size() + AV_INPUT_BUFFER_PADDING_SIZE));
        std::memcpy(ctx.params[0U]->extradata, extra.data(), extra.size());
        ctx.params[0U]->extradata_size = static_cast<int>(extra.size());
        HRESULT hr{ E_FAIL };
        CLAVFStreamInfo info(ctx.fmt, ctx.streams[0U], "avi", hr, false);
        CHECK_EQ(hr, S_OK);
        bool sawH264{ false };
        for (const CMediaType &mt : info.mtypes)
        {
            sawH264 = sawH264 || (mt.subtype == MEDIASUBTYPE_H264);
        }
        CHECK(sawH264);
        av_freep(&ctx.params[0U]->extradata);
    }
    {
        FakeContext ctx(1U);
        ctx.params[0U]->codec_type = AVMEDIA_TYPE_VIDEO;
        ctx.params[0U]->codec_id = AV_CODEC_ID_H264;
        ctx.params[0U]->codec_tag = MKTAG('A', 'V', 'C', '1');
        ctx.params[0U]->width = 64;
        ctx.params[0U]->height = 64;
        const std::vector<BYTE> extra{ 0x00, 0x00, 0x00, 0x04, 0x67, 0x42, 0x00, 0x1E, 0x00, 0x00, 0x00, 0x04, 0x68,
                                       0xCE, 0x3C, 0x80 };
        ctx.params[0U]->extradata = static_cast<std::uint8_t *>(av_mallocz(extra.size() + AV_INPUT_BUFFER_PADDING_SIZE));
        std::memcpy(ctx.params[0U]->extradata, extra.data(), extra.size());
        ctx.params[0U]->extradata_size = static_cast<int>(extra.size());
        HRESULT hr{ E_FAIL };
        CLAVFStreamInfo info(ctx.fmt, ctx.streams[0U], "avi", hr, false);
        CHECK_EQ(hr, S_OK);
        CHECK(!info.mtypes.empty());
        CHECK(info.mtypes.front().subtype == MEDIASUBTYPE_AVC1);
        av_freep(&ctx.params[0U]->extradata);
    }
    {
        FakeContext ctx(1U);
        ctx.params[0U]->codec_type = AVMEDIA_TYPE_VIDEO;
        ctx.params[0U]->codec_id = AV_CODEC_ID_H264;
        ctx.params[0U]->width = 1920;
        ctx.params[0U]->height = 1080;
        const std::vector<BYTE> avc{ avcc() };
        std::vector<BYTE> extra{ avc };
        const std::uint32_t atomSize{ static_cast<std::uint32_t>(4U + avc.size()) };
        extra.push_back(static_cast<BYTE>((atomSize >> 24) & 0xFFU));
        extra.push_back(static_cast<BYTE>((atomSize >> 16) & 0xFFU));
        extra.push_back(static_cast<BYTE>((atomSize >> 8) & 0xFFU));
        extra.push_back(static_cast<BYTE>(atomSize & 0xFFU));
        extra.insert(extra.end(), { 'm', 'v', 'c', 'C' });
        extra.insert(extra.end(), avc.begin(), avc.end());
        ctx.params[0U]->extradata = static_cast<std::uint8_t *>(av_mallocz(extra.size() + AV_INPUT_BUFFER_PADDING_SIZE));
        std::memcpy(ctx.params[0U]->extradata, extra.data(), extra.size());
        ctx.params[0U]->extradata_size = static_cast<int>(extra.size());
        HRESULT hr{ E_FAIL };
        CLAVFStreamInfo info(ctx.fmt, ctx.streams[0U], "mp4", hr, false);
        CHECK_EQ(hr, S_OK);
        bool sawMvc1{ false };
        for (const CMediaType &mt : info.mtypes)
        {
            sawMvc1 = sawMvc1 || (mt.subtype == MEDIASUBTYPE_MVC1);
        }
        CHECK(sawMvc1);
        av_freep(&ctx.params[0U]->extradata);
    }
    {
        FakeContext ctx(1U);
        ctx.params[0U]->codec_type = AVMEDIA_TYPE_VIDEO;
        ctx.params[0U]->codec_id = AV_CODEC_ID_MPEG4;
        ctx.params[0U]->width = 64;
        ctx.params[0U]->height = 48;
        av_dict_set(&ctx.streams[0U]->metadata, "mkv-codec-id", "V_MS/VFW/FOURCC", 0);
        HRESULT hr{ E_FAIL };
        CLAVFStreamInfo info(ctx.fmt, ctx.streams[0U], "matroska", hr, false);
        CHECK_EQ(hr, S_OK);
        CHECK(!info.mtypes.empty());
        CHECK(info.mtypes.front().formattype != FORMAT_MPEG2Video);
    }
    {
        FakeContext ctx(1U);
        ctx.params[0U]->codec_type = AVMEDIA_TYPE_AUDIO;
        ctx.params[0U]->codec_id = AV_CODEC_ID_PCM_F32LE;
        ctx.params[0U]->sample_rate = 48000;
        av_channel_layout_default(&ctx.params[0U]->ch_layout, 2);
        HRESULT hr{ E_FAIL };
        CLAVFStreamInfo info(ctx.fmt, ctx.streams[0U], "wav", hr, false);
        CHECK_EQ(hr, S_OK);
        bool sawFloat{ false };
        for (const CMediaType &mt : info.mtypes)
        {
            sawFloat = sawFloat || (mt.subtype == MEDIASUBTYPE_IEEE_FLOAT);
        }
        CHECK(sawFloat);
    }
    {
        FakeContext ctx(1U);
        ctx.params[0U]->codec_type = AVMEDIA_TYPE_AUDIO;
        ctx.params[0U]->codec_id = AV_CODEC_ID_AAC;
        ctx.params[0U]->sample_rate = 48000;
        ctx.params[0U]->bit_rate = 0;
        av_channel_layout_default(&ctx.params[0U]->ch_layout, 2);
        av_dict_set(&ctx.streams[0U]->metadata, "variant_bitrate", "16000", 0);
        HRESULT hr{ E_FAIL };
        CLAVFStreamInfo info(ctx.fmt, ctx.streams[0U], "mpegts", hr, false);
        CHECK_EQ(hr, S_OK);
        CHECK(!info.mtypes.empty());
        if (!info.mtypes.empty() && info.mtypes.front().pbFormat)
        {
            const WAVEFORMATEX *wfex{ reinterpret_cast<const WAVEFORMATEX *>(info.mtypes.front().pbFormat) };
            CHECK_EQ(wfex->nAvgBytesPerSec, 2000U);
        }
    }
    {
        FakeContext ctx(1U);
        ctx.params[0U]->codec_type = AVMEDIA_TYPE_VIDEO;
        ctx.params[0U]->codec_id = AV_CODEC_ID_RAWVIDEO;
        ctx.params[0U]->width = 64;
        ctx.params[0U]->height = 48;
        ctx.params[0U]->format = AV_PIX_FMT_YUV420P;
        ctx.params[0U]->field_order = AV_FIELD_TT;
        HRESULT hr{ E_FAIL };
        CLAVFStreamInfo info(ctx.fmt, ctx.streams[0U], "avi", hr, false);
        CHECK_EQ(hr, S_OK);
        CHECK(!info.mtypes.empty());
        CHECK(info.mtypes.front().formattype == FORMAT_VideoInfo2);
    }
    {
        FakeContext ctx(1U);
        ctx.params[0U]->codec_type = AVMEDIA_TYPE_AUDIO;
        ctx.params[0U]->codec_id = AV_CODEC_ID_AC3;
        ctx.params[0U]->sample_rate = 48000;
        ctx.params[0U]->block_align = 1536;
        av_channel_layout_default(&ctx.params[0U]->ch_layout, 2);
        HRESULT hr{ E_FAIL };
        CLAVFStreamInfo info(ctx.fmt, ctx.streams[0U], "mpegts", hr, false);
        CHECK_EQ(hr, S_OK);
        CHECK(!info.mtypes.empty());
        if (!info.mtypes.empty() && info.mtypes.front().pbFormat)
        {
            const WAVEFORMATEX *wfex{ reinterpret_cast<const WAVEFORMATEX *>(info.mtypes.front().pbFormat) };
            CHECK_EQ(wfex->nBlockAlign, 1536);
        }
    }
    {
        FakeContext ctx(1U);
        ctx.params[0U]->codec_type = AVMEDIA_TYPE_AUDIO;
        ctx.params[0U]->codec_id = AV_CODEC_ID_PCM_F32LE;
        ctx.params[0U]->codec_tag = WAVE_FORMAT_EXTENSIBLE;
        ctx.params[0U]->sample_rate = 48000;
        ctx.params[0U]->format = AV_SAMPLE_FMT_FLT;
        av_channel_layout_default(&ctx.params[0U]->ch_layout, 2);
        std::vector<BYTE> extExtra(sizeof(WAVEFORMATEXTENSIBLE), 0);
        WAVEFORMATEXTENSIBLE *extHead{ reinterpret_cast<WAVEFORMATEXTENSIBLE *>(extExtra.data()) };
        extHead->Format.wFormatTag = WAVE_FORMAT_EXTENSIBLE;
        extHead->Format.nChannels = 2;
        extHead->Format.nSamplesPerSec = 48000;
        extHead->Format.wBitsPerSample = 32;
        extHead->Format.nBlockAlign = 8;
        extHead->Format.nAvgBytesPerSec = 384000;
        extHead->Format.cbSize = 22;
        extHead->Samples.wValidBitsPerSample = 32;
        extHead->dwChannelMask = SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT;
        extHead->SubFormat = KSDATAFORMAT_SUBTYPE_IEEE_FLOAT;
        ctx.params[0U]->extradata =
            static_cast<std::uint8_t *>(av_mallocz(extExtra.size() + AV_INPUT_BUFFER_PADDING_SIZE));
        std::memcpy(ctx.params[0U]->extradata, extExtra.data(), extExtra.size());
        ctx.params[0U]->extradata_size = static_cast<int>(extExtra.size());
        HRESULT hr{ E_FAIL };
        CLAVFStreamInfo info(ctx.fmt, ctx.streams[0U], "wav", hr, false);
        CHECK_EQ(hr, S_OK);
        CHECK(!info.mtypes.empty());
        if (!info.mtypes.empty())
        {
            CHECK(info.mtypes.front().subtype == MEDIASUBTYPE_IEEE_FLOAT);
        }
        av_freep(&ctx.params[0U]->extradata);
    }
    {
        FakeContext ctx(1U);
        ctx.params[0U]->codec_type = AVMEDIA_TYPE_AUDIO;
        ctx.params[0U]->codec_id = AV_CODEC_ID_PCM_S16LE;
        ctx.params[0U]->codec_tag = WAVE_FORMAT_EXTENSIBLE;
        ctx.params[0U]->sample_rate = 48000;
        ctx.params[0U]->format = AV_SAMPLE_FMT_S16;
        av_channel_layout_default(&ctx.params[0U]->ch_layout, 2);
        std::vector<BYTE> shortExtra(8U, 0);
        ctx.params[0U]->extradata =
            static_cast<std::uint8_t *>(av_mallocz(shortExtra.size() + AV_INPUT_BUFFER_PADDING_SIZE));
        std::memcpy(ctx.params[0U]->extradata, shortExtra.data(), shortExtra.size());
        ctx.params[0U]->extradata_size = static_cast<int>(shortExtra.size());
        HRESULT hr{ E_FAIL };
        CLAVFStreamInfo info(ctx.fmt, ctx.streams[0U], "wav", hr, false);
        CHECK_EQ(hr, S_OK);
        CHECK(!info.mtypes.empty());
        if (!info.mtypes.empty() && info.mtypes.front().pbFormat)
        {
            const WAVEFORMATEX *wfex{ reinterpret_cast<const WAVEFORMATEX *>(info.mtypes.front().pbFormat) };
            CHECK(wfex->wFormatTag != WAVE_FORMAT_EXTENSIBLE);
        }
        av_freep(&ctx.params[0U]->extradata);
    }
    {
        FakeContext ctx(1U);
        ctx.params[0U]->codec_type = AVMEDIA_TYPE_VIDEO;
        ctx.params[0U]->codec_id = AV_CODEC_ID_RAWVIDEO;
        ctx.params[0U]->width = 64;
        ctx.params[0U]->height = 48;
        ctx.params[0U]->format = AV_PIX_FMT_YUV420P;
        ctx.params[0U]->field_order = AV_FIELD_TT;
        HRESULT hr{ E_FAIL };
        CLAVFStreamInfo info(ctx.fmt, ctx.streams[0U], "avi", hr, false);
        CHECK_EQ(hr, S_OK);
        bool sawLavRaw{ false };
        for (const CMediaType &mt : info.mtypes)
        {
            if (mt.subtype == MEDIASUBTYPE_LAV_RAWVIDEO)
            {
                sawLavRaw = true;
                CHECK(mt.formattype == FORMAT_VideoInfo2);
                CHECK(mt.cbFormat >= (sizeof(VIDEOINFOHEADER2) + sizeof(int)));
                if (mt.cbFormat >= (sizeof(VIDEOINFOHEADER2) + sizeof(int)))
                {
                    CHECK_EQ(*reinterpret_cast<const int *>(mt.pbFormat + sizeof(VIDEOINFOHEADER2)),
                             static_cast<int>(AV_PIX_FMT_YUV420P));
                }
            }
        }
        CHECK(sawLavRaw);
    }
    {
        FakeContext ctx(1U);
        ctx.params[0U]->codec_type = AVMEDIA_TYPE_VIDEO;
        ctx.params[0U]->codec_id = AV_CODEC_ID_VP9;
        ctx.params[0U]->width = 1280;
        ctx.params[0U]->height = 720;
        ctx.params[0U]->format = AV_PIX_FMT_YUV420P;
        ctx.params[0U]->profile = 0;
        ctx.params[0U]->chroma_location = AVCHROMA_LOC_LEFT;
        ctx.params[0U]->color_range = AVCOL_RANGE_JPEG;
        HRESULT hr{ E_FAIL };
        CLAVFStreamInfo info(ctx.fmt, ctx.streams[0U], "webm", hr, false);
        CHECK_EQ(hr, S_OK);
        CHECK(info.mtypes.back().cbFormat >= sizeof(VIDEOINFOHEADER2) + 16U);
        const BYTE *extra{ info.mtypes.back().pbFormat + sizeof(VIDEOINFOHEADER2) };
        CHECK_EQ(extra[10U] & 0x06, 0);
        CHECK_EQ(extra[10U] & 0x01, 1);
    }
    {
        FakeContext ctx(1U);
        ctx.params[0U]->codec_type = AVMEDIA_TYPE_VIDEO;
        ctx.params[0U]->codec_id = AV_CODEC_ID_VP9;
        ctx.params[0U]->width = 1280;
        ctx.params[0U]->height = 720;
        ctx.params[0U]->format = AV_PIX_FMT_YUV422P;
        ctx.params[0U]->profile = 1;
        HRESULT hr{ E_FAIL };
        CLAVFStreamInfo info(ctx.fmt, ctx.streams[0U], "webm", hr, false);
        CHECK_EQ(hr, S_OK);
        CHECK(info.mtypes.back().cbFormat >= sizeof(VIDEOINFOHEADER2) + 16U);
        const BYTE *extra{ info.mtypes.back().pbFormat + sizeof(VIDEOINFOHEADER2) };
        CHECK_EQ((extra[10U] >> 1) & 0x03, 2);
    }
    {
        FakeContext ctx(1U);
        ctx.params[0U]->codec_type = AVMEDIA_TYPE_VIDEO;
        ctx.params[0U]->codec_id = AV_CODEC_ID_VP9;
        ctx.params[0U]->width = 1280;
        ctx.params[0U]->height = 720;
        ctx.params[0U]->format = AV_PIX_FMT_YUV444P;
        ctx.params[0U]->profile = 1;
        HRESULT hr{ E_FAIL };
        CLAVFStreamInfo info(ctx.fmt, ctx.streams[0U], "webm", hr, false);
        CHECK_EQ(hr, S_OK);
        CHECK(info.mtypes.back().cbFormat >= sizeof(VIDEOINFOHEADER2) + 16U);
        const BYTE *extra{ info.mtypes.back().pbFormat + sizeof(VIDEOINFOHEADER2) };
        CHECK_EQ((extra[10U] >> 1) & 0x03, 3);
    }
    {
        FakeContext ctx(1U);
        ctx.params[0U]->codec_type = AVMEDIA_TYPE_VIDEO;
        ctx.params[0U]->codec_id = AV_CODEC_ID_AV1;
        ctx.params[0U]->width = 1280;
        ctx.params[0U]->height = 720;
        ctx.params[0U]->format = AV_PIX_FMT_YUV444P;
        ctx.params[0U]->profile = 1;
        ctx.params[0U]->level = 8;
        HRESULT hr{ E_FAIL };
        CLAVFStreamInfo info(ctx.fmt, ctx.streams[0U], "mp4", hr, false);
        CHECK_EQ(hr, S_OK);
        const BYTE *extra{ info.mtypes.back().pbFormat + sizeof(VIDEOINFOHEADER2) };
        CHECK_EQ(extra[2U] & 0x08U, 0);
        CHECK_EQ(extra[2U] & 0x04U, 0);
    }
    {
        FakeContext ctx(1U);
        ctx.params[0U]->codec_type = AVMEDIA_TYPE_VIDEO;
        ctx.params[0U]->codec_id = AV_CODEC_ID_AV1;
        ctx.params[0U]->width = 1280;
        ctx.params[0U]->height = 720;
        ctx.params[0U]->format = AV_PIX_FMT_GRAY8;
        ctx.params[0U]->profile = 0;
        ctx.params[0U]->level = 8;
        HRESULT hr{ E_FAIL };
        CLAVFStreamInfo info(ctx.fmt, ctx.streams[0U], "mp4", hr, false);
        CHECK_EQ(hr, S_OK);
        const BYTE *extra{ info.mtypes.back().pbFormat + sizeof(VIDEOINFOHEADER2) };
        CHECK((extra[2U] & 0x10U) != 0U);
    }
    {
        FakeContext ctx(1U);
        ctx.params[0U]->codec_type = AVMEDIA_TYPE_VIDEO;
        ctx.params[0U]->codec_id = AV_CODEC_ID_AV1;
        ctx.params[0U]->width = 1280;
        ctx.params[0U]->height = 720;
        ctx.params[0U]->format = AV_PIX_FMT_YUV420P12;
        ctx.params[0U]->profile = 2;
        ctx.params[0U]->level = 8;
        HRESULT hr{ E_FAIL };
        CLAVFStreamInfo info(ctx.fmt, ctx.streams[0U], "mp4", hr, false);
        CHECK_EQ(hr, S_OK);
        const BYTE *extra{ info.mtypes.back().pbFormat + sizeof(VIDEOINFOHEADER2) };
        CHECK((extra[2U] & 0x40U) != 0U);
        CHECK((extra[2U] & 0x20U) != 0U);
    }
    {
        FakeContext ctx(1U);
        ctx.params[0U]->codec_type = AVMEDIA_TYPE_VIDEO;
        ctx.params[0U]->codec_id = AV_CODEC_ID_VP9;
        ctx.params[0U]->width = 1280;
        ctx.params[0U]->height = 720;
        ctx.params[0U]->format = AV_PIX_FMT_YUV420P12;
        ctx.params[0U]->profile = 2;
        HRESULT hr{ E_FAIL };
        CLAVFStreamInfo info(ctx.fmt, ctx.streams[0U], "webm", hr, false);
        CHECK_EQ(hr, S_OK);
        CHECK(info.mtypes.back().cbFormat >= sizeof(VIDEOINFOHEADER2) + 16U);
        const BYTE *extra{ info.mtypes.back().pbFormat + sizeof(VIDEOINFOHEADER2) };
        CHECK_EQ(static_cast<unsigned>(extra[10U] >> 4), 12U);
    }
    {
        FakeStream codecOnly;
        codecOnly.set_video(AV_CODEC_ID_RAWVIDEO, 64, 48);
        codecOnly.stream.r_frame_rate = AVRational{ 0, 1 };
        codecOnly.stream.avg_frame_rate = AVRational{ 0, 1 };
        codecOnly.par->framerate = AVRational{ 50, 1 };
        ULONG size{ 0U };
        VIDEOINFOHEADER *vih{ g_VideoHelper.CreateVIH(&codecOnly.stream, &size, "avi") };
        CHECK(vih != nullptr);
        if (vih)
        {
            CHECK_EQ(vih->AvgTimePerFrame, 200000);
            CoTaskMemFree(vih);
        }
    }
    {
        FakeStream rOnly;
        rOnly.set_video(AV_CODEC_ID_RAWVIDEO, 64, 48);
        rOnly.stream.r_frame_rate = AVRational{ 25, 1 };
        rOnly.stream.avg_frame_rate = AVRational{ 0, 1 };
        rOnly.par->framerate = AVRational{ 0, 1 };
        ULONG size{ 0U };
        VIDEOINFOHEADER *vih{ g_VideoHelper.CreateVIH(&rOnly.stream, &size, "avi") };
        CHECK(vih != nullptr);
        if (vih)
        {
            CHECK_EQ(vih->AvgTimePerFrame, 400000);
            CoTaskMemFree(vih);
        }
    }
    {
        FakeStream tb;
        tb.set_video(AV_CODEC_ID_RAWVIDEO, 1280, 720);
        tb.par->field_order = AV_FIELD_TB;
        ULONG size{ 0U };
        VIDEOINFOHEADER2 *vihTb{ g_VideoHelper.CreateVIH2(&tb.stream, &size, "avi") };
        CHECK(vihTb != nullptr);
        if (vihTb)
        {
            CHECK(vihTb->dwInterlaceFlags & AMINTERLACE_IsInterlaced);
            CHECK(vihTb->dwInterlaceFlags & AMINTERLACE_Field1First);
            CoTaskMemFree(vihTb);
        }
    }
    {
        FakeStream bt;
        bt.set_video(AV_CODEC_ID_V210, 1280, 720);
        bt.par->field_order = AV_FIELD_BT;
        ULONG size{ 0U };
        VIDEOINFOHEADER2 *vihBt{ g_VideoHelper.CreateVIH2(&bt.stream, &size, "avi") };
        CHECK(vihBt != nullptr);
        if (vihBt)
        {
            CHECK(vihBt->dwInterlaceFlags & AMINTERLACE_IsInterlaced);
            CHECK_EQ(vihBt->dwInterlaceFlags & AMINTERLACE_Field1First, 0U);
            CoTaskMemFree(vihBt);
        }
    }
    {
        FakeContext ctx(1U);
        ctx.params[0U]->codec_type = AVMEDIA_TYPE_VIDEO;
        ctx.params[0U]->codec_id = AV_CODEC_ID_DVVIDEO;
        ctx.params[0U]->codec_tag = 0;
        ctx.params[0U]->width = 720;
        ctx.params[0U]->height = 480;
        HRESULT hr{ E_FAIL };
        CLAVFStreamInfo info(ctx.fmt, ctx.streams[0U], "avi", hr, false);
        CHECK_EQ(hr, S_OK);
        CHECK(!info.mtypes.empty());
        if (!info.mtypes.empty())
        {
            CHECK(info.mtypes.front().subtype == MEDIASUBTYPE_DVCP);
            BITMAPINFOHEADER *bmi{ nullptr };
            videoFormatTypeHandler(const_cast<BYTE *>(info.mtypes.front().Format()),
                                   const_cast<GUID *>(&info.mtypes.front().formattype), &bmi, nullptr, nullptr, nullptr);
            CHECK(bmi != nullptr);
            if (bmi)
            {
                CHECK_EQ(bmi->biCompression, 0U);
            }
        }
    }
    {
        FakeStream farRate;
        farRate.set_video(AV_CODEC_ID_RAWVIDEO, 64, 48);
        farRate.stream.r_frame_rate = AVRational{ 30, 1 };
        farRate.stream.avg_frame_rate = AVRational{ 25, 1 };
        farRate.par->framerate = AVRational{ 25, 1 };
        ULONG size{ 0U };
        VIDEOINFOHEADER *vih{ g_VideoHelper.CreateVIH(&farRate.stream, &size, "avi") };
        CHECK(vih != nullptr);
        if (vih)
        {
            CHECK_EQ(vih->AvgTimePerFrame, 400000);
            CoTaskMemFree(vih);
        }
    }
    {
        FakeContext ctx(1U);
        ctx.params[0U]->codec_type = AVMEDIA_TYPE_AUDIO;
        ctx.params[0U]->codec_id = AV_CODEC_ID_MP1;
        ctx.params[0U]->sample_rate = 48000;
        ctx.params[0U]->bit_rate = 64000;
        av_channel_layout_default(&ctx.params[0U]->ch_layout, 1);
        HRESULT hr{ E_FAIL };
        CLAVFStreamInfo info(ctx.fmt, ctx.streams[0U], "mpeg", hr, false);
        CHECK_EQ(hr, S_OK);
        CHECK(!info.mtypes.empty());
        if (!info.mtypes.empty())
        {
            CHECK(info.mtypes.front().subtype == MEDIASUBTYPE_MPEG1AudioPayload);
            CHECK(info.mtypes.front().cbFormat >= sizeof(MPEG1WAVEFORMAT));
            const MPEG1WAVEFORMAT *mp1{ reinterpret_cast<const MPEG1WAVEFORMAT *>(info.mtypes.front().pbFormat) };
            CHECK_EQ(mp1->wfx.wFormatTag, WAVE_FORMAT_MPEG);
            CHECK_EQ(mp1->fwHeadLayer, static_cast<WORD>(ACM_MPEG_LAYER1));
        }
    }
    {
        FakeContext ctx(1U);
        ctx.params[0U]->codec_type = AVMEDIA_TYPE_VIDEO;
        ctx.params[0U]->codec_id = AV_CODEC_ID_MPEG1VIDEO;
        ctx.params[0U]->width = 352;
        ctx.params[0U]->height = 288;
        const std::vector<BYTE> seq{ 0, 0, 1, 0xB3, 0x16, 0x00, 0xF0, 0x03, 0xFF, 0xFF, 0xE0, 0x00 };
        ctx.params[0U]->extradata = static_cast<std::uint8_t *>(av_mallocz(seq.size() + AV_INPUT_BUFFER_PADDING_SIZE));
        std::memcpy(ctx.params[0U]->extradata, seq.data(), seq.size());
        ctx.params[0U]->extradata_size = static_cast<int>(seq.size());
        HRESULT hr{ E_FAIL };
        CLAVFStreamInfo info(ctx.fmt, ctx.streams[0U], "mpeg", hr, false);
        CHECK_EQ(hr, S_OK);
        CHECK(!info.mtypes.empty());
        if (!info.mtypes.empty())
        {
            CHECK(info.mtypes.front().subtype == MEDIASUBTYPE_MPEG1Payload);
            CHECK(info.mtypes.front().formattype == FORMAT_MPEGVideo);
        }
    }
    {
        FakeContext ctx(1U);
        ctx.params[0U]->codec_type = AVMEDIA_TYPE_VIDEO;
        ctx.params[0U]->codec_id = AV_CODEC_ID_H264;
        ctx.params[0U]->width = 1280;
        ctx.params[0U]->height = 720;
        HRESULT hr{ E_FAIL };
        CLAVFStreamInfo info(ctx.fmt, ctx.streams[0U], "mpegts", hr, false);
        CHECK_EQ(hr, S_OK);
        CHECK(!info.mtypes.empty());
        CHECK(info.mtypes.front().subtype == MEDIASUBTYPE_H264);
    }
    {
        FakeContext ctx(1U);
        ctx.params[0U]->codec_type = AVMEDIA_TYPE_AUDIO;
        ctx.params[0U]->codec_id = AV_CODEC_ID_DTS;
        ctx.params[0U]->profile = AV_PROFILE_DTS;
        ctx.params[0U]->sample_rate = 48000;
        av_channel_layout_default(&ctx.params[0U]->ch_layout, 6);
        HRESULT hr{ E_FAIL };
        CLAVFStreamInfo info(ctx.fmt, ctx.streams[0U], "mpegts", hr, false);
        CHECK_EQ(hr, S_OK);
        bool sawHd{ false };
        bool sawWave{ false };
        for (const CMediaType &mt : info.mtypes)
        {
            sawHd = sawHd || (mt.subtype == MEDIASUBTYPE_DTS_HD);
            sawWave = sawWave || (mt.subtype == MEDIASUBTYPE_WAVE_DTS);
        }
        CHECK(!sawHd);
        CHECK(sawWave);
    }
    {
        FakeContext ctx(1U);
        ctx.params[0U]->codec_type = AVMEDIA_TYPE_VIDEO;
        ctx.params[0U]->codec_id = AV_CODEC_ID_VP9;
        ctx.params[0U]->width = 1280;
        ctx.params[0U]->height = 720;
        ctx.params[0U]->format = AV_PIX_FMT_YUV420P;
        ctx.params[0U]->profile = 0;
        ctx.params[0U]->chroma_location = AVCHROMA_LOC_UNSPECIFIED;
        HRESULT hr{ E_FAIL };
        CLAVFStreamInfo info(ctx.fmt, ctx.streams[0U], "webm", hr, false);
        CHECK_EQ(hr, S_OK);
        CHECK(info.mtypes.back().cbFormat >= sizeof(VIDEOINFOHEADER2) + 16U);
        const BYTE *extra{ info.mtypes.back().pbFormat + sizeof(VIDEOINFOHEADER2) };
        CHECK_EQ((extra[10U] >> 1) & 0x03, 1);
    }
    {
        FakeContext ctx(1U);
        ctx.params[0U]->codec_type = AVMEDIA_TYPE_VIDEO;
        ctx.params[0U]->codec_id = AV_CODEC_ID_AV1;
        ctx.params[0U]->width = 1280;
        ctx.params[0U]->height = 720;
        ctx.params[0U]->format = AV_PIX_FMT_YUV420P;
        ctx.params[0U]->profile = 0;
        ctx.params[0U]->level = 8;
        const std::array<BYTE, 4U> badAv1c{{ 0x00, 0x08, 0x0C, 0x00 }};
        ctx.params[0U]->extradata = static_cast<std::uint8_t *>(av_mallocz(badAv1c.size() + AV_INPUT_BUFFER_PADDING_SIZE));
        std::memcpy(ctx.params[0U]->extradata, badAv1c.data(), badAv1c.size());
        ctx.params[0U]->extradata_size = static_cast<int>(badAv1c.size());
        HRESULT hr{ E_FAIL };
        CLAVFStreamInfo info(ctx.fmt, ctx.streams[0U], "mp4", hr, false);
        CHECK_EQ(hr, S_OK);
        const BYTE *extra{ info.mtypes.back().pbFormat + sizeof(VIDEOINFOHEADER2) };
        CHECK_EQ(extra[0U], 0x81);
    }
    {
        FakeStream pcm32;
        pcm32.set_audio(AV_CODEC_ID_PCM_S32LE, 2, 48000);
        pcm32.par->format = AV_SAMPLE_FMT_S32;
        pcm32.par->bits_per_raw_sample = 32;
        ULONG pcm32Size{ 0U };
        ULONG pcm32Samples{ 0U };
        WAVEFORMATEXTENSIBLE *pcm32Fmt{
            g_AudioHelper.CreateWFMTEX_RAW_PCM(&pcm32.stream, &pcm32Size, MEDIASUBTYPE_PCM, &pcm32Samples) };
        CHECK(pcm32Fmt != nullptr);
        if (pcm32Fmt)
        {
            CHECK_EQ(pcm32Fmt->Format.wBitsPerSample, 32);
            CoTaskMemFree(pcm32Fmt);
        }
    }
    {
        FakeStream pcm20;
        pcm20.set_audio(AV_CODEC_ID_PCM_S32LE, 2, 48000);
        pcm20.par->format = AV_SAMPLE_FMT_S32;
        pcm20.par->bits_per_raw_sample = 20;
        ULONG pcm20Size{ 0U };
        ULONG pcm20Samples{ 0U };
        WAVEFORMATEXTENSIBLE *pcm20Fmt{
            g_AudioHelper.CreateWFMTEX_RAW_PCM(&pcm20.stream, &pcm20Size, MEDIASUBTYPE_PCM, &pcm20Samples) };
        CHECK(pcm20Fmt != nullptr);
        if (pcm20Fmt)
        {
            CHECK_EQ(pcm20Fmt->Format.wBitsPerSample, 24);
            CHECK_EQ(pcm20Fmt->Samples.wValidBitsPerSample, 20);
            CoTaskMemFree(pcm20Fmt);
        }
    }
    {
        FakeStream pcm16in32;
        pcm16in32.set_audio(AV_CODEC_ID_PCM_S32LE, 2, 48000);
        pcm16in32.par->format = AV_SAMPLE_FMT_S32;
        pcm16in32.par->bits_per_raw_sample = 16;
        ULONG pcm16Size{ 0U };
        ULONG pcm16Samples{ 0U };
        WAVEFORMATEXTENSIBLE *pcm16Fmt{
            g_AudioHelper.CreateWFMTEX_RAW_PCM(&pcm16in32.stream, &pcm16Size, MEDIASUBTYPE_PCM, &pcm16Samples) };
        CHECK(pcm16Fmt != nullptr);
        if (pcm16Fmt)
        {
            CHECK_EQ(pcm16Fmt->Format.wBitsPerSample, 16);
            CoTaskMemFree(pcm16Fmt);
        }
    }
    {
        FakeContext ctx(1U);
        ctx.params[0U]->codec_type = AVMEDIA_TYPE_SUBTITLE;
        ctx.params[0U]->codec_id = AV_CODEC_ID_NONE;
        HRESULT hr{ E_FAIL };
        CLAVFStreamInfo info(ctx.fmt, ctx.streams[0U], "matroska", hr, false);
        CHECK_EQ(hr, E_FAIL);
    }
    {
        FakeContext ctx(1U);
        ctx.params[0U]->codec_type = AVMEDIA_TYPE_ATTACHMENT;
        HRESULT hr{ E_FAIL };
        CLAVFStreamInfo info(ctx.fmt, ctx.streams[0U], "matroska", hr, false);
        CHECK_EQ(hr, E_FAIL);
    }
    {
        FakeContext ctx(1U);
        ctx.params[0U]->codec_type = AVMEDIA_TYPE_SUBTITLE;
        ctx.params[0U]->codec_id = AV_CODEC_ID_SUBRIP;
        av_dict_set(&ctx.streams[0U]->metadata, "language", "eng", 0);
        av_dict_set(&ctx.streams[0U]->metadata, "title", "English", 0);
        HRESULT hr{ E_FAIL };
        CLAVFStreamInfo info(ctx.fmt, ctx.streams[0U], "matroska", hr, false);
        CHECK_EQ(hr, S_OK);
        CHECK(!info.mtypes.empty());
        if (!info.mtypes.empty() && info.mtypes.front().pbFormat)
        {
            const SUBTITLEINFO *sub{ reinterpret_cast<const SUBTITLEINFO *>(info.mtypes.front().pbFormat) };
            CHECK(std::string(sub->IsoLang.data()) == "eng");
            CHECK(std::wstring(sub->TrackName.data()) == L"English");
        }
    }
    {
        FakeContext ctx(1U);
        ctx.params[0U]->codec_type = AVMEDIA_TYPE_VIDEO;
        ctx.params[0U]->codec_id = AV_CODEC_ID_HEVC;
        ctx.params[0U]->width = 1280;
        ctx.params[0U]->height = 720;
        std::vector<BYTE> hvcc(26U, 0);
        hvcc[2U] = 2;
        hvcc[21U] = 3;
        ctx.params[0U]->extradata = static_cast<std::uint8_t *>(av_mallocz(hvcc.size() + AV_INPUT_BUFFER_PADDING_SIZE));
        std::memcpy(ctx.params[0U]->extradata, hvcc.data(), hvcc.size());
        ctx.params[0U]->extradata_size = static_cast<int>(hvcc.size());
        HRESULT hr{ E_FAIL };
        CLAVFStreamInfo info(ctx.fmt, ctx.streams[0U], "mp4", hr, false);
        CHECK_EQ(hr, S_OK);
        CHECK(!info.mtypes.empty());
        CHECK(info.mtypes.back().subtype == MEDIASUBTYPE_HVC1);
        av_freep(&ctx.params[0U]->extradata);
    }
    {
        FakeContext ctx(1U);
        ctx.params[0U]->codec_type = AVMEDIA_TYPE_AUDIO;
        ctx.params[0U]->codec_id = AV_CODEC_ID_AAC;
        ctx.params[0U]->sample_rate = 0;
        ctx.params[0U]->bit_rate = 128000;
        av_channel_layout_default(&ctx.params[0U]->ch_layout, 2);
        HRESULT hr{ E_FAIL };
        CLAVFStreamInfo info(ctx.fmt, ctx.streams[0U], "mpegts", hr, false);
        CHECK_EQ(hr, S_OK);
        CHECK_EQ(ctx.params[0U]->sample_rate, 48000);
        CHECK_EQ(ctx.params[0U]->ch_layout.nb_channels, 2);
    }
    {
        FakeContext ctx(1U);
        ctx.params[0U]->codec_type = AVMEDIA_TYPE_AUDIO;
        ctx.params[0U]->codec_id = AV_CODEC_ID_AAC;
        ctx.params[0U]->sample_rate = 44100;
        ctx.params[0U]->bit_rate = 128000;
        ctx.params[0U]->ch_layout.nb_channels = 0;
        HRESULT hr{ E_FAIL };
        CLAVFStreamInfo info(ctx.fmt, ctx.streams[0U], "mpegts", hr, false);
        CHECK_EQ(hr, S_OK);
        CHECK_EQ(ctx.params[0U]->sample_rate, 44100);
        CHECK_EQ(ctx.params[0U]->ch_layout.nb_channels, 2);
    }
    {
        FakeContext ctx(1U);
        ctx.params[0U]->codec_type = AVMEDIA_TYPE_VIDEO;
        ctx.params[0U]->codec_id = AV_CODEC_ID_HEVC;
        ctx.params[0U]->width = 1280;
        ctx.params[0U]->height = 720;
        std::vector<BYTE> shortHevc{ 0, 0, 0, 1, 0x40, 0x01 };
        ctx.params[0U]->extradata = static_cast<std::uint8_t *>(av_mallocz(shortHevc.size() + AV_INPUT_BUFFER_PADDING_SIZE));
        std::memcpy(ctx.params[0U]->extradata, shortHevc.data(), shortHevc.size());
        ctx.params[0U]->extradata_size = static_cast<int>(shortHevc.size());
        HRESULT hr{ E_FAIL };
        CLAVFStreamInfo info(ctx.fmt, ctx.streams[0U], "mp4", hr, false);
        CHECK_EQ(hr, S_OK);
        CHECK(!info.mtypes.empty());
        CHECK(info.mtypes.front().subtype == MEDIASUBTYPE_HEVC);
        av_freep(&ctx.params[0U]->extradata);
    }
    {
        FakeContext ctx(1U);
        ctx.params[0U]->codec_type = AVMEDIA_TYPE_VIDEO;
        ctx.params[0U]->codec_id = AV_CODEC_ID_H264;
        ctx.params[0U]->width = 1280;
        ctx.params[0U]->height = 720;
        const std::array<BYTE, 2U> shortAvc{ 0x67, 0x42 };
        ctx.params[0U]->extradata = static_cast<std::uint8_t *>(av_mallocz(shortAvc.size() + AV_INPUT_BUFFER_PADDING_SIZE));
        std::memcpy(ctx.params[0U]->extradata, shortAvc.data(), shortAvc.size());
        ctx.params[0U]->extradata_size = static_cast<int>(shortAvc.size());
        HRESULT hr{ E_FAIL };
        CLAVFStreamInfo info(ctx.fmt, ctx.streams[0U], "mp4", hr, false);
        CHECK_EQ(hr, S_OK);
        bool sawH264{ false };
        for (const CMediaType &mt : info.mtypes)
        {
            sawH264 = sawH264 || (mt.subtype == MEDIASUBTYPE_H264);
        }
        CHECK(sawH264);
        av_freep(&ctx.params[0U]->extradata);
    }
    {
        FakeContext ctx(1U);
        ctx.params[0U]->codec_type = AVMEDIA_TYPE_VIDEO;
        ctx.params[0U]->codec_id = AV_CODEC_ID_HEVC;
        ctx.params[0U]->width = 1280;
        ctx.params[0U]->height = 720;
        std::vector<BYTE> hvcc(26U, 0);
        hvcc[2U] = 1;
        hvcc[21U] = 3;
        ctx.params[0U]->extradata = static_cast<std::uint8_t *>(av_mallocz(hvcc.size() + AV_INPUT_BUFFER_PADDING_SIZE));
        std::memcpy(ctx.params[0U]->extradata, hvcc.data(), hvcc.size());
        ctx.params[0U]->extradata_size = static_cast<int>(hvcc.size());
        HRESULT hr{ E_FAIL };
        CLAVFStreamInfo info(ctx.fmt, ctx.streams[0U], "mp4", hr, false);
        CHECK_EQ(hr, S_OK);
        CHECK(!info.mtypes.empty());
        CHECK(info.mtypes.front().subtype == MEDIASUBTYPE_HEVC);
        av_freep(&ctx.params[0U]->extradata);
    }
    {
        FakeContext ctx(1U);
        ctx.params[0U]->codec_type = AVMEDIA_TYPE_VIDEO;
        ctx.params[0U]->codec_id = AV_CODEC_ID_HEVC;
        ctx.params[0U]->width = 1280;
        ctx.params[0U]->height = 720;
        std::vector<BYTE> hvcc(26U, 0);
        hvcc[1U] = 1;
        hvcc[21U] = 3;
        ctx.params[0U]->extradata = static_cast<std::uint8_t *>(av_mallocz(hvcc.size() + AV_INPUT_BUFFER_PADDING_SIZE));
        std::memcpy(ctx.params[0U]->extradata, hvcc.data(), hvcc.size());
        ctx.params[0U]->extradata_size = static_cast<int>(hvcc.size());
        HRESULT hr{ E_FAIL };
        CLAVFStreamInfo info(ctx.fmt, ctx.streams[0U], "mp4", hr, false);
        CHECK_EQ(hr, S_OK);
        CHECK(!info.mtypes.empty());
        CHECK(info.mtypes.back().subtype == MEDIASUBTYPE_HVC1);
        av_freep(&ctx.params[0U]->extradata);
    }
    {
        FakeStream halfRate;
        halfRate.set_video(AV_CODEC_ID_H264, 1280, 720);
        halfRate.stream.r_frame_rate = AVRational{ 25, 1 };
        halfRate.stream.avg_frame_rate = AVRational{ 25, 1 };
        halfRate.par->framerate = AVRational{ 50, 1 };
        ULONG size{ 0U };
        VIDEOINFOHEADER *vih{ g_VideoHelper.CreateVIH(&halfRate.stream, &size, "matroska") };
        CHECK(vih != nullptr);
        if (vih)
        {
            CHECK_EQ(vih->AvgTimePerFrame, 200000);
            CoTaskMemFree(vih);
        }
        VIDEOINFOHEADER *aviVih{ g_VideoHelper.CreateVIH(&halfRate.stream, &size, "avi") };
        CHECK(aviVih != nullptr);
        if (aviVih)
        {
            CHECK_EQ(aviVih->AvgTimePerFrame, 400000);
            CoTaskMemFree(aviVih);
        }
    }
    {
        FakeStream doubleRate;
        doubleRate.set_video(AV_CODEC_ID_MPEG2VIDEO, 720, 576);
        doubleRate.stream.r_frame_rate = AVRational{ 50, 1 };
        doubleRate.stream.avg_frame_rate = AVRational{ 50, 1 };
        doubleRate.par->framerate = AVRational{ 25, 1 };
        ULONG size{ 0U };
        VIDEOINFOHEADER *vih{ g_VideoHelper.CreateVIH(&doubleRate.stream, &size, "mp4") };
        CHECK(vih != nullptr);
        if (vih)
        {
            CHECK_EQ(vih->AvgTimePerFrame, 400000);
            CoTaskMemFree(vih);
        }
    }
}
