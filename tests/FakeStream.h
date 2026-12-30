#pragma once

#include "prefix.h"

#include <string>
#include <vector>

struct FakeStream
{
    AVCodecParameters *par{ nullptr };
    AVStream stream{};
    std::vector<BYTE> extra;

    explicit FakeStream()
    {
        par = avcodec_parameters_alloc();
        stream.codecpar = par;
        stream.index = 0;
        stream.time_base = AVRational{ 1, 1000 };
        stream.r_frame_rate = AVRational{ 25, 1 };
        stream.avg_frame_rate = AVRational{ 25, 1 };
        stream.sample_aspect_ratio = AVRational{ 1, 1 };
        par->codec_type = AVMEDIA_TYPE_VIDEO;
        par->width = 1280;
        par->height = 720;
        par->format = AV_PIX_FMT_YUV420P;
        par->sample_aspect_ratio = AVRational{ 1, 1 };
        par->framerate = AVRational{ 25, 1 };
    }

    ~FakeStream()
    {
        av_freep(&par->extradata);
        avcodec_parameters_free(&par);
    }

    FakeStream(const FakeStream &) = delete;
    FakeStream &operator=(const FakeStream &) = delete;

    void set_extradata(const BYTE *data, const std::size_t size)
    {
        extra.assign(size + AV_INPUT_BUFFER_PADDING_SIZE, 0);
        if ((data != nullptr) && (size > 0U))
        {
            std::memcpy(extra.data(), data, size);
        }
        av_freep(&par->extradata);
        par->extradata = static_cast<std::uint8_t *>(av_mallocz(size + AV_INPUT_BUFFER_PADDING_SIZE));
        if ((data != nullptr) && (size > 0U))
        {
            std::memcpy(par->extradata, data, size);
        }
        par->extradata_size = static_cast<int>(size);
    }

    void set_audio(const AVCodecID codec, const int channels, const int sample_rate)
    {
        par->codec_type = AVMEDIA_TYPE_AUDIO;
        par->codec_id = codec;
        par->sample_rate = sample_rate;
        av_channel_layout_default(&par->ch_layout, channels);
    }

    void set_video(const AVCodecID codec, const int width, const int height)
    {
        par->codec_type = AVMEDIA_TYPE_VIDEO;
        par->codec_id = codec;
        par->width = width;
        par->height = height;
    }
};

struct FakeContext
{
    AVFormatContext *fmt{ nullptr };
    std::vector<AVStream *> streams;
    std::vector<AVCodecParameters *> params;

    explicit FakeContext(const unsigned count)
    {
        fmt = avformat_alloc_context();
        streams.resize(count);
        params.resize(count);
        for (unsigned i{ 0U }; i < count; ++i)
        {
            streams[i] = avformat_new_stream(fmt, nullptr);
            params[i] = streams[i]->codecpar;
            streams[i]->index = static_cast<int>(i);
        }
    }

    ~FakeContext()
    {
        avformat_free_context(fmt);
    }

    FakeContext(const FakeContext &) = delete;
    FakeContext &operator=(const FakeContext &) = delete;
};
