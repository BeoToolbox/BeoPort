using MLsrv;

namespace BeoIpcML;

/// <summary>
/// Original: unit MlSat, class TMlSat (TMlSource, VMT 0x41fad34, constructor 0x41fae8c, size 0x4B4). Device
/// TMLsatDevice (TMLcentralSources +0xD0); connected are StepUp, StepDown and Key; command "OnEscape".
/// </summary>
public sealed class TMlSat : TMlSource
{
    // +0x4B0 (name not confirmed in the original): type 2 remembered while the picture is off.
    private bool type2Remembered;

    public TMlSat(TBeoIpc ipc, TMLserverAdmin admin, Action<Action> post)
        : base(ipc, admin, post, "MlSat", ";MlSat")
    {
        var g = G ?? throw new InvalidOperationException("Gerät fehlt (SystemConfiguration 2); Original: Zugriffsverletzung im Konstruktor.");
        g.OnStatusChange += _ => Post(DeviceStatusChange);
        StepUpEvent = () => Admin.Invoke(g.StepUp);
        StepDownEvent = () => Admin.Invoke(g.StepDown);
        KeyEvent = key => Admin.Invoke(() => g.SendKey(key));
        AddCommand("OnEscape", OnEscape);
        type2Remembered = false;
    }

    private TMLsatDevice? G => Admin.CentralSources.Sat;

    protected override int GetType12Bits() => MlDevice.Type12Bits(G);

    protected override bool DevicePresent() => G is not null;

    protected override int GetDeviceActive() => MlDevice.Active(G);

    protected override int GetDeviceActivator() => G?.Activator ?? 0;

    protected override void SetDeviceActive(int value) => MlDevice.SetActive(Admin, G, value);

    protected override int GetDevicePosition() => G?.LastDigit ?? 0;

    /// <summary>
    /// +0xE0, 0x41fb014: Position, Activity, Blanking; Type12 = Bits; FVideoMode = G+0x64; then type switching on the
    /// device depending on the picture (G+0x64) and the remembered type 2 (+0x4B0).
    /// </summary>
    protected override void GetDeviceStatus()
    {
        var g = G!;
        SetStatus(Position, MlDevice.Pos(g.StatusPosition));
        SetStatus(Activity, g.StatusActivity);
        SetStatus(Blanking, g.Field63 ? 1 : 0);
        Type12 = MlDevice.Type12Bits(g);
        FVideoMode = g.Field64 ? 1 : 0;
        if (!g.Field64 && Type12 == 1)
            Admin.Invoke(() => g.SetType12(2));
        if (Type12 == 2 && !g.Field64)
            type2Remembered = true;
        if (Type12 == 2 && g.Field64 && type2Remembered && Admin.MLsystem.LocalTVavailable)
        {
            type2Remembered = false;
            Admin.Invoke(() => g.SetType12(1));
            SoundToVideo(0);
        }
    }

    protected override void SetDevicePosition(int value) => MlDevice.Number(Admin, G, value);

    /// <summary>+0xEC GetAVflag: G+0x6E.</summary>
    protected override int GetAVflag() => G is { SelectedByIrType2: true } ? 1 : 0;

    protected override int IsVideoSource() => 1;

    /// <summary>+0xF4, 0x41fb288 ("SetAudioType12: %d" twice): Bits ≠ 3 → SetType12 and MixSound; otherwise switch.</summary>
    protected override void SetType12(int mode)
    {
        Beoutils.DWriteLn($"SetAudioType12: {mode}");
        Beoutils.DWriteLn($"SetAudioType12: {mode}");
        if (MlDevice.Type12Bits(G) != 3)
        {
            MlDevice.SetType12(Admin, G, mode);
            ApplyMixSound();
        }
        else
        {
            ToggleAudioType();
        }
    }

    /// <summary>Command "OnEscape" (0x41fb43c): key 0x7F to the SAT device.</summary>
    private void OnEscape(TBeoIpcMessage message)
    {
        Log(message);
        var g = G!;
        Admin.Invoke(() => g.SendKey((byte)Beo4Key.Exit));
    }
}