// C++ port of WinUsbDriver.cs.
#include "WinUsbDriver.h"

#include "SetupError.h"

#include <windows.h>
#include <setupapi.h>
#include <newdev.h>

#include <algorithm>
#include <cwctype>
#include <optional>

namespace BeoPortSetup::WinUsbDriver {

namespace {

constexpr wchar_t HardwareId[] = L"USB\\VID_0CD4&PID_0101";
constexpr wchar_t InterfaceGuid[] = L"{0d3cb1c9-9cc6-46e2-9210-78e802c65e8e}";
constexpr GUID UsbDeviceClass = {0x88BAE032, 0x5A81, 0x49F0, {0xBC, 0x3D, 0xA4, 0xFF, 0x13, 0x82, 0x16, 0xD6}};
constexpr wchar_t UsbDeviceClassText[] = L"{88bae032-5a81-49f0-bc3d-a4ff138216d6}";   // C#: Guid.ToString("B")

void Check(BOOL ok)
{
    if (!ok)
        ThrowLastError();
}

std::wstring Lower(std::wstring text)
{
    std::transform(text.begin(), text.end(), text.begin(), [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });
    return text;
}

// All values of the property without the closing 0s, each 0 between them replaced by \n (as install-usb.ps1 of MLsrv;
// WinUsbDriver.cs keeps the closing 0s, so its comparison with "WinUSB" never matches).
std::optional<std::wstring> Property(HDEVINFO set, SP_DEVINFO_DATA& dev, DWORD property)
{
    BYTE buffer[2048];
    DWORD size = 0;
    if (!SetupDiGetDeviceRegistryPropertyW(set, &dev, property, nullptr, buffer, sizeof buffer, &size))
        return std::nullopt;
    std::wstring text(reinterpret_cast<const wchar_t*>(buffer), size / sizeof(wchar_t));
    while (!text.empty() && text.back() == L'\0')
        text.pop_back();
    std::replace(text.begin(), text.end(), L'\0', L'\n');
    return text;
}

void InstallWinUsb(HDEVINFO set, SP_DEVINFO_DATA& dev)
{
    // The box may still be in another class (old B&O driver); winusb.inf offers its driver only for USBDevice.
    if (dev.ClassGuid != UsbDeviceClass)
        Check(SetupDiSetDeviceRegistryPropertyW(set, &dev, SPDRP_CLASSGUID, reinterpret_cast<const BYTE*>(UsbDeviceClassText), sizeof UsbDeviceClassText));

    SP_DEVINSTALL_PARAMS_W param{};
    param.cbSize = sizeof param;
    Check(SetupDiGetDeviceInstallParamsW(set, &dev, &param));
    param.Flags |= DI_ENUMSINGLEINF;
    param.FlagsEx |= DI_FLAGSEX_ALLOWEXCLUDEDDRVS;
    wchar_t windows[MAX_PATH];
    const auto length = GetWindowsDirectoryW(windows, MAX_PATH);
    if (length == 0 || length >= MAX_PATH)
        ThrowLastError();
    std::wstring path = windows;
    if (path.back() != L'\\')
        path += L'\\';
    path += L"INF\\winusb.inf";
    wcsncpy_s(param.DriverPath, path.c_str(), _TRUNCATE);
    Check(SetupDiSetDeviceInstallParamsW(set, &dev, &param));
    Check(SetupDiBuildDriverInfoList(set, &dev, SPDIT_CLASSDRIVER));

    SP_DRVINFO_DATA_W driver{};
    driver.cbSize = sizeof driver;
    for (DWORD k = 0;; k++)
    {
        if (!SetupDiEnumDriverInfoW(set, &dev, SPDIT_CLASSDRIVER, k, &driver))
            throw SetupError{L"winusb.inf offers no driver \"WinUsb Device\" for the box."};
        if (_wcsicmp(driver.Description, L"WinUsb Device") == 0)
            break;
    }
    Check(SetupDiSetSelectedDriverW(set, &dev, &driver));
    BOOL needReboot = FALSE;
    Check(DiInstallDevice(nullptr, set, &dev, &driver, 0, &needReboot));
}

void SetInterfaceGuid(HDEVINFO set, SP_DEVINFO_DATA& dev)
{
    const HKEY key = SetupDiOpenDevRegKey(set, &dev, DICS_FLAG_GLOBAL, 0, DIREG_DEV, KEY_SET_VALUE);
    if (key == INVALID_HANDLE_VALUE)
        ThrowLastError();
    // REG_MULTI_SZ with one string: the string, its 0 and the closing 0.
    wchar_t value[std::size(InterfaceGuid) + 1]{};
    std::copy(std::begin(InterfaceGuid), std::end(InterfaceGuid), value);
    const auto status = RegSetValueExW(key, L"DeviceInterfaceGUIDs", 0, REG_MULTI_SZ, reinterpret_cast<const BYTE*>(value), sizeof value);
    RegCloseKey(key);
    if (status != ERROR_SUCCESS)
        ThrowWin32(static_cast<DWORD>(status));

    // Restart the device so that WinUSB registers the interface.
    SP_PROPCHANGE_PARAMS change{};
    change.ClassInstallHeader.cbSize = sizeof(SP_CLASSINSTALL_HEADER);
    change.ClassInstallHeader.InstallFunction = DIF_PROPERTYCHANGE;
    change.StateChange = DICS_PROPCHANGE;
    change.Scope = DICS_FLAG_GLOBAL;
    Check(SetupDiSetClassInstallParamsW(set, &dev, &change.ClassInstallHeader, sizeof change));
    Check(SetupDiCallClassInstaller(DIF_PROPERTYCHANGE, set, &dev));
}

} // namespace

bool Install(const std::function<void(const std::wstring&)>& log)
{
    const HDEVINFO set = SetupDiGetClassDevsW(nullptr, L"USB", nullptr, DIGCF_PRESENT | DIGCF_ALLCLASSES);
    if (set == INVALID_HANDLE_VALUE)
        ThrowLastError();
    struct Destroy
    {
        HDEVINFO set;
        ~Destroy() { SetupDiDestroyDeviceInfoList(set); }
    } destroy{set};

    int found = 0;
    SP_DEVINFO_DATA dev{};
    dev.cbSize = sizeof dev;
    for (DWORD i = 0; SetupDiEnumDeviceInfo(set, i, &dev); i++)
    {
        const auto ids = Property(set, dev, SPDRP_HARDWAREID);
        if (!ids || Lower(*ids).find(Lower(HardwareId)) == std::wstring::npos)
            continue;
        found++;
        const auto service = Property(set, dev, SPDRP_SERVICE);
        if (service && _wcsicmp(service->c_str(), L"WinUSB") == 0)
            log(L"Box already uses WinUSB.");
        else
        {
            InstallWinUsb(set, dev);
            log(L"Box bound to WinUSB.");
        }
        SetInterfaceGuid(set, dev);
        log(L"DeviceInterfaceGUIDs set, box restarted.");
    }
    if (found == 0)
        log(L"No box connected: USB driver not set up. Connect the box and run the setup again.");
    return found > 0;
}

} // namespace BeoPortSetup::WinUsbDriver
