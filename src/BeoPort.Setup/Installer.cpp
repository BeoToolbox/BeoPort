// C++ port of Installer.cs.
#include "Installer.h"

#include "InstallShieldCab.h"
#include "SetupError.h"
#include "WinUsbDriver.h"

#include <windows.h>
#include <setupapi.h>

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <optional>
#include <vector>

namespace BeoPortSetup {

namespace {

constexpr wchar_t Root[] = L"Software\\Bang & Olufsen\\";

// File group in data1.hdr → folder below the target (recorded from an installation by the original setup).
struct GroupFolder
{
    const wchar_t* Group;
    const wchar_t* Folder;
};
constexpr GroupFolder Groups[] = {
    {L"Dll", L""}, {L"Exe files", L""}, {L"Misc", L""}, {L"Hex", L""}, {L"USB Driver AMD64", L""},
    {L"Guide", L"Guide"}, {L"Resources", L"Resources"},
};

const wchar_t* FolderOf(const std::wstring& group)
{
    for (const auto& g : Groups)
        if (_wcsicmp(g.Group, group.c_str()) == 0)
            return g.Folder;
    return nullptr;
}

void WriteAllBytes(const std::wstring& path, const std::vector<uint8_t>& data)
{
    const HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE)
        ThrowLastError();
    DWORD written = 0;
    const bool ok = WriteFile(file, data.data(), static_cast<DWORD>(data.size()), &written, nullptr) && written == data.size();
    const auto error = GetLastError();
    CloseHandle(file);
    if (!ok)
        ThrowWin32(error);
}

void Copy(const std::wstring& from, const std::wstring& to)
{
    if (!CopyFileW(from.c_str(), to.c_str(), FALSE))
        ThrowLastError();
}

// HKCU key in the 32-bit view (C#: RegistryKey.OpenBaseKey(CurrentUser, Registry32).CreateSubKey).
class Key
{
public:
    explicit Key(const std::wstring& path)
    {
        const auto status = RegCreateKeyExW(HKEY_CURRENT_USER, path.c_str(), 0, nullptr, 0, KEY_READ | KEY_WRITE | KEY_WOW64_32KEY, nullptr, &key, nullptr);
        if (status != ERROR_SUCCESS)
            ThrowWin32(static_cast<DWORD>(status));
    }
    ~Key() { RegCloseKey(key); }
    Key(const Key&) = delete;
    Key& operator=(const Key&) = delete;

    bool Has(const wchar_t* name) const
    {
        return RegQueryValueExW(key, name, nullptr, nullptr, nullptr, nullptr) == ERROR_SUCCESS;
    }

    void Set(const wchar_t* name, DWORD type, const void* data, size_t size) const
    {
        const auto status = RegSetValueExW(key, name, 0, type, static_cast<const BYTE*>(data), static_cast<DWORD>(size));
        if (status != ERROR_SUCCESS)
            ThrowWin32(static_cast<DWORD>(status));
    }

    void Set(const wchar_t* name, const std::wstring& value) const
    {
        Set(name, REG_SZ, value.c_str(), (value.size() + 1) * sizeof(wchar_t));
    }

private:
    HKEY key = nullptr;
};

std::wstring ToUpperInvariant(const std::wstring& text)
{
    if (text.empty())
        return text;
    std::wstring result(text.size(), L'\0');
    if (LCMapStringEx(LOCALE_NAME_INVARIANT, LCMAP_UPPERCASE, text.c_str(), static_cast<int>(text.size()), result.data(),
            static_cast<int>(result.size()), nullptr, nullptr, 0) == 0)
        ThrowLastError();
    return result;
}

// BeoReg1.dll 0x10001720: machine fingerprint that BeoRegister stores after a registration. While it is missing,
// BeoPlayer runs the registration (product dialog / "Internet connection not available") at every start.
// Hardware IDs of the present PCI system devices (last index first), XORed with a fixed key, the index and
// InstallDate; header 0100 F102 + length.
std::optional<std::vector<uint8_t>> UniqueKey()
{
    GUID system = {0x4D36E97D, 0xE325, 0x11CE, {0xBF, 0xC1, 0x08, 0x00, 0x2B, 0xE1, 0x03, 0x18}};
    const HDEVINFO set = SetupDiGetClassDevsA(&system, "PCI", nullptr, DIGCF_PRESENT);
    if (set == INVALID_HANDLE_VALUE)
        return std::nullopt;
    struct Destroy
    {
        HDEVINFO set;
        ~Destroy() { SetupDiDestroyDeviceInfoList(set); }
    } destroy{set};

    std::vector<std::vector<uint8_t>> ids;
    SP_DEVINFO_DATA info{};
    info.cbSize = sizeof info;
    for (DWORD i = 0; SetupDiEnumDeviceInfo(set, i, &info); i++)
    {
        DWORD size = 0;
        SetupDiGetDeviceRegistryPropertyA(set, &info, SPDRP_HARDWAREID, nullptr, nullptr, 0, &size);
        std::vector<uint8_t> id(size);
        ids.push_back(SetupDiGetDeviceRegistryPropertyA(set, &info, SPDRP_HARDWAREID, nullptr, id.data(), size, nullptr) ? id : std::vector<uint8_t>{});
    }
    std::reverse(ids.begin(), ids.end());
    std::vector<uint8_t> data;
    for (const auto& id : ids)
        data.insert(data.end(), id.begin(), id.end());
    if (data.empty())
        return std::nullopt;

    // 32-bit view like the original; missing value = 0.
    DWORD date = 0;
    DWORD dateSize = sizeof date;
    if (RegGetValueW(HKEY_LOCAL_MACHINE, L"Software\\Microsoft\\Windows NT\\CurrentVersion", L"InstallDate",
            RRF_RT_REG_DWORD | RRF_SUBKEY_WOW6432KEY, nullptr, &date, &dateSize) != ERROR_SUCCESS)
        date = 0;
    uint8_t dateBytes[4];
    std::memcpy(dateBytes, &date, 4);
    static constexpr uint8_t key[] = {0x27, 0xF8, 0x2D, 0x2E, 0xE6, 0x32, 0xB4, 0x2B};

    std::vector<uint8_t> result(data.size() + 8);
    result[0] = 0x00; result[1] = 0x01; result[2] = 0xF1; result[3] = 0x02;
    const auto length = static_cast<int32_t>(data.size());
    std::memcpy(result.data() + 4, &length, 4);
    for (size_t i = 0; i < data.size(); i++)
        result[8 + i] = static_cast<uint8_t>(key[i & 7] ^ dateBytes[i & 3] ^ data[i] ^ static_cast<uint8_t>(i));
    return result;
}

} // namespace

std::wstring Installer::BaseDirectory()
{
    std::wstring path(MAX_PATH, L'\0');
    for (;;)
    {
        const auto length = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
        if (length == 0)
            ThrowLastError();
        if (length < path.size())
        {
            path.resize(length);
            break;
        }
        path.resize(path.size() * 2);
    }
    return std::filesystem::path(path).parent_path().wstring();
}

Installer::Installer(std::wstring setupExe, std::wstring targetDir, bool installDriver, std::function<void(const std::wstring&)> log)
    : setupExe(std::move(setupExe)), targetDir(std::move(targetDir)), installDriver(installDriver), log(std::move(log))
{
}

void Installer::Run()
{
    CopyFiles();
    ReplaceBeoIpcML();
    WriteRegistry();
    if (!installDriver)
        return;
    InstallDriver();
}

void Installer::InstallDriver()
{
    try
    {
        DriverStatus = WinUsbDriver::Install(log)
            ? L"USB driver: set up successfully"
            : L"USB driver: NOT set up – no box connected";
    }
    catch (const SetupError& ex)
    {
        DriverStatus = L"USB driver: FAILED – " + ex.message;
    }
    log(DriverStatus);
}

void Installer::CopyFiles()
{
    log(L"Extracting " + std::filesystem::path(setupExe).filename().wstring() + L" …");
    const InstallShieldCab cab(setupExe);
    int count = 0;
    for (const auto& f : cab.Files())
    {
        const auto* folder = FolderOf(f.Group);
        if (folder == nullptr)
            continue;
        const auto path = std::filesystem::path(targetDir) / folder / f.Directory / f.Name;
        std::error_code error;
        std::filesystem::create_directories(path.parent_path(), error);
        if (error)
            ThrowWin32(static_cast<DWORD>(error.value()));
        WriteAllBytes(path.wstring(), cab.Extract(f));
        count++;
    }
    log(std::to_wstring(count) + L" files installed to " + targetDir + L".");
}

// The original stays next to it as BeoIpcML.exe.original.
void Installer::ReplaceBeoIpcML()
{
    const auto original = (std::filesystem::path(targetDir) / L"BeoIpcML.exe").wstring();
    Copy(original, original + L".original");
    const auto base = std::filesystem::path(BaseDirectory());
    for (const auto* name : RebuildFiles)
        Copy((base / name).wstring(), (std::filesystem::path(targetDir) / name).wstring());
    log(L"BeoIpcML.exe replaced by the rebuild (original kept as BeoIpcML.exe.original), mlsrv.dll and mlsrvcontrol.dll added.");
}

// HKCU values that no original program creates itself (the HKLM value comes with the driver).
void Installer::WriteRegistry()
{
    {
        const Key key(std::wstring(Root) + L"BeoReg");
        if (!key.Has(L"UniqueKey"))
            if (const auto unique = UniqueKey())
                key.Set(L"UniqueKey", REG_BINARY, unique->data(), unique->size());
    }
    {
        const Key key(std::wstring(Root) + L"BeoPlayer\\Web");
        if (!key.Has(L"ShowHistory"))
        {
            const DWORD zero = 0;
            key.Set(L"ShowHistory", REG_DWORD, &zero, sizeof zero);
        }
    }
    // N.RADIO: the original registration (BeoReg2, its server is gone) stored these two. The list server still
    // answers; it accepts any UserId, "0" is our choice.
    {
        const Key key(std::wstring(Root) + L"BeoPlayer\\N.Radio");
        if (!key.Has(L"ServerURL"))
            key.Set(L"ServerURL", L"http://nradio.beoplayer.com/nradiodata.asp");
        if (!key.Has(L"UserId"))
            key.Set(L"UserId", L"0");
    }
    // BeoIpc participants for the configuration dialog and video; the original BeoIpcML enters them only when the
    // EXE lies next to it. Path in upper case as the original writes it.
    static constexpr const wchar_t* clients[][2] = {{L"SystemConfig", L"BeoIpcConfig.exe"}, {L"Video", L"BeoIpcVideo.exe"}};
    for (const auto& [client, exe] : clients)
    {
        const Key key(std::wstring(Root) + L"BeoIpc\\BeoLinkPC\\" + client);
        key.Set(L"Application", ToUpperInvariant((std::filesystem::path(targetDir) / exe).wstring()));
        key.Set(L"Parameters", L"");
    }
    log(L"Registry values written (UniqueKey, ShowHistory, N.Radio, SystemConfig, Video).");
}

} // namespace BeoPortSetup
