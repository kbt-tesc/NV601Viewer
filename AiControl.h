#include <cfgmgr32.h>
#include <bcrypt.h>
#include <shellapi.h>
#pragma comment(lib, "shell32")
#pragma comment(lib, "advapi32")
#include <vector>
#pragma comment(lib, "cfgmgr32")
#pragma comment(lib, "bcrypt")

// Only this version's private ABI has been checked. Never load a substitute from the working directory.
namespace ai
{
std::wstring installedSdk()
{
    constexpr auto key = LR"(SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall\NEXiCONNector)";
    for (DWORD view : {RRF_SUBKEY_WOW6432KEY, RRF_SUBKEY_WOW6464KEY})
    {
        for (auto field : {L"InstallLocation", L"UninstallString"})
        {
            wchar_t buffer[4096]{};
            DWORD bytes = sizeof(buffer);
            if (RegGetValueW(HKEY_LOCAL_MACHINE, key, field, view | RRF_RT_REG_SZ, nullptr, buffer, &bytes) !=
                ERROR_SUCCESS)
                continue;
            std::wstring dir = buffer;
            if (dir.empty())
                continue;
            if (dir[0] == L'"')
                dir = dir.substr(1, dir.find(L'"', 1) - 1);
            if (!wcscmp(field, L"UninstallString"))
                dir = dir.substr(0, dir.find_last_of(L"\\"));
            if (dir.size() < 3 || dir[1] != L':' || dir[2] != L'\\' ||
                GetDriveTypeW(dir.substr(0, 3).c_str()) != DRIVE_FIXED)
                continue;
            if (dir.back() != L'\\')
                dir += L'\\';
            if (GetFileAttributesW((dir + L"NEXiCONNector.exe").c_str()) == INVALID_FILE_ATTRIBUTES)
                continue;
            auto sdk = dir + L"SDK_x64.dll";
            if (GetFileAttributesW(sdk.c_str()) != INVALID_FILE_ATTRIBUTES)
                return sdk;
        }
    }
    return {};
}
// The worker returns mode in bit 2, overall strength in bits 0-1,
// then two bits per object in SDK order. Errors are outside this range.
constexpr int limit = 2048;
constexpr int controls[] = {AI_SKY, AI_PLANT, AI_BUILDING, AI_FACE};
int strength(int state, int object)
{
    return (state >> (3 + object * 2)) & 3;
}
enum Error
{
    Missing = 4096,
    Version,
    Device,
    Busy,
    Read,
    Write,
    Timeout,
    Unsupported,
    Changed
};
bool verified(HANDLE file)
{
    LARGE_INTEGER length{};
    if (!GetFileSizeEx(file, &length) || length.QuadPart != 2250240)
        return false;
    std::vector<BYTE> bytes(length.LowPart);
    BYTE digest[32];
    DWORD count;
    if (!ReadFile(file, bytes.data(), length.LowPart, &count, nullptr) || count != length.LowPart ||
        BCryptHash(BCRYPT_SHA256_ALG_HANDLE, nullptr, 0, bytes.data(), count, digest, 32) < 0)
        return false;
    const BYTE expected[] = {0x58, 0x39, 0xb9, 0xe6, 0xc0, 0xa7, 0x5d, 0xb6, 0x17, 0x74, 0x5d,
                             0xf6, 0xd8, 0x19, 0x17, 0xc2, 0x97, 0xdc, 0xe8, 0x49, 0xcf, 0xed,
                             0x80, 0x0b, 0xac, 0xb2, 0xa2, 0xfd, 0xcf, 0x46, 0x72, 0xa5};
    return !memcmp(digest, expected, 32);
}
// This runs in a short-lived child. No preview, profile saves or firmware calls.
int worker(int target, int previous, const std::wstring &serial)
{
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
    auto devices = boards::connected();
    std::string id;
    for (auto c : serial)
        id.push_back(static_cast<char>(c));
    if (id.empty() || std::find(devices.begin(), devices.end(), serial) == devices.end())
        return Device;
    auto library = installedSdk();
    if (library.empty())
        return Missing;
    HANDLE file =
        CreateFile(library.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (file == INVALID_HANDLE_VALUE)
        return Missing;
    bool valid = verified(file);
    auto lib = valid ? LoadLibraryEx(library.c_str(), nullptr,
                                     LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32)
                     : nullptr;
    CloseHandle(file);
    if (!lib)
        return valid ? Missing : Version;
    auto fn = [&](const char *n) { return (int (*)())GetProcAddress(lib, n); };
    auto init = fn("initialize"), open = fn("openPort"), close = fn("closePort"), end = fn("uninitialize");
    auto select = (int (*)(const char *, const char *, int, int))fn("setDevice");
    auto getMode = (int (*)(BYTE *))fn("AT_Get_OSD_Mode");
    auto getLevel = (int (*)(int, BYTE *))fn("AT_Get_OSD_Mode_Level");
    auto setMode = (int (*)(int))fn("AT_Set_OSD_Mode");
    auto setLevel = (int (*)(int, int))fn("AT_Set_OSD_Mode_Level");
    if (!init || !open || !close || !end || !select || !getMode || !getLevel || !setMode || !setLevel)
        return Version;
    if (init())
        return Busy;
    int result = Busy;
    if (!select(id.c_str(), nullptr, 0x1b80, 0xe11e) && !open())
    {
        auto read = [&]() -> int {
            BYTE m = 255, level = 255;
            if (getMode(&m))
                return Read;
            // While an object is selected the upper nibble identifies the parent mode.
            if ((m & 15) >= 5 && (m & 15) <= 8)
                m >>= 4;
            if (m > 1)
                return Unsupported;
            if (getLevel(m, &level) || level > 3)
                return Read;
            int state = m * 4 + level;
            for (int i = 0; i < 4; i++)
            {
                if (getLevel(5 + i, &level) || level > 3)
                    return Read;
                state |= level << (3 + 2 * i);
            }
            return state;
        };
        result = read();
        if (target >= 0 && target < limit && result < limit)
        {
            if (result != previous)
                result = Changed;
            else
            {
                int mode = (target >> 2) & 1;
                bool failed = setMode(mode) || setLevel(mode, target & 3);
                if (!failed && (target & 3))
                {
                    for (int i = 0; i < 4; i++)
                    {
                        BYTE current = 0;
                        if (getLevel(5 + i, &current) ||
                            (current != strength(target, i) && setLevel(5 + i, strength(target, i))))
                        {
                            failed = true;
                            break;
                        }
                    }
                    if (setMode(mode))
                        failed = true;
                }
                Sleep(120);
                result = read();
                if (failed || result >= limit ||
                    ((target & 3) ? result != target : (result & 7) != (target & 7)))
                    result = Write;
                else
                    result = target;
            }
        }
        close();
    }
    end();
    return result;
}
int query(int target = -1, int previous = -1)
{
    if (installedSdk().empty())
        return Missing;
    wchar_t path[MAX_PATH]{};
    if (!GetModuleFileName(nullptr, path, MAX_PATH))
        return Missing;
    std::wstring cmd = L"\"" + std::wstring(path) + L"\" --pixel " + std::to_wstring(target) + L" " +
                       std::to_wstring(previous);
    auto serial = boards::current();
    if (serial.empty() ||
        serial.find_first_not_of(L"0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz-_") !=
            std::wstring::npos)
        return Device;
    cmd += L" " + serial;
    STARTUPINFO si{sizeof(si)};
    PROCESS_INFORMATION pi{};
    if (!CreateProcess(path, cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si,
                       &pi))
        return Missing;
    DWORD value = Timeout;
    if (WaitForSingleObject(pi.hProcess, 5000) == WAIT_OBJECT_0)
        GetExitCodeProcess(pi.hProcess, &value);
    else
        TerminateProcess(pi.hProcess, Timeout);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    return int(value);
}
const wchar_t *error(int code)
{
    switch (code)
    {
    case Missing:
        return L"NEXiCONNector をインストールし、終了後に「再取得」を押してください。";
    case Version:
        return L"未確認の SDK バージョンです。操作を中止しました。";
    case Device:
        return L"選択した NV601 の接続とシリアル番号を確認してください。";
    case Busy:
        return L"接続できません。純正アプリを閉じて再取得してください。";
    case Write:
        return L"変更を確認できません。現在値を再取得してください。";
    case Changed:
        return L"本体の設定が変わりました。再取得してください。";
    case Unsupported:
        return L"本体でビデオまたはゲームを選び、再取得してください。";
    default:
        return L"読み取りに失敗しました。再取得してください。";
    }
}
HWND panel{};
INT_PTR CALLBACK dialog(HWND dlg, UINT msg, WPARAM w, LPARAM)
{
    if (preferences::suppressScreenSaver(msg, w))
        return TRUE;
    auto combo = [&](int control, UINT action, int i = 0) {
        return int(SendDlgItemMessage(dlg, control, action, i, 0));
    };
    auto enableObjects = [&](bool enabled) {
        for (int control : controls)
            EnableWindow(GetDlgItem(dlg, control), enabled);
    };
    auto display = [&](int value) {
        ShowWindow(GetDlgItem(dlg, AI_INSTALL), value == Missing ? SW_SHOW : SW_HIDE);
        bool valid = value >= 0 && value < limit;
        enableObjects(valid && (value & 3));
        SetWindowLongPtr(dlg, DWLP_USER, value);
        EnableWindow(GetDlgItem(dlg, IDOK), valid);
        EnableWindow(GetDlgItem(dlg, APPLY_CHANGES), valid);
        for (int c : {AI_MODE, AI_LEVEL})
            EnableWindow(GetDlgItem(dlg, c), valid);
        if (valid)
        {
            combo(AI_MODE, CB_SETCURSEL, (value / 4) & 1);
            combo(AI_LEVEL, CB_SETCURSEL, value % 4);
            for (int i = 0; i < 4; i++)
                combo(controls[i], CB_SETCURSEL, strength(value, i));
            wchar_t label[128];
            swprintf_s(label, L"本体の現在値    %s   /   %s", !(value & 4) ? L"ビデオ" : L"ゲーム",
                       value % 4 ? (L"レベル " + std::to_wstring(value % 4)).c_str() : L"OFF");
            SetDlgItemText(dlg, AI_STATUS, label);
        }
        else
            SetDlgItemText(dlg, AI_STATUS, error(value));
    };
    if (msg == WM_INITDIALOG)
    {
        for (auto s : {L"ビデオ", L"ゲーム"})
            SendDlgItemMessage(dlg, AI_MODE, CB_ADDSTRING, 0, (LPARAM)s);
        for (auto s : {L"OFF", L"レベル 1", L"レベル 2", L"レベル 3"})
            for (int c : {AI_LEVEL, AI_SKY, AI_PLANT, AI_BUILDING, AI_FACE})
                SendDlgItemMessage(dlg, c, CB_ADDSTRING, 0, (LPARAM)s);
        ShowWindow(GetDlgItem(dlg, AI_INSTALL), SW_HIDE);
        EnableWindow(GetDlgItem(dlg, IDOK), FALSE);
        EnableWindow(GetDlgItem(dlg, APPLY_CHANGES), FALSE);
        SetWindowLongPtr(dlg, DWLP_USER, Busy);
        PostMessage(dlg, WM_COMMAND, AI_FETCH, 0);
        return TRUE;
    }
    if (msg == WM_DESTROY)
        preferences::state.ai.capture(dlg);
    if (msg == WM_NCDESTROY)
    {
        panel = nullptr;
        PostMessage(window, panelClosed, 0, 0);
    }
    if (msg == WM_CLOSE || (msg == WM_COMMAND && LOWORD(w) == IDCANCEL))
    {
        DestroyWindow(dlg);
        return TRUE;
    }
    if (msg != WM_COMMAND)
        return FALSE;
    if (LOWORD(w) == AI_LEVEL && HIWORD(w) == CBN_SELCHANGE)
    {
        enableObjects(combo(AI_LEVEL, CB_GETCURSEL) > 0);
        return TRUE;
    }
    if (LOWORD(w) == AI_INSTALL)
    {
        ShellExecuteW(dlg, L"open",
                      L"https://www.nexiconn.com/ja/product-list/nexiconn-ai-pixel-plus-capturex-nv601-jp/",
                      nullptr, nullptr, SW_SHOWNORMAL);
        return TRUE;
    }
    if (LOWORD(w) == AI_FETCH)
    {
        SetDlgItemText(dlg, AI_STATUS, L"本体から読み取り中…");
        UpdateWindow(dlg);
        display(query());
        return TRUE;
    }
    if (LOWORD(w) == IDOK || LOWORD(w) == APPLY_CHANGES)
    {
        int old = int(GetWindowLongPtr(dlg, DWLP_USER));
        int target = combo(AI_MODE, CB_GETCURSEL) * 4 + combo(AI_LEVEL, CB_GETCURSEL);
        if (old < 0 || old >= limit || target < 0 || target > 7)
            return TRUE;
        for (int i = 0; i < 4; i++)
        {
            int level = (target & 3) ? combo(controls[i], CB_GETCURSEL) : strength(old, i);
            if (level < 0 || level > 3)
                return TRUE;
            target |= level << (3 + i * 2);
        }
        if (old != target)
        {
            SetDlgItemText(dlg, AI_STATUS, L"本体に適用中…");
            UpdateWindow(dlg);
            int result = query(target, old);
            if (result != target)
            {
                display(result);
                return TRUE;
            }
        }
        if (LOWORD(w) == IDOK)
            DestroyWindow(dlg);
        else
            display(target);
        return TRUE;
    }
    return FALSE;
}
} // namespace ai
