using MLsrv;

namespace BeoIpcML;

/// <summary>
/// Original: unit MlCd, class TMlCd (TMlSource, VMT 0x4200a54, constructor 0x4200ba8). Device TMLcdDevice
/// (TMLcentralSources +0xB8); connected are Play, Stop, StepUp, StepDown, Wind, Rewind and Key.
/// </summary>
public sealed class TMlCd : TMlSource
{
    public TMlCd(TBeoIpc ipc, TMLserverAdmin admin, Action<Action> post)
        : base(ipc, admin, post, "MlCd", ";MlCd")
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

    private TMLcdDevice G => Admin.CentralSources.Cd;

    protected override int GetType12Bits() => MlDevice.Type12Bits(G);

    protected override bool DevicePresent() => G is not null;

    protected override int GetDeviceActive() => MlDevice.Active(G);

    protected override int GetDeviceActivator() => G.Activator;

    protected override int GetDevicePosition() => G.LastDigit;

    /// <summary>
    /// +0xE0, 0x4200d84: Position, MediaPosition, Activity, Blanking (G+0x63); Type12 = Bits; FVideoMode 0 if Type12 = 2
    /// or G+0x64 = 0, otherwise 1.
    /// </summary>
    protected override void GetDeviceStatus()
    {
        SetStatus(Position, MlDevice.Pos(G.StatusPosition));
        SetStatus(MediaPosition, MlDevice.Media(G.StatusMediaPosition));
        SetStatus(Activity, G.StatusActivity);
        SetStatus(Blanking, G.Field63 ? 1 : 0);
        Type12 = MlDevice.Type12Bits(G);
        FVideoMode = Type12 == 2 || !G.Field64 ? 0 : 1;
    }
    protected override void SetDeviceActive(int value) => MlDevice.SetActive(Admin, G, value);

    protected override void SetDevicePosition(int value) => MlDevice.Number(Admin, G, value);

    protected override int GetAVflag() => 0;

    protected override int IsVideoSource() => 0;

    protected override void SetType12(int mode) => MlDevice.SetType12(Admin, G, mode);
}