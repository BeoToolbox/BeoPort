using MLsrv;

namespace BeoIpcML;

/// <summary>
/// Original: unit PcVideoProxy, class TPcVideoProxy (TMlSourceProxy, VMT 0x41f80f0, size 0x2B0) – proxy of "PcVideo", connected to the
/// PC device VIDEO (TPCsources +0xb8).
/// </summary>
public sealed class TPcVideoProxy : TMlSourceProxy
{
    /// <summary>Constructor 0x41f8238: SetVersion(0,4,1), target "PcVideo", types, connect device.</summary>
    public TPcVideoProxy(TBeoIpc ipc, TMLserverAdmin admin, Action<Action> post)
        : base(ipc, admin, post)
    {
        SetVersion(0, 4, 1);
        SetTarget("PcVideo");
        SetTypes("SourceProxy;PcSourceProxy");
        ConnectDevice(Device);
    }

    private TPCVideoDevice Device => Admin.PCsources.Video;

    /// <summary>
    /// V+0x44, 0x41f84d0 DoOpen: if N.MUSIC (+0xa0) or N.RADIO (+0xa4) distributes in "BeoLink PC-mode" (admin +0x80 = 0), its distributing is ended.
    /// Then TMlSourceProxy.DoOpen.
    /// </summary>
    protected override void DoOpen()
    {
        var pcs = Admin.PCsources;
        Close(pcs.Music, "Close distribution in BeoLink PC-mode");
        Close(pcs.Radio, "Close distribution in BeoLink PC-mode");
        base.DoOpen();
    }

    // Part of 0x41f84d0: device distributing and admin field +0x80 = 0 → TPCsources.+0x78 (ShutdownDistributingDevice).
    private void Close(TPCgenericDevice device, string text)
    {
        if (!device.Distributing || Admin.BeoLinkMediaEnabled != 0)
            return;
        var pcs = Admin.PCsources;
        DeviceInvoke(() => pcs.ShutdownDistributingDevice(device.Source));
        Beoutils.DWriteLn(text);
    }

    /// <summary>V+0xac, 0x41f83cc.</summary>
    public override int DeviceExists() => Admin.PCsources is not null && Admin.PCsources.Video is not null ? 1 : 0;

    /// <summary>V+0xb0, 0x41f8370: 0x41da568 (locally selected or distributed).</summary>
    public override int DeviceActive() => Device.IsActive ? 1 : 0;

    /// <summary>V+0xb4, 0x41f8390: device+0x47.</summary>
    public override int DeviceActivator() => Device.Activator;

    /// <summary>V+0xb8, 0x41f83fc: device+0x46.</summary>
    public override int DeviceLocallySelected() => Device.LocallySelected ? 1 : 0;

    /// <summary>V+0xbc, 0x41f83ac: device+0x45.</summary>
    public override int DeviceDistributing() => Device.Distributing ? 1 : 0;

    /// <summary>V+0xc0, 0x41f83c8.</summary>
    protected override int AfterLocalSelectWanted() => 0;

    /// <summary>V+0xc4, 0x41f84cc.</summary>
    public override int DevicePosition() => 0;

    /// <summary>V+0xc8, 0x41f844c: empty.</summary>
    protected override void Slot0C8()
    {
    }

    /// <summary>
    /// V+0xcc, 0x41f8418 SetDeviceActive: the value is discarded by xor edx,edx → always deselect (+0x7c(True));
    /// the branch +0x78(3) is dead code.
    /// </summary>
    protected override void SetDeviceActive(int value)
    {
        var device = Device;
        DeviceInvoke(() => device.DeactivateLocallySelected(true));
    }

    /// <summary>V+0xd0, 0x41f84a8: device.+0x80.</summary>
    protected override void DeviceDeblank()
    {
        var device = Device;
        DeviceInvoke(device.Deblank);
    }

    /// <summary>V+0xd4, 0x41f848c: 0x41da9d4.</summary>
    protected override void SetDevicePosition(byte value)
    {
        var device = Device;
        DeviceInvoke(() => device.SetPosition(value));
    }

    /// <summary>V+0xd8, 0x41f8454: 0 → deselect (+0x7c(True)), otherwise select locally (+0x78(3)).</summary>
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

    /// <summary>V+0xdc, 0x41f8450: empty.</summary>
    protected override void SetDeviceDistributing(int value)
    {
    }

    /// <summary>V+0xe0, 0x41f84c8: empty.</summary>
    protected override void AfterLocalSelect()
    {
    }

    /// <summary>V+0xe4, 0x41f85a8.</summary>
    public override int DeviceAudioVideoIdent() => -1;

    /// <summary>V+0xe8, 0x41f85ac.</summary>
    public override int DeviceVideoIdent() => -1;

    /// <summary>V+0xec, 0x41f85b0.</summary>
    public override int GetDeviceSignalWanted() => -1;

    /// <summary>V+0xf0, 0x41f85b4.</summary>
    public override int Slot0F0() => -1;

    /// <summary>V+0x108, 0x41f85b8.</summary>
    protected override int ActivatedFromVM() => 0;
}
