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

#include <cstring>

class CLAVSubRect : public IUnknown
{
  public:
    explicit CLAVSubRect()
    {
        std::memset(&position, 0, sizeof(position));
        std::memset(&size, 0, sizeof(size));
    }
    virtual ~CLAVSubRect()
    {
        SAFE_CO_FREE(pixels);
        SAFE_CO_FREE(pixelsPal);
    }

    // IUnknown
    STDMETHODIMP QueryInterface(REFIID riid, void **ppvObject)
    {
        if (riid == IID_IUnknown)
        {
            AddRef();
            *ppvObject = static_cast<IUnknown *>(this);
        }
        else
        {
            return E_NOINTERFACE;
        }
        return S_OK;
    }
    STDMETHODIMP_(ULONG) AddRef()
    {
        const ULONG lRef{ InterlockedIncrement(&m_cRef) };
        return max(static_cast<ULONG>(lRef), 1ul);
    }
    STDMETHODIMP_(ULONG) Release()
    {
        const ULONG lRef{ InterlockedDecrement(&m_cRef) };
        if (lRef == 0)
        {
            ++m_cRef;
            delete this;
            return 0;
        }
        return max(static_cast<ULONG>(lRef), 1ul);
    }

    // Reset the reference count to 0, can be used after a copy-constructor
    STDMETHODIMP ResetRefCount()
    {
        m_cRef = 0ul;
        return S_OK;
    }

  public:
    REFERENCE_TIME rtStart{ static_cast<REFERENCE_TIME>(AV_NOPTS_VALUE) }; ///< Start Time
    REFERENCE_TIME rtStop{ static_cast<REFERENCE_TIME>(AV_NOPTS_VALUE) };  ///< Stop time
    ULONGLONG id{ 0U };                        ///< Unique Identifier (same ID = same subtitle)
    POINT position;                          ///< Position (relative to outputRect)
    SIZE size;                               ///< Size
    LPVOID pixels{ nullptr };                 ///< Pixel Data
    LPVOID pixelsPal{ nullptr };              ///< Pixel Data (in paletted form, required by dvd HLI)
    int pitch{ 0 };                           ///< Pitch of the subtitle lines
    bool forced{ false };                     ///< Forced/Menu

    bool freePixels{ false }; ///< If true, pixel data is free'ed upon destroy

  private:
    ULONG m_cRef{ 0U };
};

class CLAVSubtitleFrame
    : public ISubRenderFrame
    , public CUnknown
{
  public:
    explicit CLAVSubtitleFrame();
    virtual ~CLAVSubtitleFrame(void);
    DECLARE_IUNKNOWN;

    // ISubRenderFrame
    STDMETHODIMP GetOutputRect(RECT *outputRect);
    STDMETHODIMP GetClipRect(RECT *clipRect);
    STDMETHODIMP GetBitmapCount(int *count);
    STDMETHODIMP GetBitmap(int index, ULONGLONG *id, POINT *position, SIZE *size, LPCVOID *pixels, int *pitch);

    STDMETHODIMP SetOutputRect(RECT outputRect);
    STDMETHODIMP SetClipRect(RECT clipRect);
    STDMETHODIMP AddBitmap(CLAVSubRect *subRect);

    [[nodiscard]] constexpr BOOL Empty() const noexcept { return m_NumBitmaps == 0; };

  private:
    RECT m_outputRect;
    RECT m_clipRect;

    CLAVSubRect **m_Bitmaps{ nullptr };
    int m_NumBitmaps{ 0 };
};
