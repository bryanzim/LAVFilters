/*
 *      Copyright (C) 2010-2021 Hendrik Leppkes
 *      http://www.1f0.de
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 2 of the License, or
 *  (at your option) any later version.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License along
 *  with this program; if not, write to the Free Software Foundation, Inc.,
 *  51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA.
 */

#include "stdafx.h"

#include "BitstreamParser.h"

#include "parser/dts.h"

#pragma warning(push)
#pragma warning(disable : 4101)
#pragma warning(disable : 5033)
extern "C"
{
#define AVCODEC_X86_MATHOPS_H
#include <libavcodec/ac3_parser_internal.h>
}
#pragma warning(pop)

#include <cstring>


CBitstreamParser::CBitstreamParser()
{
    init_dts_parser(reinterpret_cast<DTSParserContext **>(&m_pParserContext));
    Reset();
}

CBitstreamParser::~CBitstreamParser()
{
    close_dts_parser(reinterpret_cast<DTSParserContext **>(&m_pParserContext));
}

void CBitstreamParser::Reset()
{
    m_dwBlocks = 0;
    m_dwFrameSize = 0;
    m_dwSampleRate = 0;
    m_dwSamples = 0;
    m_bDTSHD = FALSE;
    std::memset(&m_DTSHeader, 0, sizeof(m_DTSHeader));
}

HRESULT CBitstreamParser::Parse(AVCodecID codec, BYTE *pBuffer, DWORD dwSize)
{
    switch (codec)
    {
    case AV_CODEC_ID_DTS: return ParseDTS(pBuffer, dwSize);
    case AV_CODEC_ID_AC3:
    case AV_CODEC_ID_EAC3: return ParseAC3(pBuffer, dwSize);
    case AV_CODEC_ID_TRUEHD: return ParseTrueHD(pBuffer, dwSize);
    }
    return S_OK;
}

HRESULT CBitstreamParser::ParseDTS(BYTE *pBuffer, DWORD dwSize)
{
    const int ret{ parse_dts_header(reinterpret_cast<DTSParserContext *>(m_pParserContext), &m_DTSHeader, pBuffer, static_cast<unsigned>(dwSize)) };
    if (ret < 0) { return E_FAIL; }

    m_bDTSHD = m_bDTSHD || m_DTSHeader.IsHD;

    // A coreless frame that did not carry a duration must not wipe the period the
    // last good frame established. HoldDroppedDTSPeriod reuses that period.
    if ((m_DTSHeader.Blocks != 0U) && (m_DTSHeader.SampleRate != 0U))
    {
        m_dwBlocks = m_DTSHeader.Blocks;
        m_dwSampleRate = m_DTSHeader.SampleRate;
        m_dwFrameSize = m_DTSHeader.FrameSize;
        // The IEC repetition period is block count times 32 PCM samples. The 5-bit core field stored in
        // SamplesPerBlock is a deficit count, not a block length. A valid frame sets it to 32; any other
        // value would walk the renderer clock off the HDMI period.
        m_dwSamples = 32U * m_dwBlocks;
    }

    return S_OK;
}

HRESULT CBitstreamParser::ParseAC3(BYTE *pBuffer, DWORD dwSize)
{
    AC3HeaderInfo hdr{};
    AC3HeaderInfo * phdr{ &hdr };
    if (avpriv_ac3_parse_header(&phdr, pBuffer, dwSize) >= 0)
    {
        m_dwSampleRate = hdr.sample_rate;

        // E-AC3 always combines 6 blocks, resulting in 1536 samples
        m_dwSamples = (hdr.bitstream_id > 10) ? (6 * 256) : (hdr.num_blocks * 256);
    }
    else
    {
        if (m_dwSampleRate == 0) { // not seen a valid frame yet, error out
            return E_FAIL;
        }
    }

    return S_OK;
}

HRESULT CBitstreamParser::ParseTrueHD(BYTE *pBuffer, [[maybe_unused]] DWORD dwSize)
{
    if (AV_RB32(pBuffer + 4) == 0xf8726fba)
    {
        const int nRatebits{ pBuffer[8U] >> 4 };

        m_dwSampleRate = (nRatebits & 8 ? 44100 : 48000) << (nRatebits & 7);
        m_dwSamples = 24 * (40 << (nRatebits & 7));
    }

    return S_OK;
}
