using Microsoft.Win32;
using MLsrv;

namespace BeoIpcML;

/// <summary>
/// Original: unit MlSource, class TMlSource (TIpcSource, VMT 0x4201548, size 0x4AC) – common base of the
/// Master Link sources and the sources PcPc/PcTv. The virtual slots +0xCC … +0xF4 (device access) are supplied by each
/// source itself; the operating commands (+0xF8 … +0x12C) go to events (+0x458 … +0x4A0) that the constructor of the
/// source connects to the device. Unconnected events are empty stubs (0x42038b0/0x42038b4/0x42038b8): the
/// original checks "assigned" on the code pointer, so the stubs always count as assigned.
/// Threads (rebuild): everything here runs in the thread of the message loop; calls to MLsrv go through
/// <see cref="AdminThread.Invoke"/>, device events come in via <c>post</c>.
/// </summary>
public abstract class TMlSource : TIpcSource
{
    // Status (+0x1CC): indices of the eight 32-bit values, followed by 0x100 bytes "Formatted".
    protected const int Position = 0, MediaPosition = 1, Activity = 2, Blanking = 3, Tuning = 4,
        RecordingSource = 5, RecordingTarget = 6, Random_ = 7;

    private static readonly Action Stub = () => { };     // 0x42038b0 / 0x42038b4
    private static readonly Action<byte> KeyStub = _ => { }; // 0x42038b8

    private readonly Action<Action> post;
    private readonly TTimer blankTimer;                  // +0x310 FBlankTimer
    private readonly byte[] statusCache = new byte[0x120]; // +0x318
    private readonly int[] videoCache = new int[2];      // +0x438
    private readonly int[] audioCache = new int[2];      // +0x440
    private readonly int[] audioCompare = new int[2];    // +0x448 (only +0x448 is written)

    /// <param name="admin">Owns the devices; calls to them run in its thread.</param>
    /// <param name="post">Executes an action in the thread of the message loop.</param>
    /// <param name="clientName">Name of the participant (original: SetName in the constructor of the source).</param>
    /// <param name="clientTypes">Type of the source, e.g. ";MlRadio" (appended to "Source;MlSource").</param>
    protected TMlSource(TBeoIpc ipc, TMLserverAdmin admin, Action<Action> post, string clientName, string clientTypes)
        : base(ipc, clientName, ";MlSource" + clientTypes)
    {
        // Ctor 0x42016a8.
        Admin = admin;
        this.post = post;
        ExitOnOpen = false;
        AddCommand("Reactivate", Reactivate); // second registration; TIpcSource.IpcReactivate (0x41ee708) stays in effect
        NextOpenKind = 2;
        int[] start = [-1, -1, -1, 1, -1, -1, -1, -1];
        for (var i = 0; i < start.Length; i++)
            SetStatus(i, start[i]);
        Status[0x20] = 0;
        ResetStatusCache();
        PlayEvent = StopEvent = StepUpEvent = StepDownEvent = WindEvent = RewindEvent = Event488 = Event498 = Stub;
        Event4A0 = Stub;
        KeyEvent = KeyStub;
        MixSound = Beoutils.RegReadInteger(Registry.CurrentUser, Beoutils.BeolinkPC, "MixSound", 0);
        blankTimer = new TTimer { Enabled = false };
        BlankInterval = 5000;
        blankTimer.Interval = 5000;
        blankTimer.OnTimer = () => post(BlankTimerEvent);
        BlankActive = false;
        CloseLocked = false;
    }

    protected TMLserverAdmin Admin { get; }

    /// <summary>Executes an action in the thread of the message loop (device events). Rebuild-specific.</summary>
    protected void Post(Action action) => post(action);

    // ---- Events +0x458 … +0x4A0 (names not confirmed) ----

    protected Action PlayEvent { get; set; }      // +0x458

    protected Action StopEvent { get; set; }      // +0x460

    protected Action StepUpEvent { get; set; }    // +0x468

    protected Action StepDownEvent { get; set; }  // +0x470

    protected Action WindEvent { get; set; }      // +0x478

    protected Action RewindEvent { get; set; }    // +0x480

    /// <summary>+0x488: only PcTv sets it (PC device Deblank); never called.</summary>
    protected Action Event488 { get; set; }

    /// <summary>+0x490: key code to the device.</summary>
    protected Action<byte> KeyEvent { get; set; }

    protected Action Event498 { get; set; }       // +0x498, never called

    protected Action Event4A0 { get; set; }       // +0x4A0, never called

    // ---- Fields (names not confirmed, except where stated) ----

    /// <summary>+0x2F0: on the next Open send the key Exit (0x7F) (Language sets it).</summary>
    protected bool ExitOnOpen { get; set; }

    /// <summary>+0x2F1: blanking pending.</summary>
    protected bool BlankPending { get; set; }

    /// <summary>+0x2F2: blanking active or blank timer running.</summary>
    protected bool BlankActive { get; set; }

    /// <summary>+0x2F3: audio type changed via IPC ("Audio").</summary>
    protected bool AudioTypeByIpc { get; set; }

    /// <summary>+0x2F4 "FVideoMode".</summary>
    protected int FVideoMode { get; set; }

    /// <summary>+0x2F8: Registry "MixSound".</summary>
    protected int MixSound { get; }

    /// <summary>+0x304: open mode of the next opening (1 = via IPC Open, 2 = from the device).</summary>
    protected int NextOpenKind { get; set; }

    /// <summary>+0x308: open mode of the current opening (2nd value of "Open" to Video, DisplayMode for PcTv).</summary>
    protected int OpenKind { get; set; }

    /// <summary>+0x30C "Type12".</summary>
    protected int Type12 { get; set; }

    /// <summary>+0x314: start interval of the blank timer (ctor only).</summary>
    protected int BlankInterval { get; }

    /// <summary>+0x450: last seen position (for blanking).</summary>
    protected int LastPosition { get; set; }

    /// <summary>+0x4A8: closing locked; never set anywhere in the original, so always off.</summary>
    protected bool CloseLocked { get; }

    // ---- Status helpers (rebuild) ----

    protected int GetStatus(int index) => BitConverter.ToInt32(Status, index * 4);

    protected void SetStatus(int index, int value) => BitConverter.TryWriteBytes(Status.AsSpan(index * 4), value);

    // ---- Virtual device slots (per source) ----

    /// <summary>+0xCC: Type12 bits of the device (0x41d8064), 0xFF/−1 = none. Name not confirmed in the original.</summary>
    protected abstract int GetType12Bits();

    /// <summary>+0xD0: device present. Name not confirmed in the original.</summary>
    protected abstract bool DevicePresent();

    /// <summary>+0xD4 GetDeviceActive (name not confirmed in the original): 1 = device running.</summary>
    protected abstract int GetDeviceActive();

    /// <summary>+0xD8: activator of the device. Name not confirmed in the original.</summary>
    protected abstract int GetDeviceActivator();

    /// <summary>+0xDC: position for OnOpen. Name not confirmed in the original.</summary>
    protected abstract int GetDevicePosition();

    /// <summary>+0xE0 GetDeviceStatus (name not confirmed in the original): status, Type12 and FVideoMode from the device.</summary>
    protected abstract void GetDeviceStatus();

    /// <summary>+0xE4 SetDeviceActive (debug "TMlRadio.SetDeviceActive"): 0 = HardStandby, otherwise Activate(3).</summary>
    protected abstract void SetDeviceActive(int value);

    /// <summary>+0xE8 SetDevicePosition (debug text in TMlTv): type a number.</summary>
    protected abstract void SetDevicePosition(int value);

    /// <summary>+0xEC GetAVflag (debug "GetAVflag er …").</summary>
    protected abstract int GetAVflag();

    /// <summary>+0xF0: 1 = video source. Name not confirmed in the original.</summary>
    protected abstract int IsVideoSource();

    /// <summary>+0xF4 (0x4203c64, empty in base): set Type12 on the device. Name not confirmed in the original.</summary>
    protected virtual void SetType12(int mode)
    {
    }

    // ---- Helpers ----

    /// <summary>Own name is MlDvd, MlVaux, MlSat, MlTv or PcTv (five comparisons with the name number).</summary>
    protected bool IsVideoName() => IsOwnName("MlDvd") || IsOwnName("MlVaux") || IsOwnName("MlSat") || IsOwnName("MlTv")
        || IsOwnName("PcTv");

    protected bool IsOwnName(string name) => Ipc.NameId(name) == Client.Id;

    /// <summary>Message to a participant (0x41ee840). Name not confirmed in the original.</summary>
    protected void SendTo(string clientName, string messageName, byte[] data) =>
        Client.Send(Ipc.NameId(clientName), Ipc.NameId(messageName), data);

    /// <summary>0x4204124 (name not confirmed in the original): device activator → OnOpen activator (1→2, 0→−1, 2→7, 3→0, otherwise −1).</summary>
    public static int ActivatorMap(int activator) => activator switch
    {
        1 => 2,
        0 => -1,
        2 => 7,
        3 => 0,
        _ => -1,
    };

    /// <summary>0x42018d8 (name not confirmed in the original): comparison values to "invalid".</summary>
    private void ResetStatusCache()
    {
        for (var i = 0; i < 8; i++)
            BitConverter.TryWriteBytes(statusCache.AsSpan(i * 4), -1);
        statusCache[0x20] = 0;
        videoCache[0] = videoCache[1] = -1;
        audioCache[0] = audioCache[1] = -1;
        LastPosition = -1;
    }

    // IpcOpen/Reactivate: take over Type12 of the device (part of 0x4201950 and 0x4203ef8). Name not confirmed in the original.
    private void ApplyType12()
    {
        var t = GetType12Bits();
        if (t == 0xFF)
            return;
        if (t == 1)
            SetType12(1);
        if (t == 2)
            SetType12(2);
        if (t == 3)
            SetType12(1);
    }

    // ---- Opening and closing ----

    /// <summary>VMT +0x54, 0x4201950 "Open".</summary>
    protected override void IpcOpen(TBeoIpcMessage message)
    {
        NextOpenKind = 1;
        if (ExitOnOpen && KeyEvent is not null && IsVideoName())
        {
            KeyEvent((byte)Beo4Key.Exit);
            ExitOnOpen = false;
        }
        base.IpcOpen(message);
        if (Active != 0)
        {
            Beoutils.DWriteLn("ReOpen");
            OpenKind = 1;
            ApplyType12();
            UpdateVideo();
            PictureBlank(false, -1);
        }
    }

    /// <summary>VMT +0x58, 0x4201b30 "Close".</summary>
    protected override void IpcClose(TBeoIpcMessage message)
    {
        Beoutils.DWriteLn("IpcCLose 2");
        if (!CloseLocked)
            base.IpcClose(message);
    }

    /// <summary>
    /// VMT +0x44, 0x420285c DoOpen: "Active" = device running; if it runs, OnOpen {activator, 1, position} to all and
    /// event OnOpen; otherwise switch the device on (the device then reports via the status handler).
    /// </summary>
    protected override void DoOpen()
    {
        Beoutils.OutputDebugString("TMlSource.DoOpen - A");
        BlankPending = false;
        Active = GetDeviceActive();
        SetQuietly("Active", Ints(Active));
        if (Active == 1)
        {
            Beoutils.OutputDebugString("TMlSource.DoOpen - B");
            var activator = ActivatorMap(GetDeviceActivator());
            var position = GetDevicePosition();
            Beoutils.OutputDebugString($"*** Generation OnOpen with Activator={activator}, Postion={position}");
            Notify("OnOpen", Ints(activator, 1, position));
            OnOpen?.Invoke(this);
        }
        else
        {
            SetDeviceActive(1);
            Beoutils.OutputDebugString("TMlSource.DoOpen - C");
        }
    }

    /// <summary>
    /// VMT +0x48, 0x4202a6c DoClose: "Active" = device running; picture blanked (if no blank active); if the device no
    /// longer runs, Display 0, OnClose {1} to all, comparison values reset and event OnClose; otherwise switch the device off.
    /// </summary>
    protected override void DoClose()
    {
        if (CloseLocked)
            return;
        Active = GetDeviceActive();
        SetQuietly("Active", Ints(Active));
        if (!BlankActive)
            PictureBlank(true, -1);
        if (Active == 0)
        {
            Array.Clear(Display);
            Notify("OnClose", Ints(1));
            ResetStatusCache();
            OnClose?.Invoke(this);
        }
        else
        {
            SetDeviceActive(0);
        }
    }

    // ---- Commands ----

    /// <summary>
    /// VMT +0xA8, 0x4201b80: operating commands. In SystemConfiguration 5 (and 7 without active PC navigator) as IR-SimulLow
    /// to the video master (TMLsystem +0x40), otherwise to the virtual methods +0xF8 … +0x12C. No reply.
    /// </summary>
    protected override void IpcControl(TBeoIpcMessage message)
    {
        Log(message);
        var conf = Admin.MLsystem.SystemConfiguration;
        var nav = Admin.PCsources.Navigator;
        var direct = conf == 5 || (conf == 7 && !(nav is not null && nav.IsActive));
        var name = message.Name;
        bool Is(string command) => name == Ipc.NameId(command);
        if (direct)
        {
            int code;
            if (Is("StepUp"))
                code = 0x1E;
            else if (Is("StepDown"))
                code = 0x1F;
            else if (Is("Wind"))
                code = (byte)Beo4Key.Wind;
            else if (Is("Rewind"))
                code = (byte)Beo4Key.Rewind;
            else if (Is("Play"))
                code = (byte)Beo4Key.Play;
            else if (Is("Stop"))
                code = (byte)Beo4Key.Stop;
            else if (Is("Digit") && message.Data.Length == 16 && (uint)BitConverter.ToInt32(message.Data, 8) <= 9)
                code = BitConverter.ToInt32(message.Data, 8);
            else
                return;
            Admin.Invoke(() => Admin.MLsystem.SendIRsimul((byte)MlNode.Vm, (byte)MlNode.Am, (byte)code, 1, false));
            return;
        }
        if (Is("Play"))
            IpcPlay(message);
        else if (Is("Stop"))
            IpcStop(message);
        else if (Is("StepUp"))
            IpcStepUp(message);
        else if (Is("StepDown"))
            IpcStepDown(message);
        else if (Is("Wind"))
            IpcWind(message);
        else if (Is("Rewind"))
            IpcRewind(message);
        else if (Is("Digit"))
            IpcDigit(message);
        else if (Is("ControlYellow"))
            IpcControlYellow(message);
        else if (Is("ControlRed"))
            IpcControlRed(message);
        else if (Is("ControlBlue"))
            IpcControlBlue(message);
        else if (Is("ControlGreen"))
            IpcControlGreen(message);
        else if (Is("Language"))
            IpcLanguage(message);
        else if (Is("Random"))
            IpcRandom(message);
        else if (Is("ShiftDigit"))
            IpcShiftDigit(message);
    }

    // Operating methods: only with the device running and the event assigned. Play, Stop, Wind and Rewind check their own
    // event, but send via the Key event (+0x490). Names not confirmed (except IpcDigit).

    /// <summary>+0xF8, 0x4202194.</summary>
    protected virtual void IpcPlay(TBeoIpcMessage message)
    {
        if (GetDeviceActive() != 0 && PlayEvent is not null)
            KeyEvent((byte)Beo4Key.Play);
    }

    /// <summary>+0xFC, 0x4202654.</summary>
    protected virtual void IpcStop(TBeoIpcMessage message)
    {
        if (GetDeviceActive() != 0 && StopEvent is not null)
            KeyEvent((byte)Beo4Key.Stop);
    }

    /// <summary>+0x100, 0x4202338: video sources wait 200 ms; except MlDvd/MlVaux/MlSat picture blanked for 800 ms.</summary>
    protected virtual void IpcStepUp(TBeoIpcMessage message)
    {
        if (GetDeviceActive() == 0 || StepUpEvent is null)
            return;
        StepVideo();
        StepUpEvent();
    }

    /// <summary>+0x104, 0x42021c0: like <see cref="IpcStepUp"/>.</summary>
    protected virtual void IpcStepDown(TBeoIpcMessage message)
    {
        if (GetDeviceActive() == 0 || StepDownEvent is null)
            return;
        StepVideo();
        StepDownEvent();
    }

    private void StepVideo()
    {
        if (IsVideoName())
        {
            Admin.BOaudio.VideoSourceSelected();
            Thread.Sleep(200);
        }
        if (!IsOwnName("MlDvd") && !IsOwnName("MlVaux") && !IsOwnName("MlSat"))
            PictureBlank(true, 800);
    }

    /// <summary>+0x108, 0x42024b0.</summary>
    protected virtual void IpcWind(TBeoIpcMessage message)
    {
        if (GetDeviceActive() != 0 && WindEvent is not null)
            KeyEvent((byte)Beo4Key.Wind);
    }

    /// <summary>+0x10C, 0x42024dc.</summary>
    protected virtual void IpcRewind(TBeoIpcMessage message)
    {
        if (GetDeviceActive() != 0 && RewindEvent is not null)
            KeyEvent((byte)Beo4Key.Rewind);
    }

    /// <summary>+0x110, 0x4202680 "IpcDigit": 16 bytes, device running; number (without range check) via +0xE8.</summary>
    protected virtual void IpcDigit(TBeoIpcMessage message)
    {
        Beoutils.DWriteLn("IpcDigit");
        if (message.Data.Length != 16 || GetDeviceActive() == 0)
            return;
        if (IsVideoName())
        {
            Admin.BOaudio.VideoSourceSelected();
            Thread.Sleep(200);
        }
        SetDevicePosition(BitConverter.ToInt32(message.Data, 8));
    }

    /// <summary>+0x114, 0x4202508.</summary>
    protected virtual void IpcControlYellow(TBeoIpcMessage message) => KeyIfActive((byte)Beo4Key.Yellow);

    /// <summary>+0x118, 0x4202534.</summary>
    protected virtual void IpcControlRed(TBeoIpcMessage message) => KeyIfActive((byte)Beo4Key.Red);

    /// <summary>+0x11C, 0x4202560.</summary>
    protected virtual void IpcControlBlue(TBeoIpcMessage message) => KeyIfActive((byte)Beo4Key.Blue);

    /// <summary>+0x120, 0x420258c.</summary>
    protected virtual void IpcControlGreen(TBeoIpcMessage message) => KeyIfActive((byte)Beo4Key.Green);

    /// <summary>+0x124, 0x42025b8: remembers Exit for the next Open, then key 0x46.</summary>
    protected virtual void IpcLanguage(TBeoIpcMessage message)
    {
        if (GetDeviceActive() == 0 || KeyEvent is null)
            return;
        ExitOnOpen = true;
        KeyEvent((byte)Beo4Key.Language);
    }

    /// <summary>+0x128, 0x42025ec.</summary>
    protected virtual void IpcRandom(TBeoIpcMessage message) => KeyIfActive((byte)Beo4Key.Random);

    /// <summary>+0x12C, 0x4202618: 16 bytes; key 0xC0 + byte +8 (without range check). Not registered in the original.</summary>
    protected virtual void IpcShiftDigit(TBeoIpcMessage message)
    {
        if (message.Data.Length != 16)
            return;
        if (GetDeviceActive() != 0 && KeyEvent is not null)
            KeyEvent((byte)(0xC0 + message.Data[8]));
    }

    private void KeyIfActive(byte key)
    {
        if (GetDeviceActive() != 0 && KeyEvent is not null)
            KeyEvent(key);
    }

    /// <summary>
    /// VMT +0x3C, 0x42027c4 (name not confirmed in the original): enter own program path as Application of the participant
    /// (0x41ec0f8), then TCustomNode +0x3C.
    /// </summary>
    protected override void ClientOpened()
    {
        var path = Path.GetFullPath(Environment.ProcessPath ?? "");
        Ipc.RegisterApplication(Client.ClientName, path);
        base.ClientOpened();
    }

    /// <summary>
    /// VMT +0xA0, 0x4202b58 "Audio": base, then (without length check; rebuild: missing bytes 0) set type 1 or type 2
    /// on the device and report the sound to Video.
    /// </summary>
    protected override void IpcAudio(TBeoIpcMessage message)
    {
        base.IpcAudio(message);
        var d = message.Data;
        int Dword(int at) => d.Length >= at + 4 ? BitConverter.ToInt32(d, at) : 0;
        if (Dword(0) == 1)
        {
            Beoutils.DWriteLn("IpcAudio fra Tobler - TYPE-1");
            Type12 = 1;
            SetType12(1);
            SoundToVideo(1);
            AudioTypeByIpc = true;
        }
        else if (Dword(4) == 1)
        {
            Beoutils.DWriteLn("IpcAudio fra Tobler - TYPE-2");
            Type12 = 2;
            SetType12(2);
            SoundToVideo(0);
            AudioTypeByIpc = true;
        }
    }

    /// <summary>VMT +0xB0, 0x4203c68 "PlayFile": base; from 0x100 bytes on "AutoPlay " + text (up to the first 0).</summary>
    protected override void IpcPlayFile(TBeoIpcMessage message)
    {
        base.IpcPlayFile(message);
        if (message.Data.Length < 0x100)
            return;
        var end = Array.IndexOf(message.Data, (byte)0);
        var text = System.Text.Encoding.Latin1.GetString(message.Data, 0, end < 0 ? message.Data.Length : end);
        Beoutils.DWriteLn("AutoPlay " + text);
    }

    // ---- Status handler ----

    /// <summary>
    /// 0x4202c38 "DeviceStatusChange" (event +0x80 of the ML devices or +0x90 of the PC devices): if the device no longer
    /// runs, close the source; if it runs and the source is closed, the handler always opens it (also on selection at the
    /// master) and reports OnOpen to all. Then report status, video and audio only on change.
    /// </summary>
    protected void DeviceStatusChange()
    {
        var device = GetDeviceActive();
        if (Active == 0 && device == 1 && IsVideoSource() == 1)
            Admin.BOaudio.VideoSourceSelected();
        if (Active == 1 && device == 0 && IsVideoSource() == 1)
            Admin.BOaudio.VideoSourceSelected();
        if (GetDeviceActive() == 0)
        {
            // Branch 0x4203135.
            if (Active == 1)
            {
                blankTimer.Enabled = false;
                DoClose();
                if (Admin.MLsystem.IsConf1or6WithoutOptionsProgramming())
                {
                    var pcTvActive = BitConverter.ToInt32(GetProperty("PcTv", "Active", 4));
                    try
                    {
                        if (Admin.CentralSources.GetActiveSource() == 0 && pcTvActive == 0)
                        {
                            Beoutils.DWriteLn("ShutDown XXXZZ");
                            SendTo("Video", "ShutDown", []);
                        }
                    }
                    catch (Exception)
                    {
                        // swallowed as in the original
                    }
                }
            }
            return;
        }

        GetDeviceStatus();
        // Assumption: these texts go to OutputDebugString (output path not read).
        Beoutils.OutputDebugString("KLU-Type12:= " + Type12);
        Beoutils.OutputDebugString("DeviceStatusChange - FTVCardPresent...: " + (Admin.MLsystem.LocalTVavailable ? 1 : 0));
        Beoutils.OutputDebugString("DeviceStatusChange - FVideoMode...: " + FVideoMode);
        Beoutils.OutputDebugString("DeviceStatusChange-Type12:= " + Type12);
        Beoutils.OutputDebugString(GetAVflag() != 0 ? "GetAVflag er TRUE" : "GetAVflag er FALSE");
        if (Admin.MLsystem.LocalTVavailable && FVideoMode > 0 && GetAVflag() == 0)
        {
            Ipc.Launch("Video", "", 30000);
            Beoutils.OutputDebugString("Ipc.Launch - VIDEO");
        }
        if (Active == 0)
        {
            BlankPending = false;
            PictureBlank(true, IsOwnName("PcTv") ? 1000 : 6000);
            if (IsVideoName())
                Admin.BOaudio.VideoSourceSelected();
            DoOpen();
            OpenKind = NextOpenKind;
            NextOpenKind = 2;
        }
        if (!Status.AsSpan().SequenceEqual(statusCache))
        {
            if (GetStatus(Position) != LastPosition)
            {
                if (IsVideoSource() == 1)
                    Admin.BOaudio.VideoSourceSelected();
                LastPosition = GetStatus(Position);
                PictureBlank(true, 600);
                BlankActive = true;
            }
            UpdateStatus();
            if (GetStatus(Blanking) == 0 && BlankPending && !BlankActive)
            {
                PictureBlank(false, 800);
                BlankActive = true;
                BlankPending = false;
            }
            if (GetStatus(Blanking) == 1)
                BlankPending = true;
            Status.CopyTo(statusCache, 0);
        }
        Video[0] = FVideoMode;
        if (!Video.AsSpan().SequenceEqual(videoCache))
        {
            UpdateVideo();
            Video.CopyTo(videoCache, 0);
        }
        ConvertType12ToAudio();
        if (!Audio.AsSpan().SequenceEqual(audioCache))
        {
            UpdateAudio();
            Audio.CopyTo(audioCache, 0);
            var activator = BitConverter.ToInt32(GetProperty("System", "Activator", 4));
            if (activator == 1 && Type12 == 2)
            {
                FVideoMode = 0;
                UpdateVideo();
            }
        }
    }

    /// <summary>
    /// 0x42033f0 KeyToCommand (debug "COOOOOOOOM2"; key event +0x98 of the PC devices of PcPc and PcTv): key code
    /// as operating command to itself, data {2, own name number, value, 0}.
    /// </summary>
    protected void KeyToCommand(byte code)
    {
        Beoutils.DWriteLn("COOOOOOOOM2");
        var (command, value) = KeyCommand(code);
        var data = Ints(2, Client.Id, value, 0);
        Client.Send(Client.Id, Ipc.NameId(command), data);
    }

    /// <summary>Mapping of <see cref="KeyToCommand"/>: key code → (command, value). Name not confirmed in the original.</summary>
    public static (string Command, int Value) KeyCommand(byte code) => code switch
    {
        <= 0x09 => ("Digit", code),
        0x1E => ("StepUp", code),
        0x1F => ("StepDown", code),
        (byte)Beo4Key.Rewind => ("Rewind", code),
        (byte)Beo4Key.Wind => ("Wind", code),
        (byte)Beo4Key.Play => ("Play", code),
        (byte)Beo4Key.Stop => ("Stop", code),
        0x5C => ("Menu", code),
        (byte)Beo4Key.Exit => ("Exit", code),
        >= 0xC0 and <= 0xC9 => ("ShiftDigit", code - 0xC0),
        (byte)Beo4Key.Yellow => ("ControlYellow", code),
        (byte)Beo4Key.Green => ("ControlGreen", code),
        (byte)Beo4Key.Blue => ("ControlBlue", code),
        (byte)Beo4Key.Red => ("ControlRed", code),
        _ => ("SourceControl", code),
    };

    /// <summary>0x4203854 (name not confirmed in the original): "Sound" (1 byte) to Video.</summary>
    protected void SoundToVideo(byte value) => SendTo("Video", "Sound", [value]);

    /// <summary>VMT +0xB8, 0x42038bc "UpdateVideo": "Open"/"Close" to Video, depending on FVideoMode.</summary>
    protected override void UpdateVideo()
    {
        Beoutils.DWriteLn("UpdateVideo");
        if (FVideoMode == 0)
        {
            SendTo("Video", "Close", []);
            base.UpdateVideo();
        }
        else if (!Admin.MLsystem.IsConf1or6WithoutOptionsProgramming() && Admin.CentralSources.GetActivator() == 0
                 && Admin.CentralSources.GetActiveSource() != 0 && FVideoMode == 1)
        {
            SendTo("Video", "Open", Ints(FVideoMode));
        }
        else
        {
            SendTo("Video", "Open", Ints(FVideoMode, OpenKind));
            base.UpdateVideo();
        }
    }

    /// <summary>0x4203a38 "ConvertType12ToAudio": audio record from Type12.</summary>
    protected void ConvertType12ToAudio()
    {
        Beoutils.DWriteLn("ConvertType12ToAudio");
        switch (Type12)
        {
            case -1:
                Beoutils.DWriteLn("Default audio type");
                Audio[0] = 1;
                Audio[1] = 1;
                break;
            case 1:
                Beoutils.DWriteLn("ConvertType12ToAudio type 1");
                Audio[0] = 1;
                Audio[1] = 0;
                break;
            case 2:
                Beoutils.DWriteLn("ConvertType12ToAudio type 2");
                Audio[0] = 0;
                Audio[1] = 1;
                break;
            case 3:
                if (!AudioTypeByIpc)
                    break;
                AudioTypeByIpc = false;
                ToggleAudioType();
                break;
        }
    }

    /// <summary>
    /// Switch type 1 ↔ type 2 (part of 0x4203a38, likewise in TMlTv/TMlSat +0xF4): SoundSw 4 or 1, report audio.
    /// Name not confirmed in the original.
    /// </summary>
    protected void ToggleAudioType()
    {
        audioCompare[0] = 1;
        if (Audio[0] == audioCompare[0] && Audio[1] == audioCompare[1])
        {
            Audio[0] = 0;
            Audio[1] = 1;
            Admin.Invoke(() => Admin.BOaudio.SetSoundSwSource((byte)SoundSwSource.MasterLink));
            UpdateAudio();
            Audio.CopyTo(audioCache, 0);
            Beoutils.DWriteLn("skift til TYPE 2000");
        }
        else
        {
            Audio[0] = 1;
            Audio[1] = 0;
            Admin.Invoke(() => Admin.BOaudio.SetSoundSwSource((byte)SoundSwSource.PcInput));
            UpdateAudio();
            Audio.CopyTo(audioCache, 0);
            Beoutils.DWriteLn("skift til TYPE 1000");
        }
    }

    /// <summary>
    /// 0x4203cfc (name not confirmed in the original): set blanking, "PictureBlank" to Video; with duration (≠ −1) and blanked
    /// start the blank timer, otherwise stop it.
    /// </summary>
    protected void PictureBlank(bool blank, int milliseconds)
    {
        SetStatus(Blanking, blank ? 1 : 0);
        SendTo("Video", "PictureBlank", Ints(blank ? 1 : 0));
        if (milliseconds != -1 && blank)
        {
            Beoutils.DWriteLn("FBlankTimer Start");
            blankTimer.Interval = milliseconds;
            blankTimer.Enabled = true;
        }
        else
        {
            blankTimer.Enabled = false;
        }
    }

    /// <summary>0x4203dd0 "BlankTimerEvent": picture back on; property "ListenIn" of System = 0 (OnDummy).</summary>
    private void BlankTimerEvent()
    {
        Beoutils.DWriteLn("BlankTimerEvent");
        blankTimer.Enabled = false;
        SetStatus(Blanking, 0);
        SendTo("Video", "PictureBlank", Ints(0));
        BlankActive = false;
        SetPropNotify(Ipc.NameId("System"), Ipc.NameId("ListenIn"), Ipc.NameId("OnDummy"), Ints(0));
    }

    /// <summary>Stop the blank timer (for PcPc/PcTv). Name not confirmed in the original.</summary>
    protected void StopBlankTimer() => blankTimer.Enabled = false;

    /// <summary>
    /// 0x4203ef8 "Reactivate" (second registration; never reachable via IPC because TIpcSource registers "Reactivate" first).
    /// </summary>
    private void Reactivate(TBeoIpcMessage message)
    {
        Log(message);
        Beoutils.DWriteLn($"{GetType().Name}.Reactivate");
        var context = FVideoMode == 0 ? 0 : 2;
        if (Active == 0)
            return;
        if (IsVideoSource() == 1)
            Admin.BOaudio.VideoSourceSelected();
        Beoutils.DWriteLn("IrReOpen");
        SendTo("Video", "Open", Ints(FVideoMode, context));
        PictureBlank(false, -1);
        ApplyType12();
    }

    /// <summary>
    /// 0x42040e0 (name not confirmed in the original; +0xF4 of Dvd, Sat, Tv, Vtape, Vtape2): with MixSound = 1 and Type12 = 2
    /// after 1 s sound to Video off and SoundSw 3.
    /// </summary>
    protected void ApplyMixSound()
    {
        if (MixSound != 1 || Type12 != 2)
            return;
        Thread.Sleep(1000);
        SoundToVideo(0);
        Admin.Invoke(() => Admin.BOaudio.SetSoundSwSource((byte)SoundSwSource.Mix));
    }
}

/// <summary>
/// Common device slots of the eleven ML sources (in the original built identically in each class; here as helpers that
/// each class calls in its slots). Rebuild-specific.
/// </summary>
internal static class MlDevice
{
    /// <summary>+0xD4: G+0x66 &amp; 0x7F. Assumption: device missing (SystemConfiguration 2) → 0 instead of access violation.</summary>
    public static int Active(TMLgenericDevice? g) => g is { Active: true } ? 1 : 0;

    /// <summary>+0xCC: 0x41d8064 &amp; 0xFF.</summary>
    public static int Type12Bits(TMLgenericDevice? g) => g?.GetLinkBits() ?? 0;

    /// <summary>Pos(x): 0xFF → −1.</summary>
    public static int Pos(byte value) => value == 0xFF ? -1 : value;

    /// <summary>+0xE4 SetDeviceActive: 0 → HardStandby(1, 1, 1), otherwise Activate(3).</summary>
    public static void SetActive(TMLserverAdmin admin, TMLgenericDevice? g, int value)
    {
        if (g is null)
            return;
        if (value == 0)
            admin.Invoke(() => g.HardStandby(1, 1, 1));
        else
            admin.Invoke(() => g.Activate(3));
    }

    /// <summary>+0xE8: type a number (0x41d7ff4).</summary>
    public static void Number(TMLserverAdmin admin, TMLgenericDevice? g, int value)
    {
        if (g is not null)
            admin.Invoke(() => g.SendNumber((byte)value));
    }

    /// <summary>+0xF4: 0x41d807c SetType12.</summary>
    public static void SetType12(TMLserverAdmin admin, TMLgenericDevice? g, int mode)
    {
        if (g is not null)
            admin.Invoke(() => g.SetType12((byte)mode));
    }

    /// <summary>MediaPosition (Cd, Dvd): word G+0x5E, 0xFFFF or 0 → −1.</summary>
    public static int Media(ushort value) => value is 0xFFFF or 0 ? -1 : value;
}
