// C++ port of Program.cs.
#include "BeoIPC.h"
#include "Beoutils.h"
#include "CommandHookProxy.h"
#include "DotNet.h"
#include "IpcSourceControlProxy.h"
#include "MLsrvConfig.h"
#include "MlAaux.h"
#include "MlAtape.h"
#include "MlCd.h"
#include "MlDoorcam.h"
#include "MlDvd.h"
#include "MlRadio.h"
#include "MlSat.h"
#include "MlTv.h"
#include "MlVAux.h"
#include "MlVtape.h"
#include "MlVtape2.h"
#include "MlipcSystem.h"
#include "PcCdProxy.h"
#include "PcNavigatorProxy.h"
#include "PcNetMusicProxy.h"
#include "PcNetRadioProxy.h"
#include "PcPc.h"
#include "PcPhotoProxy.h"
#include "PcTv.h"
#include "PcVideoProxy.h"
#include "PcWebProxy.h"

#include <windows.h>
#include <shellapi.h>

#include <cstdio>
#include <cstdlib>
#include <format>
#include <functional>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

using namespace BeoIpcML;

namespace {

// Result of MLsrvRegistrySettingsRead (var parameter in the original).
struct RegistrySettings
{
    bool UseUSB;
    bool UseGrayBox;
    uint16_t DelayInitialise;
    uint8_t LastLegalAdr;
    bool LocalTVavailable;
    bool ForceType2connections;
    uint8_t SystemConfiguration;
    uint8_t InternetSwitch;
    uint8_t OptionsProgramming;
    bool DisablePCNavigator;
    uint8_t ActiveSourceDefault;
    bool ActiveSourceDefaultForce;
};

// Writes every output to the console and to the log file.
class LogWriter final : public DotNet::TextWriter
{
public:
    LogWriter(DotNet::TextWriter& console, FILE* file) : console(console), file(file) {}

    void WriteLine(const std::string& value) override
    {
        console.WriteLine(value);
        // C# StreamWriter (UTF-8, Environment.NewLine, AutoFlush).
        fputs(value.c_str(), file);
        fputs("\r\n", file);
        fflush(file);
    }

private:
    DotNet::TextWriter& console;
    FILE* file;
};

int Value(mlsrv_TMLserverSettings* registry, const char* name)
{
    return MLsrvApi::Call(&mlsrv_TMLserverSettings_ValueExists, registry, mlsrv_TMLserverSettings_BeoLinkPC, name)
        ? MLsrvApi::Call(&mlsrv_TMLserverSettings_ReadInteger, registry, mlsrv_TMLserverSettings_BeoLinkPC, name)
        : 0;
}

// 0x420f348 "MLsrvRegistrySettingsRead": create missing values with defaults, read, check SystemConfiguration and
// LastLegalAdr (with configuration 4–7 address 1 instead of 0x29).
RegistrySettings MLsrvRegistrySettingsRead(mlsrv_TMLserverSettings* registry)
{
    const auto Read = [registry](const char* name, int defaultValue) {
        return MLsrvApi::Call(&mlsrv_TMLserverSettings_RegReadInt, registry, mlsrv_TMLserverSettings_BeoLinkPC, name, defaultValue);
    };

    Read("ShowServerIcon", 0);
    const auto useUsb = Read("UseUSB", 1) != 0;
    Read("USBcommLogger", 0);
    const auto useGrayBox = Read("UseGrayBox", 1) != 0;
    const auto delayInitialise = static_cast<uint16_t>(Read("DelayInitialise", 500));
    auto lastLegalAdr = Read("LastLegalAdr", 0x29);
    const auto localTv = Read("LocalTVavailable", 1) != 0;
    const auto forceType2 = Read("ForceType2connections", 0) != 0;
    auto conf = Read("SystemConfiguration", 3);
    const auto internetSwitch = Read("InternetSwitch", 1);
    const auto activeSourceDefault = Read("ActiveSourceDefault", static_cast<uint8_t>(mlsrv_MlSource_NMusic));
    const auto activeSourceDefaultForce = Read("ActiveSourceDefaultForce", 1) != 0;
    const auto optionsProgramming = Read("OptionsProgramming", 0);
    const auto disablePcNavigator = Read("DisablePCNavigator", 0) != 0;
    if (conf < 1 || conf > 8)
    {
        conf = 3;
        MLsrvApi::Call(&mlsrv_TMLserverSettings_WriteInteger, registry, mlsrv_TMLserverSettings_BeoLinkPC, "SystemConfiguration", conf);
    }
    if (lastLegalAdr < 1 || lastLegalAdr > 0x7F)
    {
        lastLegalAdr = 0x29;
        MLsrvApi::Call(&mlsrv_TMLserverSettings_WriteInteger, registry, mlsrv_TMLserverSettings_BeoLinkPC, "LastLegalAdr", lastLegalAdr);
    }
    if (conf >= 4 && conf <= 7 && lastLegalAdr == 0x29)
    {
        lastLegalAdr = 1;
        MLsrvApi::Call(&mlsrv_TMLserverSettings_WriteInteger, registry, mlsrv_TMLserverSettings_BeoLinkPC, "LastLegalAdr", lastLegalAdr);
    }
    return RegistrySettings{useUsb, useGrayBox, delayInitialise, static_cast<uint8_t>(lastLegalAdr), localTv, forceType2,
        static_cast<uint8_t>(conf), static_cast<uint8_t>(internetSwitch), static_cast<uint8_t>(optionsProgramming), disablePcNavigator,
        static_cast<uint8_t>(activeSourceDefault), activeSourceDefaultForce};
}

// C++ port: TMLserverControl.Post(Action) → mlsrvcontrol_Post with a trampoline. A posted action must not throw
// (C interface); an exception is reported like TMLserverControl.ThreadException.
void ControlPost(mlsrvcontrol* control, std::function<void()> action)
{
    MLsrvApi::ControlCall(
        &mlsrvcontrol_Post, control,
        [](void* context) {
            const std::unique_ptr<std::function<void()>> posted(static_cast<std::function<void()>*>(context));
            MLsrvApi::Callback([&] { (*posted)(); });
        },
        new std::function<void()>(std::move(action)));
}

// C++ port: state the captureless MLsrv callbacks reach via their context (C#: closures of the top-level program).
struct ProgramState
{
    mlsrv_TMLserverAdmin* Admin = nullptr;
    std::function<void()> Connected; // C#: Action? connected
};

// Console.CancelKeyPress: Ctrl+C/Ctrl+Break end the message loop instead of the process.
TBeoMessageWindow* cancelWindow = nullptr;

BOOL WINAPI CancelKeyPress(DWORD type)
{
    if (type != CTRL_C_EVENT && type != CTRL_BREAK_EVENT)
        return FALSE;
    cancelWindow->Stop();
    return TRUE;
}

// C++ port: the top-level statements after the console setup (C#: an exception ends the program as unhandled).
int Main();

} // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int)
{
    int argc = 0;
    const auto argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    auto console = false;
    for (auto i = 1; i < argc; i++)
        console = console || DotNet::EqualsOrdinalIgnoreCase(DotNet::Utf8(argv[i]), "/console");
    LocalFree(argv);

    // Runs without a window (BeoPlayer starts it); "/console" opens a console window for development.
    if (console)
    {
        AllocConsole();
        // C++ port: a WIN32 program has no standard handles; connect stdout to the new console (UTF-8).
        FILE* stream;
        freopen_s(&stream, "CONOUT$", "w", stdout);
        SetConsoleOutputCP(CP_UTF8);
    }
    return Main();
}

namespace {

int Main()
{
    // Rebuild of BeoIpcML.exe, PoC state: registers the participants "System" and the audio sources,
    // writes incoming messages to the console and, on "Open" to a source, selects it at the master.
    // Must run before BeoPlayer: otherwise BeoPlayer creates a "System" itself (BeoPlayer 0x4202722).

    // Unit init of BeoIPC (0x41ee9e4): run mutex Global\BeoIpc.a.<EXE>.
    TBeoIpc::UnitInitialization();
    std::atexit([] { TBeoIpc::UnitFinalization(); }); // unit final 0x41ee9a8

    // Everything that goes to the console is also written to BeoIpcML.log next to the config file in %APPDATA%
    // (new on each start); the program folder below Program Files is not writable without administrator rights.
    const auto logPath = DotNet::Combine(DotNet::GetDirectoryName(TMLserverConfig::FilePath()), "BeoIpcML.log");
    DotNet::DirectoryCreateDirectory(DotNet::GetDirectoryName(logPath));
    FILE* logFile = nullptr;
    if (_wfopen_s(&logFile, DotNet::Wide(logPath).c_str(), L"wb") != 0 || logFile == nullptr)
        throw std::runtime_error("Could not open " + logPath);
    auto& consoleOut = DotNet::ConsoleOut();
    LogWriter logWriter(consoleOut, logFile);
    DotNet::ConsoleSetOut(logWriter);

    // Registry (original: main form TMasterLinkForm.FormCreate 0x42149d0 and the read sites in MLsrv). MLsrv.dll
    // itself knows no registry: all values of the keys "BeoLink PC" and "BeoLinkMedia" (HKCU) go into
    // TMLserverSettings; whatever MLsrv writes there (missing defaults, LastLegalAdr on stop, FirmSWver/BLHWVersion,
    // sound start values …) ends up back in the registry via OnWriteInteger/OnWriteBinary. BeoIpcML runs with the
    // original B&O software, so always the Registry; the config file only supplies CompatibilityMode.
    const auto config = TMLserverConfig::Load();
    const auto registry = MLsrvApi::Call(&mlsrv_TMLserverSettings_Create);
    TMLserverConfig::AttachRegistry(registry);

    // FormCreate step 2: "Debug" and "DebugAll" (> 0 = on).
    const auto debug = Value(registry, "Debug") > 0;
    const auto debugAll = Value(registry, "DebugAll") > 0;

    // FormCreate step 5: MLsrvRegistrySettingsRead (0x420f348); with SystemConfiguration 4–8 high priority.
    const auto settings = MLsrvRegistrySettingsRead(registry);
    if (settings.SystemConfiguration >= 4 && settings.SystemConfiguration <= 8)
        SetPriorityClass(GetCurrentProcess(), HIGH_PRIORITY_CLASS);

    // FormCreate step 6: TMLserverAdmin.CreateInit; then ActiveSourceDefault/ActiveSourceDefaultForce to both
    // TPCMLmaster (TPCsources +0x88/+0x8c, fields +0x5c/+0x5d; 0x4214cd1).
    const auto admin = MLsrvApi::Call(&mlsrv_TMLserverAdmin_Create, debug, debugAll, settings.UseUSB, settings.UseGrayBox, settings.DelayInitialise, 1,
        settings.LastLegalAdr, settings.LocalTVavailable, settings.ForceType2connections, settings.SystemConfiguration,
        settings.InternetSwitch, settings.OptionsProgramming, settings.DisablePCNavigator, 1, registry);
    ProgramState state;
    state.Admin = admin;
    // CompatibilityMode false: follow source changes at the master (deviation from the original, see TMLcentralSources.OriginalCompatibility).
    MLsrvApi::Call(&mlsrv_TMLcentralSources_set_OriginalCompatibility, MLsrvApi::Call(&mlsrv_TMLserverAdmin_get_CentralSources, admin), config.CompatibilityMode);
    const auto pcSources = MLsrvApi::Call(&mlsrv_TMLserverAdmin_get_PCsources, admin);
    for (const auto master : {MLsrvApi::Call(&mlsrv_TPCsources_get_AudioMaster, pcSources), MLsrvApi::Call(&mlsrv_TPCsources_get_VideoMaster, pcSources)})
    {
        if (master == nullptr)
            continue;
        MLsrvApi::Call(&mlsrv_TPCMLmaster_set_ActiveSourceDefault, master, settings.ActiveSourceDefault);
        MLsrvApi::Call(&mlsrv_TPCMLmaster_set_ActiveSourceDefaultForce, master, settings.ActiveSourceDefaultForce);
    }
    const auto postOffice = MLsrvApi::Call(&mlsrv_TMLserverAdmin_get_PostOffice, admin);
    MLsrvApi::Call(&mlsrv_TMLServerBaseComponent_OnDebug,
        reinterpret_cast<mlsrv_TMLServerBaseComponent*>(admin), [](void*, mlsrv_Object*, const char* text) { MLsrvApi::Callback([&] { DotNet::ConsoleWriteLine(text); }); },
        &state);
    MLsrvApi::Call(&mlsrv_THWpostOffice_OnWarning,
        postOffice,
        [](void*, mlsrv_Object*, int32_t code, const char* text) { MLsrvApi::Callback([&] { DotNet::ConsoleWriteLine(std::format("WARNING {}: {}", code, text)); }); },
        &state);
    // prAdminStarted 0x42160f0 / prAdminStopped 0x42161fc: "POSTING!", then TSystem.Connected (0x4204e50, "DisplayTobler")
    // in the thread of the message loop (TSystem is only created further below).
    MLsrvApi::Call(&mlsrv_TMLserverAdmin_OnStarted,
        admin,
        [](void* context, mlsrv_Object*) {
            MLsrvApi::Callback([&] {
                DotNet::ConsoleWriteLine("POSTING!");
                if (const auto& connected = static_cast<ProgramState*>(context)->Connected)
                    connected();
            });
        },
        &state);
    MLsrvApi::Call(&mlsrv_TMLserverAdmin_OnStopped, admin, [](void*, mlsrv_Object*) { MLsrvApi::Callback([&] { DotNet::ConsoleWriteLine("DeviceAdmin Stopped"); }); }, &state);
    // 0x4216250 (post office +0x50): connected, initialized and admin stopped → Admin.Start.
    MLsrvApi::Call(&mlsrv_THWpostOffice_OnChange,
        postOffice,
        [](void* context, mlsrv_Object*) {
            MLsrvApi::Callback([&] {
                const auto a = static_cast<ProgramState*>(context)->Admin;
                const auto po = MLsrvApi::Call(&mlsrv_TMLserverAdmin_get_PostOffice, a);
                if (MLsrvApi::Call(&mlsrv_THWpostOffice_get_Connected, po) && MLsrvApi::Call(&mlsrv_THWpostOffice_get_Initialised, po)
                    && MLsrvApi::Call(&mlsrv_TMLserverAdmin_get_RunState, a) >= mlsrv_TMLserverAdmin_cAdminStopped)
                {
                    try
                    {
                        MLsrvApi::Call(&mlsrv_TMLserverAdmin_Start, a);
                    }
                    catch (const std::exception& ex)
                    {
                        DotNet::ConsoleWriteLine(std::format("DeviceAdmin.Start failed to start! ({})", ex.what()));
                    }
                }
            });
        },
        &state);
    // Box thread (replaces the message loop of the original for MLsrv): TMLserverControl drives timers and box.
    const auto control = MLsrvApi::ControlCall(&mlsrvcontrol_CreateFromAdmin, admin);
    MLsrvApi::ControlCall(
        &mlsrvcontrol_ThreadException, control, [](void*, const char* message) { MLsrvApi::Callback([&] { MLsrvApi::ReportThreadException(message); }); }, nullptr);
    AdminThread::Control = control;

    // TMasterLinkForm.FormCreate (0x4214d2e ff.): open database "BeoLinkPC"; on success register the programs of the
    // participants "Video" and "SystemConfig" (only if the EXE is next to this program).
    TBeoIpc database;
    database.SetGroupName("BeoLinkPC");
    if (database.Open(false))
    {
        database.RegisterApplication("Video", "BeoIpcVideo.exe");
        database.RegisterApplication("SystemConfig", "BeoIpcConfig.exe");
    }
    auto& window = database.MessageWindow();
    const std::function<void(std::function<void()>)> post = [&window](std::function<void()> action) { window.Post(std::move(action)); };

    // TSystem (main form +0x41c) is only created after all participants; until then null.
    TSystem* mainSystem = nullptr;

    // Window messages for MLsrv.dll (original: own windows of TMLserverAdmin, WndProc 0x4210448, and TUSBMLproxy,
    // 0x41cd574). Both belong in the box thread; execute synchronously there. In the original each window answers
    // separately; Windows treats a refusal (0 or BROADCAST_QUERY_DENY) by one window as a refusal.
    window.OnForeignMessage = [&](UINT message, WPARAM wParam) -> std::optional<LRESULT> {
        if (message != 0x11 && message != 0x218)
            return std::nullopt;
        // WM_POWERBROADCAST of the main form (0x421601c): wParam < 2 (suspend/standby request) → TSystem +0x260
        // "ShutDown" = 1, Application.Terminate. Not rebuilt: form +0x477 (FormDestroy then starts BLPC2det.exe).
        if (message == 0x218 && static_cast<uint64_t>(wParam) < 2)
        {
            if (mainSystem != nullptr)
                mainSystem->ShutDown = true;
            window.Stop();
        }
        std::optional<intptr_t> adminResult, postOfficeResult;
        const auto done = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        ControlPost(control, [&] {
            DotNet::TryFinally(
                [&] {
                    intptr_t value = 0;
                    if (MLsrvApi::Call(&mlsrv_TMLserverAdmin_WndProc, admin, message, static_cast<intptr_t>(wParam), &value))
                        adminResult = value;
                    if (MLsrvApi::Call(&mlsrv_TUSBMLproxy_WndProc, MLsrvApi::Call(&mlsrv_THWpostOffice_get_USBproxy, postOffice), message, static_cast<intptr_t>(wParam), &value))
                        postOfficeResult = value;
                },
                [&] { SetEvent(done); });
        });
        WaitForSingleObject(done, INFINITE);
        CloseHandle(done);
        if (adminResult == 0x424D5144 || postOfficeResult == 0x424D5144)
            return 0x424D5144;
        if (message == 0x11)
            return adminResult == 0 || postOfficeResult == 0 ? 0 : 1;
        if (adminResult)
            return *adminResult;
        if (postOfficeResult)
            return *postOfficeResult;
        return std::nullopt;
    };

    // Participants in the original's order (FormCreate 0x4214f40 ff.), each created and registered (0x41eef18), each in
    // try/except – except TPcTv. Video sources without device (SystemConfiguration 2) and the navigator proxy without
    // navigator device (DisablePCNavigator) fail in the constructor as in the original.
    // C++ port: the participants are owned here (C#: garbage collector) and released after the admin.
    std::vector<std::unique_ptr<TCustomNode>> nodes;
    std::vector<TMlSource*> sources;
    const auto Create = [&nodes]<class T>(const std::function<std::unique_ptr<T>()>& create) -> T* {
        try
        {
            auto node = create();
            node->Attach();
            const auto result = node.get();
            nodes.push_back(std::move(node));
            return result;
        }
        catch (const std::exception& ex)
        {
            DotNet::ConsoleWriteLine(std::format("{}: {}", DotNet::TypeName(typeid(T)), ex.what()));
            return nullptr;
        }
    };
    const auto AddSource = [&sources](TMlSource* source) {
        if (source != nullptr)
            sources.push_back(source);
    };
    const auto make = [&]<class T>() {
        return Create.operator()<T>([&] { return std::make_unique<T>(database, admin, post); });
    };
    AddSource(make.operator()<TPcPc>());
    AddSource(make.operator()<TMlAtape>());
    AddSource(make.operator()<TMlVaux>());
    AddSource(make.operator()<TMlDoorcam>());
    AddSource(make.operator()<TMlAaux>());
    AddSource(make.operator()<TMlRadio>());
    AddSource(make.operator()<TMlCd>());
    const auto pcCdProxy = make.operator()<TPCCdProxy>();
    const std::function<TSystem*()> getMainSystem = [&mainSystem] { return mainSystem; };
    const auto nMusicProxy = Create.operator()<TPcNetMusicProxy>(
        [&] { return std::make_unique<TPcNetMusicProxy>(database, admin, post, getMainSystem); });
    const auto nRadioProxy = Create.operator()<TPcNetRadioProxy>(
        [&] { return std::make_unique<TPcNetRadioProxy>(database, admin, post, getMainSystem); });
    const auto navigatorProxy = make.operator()<TPcNavigatorProxy>();
    make.operator()<TPcPhotoProxy>();
    make.operator()<TPcWebProxy>();
    make.operator()<TPcVideoProxy>();
    make.operator()<TIpcCommandHookProxy>();
    if (settings.LocalTVavailable)
    {
        auto pcTv = std::make_unique<TPcTv>(database, admin, post);
        pcTv->Attach();
        sources.push_back(pcTv.get());
        nodes.push_back(std::move(pcTv));
    }
    AddSource(make.operator()<TMlTv>());
    AddSource(make.operator()<TMlDvd>());
    AddSource(make.operator()<TMlSat>());
    AddSource(make.operator()<TMlVtape>());
    AddSource(make.operator()<TMlVtape2>());
    // TIpcSourceControlProxy (main form +0x418): event OnClose (+0x60) → Application.Terminate (0x4215e5c).
    Create.operator()<TIpcSourceControlProxy>([&] {
        auto proxy = std::make_unique<TIpcSourceControlProxy>(database);
        proxy->OnClose = [&window](TCustomNode&) { window.Stop(); };
        return proxy;
    });

    // Finally TSystem with debug switches (main form vmt+0xe0/+0xe4) and event OnShutDown (+0x1e8 → 0x4215e5c,
    // Application.Terminate).
    auto systemNode = std::make_unique<TSystem>(database, admin, post, [&window] { window.Stop(); }, pcCdProxy, nMusicProxy, nRadioProxy, navigatorProxy);
    const auto system = systemNode.get();
    nodes.push_back(std::move(systemNode));
    mainSystem = system;
    system->SetToblerLog(debug);
    system->DisplayTobler = debugAll;
    system->OnShutDown = [&window](TSystem&) { window.Stop(); };
    system->Attach();
    state.Connected = [&window, system] { window.Post([system] { system->Connected(); }); };

    // FormCreate step 8: start the admin only after all participants; if that fails, the program exits.
    DotNet::ConsoleWriteLine("Now starting DeviceAdmin");
    ControlPost(control, [admin, &window] {
        try
        {
            MLsrvApi::Call(&mlsrv_TMLserverAdmin_Start, admin);
        }
        catch (const std::exception& ex)
        {
            DotNet::ConsoleWriteLine(std::format("Connection to USB device failed ({})", ex.what()));
            DotNet::ConsoleWriteLine("Calling Application.Terminate");
            window.Stop();
        }
    });

    std::string names;
    for (const auto source : sources)
        names += (names.empty() ? "" : ", ") + source->ClientName();
    DotNet::ConsoleWriteLine(std::format("System und {} angemeldet, Prozessnummer {}. Ende mit Strg+C.", names, database.ProcessNumber()));
    cancelWindow = &window;
    SetConsoleCtrlHandler(CancelKeyPress, TRUE);
    window.Run();

    // FormDestroy 0x4215828 → DeviceAdminStop 0x4215ae8: if the admin is running, stop it and wait at most 400 ms for "stopped".
    const auto stopped = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    MLsrvApi::Call(&mlsrv_TMLserverAdmin_OnStopped, admin, [](void* context, mlsrv_Object*) { MLsrvApi::Callback([&] { SetEvent(static_cast<HANDLE>(context)); }); }, stopped);
    auto wasRunning = false;
    ControlPost(control, [&wasRunning, admin, stopped] {
        wasRunning = MLsrvApi::Call(&mlsrv_TMLserverAdmin_get_RunState, admin) == mlsrv_TMLserverAdmin_cAdminRunning;
        if (wasRunning)
            MLsrvApi::Call(&mlsrv_TMLserverAdmin_Stop, admin);
        else
            SetEvent(stopped);
    });
    if (WaitForSingleObject(stopped, 400) == WAIT_OBJECT_0 && wasRunning)
        DotNet::ConsoleWriteLine("STOPPED BY POSITIVE STATE");
    else if (wasRunning)
        DotNet::ConsoleWriteLine("STOPPED BY TIMEOUT!!");

    // C# using: disposed in reverse order of declaration (database, control, admin, log file).
    // C++ port: the participants are released after the admin (their events point to them) and before the settings.
    database.Dispose();
    MLsrvApi::ControlCall(&mlsrvcontrol_Destroy, control);
    AdminThread::Control = nullptr;
    MLsrvApi::Call(&mlsrv_TMLserverAdmin_Dispose, admin);
    MLsrvApi::Call(&mlsrv_TMLserverAdmin_Destroy, admin);
    nodes.clear();
    MLsrvApi::Call(&mlsrv_TMLserverSettings_Destroy, registry);
    CloseHandle(stopped);
    DotNet::ConsoleSetOut(consoleOut);
    fclose(logFile);
    return 0;
}

} // namespace
