#pragma once

#include "common_defines.h"
#include "streams.h"
#include "DShowUtil.h"

#ifdef _WIN32
#include <d3d9.h>
#include <dvdmedia.h>
#include <dxva2api.h>
#include <Mfidl.h>
#include <MMReg.h>
#include <Windows.h>
#endif

extern "C"
{
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/dovi_meta.h>
#include <libavutil/hdr_dynamic_metadata.h>
#include <libavutil/imgutils.h>
#include <libavutil/intreadwrite.h>
#include <libavutil/mastering_display_metadata.h>
#include <libavutil/pixdesc.h>
}

struct AVCodecTag
{
    enum AVCodecID id;
    unsigned int tag{ 0U };
};

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

constexpr std::size_t kPad{ AV_INPUT_BUFFER_PADDING_SIZE + 16U };

inline std::vector<BYTE> padded(const BYTE *data, const std::size_t size)
{
    std::vector<BYTE> out(size + kPad, 0);
    if ((data != nullptr) && (size > 0U))
    {
        std::memcpy(out.data(), data, size);
    }
    return out;
}

inline std::vector<BYTE> padded(const std::vector<BYTE> &data)
{
    return padded(data.data(), data.size());
}

struct Mpeg2VideoInfoBuf
{
    std::vector<BYTE> bytes;
    MPEG2VIDEOINFO *info{ nullptr };

    explicit Mpeg2VideoInfoBuf(const std::size_t extra)
        : bytes(sizeof(MPEG2VIDEOINFO) + extra, 0)
        , info{ reinterpret_cast<MPEG2VIDEOINFO *>(bytes.data()) }
    {
    }
};
