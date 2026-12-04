using MLsrv;

namespace BeoIpcML;

/// <summary>
/// Original: unit MlDoorcam, class TMlDoorcam (TMlSource, VMT 0x41f988c, constructor 0x41f99f0). Device
/// TMLdoorCameraDevice (TMLcentralSources +0xE4); only Key is connected. +0xF4 is not overridden.
/// </summary>
public sealed class TMlDoorcam : TMlSource
{
    public TMlDoorcam(TBeoIpc ipc, TMLserverAdmin admin, Action<Action> post)
        : base(ipc, admin, post, "MlDoorcam", ";MlDoorcam")
    {
        var g = G ?? throw new InvalidOperationException("Gerät fehlt (SystemConfiguration 2); Original: Zugriffsverletzung im Konstruktor.");
        g.OnStatusChange += _ => Post(DeviceStatusChange);
        KeyEvent = key => Admin.Invoke(() => g.SendKey(key));
    }

    private TMLdoorCameraDevice? G => Admin.CentralSources.DoorCamera;

    /// <summary>+0xCC: −1.</summary>
    protected override int GetType12Bits() => -1;

    protected override bool DevicePresent() => G is not null;

    protected override int GetDeviceActive() => MlDevice.Active(G);

    protected override int GetDeviceActivator() => G?.Activator ?? 0;

    protected override void SetDeviceActive(int value) => MlDevice.SetActive(Admin, G, value);

    protected override int GetDevicePosition() => -1;

    /// <summary>+0xE0, 0x41f9b04: only Type12 = Bits and FVideoMode 1 (status stays).</summary>
    protected override void GetDeviceStatus()
    {
        Type12 = MlDevice.Type12Bits(G);
        FVideoMode = 1;
    }

    protected override void SetDevicePosition(int value) => MlDevice.Number(Admin, G, value);

    /// <summary>+0xEC GetAVflag: byte +0x6E of the SAT device (TMLcentralSources +0xD0).</summary>
    protected override int GetAVflag() => Admin.CentralSources.Sat is { SelectedByIrType2: true } ? 1 : 0;

    protected override int IsVideoSource() => 1;
}