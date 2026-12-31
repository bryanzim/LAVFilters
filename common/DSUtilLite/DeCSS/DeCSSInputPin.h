/*
 *      Copyright (C) 2003-2006 Gabest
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
 */

#pragma once

#include <array>

class CDeCSSPinHelper : public IKsPropertySet
{
    int m_varient{ 0 };
    std::array<BYTE, 10U> m_Challenge{};
    std::array<BYTE, 5U> m_KeyCheck{};
    std::array<BYTE, 10U> m_Key{};
    std::array<BYTE, 6U> m_DiscKey{};
    std::array<BYTE, 6U> m_TitleKey{};

    CMediaType m_mt;

  public:
    explicit CDeCSSPinHelper();

    void Decrypt(IMediaSample *pSample);
    void StripPacket(BYTE *&p, long &len);

    void SetCSSMediaType(const CMediaType *pmt) { m_mt = *pmt; }

    // IKsPropertySet
    STDMETHODIMP Set(REFGUID PropSet, ULONG Id, LPVOID InstanceData, ULONG InstanceLength, LPVOID PropertyData,
                     ULONG DataLength);
    STDMETHODIMP Get(REFGUID PropSet, ULONG Id, LPVOID InstanceData, ULONG InstanceLength, LPVOID PropertyData,
                     ULONG DataLength, ULONG *pBytesReturned);
    STDMETHODIMP QuerySupported(REFGUID PropSet, ULONG Id, ULONG *pTypeSupport);
};

class CDeCSSTransformInputPin
    : public CTransformInputPin
    , public CDeCSSPinHelper
{
  public:
    CDeCSSTransformInputPin(LPCTSTR pObjectName, CTransformFilter *pFilter, HRESULT *phr, LPCWSTR pName);

    DECLARE_IUNKNOWN
    STDMETHODIMP NonDelegatingQueryInterface(REFIID riid, void **ppv);

    // IMemInputPin
    STDMETHODIMP Receive(IMediaSample *pSample);
    HRESULT SetMediaType(const CMediaType *pmt);
};
