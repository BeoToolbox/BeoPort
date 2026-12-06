// C++ port of Installer.cs.
#pragma once

#include <functional>
#include <string>

namespace BeoPortSetup {

/// <summary>Installs the unpacked B&amp;O files, replaces BeoIpcML with the rebuild and writes the registry values.
/// Errors → SetupError.</summary>
class Installer final
{
public:
    Installer(std::wstring setupExe, std::wstring targetDir, bool installDriver, std::function<void(const std::wstring&)> log);

    /// <summary>Result of the USB driver step, for the last wizard page.</summary>
    std::wstring DriverStatus = L"USB driver: not selected";

    /// <summary>Files of the rebuild, next to the setup; they replace the original BeoIpcML.exe.
    /// C++ port: the C++ BeoIpcML with MLsrv and MLsrvControl instead of the .NET files.</summary>
    static constexpr const wchar_t* RebuildFiles[] = {L"BeoIpcML.exe", L"mlsrv.dll", L"mlsrvcontrol.dll"};

    /// <summary>COM servers the original setup registers (recorded from an installation in a clean Windows Sandbox):
    /// the DLLs and DirectShow filters (.ax) through DllRegisterServer, the EXE through /RegServer.</summary>
    static constexpr const wchar_t* ComDlls[] = {L"AudioPlayer.dll", L"BeoPhotoPlayer.dll", L"BeoSTEngine.dll",
        L"BeoVideoEngine.dll", L"WmpEngine.dll", L"NDxAudDec2.ax", L"NDxParser.ax"};
    static constexpr const wchar_t* ComExes[] = {L"BeoTVsrv.exe"};

    /// <summary>Folder of the setup EXE (C#: AppContext.BaseDirectory).</summary>
    static std::wstring BaseDirectory();

    void Run();

    /// <summary>Only the USB driver step (also the mode "Nur USB-Treiber einrichten"); sets <see cref="DriverStatus"/>.</summary>
    void InstallDriver();

private:
    std::wstring setupExe;
    std::wstring targetDir;
    bool installDriver;
    std::function<void(const std::wstring&)> log;

    void CopyFiles();
    void RegisterComServers();
    void ReplaceBeoIpcML();
    void WriteRegistry();
    void CreateShortcut();
};

} // namespace BeoPortSetup
