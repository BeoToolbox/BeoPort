using System.Runtime.InteropServices;
using BeoIpcML;
using MLsrv;
using MLsrvControl;

// Runs without a window (BeoPlayer starts it); "/console" opens a console window for development.
if (args.Contains("/console", StringComparer.OrdinalIgnoreCase))
    AllocConsole();

[DllImport("kernel32.dll")]
static extern bool AllocConsole();

// Rebuild of BeoIpcML.exe, PoC state: registers the participants "System" and the audio sources,
// writes incoming messages to the console and, on "Open" to a source, selects it at the master.
// Must run before BeoPlayer: otherwise BeoPlayer creates a "System" itself (BeoPlayer 0x4202722).

// Unit init of BeoIPC (0x41ee9e4): run mutex Global\BeoIpc.a.<EXE>.
TBeoIpc.UnitInitialization();
AppDomain.CurrentDomain.ProcessExit += (_, _) => TBeoIpc.UnitFinalization(); // unit final 0x41ee9a8

// Everything that goes to the console is also written to BeoIpcML.log next to the config file in %APPDATA%
// (new on each start); the program folder below Program Files is not writable without administrator rights.
var logPath = Path.Combine(Path.GetDirectoryName(TMLserverConfig.FilePath)!, "BeoIpcML.log");
Directory.CreateDirectory(Path.GetDirectoryName(logPath)!);
using var logFile = new StreamWriter(logPath) { AutoFlush = true };
Console.SetOut(new LogWriter(Console.Out, logFile));

// Registry (original: main form TMasterLinkForm.FormCreate 0x42149d0 and the read sites in MLsrv). MLsrv.dll
// itself knows no registry: all values of the keys "BeoLink PC" and "BeoLinkMedia" (HKCU) go into
// TMLserverSettings; whatever MLsrv writes there (missing defaults, LastLegalAdr on stop, FirmSWver/BLHWVersion,
// sound start values …) ends up back in the registry via OnWriteInteger/OnWriteBinary. BeoIpcML runs with the
// original B&O software, so always the Registry; the config file only supplies CompatibilityMode.
var config = TMLserverConfig.Load();
var registry = new TMLserverSettings();
TMLserverConfig.AttachRegistry(registry);

// FormCreate step 2: "Debug" and "DebugAll" (> 0 = on).
var debug = Value(registry, "Debug") > 0;
var debugAll = Value(registry, "DebugAll") > 0;

// FormCreate step 5: MLsrvRegistrySettingsRead (0x420f348); with SystemConfiguration 4–8 high priority.
var settings = MLsrvRegistrySettingsRead(registry);
if (settings.SystemConfiguration is >= 4 and <= 8)
    System.Diagnostics.Process.GetCurrentProcess().PriorityClass = System.Diagnostics.ProcessPriorityClass.High;

// FormCreate step 6: TMLserverAdmin.CreateInit; then ActiveSourceDefault/ActiveSourceDefaultForce to both
// TPCMLmaster (TPCsources +0x88/+0x8c, fields +0x5c/+0x5d; 0x4214cd1).
using var admin = new TMLserverAdmin(debug, debugAll, settings.UseUSB, settings.UseGrayBox, settings.DelayInitialise, 1,
    settings.LastLegalAdr, settings.LocalTVavailable, settings.ForceType2connections, settings.SystemConfiguration,
    settings.InternetSwitch, settings.OptionsProgramming, settings.DisablePCNavigator, true, registry);
// CompatibilityMode false: follow source changes at the master (deviation from the original, see TMLcentralSources.OriginalCompatibility).
admin.CentralSources.OriginalCompatibility = config.CompatibilityMode;
foreach (var master in (TPCMLmaster?[])[admin.PCsources.AudioMaster, admin.PCsources.VideoMaster])
{
    if (master is null)
        continue;
    master.ActiveSourceDefault = settings.ActiveSourceDefault;
    master.ActiveSourceDefaultForce = settings.ActiveSourceDefaultForce;
}
admin.PostOffice.USBproxy.Telegram += (direction, bytes) => Console.WriteLine($"{DateTime.Now:HH:mm:ss.fff} Box {direction} {Convert.ToHexString(bytes)}");
admin.OnDebug += (_, text) => Console.WriteLine(text);
admin.PostOffice.OnWarning += (_, code, text) => Console.WriteLine($"WARNING {code}: {text}");
// prAdminStarted 0x42160f0 / prAdminStopped 0x42161fc: "POSTING!", then TSystem.Connected (0x4204e50, "DisplayTobler")
// in the thread of the message loop (TSystem is only created further below).
Action? connected = null;
admin.OnStarted += _ =>
{
    Console.WriteLine("POSTING!");
    connected?.Invoke();
};
admin.OnStopped += _ => Console.WriteLine("DeviceAdmin Stopped");
// 0x4216250 (post office +0x50): connected, initialized and admin stopped → Admin.Start.
admin.PostOffice.OnChange += _ =>
{
    if (admin.PostOffice.Connected && admin.PostOffice.Initialised && admin.RunState >= TMLserverAdmin.cAdminStopped)
    {
        try
        {
            admin.Start();
        }
        catch (Exception ex)
        {
            Console.WriteLine($"DeviceAdmin.Start failed to start! ({ex.Message})");
        }
    }
};
// Box thread (replaces the message loop of the original for MLsrv): TMLserverControl drives timers and box.
using var control = new TMLserverControl(admin);
control.ThreadException += ex => Console.WriteLine($"Fehler im Thread der Box: {ex.Message}");
AdminThread.Control = control;

// TMasterLinkForm.FormCreate (0x4214d2e ff.): open database "BeoLinkPC"; on success register the programs of the
// participants "Video" and "SystemConfig" (only if the EXE is next to this program).
using var database = new TBeoIpc();
database.GroupName = "BeoLinkPC";
if (database.Open(false))
{
    database.RegisterApplication("Video", "BeoIpcVideo.exe");
    database.RegisterApplication("SystemConfig", "BeoIpcConfig.exe");
}
var window = database.MessageWindow;

// TSystem (main form +0x41c) is only created after all participants; until then null.
TSystem? mainSystem = null;

// Window messages for MLsrv.dll (original: own windows of TMLserverAdmin, WndProc 0x4210448, and TUSBMLproxy,
// 0x41cd574). Both belong in the box thread; execute synchronously there. In the original each window answers
// separately; Windows treats a refusal (0 or BROADCAST_QUERY_DENY) by one window as a refusal.
window.OnForeignMessage = (message, wParam) =>
{
    if (message is not (0x11 or 0x218))
        return null;
    // WM_POWERBROADCAST of the main form (0x421601c): wParam < 2 (suspend/standby request) → TSystem +0x260
    // "ShutDown" = 1, Application.Terminate. Not rebuilt: form +0x477 (FormDestroy then starts BLPC2det.exe).
    if (message == 0x218 && (ulong)wParam < 2)
    {
        if (mainSystem is not null)
            mainSystem.ShutDown = true;
        window.Stop();
    }
    nint? adminResult = null, postOfficeResult = null;
    using var done = new ManualResetEventSlim();
    control.Post(() =>
    {
        try
        {
            adminResult = admin.WndProc(message, wParam);
            postOfficeResult = admin.PostOffice.USBproxy.WndProc(message, wParam);
        }
        finally
        {
            done.Set();
        }
    });
    done.Wait();
    if (adminResult == 0x424D5144 || postOfficeResult == 0x424D5144)
        return 0x424D5144;
    if (message == 0x11)
        return adminResult == 0 || postOfficeResult == 0 ? 0 : 1;
    return adminResult ?? postOfficeResult;
};

// Participants in the original's order (FormCreate 0x4214f40 ff.), each created and registered (0x41eef18), each in
// try/except – except TPcTv. Video sources without device (SystemConfiguration 2) and the navigator proxy without
// navigator device (DisablePCNavigator) fail in the constructor as in the original.
List<TMlSource> sources = [];
T? Create<T>(Func<T> create) where T : TCustomNode
{
    try
    {
        var node = create();
        node.Attach();
        return node;
    }
    catch (Exception ex)
    {
        Console.WriteLine($"{typeof(T).Name}: {ex.Message}");
        return null;
    }
}
void AddSource(TMlSource? source)
{
    if (source is not null)
        sources.Add(source);
}
AddSource(Create(() => new TPcPc(database, admin, window.Post)));
AddSource(Create(() => new TMlAtape(database, admin, window.Post)));
AddSource(Create(() => new TMlVaux(database, admin, window.Post)));
AddSource(Create(() => new TMlDoorcam(database, admin, window.Post)));
AddSource(Create(() => new TMlAaux(database, admin, window.Post)));
AddSource(Create(() => new TMlRadio(database, admin, window.Post)));
AddSource(Create(() => new TMlCd(database, admin, window.Post)));
var pcCdProxy = Create(() => new TPCCdProxy(database, admin, window.Post));
var nMusicProxy = Create(() => new TPcNetMusicProxy(database, admin, window.Post, () => mainSystem));
var nRadioProxy = Create(() => new TPcNetRadioProxy(database, admin, window.Post, () => mainSystem));
var navigatorProxy = Create(() => new TPcNavigatorProxy(database, admin, window.Post));
Create(() => new TPcPhotoProxy(database, admin, window.Post));
Create(() => new TPcWebProxy(database, admin, window.Post));
Create(() => new TPcVideoProxy(database, admin, window.Post));
Create(() => new TIpcCommandHookProxy(database, admin, window.Post));
if (settings.LocalTVavailable)
{
    var pcTv = new TPcTv(database, admin, window.Post);
    pcTv.Attach();
    sources.Add(pcTv);
}
AddSource(Create(() => new TMlTv(database, admin, window.Post)));
AddSource(Create(() => new TMlDvd(database, admin, window.Post)));
AddSource(Create(() => new TMlSat(database, admin, window.Post)));
AddSource(Create(() => new TMlVtape(database, admin, window.Post)));
AddSource(Create(() => new TMlVtape2(database, admin, window.Post)));
// TIpcSourceControlProxy (main form +0x418): event OnClose (+0x60) → Application.Terminate (0x4215e5c).
var sourceControlProxy = Create(() => new TIpcSourceControlProxy(database) { OnClose = _ => window.Stop() });

// Finally TSystem with debug switches (main form vmt+0xe0/+0xe4) and event OnShutDown (+0x1e8 → 0x4215e5c,
// Application.Terminate).
var system = new TSystem(database, admin, window.Post, window.Stop, pcCdProxy, nMusicProxy, nRadioProxy, navigatorProxy);
mainSystem = system;
system.SetToblerLog(debug);
system.DisplayTobler = debugAll;
system.OnShutDown = _ => window.Stop();
system.Attach();
connected = () => window.Post(system.Connected);

// FormCreate step 8: start the admin only after all participants; if that fails, the program exits.
Console.WriteLine("Now starting DeviceAdmin");
control.Post(() =>
{
    try
    {
        admin.Start();
    }
    catch (Exception ex)
    {
        Console.WriteLine($"Connection to USB device failed ({ex.Message})");
        Console.WriteLine("Calling Application.Terminate");
        window.Stop();
    }
});

Console.WriteLine($"System und {string.Join(", ", sources.Select(s => s.ClientName))} angemeldet, Prozessnummer {database.ProcessNumber}. Ende mit Strg+C.");
Console.CancelKeyPress += (_, e) =>
{
    e.Cancel = true;
    window.Stop();
};
window.Run();

// FormDestroy 0x4215828 → DeviceAdminStop 0x4215ae8: if the admin is running, stop it and wait at most 400 ms for "stopped".
using var stopped = new ManualResetEventSlim();
admin.OnStopped += _ => stopped.Set();
var wasRunning = false;
control.Post(() =>
{
    wasRunning = admin.RunState == TMLserverAdmin.cAdminRunning;
    if (wasRunning)
        admin.Stop();
    else
        stopped.Set();
});
if (stopped.Wait(400) && wasRunning)
    Console.WriteLine("STOPPED BY POSITIVE STATE");
else if (wasRunning)
    Console.WriteLine("STOPPED BY TIMEOUT!!");

static int Value(TMLserverSettings registry, string name) =>
    registry.ValueExists(TMLserverSettings.BeoLinkPC, name) ? registry.ReadInteger(TMLserverSettings.BeoLinkPC, name) : 0;

// 0x420f348 "MLsrvRegistrySettingsRead": create missing values with defaults, read, check SystemConfiguration and
// LastLegalAdr (with configuration 4–7 address 1 instead of 0x29).
static RegistrySettings MLsrvRegistrySettingsRead(TMLserverSettings registry)
{
    int Read(string name, int defaultValue) => registry.RegReadInt(TMLserverSettings.BeoLinkPC, name, defaultValue);

    Read("ShowServerIcon", 0);
    var useUsb = Read("UseUSB", 1) != 0;
    Read("USBcommLogger", 0);
    var useGrayBox = Read("UseGrayBox", 1) != 0;
    var delayInitialise = (ushort)Read("DelayInitialise", 500);
    var lastLegalAdr = Read("LastLegalAdr", 0x29);
    var localTv = Read("LocalTVavailable", 1) != 0;
    var forceType2 = Read("ForceType2connections", 0) != 0;
    var conf = Read("SystemConfiguration", 3);
    var internetSwitch = Read("InternetSwitch", 1);
    var activeSourceDefault = Read("ActiveSourceDefault", (byte)MlSource.NMusic);
    var activeSourceDefaultForce = Read("ActiveSourceDefaultForce", 1) != 0;
    var optionsProgramming = Read("OptionsProgramming", 0);
    var disablePcNavigator = Read("DisablePCNavigator", 0) != 0;
    if (conf is < 1 or > 8)
    {
        conf = 3;
        registry.WriteInteger(TMLserverSettings.BeoLinkPC, "SystemConfiguration", conf);
    }
    if (lastLegalAdr is < 1 or > 0x7F)
    {
        lastLegalAdr = 0x29;
        registry.WriteInteger(TMLserverSettings.BeoLinkPC, "LastLegalAdr", lastLegalAdr);
    }
    if (conf is >= 4 and <= 7 && lastLegalAdr == 0x29)
    {
        lastLegalAdr = 1;
        registry.WriteInteger(TMLserverSettings.BeoLinkPC, "LastLegalAdr", lastLegalAdr);
    }
    return new RegistrySettings(useUsb, useGrayBox, delayInitialise, (byte)lastLegalAdr, localTv, forceType2, (byte)conf,
        (byte)internetSwitch, (byte)optionsProgramming, disablePcNavigator, (byte)activeSourceDefault, activeSourceDefaultForce);
}

// Result of MLsrvRegistrySettingsRead (var parameter in the original).
file sealed record RegistrySettings(bool UseUSB, bool UseGrayBox, ushort DelayInitialise, byte LastLegalAdr,
    bool LocalTVavailable, bool ForceType2connections, byte SystemConfiguration, byte InternetSwitch, byte OptionsProgramming,
    bool DisablePCNavigator, byte ActiveSourceDefault, bool ActiveSourceDefaultForce);

// Writes every output to the console and to the log file.
file sealed class LogWriter(TextWriter console, TextWriter file) : TextWriter
{
    public override System.Text.Encoding Encoding => console.Encoding;

    public override void Write(char value)
    {
        console.Write(value);
        file.Write(value);
    }

    public override void Write(string? value)
    {
        console.Write(value);
        file.Write(value);
    }

    public override void WriteLine(string? value)
    {
        console.WriteLine(value);
        file.WriteLine(value);
    }
}
