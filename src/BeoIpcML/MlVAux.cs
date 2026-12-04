using MLsrv;

namespace BeoIpcML;

/// <summary>
/// Original: unit MlVAux, class TMlVaux (TMlSource, VMT 0x41f9cb0, constructor 0x41f9e08). Device TMLvauxDevice
/// (TMLcentralSources +0xCC); connected like CD (the original sets Key twice).
/// </summary>
public sealed class TMlVaux : TMlSource
{
    public TMlVaux(TBeoIpc ipc, TMLserverAdmin admin, Action<Action> post)
        : base(ipc, admin, post, "MlVaux", ";MlVaux")
    {
        var g = G ?? throw new InvalidOperationException("Gerät fehlt (SystemConfiguration 2); Original: Zugriffsverletzung im Konstruktor.");
        g.OnStatusChange += _ => Post(DeviceStatusChange);
        PlayEvent = () => Admin.Invoke(g.Play);
        StopEvent = () => Admin.Invoke(g.Stop);
        StepUpEvent = () => Admin.Invoke(g.StepUp);
        StepDownEvent = () => Admin.Invoke(g.StepDown);
        WindEvent = () => Admin.Invoke(g.Wind);
        RewindEvent = () => Admin.Invoke(g.Rewind);
        KeyEvent = key => Admin.Invoke(() => g.SendKey(key));        KeyEvent = key => Admin.Invoke(() => g.SendKey(key));
    }

    private TMLvauxDevice? G => Admin.CentralSources.Vaux;

    protected override int GetType12Bits() => MlDevice.Type12Bits(G);

    protected override bool DevicePresent() => G is not null;

    protected override int GetDeviceActive() => MlDevice.Active(G);

    protected override int GetDeviceActivator() => G?.Activator ?? 0;

    protected override void SetDeviceActive(int value) => MlDevice.SetActive(Admin, G, value);

    protected override int GetDevicePosition() => -1;

    /// <summary>+0xE0, 0x41fa008: Position, Activity; Type12 = Bits; FVideoMode 1.</summary>
    protected override void GetDeviceStatus()
    {
        var g = G!;
        SetStatus(Position, MlDevice.Pos(g.StatusPosition));
        SetStatus(Activity, g.StatusActivity);
        Type12 = MlDevice.Type12Bits(g);
        FVideoMode = 1;
    }

    protected override void SetDevicePosition(int value) => MlDevice.Number(Admin, G, value);

    protected override int GetAVflag() => 0;

    protected override int IsVideoSource() => 1;

    protected override void SetType12(int mode) => MlDevice.SetType12(Admin, G, mode);
}