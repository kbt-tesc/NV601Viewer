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

void load()
{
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
}
} // namespace preferences
