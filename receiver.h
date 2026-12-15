#include <mutex>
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
