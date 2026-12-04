using MLsrv;

namespace BeoIpcML;

/// <summary>
/// Original: unit MlAaux, class TMlAaux (TMlSource, VMT 0x41f9368, constructor 0x41f94c0). Device TMLaauxDevice
/// (TMLcentralSources +0xE0); connected are Play, Stop, StepUp, StepDown, Wind, Rewind and Key.
/// </summary>
public sealed class TMlAaux : TMlSource
{
    public TMlAaux(TBeoIpc ipc, TMLserverAdmin admin, Action<Action> post)
        : base(ipc, admin, post, "MlAaux", ";MlAaux")
    {
        var g = G;
        g.OnStatusChange += _ => Post(DeviceStatusChange);
        PlayEvent = () => Admin.Invoke(g.Play);
        StopEvent = () => Admin.Invoke(g.Stop);
        StepUpEvent = () => Admin.Invoke(g.StepUp);
        StepDownEvent = () => Admin.Invoke(g.StepDown);
        WindEvent = () => Admin.Invoke(g.Wind);
        RewindEvent = () => Admin.Invoke(g.Rewind);
        KeyEvent = key => Admin.Invoke(() => g.SendKey(key));
    }

    private TMLaauxDevice G => Admin.CentralSources.Aaux;

    protected override int GetType12Bits() => MlDevice.Type12Bits(G);

    protected override bool DevicePresent() => G is not null;

    protected override int GetDeviceActive() => MlDevice.Active(G);

    protected override int GetDeviceActivator() => G.Activator;

    protected override int GetDevicePosition() => -1;

    /// <summary>+0xE0, 0x41f969c: Position, Activity; FVideoMode 0.</summary>
    protected override void GetDeviceStatus()
    {
        SetStatus(Position, MlDevice.Pos(G.StatusPosition));
        SetStatus(Activity, G.StatusActivity);
        FVideoMode = 0;
    }
    protected override void SetDeviceActive(int value) => MlDevice.SetActive(Admin, G, value);

    protected override void SetDevicePosition(int value) => MlDevice.Number(Admin, G, value);

    protected override int GetAVflag() => 0;

    protected override int IsVideoSource() => 0;

    protected override void SetType12(int mode) => MlDevice.SetType12(Admin, G, mode);
}