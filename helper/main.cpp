// soundbar-helper.exe – privileged one-shot jobs for the installer (architecture.md 3.3):
//   soundbar-helper driver-install <path\sbaudio.inf>   create ROOT\SoundBarAudio (if missing) and install the driver
//   soundbar-helper driver-remove [<path\sbaudio.inf>]  remove the device and the driver package
//   soundbar-helper driver-status                       0 = running, 1 = not installed, 2 = problem
// Install/remove need administrator rights (the installer runs elevated); status works for every user. Exit code 3010 = reboot required.
// Deviation (docs/deviations.md): a command-line tool for now, not yet the Windows service of the architecture.

#include <windows.h>
#include <cfgmgr32.h>
#include <newdev.h>
#include <setupapi.h>

#include <cstdio>
#include <string>
#include <vector>

namespace {

constexpr wchar_t kHardwareId[] = L"ROOT\\SoundBarAudio";
const GUID kMediaClass = {0x4d36e96c, 0xe325, 0x11ce, {0xbf, 0xc1, 0x08, 0x00, 0x2b, 0xe1, 0x03, 0x18}};

void print_error(const wchar_t* what) {
    const DWORD e = GetLastError();
    wchar_t* msg = nullptr;
    FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, nullptr, e, 0,
                   reinterpret_cast<wchar_t*>(&msg), 0, nullptr);
    fwprintf(stderr, L"%ls failed: 0x%08lx %ls\n", what, e, msg ? msg : L"");
    if (msg) LocalFree(msg);
}

// Calls fn(info, data) for every device (present or not) whose hardware IDs contain ours.
template <class Fn>
int for_each_device(Fn fn) {
    HDEVINFO set = SetupDiGetClassDevsW(&kMediaClass, nullptr, nullptr, 0);
    if (set == INVALID_HANDLE_VALUE) return 0;
    int n = 0;
    SP_DEVINFO_DATA d{};
    d.cbSize = sizeof d;
    for (DWORD i = 0; SetupDiEnumDeviceInfo(set, i, &d); ++i) {
        wchar_t ids[1024] = {};
        if (!SetupDiGetDeviceRegistryPropertyW(set, &d, SPDRP_HARDWAREID, nullptr, reinterpret_cast<BYTE*>(ids), static_cast<DWORD>(sizeof ids - 2 * sizeof(wchar_t)), nullptr))
            continue;
        for (const wchar_t* p = ids; *p; p += wcslen(p) + 1) {
            if (_wcsicmp(p, kHardwareId) == 0) {
                ++n;
                fn(set, d);
                break;
            }
        }
    }
    SetupDiDestroyDeviceInfoList(set);
    return n;
}

bool create_root_device() {
    HDEVINFO set = SetupDiCreateDeviceInfoList(&kMediaClass, nullptr);
    if (set == INVALID_HANDLE_VALUE) {
        print_error(L"SetupDiCreateDeviceInfoList");
        return false;
    }
    SP_DEVINFO_DATA d{};
    d.cbSize = sizeof d;
    bool ok = SetupDiCreateDeviceInfoW(set, L"MEDIA", &kMediaClass, nullptr, nullptr, DICD_GENERATE_ID, &d) != FALSE;
    if (!ok) print_error(L"SetupDiCreateDeviceInfo");
    if (ok) {
        // REG_MULTI_SZ: the ID and two terminating zeros
        std::wstring multi(kHardwareId);
        multi.push_back(L'\0');
        multi.push_back(L'\0');
        ok = SetupDiSetDeviceRegistryPropertyW(set, &d, SPDRP_HARDWAREID, reinterpret_cast<const BYTE*>(multi.data()),
                                               static_cast<DWORD>(multi.size() * sizeof(wchar_t))) != FALSE;
        if (!ok) print_error(L"SetupDiSetDeviceRegistryProperty");
    }
    if (ok) {
        ok = SetupDiCallClassInstaller(DIF_REGISTERDEVICE, set, &d) != FALSE;
        if (!ok) print_error(L"DIF_REGISTERDEVICE");
    }
    SetupDiDestroyDeviceInfoList(set);
    return ok;
}

int driver_install(const wchar_t* inf) {
    wchar_t full[MAX_PATH];
    if (GetFullPathNameW(inf, MAX_PATH, full, nullptr) == 0 || GetFileAttributesW(full) == INVALID_FILE_ATTRIBUTES) {
        fwprintf(stderr, L"INF not found: %ls\n", inf);
        return 2;
    }
    if (for_each_device([](HDEVINFO, SP_DEVINFO_DATA&) {}) == 0 && !create_root_device()) return 2;
    BOOL reboot = FALSE;
    if (!UpdateDriverForPlugAndPlayDevicesW(nullptr, kHardwareId, full, INSTALLFLAG_FORCE, &reboot)) {
        print_error(L"UpdateDriverForPlugAndPlayDevices");
        return 2;
    }
    wprintf(L"SoundBar Virtual Audio installed%ls\n", reboot ? L" (restart required)" : L"");
    return reboot ? 3010 : 0;
}

int driver_remove(const wchar_t* inf) {
    BOOL reboot = FALSE;
    const int n = for_each_device([&](HDEVINFO set, SP_DEVINFO_DATA& d) {
        BOOL r = FALSE;
        if (!DiUninstallDevice(nullptr, set, &d, 0, &r)) print_error(L"DiUninstallDevice");
        reboot = reboot || r;
    });
    if (inf != nullptr) {
        wchar_t full[MAX_PATH];
        if (GetFullPathNameW(inf, MAX_PATH, full, nullptr) != 0) {
            BOOL r = FALSE;
            if (!DiUninstallDriverW(nullptr, full, 0, &r)) print_error(L"DiUninstallDriver");
            reboot = reboot || r;
        }
    }
    wprintf(L"removed %d device(s)%ls\n", n, reboot ? L" (restart required)" : L"");
    return reboot ? 3010 : 0;
}

int driver_status() {
    int result = 1;
    for_each_device([&](HDEVINFO, SP_DEVINFO_DATA& d) {
        ULONG status = 0, problem = 0;
        if (CM_Get_DevNode_Status(&status, &problem, d.DevInst, 0) == CR_SUCCESS && (status & DN_STARTED) && problem == 0) {
            result = 0;
        } else if (result != 0) {
            result = 2;
            wprintf(L"device present, problem code %lu%ls\n", problem,
                    problem == CM_PROB_UNSIGNED_DRIVER ? L" (driver not signed for this system – see docs/driver.md)" : L"");
        }
    });
    if (result == 0) wprintf(L"SoundBar Virtual Audio is running\n");
    if (result == 1) wprintf(L"SoundBar Virtual Audio is not installed\n");
    return result;
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    if (argc >= 3 && wcscmp(argv[1], L"driver-install") == 0) return driver_install(argv[2]);
    if (argc >= 2 && wcscmp(argv[1], L"driver-remove") == 0) return driver_remove(argc >= 3 ? argv[2] : nullptr);
    if (argc >= 2 && wcscmp(argv[1], L"driver-status") == 0) return driver_status();
    fwprintf(stderr, L"usage: soundbar-helper driver-install <inf> | driver-remove [<inf>] | driver-status\n");
    return 64;
}
