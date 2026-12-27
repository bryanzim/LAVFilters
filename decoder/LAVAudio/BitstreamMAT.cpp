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
 *
 * This code was inspired by the ffdshow-tryouts TaudioCodecBitstream module, licensed under GPL 2.0
 */

#include "stdafx.h"

#include "LAVAudio.h"

#pragma warning(push)
#pragma warning(disable : 4101)
#pragma warning(disable : 5033)
extern "C"
{
#define AVCODEC_X86_MATHOPS_H
#include <libavcodec/get_bits.h>
#include <libavformat/spdif.h>
}
#pragma warning(pop)

#include <array>
#include <cstdint>
#include <cstring>

#define MAT_BUFFER_SIZE (61440)
#define MAT_BUFFER_LIMIT (MAT_BUFFER_SIZE - 24 /* MAT end code size */)
#define MAT_POS_MIDDLE (30708 /* middle point*/ + 8 /* IEC header in front */)

static std::array<const BYTE, 20U> mat_start_code{0x07, 0x9E, 0x00, 0x03, 0x84, 0x01, 0x01, 0x01, 0x80, 0x00,
                                        0x56, 0xA5, 0x3B, 0xF4, 0x81, 0x83, 0x49, 0x80, 0x77, 0xE0};
static std::array<const BYTE, 12U> mat_middle_code{0xC3, 0xC1, 0x42, 0x49, 0x3B, 0xFA, 0x82, 0x83, 0x49, 0x80, 0x77, 0xE0};
static std::array<const BYTE, 24U> mat_end_code{0xC3, 0xC2, 0xC0, 0xC4, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
                                      0x00, 0x00, 0x97, 0x11, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};

void CLAVAudio::MATWriteHeader()
{
    ASSERT(m_bsOutput.GetCount() == 0);

    const DWORD dwSize{ BURST_HEADER_SIZE + sizeof(mat_start_code) };

    // reserve size for the IEC header and the MAT start code
    if (FAILED(m_bsOutput.SetSize(dwSize)))
    {
        return;
    }

    BYTE * p{ m_bsOutput.Ptr() };

    // IEC burst header
    AV_WB16(p + 0, SYNCWORD1);
    AV_WB16(p + 2, SYNCWORD2);
    AV_WB16(p + 4, IEC61937_TRUEHD);
    AV_WB16(p + 6, 61424);

    // MAT start code
    std::memcpy(p + BURST_HEADER_SIZE, mat_start_code.data(), sizeof(mat_start_code));

    // unless the start code falls into the padding,  its considered part of the current MAT frame
    // Note that audio frames are not always aligned with MAT frames, so we might already have a partial frame at this
    // point
    m_TrueHDMATState.mat_framesize += dwSize;

    // The MAT metadata counts as padding, if we're scheduled to write any, which mean the start bytes should reduce any
    // further padding.
    if (m_TrueHDMATState.padding > 0)
    {
        // if the header fits into the padding of the last frame, just reduce the amount of needed padding
        if (m_TrueHDMATState.padding > dwSize)
        {
            m_TrueHDMATState.padding -= dwSize;
            m_TrueHDMATState.mat_framesize = 0;
        }
        else // otherwise, consume all padding and set the size of the next MAT frame to the remaining data
        {
            m_TrueHDMATState.mat_framesize = (dwSize - m_TrueHDMATState.padding);
            m_TrueHDMATState.padding = 0;
        }
    }
}

void CLAVAudio::MATWritePadding()
{
    if (m_TrueHDMATState.padding > 0)
    {
        const int remaining{ MATFillDataBuffer(nullptr, m_TrueHDMATState.padding, true) };

        // not all padding could be written to the buffer, write it later
        if (remaining >= 0)
        {
            m_TrueHDMATState.padding = remaining;
            m_TrueHDMATState.mat_framesize = 0;
        }
        else // more padding then requested was written, eg. there was a MAT middle/end marker that needed to be written
        {
            m_TrueHDMATState.padding = 0;
            m_TrueHDMATState.mat_framesize = -remaining;
        }
    }
}

void CLAVAudio::MATAppendData(const BYTE * const p, int size)
{
    const HRESULT hr{ p ? m_bsOutput.Append(p, static_cast<DWORD>(size)) : m_bsOutput.AppendZero(static_cast<DWORD>(size)) };
    if (FAILED(hr))
    {
        return;
    }

    m_TrueHDMATState.mat_framesize += size;
}

int CLAVAudio::MATFillDataBuffer(const BYTE *const p, int size, bool padding)
{
    ASSERT((p || padding));

    if (m_bsOutput.GetCount() >= MAT_BUFFER_LIMIT) {
        return size;
    }

    int remaining{ size };

    // Write MAT middle marker, if needed
    // The MAT middle marker always needs to be in the exact same spot, any audio data will be split.
    // If we're currently writing padding, then the marker will be considered as padding data and reduce the amount of
    // padding still required.
    if ((m_bsOutput.GetCount() <= MAT_POS_MIDDLE) && (m_bsOutput.GetCount() + size > MAT_POS_MIDDLE))
    {
        // write as much data before the middle code as we can
        const int nBytesBefore{ static_cast<int>(MAT_POS_MIDDLE - m_bsOutput.GetCount()) };
        MATAppendData(p, nBytesBefore);
        remaining -= nBytesBefore;

        // write the MAT middle code
        MATAppendData(mat_middle_code.data(), sizeof(mat_middle_code));

        // if we're writing padding, deduct the size of the code from it
        if (padding) {
            remaining -= sizeof(mat_middle_code);
        }

        // write remaining data after the MAT marker
        if (remaining > 0)
        {
            return MATFillDataBuffer(p ? p + nBytesBefore : nullptr, remaining, padding);
        }

        return remaining;
    }

    // not enough room in the buffer to write all the data, write as much as we can and add the MAT footer
    if (m_bsOutput.GetCount() + size >= MAT_BUFFER_LIMIT)
    {
        // write as much data before the middle code as we can
        const int nBytesBefore{ static_cast<int>(MAT_BUFFER_LIMIT - m_bsOutput.GetCount()) };
        MATAppendData(p, nBytesBefore);
        remaining -= nBytesBefore;

        // write the MAT end code
        MATAppendData(mat_end_code.data(), sizeof(mat_end_code));

        ASSERT(m_bsOutput.GetCount() == MAT_BUFFER_SIZE);

        // MAT markers don't displace padding, so reduce the amount of padding
        if (padding) {
            remaining -= sizeof(mat_end_code);
        }

        // any remaining data will be written in future calls
        return remaining;
    }

    MATAppendData(p, size);

    return 0;
}

void CLAVAudio::MATPadAndFlush(HRESULT *hrDeliver)
{
    if (m_bsOutput.GetCount() == 0)
    {
        return;
    }

    if (m_bsOutput.GetCount() < MAT_BUFFER_SIZE)
    {
        const int room{ MAT_BUFFER_LIMIT - static_cast<int>(m_bsOutput.GetCount()) };
        if (room > 0)
        {
            MATFillDataBuffer(nullptr, room, true);
        }
        if ((m_bsOutput.GetCount() > 0U) && (m_bsOutput.GetCount() < MAT_BUFFER_SIZE) &&
            (m_bsOutput.GetCount() <= static_cast<DWORD>(MAT_BUFFER_LIMIT)))
        {
            const int tail{ MAT_BUFFER_LIMIT - static_cast<int>(m_bsOutput.GetCount()) };
            if (tail > 0)
            {
                MATAppendData(nullptr, tail);
            }
            if (m_bsOutput.GetCount() == static_cast<DWORD>(MAT_BUFFER_LIMIT))
            {
                MATAppendData(mat_end_code.data(), static_cast<int>(sizeof(mat_end_code)));
            }
        }
    }

    MATFlushPacket(hrDeliver);
}

void CLAVAudio::MATFlushPacket(HRESULT *hrDeliver)
{
    if (m_bsOutput.GetCount() > 0)
    {
        ASSERT(m_bsOutput.GetCount() == 61440);

        // A MAT burst is one HDMI frame. Its sample count varies when a spike crosses the boundary,
        // and feeding that error into AutoAVSync rewrites the timestamp.
        *hrDeliver = DeliverBitstream(m_nCodecId, m_bsOutput.Ptr(), m_bsOutput.GetCount(), m_rtStartInputCache,
                                      m_rtStopInputCache, true);

        if (FAILED(m_bsOutput.SetSize(0)) && SUCCEEDED(*hrDeliver))
        {
            *hrDeliver = E_OUTOFMEMORY;
        }
    }
}

static bool ParseTrueHDMajorSyncHeaders(const BYTE *p, int buffsize, int &ratebits, std::uint16_t &output_timing,
                                        bool &output_timing_present)
{
    ASSERT(AV_RB32(p + 4) == 0xf8726fba);

    if (buffsize < 32) { return false; }

    // parse major sync and look for a restart header
    int major_sync_size{ 28 };
    if (p[29U] & 1)
    {
        const int extension_size{ p[30U] >> 4 };
        major_sync_size += 2 + extension_size * 2;
    }

    GetBitContext gb;
    init_get_bits8(&gb, p + 4, buffsize - 4);
    skip_bits_long(&gb, 32); // format_sync

    // v(32) format_info
    ratebits = get_bits(&gb, 4); // ratebits
    skip_bits1(&gb);             // 6ch_multichannel_type
    skip_bits1(&gb);             // 8ch_multichannel_type
    skip_bits(&gb, 2);           // reserved

    skip_bits(&gb, 2);  // 2ch_presentation_channel_modifier
    skip_bits(&gb, 2);  // 6ch_presentation_channel_modifier
    skip_bits(&gb, 5);  // 6ch_presentation_channel_assignment
    skip_bits(&gb, 2);  // 8ch_presentation_channel_modifier
    skip_bits(&gb, 13); // 8ch_presentation_channel_assignment

    skip_bits(&gb, 16); // signature
    skip_bits(&gb, 16); // flags
    skip_bits(&gb, 16); // reserved

    skip_bits1(&gb);    // variable_rate
    skip_bits(&gb, 15); // peak_data_rate

    const int num_substreams{ static_cast<int>(get_bits(&gb, 4)) };
    skip_bits_long(&gb, 4 + (major_sync_size - 17) * 8);

    // substream directory
    for (int i{ 0 }; i < num_substreams; ++i)
    {
        if (get_bits_left(&gb) < 16)
        {
            return true;
        }
        const int extra_substream_word{ static_cast<int>(get_bits1(&gb)) };
        skip_bits1(&gb);    // restart_nonexistent
        skip_bits1(&gb);    // crc_present
        skip_bits1(&gb);    // reserved
        skip_bits(&gb, 12); // substream_end_ptr
        if (extra_substream_word)
        {
            if (get_bits_left(&gb) < 16)
            {
                return true;
            }
            skip_bits(&gb, 16); // drc_gain_update, drc_time_update, reserved
        }
    }

    // substream segments
    for (int i{ 0 }; i < num_substreams; ++i)
    {
        if (get_bits_left(&gb) < 1)
        {
            break;
        }
        if (get_bits1(&gb))
        { // block_header_exists
            if (get_bits_left(&gb) < 1)
            {
                break;
            }
            if (get_bits1(&gb))
            { // restart_header_exists
                // 13-bit sync 0x18F5, then the noise-type bit. Anything else is not a timing word.
                constexpr int kRestartSyncBits{ 13 };
                constexpr int kRestartTimingBits{ 16 };
                constexpr unsigned int kRestartSyncWord{ 0x31eaU >> 1U };
                if (get_bits_left(&gb) < (kRestartSyncBits + 1 + kRestartTimingBits))
                {
                    break;
                }
                const unsigned int syncWord{ get_bits(&gb, kRestartSyncBits) };
                if (syncWord == kRestartSyncWord)
                {
                    skip_bits1(&gb); // noise_type
                    output_timing = static_cast<std::uint16_t>(get_bits(&gb, kRestartTimingBits));
                    output_timing_present = true;
                }
            }
            // XXX: Block header
        }
        // XXX: All blocks, all substreams?
        break;
    }

    return true;
}

// output_timing leads the input timing by one access unit. The delta is a signed
// 16-bit sample count, the same conversion the FFmpeg TrueHD IEC 61937 muxer uses.
[[nodiscard]] constexpr int TrueHDOutputInputOffset(const std::uint16_t outputTiming, const std::uint16_t frameSamples,
                                                    const std::uint16_t frameTime) noexcept
{
    const std::uint16_t previousOutput{ static_cast<std::uint16_t>(outputTiming - frameSamples) };
    return static_cast<std::int16_t>(static_cast<std::uint16_t>(previousOutput - frameTime));
}

HRESULT CLAVAudio::BitstreamTrueHD(const BYTE *p, int buffsize, HRESULT *hrDeliver)
{
    // On a high level, a MAT frame consists of a sequence of padded TrueHD frames
    // The size of the padded frame can be determined from the frame time/sequence code in the frame header,
    // since it varies to accommodate spikes in bitrate.
    // In average all frames are always padded to 2560 bytes, so that 24 frames fit in one MAT frame, however
    // due to bitrate spikes single sync frames have been observed to use up to twice that size, in which
    // case they'll be preceded by smaller frames to keep the average bitrate constant.
    // A constant padding to 2560 bytes can work (this is how the ffmpeg spdifenc module works), however
    // high-bitrate streams can overshoot this size and therefor require proper handling of dynamic padding.
    // A MAT marker can still push one Atmos access unit past the slot its timing word reserved. That
    // overrun is carried forward and repaid from later spare padding, instead of leaving every following
    // sample late on the HDMI clock.

    std::uint16_t output_timing{ 0U };
    bool bOutputTimingPresent{ false };

    // get the ratebits and output timing from the sync frame
    if (AV_RB32(p + 4) == 0xf8726fba)
    {
        if (ParseTrueHDMajorSyncHeaders(p, buffsize, m_TrueHDMATState.ratebits, output_timing, bOutputTimingPresent) ==
            false) {
            return E_FAIL;
        }
    }
    else if (m_TrueHDMATState.prev_frametime_valid == false)
    {
        // only start streaming on a major sync frame
        m_rtBitstreamCache = AV_NOPTS_VALUE;
        return S_FALSE;
    }

    const std::uint16_t frame_time{ AV_RB16(p + 2) };

    const int rateShift{ m_TrueHDMATState.ratebits & 7 };
    const std::uint16_t frame_samples{ static_cast<std::uint16_t>(40U << rateShift) };
    const int bytesPerSample{ 64 >> rateShift };
    constexpr int kTrueHDMaxPadding{ 61424 * 2 };
    bool discontinuity{ false };

    m_TrueHDMATState.output_timing += frame_samples;
    if (bOutputTimingPresent)
    {
        if (m_TrueHDMATState.output_timing_valid && (output_timing != m_TrueHDMATState.output_timing))
        {
            discontinuity = true;
            m_TrueHDMATState.prev_frametime_valid = false;

            const int currentOffset{ TrueHDOutputInputOffset(output_timing, frame_samples, frame_time) };
            const int nominalSpacing{ static_cast<int>(frame_samples) * bytesPerSample };
            // previousPadding already includes any unpaid size vs the last access unit. Do not also
            // subtract paddingDebt here — that debt is the same overrun and would short the splice pad.
            const int previousPadding{ (m_TrueHDMATState.prev_mat_framesize != 0U)
                                             ? (nominalSpacing - static_cast<int>(m_TrueHDMATState.prev_mat_framesize))
                                             : 0 };
            const int totalPadding{ previousPadding + ((m_TrueHDMATState.nOutputTimeOffset - currentOffset) * bytesPerSample) };

            // A negative result is time we could not pull forward. Keep it as debt when it is only an
            // overrun, so later spare padding can repay it. A multi-frame timing word is not a real gap.
            if ((totalPadding >= 0) && (totalPadding <= kTrueHDMaxPadding))
            {
                m_TrueHDMATState.paddingDebt = 0;
                if (totalPadding > 0)
                {
                    m_TrueHDMATState.padding += static_cast<DWORD>(totalPadding);
                }
                DbgLog((LOG_TRACE, 10, _T("BitstreamTrueHD(): Carrying forward %d padding (offset %d -> %d)"),
                        totalPadding, m_TrueHDMATState.nOutputTimeOffset, currentOffset));
            }
            else if ((totalPadding < 0) && ((-totalPadding) <= kTrueHDMaxPadding))
            {
                m_TrueHDMATState.paddingDebt = -totalPadding;
                DbgLog((LOG_TRACE, 10, _T("BitstreamTrueHD(): Discontinuity overrun of %d bytes (offset %d -> %d)"),
                        m_TrueHDMATState.paddingDebt, m_TrueHDMATState.nOutputTimeOffset, currentOffset));
            }
            else
            {
                // The timing word is not a recoverable slot gap. Drop stale debt so later frames
                // are not kept short after the splice.
                m_TrueHDMATState.paddingDebt = 0;
                DbgLog((LOG_TRACE, 10, _T("BitstreamTrueHD(): Ignoring discontinuity padding %d (offset %d -> %d)"),
                        totalPadding, m_TrueHDMATState.nOutputTimeOffset, currentOffset));
            }
        }
        m_TrueHDMATState.output_timing = output_timing;
        m_TrueHDMATState.output_timing_valid = true;
    }

    // The discontinuity path already includes the nominal gap. Adding it again would double the pad.
    if (!discontinuity)
    {
        // The slot for the previous frame is the input-timing gap. A MAT marker or a bitrate spike can
        // make that frame larger than the slot. Repay the extra from later gaps instead of padding up
        // to the next sample and leaving the HDMI stream late.
        if (m_TrueHDMATState.prev_frametime_valid && (bytesPerSample > 0))
        {
            const std::uint16_t sampleDelta{ static_cast<std::uint16_t>(frame_time - m_TrueHDMATState.prev_frametime) };
            const int slotBytes{ static_cast<int>(sampleDelta) * bytesPerSample };
            int slotPadding{ slotBytes - static_cast<int>(m_TrueHDMATState.prev_mat_framesize) };
            if (slotPadding > kTrueHDMaxPadding)
            {
                slotPadding = 0;
            }

            int framePadding{ slotPadding - m_TrueHDMATState.paddingDebt };
            if (framePadding < 0)
            {
                // Cap the carry at two MAT frames. Beyond that the timing word is not a real overrun,
                // and repaying it would pull later audio forward by a noticeable amount.
                int unpaid{ -framePadding };
                if (unpaid > kTrueHDMaxPadding)
                {
                    unpaid = kTrueHDMaxPadding;
                }
                m_TrueHDMATState.paddingDebt = unpaid;
                DbgLog((LOG_TRACE, 10, _T("BitstreamTrueHD(): Carrying %d bytes of slot overrun"),
                        m_TrueHDMATState.paddingDebt));
                framePadding = 0;
            }
            else
            {
                m_TrueHDMATState.paddingDebt = 0;
            }

            if (framePadding > 0)
            {
                m_TrueHDMATState.padding += static_cast<DWORD>(framePadding);
            }
        }
    }

    // Signed 16-bit output-minus-input delta, including a negative correction the next discontinuity can apply.
    if (m_TrueHDMATState.output_timing_valid)
    {
        m_TrueHDMATState.nOutputTimeOffset =
            TrueHDOutputInputOffset(m_TrueHDMATState.output_timing, frame_samples, frame_time);
    }

    // store frame time of the previous frame
    m_TrueHDMATState.prev_frametime = frame_time;
    m_TrueHDMATState.prev_frametime_valid = true;

    // Write the MAT header into the fresh buffer
    if (m_bsOutput.GetCount() == 0)
    {
        MATWriteHeader();

        // initial header, don't count it for the frame size
        if (m_TrueHDMATState.init == false)
        {
            m_TrueHDMATState.init = true;
            m_TrueHDMATState.mat_framesize = 0;
        }
    }

    // write padding of the previous frame (if any)
    while (m_TrueHDMATState.padding > 0)
    {
        MATWritePadding();

        ASSERT(((m_TrueHDMATState.padding == 0) || (m_bsOutput.GetCount() == MAT_BUFFER_SIZE)));

        // Buffer is full, submit it
        if (m_bsOutput.GetCount() == MAT_BUFFER_SIZE)
        {
            MATFlushPacket(hrDeliver);

            // and setup a new buffer
            MATWriteHeader();
        }
    }

    // write actual audio data to the buffer
    int remaining{ MATFillDataBuffer(p, buffsize) };

    // not all data could be written, or the buffer is full
    if (remaining || (m_bsOutput.GetCount() == MAT_BUFFER_SIZE))
    {
        // flush out old data
        MATFlushPacket(hrDeliver);

        if (remaining)
        {
            // .. setup a new buffer
            MATWriteHeader();

            // and write the remaining data
            remaining = MATFillDataBuffer(p + (buffsize - remaining), remaining);

            ASSERT(remaining == 0);
        }
    }

    // store the size of the current MAT frame, so we can add padding later
    m_TrueHDMATState.prev_mat_framesize = m_TrueHDMATState.mat_framesize;
    m_TrueHDMATState.mat_framesize = 0;

    return S_OK;
}
