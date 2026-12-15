#include <mutex>
// Keep native, tightly packed NV12/P010 planes in place while D3D reads them.
struct LockedFrame
{
    ComPtr<IMFMediaBuffer> buffer;
    ComPtr<IMF2DBuffer2> surface;
    BYTE *data{};
    DWORD size{};

    LockedFrame(IMFSample *sample, const Mode &m)
    {
        DWORD count{};
        if ((m.format == MFVideoFormat_NV12 || m.format == MFVideoFormat_P010) &&
            SUCCEEDED(sample->GetBufferCount(&count)) && count == 1 &&
            SUCCEEDED(sample->GetBufferByIndex(0, &buffer)) && SUCCEEDED(buffer.As(&surface)))
        {
            LONG stride{};
            BYTE *start{};
            if (SUCCEEDED(surface->Lock2DSize(MF2DBuffer_LockFlags_Read, &data, &stride, &start, &size)))
            {
                const UINT pitch = m.w * (m.format == MFVideoFormat_P010 ? 2u : 1u);
                if (data && data == start && stride == LONG(pitch) && size >= pitch * m.h * 3 / 2)
                    return;
                ok(surface->Unlock2D());
            }
        }
        // Compressed samples, padded rows and unsupported layouts use the packed copy.
        surface.Reset();
        ok(sample->ConvertToContiguousBuffer(buffer.ReleaseAndGetAddressOf()));
        ok(buffer->Lock(&data, nullptr, &size));
    }
    LockedFrame(const LockedFrame &) = delete;
    LockedFrame &operator=(const LockedFrame &) = delete;
    ~LockedFrame()
    {
        if (surface)
            surface->Unlock2D();
        else
            buffer->Unlock();
    }
};

struct Receiver final
    : Microsoft::WRL::RuntimeClass<Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>,
                                   IMFSourceReaderCallback>
{
    std::mutex lock;
    HANDLE ready = CreateEvent(nullptr, FALSE, FALSE, nullptr);
    ComPtr<IMFSample> latest;
    latency::Frame timing;
    HRESULT status = S_OK;
    IMFSourceReader *source = nullptr;
    unsigned arrivals = 0;
    ~Receiver()
    {
        CloseHandle(ready);
    }
    STDMETHODIMP OnFlush(DWORD) override
    {
        return S_OK;
    }
    STDMETHODIMP OnEvent(DWORD, IMFMediaEvent *) override
    {
        return S_OK;
    }
    STDMETHODIMP OnReadSample(HRESULT hr, DWORD, DWORD flags, LONGLONG, IMFSample *sample) override
    {
        std::lock_guard guard(lock);
        if (!source)
            return S_OK;
        status = hr;
        if (flags & (MF_SOURCE_READERF_ERROR | MF_SOURCE_READERF_ENDOFSTREAM |
                     MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED))
            status = E_FAIL;
        if (sample)
        {
            timing = latency::arrival(timing, latest.Get() != nullptr);
            latest = sample;
            arrivals++;
        }
        if (SUCCEEDED(status))
            status = source->ReadSample(0, 0, nullptr, nullptr, nullptr, nullptr);
        if (sample || FAILED(status))
            SetEvent(ready);
        return S_OK;
    }
};
std::atomic<int> inputRate{};
