#pragma once

#include <cstdint>
#include <vector>

class BitWriter
{
  public:
    void write(const std::uint32_t value, const unsigned bits)
    {
        for (unsigned i{ bits }; i > 0U; --i)
        {
            const unsigned bit{ (value >> (i - 1U)) & 1U };
            m_cur = static_cast<std::uint8_t>((m_cur << 1) | bit);
            ++m_filled;
            if (m_filled == 8U)
            {
                m_bytes.push_back(m_cur);
                m_cur = 0;
                m_filled = 0;
            }
        }
    }

    void write_ue(std::uint32_t value)
    {
        ++value;
        unsigned bits{ 0U };
        std::uint32_t tmp{ value };
        while (tmp > 0U)
        {
            ++bits;
            tmp >>= 1;
        }
        write(0, bits - 1U);
        write(value, bits);
    }

    void write_se(const int value)
    {
        if (value <= 0)
        {
            write_ue(static_cast<std::uint32_t>(-2 * value));
        }
        else
        {
            write_ue(static_cast<std::uint32_t>((2 * value) - 1));
        }
    }

    void rbsp_trailing()
    {
        write(1, 1);
        while (m_filled != 0U)
        {
            write(0, 1);
        }
    }

    void pad()
    {
        while (m_filled != 0U)
        {
            write(0, 1);
        }
    }

    [[nodiscard]] const std::vector<std::uint8_t> &bytes() const
    {
        return m_bytes;
    }

  private:
    std::vector<std::uint8_t> m_bytes;
    std::uint8_t m_cur{ 0 };
    unsigned m_filled{ 0U };
};
