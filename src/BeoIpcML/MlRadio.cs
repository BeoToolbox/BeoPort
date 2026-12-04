using MLsrv;

namespace BeoIpcML;

/// <summary>
/// Original: unit MlRadio, class TMlRadio (TMlSource, VMT 0x4201030, constructor 0x4201190). Device TMLradioDevice
/// (TMLcentralSources +0xB4); connected are StepUp, StepDown and Key.
/// </summary>
public sealed class TMlRadio : TMlSource
{
    public TMlRadio(TBeoIpc ipc, TMLserverAdmin admin, Action<Action> post)
        : base(ipc, admin, post, "MlRadio", ";MlRadio")
    {
        var g = G;
        g.OnStatusChange += _ => Post(DeviceStatusChange);
        StepUpEvent = () => Admin.Invoke(g.StepUp);
        StepDownEvent = () => Admin.Invoke(g.StepDown);
        KeyEvent = key => Admin.Invoke(() => g.SendKey(key));
    }

    private TMLradioDevice G => Admin.CentralSources.Radio;

    protected override int GetType12Bits() => MlDevice.Type12Bits(G);

    protected override bool DevicePresent() => G is not null;

    protected override int GetDeviceActive() => MlDevice.Active(G);

    protected override int GetDeviceActivator() => G.Activator;

    protected override int GetDevicePosition() => G.LastDigit;

    /// <summary>+0xE0, 0x42012ec: Position, Activity; FVideoMode 0.</summary>
    protected override void GetDeviceStatus()
    {
        SetStatus(Position, MlDevice.Pos(G.StatusPosition));
        SetStatus(Activity, G.StatusActivity);
        FVideoMode = 0;
    }

    /// <summary>+0xE4 "TMlRadio.SetDeviceActive".</summary>
    protected override void SetDeviceActive(int value)
    {
        Beoutils.OutputDebugString($"TMlRadio.SetDeviceActive({(value == 0 ? 0 : 1)})");
        MlDevice.SetActive(Admin, G, value);
    }

    protected override void SetDevicePosition(int value) => MlDevice.Number(Admin, G, value);

    protected override int GetAVflag() => 0;

    protected override int IsVideoSource() => 0;

    protected override void SetType12(int mode) => MlDevice.SetType12(Admin, G, mode);
}