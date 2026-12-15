#include <cfgmgr32.h>
#include <devpkey.h>
#include <vector>
#include <mutex>
#pragma comment(lib, "cfgmgr32")
namespace boards
{
const wchar_t prefix[] = L"USB\\VID_1B80&PID_E11E\\";
std::mutex lock;
std::wstring selected;
std::atomic<unsigned> generation{};
std::wstring current()
{
    std::lock_guard guard(lock);
    return selected;
}
void choose(const std::wstring &serial)
{
    std::lock_guard guard(lock);
    if (selected != serial)
    {
        selected = serial;
        ++generation;
    }
}
std::vector<std::wstring> connected()
{
    ULONG size = 0;
    auto flags = CM_GETIDLIST_FILTER_ENUMERATOR | CM_GETIDLIST_FILTER_PRESENT;
    if (CM_Get_Device_ID_List_SizeW(&size, L"USB", flags) != CR_SUCCESS)
        return {};
    std::vector<wchar_t> ids(size);
    if (CM_Get_Device_ID_ListW(L"USB", ids.data(), size, flags) != CR_SUCCESS)
        return {};
    std::vector<std::wstring> result;
    for (auto p = ids.data(); *p; p += wcslen(p) + 1)
        if (!_wcsnicmp(prefix, p, wcslen(prefix)))
            result.emplace_back(p + wcslen(prefix));
    return result;
}
bool belongs(std::wstring path)
{
    auto serial = current();
    if (serial.empty())
        return false;
    auto wanted = prefix + serial;
    DEVINST node;
    if (CM_Locate_DevNodeW(&node, path.data(), 0) != CR_SUCCESS)
        return false;
    for (int i = 0; i < 3; i++)
    {
        DEVINST parent;
        wchar_t id[MAX_DEVICE_ID_LEN]{};
        if (CM_Get_Parent(&parent, node, 0) != CR_SUCCESS ||
            CM_Get_Device_IDW(parent, id, MAX_DEVICE_ID_LEN, 0) != CR_SUCCESS)
            return false;
        if (!_wcsicmp(id, wanted.c_str()))
            return true;
        node = parent;
    }
    return false;
}
bool matchesCamera(const wchar_t *link)
{
    wchar_t id[MAX_DEVICE_ID_LEN]{};
    ULONG size = sizeof(id);
    DEVPROPTYPE type;
    return CM_Get_Device_Interface_PropertyW(link, &DEVPKEY_Device_InstanceId, &type, (BYTE *)id, &size, 0) ==
               CR_SUCCESS &&
           belongs(id);
}
int speed()
{
    DEVINST node, hub;
    auto path = prefix + current();
    ULONG port = 0, size = sizeof(port);
    DEVPROPTYPE type;
    if (CM_Locate_DevNodeW(&node, path.data(), 0) != CR_SUCCESS ||
        CM_Get_Parent(&hub, node, 0) != CR_SUCCESS ||
        CM_Get_DevNode_PropertyW(node, &DEVPKEY_Device_Address, &type, (BYTE *)&port, &size, 0) != CR_SUCCESS)
        return -1;
    return usbLinkSpeed(hub, port);
}
struct Picker
{
    std::vector<std::wstring> ids;
    static INT_PTR CALLBACK dialog(HWND dlg, UINT msg, WPARAM w, LPARAM l)
    {
        if (preferences::suppressScreenSaver(msg, w))
            return TRUE;
        auto self = (Picker *)GetWindowLongPtr(dlg, DWLP_USER);
        if (msg == WM_INITDIALOG)
        {
            self = (Picker *)l;
            SetWindowLongPtr(dlg, DWLP_USER, l);
        }
        else if (msg == WM_CLOSE || (msg == WM_COMMAND && LOWORD(w) == IDCANCEL))
        {
            EndDialog(dlg, IDCANCEL);
            return TRUE;
        }
        if (!self)
            return FALSE;
        if (msg == WM_INITDIALOG || (msg == WM_COMMAND && LOWORD(w) == BOARD_REFRESH))
        {
            self->ids = connected();
            HWND list = GetDlgItem(dlg, BOARD_LIST);
            SendMessage(list, CB_RESETCONTENT, 0, 0);
            int row = -1;
            for (auto &id : self->ids)
            {
                auto label = L"NV601    /    " + id;
                int index = int(SendMessage(list, CB_ADDSTRING, 0, (LPARAM)label.c_str()));
                if (id == current() || self->ids.size() == 1)
                    row = index;
            }
            SendMessage(list, CB_SETCURSEL, row, 0);
            EnableWindow(GetDlgItem(dlg, IDOK), row >= 0);
            SetDlgItemText(dlg, BOARD_NOTE,
                           self->ids.empty() ? L"NV601 を接続し、再検索してください。"
                                             : L"映像・音声・デバイス音量・USB 速度・AI 補正の対象を選択");
            return TRUE;
        }
        if (msg != WM_COMMAND)
            return FALSE;
        int row = int(SendDlgItemMessage(dlg, BOARD_LIST, CB_GETCURSEL, 0, 0));
        if (LOWORD(w) == BOARD_LIST && HIWORD(w) == CBN_SELCHANGE)
        {
            EnableWindow(GetDlgItem(dlg, IDOK), row >= 0);
            return TRUE;
        }
        if (LOWORD(w) == IDOK && row >= 0 && row < self->ids.size())
        {
            auto devices = connected();
            auto &id = self->ids[row];
            if (std::find(devices.begin(), devices.end(), id) == devices.end())
            {
                SendMessage(dlg, WM_COMMAND, BOARD_REFRESH, 0);
                return TRUE;
            }
            choose(id);
            EndDialog(dlg, IDOK);
            return TRUE;
        }
        return FALSE;
    }
};
bool pick(HWND parent)
{
    Picker data;
    return DialogBoxParam(GetModuleHandle(nullptr), MAKEINTRESOURCE(BOARD_DIALOG), parent, Picker::dialog,
                          (LPARAM)&data) == IDOK;
}
} // namespace boards
