// Each worker owns its CUDA context and its two D3D textures.
// The render thread alone submits D3D commands and recycles finished slots.
struct Slot
{
    HANDLE request = CreateEvent(nullptr, FALSE, FALSE, nullptr);
    HANDLE done = CreateEvent(nullptr, FALSE, FALSE, nullptr);
    std::thread worker;
    std::atomic<bool> stop{};
    bool busy = false, valid = false;
    HRESULT result = S_OK;
    unsigned long long serial{};
    ComPtr<IMFSample> input;
    ~Slot()
    {
        stop = true;
        SetEvent(request);
        if (worker.joinable())
            worker.join();
        CloseHandle(request);
        CloseHandle(done);
    }
    void start(Mode m, ID3D11Texture2D *y, ID3D11Texture2D *uv)
    {
        worker = std::thread([=] {
            CoInitializeEx(nullptr, COINIT_MULTITHREADED);
            try
            {
                static std::mutex init;
                std::unique_lock guard(init);
                Decoder decoder;
                decoder.open(m.w, m.h, y, uv);
                guard.unlock();
                for (;;)
                {
                    WaitForSingleObject(request, INFINITE);
                    if (stop)
                        break;
                    ComPtr<IMFMediaBuffer> buf;
                    ok(input->ConvertToContiguousBuffer(&buf));
                    BYTE *ptr;
                    DWORD size;
                    ok(buf->Lock(&ptr, nullptr, &size));
                    try
                    {
                        valid = decoder.decode(ptr, size);
                    }
                    catch (...)
                    {
                        buf->Unlock();
                        throw;
                    }
                    buf->Unlock();
                    input.Reset();
                    SetEvent(done);
                }
            }
            catch (HRESULT hr)
            {
                result = hr;
                SetEvent(done);
            }
            CoUninitialize();
        });
    }
};
