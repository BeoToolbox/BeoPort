using MLsrv;

namespace BeoIpcML;

/// <summary>
/// Original: unit PcPhotoProxy, class TPcPhotoProxy (TMlSourceProxy, VMT 0x41f8d18, size 0x2B0) – proxy of "PcPhoto", connected to the
/// PC device PHOTO (TPCsources +0xb0).
/// </summary>
public sealed class TPcPhotoProxy : TMlSourceProxy
{
    /// <summary>Constructor 0x41f8e60: SetVersion(0,4,1), target "PcPhoto", types, connect device.</summary>
    public TPcPhotoProxy(TBeoIpc ipc, TMLserverAdmin admin, Action<Action> post)
        : base(ipc, admin, post)
    {
        SetVersion(0, 4, 1);
        SetTarget("PcPhoto");
        SetTypes("SourceProxy;PcSourceProxy");
        ConnectDevice(Device);
    }

    private TPCPhotoDevice Device => Admin.PCsources.Photo;

    /// <summary>
    /// V+0x44, 0x41f90c4 DoOpen: only with Beolinkmediainformation.ProductName = 2, like TPcWebProxy for N.MUSIC, N.RADIO and CD (+0x98); the texts for N.MUSIC and N.RADIO are swapped in the original.
    /// Then TMlSourceProxy.DoOpen.
    /// </summary>
    protected override void DoOpen()
    {
        var pcs = Admin.PCsources;
        if (Beolinkmediainformation.ProductName() == 2)
        {
            Close(pcs.Music, "Close Nra distribution in BeoLink PC-mode");
            Close(pcs.Radio, "Close N-mu distribution in BeoLink PC-mode");
            Close(pcs.Cd, "Close PCCD distribution in BeoLink PC-mode");
        }
        base.DoOpen();
    }

    // Part of 0x41f90c4: device distributing and admin field +0x80 = 0 and TBOaudio +0x77 ≠ 1 → TPCsources.+0x78 (ShutdownDistributingDevice).
    private void Close(TPCgenericDevice device, string text)
    {
        if (!device.Distributing || Admin.BeoLinkMediaEnabled != 0 || Admin.BOaudio.Version)
            return;
        var pcs = Admin.PCsources;
        DeviceInvoke(() => pcs.ShutdownDistributingDevice(device.Source));
        Beoutils.DWriteLn(text);
    }

    /// <summary>V+0xac, 0x41f8ff4.</summary>
    public override int DeviceExists() => Admin.PCsources is not null && Admin.PCsources.Photo is not null ? 1 : 0;

    /// <summary>V+0xb0, 0x41f8f98: 0x41da568 (locally selected or distributed).</summary>
    public override int DeviceActive() => Device.IsActive ? 1 : 0;

    /// <summary>V+0xb4, 0x41f8fb8: device+0x47.</summary>
    public override int DeviceActivator() => Device.Activator;

    /// <summary>V+0xb8, 0x41f9024: device+0x46.</summary>
    public override int DeviceLocallySelected() => Device.LocallySelected ? 1 : 0;

    /// <summary>V+0xbc, 0x41f8fd4: device+0x45.</summary>
    public override int DeviceDistributing() => Device.Distributing ? 1 : 0;

    /// <summary>V+0xc0, 0x41f8ff0.</summary>
    protected override int AfterLocalSelectWanted() => 0;

    /// <summary>V+0xc4, 0x41f90c0.</summary>
    public override int DevicePosition() => 0;

    /// <summary>V+0xc8, 0x41f9074: empty.</summary>
    protected override void Slot0C8()
    {
    }

    /// <summary>
    /// V+0xcc, 0x41f9040 SetDeviceActive: the value is discarded by xor edx,edx → always deselect (+0x7c(True));
    /// the branch +0x78(3) is dead code.
    /// </summary>
    protected override void SetDeviceActive(int value)
    {
        var device = Device;
        DeviceInvoke(() => device.DeactivateLocallySelected(true));
    }

    /// <summary>V+0xd0, 0x41f909c: device.+0x80.</summary>
    protected override void DeviceDeblank()
    {
        var device = Device;
        DeviceInvoke(device.Deblank);
    }

    /// <summary>V+0xd4, 0x41f9080: 0x41da9d4.</summary>
    protected override void SetDevicePosition(byte value)
    {
        var device = Device;
        DeviceInvoke(() => device.SetPosition(value));
    }

    /// <summary>V+0xd8, 0x41f907c: empty.</summary>
    protected override void SetDeviceLocallySelected(int value)
    {
    }

    /// <summary>V+0xdc, 0x41f9078: empty.</summary>
    protected override void SetDeviceDistributing(int value)
    {
    }

    /// <summary>V+0xe0, 0x41f90bc: empty.</summary>
    protected override void AfterLocalSelect()
    {
    }

    /// <summary>V+0xe4, 0x41f92d0.</summary>
    public override int DeviceAudioVideoIdent() => -1;

    /// <summary>V+0xe8, 0x41f92d4.</summary>
    public override int DeviceVideoIdent() => -1;

    /// <summary>V+0xec, 0x41f92d8.</summary>
    public override int GetDeviceSignalWanted() => -1;

    /// <summary>V+0xf0, 0x41f92dc.</summary>
    public override int Slot0F0() => -1;

    /// <summary>V+0x108, 0x41f92e0.</summary>
    protected override int ActivatedFromVM() => 0;
}
