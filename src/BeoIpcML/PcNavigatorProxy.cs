using MLsrv;

namespace BeoIpcML;

/// <summary>
/// Original: unit PcNavigatorProxy, class TPcNavigatorProxy (TMlSourceProxy, VMT 0x41fd2b0, size 0x2BC) – proxy of
/// "PcNavigator", connected to the PC device NAVIGATOR (TPCsources +0xac). The control commands go to "SourceControl"
/// instead of to the target. Without a navigator device (DisablePCNavigator) the constructor fails as in the original.
/// </summary>
public sealed class TPcNavigatorProxy : TMlSourceProxy
{
    /// <summary>
    /// Constructor 0x41fd404: SetVersion(0,4,1), navigator device 0x41dbd28(0) (SpeakerMode 0), target "PcNavigator", types,
    /// command "Reactivate" (0x41fd720, empty), connect device, +0x2b8 = 0.
    /// </summary>
    public TPcNavigatorProxy(TBeoIpc ipc, TMLserverAdmin admin, Action<Action> post)
        : base(ipc, admin, post)
    {
        SetVersion(0, 4, 1);
        var device = Device;
        DeviceInvoke(() => device.SetSpeakerMode(0));
        SetTarget("PcNavigator");
        SetTypes("SourceProxy;PcSourceProxy");
        AddCommand("Reactivate", IpcReactivate);
        ConnectDevice(device);
        // +0x2b8 (name not confirmed in the original) = 0; otherwise unused, omitted in the rebuild.
    }

    private TPCnavigatorDevice Device => Admin.PCsources.Navigator!;

    // 0x41fd720 "Reactivate": empty.
    private void IpcReactivate(TBeoIpcMessage message) => Log(message);

    /// <summary>V+0xac, 0x41fd69c.</summary>
    public override int DeviceExists() => 1;

    /// <summary>V+0xb0, 0x41fd58c: 0x41da568 (locally selected or distributed).</summary>
    public override int DeviceActive() => Device.IsActive ? 1 : 0;

    /// <summary>V+0xb4, 0x41fd5ac: device+0x47.</summary>
    public override int DeviceActivator() => Device.Activator;

    /// <summary>V+0xb8, 0x41fd6a4: device+0x46.</summary>
    public override int DeviceLocallySelected() => Device.LocallySelected ? 1 : 0;

    /// <summary>V+0xbc, 0x41fd5c8: device+0x45.</summary>
    public override int DeviceDistributing() => Device.Distributing ? 1 : 0;

    /// <summary>V+0xc0, 0x41fd5e4.</summary>
    protected override int AfterLocalSelectWanted() => 1;

    /// <summary>V+0xc4, 0x41fd70c.</summary>
    public override int DevicePosition() => 1;

    /// <summary>V+0xc8, 0x41fd794: empty.</summary>
    protected override void Slot0C8()
    {
    }

    /// <summary>V+0xcc, 0x41fd6c0: value discarded (xor edx,edx) → always deselect (+0x7c(True)).</summary>
    protected override void SetDeviceActive(int value)
    {
        var device = Device;
        DeviceInvoke(() => device.DeactivateLocallySelected(true));
    }

    /// <summary>V+0xd0, 0x41fd704: empty.</summary>
    protected override void DeviceDeblank()
    {
    }

    /// <summary>V+0xd4, 0x41fd700: empty.</summary>
    protected override void SetDevicePosition(byte value)
    {
    }

    /// <summary>V+0xd8, 0x41fd6f8: only state +0x298 = 0.</summary>
    protected override void SetDeviceLocallySelected(int value) => ResetState();

    /// <summary>V+0xdc, 0x41fd6f4: empty.</summary>
    protected override void SetDeviceDistributing(int value)
    {
    }

    /// <summary>V+0xe0, 0x41fd708: empty.</summary>
    protected override void AfterLocalSelect()
    {
    }

    /// <summary>V+0xe4, 0x41fd5ec: device+0x5c (navigator value from the Connect telegram).</summary>
    public override int DeviceAudioVideoIdent() => Device.SlNavigatorValue;

    /// <summary>V+0xe8, 0x41fd608: video ID from device+0x5d (ScreenFormat).</summary>
    public override int DeviceVideoIdent() => VideoIdentOf(Device.ScreenFormat);

    /// <summary>Calculation of 0x41fd608 (rebuild: as a function for tests): 0/1/0xFF → −1, 2 → 4, 3 → 8, 4 → 5, 5 → 6, 6 → 7, otherwise 4.</summary>
    public static int VideoIdentOf(byte value) => value switch
    {
        0 or 1 or 0xFF => -1,
        2 => 4,
        3 => 8,
        4 => 5,
        5 => 6,
        6 => 7,
        _ => 4,
    };

    /// <summary>V+0xec, 0x41fd798 "GetDeviceSignalWanted": device+0x5e (WantedSignalType).</summary>
    public override int GetDeviceSignalWanted()
    {
        var value = Device.WantedSignal;
        Beoutils.OutputDebugString("TPcNavigatorProxy.GetDeviceSignalWanted: " + value);
        return value;
    }

    /// <summary>V+0xf0, 0x41fd680: device+0x5f.</summary>
    public override int Slot0F0() => Device.WantedSignalChanged;

    /// <summary>V+0x108, 0x41fd86c.</summary>
    protected override int ActivatedFromVM() => 0;

    /// <summary>V+0xa8, 0x41fd714 "OnStatusTag": empty (without TIpcSourceProxy.OnStatusTag).</summary>
    protected override void IpcOnStatusTag(TBeoIpcMessage message) => Log(message);

    /// <summary>V+0xf4, 0x41fd724: copy record, source (+4) = 0, to "SourceControl" instead of to the target.</summary>
    protected override void SendIRCommand(int target, byte a, byte cmd, byte[] record, byte c, byte d)
    {
        var s = (byte[])record.Clone();
        BitConverter.TryWriteBytes(s.AsSpan(4), 0);
        base.SendIRCommand(Ipc.NameId("SourceControl"), a, cmd, s, c, d);
    }
}
