#include <windows.h>
#include <setupapi.h>
#include <initguid.h>
#include <devpkey.h>
#include <usbiodef.h>
#include <usbioctl.h>
#include <cstdio>
#pragma comment(lib, "setupapi")
int usbLinkSpeed(DWORD hubId = 0, DWORD port = 0)
{
    auto set = SetupDiGetClassDevs(&GUID_DEVINTERFACE_USB_HUB, nullptr, nullptr,
                                   DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    SP_DEVICE_INTERFACE_DATA d{sizeof(d)};
    int speed = -1;
    for (int i = 0; SetupDiEnumDeviceInterfaces(set, nullptr, &GUID_DEVINTERFACE_USB_HUB, i, &d); ++i)
    {
        alignas(8) BYTE buf[4096]{};
        auto p = (SP_DEVICE_INTERFACE_DETAIL_DATA *)buf;
        p->cbSize = sizeof(*p);
        SP_DEVINFO_DATA hubInfo{sizeof(hubInfo)};
        if (!SetupDiGetDeviceInterfaceDetail(set, &d, p, sizeof(buf), nullptr, &hubInfo) ||
            (hubId && hubInfo.DevInst != hubId))
            continue;
        auto h = CreateFile(p->DevicePath, GENERIC_WRITE, FILE_SHARE_WRITE | FILE_SHARE_READ, nullptr,
                            OPEN_EXISTING, 0, nullptr);
        if (h == INVALID_HANDLE_VALUE)
            continue;
        DWORD n;
        USB_NODE_INFORMATION hub{};
        if (DeviceIoControl(h, IOCTL_USB_GET_NODE_INFORMATION, &hub, sizeof hub, &hub, sizeof hub, &n,
                            nullptr))
            for (int j = 1; j <= hub.u.HubInformation.HubDescriptor.bNumberOfPorts; j++)
            {
                if (port && port != j)
                    continue;
                alignas(8) BYTE info[2048]{};
                auto &c = *(USB_NODE_CONNECTION_INFORMATION_EX *)info;
                c.ConnectionIndex = j;
                if (!DeviceIoControl(h, IOCTL_USB_GET_NODE_CONNECTION_INFORMATION_EX, &c, sizeof info, &c,
                                     sizeof info, &n, nullptr) ||
                    c.ConnectionStatus != DeviceConnected)
                    continue;
                auto &a = c.DeviceDescriptor;
#ifdef VIEW_APP
                if (a.idVendor != 0x1b80 || a.idProduct != 0xe11e)
#else
                if (a.idVendor != 0x1b80 && a.bDeviceClass != 9)
#endif
                    continue;
                USB_NODE_CONNECTION_INFORMATION_EX_V2 v{};
                v.ConnectionIndex = j;
                v.Length = sizeof v;
                v.SupportedUsbProtocols.Usb300 = 1;
                if (!DeviceIoControl(h, IOCTL_USB_GET_NODE_CONNECTION_INFORMATION_EX_V2, &v, sizeof v, &v,
                                     sizeof v, &n, nullptr))
                    continue;
                auto f = v.Flags;
#ifndef VIEW_APP
                printf("%04X:%04X port %d USB%04X SS=%d SSP=%d SSPcap=%d hub=%ls\n", a.idVendor, a.idProduct,
                       j, a.bcdUSB, f.DeviceIsOperatingAtSuperSpeedOrHigher,
                       f.DeviceIsOperatingAtSuperSpeedPlusOrHigher, f.DeviceIsSuperSpeedPlusCapableOrHigher,
                       p->DevicePath);
#endif
                if (a.idVendor == 0x1b80 && a.idProduct == 0xe11e)
                {
                    speed = f.DeviceIsOperatingAtSuperSpeedPlusOrHigher ? 10
                            : f.DeviceIsOperatingAtSuperSpeedOrHigher   ? 5
                                                                        : 2;
#ifndef VIEW_APP
                    printf("\n*** NV601 link: %s ***\n\n",
                           f.DeviceIsOperatingAtSuperSpeedPlusOrHigher ? "SuperSpeedPlus (10 Gbps or higher)"
                           : f.DeviceIsOperatingAtSuperSpeedOrHigher   ? "SuperSpeed (5 Gbps)"
                                                                       : "USB 2.0 or lower");
#endif
                }
            }
        CloseHandle(h);
    }
    SetupDiDestroyDeviceInfoList(set);
    return speed;
}
#ifndef VIEW_APP
int main()
{
    bool found = usbLinkSpeed() >= 0;
    if (!found)
        puts("NV601 link unavailable. Check cable and USB port.");
    return !found;
}
#endif
