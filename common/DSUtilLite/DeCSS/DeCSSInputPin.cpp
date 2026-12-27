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
 */

#include "stdafx.h"

#include "DeCSSInputPin.h"

#include "../DShowUtil.h"
#include "CSSauth.h"
#include "CSSscramble.h"

#ifdef _WIN32
#include <dvdmedia.h>
#include <ks.h>
#include <ksmedia.h>
#endif

#include <array>
#include <cstddef>
#include <cstring>


//
// CDeCSSPinHelper
//

CDeCSSPinHelper::CDeCSSPinHelper()
{
    m_varient = -1;
    std::memset(m_Challenge, 0, sizeof(m_Challenge));
    std::memset(m_KeyCheck, 0, sizeof(m_KeyCheck));
    std::memset(m_DiscKey, 0, sizeof(m_DiscKey));
    std::memset(m_TitleKey, 0, sizeof(m_TitleKey));
}

void CDeCSSPinHelper::Decrypt(IMediaSample *pSample)
{
    const long len{ pSample->GetActualDataLength() };

    BYTE *p{ nullptr };
    if ((SUCCEEDED(pSample->GetPointer(&p))) && (len > 0))
    {
        if ((m_mt.majortype == MEDIATYPE_DVD_ENCRYPTED_PACK) && (len == 2048) && (p[0x14] & 0x30))
        {
            CSSdescramble(p, m_TitleKey);
            p[0x14] &= ~0x30;

            IMediaSample2 *pMS2{ nullptr };
            if ((SUCCEEDED(pSample->QueryInterface(&pMS2))) && pMS2)
            {
                AM_SAMPLE2_PROPERTIES props;
                std::memset(&props, 0, sizeof(props));
                if ((SUCCEEDED(pMS2->GetProperties(sizeof(props), reinterpret_cast<BYTE *>(&props)))) &&
                    (props.dwTypeSpecificFlags & AM_UseNewCSSKey))
                {
                    props.dwTypeSpecificFlags &= ~AM_UseNewCSSKey;
                    pMS2->SetProperties(sizeof(props), reinterpret_cast<BYTE *>(&props));
                }
                pMS2->Release();
            }
        }
    }
}

void CDeCSSPinHelper::StripPacket(BYTE *&p, long &len)
{
    GUID majortype{ m_mt.majortype };
    const GUID subtype{ m_mt.subtype };

    auto drop{ [&]() { len = 0; } };

    if ((majortype == MEDIATYPE_MPEG2_PACK) || (majortype == MEDIATYPE_DVD_ENCRYPTED_PACK))
    {
        if ((len >= 4) && (*reinterpret_cast<DWORD *>(p) == 0xba010000))
        { // MEDIATYPE_*_PACK
            if (len < 14)
            {
                drop();
                return;
            }
            len -= 14;
            p += 14;
            const int stuffing{ p[-1] & 7 };
            if (len < stuffing)
            {
                drop();
                return;
            }
            len -= stuffing;
            p += stuffing;
            majortype = MEDIATYPE_MPEG2_PES;
        }
    }

    if (majortype == MEDIATYPE_MPEG2_PES)
    {
        if ((len >= 4) && (*reinterpret_cast<DWORD *>(p) == 0xbb010000))
        {
            if (len < 6)
            {
                drop();
                return;
            }
            len -= 4;
            p += 4;
            const int hdrlen{ ((p[0U] << 8) | p[1U]) + 2 };
            if ((hdrlen < 2) || (len < hdrlen))
            {
                drop();
                return;
            }
            len -= hdrlen;
            p += hdrlen;
        }

        if ((len >= 4) && (((*reinterpret_cast<DWORD *>(p) & 0xf0ffffff) == 0xe0010000) || ((*reinterpret_cast<DWORD *>(p) & 0xe0ffffff) == 0xc0010000) ||
                        ((*reinterpret_cast<DWORD *>(p) & 0xbdffffff) == 0xbd010000)))
        { // PES
            const bool ps1{ (*reinterpret_cast<DWORD *>(p) & 0xbdffffff) == 0xbd010000 };

            len -= 4;
            p += 4;
            if (len < 2)
            {
                drop();
                return;
            }
            std::size_t expected{ static_cast<std::size_t>((p[0U] << 8) | p[1U]) };
            len -= 2;
            p += 2;
            BYTE * p0{ p };

            for (int i{ 0 }; (i < 16) && (len > 0) && (*p == 0xff); ++i, --len, ++p)
            {
                ;
            }
            if (len <= 0)
            {
                drop();
                return;
            }

            if ((*p & 0xc0) == 0x80)
            { // mpeg2
                if (len < 3)
                {
                    drop();
                    return;
                }
                len -= 2;
                p += 2;
                const long pesHdr{ static_cast<long>(*p) + 1 };
                if (len < pesHdr)
                {
                    drop();
                    return;
                }
                len -= pesHdr;
                p += pesHdr;
            }
            else
            { // mpeg1
                if ((*p & 0xc0) == 0x40)
                {
                    if (len < 2)
                    {
                        drop();
                        return;
                    }
                    len -= 2;
                    p += 2;
                    if (len <= 0)
                    {
                        drop();
                        return;
                    }
                }

                if (((*p & 0x30) == 0x30) || ((*p & 0x30) == 0x20))
                {
                    const bool pts{ (*p & 0x20) != 0 };
                    const bool dts{ (*p & 0x10) != 0 };
                    const long advance{ dts ? 10 : 5 };
                    if (len < advance)
                    {
                        drop();
                        return;
                    }
                    if (pts)
                    {
                        len -= 5;
                    }
                    p += 5;
                    if (dts)
                    {
                        ASSERT((*p & 0xf0) == 0x10);
                        len -= 5;
                        p += 5;
                    }
                }
                else
                {
                    if (len < 1)
                    {
                        drop();
                        return;
                    }
                    --len;
                    ++p;
                }
            }

            if (ps1)
            {
                if (len < 1)
                {
                    drop();
                    return;
                }
                --len;
                ++p;
                if (subtype == MEDIASUBTYPE_DVD_LPCM_AUDIO)
                {
                    if (len < 6)
                    {
                        drop();
                        return;
                    }
                    len -= 6;
                    p += 6;
                }
                else if ((subtype == MEDIASUBTYPE_DOLBY_AC3) || (subtype == FOURCCMap(0x2000)) ||
                         (subtype == MEDIASUBTYPE_DTS) || (subtype == FOURCCMap(0x2001)))
                {
                    if (len < 3)
                    {
                        drop();
                        return;
                    }
                    len -= 3;
                    p += 3;
                }
            }

            if (expected > 0)
            {
                const std::size_t consumed{ static_cast<std::size_t>(p - p0) };
                if (consumed > expected)
                {
                    len = 0;
                }
                else
                {
                    expected -= consumed;
                    len = min(static_cast<long>(expected), len);
                }
            }
        }

        if (len < 0)
        {
            ASSERT(0);
            len = 0;
        }
    }
}

// IKsPropertySet

STDMETHODIMP CDeCSSPinHelper::Set(REFGUID PropSet, ULONG Id, [[maybe_unused]] LPVOID pInstanceData, [[maybe_unused]] ULONG InstanceLength,
                                  LPVOID pPropertyData, [[maybe_unused]] ULONG DataLength)
{
    if (PropSet != AM_KSPROPSETID_CopyProt)
    {
        return E_NOTIMPL;
    }

    switch (Id)
    {
    case AM_PROPERTY_COPY_MACROVISION: break;
    case AM_PROPERTY_DVDCOPY_CHLG_KEY: { // 3. auth: receive drive nonce word, also store and encrypt the buskey made up
                                         // of the two nonce words
        AM_DVDCOPY_CHLGKEY * pChlgKey{ reinterpret_cast<AM_DVDCOPY_CHLGKEY *>(pPropertyData) };
        for (int i{ 0 }; i < 10; ++i)
        {
            m_Challenge[i] = pChlgKey->ChlgKey[9 - i];
        }

        CSSkey2(m_varient, m_Challenge, &m_Key[5U]);

        CSSbuskey(m_varient, m_Key, m_KeyCheck);
    }
    break;
    case AM_PROPERTY_DVDCOPY_DISC_KEY: { // 5. receive the disckey
        AM_DVDCOPY_DISCKEY *pDiscKey{
            reinterpret_cast<AM_DVDCOPY_DISCKEY *>(pPropertyData) }; // pDiscKey->DiscKey holds the disckey encrypted with itself and the
                                                 // 408 disckeys encrypted with the playerkeys

        bool fSuccess{ false };

        for (int j{ 0 }; j < g_nPlayerKeys; ++j)
        {
            for (int k{ 1 }; k < 409; ++k)
            {
                std::array<BYTE, 6U> DiscKey{};
                for (int i{ 0 }; i < 5; ++i)
                {
                    DiscKey[i] = pDiscKey->DiscKey[k * 5 + i] ^ m_KeyCheck[4 - i];
                }
                DiscKey[5U] = 0;

                CSSdisckey(DiscKey.data(), g_PlayerKeys[j]);

                std::array<BYTE, 6U> Hash{};
                for (int i{ 0 }; i < 5; ++i)
                {
                    Hash[i] = pDiscKey->DiscKey[i] ^ m_KeyCheck[4 - i];
                }
                Hash[5U] = 0;

                CSSdisckey(Hash.data(), DiscKey.data());

                if (!std::memcmp(Hash.data(), DiscKey.data(), 6))
                {
                    std::memcpy(m_DiscKey, DiscKey.data(), 6);
                    j = g_nPlayerKeys;
                    fSuccess = true;
                    break;
                }
            }
        }

        if (!fSuccess)
        {
            return E_FAIL;
        }
    }
    break;
    case AM_PROPERTY_DVDCOPY_DVD_KEY1: { // 2. auth: receive our drive-encrypted nonce word and decrypt it for
                                         // verification
        AM_DVDCOPY_BUSKEY * pKey1{ reinterpret_cast<AM_DVDCOPY_BUSKEY *>(pPropertyData) };
        for (int i{ 0 }; i < 5; ++i)
        {
            m_Key[i] = pKey1->BusKey[4 - i];
        }

        m_varient = -1;

        for (int i{ 31 }; i >= 0; --i)
        {
            CSSkey1(i, m_Challenge, m_KeyCheck);

            if (std::memcmp(m_KeyCheck, &m_Key[0U], 5) == 0)
            {
                m_varient = i;
            }
        }
    }
    break;
    case AM_PROPERTY_DVDCOPY_REGION: break;
    case AM_PROPERTY_DVDCOPY_SET_COPY_STATE: break;
    case AM_PROPERTY_DVDCOPY_TITLE_KEY: { // 6. receive the title key and decrypt it with the disc key
        AM_DVDCOPY_TITLEKEY * pTitleKey{ reinterpret_cast<AM_DVDCOPY_TITLEKEY *>(pPropertyData) };
        for (int i{ 0 }; i < 5; ++i)
        {
            m_TitleKey[i] = pTitleKey->TitleKey[i] ^ m_KeyCheck[4 - i];
        }
        m_TitleKey[5U] = 0;
        CSStitlekey(m_TitleKey, m_DiscKey);
    }
    break;
    default: return E_PROP_ID_UNSUPPORTED;
    }

    return S_OK;
}

STDMETHODIMP CDeCSSPinHelper::Get(REFGUID PropSet, ULONG Id, [[maybe_unused]] LPVOID pInstanceData, [[maybe_unused]] ULONG InstanceLength,
                                  LPVOID pPropertyData, [[maybe_unused]] ULONG DataLength, ULONG *pBytesReturned)
{
    if (PropSet != AM_KSPROPSETID_CopyProt)
    {
        return E_NOTIMPL;
    }

    switch (Id)
    {
    case AM_PROPERTY_DVDCOPY_CHLG_KEY: { // 1. auth: send our nonce word
        AM_DVDCOPY_CHLGKEY * pChlgKey{ reinterpret_cast<AM_DVDCOPY_CHLGKEY *>(pPropertyData) };
        for (int i{ 0 }; i < 10; ++i)
        {
            pChlgKey->ChlgKey[i] = static_cast<BYTE>(9 - (m_Challenge[i] = static_cast<BYTE>(i)));
        }
        *pBytesReturned = sizeof(AM_DVDCOPY_CHLGKEY);
    }
    break;
    case AM_PROPERTY_DVDCOPY_DEC_KEY2: { // 4. auth: send back the encrypted drive nonce word to finish the
                                         // authentication
        AM_DVDCOPY_BUSKEY * pKey2{ reinterpret_cast<AM_DVDCOPY_BUSKEY *>(pPropertyData) };
        for (int i{ 0 }; i < 5; ++i)
        {
            pKey2->BusKey[4 - i] = m_Key[5 + i];
        }
        *pBytesReturned = sizeof(AM_DVDCOPY_BUSKEY);
    }
    break;
    case AM_PROPERTY_DVDCOPY_REGION: {
        DVD_REGION * pRegion{ reinterpret_cast<DVD_REGION *>(pPropertyData) };
        pRegion->RegionData = 0;
        pRegion->SystemRegion = 0;
        *pBytesReturned = sizeof(DVD_REGION);
    }
    break;
    case AM_PROPERTY_DVDCOPY_SET_COPY_STATE: {
        AM_DVDCOPY_SET_COPY_STATE * pState{ reinterpret_cast<AM_DVDCOPY_SET_COPY_STATE *>(pPropertyData) };
        pState->DVDCopyState = AM_DVDCOPYSTATE_AUTHENTICATION_REQUIRED;
        *pBytesReturned = sizeof(AM_DVDCOPY_SET_COPY_STATE);
    }
    break;
    default: return E_PROP_ID_UNSUPPORTED;
    }

    return S_OK;
}

STDMETHODIMP CDeCSSPinHelper::QuerySupported(REFGUID PropSet, ULONG Id, ULONG *pTypeSupport)
{
    if (PropSet != AM_KSPROPSETID_CopyProt)
    {
        return E_NOTIMPL;
    }

    switch (Id)
    {
    case AM_PROPERTY_COPY_MACROVISION: *pTypeSupport = KSPROPERTY_SUPPORT_SET; break;
    case AM_PROPERTY_DVDCOPY_CHLG_KEY: *pTypeSupport = KSPROPERTY_SUPPORT_GET | KSPROPERTY_SUPPORT_SET; break;
    case AM_PROPERTY_DVDCOPY_DEC_KEY2: *pTypeSupport = KSPROPERTY_SUPPORT_GET; break;
    case AM_PROPERTY_DVDCOPY_DISC_KEY: *pTypeSupport = KSPROPERTY_SUPPORT_SET; break;
    case AM_PROPERTY_DVDCOPY_DVD_KEY1: *pTypeSupport = KSPROPERTY_SUPPORT_SET; break;
    case AM_PROPERTY_DVDCOPY_REGION: *pTypeSupport = KSPROPERTY_SUPPORT_GET | KSPROPERTY_SUPPORT_SET; break;
    case AM_PROPERTY_DVDCOPY_SET_COPY_STATE: *pTypeSupport = KSPROPERTY_SUPPORT_GET | KSPROPERTY_SUPPORT_SET; break;
    case AM_PROPERTY_DVDCOPY_TITLE_KEY: *pTypeSupport = KSPROPERTY_SUPPORT_SET; break;
    default: return E_PROP_ID_UNSUPPORTED;
    }

    return S_OK;
}

//
// CDeCSSTransformInputPin
//

CDeCSSTransformInputPin::CDeCSSTransformInputPin(TCHAR *pObjectName, CTransformFilter *pFilter, HRESULT *phr,
                                                 LPWSTR pName)
    : CTransformInputPin(pObjectName, pFilter, phr, pName)
    , CDeCSSPinHelper{}
{
}

STDMETHODIMP CDeCSSTransformInputPin::NonDelegatingQueryInterface(REFIID riid, void **ppv)
{
    CheckPointer(ppv, E_POINTER);

    return QI(IKsPropertySet) __super::NonDelegatingQueryInterface(riid, ppv);
}

STDMETHODIMP CDeCSSTransformInputPin::Receive(IMediaSample *pSample)
{
    Decrypt(pSample);
    return __super::Receive(pSample);
}

HRESULT CDeCSSTransformInputPin::SetMediaType(const CMediaType *pmt)
{
    SetCSSMediaType(pmt);
    return __super::SetMediaType(pmt);
}
