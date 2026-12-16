#include "Controls.h"
#include <commctrl.h>
#pragma comment(lib, "comctl32")
#pragma comment(                                                                                             \
    linker,                                                                                                  \
    "/manifestdependency:\"type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")
std::atomic<int> volume{100};
#include "Meter.h"
int usbLinkSpeed(DWORD, DWORD);
#include "Boards.h"
#include "Recording.h"
void volumeLabel(HWND dlg)
{
    auto pos = SendDlgItemMessage(dlg, VOLUMEBOX, TBM_GETPOS, 0, 0);
    volume = int(pos);
    SetDlgItemText(dlg, PERCENTBOX, (std::to_wstring(pos) + L"%").c_str());
}

void refreshUsb(HWND dlg)
{
    int speed = boards::speed();
    SetDlgItemText(dlg, LINKTEXT,
                   speed == 10  ? L"10 Gbps 以上   /   SuperSpeedPlus"
                   : speed == 5 ? L"5 Gbps   /   SuperSpeed"
                   : speed == 2 ? L"USB 2.0 以下"
                                : L"NV601 の接続を確認できません");
}
bool hdrEnabled()
{
    ComPtr<IDXGIFactory1> factory;
    if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))))
        return false;
    auto target = MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST);
    for (UINT i = 0;; i++)
    {
        ComPtr<IDXGIAdapter1> adapter;
        if (FAILED(factory->EnumAdapters1(i, &adapter)))
            return false;
        for (UINT j = 0;; j++)
        {
            ComPtr<IDXGIOutput> out;
            if (FAILED(adapter->EnumOutputs(j, &out)))
                break;
            ComPtr<IDXGIOutput6> display;
            DXGI_OUTPUT_DESC1 desc{};
            if (SUCCEEDED(out.As(&display)) && SUCCEEDED(display->GetDesc1(&desc)) && desc.Monitor == target)
                return desc.ColorSpace == DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020;
        }
    }
}
// NVIDIA's driver setting is undocumented. Only an explicit zero means off.
bool vsrDisabled()
{
    constexpr wchar_t prefix[] = L"\\Registry\\Machine\\";
    DISPLAY_DEVICE display{sizeof(display)};
    for (DWORD index = 0; EnumDisplayDevices(nullptr, index, &display, 0); ++index)
    {
        if (!(display.StateFlags & DISPLAY_DEVICE_PRIMARY_DEVICE))
            continue;
        if (_wcsnicmp(display.DeviceID, L"PCI\\VEN_10DE", 12) != 0 ||
            _wcsnicmp(display.DeviceKey, prefix, std::size(prefix) - 1) != 0)
            return false;
        DWORD value{}, bytes = sizeof(value);
        return RegGetValue(HKEY_LOCAL_MACHINE, display.DeviceKey + std::size(prefix) - 1,
                           L"_User_Global_VAL_SuperResolution", RRF_RT_REG_DWORD, nullptr, &value, &bytes)
                   == ERROR_SUCCESS && bytes == sizeof(value) && value == 0;
    }
    return false;
}
struct Options
{
    HWND dlg;
    unsigned mask;
    Meter meter;
    RecordingGain recordingGain;
    void refreshWarning()
    {
        bool warn = get(UPSCALE_MODE) == preferences::Rtx &&
                    IsWindowEnabled(GetDlgItem(dlg, UPSCALE_MODE)) && vsrDisabled();
        ShowWindow(GetDlgItem(dlg, VSR_WARNING), warn ? SW_SHOWNA : SW_HIDE);
    }
    void refreshNis()
    {
        int height = get(RESOLUTION);
        bool supported = height == 1080 || height == 1440;
        bool enabled = supported && get(UPSCALE_MODE) == preferences::Nis;
        EnableWindow(GetDlgItem(dlg, UPSCALE_MODE), supported);
        for (int id : {NIS_LABEL, NIS_SHARP, NIS_LEVEL})
            ShowWindow(GetDlgItem(dlg, id), get(UPSCALE_MODE) == preferences::Rtx ? SW_HIDE : SW_SHOWNA);
        refreshWarning();
        EnableWindow(GetDlgItem(dlg, NIS_SHARP), enabled);
        auto level = SendDlgItemMessage(dlg, NIS_SHARP, TBM_GETPOS, 0, 0);
        SetDlgItemText(dlg, NIS_LEVEL, enabled ? (std::to_wstring(level) + L"%").c_str() : L"—");
    }
    int get(int control)
    {
        auto idx = SendDlgItemMessage(dlg, control, CB_GETCURSEL, 0, 0);
        return int(SendDlgItemMessage(dlg, control, CB_GETITEMDATA, idx, 0));
    }
    void add(int control, const wchar_t *text, int value, bool selected)
    {
        auto i = SendDlgItemMessage(dlg, control, CB_ADDSTRING, 0, (LPARAM)text);
        SendDlgItemMessage(dlg, control, CB_SETITEMDATA, i, value);
        if (selected || i == 0)
            SendDlgItemMessage(dlg, control, CB_SETCURSEL, i, 0);
    }
    void refresh(int changed)
    {
        refreshNis();
        unsigned height = get(RESOLUTION);
        bool hdr = IsDlgButtonChecked(dlg, HDRBOX) == BST_CHECKED;
        int old = get(FORMATBOX);
        unsigned rate = get(RATE);
        if (!changed)
        {
            old = mode;
            rate = modes[old].rate;
        }
        auto matches = [&](int i) {
            return (mask & (1u << i)) && modes[i].h == height &&
                   (modes[i].format == MFVideoFormat_P010) == hdr;
        };
        if (changed != RATE && changed != FORMATBOX)
        {
            SendDlgItemMessage(dlg, RATE, CB_RESETCONTENT, 0, 0);
            for (unsigned r : {240u, 144u, 120u, 60u, 30u})
                for (int i = 0; i < std::size(modes); ++i)
                    if (matches(i) && modes[i].rate == r)
                    {
                        add(RATE, (std::to_wstring(r) + L" fps").c_str(), r, r == rate);
                        break;
                    }
        }
        auto chosen = get(RATE);
        if (changed != FORMATBOX)
        {
            SendDlgItemMessage(dlg, FORMATBOX, CB_RESETCONTENT, 0, 0);
            for (int i = 0; i < std::size(modes); i++)
            {
                auto &m = modes[i];
                if (matches(i) && m.rate == chosen)
                    add(FORMATBOX,
                        m.format == MFVideoFormat_P010   ? L"P010   /   10 bit"
                        : m.format == MFVideoFormat_NV12 ? L"NV12   /   非圧縮"
                                                         : L"MJPEG   /   NVIDIA GPU",
                        i, i == old);
            }
        }
        bool valid = get(FORMATBOX) >= 0;
        bool ready = !hdr || hdrEnabled();
        EnableWindow(GetDlgItem(dlg, IDOK), valid && ready);
        EnableWindow(GetDlgItem(dlg, APPLY_CHANGES), valid && ready);
        EnableWindow(GetDlgItem(dlg, FORMATBOX), SendDlgItemMessage(dlg, FORMATBOX, CB_GETCOUNT, 0, 0) > 1);
        SetDlgItemText(
            dlg, HINTBOX,
            !mask    ? L"NV601 を接続し、映像の開始後に設定を開き直してください。"
            : !valid ? L"この接続では選べない組み合わせです。\r\n解像度または HDR の設定を変更してください。"
            : !ready
                ? L"この画面で Windows の HDR を有効にしてください。\r\n入力信号も HDR10 に設定してください。"
            : height != 2160 && get(UPSCALE_MODE) == preferences::Rtx
                ? L"RTX VSR は NV12 と HDR10（P010）に対応します。\r\nHDR10 使用時は入力信号も HDR10（PQ）にしてください。"
            : hdr ? L"入力信号は HDR10（PQ）に設定してください。\r\n「適用」で画面を開いたまま反映できます。"
                  : L"接続中の NV601 "
                    L"が対応する候補を表示しています。\r\n「適用」で画面を開いたまま反映できます。");
    }
};
INT_PTR CALLBACK settingsProc(HWND dlg, UINT msg, WPARAM w, LPARAM l)
{
    if (preferences::suppressScreenSaver(msg, w))
        return TRUE;
    auto data = (Options *)GetWindowLongPtr(dlg, DWLP_USER);
    if (msg == WM_INITDIALOG)
    {
        data = (Options *)l;
        SetWindowLongPtr(dlg, DWLP_USER, l);
        data->dlg = dlg;
        data->mask = available.load();
        auto &m = modes[mode];
        data->add(RESOLUTION, L"3840 × 2160   (4K)", 2160, m.h == 2160);
        data->add(RESOLUTION, L"2560 × 1440   (QHD)", 1440, m.h == 1440);
        data->add(RESOLUTION, L"1920 × 1080   (Full HD)", 1080, m.h == 1080);
        CheckDlgButton(dlg, HDRBOX, m.format == MFVideoFormat_P010);
        CheckDlgButton(dlg, VRRBOX, vrr);
        int method = preferences::upscale;
        data->add(UPSCALE_MODE, L"オフ", preferences::Off, method == preferences::Off);
        data->add(UPSCALE_MODE, L"NVIDIA NIS", preferences::Nis, method == preferences::Nis);
        data->add(UPSCALE_MODE, L"RTX VSR", preferences::Rtx, method == preferences::Rtx);
        SendDlgItemMessage(dlg, NIS_SHARP, TBM_SETRANGE, TRUE, MAKELONG(0, 100));
        SendDlgItemMessage(dlg, NIS_SHARP, TBM_SETPOS, TRUE, preferences::nisSharpness.load());
        CheckDlgButton(dlg, KEEP_AWAKE, preferences::powerRequestActive);
        CheckDlgButton(dlg, MUTEBOX, mute);
        SendDlgItemMessage(dlg, VOLUMEBOX, TBM_SETRANGE, TRUE, MAKELONG(0, 200));
        SendDlgItemMessage(dlg, VOLUMEBOX, TBM_SETTICFREQ, 50, 0);
        SendDlgItemMessage(dlg, VOLUMEBOX, TBM_SETPOS, TRUE, volume.load());
        volumeLabel(dlg);
        pending.store(Peaks{});
        clipped = false;
        SetTimer(dlg, 1, 50, nullptr);
        data->recordingGain.refresh(dlg);
        SetTimer(dlg, 2, 750, nullptr);
        data->refresh(0);
        refreshUsb(dlg);
        return TRUE;
    }
    if (msg == WM_HSCROLL && data)
    {
        if ((HWND)l == GetDlgItem(dlg, REC_GAIN))
        {
            if (LOWORD(w) != TB_ENDTRACK)
                data->recordingGain.adjust(dlg);
        }
        else if ((HWND)l == GetDlgItem(dlg, VOLUMEBOX))
            volumeLabel(dlg);
        else if ((HWND)l == GetDlgItem(dlg, NIS_SHARP))
            data->refreshNis();
        return TRUE;
    }
    if (msg == WM_CTLCOLORSTATIC && GetDlgCtrlID((HWND)l) == VSR_WARNING)
    {
        SetTextColor((HDC)w, RGB(190, 0, 0));
        SetBkMode((HDC)w, TRANSPARENT);
        return (INT_PTR)GetSysColorBrush(COLOR_3DFACE);
    }
    if (msg == WM_DRAWITEM && w == LEVELBOX && data)
    {
        data->meter.draw(*reinterpret_cast<DRAWITEMSTRUCT *>(l));
        return TRUE;
    }
    if (msg == WM_TIMER && data)
    {
        if (w == 2)
        {
            data->refreshWarning();
            data->recordingGain.refresh(dlg);
            return TRUE;
        }
        if (data->mask != available.load())
        {
            data->mask = available.load();
            data->refresh(RESOLUTION);
        }
        data->meter.update();
        InvalidateRect(GetDlgItem(dlg, LEVELBOX), nullptr, FALSE);
        return TRUE;
    }
    if (msg == WM_DESTROY)
        preferences::state.settings.capture(dlg);
    if (msg == WM_NCDESTROY && data)
    {
        data->recordingGain.endpoint.Reset();
        data->dlg = nullptr;
        PostMessage(window, panelClosed, 0, 0);
    }
    if (msg == WM_CLOSE)
    {
        DestroyWindow(dlg);
        return TRUE;
    }
    if (msg != WM_COMMAND || !data)
        return FALSE;
    int id = LOWORD(w);
    if (id == UPSCALE_MODE && HIWORD(w) == CBN_SELCHANGE)
    {
        data->refresh(id);
        return TRUE;
    }
    if (id == KEEP_AWAKE)
    {
        bool enable = IsDlgButtonChecked(dlg, KEEP_AWAKE) == BST_CHECKED;
        if (preferences::setPowerRequest(enable))
            preferences::keepAwake = enable;
        else
        {
            CheckDlgButton(dlg, KEEP_AWAKE, preferences::powerRequestActive);
            MessageBox(dlg, L"自動消灯とスリープの抑制を変更できませんでした。", L"NV601 Viewer", MB_OK | MB_ICONWARNING);
        }
        return TRUE;
    }
    if (id == REC_WINDOWS)
    {
        auto result = ShellExecuteW(dlg, L"open", L"ms-settings:sound", nullptr, nullptr, SW_SHOWNORMAL);
        if (reinterpret_cast<INT_PTR>(result) <= 32)
            MessageBox(dlg, L"サウンド設定を開けませんでした。", L"NV601 Viewer", MB_OK | MB_ICONWARNING);
        return TRUE;
    }
    if (id == MUTEBOX)
    {
        mute = IsDlgButtonChecked(dlg, MUTEBOX) == BST_CHECKED;
        return TRUE;
    }
    if (id == RESETVOL)
    {
        SendDlgItemMessage(dlg, VOLUMEBOX, TBM_SETPOS, TRUE, 100);
        volumeLabel(dlg);
        return TRUE;
    }
    if (id == IDCANCEL)
    {
        DestroyWindow(dlg);
        return TRUE;
    }
    if (id == IDOK || id == APPLY_CHANGES)
    {
        int i = data->get(FORMATBOX);
        if (i < 0 || !(available.load() & (1u << i)) ||
            (modes[i].format == MFVideoFormat_P010 && !hdrEnabled()))
        {
            data->mask = available.load();
            data->refresh(RESOLUTION);
            return TRUE;
        }
        vrr = IsDlgButtonChecked(dlg, VRRBOX) == BST_CHECKED;
        preferences::nisSharpness = int(SendDlgItemMessage(dlg, NIS_SHARP, TBM_GETPOS, 0, 0));
        preferences::upscale = data->get(UPSCALE_MODE);
        ++preferences::applyId;

        mode = i;
        if (id == IDOK)
            DestroyWindow(dlg);
        else
            SetDlgItemText(dlg, HINTBOX, L"映像設定を反映しました。");
        return TRUE;
    }
    if (id == REFRESHUSB)
    {
        refreshUsb(dlg);
        data->mask = available.load();
        data->refresh(RESOLUTION);
        return TRUE;
    }
    if (id == HDRBOX || ((id == RESOLUTION || id == RATE || id == FORMATBOX) && HIWORD(w) == CBN_SELCHANGE))
    {
        data->refresh(id);
        return TRUE;
    }
    return FALSE;
}
