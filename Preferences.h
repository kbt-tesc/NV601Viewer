#pragma once
#include <cstdint>
#include <cstring>
#pragma comment(lib, "advapi32")

namespace preferences
{
constexpr wchar_t key[] = LR"(Software\NV601Viewer)";
struct Position
{
    RECT rect{};
    wchar_t monitor[CCHDEVICENAME]{};

    void capture(HWND h)
    {
        if (!h || IsIconic(h) || IsZoomed(h))
            return;
        MONITORINFOEX mi{};
        mi.cbSize = sizeof(mi);
        if (GetMonitorInfo(MonitorFromWindow(h, MONITOR_DEFAULTTONULL), &mi) && GetWindowRect(h, &rect))
            wcscpy_s(monitor, mi.szDevice);
    }

    bool fits(RECT candidate) const
    {
        if (!monitor[0] || monitor[CCHDEVICENAME - 1] ||
            int64_t(candidate.right) - candidate.left < 100 ||
            int64_t(candidate.bottom) - candidate.top < 60)
            return false;
        MONITORINFOEX mi{};
        mi.cbSize = sizeof(mi);
        if (!GetMonitorInfo(MonitorFromRect(&candidate, MONITOR_DEFAULTTONULL), &mi) ||
            _wcsicmp(monitor, mi.szDevice))
            return false;
        // A resizable window can have an invisible border just outside the work area.
        const RECT &work = mi.rcWork;
        return candidate.left >= work.left - 16 && candidate.top >= work.top &&
               candidate.right <= work.right + 16 && candidate.bottom <= work.bottom + 16;
    }
};

struct State
{
    DWORD width{}, height{}, rate{}, fourcc{};
    DWORD percent{100}, muted{}, allowVrr{1}, topmost{}, maximized{};
    Position normal{}, settings{}, ai{};
};
State state;
// Separate value so existing StateV1 blobs keep their exact layout.
bool keepAwake = true;
enum Method { Off, Nis, Rtx };
std::atomic<int> upscale{};
std::atomic<unsigned> applyId{};
std::atomic<int> nisSharpness{30};
bool powerRequestActive = false;

// SetThreadExecutionState belongs to the calling thread. Always use the UI thread.
bool setPowerRequest(bool enable)
{
    if (powerRequestActive == enable)
        return true;
    EXECUTION_STATE flags = ES_CONTINUOUS;
    if (enable)
        flags |= ES_SYSTEM_REQUIRED | ES_DISPLAY_REQUIRED;
    if (!SetThreadExecutionState(flags))
        return false;
    powerRequestActive = enable;
    return true;
}

bool suppressScreenSaver(UINT msg, WPARAM command)
{
    return msg == WM_SYSCOMMAND && powerRequestActive && (command & 0xfff0) == SC_SCREENSAVE &&
           !(command & SCF_ISSECURE);
}

void load()
{
    DWORD nis = 0, bytesNis = sizeof(nis);
    if (RegGetValue(HKEY_CURRENT_USER, key, L"Nis4K", RRF_RT_REG_DWORD, nullptr, &nis, &bytesNis) ==
            ERROR_SUCCESS && (nis & ~0x1ffu) == 0 && (nis & 255) <= 100)
    {
        upscale = (nis & 256) ? Nis : Off;
        nisSharpness = nis & 255;
    }
    DWORD method{}, bytesMethod = sizeof(method);
    if (RegGetValue(HKEY_CURRENT_USER, key, L"ExperimentalUpscale", RRF_RT_REG_DWORD, nullptr,
                    &method, &bytesMethod) == ERROR_SUCCESS && method <= Rtx)
        upscale = method;
    DWORD enabled = 1, size = sizeof(enabled);
    keepAwake = RegGetValue(HKEY_CURRENT_USER, key, L"KeepAwake", RRF_RT_REG_DWORD, nullptr,
                            &enabled, &size) != ERROR_SUCCESS || enabled != 0;
    State saved{};
    DWORD bytes = sizeof(saved);
    if (RegGetValue(HKEY_CURRENT_USER, key, L"StateV1", RRF_RT_REG_BINARY, nullptr, &saved, &bytes) !=
            ERROR_SUCCESS ||
        bytes != sizeof(saved) || saved.percent > 200 || saved.muted > 1 || saved.allowVrr > 1 ||
        saved.topmost > 1 || saved.maximized > 1)
        return;
    state = saved;
    for (int i = 0; i < std::size(modes); ++i)
    {
        auto &m = modes[i];
        if (m.w == saved.width && m.h == saved.height && m.rate == saved.rate && m.format.Data1 == saved.fourcc)
            mode = i;
    }
    mute = saved.muted != 0;
    vrr = saved.allowVrr != 0;
}

void save(HWND h, int percent)
{
    auto &m = modes[mode];
    state.width = m.w;
    state.height = m.h;
    state.rate = m.rate;
    state.fourcc = m.format.Data1;
    state.percent = percent;
    state.muted = mute;
    state.allowVrr = vrr;
    state.topmost = (GetWindowLongPtr(h, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0;
    RegSetKeyValue(HKEY_CURRENT_USER, key, L"StateV1", REG_BINARY, &state, sizeof(state));
    DWORD enabled = keepAwake;
    RegSetKeyValue(HKEY_CURRENT_USER, key, L"KeepAwake", REG_DWORD, &enabled, sizeof(enabled));
    DWORD method = upscale.load();
    RegSetKeyValue(HKEY_CURRENT_USER, key, L"ExperimentalUpscale", REG_DWORD, &method, sizeof(method));
    DWORD nis = (method == Nis ? 256 : 0) | nisSharpness.load();
    RegSetKeyValue(HKEY_CURRENT_USER, key, L"Nis4K", REG_DWORD, &nis, sizeof(nis));
}
} // namespace preferences
