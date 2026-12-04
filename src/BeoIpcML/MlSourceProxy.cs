using Microsoft.Win32;
using MLsrv;

namespace BeoIpcML;

/// <summary>
/// Original: unit MlSourceProxy, class TMlSourceProxy (TIpcSourceProxy, VMT 0x41f3fc0, size 0x2B0) – proxy of a
/// PC source that is connected to a PC device of the Master Link. Not created itself; the device slots
/// (V+0xac … V+0xf0, V+0x108) are abstract here and filled in the subclasses. The subclasses connect the device in
/// the constructor: event +0x270 = device method +0x80, device +0x90 → <see cref="DeviceStatusChange"/>,
/// device +0x98 → <see cref="DeviceIRCommand"/>.
/// Rebuild: the devices run in the box thread. The proxy calls device methods via <see cref="DeviceInvoke"/>; the
/// device events raised meanwhile run right afterwards in the thread of the message loop – in the original they run
/// nested in the device call, i.e. also before the caller's next step (e.g. IpcOnBeforeClose only sets the
/// state afterwards). Events the box raises on its own are queued with <c>post</c>.
/// </summary>
public abstract class TMlSourceProxy : TIpcSourceProxy
{
    private readonly Action<Action> post;
    private readonly TBeoTimer postponeTimer;   // +0x220 (postponement of closing, 3 s)
    private bool keyHeld;                       // +0x224 key held (Continue/Release pending)
    private int lastCommand;                    // +0x228 name number of the last operating command
    private int lastSender;                     // +0x22c
    private int lastSource;                     // +0x230
    private bool lastCommandValid;              // +0x234
    private readonly int systemConfiguration;   // +0x23c (own registry read)
    private byte state;                         // +0x298: 0 SUSPEND, 1 LOCALLYSELECTED, 2 DISTRIBUTING, 3 both
    private bool positionDigitsSent;            // +0x299
    private readonly TTimer releaseTimer;       // +0x29c (325 ms)
    private readonly TTimer continueTimer;      // +0x2a0 (150 ms)
    private int pendingPosition;                // +0x2a4
    private bool positionPending;               // +0x2a8
    private int lastTarget;                     // +0x2ac target of the last operating command

    /// <summary>
    /// Constructor V+0x2c, 0x41f410c: TIpcSourceProxy.Create, commands OnBeforeOpen (+0x100) and OnBeforeClose (+0x104),
    /// ten event fields +0x240 … +0x288 to empty methods (0x41f71e4/e8/ec; only +0x270 is used, see
    /// <see cref="DeviceEvent80"/>), +0x299 = +0x2a8 = 0, +0x220 TBeoTimer, +0x29c/+0x2a0 TTimer off, +0x298 = 0,
    /// +0x23c = registry "SystemConfiguration" (HKCU Beolink PC, missing → write 3, 0x41c7db4).
    /// </summary>
    protected TMlSourceProxy(TBeoIpc ipc, TMLserverAdmin admin, Action<Action> post)
        : base(ipc)
    {
        Admin = admin;
        this.post = post;
        AddCommand("OnBeforeOpen", IpcOnBeforeOpen);
        AddCommand("OnBeforeClose", IpcOnBeforeClose);
        postponeTimer = new TBeoTimer(post);
        releaseTimer = new TTimer { Enabled = false };
        releaseTimer.Interval = 325;
        releaseTimer.OnTimer = () => post(ReleaseTimerEvent);
        continueTimer = new TTimer { Enabled = false };
        continueTimer.Interval = 150;
        continueTimer.OnTimer = () => post(ContinueTimerEvent);
        state = 0;
        // Assumption: if the key cannot be opened, the field stays 0 in the original; Beoutils then returns the default.
        systemConfiguration = Beoutils.RegReadInteger(Registry.CurrentUser, Beoutils.BeolinkPC, "SystemConfiguration", 3);
    }

    protected TMLserverAdmin Admin { get; }

    // Rebuild: collection list of the device events during a DeviceInvoke (shared by all proxies, like the single
    // thread of the original); null outside.
    private static readonly object pendingLock = new();
    private static List<Action>? pending;

    /// <summary>
    /// Execute a device method in the box thread (rebuild, see class header): waits like <see cref="AdminThread.Invoke"/>
    /// and then executes the proxies' device events raised meanwhile, in their order.
    /// </summary>
    protected void DeviceInvoke(Action action)
    {
        var list = new List<Action>();
        List<Action>? outer;
        lock (pendingLock)
        {
            outer = pending;
            pending = list;
        }
        try
        {
            Admin.Invoke(action);
        }
        finally
        {
            lock (pendingLock)
                pending = outer;
        }
        foreach (var e in list)
            e();
    }

    // Device event from the box thread: collect during a DeviceInvoke, otherwise queue.
    private void DeviceEvent(Action action)
    {
        lock (pendingLock)
        {
            if (pending is { } list)
            {
                list.Add(action);
                return;
            }
        }
        Post(action);
    }

    /// <summary>Put an action into the thread of the message loop (rebuild, like TMlSource.Post).</summary>
    protected void Post(Action action) => post(action);

    /// <summary>+0x238: admin field +0x80 ("BeoLinkMediaEnabled") &gt; 0; activate "async" (subclass constructor).</summary>
    protected bool AsyncActivate { get; private set; }

    /// <summary>+0x239: copy of TBOaudio +0x77 (subclass constructor; not read in these units).</summary>
    protected bool AudioVersion { get; private set; }

    /// <summary>Event +0x270 (name not confirmed in the original): device method +0x80 of the own PC device ("Deblank").</summary>
    protected Action? DeviceEvent80 { get; private set; }

    /// <summary>
    /// Common part of the subclass constructors (repeated in each constructor in the original; rebuild-specific
    /// consolidation): +0x270 = device.+0x80, device +0x90 → 0x41f48d8, device +0x98 → 0x41f678c, +0x238 = Admin+0x80 &gt; 0,
    /// +0x239 = Audio+0x77. A missing device leads to an exception as in the original (access via nil).
    /// </summary>
    protected void ConnectDevice(TPCgenericDevice device)
    {
        DeviceEvent80 = () => DeviceInvoke(device.Deblank);
        device.OnStatus += _ => DeviceEvent(DeviceStatusChange);
        device.OnKey += (_, a, cmd, c, d) => DeviceEvent(() => DeviceIRCommand(a, cmd, c, d));
        AsyncActivate = Admin.BeoLinkMediaEnabled > 0;
        AudioVersion = Admin.BOaudio.Version;
    }

    /// <summary>Set state +0x298 to 0 (SUSPEND) (TPcNavigatorProxy V+0xd8). Rebuild-specific access.</summary>
    protected void ResetState() => state = 0;

    // ---- Device slots (abstract in the original: @AbstractError) ----

    /// <summary>V+0xac (name not confirmed in the original): device present.</summary>
    public abstract int DeviceExists();

    /// <summary>V+0xb0 DeviceActive.</summary>
    public abstract int DeviceActive();

    /// <summary>V+0xb4 DeviceACTIVATOR: device+0x47 (TSystem reads it).</summary>
    public abstract int DeviceActivator();

    /// <summary>V+0xb8 DeviceLocallySelected.</summary>
    public abstract int DeviceLocallySelected();

    /// <summary>V+0xbc DeviceDistributing (TSystem reads it).</summary>
    public abstract int DeviceDistributing();

    /// <summary>V+0xc0 (name not confirmed in the original): 1 → call V+0xe0 after local selection.</summary>
    protected abstract int AfterLocalSelectWanted();

    /// <summary>V+0xc4 DevicePosition.</summary>
    public abstract int DevicePosition();

    /// <summary>V+0xc8 (name not confirmed in the original): empty everywhere, not called in these units.</summary>
    protected abstract void Slot0C8();

    /// <summary>V+0xcc SetDeviceActive.</summary>
    protected abstract void SetDeviceActive(int value);

    /// <summary>V+0xd0 (name not confirmed in the original): device method +0x80 ("Deblank").</summary>
    protected abstract void DeviceDeblank();

    /// <summary>V+0xd4 (name not confirmed in the original): position to the device (0x41da9d4); not called in these units.</summary>
    protected abstract void SetDevicePosition(byte value);

    /// <summary>V+0xd8 (name not confirmed in the original): set or clear local selection on the PC device.</summary>
    protected abstract void SetDeviceLocallySelected(int value);

    /// <summary>V+0xdc SetDeviceDistributing; not called in these units.</summary>
    protected abstract void SetDeviceDistributing(int value);

    /// <summary>V+0xe0 (name not confirmed in the original): empty everywhere.</summary>
    protected abstract void AfterLocalSelect();

    /// <summary>V+0xe4 DeviceAudioVideoIdent.</summary>
    public abstract int DeviceAudioVideoIdent();

    /// <summary>V+0xe8 (name not confirmed in the original): video ident.</summary>
    public abstract int DeviceVideoIdent();

    /// <summary>V+0xec GetDeviceSignalWanted.</summary>
    public abstract int GetDeviceSignalWanted();

    /// <summary>V+0xf0 (name not confirmed in the original): not called in these units.</summary>
    public abstract int Slot0F0();

    /// <summary>V+0x108 (name not confirmed in the original): "Activated from VM" (0xC0 = from the video master).</summary>
    protected abstract int ActivatedFromVM();

    // ---- Commands ----

    /// <summary>
    /// V+0x100, 0x41f4340 "IpcOnBeforeOpen": from 0x21 bytes, +0x1D = 1, source (+0) = target, activator (+4) not 3 … 7 and
    /// target active → select locally (V+0xd8(1)), then event +0x270 (Deblank).
    /// </summary>
    protected virtual void IpcOnBeforeOpen(TBeoIpcMessage message)
    {
        Log(message);
        Beoutils.DWriteLn("IpcOnBeforeOpen:");
        var d = message.Data;
        if (d.Length < 0x21 || BitConverter.ToInt32(d, 0x1D) != 1 || BitConverter.ToInt32(d, 0) != GetTargetId()
            || (uint)(BitConverter.ToInt32(d, 4) - 3) < 5 || !TargetIsActive())
            return;
        Beoutils.DWriteLn("IpcOnBeforeOpen: LocallySelected !!");
        SetDeviceLocallySelected(1);
        DeviceEvent80?.Invoke();
    }

    /// <summary>
    /// V+0x104, 0x41f43fc "IpcOnBeforeClose": from 0x10 bytes, source (+0) = target, no successor (+8 = 0) → deselect
    /// device (V+0xcc(0)), state 2 (distributing) or 0, clear local selection (V+0xd8(0)).
    /// </summary>
    protected virtual void IpcOnBeforeClose(TBeoIpcMessage message)
    {
        Log(message);
        Beoutils.DWriteLn("IpcOnBeforeClose");
        var d = message.Data;
        if (d.Length < 0x10 || BitConverter.ToInt32(d, 0) != GetTargetId() || BitConverter.ToInt32(d, 8) != 0)
            return;
        if (DeviceDistributing() != 0)
        {
            Beoutils.DWriteLn("IpcOnBeforeClose SECTION 21");
            SetDeviceActive(0);
            state = 2;
            SetDeviceLocallySelected(0);
        }
        else
        {
            Beoutils.DWriteLn("IpcOnBeforeClose SECTION 22");
            SetDeviceActive(0);
            state = 0;
            SetDeviceLocallySelected(0);
        }
    }

    /// <summary>
    /// V+0x78, 0x41f71f0 "OnOpen": TIpcSourceProxy.OnOpen; for N.MUSIC/N.RADIO with pending position (+0x2a8) only
    /// a log entry per digit – the digit function is switched off in the original, nothing is sent.
    /// </summary>
    protected override void IpcOnOpen(TBeoIpcMessage message)
    {
        base.IpcOnOpen(message);
        var target = GetTargetId();
        if ((target != Ipc.NameId("PcNetMusic") && target != Ipc.NameId("PcNetRadio")) || !positionPending)
            return;
        positionPending = false;
        foreach (var c in pendingPosition.ToString())
        {
            var digit = c - '0';
            Beoutils.DWriteLn(Ipc.ClientExists(GetTargetId()) ? "EKSISTERE" : "EKSISTERE IKKE!!!");
            Beoutils.DWriteLn("59430 - nu sendes digit: " + digit);
            Beoutils.DWriteLn("Source= " + GetTargetId());
            Beoutils.DWriteLn("ipcPvNetMusic= " + Ipc.NameId("PcNetMusic"));
            Beoutils.DWriteLn("But the extra-digit function has been disabled!");
        }
    }

    /// <summary>
    /// V+0x44, 0x41f44fc "DoOpen" (entirely in try/except): target active and state 0 → "ShutDown" to Video, read
    /// "SourceOpen" of the target; sender (+0) not 3 … 6 and +0x238 off → in SystemConfiguration 5/7 only select locally,
    /// otherwise state 1, select locally and with active device event +0x270 (Deblank). Then TIpcSourceProxy.DoOpen.
    /// </summary>
    protected override void DoOpen()
    {
        try
        {
            Beoutils.OutputDebugString("DoOpen_1");
            if (TargetIsActive() && state == 0)
            {
                Beoutils.DWriteLn("DoOpen 2");
                Client.Send(Ipc.NameId("Video"), Ipc.NameId("ShutDown"), []);
                Beoutils.OutputDebugString("DoOpen_2");
                var so = new byte[0x19];
                GetProp(GetTargetId(), Ipc.NameId("SourceOpen"), so);
                var sender = BitConverter.ToInt32(so, 0);
                Beoutils.OutputDebugString("TMlSourceProxy.DoOpen - Contents.Sender value: " + sender);
                Beoutils.OutputDebugString("Look in BeoBlayerIpc for actual value!...!");
                Beoutils.OutputDebugString("DoOpen_a");
                if ((uint)(sender - 3) >= 4)
                {
                    Beoutils.OutputDebugString("DoOpen_b");
                    if (!AsyncActivate)
                    {
                        Beoutils.OutputDebugString("DoOpen_c");
                        if (systemConfiguration is 5 or 7)
                        {
                            SetDeviceLocallySelected(1);
                            Beoutils.OutputDebugString("DoOpen_d");
                        }
                        else
                        {
                            Beoutils.DWriteLn($"{GetType().Name}.DoOpen: ATTENTION!!!!: LocallySelected. Sender: {sender}");
                            state = 1;
                            SetDeviceLocallySelected(1);
                            Beoutils.OutputDebugString("DoOpen_e");
                            if (DeviceActive() != 0)
                                DeviceEvent80?.Invoke();
                        }
                    }
                }
            }
            base.DoOpen();
        }
        catch (Exception)
        {
            Beoutils.DWriteLn("except!");
        }
    }

    // ---- State machine of the device ----

    /// <summary>
    /// 0x41f48d8 "DeviceStatusChange" (device event +0x90): advance state +0x298 according to locally selected (L, V+0xb8)
    /// and distributing (D, V+0xbc). The conditions of a state are checked one after another, each with freshly read L/D;
    /// several can apply in the same call.
    /// </summary>
    public void DeviceStatusChange()
    {
        Beoutils.DWriteLn($"DeviceStatusChange DeviceActive:{DeviceActive()} DeviceLocallySelected:{DeviceLocallySelected()} DeviceDistributing:{DeviceDistributing()}");
        Beoutils.OutputDebugString(state switch
        {
            0 => "Vi er i SUSPEND",
            2 => "Vi er i DISTRIBUTING",
            1 => "Vi er i LOCALLYSELECTED",
            3 => "Vi er i LOCALLYSELECTED_AND_DISTRIBUTING",
            _ => "Vi er noget andet - ikke defineret!",
        });
        bool Is(int l, int d) => DeviceLocallySelected() == l && DeviceDistributing() == d;
        switch (state)
        {
            case 0:
                if (Is(1, 0))
                {
                    Beoutils.OutputDebugString("KLU: Så har vi indvalgt lokalt - kun lokalt");
                    PublishLocallySelected(1);
                    ActivateSourceInTobler(true);
                    DeviceDeblank();
                    state = 1;
                    if (AfterLocalSelectWanted() == 1)
                        AfterLocalSelect();
                }
                if (Is(0, 1))
                {
                    Beoutils.OutputDebugString("KLU: Så distribuerer vi - kun distribution");
                    ActivateSourceInTobler(true);
                    SetDistributingPropertyInSystemNode(true);
                    DeviceDeblank();
                    state = 2;
                    var p = DevicePosition();
                    if (p > 0 && p < 0xFF && !positionDigitsSent)
                    {
                        pendingPosition = DevicePosition();
                        positionPending = true;
                        positionDigitsSent = true;
                    }
                }
                if (Is(1, 1))
                {
                    Beoutils.OutputDebugString("KLU: Så har vi indvalgt lokalt og Distribuerende på samme tid");
                    ActivateSourceInTobler(true);
                    SetDistributingPropertyInSystemNode(true);
                    DeviceDeblank();
                    state = 2;
                }
                if (Is(0, 0))
                {
                    Beoutils.OutputDebugString("KLU: Suspend");
                    state = 0;
                }
                break;
            case 1:
                if (Is(0, 0))
                {
                    Beoutils.OutputDebugString("KLU: Vi spillede lokalt - går nu i Standby");
                    PublishLocallySelected(0);
                    ActivateSourceInTobler(false);
                    state = 0;
                }
                if (Is(1, 1))
                {
                    Beoutils.OutputDebugString("KLU: Vi spillede lokalt - skal nu også distribuere");
                    SetDistributingPropertyInSystemNode(true);
                    if (DeviceActivator() == 2)
                    {
                        ActivateSourceInTobler(true);
                        Beoutils.DWriteLn("Activator=cDevActTimer. We ActivateSourceInTobler(True), 84075-2  ");
                    }
                    state = 3;
                }
                if (Is(0, 0))
                {
                    Beoutils.OutputDebugString("KLU: Suspend");
                    state = 0;
                }
                break;
            case 2:
                if (Is(0, 0))
                {
                    Beoutils.OutputDebugString("KLU: Vi distribuerede - går nu i Standby");
                    SetDistributingPropertyInSystemNode(false);
                    ActivateSourceInTobler(false);
                    state = 0;
                    positionDigitsSent = false;
                }
                if (Is(1, 1))
                {
                    Beoutils.OutputDebugString("KLU: Vi distribuerer - skal nu også spille lokalt");
                    PublishLocallySelected(1);
                    state = 3;
                    DeviceDeblank();
                }
                if (Is(0, 0))
                {
                    Beoutils.OutputDebugString("KLU: Suspend");
                    state = 0;
                }
                if (Is(1, 1))
                {
                    Beoutils.OutputDebugString("KLU: Vi distribuerer - skal nu også spille lokalt");
                    SendPositionDigits();
                }
                break;
            case 3:
                if (Is(0, 1))
                {
                    Beoutils.OutputDebugString("KLU: Vi spiller lokalt & distribuerer men skifter til kun at distribuere");
                    PublishLocallySelected(0);
                    state = 2;
                }
                if (Is(1, 0))
                {
                    Beoutils.OutputDebugString("KLU: Vi spiller lokalt & distribuerer men skifter til kun at spille lokalt");
                    state = 1;
                    SetDistributingPropertyInSystemNode(false);
                    DeviceDeblank();
                    positionDigitsSent = false;
                }
                if (Is(0, 0))
                {
                    Beoutils.DWriteLn("KLU: Suspend");
                    state = 0;
                }
                if (Is(1, 1))
                {
                    Beoutils.OutputDebugString("KLU: Suspend");
                    SendPositionDigits();
                }
                break;
        }
    }

    // Part of 0x41f48d8 (inline): position 1 … 254 not yet sent → per digit "Digit" {2, target, digit, 0} to the
    // target (byte +0xC is stack content in the original; Assumption 0).
    private void SendPositionDigits()
    {
        var p = DevicePosition();
        if (p <= 0 || p >= 0xFF || positionDigitsSent)
            return;
        Beoutils.DWriteLn($"DevicePosition {DevicePosition()}");
        foreach (var c in DevicePosition().ToString())
        {
            var digit = c - '0';
            var target = GetTargetId();
            Client.Send(target, Ipc.NameId("Digit"), Ints(2, target, digit, 0));
            Beoutils.DWriteLn($"Now Sending {digit}");
        }
        positionDigitsSent = true;
    }

    /// <summary>
    /// 0x41f780c (name not confirmed in the original): set property "LocallySelected" of the target and OnLocallySelected to all (0x41ef08c).
    /// </summary>
    protected void PublishLocallySelected(int value) =>
        SetPropNotify(GetTargetId(), Ipc.NameId("LocallySelected"), Ipc.NameId("OnLocallySelected"), Ints(value));

    /// <summary>
    /// V+0xfc, 0x41f538c "SetDistributingPropertyInSystemNode": under IPC lock (5000 ms) set property "Distributing"
    /// of "System" and OnDistributing to all.
    /// </summary>
    public virtual void SetDistributingPropertyInSystemNode(bool value)
    {
        if (!Ipc.Lock(5000))
            return;
        try
        {
            SetPropNotify(Ipc.NameId("System"), Ipc.NameId("Distributing"), Ipc.NameId("OnDistributing"), Ints(value ? 1 : 0));
        }
        finally
        {
            Ipc.Unlock();
        }
    }

    // ---- Activate source in SourceControl ("Tobler") ----

    /// <summary>
    /// V+0xf8, 0x41f5478 "ActivateSourceInTobler": build record R (0x25 bytes: +0 source, +4 active, +8 sender, +0xC audio,
    /// +0x10 video, +0x14 previous source, +0x18 byte, +0x19 int, +0x1D position, +0x21 "from VM") and send it as
    /// "Activate" to "SourceControl". Closing of N.MUSIC/N.RADIO or of the navigator is delayed via the
    /// postponement timer (+0x220, 3 s); with +0x238 ("async") only asynchronously or "Reactivate".
    /// </summary>
    public virtual void ActivateSourceInTobler(bool activate)
    {
        Beoutils.DWriteLn("ActivateSourceInTobler");
        Beoutils.DWriteLn("DeviceAudioVideoIdent: " + DeviceAudioVideoIdent());
        var r = new byte[0x25];
        Set(r, 0x00, GetTargetId());
        Beoutils.DWriteLn("ActivateSourceInTobler 1");
        Set(r, 0x14, 0);
        Set(r, 0x04, activate ? 1 : 0);
        if (activate)
        {
            Set(r, 0x1D, DevicePosition());
            // V+0x108 is called several times as in the original (for N.MUSIC/N.RADIO reading it clears device+0x61).
            if (ActivatedFromVM() == (byte)MlNode.Vm)
            {
                Beoutils.DWriteLn("Activated from VM: " + ActivatedFromVM());
                Set(r, 0x21, 1);
            }
            else
            {
                Beoutils.DWriteLn("Activated NOT from VM: " + ActivatedFromVM());
                Set(r, 0x21, -1);
            }
        }
        else
            Set(r, 0x1D, -1);

        if (string.Compare(GetTargetName(), "PcNavigator", StringComparison.OrdinalIgnoreCase) == 0)
        {
            if (activate)
            {
                if (postponeTimer.Contains(PostponeTimer))
                    postponeTimer.Remove(PostponeTimer);
                Beoutils.DWriteLn("Postpone: Stop the postpone timer and let N-ra/N-mu continue. Nav is active!");
            }
            if (DeviceLocallySelected() != 0)
            {
                Set(r, 0x08, 2);
                Beoutils.OutputDebugString("IpcSenderRemoteControl");
            }
            else
            {
                Set(r, 0x08, DeviceAudioVideoIdent() switch
                {
                    0 => 3,
                    1 => 4,
                    2 => 5,
                    3 => 6,
                    _ => 3,
                });
            }
            Set(r, 0x0C, DeviceAudioVideoIdent() is 2 or 1 ? 3 : -1);
            Set(r, 0x10, DeviceAudioVideoIdent() is 2 or 3 ? DeviceVideoIdent() : 4);
            Set(r, 0x19, 0);
            r[0x18] = (byte)GetDeviceSignalWanted();
            if (!activate)
            {
                if (PropInt("PcNetMusic", "Active") == 1 || PropInt("PcNetRadio", "Active") == 1)
                {
                    ArmPostponeTimer(r);
                    Beoutils.DWriteLn("Postpone: We have now armed the closing TIMER that postpone closing");
                    return;
                }
            }
            if (activate && postponeTimer.Contains(PostponeTimer))
            {
                postponeTimer.Remove(PostponeTimer);
                Beoutils.DWriteLn("Postpone: Stop the postpone timer Super Duper...!");
            }
        }
        else
        {
            if (!activate)
                Set(r, 0x14, Get(r, 0x00));
            Set(r, 0x08, 3);
            var t = new byte[0x19];
            if (Ipc.ClientExists(Get(r, 0x00)))
                GetProp(Get(r, 0x00), Ipc.NameId("SourceOpen"), t);
            else if (Ipc.ClientExists(Ipc.NameId("PcNavigator")))
            {
                if (PropInt("PcNavigator", "Active") == 1)
                    GetProp(Ipc.NameId("PcNavigator"), Ipc.NameId("AudioVideoChanged"), t);
                else
                {
                    Set(t, 4, 0);
                    Set(t, 8, 0);
                }
            }
            else
            {
                Set(t, 4, 0);
                Set(t, 8, 0);
            }
            Set(r, 0x0C, Get(t, 4));
            Set(r, 0x10, Get(t, 8));
        }

        if (AsyncActivate && activate)
        {
            Beoutils.DWriteLn("ActivateSourceInTobler Async start");
            var target = Ipc.NameId(GetTargetName());
            if (PropInt(GetTargetName(), "Active") == 1)
            {
                var so = new byte[0x19];
                GetProp(target, Ipc.NameId("SourceOpen"), so);
                var data = new byte[0x1D];
                so.AsSpan(0, 0x19).CopyTo(data.AsSpan(4));
                Set(data, 0, 1);
                Set(data, 4, 3);
                Client.Send(target, Ipc.NameId("Reactivate"), data);
                Client.Send(Ipc.NameId("System"), Ipc.NameId("DeBlank"), Ints(1));
            }
            else
            {
                Beoutils.OutputDebugString($"*** Generating ipcActivateA with Sender={Get(r, 0x08)}, Position={Get(r, 0x1D)} ***");
                Set(r, 0x08, SenderFromActivator(DeviceActivator()));
                Client.Send(Ipc.NameId("SourceControl"), Ipc.NameId("Activate"), r);
            }
            Beoutils.DWriteLn("ActivateSourceInTobler Async end");
            return;
        }

        Beoutils.DWriteLn("ActivateSourceInTobler 6");
        Beoutils.OutputDebugString("DeviceACTIVATOR= " + DeviceActivator());
        Set(r, 0x08, SenderFromActivator(DeviceActivator()));
        var nav = PropInt("PcNavigator", "Active");
        Beoutils.OutputDebugString(nav == 1 ? "NavigatorActive.Active = ipcTrue!!!" : "NavigatorActive.Active = ipcFalse!!!");
        if (systemConfiguration == 5 && nav == 1)
        {
            var m5 = PropInt("PcNetMusic", "Active");
            var r5 = PropInt("PcNetRadio", "Active");
            if ((Ipc.NameId("PcNetMusic") == Get(r, 0x00) && m5 == 1) || (Ipc.NameId("PcNetRadio") == Get(r, 0x00) && r5 == 1))
            {
                Beoutils.DWriteLn("*********** Special Case***********");
                Beoutils.DWriteLn("N-Ra/N-Mu is NOT closed because it must continue in the Navigator and we do not have a source change");
                return;
            }
        }
        var music = PropInt("PcNetMusic", "Active");
        var radio = PropInt("PcNetRadio", "Active");
        if (string.Compare(GetTargetName(), "PcNetMusic", StringComparison.OrdinalIgnoreCase) == 0 && radio == 1
            && DeviceDistributing() == 0 && !activate)
        {
            Beoutils.DWriteLn("Løsning af 82259");
            return;
        }
        if (string.Compare(GetTargetName(), "PcNetRadio", StringComparison.OrdinalIgnoreCase) == 0 && music == 1
            && DeviceDistributing() == 0 && !activate)
        {
            Beoutils.DWriteLn("Løsning af 82259");
            return;
        }
        if (!activate && (Ipc.NameId("PcNetMusic") == Get(r, 0x00) || Ipc.NameId("PcNetRadio") == Get(r, 0x00)))
        {
            Beoutils.DWriteLn("Postpone: Do not close N-ra/N-mu until we are sure that Nav is NOT activated!!");
            ArmPostponeTimer(r);
            return;
        }
        Beoutils.OutputDebugString($"*** Generating ipcActivateB with Sender={Get(r, 0x08)}, Position={Get(r, 0x1D)} ***");
        Client.Call(Ipc.NameId("SourceControl"), Ipc.NameId("Activate"), r, out _);
        Beoutils.DWriteLn("ActivateSourceInTobler 7");
    }

    // Part of 0x41f5478: remove running postponement, copy of R (GetMem 0x25) to 0x41f6460 in 3000 ms.
    private void ArmPostponeTimer(byte[] r)
    {
        if (postponeTimer.Contains(PostponeTimer))
            postponeTimer.Remove(PostponeTimer);
        postponeTimer.Add(null, r.Clone(), PostponeTimer, Environment.TickCount64 + 3000);
    }

    /// <summary>
    /// 0x41f6460 (name not confirmed in the original): postponement expired. Close records only: navigator always,
    /// N.MUSIC/N.RADIO only with inactive navigator → "Activate" synchronously to SourceControl.
    /// </summary>
    private void PostponeTimer(TBeoTimer sender, object? data, long due)
    {
        var r = (byte[])data!;
        var nav = PropInt("PcNavigator", "Active");
        if (Get(r, 0x04) != 0)
        {
            Beoutils.DWriteLn("Postpone: Should never happens!");
            return;
        }
        var source = Get(r, 0x00);
        if (Ipc.NameId("PcNavigator") == source)
            Beoutils.DWriteLn("Postpone: Nav-TIMER is now closing!");
        else if (Ipc.NameId("PcNetMusic") == source && nav == 0)
            Beoutils.DWriteLn("Postpone: N-mu TIMER is now closing!");
        else if (Ipc.NameId("PcNetRadio") == source && nav == 0)
            Beoutils.DWriteLn("Postpone: N-ra TIMER is now closing!");
        else
        {
            Beoutils.DWriteLn("Postpone: Timeout - no match of conditions - dont do anything");
            return;
        }
        Client.Call(Ipc.NameId("SourceControl"), Ipc.NameId("Activate"), r, out _);
    }

    /// <summary>0x41f76f4 (name not confirmed in the original): sender from the activator.</summary>
    private int SenderFromActivator(int activator) => SenderOf(activator, DeviceAudioVideoIdent);

    /// <summary>
    /// Computation of 0x41f76f4 (rebuild: as a function for tests): 1 → 2 (IR), 2 → 7 (timer), 3 → 0; otherwise AudioVideoIdent
    /// 2 → 5 (ipcSenderOnScreenAudioVideo), otherwise 3 (ipcSenderLink).
    /// </summary>
    public static int SenderOf(int activator, Func<int> audioVideoIdent)
    {
        switch (activator)
        {
            case 1:
                return 2;
            case 2:
                return 7;
            case 3:
                return 0;
        }
        if (audioVideoIdent() == 2)
        {
            Beoutils.DWriteLn("The activator is Unkown but AudioVideoIdent = AV --> sender = ipcSenderOnScreenAudioVideo ");
            return 5;
        }
        Beoutils.DWriteLn("The activator is Unkown AND AudioVideoIdent <> AV --> sender = ipcSenderLink ");
        return 3;
    }

    // ---- Operating commands ----

    /// <summary>
    /// 0x41f678c "DeviceIRCommand" (device event +0x98: A = 0 from ML telegram, 1 from IR; Cmd, C, D): update the
    /// state, sender from C (0 → 3, 1 → not set, 2 → 5, 3 → 6, otherwise 3), then V+0xf4 to the target.
    /// </summary>
    public void DeviceIRCommand(byte a, byte cmd, byte c, byte d)
    {
        Beoutils.DWriteLn("DeviceIRCommand");
        Beoutils.DWriteLn($"DeviceIRCommand DeviceActive:{DeviceActive()} DeviceLocallySelected:{DeviceLocallySelected()} DeviceDistributing:{DeviceDistributing()}");
        DeviceStatusChange();
        var sender = 0; // original: stack content for C = 1; Assumption 0
        switch (c)
        {
            case 0:
                sender = 3;
                break;
            case 1:
                Beoutils.OutputDebugString("DeviceIRCommand:AUDIO_ONLY");
                break;
            case 2:
                sender = 5;
                break;
            case 3:
                sender = 6;
                break;
            default:
                sender = 3;
                break;
        }
        SendIRCommand(GetTargetId(), a, cmd, Ints(sender, GetTargetId(), 0, 0), c, d);
    }

    /// <summary>Command name for an operating command in V+0xf4; "Continue"/"Release" for the special cases, null if unknown (rebuild, for tests).</summary>
    public static string? IrCommandName(byte cmd) => cmd switch
    {
        <= 0x09 => "Digit",
        0x1E => "StepUp",
        0x1F => "StepDown",
        0x20 => "Track",
        (byte)Beo4Key.Rewind => "Rewind",
        (byte)Beo4Key.Wind => "Wind",
        (byte)Beo4Key.Play => "Play",
        (byte)Beo4Key.Stop => "Stop",
        0x5C => "Menu",
        (byte)Beo4Key.Exit => "Exit",
        (byte)Beo4Key.Random => "Random",
        0xC3 => "Repeat",
        (byte)Beo4Key.Yellow => "ControlYellow",
        (byte)Beo4Key.Green => "ControlGreen",
        (byte)Beo4Key.Blue => "ControlBlue",
        (byte)Beo4Key.Red => "ControlRed",
        >= 0x70 and <= 0x73 or >= 0x75 and <= 0x79 => "Continue",
        0x7E => "Release",
        _ => null,
    };

    /// <summary>
    /// V+0xf4, 0x41f6a18 (name not confirmed in the original): operating command as IPC command to <paramref name="target"/>. Record S (16 bytes:
    /// sender, source, parameter, 0 press/1 hold/2 release); A ≠ 0 (IR) → sender 2. Hold (0x70 …) repeats the
    /// last command, release (0x7E) ends it; the timers +0x29c/+0x2a0 generate missing hold/release.
    /// </summary>
    protected virtual void SendIRCommand(int target, byte a, byte cmd, byte[] record, byte c, byte d)
    {
        var s = (byte[])record.Clone();
        if (a != 0)
            Set(s, 0, 2);
        Beoutils.OutputDebugString($"Generic format 0x{cmd:x2}\n");
        lastTarget = target;
        var name = IrCommandName(cmd);
        switch (name)
        {
            case null:
                Beoutils.OutputDebugString($"Unknown cmd (0x{cmd:x2})\n");
                break;
            case "Continue":
                if (a != 0)
                {
                    Set(s, 0x0C, 1);
                    Client.Send(target, lastCommand, s);
                    keyHeld = true;
                    releaseTimer.Enabled = false;
                    releaseTimer.Enabled = true;
                    Beoutils.OutputDebugString($"Continue cmd {Ipc.IdToName(lastCommand)} (0x{lastCommand:x2})\n");
                }
                else if (d == 2)
                {
                    Set(s, 0x0C, 1);
                    Client.Send(target, lastCommand, s);
                    keyHeld = true;
                    continueTimer.Enabled = true;
                }
                else if (lastCommandValid)
                {
                    keyHeld = true;
                    releaseTimer.Enabled = false;
                    Set(s, 0x0C, 1);
                    Client.Send(target, lastCommand, s);
                    releaseTimer.Enabled = true;
                }
                else
                {
                    Beoutils.OutputDebugString("Error situation - gab in the stream of continues command!");
                    lastCommandValid = false;
                }
                break;
            case "Release":
                if (!keyHeld)
                    break;
                Set(s, 0x0C, 2);
                Client.Send(target, lastCommand, s);
                keyHeld = false;
                continueTimer.Enabled = false;
                lastCommandValid = false;
                Beoutils.OutputDebugString($"Release cmd {Ipc.IdToName(lastCommand)} (0x{lastCommand:x2})\n");
                break;
            default:
                SendCmd(target, Ipc.NameId(name), name == "Digit" ? cmd : 0, s);
                break;
        }
    }

    // 0x41f6904 (nested in V+0xf4): S+8 = parameter, S+0xC = 0 (press), send, remember last command.
    private void SendCmd(int target, int nameId, int parameter, byte[] s)
    {
        Set(s, 0x0C, 0);
        Set(s, 0x08, parameter);
        Client.Send(target, nameId, s);
        Beoutils.OutputDebugString($"Default cmd {Ipc.IdToName(nameId)} (0x{nameId:x2})\n");
        lastCommand = nameId;
        lastSender = Get(s, 0);
        lastSource = Get(s, 4);
        lastCommandValid = true;
    }

    /// <summary>0x41f74ac (name not confirmed in the original): release timer (325 ms): off; key held → send release afterwards.</summary>
    private void ReleaseTimerEvent()
    {
        releaseTimer.Enabled = false;
        if (!keyHeld)
            return;
        Client.Send(lastTarget, lastCommand, Ints(lastSender, lastSource, 0, 2));
        keyHeld = false;
        lastCommandValid = false;
        Beoutils.OutputDebugString($"Release cmd {Ipc.IdToName(lastCommand)} (0x{lastCommand:x2})\n");
    }

    /// <summary>0x41f75d0 (name not confirmed in the original): continue timer (150 ms): off; key held → repeat hold, on again.</summary>
    private void ContinueTimerEvent()
    {
        continueTimer.Enabled = false;
        if (!keyHeld)
            return;
        Client.Send(lastTarget, lastCommand, Ints(lastSender, lastSource, 0, 1));
        continueTimer.Enabled = true;
        Beoutils.OutputDebugString($"CONTINUE-cmd {Ipc.IdToName(lastCommand)} (0x{lastCommand:x2})\n");
    }

    // ---- Helpers (rebuild) ----

    /// <summary>Property (4 bytes) of a participant by name as int (0x41eef84, missing 0).</summary>
    protected int PropInt(string clientName, string propertyName) =>
        BitConverter.ToInt32(GetProperty(clientName, propertyName, 4));

    private static void Set(byte[] b, int offset, int value) => BitConverter.TryWriteBytes(b.AsSpan(offset), value);

    private static int Get(byte[] b, int offset) => BitConverter.ToInt32(b, offset);
}
