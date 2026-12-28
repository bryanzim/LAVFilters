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

#pragma once

#include <array>
#include <cstddef>
#include <cstring>

#define LOG_BUF_LEN 2048
inline void lavf_log_callback(void *ptr, int level, const char *fmt, va_list vl)
{
    static int print_prefix{ 1 };
    static int count;
    static std::array<char, LOG_BUF_LEN> line{};
    static std::array<char, LOG_BUF_LEN> prev{};

    if (level > AV_LOG_VERBOSE) {
        return;
    }

    av_log_format_line(ptr, level, fmt, vl, line.data(), static_cast<int>(line.size()), &print_prefix);

    if (print_prefix && !std::strcmp(line.data(), prev.data()))
    {
        ++count;
        return;
    }
    if (count > 0)
    {
        DbgLog((LOG_CUSTOM1, level, L"    Last message repeated %d times", count));
        count = 0;
    }
    const std::size_t len{ strnlen_s(line.data(), line.size()) };
    if ((len > 0U) && (line[len - 1U] == '\n'))
    {
        line[len - 1U] = 0;
    }

    DbgLog((LOG_CUSTOM1, level, L"%S", line.data()));
    ::strncpy_s(prev.data(), prev.size(), line.data(), _TRUNCATE);
}
