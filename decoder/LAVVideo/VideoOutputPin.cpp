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

#include "VideoOutputPin.h"

#include "LAVVideo.h"
#include "moreuuids.h"


CVideoOutputPin::CVideoOutputPin(LPCTSTR pObjectName, CLAVVideo *pFilter, HRESULT *phr, LPCWSTR pName)
    : CTransformOutputPin(pObjectName, static_cast<CTransformFilter *>(pFilter), phr, pName)
    , m_pFilter{pFilter}
{
}

CVideoOutputPin::~CVideoOutputPin()
{
}

HRESULT CVideoOutputPin::InitAllocator(IMemAllocator **ppAlloc)
{
    HRESULT hr{ S_FALSE };
    hr = m_pFilter->m_Decoder.InitAllocator(ppAlloc);

    if (hr != S_OK) {
        hr = __super::InitAllocator(ppAlloc);
    }

    return hr;
}

HRESULT CVideoOutputPin::DecideAllocator(IMemInputPin *pPin, IMemAllocator **ppAlloc)
{
    CheckPointer(pPin, E_POINTER);
    CheckPointer(ppAlloc, E_POINTER);
    *ppAlloc = nullptr;

    m_pFilter->RefreshMadVRFlags();

    // Copy-back into madVR: madVR's allocator leaves samples outstanding across
    // seek flush and GetDeliveryBuffer deadlocks. Our CMemAllocator returns
    // buffers immediately; madVR copies on Receive. Never fall back.
    if (m_pFilter->m_bMadVR || m_pFilter->m_bJRVR)
    {
        ALLOCATOR_PROPERTIES prop{};
        pPin->GetAllocatorRequirements(&prop);
        if (prop.cbAlign == 0)
        {
            prop.cbAlign = 1;
        }

        HRESULT hr{ InitAllocator(ppAlloc) };
        if (FAILED(hr) || (*ppAlloc == nullptr))
        {
            if (*ppAlloc != nullptr)
            {
                (*ppAlloc)->Release();
                *ppAlloc = nullptr;
            }
            DbgLog((LOG_TRACE, 10,
                    L"CVideoOutputPin::DecideAllocator(): LAV allocator init failed for madVR (%x)", hr));
            return FAILED(hr) ? hr : E_FAIL;
        }

        hr = m_pFilter->DecideBufferSize(*ppAlloc, &prop);
        if (FAILED(hr))
        {
            (*ppAlloc)->Release();
            *ppAlloc = nullptr;
            DbgLog((LOG_TRACE, 10,
                    L"CVideoOutputPin::DecideAllocator(): DecideBufferSize failed for madVR (%x)", hr));
            return hr;
        }

        hr = pPin->NotifyAllocator(*ppAlloc, FALSE);
        if (FAILED(hr))
        {
            (*ppAlloc)->Release();
            *ppAlloc = nullptr;
            DbgLog((LOG_TRACE, 10,
                    L"CVideoOutputPin::DecideAllocator(): madVR rejected LAV allocator (%x)", hr));
            return hr;
        }

        DbgLog((LOG_TRACE, 10, L"CVideoOutputPin::DecideAllocator(): Using LAV allocator for madVR"));
        return S_OK;
    }

    return __super::DecideAllocator(pPin, ppAlloc);
}
