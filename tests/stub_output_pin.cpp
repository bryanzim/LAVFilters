#include "stdafx.h"

#include "OutputPin.h"

namespace
{
class TestFilter : public CBaseFilter
{
  public:
    explicit TestFilter(CCritSec *lock)
        : CBaseFilter(NAME("lav_unit filter"), nullptr, lock, CLSID_NULL)
    {
    }

    int GetPinCount() override { return 0; }
    CBasePin *GetPin(int) override { return nullptr; }
};
}

CBaseFilter *lav_unit_create_test_filter(CCritSec *lock)
{
    return new TestFilter(lock);
}

CLAVOutputPin::CLAVOutputPin(std::deque<CMediaType> &mts, LPCWSTR pName, CBaseFilter *pFilter, CCritSec *pLock,
                             HRESULT *phr, CBaseDemuxer::StreamType pinType, const char *container)
    : CBaseOutputPin(NAME("lavf dshow output pin"), pFilter, pLock, phr, pName)
    , m_mts{ mts }
    , m_containerFormat{ container ? container : "" }
    , m_pinType{ pinType }
    , m_Parser(this, container)
{
}

CLAVOutputPin::~CLAVOutputPin()
{
    SAFE_DELETE(m_newMT);
}

void CLAVOutputPin::SetQueueSizes()
{
}

HRESULT CLAVOutputPin::GetQueueSize(int &samples, int &size)
{
    const CAutoLock lock{ &m_queue };
    samples = static_cast<int>(m_queue.Size());
    size = static_cast<int>(m_queue.DataSize());
    return S_OK;
}

STDMETHODIMP CLAVOutputPin::NonDelegatingQueryInterface(REFIID riid, void **ppv)
{
    CheckPointer(ppv, E_POINTER);
    return __super::NonDelegatingQueryInterface(riid, ppv);
}

HRESULT CLAVOutputPin::DecideAllocator(IMemInputPin *, IMemAllocator **)
{
    return E_NOTIMPL;
}

HRESULT CLAVOutputPin::DecideBufferSize(IMemAllocator *, ALLOCATOR_PROPERTIES *)
{
    return E_NOTIMPL;
}

HRESULT CLAVOutputPin::CheckMediaType(const CMediaType *)
{
    return S_OK;
}

HRESULT CLAVOutputPin::GetMediaType(int, CMediaType *)
{
    return E_NOTIMPL;
}

HRESULT CLAVOutputPin::Active()
{
    return S_OK;
}

HRESULT CLAVOutputPin::Inactive()
{
    return S_OK;
}

STDMETHODIMP CLAVOutputPin::Connect(IPin *, const AM_MEDIA_TYPE *)
{
    return E_NOTIMPL;
}

HRESULT CLAVOutputPin::CompleteConnect(IPin *)
{
    return E_NOTIMPL;
}

STDMETHODIMP CLAVOutputPin::GetCapabilities(DWORD *pCapabilities)
{
    if (pCapabilities)
    {
        *pCapabilities = 0U;
    }
    return S_OK;
}

STDMETHODIMP CLAVOutputPin::CheckCapabilities(DWORD *)
{
    return S_OK;
}

STDMETHODIMP CLAVOutputPin::IsFormatSupported(const GUID *)
{
    return S_FALSE;
}

STDMETHODIMP CLAVOutputPin::QueryPreferredFormat(GUID *pFormat)
{
    if (pFormat)
    {
        *pFormat = TIME_FORMAT_MEDIA_TIME;
    }
    return S_OK;
}

STDMETHODIMP CLAVOutputPin::GetTimeFormat(GUID *pFormat)
{
    return QueryPreferredFormat(pFormat);
}

STDMETHODIMP CLAVOutputPin::IsUsingTimeFormat(const GUID *)
{
    return S_OK;
}

STDMETHODIMP CLAVOutputPin::SetTimeFormat(const GUID *)
{
    return S_OK;
}

STDMETHODIMP CLAVOutputPin::GetDuration(LONGLONG *pDuration)
{
    if (pDuration)
    {
        *pDuration = 0;
    }
    return S_OK;
}

STDMETHODIMP CLAVOutputPin::GetStopPosition(LONGLONG *pStop)
{
    return GetDuration(pStop);
}

STDMETHODIMP CLAVOutputPin::GetCurrentPosition(LONGLONG *pCurrent)
{
    return GetDuration(pCurrent);
}

STDMETHODIMP CLAVOutputPin::ConvertTimeFormat(LONGLONG *, const GUID *, LONGLONG, const GUID *)
{
    return E_NOTIMPL;
}

STDMETHODIMP CLAVOutputPin::SetPositions(LONGLONG *, DWORD, LONGLONG *, DWORD)
{
    return E_NOTIMPL;
}

STDMETHODIMP CLAVOutputPin::GetPositions(LONGLONG *, LONGLONG *)
{
    return E_NOTIMPL;
}

STDMETHODIMP CLAVOutputPin::GetAvailable(LONGLONG *, LONGLONG *)
{
    return E_NOTIMPL;
}

STDMETHODIMP CLAVOutputPin::SetRate(double)
{
    return S_OK;
}

STDMETHODIMP CLAVOutputPin::GetRate(double *pdRate)
{
    if (pdRate)
    {
        *pdRate = 1.0;
    }
    return S_OK;
}

STDMETHODIMP CLAVOutputPin::GetPreroll(LONGLONG *pllPreroll)
{
    if (pllPreroll)
    {
        *pllPreroll = 0;
    }
    return S_OK;
}

STDMETHODIMP_(DWORD) CLAVOutputPin::GetStreamFlags()
{
    return 0U;
}

STDMETHODIMP_(int) CLAVOutputPin::GetPixelFormat()
{
    return 0;
}

STDMETHODIMP_(int) CLAVOutputPin::GetHasBFrames()
{
    return -1;
}

STDMETHODIMP CLAVOutputPin::GetSideData(GUID, const BYTE **, std::size_t *)
{
    return E_NOTIMPL;
}

std::size_t CLAVOutputPin::QueueCount()
{
    return m_queue.Size();
}

HRESULT CLAVOutputPin::QueuePacket(Packet *pPacket)
{
    m_queue.Queue(pPacket);
    return S_OK;
}

HRESULT CLAVOutputPin::QueueEndOfStream()
{
    return QueuePacket(nullptr);
}

bool CLAVOutputPin::IsDiscontinuous()
{
    return false;
}

HRESULT CLAVOutputPin::DeliverBeginFlush()
{
    return S_OK;
}

HRESULT CLAVOutputPin::DeliverEndFlush()
{
    return S_OK;
}

HRESULT CLAVOutputPin::DeliverNewSegment(REFERENCE_TIME, REFERENCE_TIME, double)
{
    return S_OK;
}

HRESULT CLAVOutputPin::DeliverPacket(Packet *)
{
    return S_OK;
}

DWORD CLAVOutputPin::ThreadProc()
{
    return 0U;
}

void CLAVOutputPin::MakeISCRHappy()
{
}
