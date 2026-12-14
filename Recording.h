#include <endpointvolume.h>
#include <shellapi.h>
#pragma comment(lib, "shell32")

// Playback and recording-level controls must resolve the same input endpoint.
ComPtr<IMMDevice> findInput(IMMDeviceEnumerator *devices)
{
    ComPtr<IMMDeviceCollection> list;
    ok(devices->EnumAudioEndpoints(eCapture, DEVICE_STATE_ACTIVE, &list));
    UINT count;
    ok(list->GetCount(&count));
    ComPtr<IMMDevice> input;
    for (UINT i = 0; i < count; i++)
    {
        ComPtr<IMMDevice> dev;
        ok(list->Item(i, &dev));
        LPWSTR endpointId = nullptr;
        ok(dev->GetId(&endpointId));
        std::wstring path = L"SWD\\MMDEVAPI\\";
        path += endpointId;
        CoTaskMemFree(endpointId);
        if (boards::belongs(path))
            input = dev;
    }
    if (!input)
        throw HRESULT_FROM_WIN32(ERROR_NOT_FOUND);
    return input;
}

struct RecordingGain
{
    ComPtr<IAudioEndpointVolume> endpoint;
    void refresh(HWND dlg)
    {
        float scalar = 0;
        try
        {
            if (!endpoint)
            {
                ComPtr<IMMDeviceEnumerator> devices;
                ok(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                    IID_PPV_ARGS(&devices)));
                auto input = findInput(devices.Get());
                ok(input->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_ALL, nullptr,
                                   (void **)endpoint.GetAddressOf()));
                SendDlgItemMessage(dlg, REC_GAIN, TBM_SETRANGE, TRUE, MAKELONG(0, 100));
                SendDlgItemMessage(dlg, REC_GAIN, TBM_SETPAGESIZE, 0, 5);
            }
            ok(endpoint->GetMasterVolumeLevelScalar(&scalar));
            int percent = int(std::lround(scalar * 100.f));
            if (GetCapture() != GetDlgItem(dlg, REC_GAIN))
                SendDlgItemMessage(dlg, REC_GAIN, TBM_SETPOS, TRUE, percent);
            wchar_t label[40];
            swprintf_s(label, L"%d%%", percent);
            SetDlgItemText(dlg, REC_PERCENT, label);
        }
        catch (HRESULT)
        {
            endpoint.Reset();
            SetDlgItemText(dlg, REC_PERCENT, L"取得不可");
        }
        EnableWindow(GetDlgItem(dlg, REC_GAIN), endpoint != nullptr);
    }
    void adjust(HWND dlg)
    {
        if (!endpoint)
            return;
        int tick = int(SendDlgItemMessage(dlg, REC_GAIN, TBM_GETPOS, 0, 0));
        if (FAILED(endpoint->SetMasterVolumeLevelScalar(std::clamp(tick, 0, 100) / 100.f, nullptr)))
        {
            endpoint.Reset();
            SetDlgItemText(dlg, REC_PERCENT, L"変更不可");
            EnableWindow(GetDlgItem(dlg, REC_GAIN), FALSE);
            return;
        }
        refresh(dlg);
    }
};
