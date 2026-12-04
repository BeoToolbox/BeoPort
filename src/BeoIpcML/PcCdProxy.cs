using MLsrv;

namespace BeoIpcML;

/// <summary>
/// Original: unit PcCdProxy, class TPCCdProxy (TMlSourceProxy, VMT 0x41ff9d0, size 0x2B0) – proxy of "PcCd"
/// (BeoPcCd.exe), connected to the PC device CD (TPCsources +0x98).
/// </summary>
public sealed class TPCCdProxy : TMlSourceProxy
{
    /// <summary>Constructor 0x41ffb10: SetVersion(0,4,1), target "PcCd", types, connect device.</summary>
    public TPCCdProxy(TBeoIpc ipc, TMLserverAdmin admin, Action<Action> post)
        : base(ipc, admin, post)
    {
        SetVersion(0, 4, 1);
        SetTarget("PcCd");
        SetTypes("SourceProxy;PcSourceProxy");
        ConnectDevice(Device);
    }

    private TPCcdDevice Device => Admin.PCsources.Cd;

    /// <summary>V+0xac, 0x41ffca4.</summary>
    public override int DeviceExists() => Admin.PCsources is not null && Admin.PCsources.Cd is not null ? 1 : 0;

    /// <summary>V+0xb0, 0x41ffc48: 0x41da568 (locally selected or distributed).</summary>
    public override int DeviceActive() => Device.IsActive ? 1 : 0;

    /// <summary>V+0xb4, 0x41ffc68: device+0x47.</summary>
    public override int DeviceActivator() => Device.Activator;

    /// <summary>V+0xb8, 0x41ffcd4: device+0x46.</summary>
    public override int DeviceLocallySelected() => Device.LocallySelected ? 1 : 0;

    /// <summary>V+0xbc, 0x41ffc84: device+0x45.</summary>
    public override int DeviceDistributing() => Device.Distributing ? 1 : 0;

    /// <summary>V+0xc0, 0x41ffca0.</summary>
    protected override int AfterLocalSelectWanted() => 0;

    /// <summary>V+0xc4, 0x41ffda4.</summary>
    public override int DevicePosition() => 0;

    /// <summary>V+0xc8, 0x41ffd24: empty.</summary>
    protected override void Slot0C8()
    {
    }

    /// <summary>
    /// V+0xcc, 0x41ffcf0 SetDeviceActive: the value is discarded by xor edx,edx → always deselect (+0x7c(True));
    /// the branch +0x78(3) is dead code.
    /// </summary>
    protected override void SetDeviceActive(int value)
    {
        var device = Device;
        DeviceInvoke(() => device.DeactivateLocallySelected(true));
    }

    /// <summary>V+0xd0, 0x41ffd80: device.+0x80.</summary>
    protected override void DeviceDeblank()
    {
        var device = Device;
        DeviceInvoke(device.Deblank);
    }

    /// <summary>V+0xd4, 0x41ffd64: 0x41da9d4.</summary>
    protected override void SetDevicePosition(byte value)
    {
        var device = Device;
        DeviceInvoke(() => device.SetPosition(value));
    }

    /// <summary>V+0xd8, 0x41ffd2c: 0 → deselect (+0x7c(True)), otherwise select locally (+0x78(3)); without "LocallySelected".</summary>
    protected override void SetDeviceLocallySelected(int value)
    {
        var device = Device;
        DeviceInvoke(() =>
        {
            if (value == 0)
                device.DeactivateLocallySelected(true);
            else
                device.ActivateLocallySelected(3);
        });
    }

    /// <summary>V+0xdc, 0x41ffd28: empty.</summary>
    protected override void SetDeviceDistributing(int value)
    {
    }

    /// <summary>V+0xe0, 0x41ffda0: empty.</summary>
    protected override void AfterLocalSelect()
    {
    }

    /// <summary>V+0xe4, 0x41ffda8.</summary>
    public override int DeviceAudioVideoIdent() => -1;

    /// <summary>V+0xe8, 0x41ffdac.</summary>
    public override int DeviceVideoIdent() => -1;

    /// <summary>V+0xec, 0x41ffdb0.</summary>
    public override int GetDeviceSignalWanted() => -1;

    /// <summary>V+0xf0, 0x41ffdb4.</summary>
    public override int Slot0F0() => -1;

    /// <summary>V+0x108, 0x41ffdb8.</summary>
    protected override int ActivatedFromVM() => 0;
}
