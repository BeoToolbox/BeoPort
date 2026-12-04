using Microsoft.Win32;
using MLsrv;

namespace BeoIpcML;

/// <summary>
/// Original: unit MlipcSystem, class TSystem (TIpcSystem, VMT 0x42041d8, size 0x264) – the participant "System":
/// sound, option, distributing/closing the sources (BeforeOpen/BeforeClose), fan, flash commands and the receivers of the
/// MLsrv events. TIpcSystem registers the base commands (Sound, Volume…, Mute…) first; TSystem commands with the same
/// name are therefore dead (0x41ee708: first entry wins).
/// Threads (rebuild): everything here runs in the thread of the message loop; MLsrv events come in via <c>post</c>,
/// calls to MLsrv go through <see cref="AdminThread.Invoke"/>. The timers are MLsrv TTimers whose handlers run via
/// <c>post</c>.
/// </summary>
public sealed class TSystem : TIpcSystem
{
    private const string TempMon = @"Software\Amitech\TempMon"; // HKLM, with leading "\" in the original

    private readonly TMLserverAdmin admin;
    private readonly Action<Action> post;
    private readonly Action applicationTerminate;

    // Proxies of the main form (+0x430 PcCD, +0x434 Nradio, +0x438 Nmusic, +0x43c Navigator).
    private readonly TMlSourceProxy? pcCdProxy;
    private readonly TPcNetRadioProxy? nRadioProxy;
    private readonly TPcNetMusicProxy? nMusicProxy;
    private readonly TMlSourceProxy? navigatorProxy;

    // ---- Fields (from +0x17c) ----
    private readonly int[] temperature = new int[5];  // +0x180 "TemperatureStatus"
    private readonly int mixSound;                    // +0x194
    private bool toblerLog;                           // +0x198
    private int flashRetries { get; set; }            // +0x19c (otherwise only FlashError, see RunFlash)
    private readonly int flashRetryCountMax;          // +0x1a0
    private readonly int flashStartAddress;           // +0x1a4
    private string flashFile = "";                    // +0x1a8
    private int plConnect;                            // +0x1ac "PLConnectVar"
    private readonly int[] soundSent = new int[9];    // +0x1b0
    private int masterExistC1;                        // +0x1dc
    private int masterExistC0;                        // +0x1e0
    private bool created { get; set; }                // +0x1f0 (never read)
    private readonly TTimer pcOffTimer;               // +0x1f4
    private readonly TTimer pcPcStartTimer;           // +0x1f8
    private readonly TTimer fakeNMusicTimer;          // +0x1fc
    private readonly TTimer fakeNRadioTimer;          // +0x200
    private readonly TTimer fanTimer;                 // +0x204
    private readonly TTimer drPanicTimer;             // +0x208
    private bool openBlockedFromConfig;               // +0x20c
    private readonly int usaMode;                     // +0x210 (only read in the ctor)
    private int activator;                            // +0x214 property "Activator"
    private int listenIn;                             // +0x218 property "ListenIn" (start value)
    private int onGuiDone;                            // +0x21c
    private bool pcTvDistributing;                    // +0x221
    private int postOfficeTimeout { get; set; }       // +0x224 (never read)
    private int localVolumeKey { get; set; }          // +0x234 (never read)
    private int lastVolume;                           // +0x238
    private int defaultVolume;                        // +0x23c
    private int fDistributing;                        // +0x248 "FDistributing", property "Distributing"
    private int specificDistrib;                      // +0x250 "SpecificDistrib"
    private int videoSource;                          // +0x254 property "VideoSource"
    private int fan;                                  // +0x258
    private int drPanicCount;                         // +0x25c
    // +0x22c (WideString) and +0x230 are only set to empty/0 in the ctor by the original; not rebuilt.

    /// <summary>
    /// Ctor 0x420437c. <paramref name="applicationTerminate"/> is Application.Terminate of the original; the proxies are
    /// the fields of the main form (+0x430 … +0x43c; null if their constructor failed).
    /// </summary>
    public TSystem(TBeoIpc ipc, TMLserverAdmin admin, Action<Action> post, Action applicationTerminate,
        TMlSourceProxy? pcCdProxy, TPcNetMusicProxy? nMusicProxy, TPcNetRadioProxy? nRadioProxy, TMlSourceProxy? navigatorProxy)
        : base(ipc)
    {
        this.admin = admin;
        this.post = post;
        this.applicationTerminate = applicationTerminate;
        this.pcCdProxy = pcCdProxy;
        this.nMusicProxy = nMusicProxy;
        this.nRadioProxy = nRadioProxy;
        this.navigatorProxy = navigatorProxy;

        Array.Clear(soundSent);
        Option[0] = -1;
        flashRetryCountMax = 2;
        flashStartAddress = 0x8000;
        flashStartAddress = Beoutils.RegReadInteger(Registry.CurrentUser, Beoutils.BeolinkPC, "FlashStartAddress", 0x8000);
        flashRetryCountMax = Beoutils.RegReadInteger(Registry.CurrentUser, Beoutils.BeolinkPC, "FlashRetryCountMax", 2);
        SetVersion(0, 4, 1);
        AddCommand("OnGUI", OnGUI);
        AddCommand("LastVolume", LastVolume);
        AddCommand("VolumeDn", VolumeDn);
        AddCommand("VolumeUp", VolumeUp); // dead: TIpcSystem registers "VolumeUp" before
        AddCommand("VolumeChange", VolumeChange);
        AddCommand("TrebleChange", TrebleChange);
        AddCommand("BassChange", BassChange);
        AddCommand("BalanceChange", BalanceChange);
        AddCommand("LoudnessChange", LoudnessChange);
        AddCommand("PcTvDistributing", PcTvDistributing);
        AddCommand("PrepareForFlash", PrepareForFlash);
        AddCommand("RunFlash", RunFlash);
        AddCommand("ActivateNewFlash", ActivateNewFlash);
        AddCommand("AMExist", AMExist);
        AddCommand("ShutDown", IpcShutDown);
        AddCommand("IpcOpenBlockedFromConfig", IpcOpenBlockedFromConfig);
        AddCommand("AudioVideoSourceSystemStatus", AudioVideoSourceSystemStatus);
        AddCommand("OnScreenTerminate", OnScreenTerminate);
        AddCommand("RequestOnScreenCapabilities", RequestOnScreenCapabilities);
        AddCommand("OnScreenConfigUpdated", OnScreenConfigUpdated);
        AddCommand("OnSpeakerMode", OnSpeakerMode);
        AddCommand("SystemAudioSettingsChanged", SystemAudioSettingsChanged);
        AddCommand("DeBlank", DeBlank);
        AddCommand("DrPanic", DrPanic);
        Beoutils.DWriteLn("Create");
        created = true;
        openBlockedFromConfig = false;
        mixSound = Beoutils.RegReadInteger(Registry.CurrentUser, Beoutils.BeolinkPC, "MixSound", 0);
        if (admin.MLsystem.IsConf1or6WithoutOptionsProgramming() && mixSound == 1)
            Beoutils.RegWriteInteger(Registry.CurrentUser, Beoutils.BeolinkPC, "MixSound", 0); // field stays 1 (original)

        // Wire up events (original: method pointers with Data = Self).
        admin.OnSubStateChange += _ => post(DeviceAdminStatusChange);                          // Admin +0xd0
        admin.OnStandby += _ => post(DeviceAdminRealStandbyDone);                              // Admin +0xd8
        admin.PostOffice.OnWarning += (_, code, text) => post(() => PostOfficeStatusWarning(code, text)); // +0x98
        var central = admin.CentralSources;
        central.OnActiveSourceChange += (_, _) => post(DeviceSourcesStatusChange);             // +0x58
        central.OnReselected += device => post(() => DeviceReactivation((TMLgenericDevice)device)); // +0x80
        central.OnNetSourceReplaced += (_, source) => post(() => NMusicFollow(source));         // +0xa0
        admin.PCsources.OnReselect += device => post(() => PCDeviceReactivation(device, 1));   // +0x68 → 0x4209b50
        admin.PCsources.OnReactivateFromML += device => post(() => PCDeviceReactivation(device, 0)); // +0x70 → 0x4209b48
        admin.BOaudio.OnSpeakerMute += (_, mute) => post(() => DeviceAudioMuteChange(mute));   // +0x40
        admin.BOaudio.OnVolume += _ => post(DeviceAudioVolumeChange);                          // +0x50
        admin.BOaudio.OnSound += () => post(DeviceAudioStatusChange);                          // +0x38
        Beoutils.DWriteLn("System Create 7");
        var masterExist = admin.MLsystem.MasterExist;
        masterExist.UserMasterExistQuery.OnResult += (_, address, exists, _) => post(() => MasterExistResponse(address, exists));
        masterExist.OnPCscreenExist += (_, value) => post(() => OnScreenCapabilitiesResult(value));
        admin.Invoke(() => admin.PostOffice.SendDebugOnConnect = true);
        // Flash events (FL +0x200/+0x210/+0x208, F +0xc8): TBLactiveFlash is not rebuilt in MLsrv (HWpstOfc).
        admin.PostOffice.OnFanStatus += (_, bytes) => post(() => FanStatus(bytes));             // +0x90
        admin.PostOffice.OnIRoptionsProgramming += _ => post(MLSystemRestart);                   // +0x40
        Beoutils.DWriteLn("System Create 8");
        admin.PostOffice.OnPowerLink += (_, value) => post(() => PLConnectChange(value));       // +0x78
        localVolumeKey = 0;
        postOfficeTimeout = 0;
        pcTvDistributing = false;
        pcOffTimer = CreateTimer(1000, PcOffTimer, false);
        pcPcStartTimer = CreateTimer(24000, PcPcStartTimer, false);
        fakeNMusicTimer = CreateTimer(10000, FakeNMusicTimer, false);
        fakeNRadioTimer = CreateTimer(10000, FakeNRadioTimer, false);
        fanTimer = CreateTimer(30000, FanTimer, true);
        drPanicTimer = CreateTimer(2000, DrPanicTimer, false);
        ShutDown = false;
        usaMode = Beoutils.RegReadInteger(Registry.CurrentUser, Beoutils.BeolinkPC, "USAmode", 0);
        videoSource = 0;
        onGuiDone = 0;
        activator = 0;
        listenIn = 0;
        plConnect = 0;
        Beoutils.DWriteLn("System Create 9");
    }

    // Timer (owner Self). Name not confirmed in the original.
    private TTimer CreateTimer(int interval, Action handler, bool enabled)
    {
        var timer = new TTimer { Enabled = false };
        timer.Interval = interval;
        timer.OnTimer = () => post(handler);
        timer.Enabled = enabled;
        return timer;
    }

    /// <summary>Event OnShutDown (+0x1e8): command "ShutDown" (main form: Application.Terminate).</summary>
    public Action<TSystem>? OnShutDown { get; set; }

    /// <summary>Field +0x260 "ShutDown": IpcClose is ignored (main form sets it on WM_POWERBROADCAST).</summary>
    public bool ShutDown { get; set; }

    /// <summary>Field +0x199 "DisplayTobler" (main form with DebugAll).</summary>
    public bool DisplayTobler { get; set; }

    /// <summary>Field +0x19a: tick time before Tobler lines (setter outside the unit).</summary>
    public bool ToblerTicks { get; set; }

    // ---- Helpers ----

    private TBOaudio A => admin.BOaudio;

    private int SysConf => admin.MLsystem.SystemConfiguration;

    private TPCnavigatorDevice? Nav => admin.PCsources.Navigator;

    private void SendTo(string clientName, string messageName, byte[] data) =>
        Client.Send(Ipc.NameId(clientName), Ipc.NameId(messageName), data);

    private bool ClientExists(string clientName) => Ipc.ClientExists(Ipc.NameId(clientName));

    private int GetPropInt(string clientName, string propertyName) =>
        BitConverter.ToInt32(GetProperty(clientName, propertyName, 4));

    private bool IsName(int id, string name) => id == Ipc.NameId(name);

    private static int RegCU(string key, string name, int defaultValue) =>
        Beoutils.RegReadInteger(Registry.CurrentUser, key, name, defaultValue);

    private static int RegLM(string name, int defaultValue) =>
        Beoutils.RegReadInteger(Registry.LocalMachine, TempMon, name, defaultValue);

    // IR-SimulLow to the video master (TMLsystem +0x40, dl 0xC0, cl 0xC1, stack code, 1, 0).
    private void SimulLow(byte code) => admin.Invoke(() => admin.MLsystem.SendIRsimul((byte)MlNode.Vm, (byte)MlNode.Am, code, 1, false));

    /// <summary>0x4204340 (name not confirmed in the original): value to 0 … 255; check against max (not max − min); rounded up.</summary>
    public static int To255(int value, int min, int max) =>
        max == 0 ? 0 : (int)Math.Ceiling((value - min) * 255.0 / (max - min));

    /// <summary>0x42042f8 (name not confirmed in the original): 0 … 255 back into the range; Floor(x + 0.5).</summary>
    public static int From255(int value, int min, int max) =>
        max == 0 ? 0 : (int)Math.Floor((max - min) * value / 255.0 + 0.5 + min);

    /// <summary>0x420af80 (name not confirmed in the original): mapping for AudioVideoSourceSystemStatus.</summary>
    public static int AudioVideoMap(int value) => value switch
    {
        4 => 2,
        5 => 4,
        6 => 5,
        7 => 6,
        8 => 3,
        _ => 0,
    };

    // ---- Tobler log ----

    /// <summary>VMT +0xcc, 0x4204d7c SetToblerLog.</summary>
    public void SetToblerLog(bool value)
    {
        toblerLog = value;
        if (!value)
            DisplayTobler = false;
    }

    /// <summary>VMT +0xd0, 0x4204d90 ToblerLog. Rebuild: line to the console instead of the form's log object.</summary>
    public void ToblerLog(string text)
    {
        if (!toblerLog)
            return;
        var prefix = ToblerTicks ? $"{(uint)Environment.TickCount}: " : "";
        Console.WriteLine($"{prefix}{ClientName}: {text}");
    }

    // ---- Life cycle ----

    /// <summary>
    /// VMT +0x3c, 0x420552c "DoCreate": report properties Distributing, VideoSource, Activator, ListenIn (OnDummy), then
    /// TIpcSystem.DoCreate (opens).
    /// </summary>
    protected override void ClientOpened()
    {
        Beoutils.DWriteLn("DoCreate");
        SetPropNotify("Distributing", Ints(fDistributing), "OnDistributing");
        SetPropNotify("VideoSource", Ints(videoSource), "OnVideoSource");
        SetPropNotify("Activator", Ints(activator), "OnActivator");
        SetPropNotify("ListenIn", Ints(listenIn), "OnDummy");
        base.ClientOpened();
    }

    /// <summary>
    /// 0x4204e50 (name not confirmed in the original; debug "DisplayTobler"; main form prAdminStarted 0x42160f0): master query,
    /// DefaultVolume, option from SystemConfiguration and OptionsProgramming, PlayTimer, PRODUCT_INFO, MLServerIsRunning.
    /// </summary>
    public void Connected()
    {
        if (DisplayTobler)
            ToblerLog("DisplayTobler: BEGIN");
        var query = admin.MLsystem.MasterExist.UserMasterExistQuery;
        admin.Invoke(() =>
        {
            if (SysConf is 4 or 5 or 6)
                query.Query((byte)MlNode.Vm, null);
            else
            {
                query.Query((byte)MlNode.Vm, null);
                query.Query((byte)MlNode.Am, null);
            }
        });
        lastVolume = RegCU(Beoutils.BeolinkPC, "DefaultVolume", 0);
        defaultVolume = lastVolume;
        Option[1] = 0;
        Option[5] = 1;
        Option[4] = 0;
        Option[2] = admin.PCsources.WithSl ? 1 : 0;
        Option[3] = admin.MLsystem.LocalTVavailable ? 1 : 0;
        Beoutils.DWriteLn("UpdateOption Connected 1");
        void Set(int option, int linkAudio, int linkVideo)
        {
            Option[0] = option;
            Option[6] = linkAudio;
            Option[7] = linkVideo;
        }
        switch (admin.PostOffice.OptionsProgramming)
        {
            case 1:
                Beoutils.DWriteLn("UpdateOption Connected 2");
                if (SysConf == 2)
                {
                    Beoutils.DWriteLn("UpdateOption Connected 4");
                    Set(0, 1, 0);
                }
                else if (SysConf == 3)
                {
                    Beoutils.DWriteLn("UpdateOption Connected 3");
                    Set(0, 1, admin.MLsystem.LocalTVavailable ? 1 : 0);
                }
                break;
            case 2:
                Beoutils.DWriteLn("UpdateOption Connected 5");
                Set(4, 1, 1);
                break;
            default:
                switch (SysConf)
                {
                    case 1:
                        Beoutils.DWriteLn("UpdateOption Connected 6");
                        Set(2, 0, 0);
                        break;
                    case 2:
                        Beoutils.DWriteLn("UpdateOption Connected 7");
                        Set(2, 1, 0);
                        break;
                    case 3:
                        Beoutils.DWriteLn("UpdateOption Connected 8");
                        Set(6, 1, 1);
                        break;
                    case 4:
                        Set(1, 1, 1);
                        break;
                    case 5:
                        Set(0, 1, 1);
                        break;
                    case 6:
                        Set(2, 1, 1);
                        break;
                    case 7:
                        Set(6, 1, 1);
                        break;
                }
                if (SysConf is 3 or 4 or 6 && RegCU(Beoutils.BeolinkPC, "PlayTimer", 0) == 1)
                    admin.Invoke(() => admin.PlayTimer = true);
                break;
        }
        ToblerLog("DisplayTobler: Calling UpdateOption() BEGIN");
        UpdateOption();
        ToblerLog("DisplayTobler: Calling UpdateOption() END");
        if (RegCU(Beoutils.BeoLinkMedia, "BeoLinkMediaEnabled", 0) != 0 || SysConf is 4 or 5 or 6 or 8)
            admin.Invoke(admin.MLsystem.MasterExist.SendProductInfo);
        ToblerLog("DisplayTobler: END");
        SetPropNotify("MLServerIsRunning", [1], "OnMLServerIsRunning");
        Beoutils.OutputDebugString("*** Tell ipcSourceControl that MLServer is running");
    }

    /// <summary>VMT +0x54, 0x420699c "IpcOpen": open → result or OnOpen to the sender; otherwise open.</summary>
    protected override void IpcOpen(TBeoIpcMessage message)
    {
        Log(message);
        Beoutils.DWriteLn("IpcOpen");
        if (IsOpen)
        {
            if (TBeoIpcClient.IsNotCall(message))
                Reply(message, "OnOpen", []);
            else
                Result(message, []);
        }
        else
        {
            DoOpen();
        }
    }

    /// <summary>VMT +0x58, 0x4206a28 "System IpcClose": ignored after ShutDown; otherwise close.</summary>
    protected override void IpcClose(TBeoIpcMessage message)
    {
        Log(message);
        Beoutils.DWriteLn("System IpcClose");
        if (ShutDown)
        {
            Beoutils.DWriteLn("System IpcClose ShutDown");
            return;
        }
        if (IsOpen)
            DoClose();
    }

    // ---- BeforeOpen / BeforeClose ----

    /// <summary>VMT +0x90, 0x4205aa4 "IpcBeforeOpen".</summary>
    protected override void IpcBeforeOpen(TBeoIpcMessage message)
    {
        Log(message);
        UpdateMLDistributing();
        Beoutils.DWriteLn("IpcBeforeOpen");
        var d = message.Data;
        if (d.Length < 0x1D)
            return;
        var source = BitConverter.ToInt32(d, 0);
        var reply = new byte[0x21];
        d.AsSpan(0, 0x1D).CopyTo(reply);
        if (ClientExists("SystemConfig"))
        {
            Beoutils.DWriteLn("IpcBeforeOpen - but freezed due to active CONFIG");
            BitConverter.TryWriteBytes(reply.AsSpan(0x1D), 0);
            Notify("OnBeforeOpen", reply);
            Result(message, reply);
            return;
        }
        BitConverter.TryWriteBytes(reply.AsSpan(0x1D), openBlockedFromConfig ? 0 : 1);
        if (!pcTvDistributing)
        {
            Beoutils.DWriteLn("IpcBeforeOpen");
            if (IsName(source, "PcTV") || IsName(source, "MlTV") || IsName(source, "MlSat") || IsName(source, "MlVTape")
                || IsName(source, "MlVTape2") || IsName(source, "MlDvd") || IsName(source, "MlVAux"))
            {
                A.VideoSourceSelected();
            }
            else if (admin.PCsources.Tv is { IsActive: true } && admin.CentralSources is { } central
                     && ((TMLgenericDevice?[])[central.Tv, central.Vtape, central.Vtape2, central.Vaux, central.Sat, central.Dvd])
                        .Any(g => g is { Active: true }))
            {
                A.VideoSourceSelected();
            }
            SendTo("Video", "PictureBlank", Ints(1));
        }
        if (ClientExists("SystemConfig"))
            SendTo("SystemConfig", "ShutDown", []);
        if (IsName(source, "PcCd") || IsName(source, "PcNetMusic") || IsName(source, "MlRadio") || IsName(source, "MlCd"))
            SendTo("Video", "Close", []);
        if (IsName(source, "PcPc"))
        {
            SendTo("PcPc", "Open", []);
            foreach (var ml in (string[])["MlCd", "MlRadio", "MlVtape", "MlVtape2", "MlAtape", "MlTv", "MlSat", "MlVaux", "MlDvd", "MlDoorcam"])
                SendTo(ml, "Close", []);
        }
        OnBeforeOpen?.Invoke(this, d, reply);
        Notify("OnBeforeOpen", reply);
        Result(message, reply);
    }

    /// <summary>VMT +0x94, 0x42063b0 "IpcBeforeClose": may the source close (with/without successor)?</summary>
    protected override void IpcBeforeClose(TBeoIpcMessage message)
    {
        Log(message);
        UpdateMLDistributing();
        Beoutils.DWriteLn("IpcBeforeClose");
        var d = message.Data;
        if (d.Length < 0xC)
        {
            Beoutils.DWriteLn("Der er en eller anden der skal gi kage!!!!!!!!!!!!");
            return;
        }
        var source = BitConverter.ToInt32(d, 0);
        var x = BitConverter.ToInt32(d, 4);
        var successor = BitConverter.ToInt32(d, 8);
        created = false;
        Beoutils.DWriteLn($"{nameof(TSystem)}.IpcBeforeClose: Source: {Ipc.IdToName(source)} Successor: {Ipc.IdToName(successor)}");
        A.VideoSourceSelected();
        var reply = new byte[0x10];
        bool ok;
        if (successor == 0)
        {
            fDistributing = IsDeviceDistributing(source);
            ok = CloseNoSuccessor(source);
            Beoutils.DWriteLn(ok
                ? "IpcBeforeClose Reply.Success := ipcTrue CLOSE Source at no sucessor"
                : "IpcBeforeClose Reply.Success := ipcFalse do NOT CLOSE Source at no sucessor");
            BitConverter.TryWriteBytes(reply.AsSpan(0), source);
            BitConverter.TryWriteBytes(reply.AsSpan(4), x);
            BitConverter.TryWriteBytes(reply.AsSpan(8), successor);
        }
        else
        {
            fDistributing = GetPropInt(Client.ClientName, "Distributing");
            Beoutils.DWriteLn($"{nameof(TSystem)}.IpcBeforeClose: {Ipc.IdToName(Client.Id)} distribution: {fDistributing}");
            specificDistrib = IsDeviceDistributing(source);
            fDistributing = IsDeviceDistributing(source);
            ok = CloseWithSuccessor(Ipc.IdToName(source), Ipc.IdToName(successor));
            Beoutils.DWriteLn(ok
                ? "IpcBeforeClose Reply.Success := ipcTrue CLOSE Source"
                : "IpcBeforeClose Reply.Success := ipcFalse Do not CLOSE Source");
            // Original: bytes 0 … 0xB not written in this branch (stack content); Assumption 0.
        }
        BitConverter.TryWriteBytes(reply.AsSpan(0xC), ok ? 1 : 0);
        Notify("OnBeforeClose", reply);
        Result(message, reply);
    }

    /// <summary>0x420ac24 "IsDeviceDistributing": is the PC device behind the proxy with this target name distributing?</summary>
    private int IsDeviceDistributing(int id)
    {
        var name = Ipc.IdToName(id);
        foreach (var (proxy, text) in (ReadOnlySpan<(TMlSourceProxy?, string)>)[(nMusicProxy, "Nmusic"),
                     (nRadioProxy, "Nradio"), (pcCdProxy, "PcCD"), (navigatorProxy, "Navigator")])
        {
            if (proxy is not null && string.Equals(name, proxy.Target, StringComparison.OrdinalIgnoreCase))
            {
                Beoutils.OutputDebugString("IsDeviceDistributing - " + text);
                return proxy.DeviceDistributing();
            }
        }
        Beoutils.OutputDebugString("IsDeviceDistributing - No match");
        return 0;
    }

    /// <summary>0x420c750 (name not confirmed in the original): close source without successor?</summary>
    private bool CloseNoSuccessor(int source)
    {
        if (IsName(source, "PcNavigator") || IsName(source, "PcWeb") || IsName(source, "PcPhoto"))
        {
            Beoutils.DWriteLn("Nav,web,photo - allways respond true on IPCbeforeClose!");
            return true;
        }
        var net = IsName(source, "PcNetMusic") || IsName(source, "PcNetRadio");
        switch (SysConf)
        {
            case 5:
                if (net)
                {
                    SimulLow((byte)Beo4Key.Standby);
                    Beoutils.DWriteLn("We now transmit SIMUL-LOW(standby 5)");
                    return false;
                }
                // Original: return from unset bl (low byte of the Self pointer); Assumption: ≠ 0, so close.
                return true;
            case 7:
                if (net)
                {
                    if (GetPropInt("PcNavigator", "Active") != 0)
                        return true; // original: undefined bl, Assumption as above
                    SimulLow((byte)Beo4Key.Standby);
                    Beoutils.DWriteLn("We now transmit SIMUL-LOW(standby 7)");
                    return false;
                }
                return true; // original: undefined bl, Assumption as above
        }
        if (IsName(source, "PcNetMusic"))
        {
            if (nMusicProxy is not null && nMusicProxy.DeviceDistributing() == 1)
            {
                Beoutils.DWriteLn("NetMusic is active distributing - send false on IPCbeforeClose");
                return false;
            }
            if (GetPropInt("PcNavigator", "Active") == 1)
            {
                Beoutils.DWriteLn("Navigator is active - do not send false on IPCbeforeClose to N-music");
                return false;
            }
            Beoutils.DWriteLn("Only Nmusic is locally selected - send true on IPCbeforeClose to N-music");
            return true;
        }
        if (IsName(source, "PcNetRadio"))
        {
            if (nRadioProxy is not null && nRadioProxy.DeviceDistributing() == 1)
            {
                Beoutils.DWriteLn("NetRadio is active distributing - send false on IPCbeforeClose");
                return false;
            }
            if (GetPropInt("PcNavigator", "Active") == 1)
            {
                Beoutils.DWriteLn("Navigator is active - do not send false on IPCbeforeClose to N-radio");
                return false;
            }
            Beoutils.DWriteLn("Only Nradio is locally selected - send true on IPCbeforeClose to N-radio");
            return true;
        }
        Beoutils.DWriteLn("ERROR - unknown target-ID!!!!");
        return true;
    }

    /// <summary>0x420b134 (name not confirmed in the original): close source if <paramref name="successor"/> follows?</summary>
    private bool CloseWithSuccessor(string source, string successor)
    {
        bool Eq(string a, string b) => string.Equals(a, b, StringComparison.OrdinalIgnoreCase);
        var pcs = admin.PCsources;
        var nm = pcs.Music;
        var nr = pcs.Radio;
        var s1 = SysConf is 4 or 5 or 6 or 8;
        void FakeConnect(byte src) => admin.Invoke(() => pcs.AudioMaster!.Fake_Link_Connect_Command(src));

        if (admin.BeoLinkMediaEnabled == 0 && SysConf is not (>= 4 and <= 8))
        {
            Beoutils.DWriteLn("BeoLink-media Client mode");
            Beoutils.DWriteLn("FDistributing-var: " + fDistributing);
            if (fDistributing > 0)
            {
                if (Eq(source, "PcNetMusic") && Eq(successor, "PcNetRadio"))
                {
                    if (s1)
                        FakeConnect(nr.Source);
                    else
                    {
                        Beoutils.DWriteLn("CheckCloseTarget - N-music is dist. and N-radio is selected on tobler");
                        Beoutils.DWriteLn("Close N-music and open N-radio and make FakeNRadio");
                        VirtualNRadio();
                    }
                    return true;
                }
                if (Eq(source, "PcNetRadio") && Eq(successor, "PcNetMusic"))
                {
                    if (s1)
                        FakeConnect(nm.Source);
                    else
                    {
                        Beoutils.DWriteLn("CheckCloseTarget - N-radio is dist. and N-music is selected on tobler");
                        Beoutils.DWriteLn("Close N-radio and open N-music and make FakeNmusic");
                        VirtualNMusic();
                    }
                    return true;
                }
                if (Eq(successor, "PcPhoto") || Eq(successor, "PcCd"))
                {
                    Beoutils.DWriteLn("BeoClient - we are dist. N-ra/n-mu and Photo is selected - permit to close N-ra/N-mu!");
                    return true;
                }
                if (Eq(source, "PcCd") && (Eq(successor, "PcNetMusic") || Eq(successor, "PcNetRadio")))
                    return true;
                Beoutils.DWriteLn("BeoClient - LUK IKKE KILDEN - vi distribuerer!!");
                return false;
            }
            if (Eq(source, successor) && navigatorProxy is not null && navigatorProxy.DeviceDistributing() == 1)
            {
                Beoutils.DWriteLn("N-ra/N-mus is closing and Nav is acive - do not close");
                return false;
            }
            Beoutils.DWriteLn("BeoClient - LUK KILDEN I TOBLER!");
            return true;
        }

        Beoutils.DWriteLn("BeoLink-media mode");
        Beoutils.DWriteLn("FDistributing-var: " + fDistributing);
        Beoutils.DWriteLn("SpecificDistrib-var: " + specificDistrib);
        var row = Eq(source, "PcWeb") ? 1 : Eq(source, "PcPhoto") ? 2 : Eq(source, "PcNetMusic") ? 3
            : Eq(source, "PcNetRadio") ? 4 : Eq(source, "PcDesktop") ? 5 : Eq(source, "PcNavigator") ? 6 : 0;
        var navA = 0;
        if (row == 4)
            navA = GetPropInt("PcNavigator", "Active"); // row 4 reads NavA before all column comparisons
        var column = Eq(successor, "PcWeb") ? 1 : Eq(successor, "PcPhoto") ? 2 : Eq(successor, "PcNetMusic") ? 3
            : Eq(successor, "PcNetRadio") ? 4 : Eq(successor, "PcDesktop") ? 5 : Eq(successor, "PcNavigator") ? 6 : 0;
        if (row == 0)
        {
            Beoutils.DWriteLn("Action x.x ERROR!!");
            return false;
        }
        if (column == 0)
        {
            Beoutils.DWriteLn(row == 6 ? "Action 5.x ERROR!!" : $"Action {row}.x ERROR!!");
            return false;
        }
        var text = $"Action {row}.{column}" + (row == 5 && column != 5 ? " - NOT POSSIBLE" : "");
        Beoutils.DWriteLn(text);
        bool Busy() => specificDistrib > 0 || GetPropInt("PcNavigator", "Active") == 1;
        switch (row, column)
        {
            case (1, 1):
            case (2, 2):
            case (5, 5):
            case (6, 6):
                return !Busy();
            case (1, 2):
            case (1, 5):
            case (2, 1):
            case (2, 5):
                return true;
            case (3, 3):
                return !Busy() && !nm.LocallySelected;
            case (4, 4):
                return !Busy() && !nr.LocallySelected;
            case (3, 4):
                navA = GetPropInt("PcNavigator", "Active");
                if (fDistributing > 0 && specificDistrib > 0)
                {
                    if (s1)
                        FakeConnect(nr.Source);
                    else if (navA == 1)
                    {
                        Beoutils.DWriteLn("We fake N.ra because Nav is active and we change source on Nav.");
                        VirtualNRadio();
                    }
                }
                else if (navA == 1 && SysConf == 4 && nm.LocallySelected)
                {
                    admin.Invoke(() => nr.ActivateLocallySelected(0));
                    Beoutils.DWriteLn("The BS5 has N-mu active and we change to N-ra on Nav. BS5 must follow but only in SysConf=4!");
                }
                return true;
            case (4, 3):
                if (fDistributing > 0 && specificDistrib > 0)
                {
                    if (s1)
                        FakeConnect(nm.Source);
                    else if (navA == 1)
                    {
                        Beoutils.DWriteLn("We fake N.mu because Nav is active and we change source on Nav.");
                        VirtualNMusic();
                    }
                }
                else if (navA == 1 && SysConf == 4 && nr.LocallySelected)
                {
                    admin.Invoke(() => nm.ActivateLocallySelected(0));
                    Beoutils.DWriteLn("The BS5 has N-ra active and we change to N-mu on Nav. BS5 must follow but only if SysConf=4!");
                }
                return true;
            case (3, 5):
                ShutdownIfDistributing(nm);
                return true;
            case (4, 5):
                ShutdownIfDistributing(nr);
                return true;
            default:
                return false;
        }
    }

    // B(dev) in 0x420b134: device distributing, PCsources.ShutdownDistributingDevice (+0x78).
    private void ShutdownIfDistributing(TPCgenericDevice device)
    {
        if (device.Distributing)
            admin.Invoke(() => admin.PCsources.ShutdownDistributingDevice(device.Source));
    }

    /// <summary>0x420cd80 "Make virtual NetMusic selection".</summary>
    private void VirtualNMusic()
    {
        if (admin.CentralSources is null || fDistributing <= 0)
            return;
        Beoutils.DWriteLn("Make virtual NetMusic selection");
        fakeNMusicTimer.Interval = 5000;
        fakeNMusicTimer.Enabled = true;
        fakeNMusicTimer.Tag = 0;
    }

    /// <summary>0x420ce00 "Make virtual NetRadio selection".</summary>
    private void VirtualNRadio()
    {
        if (admin.CentralSources is null || fDistributing <= 0)
            return;
        Beoutils.DWriteLn("Make virtual NetRadio selection");
        fakeNRadioTimer.Interval = 5000;
        fakeNRadioTimer.Enabled = true;
        fakeNRadioTimer.Tag = 0;
    }

    /// <summary>+0x1fc OnTimer, 0x420a7a0. Assumption: device TMLcentralSources +0xd8 (NMusic).</summary>
    private void FakeNMusicTimer() => FakeTimer(fakeNMusicTimer, admin.CentralSources.Nmusic, "NMUSIC");

    /// <summary>+0x200 OnTimer, 0x420a9f4. Assumption: device TMLcentralSources +0xd4 (NRadio).</summary>
    private void FakeNRadioTimer() => FakeTimer(fakeNRadioTimer, admin.CentralSources.Nradio, "NRADIO");

    // Common sequence of both timers. Name not confirmed in the original. Assumption: exact text "…FAKE-NMUSIC/NRADIO" not read.
    private void FakeTimer(TTimer timer, TMLgenericDevice device, string name)
    {
        timer.Enabled = false;
        string text;
        if (timer.Tag == 0)
        {
            timer.Tag = 1;
            admin.Invoke(() => device.Activate(0));
            timer.Interval = 5000;
            timer.Enabled = true;
            text = "START-FAKETIMER AND FAKE-" + name;
        }
        else if (!device.Active && timer.Tag < 2)
        {
            timer.Tag = 2;
            admin.Invoke(() => device.Activate(0));
            timer.Interval = 2500;
            timer.Enabled = true;
            text = "RE-START-FAKETIMER AND FAKE-" + name;
        }
        else
        {
            timer.Tag = 0;
            admin.Invoke(() => device.HardStandby(1, 1, 0));
            timer.Interval = 5000;
            timer.Enabled = false;
            text = "STOP-FAKETIMER AND FAKE-" + name;
        }
        Beoutils.DWriteLn(text);
        Beoutils.OutputDebugString(text);
        UpdateMLDistributing();
    }

    /// <summary>0x420af00 / 0x420aecc (names not confirmed in the original): "MLDistributing" = N.MUSIC or N.RADIO distributing.</summary>
    public void UpdateMLDistributing()
    {
        // Original without nil check of the proxies (always created in the rebuild).
        var value = (nMusicProxy?.DeviceDistributing() ?? 0) | (nRadioProxy?.DeviceDistributing() ?? 0);
        SetPropNotify("MLDistributing", Ints(value), "OnMLDistributing");
    }

    // ---- Sound ----

    /// <summary>
    /// VMT +0xb8, 0x4206aa0 "UpdateSound": sound from TBOaudio (0 … 255, rounded up), Sound[7] = 0 once after
    /// UserSound, otherwise −1; Sound[8] = PLConnectVar; report only on change. Exceptions swallowed.
    /// </summary>
    protected override void UpdateSound()
    {
        Beoutils.DWriteLn("UpdateSound");
        try
        {
            var a = A;
            var oldVolume = Sound[0];
            var (values, raw, userSound) = admin.Invoke(() =>
            {
                var v = new int[9];
                v[0] = To255(a.Volume, a.VolumeMin, a.VolumeMax);
                if (a.Volume == 1 && v[0] == 0)
                    v[0] = 1;
                v[1] = To255(a.Bass, a.BassMin, a.BassMax);
                v[2] = To255(a.Treble, a.TrebleMin, a.TrebleMax);
                v[3] = To255(a.Balance, a.BalanceMin, a.BalanceMax);
                v[4] = a.Loudness ? 1 : 0;
                v[5] = a.SpeakerMute ? 1 : 0;
                v[6] = a.HeadphoneMute ? 1 : 0;
                var user = a.UserSound;
                v[7] = user ? 0 : -1;
                if (user)
                    a.UserSound = false;
                return (v, a.Volume, user);
            });
            Beoutils.DWriteLn($"UpdateSound Volume-raw {raw}");
            Beoutils.DWriteLn($"UpdateSound Volune-scale {oldVolume}");
            values[8] = plConnect;
            values.CopyTo(Sound, 0);
            if (DisplayTobler)
            {
                ToblerLog("Activator-sound-objecct: " + (userSound ? 1 : 0));
                ToblerLog("PLConnectVar = " + plConnect);
            }
            NotifySoundIfChanged();
            lastVolume = raw;
        }
        catch (Exception)
        {
            // swallowed as in the original
        }
    }

    // Report "Sound" only on change compared to +0x1b0 (0x24 bytes), then remember. Name not confirmed in the original.
    private void NotifySoundIfChanged()
    {
        if (Sound.AsSpan().SequenceEqual(soundSent))
            return;
        base.UpdateSound();
        Sound.CopyTo(soundSent, 0);
    }

    /// <summary>
    /// 0x42056ec "MuteListenIn" (dispatcher for "MuteSpeaker"): in SystemConfiguration 3 without running source start
    /// ListenIn; with headphones switch the speaker supply; otherwise speakers muted/unmuted.
    /// </summary>
    private void MuteListenIn()
    {
        Beoutils.DWriteLn("MuteListenIn");
        var pc = false;
        foreach (var source in (string[])["PcTv", "PcPc", "PcNetMusic", "PcNetRadio", "PcCd"])
        {
            if (GetPropInt(source, "Active") == 1)
                pc = true;
        }
        if (SysConf == 3 && admin.CentralSources.GetActiveSource() == 0 && !pc)
        {
            SetPropNotify("ListenIn", Ints(1), "OnDummy"); // field +0x218 stays unchanged
            admin.Invoke(() => admin.CentralSources.ListenIn.ListenIn(3));
            return;
        }
        var a = A;
        var changed = admin.Invoke(() =>
        {
            if (a.HeadphonePlugged)
            {
                a.SetPowerLinkPower(!a.PowerLinkPower);
                if (a.PowerLinkPower && a.SpeakerMute)
                    a.SetSpeakerMuteNotify(false);
                return false;
            }
            a.SetSpeakerMuteNotify(!a.SpeakerMute);
            return true;
        });
        if (!changed)
            return;
        Sound[5] = A.SpeakerMute ? 1 : 0;
        NotifySoundIfChanged();
    }

    /// <summary>VMT +0x98, 0x4206dc0 "AllStandby": base ("Close" to all sources), then TStandby.AllStandby (+0x70).</summary>
    protected override void IpcAllStandby(TBeoIpcMessage message)
    {
        base.IpcAllStandby(message);
        Beoutils.DWriteLn("AllStandby");
        admin.Invoke(admin.MLsystem.Standby.AllStandby);
    }

    /// <summary>VMT +0x9c, 0x4206e04 "IpcTimer": 4 bytes → set PlayTimer (Admin +0x75), report "Timer", result.</summary>
    protected override void IpcTimer(TBeoIpcMessage message)
    {
        Log(message);
        Beoutils.DWriteLn("IpcTimer");
        if (!TBeoIpcClient.IsNotCall(message))
            Result(message, []);
        if (message.Data.Length != 4)
            return;
        var on = message.Data[0] != 0;
        admin.Invoke(() => admin.PlayTimer = on);
        UpdateTimer();
        Result(message, Ints(Timer));
    }

    /// <summary>
    /// VMT +0xa4, 0x4206e84 "IpcSound": 0x24 bytes → set sound (Loudness stays), mute speakers and headphones with
    /// "NOT value" (original: every value except −1 mutes), UpdateSound, result Sound.
    /// </summary>
    protected override void IpcSound(TBeoIpcMessage message)
    {
        Log(message);
        Beoutils.DWriteLn("IpcSound");
        if (!TBeoIpcClient.IsNotCall(message))
            Result(message, []);
        var d = message.Data;
        if (d.Length != 0x24)
            return;
        int D(int i) => BitConverter.ToInt32(d, i * 4);
        var a = A;
        admin.Invoke(() =>
        {
            a.SetSound(From255(D(0), a.VolumeMin, a.VolumeMax), From255(D(3), a.BalanceMin, a.BalanceMax),
                From255(D(1), a.BassMin, a.BassMax), From255(D(2), a.TrebleMin, a.TrebleMax), a.Loudness);
            a.SetSpeakerMute((byte)~D(5) != 0);
            a.SetHeadphoneMute((byte)~D(6) != 0);
        });
        UpdateSound();
        Result(message, Ints(Sound));
    }

    /// <summary>
    /// VMT +0xa8, 0x4206f98 "IpcSoundControl": SystemConfiguration 5 (and 7 without active PC navigator) as IR-SimulLow
    /// to the master; otherwise to TBOaudio. "TrebleDown" exists in the dispatcher, but "TrebelDown" is registered.
    /// </summary>
    protected override void IpcSoundControl(TBeoIpcMessage message)
    {
        Log(message);
        Beoutils.DWriteLn("IpcSoundControl");
        var name = message.Name;
        bool Is(string command) => name == Ipc.NameId(command);
        var conf = SysConf;
        var limit = conf is 1 or 2 or 3 ? 0x48 : 0x5A;
        if (conf is 5 or 7)
        {
            if (conf == 7 && Nav is { IsActive: true })
                return;
            if (Is("VolumeUp"))
                SimulLow(0x60);
            else if (Is("VolumeDown"))
                SimulLow(0x64);
            else if (Is("MuteSpeaker"))
                SimulLow((byte)Beo4Key.Mute);
            return;
        }
        var a = A;
        try
        {
            if (Is("VolumeUp"))
            {
                Beoutils.DWriteLn("VolumeUp");
                localVolumeKey = 1;
                admin.Invoke(() =>
                {
                    if (a.Volume == limit)
                        return;
                    a.VolumeUp();
                    if (a.SpeakerMute)
                        a.SetSpeakerMute(false);
                });
            }
            else if (Is("VolumeDown"))
            {
                Beoutils.DWriteLn("VolumeDown");
                localVolumeKey = 1;
                admin.Invoke(() =>
                {
                    a.VolumeDn();
                    if (a.SpeakerMute)
                        a.SetSpeakerMute(false);
                });
            }
            else if (Is("MuteSpeaker"))
            {
                Beoutils.DWriteLn("MuteSpeaker");
                MuteListenIn();
            }
            else if (Is("BassUp"))
                admin.Invoke(() => a.BassChange((byte)(a.Bass + 1)));
            else if (Is("BassDown"))
                admin.Invoke(() => a.BassChange((byte)(a.Bass - 1)));
            else if (Is("TrebleUp"))
                admin.Invoke(() => a.TrebleChange((byte)(a.Treble + 1)));
            else if (Is("TrebleDown"))
                admin.Invoke(() => a.TrebleChange((byte)(a.Treble - 1))); // unreachable ("TrebelDown" is registered)
            else if (Is("BalanceLeft"))
                admin.Invoke(() => a.BalanceChange((byte)(a.Balance - 1)));
            else if (Is("BalanceRight"))
                admin.Invoke(() => a.BalanceChange((byte)(a.Balance + 1)));
            else if (Is("Loudness"))
                admin.Invoke(() => a.LoudnessChange(!a.Loudness));
            else if (Is("MuteHeadphone"))
            {
                admin.Invoke(() =>
                {
                    a.SetHeadphoneMute(!a.HeadphoneMute);
                    if (!a.HeadphoneMute)
                        a.VolumeChange((byte)a.Volume);
                });
            }
            // SaveSound, RestoreSound, TrebelDown: no branch.
        }
        catch (Exception)
        {
            // swallowed as in the original
        }
    }

    // ---- Own commands ----

    /// <summary>"LastVolume" (0x4207794): only on call result +0x238 (until the first UpdateSound "DefaultVolume").</summary>
    private void LastVolume(TBeoIpcMessage message)
    {
        Log(message);
        if (!TBeoIpcClient.IsNotCall(message))
            Result(message, Ints(lastVolume));
    }

    /// <summary>"VolumeUp" (0x42077c0): dead, because TIpcSystem registers "VolumeUp" first.</summary>
    private void VolumeUp(TBeoIpcMessage message)
    {
        Log(message);
        Beoutils.DWriteLn("VolumeUp");
        admin.Invoke(A.VolumeUp);
    }

    /// <summary>"VolumeDn" (0x42077f4): one step quieter, without enable and without limit.</summary>
    private void VolumeDn(TBeoIpcMessage message)
    {
        Log(message);
        Beoutils.DWriteLn("VolumeDn");
        admin.Invoke(A.VolumeDn);
    }

    /// <summary>"VolumeChange" (0x4207828): 4 bytes, byte 0.</summary>
    private void VolumeChange(TBeoIpcMessage message)
    {
        Log(message);
        if (message.Data.Length == 4)
        {
            var value = message.Data[0];
            admin.Invoke(() => A.VolumeChange(value));
        }
    }

    /// <summary>"BassChange" (0x420784c).</summary>
    private void BassChange(TBeoIpcMessage message) => Change(message, "BassChange", v => A.BassChange(v));

    /// <summary>"TrebleChange" (0x4207890).</summary>
    private void TrebleChange(TBeoIpcMessage message) => Change(message, "TrebleChange", v => A.TrebleChange(v));

    /// <summary>"BalanceChange" (0x42078d8).</summary>
    private void BalanceChange(TBeoIpcMessage message) => Change(message, "BalanceChange", v => A.BalanceChange(v));

    /// <summary>"LoudnessChange" (0x4207920): value ≠ 0 = on.</summary>
    private void LoudnessChange(TBeoIpcMessage message) => Change(message, "LoudnessChange", v => A.LoudnessChange(v != 0));

    private void Change(TBeoIpcMessage message, string text, Action<byte> set)
    {
        Log(message);
        Beoutils.DWriteLn(text);
        if (message.Data.Length != 4)
            return;
        var value = message.Data[0];
        admin.Invoke(() => set(value));
    }

    /// <summary>"PcTvDistributing" (0x4207e24): 1 byte → +0x221.</summary>
    private void PcTvDistributing(TBeoIpcMessage message)
    {
        Log(message);
        Beoutils.DWriteLn("PcTvDistributing");
        if (message.Data.Length == 1)
            pcTvDistributing = message.Data[0] != 0;
    }

    /// <summary>"IpcOpenBlockedFromConfig" (0x4207d88): 1 byte → +0x20c.</summary>
    private void IpcOpenBlockedFromConfig(TBeoIpcMessage message)
    {
        Log(message);
        Beoutils.DWriteLn("IpcOpenBlockedFromConfig");
        if (message.Data.Length != 1)
            return;
        openBlockedFromConfig = message.Data[0] != 0;
        Beoutils.DWriteLn(openBlockedFromConfig ? "ConfigBlocked" : "Config not Blocked");
    }

    /// <summary>"ShutDown" (0x4207e68): event OnShutDown, then Application.Terminate.</summary>
    private void IpcShutDown(TBeoIpcMessage message)
    {
        Log(message);
        Beoutils.DWriteLn("ShutDown");
        OnShutDown?.Invoke(this);
        ToblerLog("Calling Application.Terminate");
        applicationTerminate();
    }

    /// <summary>"AMExist" (0x4209064): only on call result MasterExist C1 (+0x1dc).</summary>
    private void AMExist(TBeoIpcMessage message)
    {
        Log(message);
        Beoutils.DWriteLn("TSystem.AMExist");
        if (!TBeoIpcClient.IsNotCall(message))
            Result(message, Ints(masterExistC1));
    }

    /// <summary>
    /// "AudioVideoSourceSystemStatus" (0x4207968): from 12 bytes SOURCE_STATUS of the PC navigator (kind 2) and
    /// OnAudioVideoSourceSystemStatus to all – both only if the navigator exists.
    /// </summary>
    private void AudioVideoSourceSystemStatus(TBeoIpcMessage message)
    {
        Log(message);
        var d = message.Data;
        if (d.Length < 0xC)
            return;
        var map = AudioVideoMap(BitConverter.ToInt32(d, 4));
        if (Nav is not { } nav)
            return;
        var p4 = d[8];
        admin.Invoke(() => nav.SendSourceStatus(2, (byte)map, p4, 1, 0));
        Notify("OnAudioVideoSourceSystemStatus", Ints(message.Sender, BitConverter.ToInt32(d, 0), BitConverter.ToInt32(d, 4),
            BitConverter.ToInt32(d, 8)));
    }

    /// <summary>"RequestOnScreenCapabilities" (0x4207a54): PRODUCT_INFO to the video master (0x41d247c).</summary>
    private void RequestOnScreenCapabilities(TBeoIpcMessage message)
    {
        Log(message);
        admin.Invoke(admin.MLsystem.MasterExist.SendProductInfo);
    }

    /// <summary>"DeBlank" (0x4207a70): from 4 bytes SOURCE_STATUS of the navigator (kind 0, P5 = 0→3, 1→1, otherwise 0).</summary>
    private void DeBlank(TBeoIpcMessage message)
    {
        Log(message);
        var d = message.Data;
        if (d.Length < 4)
            return;
        var v = BitConverter.ToInt32(d, 0) switch
        {
            0 => 3,
            1 => 1,
            _ => 0,
        };
        if (Nav is { } nav)
            admin.Invoke(() => nav.SendSourceStatus(0, 0, 1, (byte)v, 0));
    }

    /// <summary>"OnSpeakerMode" (0x4207ae4): SOURCE_STATUS of the navigator with SpeakerMode, then remember.</summary>
    private void OnSpeakerMode(TBeoIpcMessage message)
    {
        Log(message);
        var d = message.Data;
        if (d.Length < 4 || Nav is not { } nav)
            return;
        var mode = (byte)BitConverter.ToInt32(d, 0);
        admin.Invoke(() =>
        {
            nav.SendSourceStatus(0, 0, 1, 1, mode);
            nav.SetSpeakerMode(mode);
        });
    }

    /// <summary>"OnScreenConfigUpdated" (0x4207cf4): re-read picture format (SL) and compatibility values.</summary>
    private void OnScreenConfigUpdated(TBeoIpcMessage message)
    {
        Log(message);
        admin.Invoke(() =>
        {
            admin.PCsources.SLhandler?.ReadScreenSettings();
            admin.LoadCompatibility();
        });
    }

    /// <summary>"OnScreenTerminate" (0x4207d24): stop distributing the navigator, navigator status to the video master.</summary>
    private void OnScreenTerminate(TBeoIpcMessage message)
    {
        Log(message);
        if (Nav is not { } nav)
            return;
        admin.Invoke(() =>
        {
            nav.SetDistributingKeepActivator(false);
            nav.SendNavigatorStatus();
        });
    }

    /// <summary>"SystemAudioSettingsChanged" (0x420df64).</summary>
    private void SystemAudioSettingsChanged(TBeoIpcMessage message)
    {
        Log(message);
        if (message.Data.Length >= 0x18)
            Beoutils.OutputDebugString("We have received a IpcOnAdioSettingsChanged");
    }

    /// <summary>"DrPanic" (0x4207b60): box debug: 0 = RESET (F1 35), 1/2 = memory dump A/B (F1 32 13 D0/D6, timer).</summary>
    private void DrPanic(TBeoIpcMessage message)
    {
        Log(message);
        Beoutils.OutputDebugString("DrPanic");
        if (message.Data.Length != 4)
            return;
        switch (BitConverter.ToInt32(message.Data, 0))
        {
            case 0:
                BoxDebug(0x35);
                Beoutils.OutputDebugString("DrPanic - RESET");
                break;
            case 1:
                BoxDebug(0x32, 0x13, 0xD0);
                Beoutils.OutputDebugString("DrPanic - dump A");
                drPanicTimer.Tag = 1;
                drPanicTimer.Enabled = true;
                drPanicCount = 0;
                break;
            case 2:
                BoxDebug(0x32, 0x13, 0xD6);
                Beoutils.OutputDebugString("DrPanic - dump B");
                drPanicTimer.Tag = 2;
                drPanicTimer.Enabled = true;
                drPanicCount = 0;
                break;
        }
    }

    // WR/debug to the box (post office +0x18). Name not confirmed in the original.
    private void BoxDebug(params byte[] data) =>
        admin.Invoke(() => admin.PostOffice.Transmit(UsbService.Wr, UsbObject.Debug, data));

    /// <summary>
    /// "OnGUI" (0x420a3d0, debug "IPCONGUI"): once with 0x48 bytes and d[0] = 1: Sound[0] = DefaultVolume, OnSoundReset,
    /// report option; start PcPc if "DefaultPC" = 1 and not "Resuming" (BeoLinkMedia prevents that).
    /// </summary>
    private void OnGUI(TBeoIpcMessage message)
    {
        Log(message);
        Beoutils.DWriteLn("IPCONGUI");
        Beoutils.DWriteLn("IPCONGUI 1");
        var d = message.Data;
        if (d.Length < 0x48 || BitConverter.ToInt32(d, 0) != 1 || onGuiDone == 1)
            return;
        Beoutils.DWriteLn("IPCONGUI 3");
        Sound[0] = To255(defaultVolume, A.VolumeMin, A.VolumeMax);
        UpdateSoundReset(); // +0x1b0 is not updated
        UpdateOption();
        if (RegCU(Beoutils.BeoLinkMedia, "BeoLinkMediaEnabled", 0) == 1)
        {
            Beoutils.RegWriteInteger(Registry.CurrentUser, Beoutils.BeolinkPC, "DefaultPC", 0);
            Beoutils.OutputDebugString("Prevent PcPc to start in BeoMedia Mode");
        }
        var defaultPc = RegCU(Beoutils.BeolinkPC, "DefaultPC", 1);
        var resuming = RegCU(Beoutils.BeolinkPC, "Resuming", 0);
        if (defaultPc == 1 && resuming != 1)
        {
            if (admin.PostOffice.Initialised)
            {
                SendTo("PcPc", "Open", []);
                Beoutils.OutputDebugString("START PcPc!");
            }
            else
            {
                pcPcStartTimer.Enabled = false;
                pcPcStartTimer.Interval = 1000;
                pcPcStartTimer.Enabled = true;
                Beoutils.OutputDebugString("START TIMER");
            }
        }
        Beoutils.RegWriteInteger(Registry.CurrentUser, Beoutils.BeolinkPC, "Resuming", 0);
        onGuiDone = 1;
    }

    // ---- Flash ----

    /// <summary>
    /// "PrepareForFlash" (0x4207ef4): read the box firmware, check the flash file (BLA_USB2.HEX or BLMEDIA.HEX), result
    /// as OnPrepareForFlash to AdvancedConfigIpc (1 old, 2 current, 3 file invalid, 4 missing, 5 newer available).
    /// </summary>
    private void PrepareForFlash(TBeoIpcMessage message)
    {
        Log(message);
        Beoutils.OutputDebugString("Entering  -  PrepareForFlash");
        var fw = admin.PostOffice.USBproxy.FirmSWver;
        Beoutils.OutputDebugString("Actual-firmvare ver read in HW: " + fw);
        Beoutils.RegWriteInteger(Registry.CurrentUser, Beoutils.BeolinkPC, "FirmSWver", fw);
        var file = fw < 0x185 ? "BLA_USB2.HEX" : "BLMEDIA.HEX";
        int result;
        if (fw < 0x50)
            result = 1;
        else
        {
            var path = FlashPath(message, file, (p, local) => Beoutils.OutputDebugString(local
                ? "Flash-file from local-dir used: " + file
                : "IPC provided flash-file :" + p));
            if (File.Exists(path))
            {
                var line = (File.ReadLines(path).FirstOrDefault() ?? "").Trim();
                if (line.Length > 0 && line[0] == 'V')
                {
                    var digits = line[1..];
                    var text = digits.Length > 4 ? digits[..4] : digits;
                    var version = int.TryParse(text, System.Globalization.NumberStyles.HexNumber, null, out var v) ? v : -1;
                    if (fw >= version)
                        result = 2;
                    else
                    {
                        Beoutils.RegWriteInteger(Registry.CurrentUser, Beoutils.BeolinkPC, "FirmSWver", version);
                        result = 5;
                    }
                }
                else
                    result = 3;
            }
            else
                result = 4;
        }
        SendTo("AdvancedConfigIpc", "OnPrepareForFlash", Ints(result));
        Beoutils.OutputDebugString("Leaving  -  PrepareForFlash");
    }

    // Path of the flash file: directory from the data (0x100 bytes, file exists) or next to the EXE. Name not confirmed in the original.
    private static string FlashPath(TBeoIpcMessage message, string file, Action<string, bool> log)
    {
        var d = message.Data;
        if (d.Length == 0x100)
        {
            var end = Array.IndexOf(d, (byte)0);
            var given = System.Text.Encoding.Latin1.GetString(d, 0, end < 0 ? d.Length : end);
            if (given.Length > 0 && File.Exists(given))
            {
                var path = Path.Combine(Path.GetDirectoryName(given) ?? "", file);
                log(path, false);
                return path;
            }
        }
        var local = Path.Combine(Path.GetDirectoryName(Environment.ProcessPath) ?? "", file);
        log(local, true);
        return local;
    }

    /// <summary>
    /// "RunFlash" (0x42083f8): debug switches, error simulation, flash file, close all ML sources, video off, then
    /// start flashing (FL VMT +0x20). The flash object (TBLactiveFlash, unit HWpstOfc) is not rebuilt in MLsrv;
    /// flashing itself is therefore not possible (message in the log).
    /// </summary>
    private void RunFlash(TBeoIpcMessage message)
    {
        Log(message);
        // FlashDebug/FlashDebugExtra/FlashDebugToFile switch debug of the main form/logger in the original.
        RegCU(Beoutils.BeolinkPC, "FlashDebug", 0);
        RegCU(Beoutils.BeolinkPC, "FlashDebugExtra", 0);
        RegCU(Beoutils.BeolinkPC, "FlashDebugToFile", 0);
        ToblerLog("RunFlash");
        var fileErrors = RegCU(Beoutils.BeolinkPC, "FlashSimulateFileErrorFreq", 0);
        var errors = RegCU(Beoutils.BeolinkPC, "FlashSimulateErrorFreq", 0);
        if (fileErrors > 0 || errors > 0)
            ToblerLog("** FLASH ERRORS WILL BE SIMULATED!");
        flashFile = "";
        var fw = admin.PostOffice.USBproxy.FirmSWver;
        var file = fw < 0x185 ? "BLA_USB2.HEX" : "BLMEDIA.HEX";
        flashFile = FlashPath(message, file, (_, local) => ToblerLog(local
            ? "Flash-file from local-dir used: BLA_USB2.HEX"
            : fw < 0x185 ? "RunFlash-Flash-file used: BLA_USB2.HEX" : "RunFlash-Flash-file used: BLMEDIA.HEX"));
        Client.SendAll([Ipc.NameId("MlSource")], Ipc.NameId("Close"), []);
        SendTo("Video", "ShowPicture", [0]);
        SendTo("Video", "Sound", [0]);
        flashRetries = 0;
        Beoutils.DWriteLn($"RunFlash: TBLactiveFlash fehlt in MLsrv – {flashFile} ab 0x{flashStartAddress:X} wird nicht geflasht.");
    }

    /// <summary>"ActivateNewFlash" (0x4208e6c): F VMT +0x30 (USB proxy); not present in the rebuild.</summary>
    private void ActivateNewFlash(TBeoIpcMessage message)
    {
        Log(message);
        if (message.Data.Length == 1)
            Beoutils.DWriteLn("ActivateNewFlash: Flash-Funktion des USB-Proxys fehlt in MLsrv.");
    }

    // ---- Event handlers ----

    /// <summary>0x4207598 (Admin +0xd0) "DeviceAdminStatusChange:".</summary>
    private void DeviceAdminStatusChange()
    {
        Beoutils.DWriteLn("DeviceAdminStatusChange:");
        UpdateOption();
        UpdateMLDistributing();
    }

    /// <summary>0x42090b4 (Admin +0xd8) "DeviceAdminRealStandbyDone".</summary>
    private void DeviceAdminRealStandbyDone()
    {
        Beoutils.DWriteLn("DeviceAdminRealStandbyDone");
        if (SysConf == 3 && fDistributing == 0 && admin.CentralSources.GetActiveSource() == 0)
            SendTo("Video", "ShutDown", []);
    }

    /// <summary>0x42075e0 (TBOaudio +0x40) "DeviceAudioMuteChange".</summary>
    private void DeviceAudioMuteChange(bool mute)
    {
        Beoutils.DWriteLn("DeviceAudioMuteChange");
        Sound[5] = mute ? 1 : 0;
        Sound[6] = A.HeadphoneMute ? 1 : 0;
        UpdateSound();
    }

    /// <summary>0x420a728 (TBOaudio +0x50) "DeviceAudioVolumeChange".</summary>
    private void DeviceAudioVolumeChange()
    {
        Beoutils.DWriteLn("DeviceAudioVolumeChange");
        UpdateSound();
    }

    /// <summary>0x420a764 (TBOaudio +0x38) "DeviceAudioStatusChange".</summary>
    private void DeviceAudioStatusChange()
    {
        Beoutils.DWriteLn("DeviceAudioStatusChange");
        UpdateSound();
    }

    /// <summary>0x420dfa4 (post office +0x78): PowerLink reported → Sound[8].</summary>
    private void PLConnectChange(bool value)
    {
        plConnect = value ? 1 : 0;
        UpdateSound();
    }

    /// <summary>0x4207644 (post office +0x98) "PostOfficeStatusWarning: ".</summary>
    private void PostOfficeStatusWarning(int code, string text)
    {
        Beoutils.DWriteLn("PostOfficeStatusWarning: " + text);
        if (!admin.PostOffice.Connected && !ShutDown)
            SendTo("Tobler", "Close", []);
        if (code == 0x18)
        {
            Beoutils.DWriteLn("PostOfficeStatusWarning: Timeout Event");
            postOfficeTimeout = 1;
        }
    }

    /// <summary>0x4208e94 (UserMasterExistQuery +0x40) "MasterExistResponse".</summary>
    private void MasterExistResponse(byte address, bool exists)
    {
        Beoutils.DWriteLn("MasterExistResponse");
        if (address == (byte)MlNode.Am)
        {
            masterExistC1 = exists ? 1 : 0;
            Beoutils.DWriteLn(exists ? "MasterExistResponse - C1 true" : "MasterExistResponse - C1 false");
        }
        else if (address == (byte)MlNode.Vm)
        {
            masterExistC0 = exists ? 1 : 0;
            Beoutils.DWriteLn(exists ? "MasterExistResponse - C0 true" : "MasterExistResponse - C0 false");
        }
        Beoutils.DWriteLn($"MasterExistResponse: {masterExistC1} {masterExistC0}");
    }

    /// <summary>0x420afd0 (TMasterExist +0x30): screen on the PC → compatibility, OnRequestOnScreenCapabilities to all.</summary>
    private void OnScreenCapabilitiesResult(byte value)
    {
        var v = value == 1 ? 1 : 0;
        admin.Invoke(() => admin.SetCompatabilityEnabled(value == 1 ? 0 : 1));
        Notify("OnRequestOnScreenCapabilities", Ints(v));
    }

    /// <summary>
    /// 0x4209178 (TMLcentralSources +0x58) "DeviceSourcesStatusChange": property "Activator"; if an ML source runs,
    /// close PcPc after 1 s; with MixSound SoundSw 3 for audio sources.
    /// </summary>
    private void DeviceSourcesStatusChange()
    {
        Beoutils.DWriteLn("DeviceSourcesStatusChange");
        var central = admin.CentralSources;
        activator = central.GetActivator() == 1 ? 1 : 0;
        SetPropNotify("Activator", Ints(activator), "OnActivator");
        var running = central.GetActiveSource();
        if (running != 0)
            pcOffTimer.Enabled = true;
        if (mixSound != 1)
            return;
        // Original without nil check (if no source runs, FindBySource returns nil).
        if (central.FindBySource(running) is { } device && device.FriendlyName is "A.CD" or "A.TUNER" or "A.TAPE" or "A.AUX")
        {
            admin.Invoke(() => admin.BOaudio.SetSoundSwSource((byte)SoundSwSource.Mix));
            Beoutils.DWriteLn("MIX-MODE enabled for: " + device.FriendlyName);
        }
    }

    /// <summary>0x42093c4 (timer +0x1f4) "PcOffTimer": "Close" to PcPc.</summary>
    private void PcOffTimer()
    {
        Beoutils.DWriteLn("PcOffTimer");
        pcOffTimer.Enabled = false;
        SendTo("PcPc", "Close", []);
    }

    /// <summary>0x4206310 (timer +0x1f8): open PcPc as soon as the box is initialized.</summary>
    private void PcPcStartTimer()
    {
        pcPcStartTimer.Enabled = false;
        if (admin.PostOffice.Initialised)
            SendTo("PcPc", "Open", []);
        else
        {
            pcPcStartTimer.Interval = 1000;
            pcPcStartTimer.Enabled = true;
        }
    }

    /// <summary>0x4209448 (TMLcentralSources +0x80) "DeviceReactivation": "Play" and "Reactivate" to the ML source.</summary>
    private void DeviceReactivation(TMLgenericDevice device)
    {
        Beoutils.DWriteLn("DeviceReactivation");
        var target = device.FriendlyName switch
        {
            "A.CD" => "MlCd",
            "A.TUNER" => "MlRadio",
            "A.TAPE" => "MlAtape",
            "TV" => "MlTv",
            "SAT" => "MlSat",
            "V.TAPE" => "MlVtape",
            "V.DVD" => "MlVtape2", // as in the original
            "V.AUX" => "MlVaux",
            "A.AUX" => "MlAaux",
            "V.DOORCAM" => "MlDoorcam",
            "DVD" => "MlDvd",
            _ => null,
        };
        if (target is null)
            return;
        SendTo(target, "Play", []);
        SendTo(target, "Reactivate", []);
    }

    /// <summary>0x420b05c (TMLcentralSources +0xa0): net source replaced by the master → N.MUSIC/N.RADIO follows.</summary>
    private void NMusicFollow(byte source)
    {
        Beoutils.DWriteLn("We have had a ML-source active and now we invoke the Nmusic to follow !");
        var pcs = admin.PCsources;
        if (source == (byte)MlSource.NMusic)
            admin.Invoke(() => pcs.Music.ActivateLocallySelected(0));
        else if (source == (byte)MlSource.NRadio)
            admin.Invoke(() => pcs.Radio.ActivateLocallySelected(1));
    }

    /// <summary>
    /// 0x4209b58 "PCDeviceReactivation.," (TPCsources +0x68 with f = 1, +0x70 ReactivateFromML with f = 0): "Reactivate"
    /// (0x1D bytes) to the PC source of the device.
    /// </summary>
    private void PCDeviceReactivation(TPCgenericDevice device, int f)
    {
        Beoutils.DWriteLn("PCDeviceReactivation.,");
        var buf = new byte[0x1D];
        void Int(int at, int value) => BitConverter.TryWriteBytes(buf.AsSpan(at), value);
        var name = device.Name;
        Int(0, 1);
        string? target = null;
        if (name == "NAVIGATOR")
        {
            var v = device.SlNavigatorValue;
            buf[0x10] = device.WantedSignal;
            Beoutils.OutputDebugString("ReactivationSignalWanted-x: " + device.WantedSignal);
            Beoutils.OutputDebugString("ReactivationSignalWantedTypeChanged-x: " + device.WantedSignalChanged);
            Int(4, v switch { 0 => 3, 1 => 4, 2 => 5, 3 => 6, _ => 3 });
            Int(8, v is 1 or 2 ? 3 : -1);
            if (v is 2 or 3)
            {
                buf[0x11] = device.WantedSignalChanged;
                Int(0xC, device.ScreenFormat switch { 3 => 8, 4 => 5, 5 => 6, 6 => 7, _ => 4 });
            }
            else
                Int(0xC, 4);
            target = "PcNavigator";
        }
        else
        {
            var pcs = admin.PCsources;
            if (f == 0)
            {
                var nm = pcs.Music;
                var nr = pcs.Radio;
                Int(4, 3);
                Beoutils.DWriteLn("Det er her vi skal sætte ind");
                Beoutils.DWriteLn("Activator1 er: " + (nMusicProxy?.DeviceActivator() ?? 0));
                Beoutils.DWriteLn("Activator2 er: " + nm.Activator);
                Beoutils.DWriteLn("Position-store er: " + nm.PositionStore);
                if (name == "N.MUSIC" && nm.Activator == 2)
                {
                    Int(4, 7);
                    Int(0x15, nm.PositionStore);
                }
                else if (name == "N.RADIO" && nr.Activator == 2)
                {
                    Int(4, 7);
                    Int(0x15, nr.PositionStore);
                }
                Int(0x19, -1);
                if (name == "N.MUSIC")
                {
                    if (nm.LinkConnectSender == (byte)MlNode.Vm)
                    {
                        Int(0x19, 1);
                        nMusicProxy?.RequestInfoTags();
                    }
                }
                else if (name == "N.RADIO")
                {
                    if (nr.LinkConnectSender == (byte)MlNode.Vm)
                    {
                        Int(0x19, 1);
                        nRadioProxy?.RequestInfoTags();
                    }
                }
            }
            else if (f == 1)
                Int(4, 2);
            else
                Int(4, -1);
            target = name switch
            {
                "PC" => "PcPc",
                "CD" => "PcCd",
                "N.MUSIC" => "PcNetMusic",
                "N.RADIO" => "PcNetRadio",
                "DVD" => "PcDvd",
                "TV" => "PcTv",
                _ => null,
            };
            byte[] sourceOpen;
            if (target is not null && ClientExists(target))
                sourceOpen = GetProperty(target, "SourceOpen", 0x19);
            else if (ClientExists("PcNavigator"))
                sourceOpen = GetProperty("PcNavigator", "AudioVideoChanged", 0x19);
            else
                sourceOpen = new byte[0x19];
            Int(8, BitConverter.ToInt32(sourceOpen, 4));
            Int(0xC, BitConverter.ToInt32(sourceOpen, 8));
        }
        if (target is not null)
            SendTo(target, "Reactivate", buf);
        UpdateMLDistributing();
    }

    /// <summary>0x420db74 (post office +0x90) FanStatus: CPU temperature and fan into the registry (TempMon).</summary>
    private void FanStatus(byte[] b)
    {
        if (admin.BeoLinkMediaEnabled != 0)
            return;
        var mode = RegCU(Beoutils.BeoLinkMedia, "BM5FAN-Control", 0);
        var b0 = b.Length > 0 ? b[0] : 0;
        var b1 = b.Length > 1 ? b[1] : 0;
        Beoutils.OutputDebugString($"FAN-STATUS1:{b0} FAN-STATUS1:{b1}");
        if (mode != 1)
            return;
        Beoutils.RegWriteInteger(Registry.LocalMachine, TempMon, "TempCPU", b0);
        if (b1 == 0xFF)
        {
            temperature[4] = 0xFF;
            Beoutils.RegWriteInteger(Registry.LocalMachine, TempMon, "FanSpeed", 0xFF);
            Beoutils.OutputDebugString("FAN-speed is UNDEFINED");
        }
        else
        {
            temperature[4] = b1 * 10;
            Beoutils.RegWriteInteger(Registry.LocalMachine, TempMon, "FanSpeed", temperature[4]);
            Beoutils.OutputDebugString("FAN-speed is changed to " + temperature[4] + " rpm");
        }
    }

    /// <summary>0x420deb4 (post office +0x40): "MLSystemRestart" (10000) to SourceControl.</summary>
    private void MLSystemRestart()
    {
        SendTo("SourceControl", "MLSystemRestart", Ints(10000));
        Beoutils.OutputDebugString("MLSystemRestart");
    }

    /// <summary>0x420de14 (timer +0x208): repeat memory dump up to three times.</summary>
    private void DrPanicTimer()
    {
        drPanicCount++;
        if (drPanicCount < 4)
        {
            if (drPanicTimer.Tag == 1)
                BoxDebug(0x32, 0x13, 0xD0);
            else if (drPanicTimer.Tag == 2)
                BoxDebug(0x32, 0x13, 0xD6);
            else
                drPanicTimer.Enabled = false;
        }
        else
        {
            drPanicCount = 0;
            drPanicTimer.Enabled = false;
        }
    }

    /// <summary>
    /// 0x420ce80 "FAN-timer service routine" (timer +0x204, 30 s): compute the fan value from the temperatures (registry TempMon),
    /// report "TemperatureStatus" and FanControl (F9) to the box. Only with initialized box, firmware ≥ 0x185
    /// and without BM5FANTestMode.
    /// </summary>
    private void FanTimer()
    {
        temperature[0] = 0;
        if (RegCU(Beoutils.BeoLinkMedia, "BM5FANTestMode", 0) == 1 || !admin.PostOffice.Initialised
            || admin.PostOffice.USBproxy.FirmSWver < 0x185)
            return;
        var mode = RegCU(Beoutils.BeoLinkMedia, "BM5FAN-Control", 0);
        Beoutils.DWriteLn("FAN-timer service routine");
        fanTimer.Enabled = false;
        int R(string name, int def) => RegCU(Beoutils.BeoLinkMedia, name, def);
        var f = fan;
        if (mode == 1)
        {
            var cpu = RegLM("TempCPU", 0);
            var hdd = RegLM("TempHDD", 0);
            Beoutils.DWriteLn("Actual TempCPU: " + cpu);
            Beoutils.DWriteLn("Actual TempHDD: " + hdd);
            int iCpu = R("IdealTempCPU", 0x25), hCpu = R("HysTempCPU", 5), mCpu = R("MaxTempCPU", 0x2F);
            int iHdd = R("IdealTempHDD", 0x25), hHdd = R("HysTempHDD", 5), mHdd = R("MaxTempHDD", 0x2F);
            var lastCpu = temperature[3];
            var lastHdd = temperature[1];
            if (cpu < 5 || hdd < 5)
            {
                Warn("WARNING: Invalid/Low Temp", cpu, hdd);
                f = 0xFF;
            }
            else if (cpu > mCpu || hdd > mHdd)
            {
                Warn("WARNING: High Temp", cpu, hdd);
                f = 0xFF;
            }
            else if (iCpu - hCpu > cpu && iHdd - hHdd > hdd)
                f = 0;
            else if (iCpu + hCpu < cpu || iHdd + hHdd < hdd)
            {
                if (cpu >= lastCpu || hdd >= lastHdd)
                    f += 25;
            }
            else if (iCpu - hCpu > lastCpu && iHdd - hHdd > lastHdd)
                f = 0x80;
            else if (lastCpu == cpu && lastHdd == hdd)
                f -= (int)Math.Round((mCpu + mHdd) / (2.0 * (hCpu + hHdd)));
            else
                f += (int)Math.Round((mCpu + mHdd) / (2.0 * (hCpu + hHdd)) * ((cpu - lastCpu) + (hdd - lastHdd)) * 2.55);
            f = Math.Clamp(f, 0, 255);
            temperature[0] = 1;
            temperature[1] = hdd;
            temperature[3] = cpu;
        }
        else if (mode == 0)
        {
            var cpu = RegLM("TempCPU", 0);
            var caseTemp = RegLM("TempCase", 0);
            var hdd = RegLM("TempHDD", 0);
            Beoutils.DWriteLn("Actual TempCPU: " + cpu);
            Beoutils.DWriteLn("Actual TempCase: " + caseTemp);
            Beoutils.DWriteLn("Actual TempHDD: " + hdd);
            int iCpu = R("IdealTempCPU", 0x1E), hCpu = R("HysTempCPU", 5), mCpu = R("MaxTempCPU", 0x2D);
            int iCase = R("IdealTempCase", 0x1E), hCase = R("HysTempCase", 5), mCase = R("MaxTempCase", 0x2D);
            int iHdd = R("IdealTempHDD", 0x1E), hHdd = R("HysTempHDD", 5), mHdd = R("MaxTempHDD", 0x28);
            if (cpu < 5 || caseTemp < 5 || hdd < 5)
            {
                Warn("WARNING: Invalid/Low Temp", cpu, hdd);
                Beoutils.DWriteLn("TempCase: " + caseTemp);
                f = 0x64;
            }
            else if (cpu > mCpu || caseTemp > mCase || hdd > mHdd)
            {
                Warn("WARNING: High Temp", cpu, hdd);
                Beoutils.DWriteLn("TempCase: " + caseTemp);
                f = 0x64;
            }
            else if (cpu < iCpu - hCpu && caseTemp < iCase - hCase && hdd < iHdd - hHdd)
                f = 0;
            else if (cpu > iCpu + hCpu || caseTemp > iCase + hCase || hdd > iHdd + hHdd)
                f = 0x32;
            temperature[0] = 1;
            temperature[1] = hdd;
            temperature[2] = caseTemp;
            temperature[3] = cpu;
            temperature[4] = f * 100 / 255;
            Beoutils.DWriteLn("FAN-speed: " + temperature[4] + " %");
        }
        fan = f;
        SetPropNotify("TemperatureStatus", Ints(temperature), "OnTemperatureStatus");
        var value = (byte)f;
        admin.Invoke(() => admin.PostOffice.Transmit(UsbService.Wr, UsbObject.FanControl, value));
        fanTimer.Enabled = true;

        static void Warn(string text, int cpu, int hdd)
        {
            Beoutils.DWriteLn(text);
            Beoutils.OutputDebugString(text);
            Beoutils.DWriteLn("TempCPU: " + cpu);
            Beoutils.DWriteLn("TempHDD: " + hdd);
        }
    }
}
