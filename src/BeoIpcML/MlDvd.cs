using MLsrv;

namespace BeoIpcML;

/// <summary>
/// Original: unit MlDvd, class TMlDvd (TMlSource, VMT 0x41fa76c, constructor 0x41fa8c4). Device TMLdvdDevice
/// (TMLcentralSources +0xDC); connected like CD.
/// </summary>
public sealed class TMlDvd : TMlSource
{
    public TMlDvd(TBeoIpc ipc, TMLserverAdmin admin, Action<Action> post)
        : base(ipc, admin, post, "MlDvd", ";MlDvd")
    {
        var g = G ?? throw new InvalidOperationException("Gerät fehlt (SystemConfiguration 2); Original: Zugriffsverletzung im Konstruktor.");
        g.OnStatusChange += _ => Post(DeviceStatusChange);
        PlayEvent = () => Admin.Invoke(g.Play);
        StopEvent = () => Admin.Invoke(g.Stop);
        StepUpEvent = () => Admin.Invoke(g.StepUp);
        StepDownEvent = () => Admin.Invoke(g.StepDown);
        WindEvent = () => Admin.Invoke(g.Wind);
        RewindEvent = () => Admin.Invoke(g.Rewind);
        KeyEvent = key => Admin.Invoke(() => g.SendKey(key));    }

    private TMLdvdDevice? G => Admin.CentralSources.Dvd;

    protected override int GetType12Bits() => MlDevice.Type12Bits(G);

    protected override bool DevicePresent() => G is not null;

    protected override int GetDeviceActive() => MlDevice.Active(G);

    protected override int GetDeviceActivator() => G?.Activator ?? 0;

    protected override void SetDeviceActive(int value) => MlDevice.SetActive(Admin, G, value);

    protected override int GetDevicePosition() => G?.LastDigit ?? 0;

    /// <summary>+0xE0, 0x41faaa0: Position, MediaPosition, Activity, Blanking; Type12 = Bits; FVideoMode 1.</summary>
    protected override void GetDeviceStatus()
    {
        var g = G!;
        SetStatus(Position, MlDevice.Pos(g.StatusPosition));
        SetStatus(MediaPosition, MlDevice.Media(g.StatusMediaPosition));
        SetStatus(Activity, g.StatusActivity);
        SetStatus(Blanking, g.Field63 ? 1 : 0);
        Type12 = MlDevice.Type12Bits(g);
        FVideoMode = 1;
    }

    protected override void SetDevicePosition(int value) => MlDevice.Number(Admin, G, value);

    protected override int GetAVflag() => 0;

    protected override int IsVideoSource() => 1;

    /// <summary>+0xF4: SetType12, then MixSound (0x42040e0).</summary>
    protected override void SetType12(int mode)
    {
        MlDevice.SetType12(Admin, G, mode);
        ApplyMixSound();
    }
}