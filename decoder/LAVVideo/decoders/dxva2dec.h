/*
 *      Copyright (C) 2011-2021 Hendrik Leppkes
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
#include "avcodec.h"
#include "DecBase.h"

#include <array>
#include <cstdint>


#include "libavcodec/dxva2.h"

#define DXVA2_MAX_SURFACES 64
#define DXVA2_QUEUE_SURFACES 4

typedef HRESULT WINAPI pDirect3DCreate9Ex(UINT, IDirect3D9Ex **);
typedef HRESULT WINAPI pCreateDeviceManager9(UINT *pResetToken, IDirect3DDeviceManager9 **);

struct d3d_surface_t
{
    int index{ 0 };
    bool used{ false };
    // Allocated while draining. The surface is still the ColorFill, so delivering it replaces the last picture.
    bool allocatedDuringDrain{ false };
    LPDIRECT3DSURFACE9 d3d;
    std::uint64_t age;
};

class CDXVA2SurfaceAllocator;

class CDecDXVA2 : public CDecAvcodec
{
  public:
    explicit CDecDXVA2();
    virtual ~CDecDXVA2(void);

    // ILAVDecoder
    STDMETHODIMP InitDecoder(AVCodecID codec, const CMediaType *pmt, const MediaSideDataFFMpeg *pSideData);
    STDMETHODIMP GetPixelFormat(LAVPixelFormat *pPix, int *pBpp, LAVPixelFormat *pPixSoftware);
    STDMETHODIMP Flush();
    STDMETHODIMP EndOfStream();

    STDMETHODIMP InitAllocator(IMemAllocator **ppAlloc);
    STDMETHODIMP PostConnect(IPin *pPin);
    STDMETHODIMP_(long) GetBufferCount(long *pMaxBuffers = nullptr);
    STDMETHODIMP_(const WCHAR *) GetDecoderName()
    {
        return m_bNative ? L"dxva2n" : (m_bDirect ? L"dxva2cb direct" : L"dxva2cb");
    }
    STDMETHODIMP HasThreadSafeBuffers() { return m_bNative ? S_FALSE : S_OK; }
    STDMETHODIMP SetDirectOutput(BOOL bDirect)
    {
        m_bDirect = bDirect;
        return S_OK;
    }
    STDMETHODIMP_(DWORD) GetHWAccelNumDevices();
    STDMETHODIMP GetHWAccelDeviceInfo(DWORD dwIndex, BSTR *pstrDeviceName, DWORD *dwDeviceIdentifier);
    STDMETHODIMP GetHWAccelActiveDevice(BSTR *pstrDeviceName);

    // CDecBase
    STDMETHODIMP Init();

    HRESULT SetNativeMode(BOOL bNative)
    {
        m_bNative = bNative;
        return S_OK;
    }

  protected:
    HRESULT AdditionaDecoderInit();
    HRESULT PostDecode();
    HRESULT HandleDXVA2Frame(LAVFrame *pFrame);
    HRESULT DeliverDXVA2Frame(LAVFrame *pFrame);
    [[nodiscard]] BOOL IsHardwareAccelerator() noexcept { return TRUE; }

    bool CopyFrame(LAVFrame *pFrame);
    bool DeliverDirect(LAVFrame *pFrame);

  private:
    HRESULT InitD3D(UINT lAdapter);
    HRESULT InitD3DEx(UINT lAdapter);
    HRESULT InitD3DAdapterIdentifier(UINT lAdapter);
    STDMETHODIMP DestroyDecoder(bool bFull, bool bNoAVCodec = false, bool bKeepPresented = false);
    STDMETHODIMP FreeD3DResources();
    STDMETHODIMP LoadDXVA2Functions();

    HRESULT CreateD3DDeviceManager(IDirect3DDevice9 *pDevice, UINT *pReset, IDirect3DDeviceManager9 **ppManager);
    HRESULT CreateDXVAVideoService(IDirect3DDeviceManager9 *pManager, IDirectXVideoDecoderService **ppService);
    HRESULT FindVideoServiceConversion(AVCodecID codec, int profile, D3DFORMAT suggestedOutput, GUID *input,
                                       D3DFORMAT *output);
    HRESULT FindDecoderConfiguration(const GUID &input, const DXVA2_VideoDesc *pDesc,
                                     DXVA2_ConfigPictureDecode *pConfig);

    HRESULT CreateDXVA2Decoder(int nSurfaces = 0, IDirect3DSurface9 **ppSurfaces = nullptr, bool bKeepPresented = false);
    HRESULT SetD3DDeviceManager(IDirect3DDeviceManager9 *pDevManager);
    HRESULT DXVA2NotifyEVR();
    HRESULT RetrieveVendorId(IDirect3DDeviceManager9 *pDevManager);
    HRESULT CheckHWCompatConditions(GUID decoderGuid);
    HRESULT FillHWContext(dxva_context *ctx);

    HRESULT ReInitDXVA2Decoder(AVCodecContext *c);

    static enum AVPixelFormat get_dxva2_format(struct AVCodecContext *s, const enum AVPixelFormat *pix_fmts);
    static int get_dxva2_buffer(struct AVCodecContext *c, AVFrame *pic, int flags);
    static void free_dxva2_buffer(void *opaque, std::uint8_t *data);

    STDMETHODIMP FlushDisplayQueue(BOOL bDeliver);
    STDMETHODIMP FlushFromAllocator();

    void ReleasePresentedFrame();
    void SetSurfaceUsed(IDirect3DSurface9 *pSurface, bool bUsed);
    [[nodiscard]] bool SurfaceAllocatedDuringDrain(IDirect3DSurface9 *pSurface) const;
    [[nodiscard]] bool SurfaceIsColorFill(IDirect3DSurface9 *pSurface) const;
    void WaitForGPU(IDirect3DSurface9 *pSurface);
    void WaitForQueuedCopyBackSurfaces();

  private:
    friend class CDXVA2SurfaceAllocator;
    BOOL m_bNative{ FALSE };
    BOOL m_bDirect{ FALSE };
    CDXVA2SurfaceAllocator *m_pDXVA2Allocator{ nullptr };

    struct
    {
        HMODULE d3dlib;
        pDirect3DCreate9Ex *direct3DCreate9Ex;

        HMODULE dxva2lib;
        pCreateDeviceManager9 *createDeviceManager;
    } dx;

    IDirect3D9 *m_pD3D{ nullptr };
    IDirect3DDevice9 *m_pD3DDev{ nullptr };
    IDirect3DDeviceManager9 *m_pD3DDevMngr{ nullptr };
    UINT m_pD3DResetToken{ 0U };
    HANDLE m_hDevice = INVALID_HANDLE_VALUE;

    IDirectXVideoDecoderService *m_pDXVADecoderService{ nullptr };
    IDirectXVideoDecoder *m_pDecoder{ nullptr };
    DXVA2_ConfigPictureDecode m_DXVAVideoDecoderConfig;

    int m_NumSurfaces{ 0 };
    std::array<d3d_surface_t, DXVA2_MAX_SURFACES> m_pSurfaces{};
    std::uint64_t m_CurrentSurfaceAge{ 1U };

    std::array<LPDIRECT3DSURFACE9, DXVA2_MAX_SURFACES> m_pRawSurface{};

    BOOL m_bFailHWDecode{ FALSE };
    // Set while the decoder is drained at the end of the stream.
    BOOL m_bDraining{ FALSE };
    // The native surface currently on screen. Held so a trailing decode cannot clear it.
    IMediaSample *m_pPresentedSample{ nullptr };
    IDirect3DSurface9 *m_pPresentedSurface{ nullptr };

    LAVFrame *m_FrameQueue[DXVA2_QUEUE_SURFACES];
    int m_FrameQueuePosition{ 0 };

    AVPixelFormat m_DecoderPixelFormat = AV_PIX_FMT_NONE;
    DWORD m_dwSurfaceWidth{ 0U };
    DWORD m_dwSurfaceHeight{ 0U };
    D3DFORMAT m_eSurfaceFormat = D3DFMT_UNKNOWN;
    DWORD m_dwVendorId{ 0U };
    DWORD m_dwDeviceId{ 0U };
    std::array<char, 512U> m_cDeviceName{0};
    GUID m_guidDecoderDevice = GUID_NULL;
    int m_DisplayDelay = DXVA2_QUEUE_SURFACES;

    CMediaType m_MediaType;
};
