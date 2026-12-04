using MLsrv;

namespace BeoIpcML;

/// <summary>
/// Original: unit PcNetRadioProxy, class TPcNetRadioProxy (TMlSourceProxy, VMT 0x41fd8f4, size 0x2B8) – proxy of
/// "PcNetRadio" (BeoNetRadio.exe), connected to the PC device N.RADIO (TPCsources +0xa4). When distributing it fetches the
/// station details ("InfoTags") from the target's property "StatusTag" and sends them as texts into the network. The
/// rebuild computes header and texts with the functions of TPcNetMusicProxy (in the original separate, identical copies).
/// </summary>
public sealed class TPcNetRadioProxy : TMlSourceProxy
{
    private readonly Func<TSystem?> mainSystem;
    private bool distributing;          // +0x2b0 "distributing on" (V+0xfc)
    private readonly TTimer infoTimer;  // +0x2b4

    /// <summary>
    /// Constructor 0x41fda48: SetVersion(0,4,1), target "PcNetRadio", types, connect device, +0x2b4 = TTimer 250 ms →
    /// 0x41fe090, off. <paramref name="mainSystem"/> supplies TSystem (main form +0x41c, rebuild: created only after the
    /// proxies).
    /// </summary>
    public TPcNetRadioProxy(TBeoIpc ipc, TMLserverAdmin admin, Action<Action> post, Func<TSystem?> mainSystem)
        : base(ipc, admin, post)
    {
        this.mainSystem = mainSystem;
        SetVersion(0, 4, 1);
        SetTarget("PcNetRadio");
        SetTypes("SourceProxy;PcSourceProxy");
        ConnectDevice(Device);
        infoTimer = new TTimer { Enabled = false };
        infoTimer.Interval = 250;
        infoTimer.OnTimer = () => Post(InfoTimerEvent);
    }

    private TPCradioDevice Device => Admin.PCsources.Radio;

    /// <summary>V+0xac, 0x41fdc20.</summary>
    public override int DeviceExists() => Admin.PCsources is not null && Admin.PCsources.Radio is not null ? 1 : 0;

    /// <summary>V+0xb0, 0x41fdbc4: 0x41da568 (locally selected or distributed).</summary>
    public override int DeviceActive() => Device.IsActive ? 1 : 0;

    /// <summary>V+0xb4, 0x41fdbe4: device+0x47.</summary>
    public override int DeviceActivator() => Device.Activator;

    /// <summary>V+0xb8, 0x41fdc50: device+0x46.</summary>
    public override int DeviceLocallySelected() => Device.LocallySelected ? 1 : 0;

    /// <summary>V+0xbc, 0x41fdc00: device+0x45.</summary>
    public override int DeviceDistributing() => Device.Distributing ? 1 : 0;

    /// <summary>V+0xc0, 0x41fdc1c.</summary>
    protected override int AfterLocalSelectWanted() => 0;

    /// <summary>V+0xc4, 0x41fddc8: device+0x4a (previous position).</summary>
    public override int DevicePosition() => Device.PositionStore;

    /// <summary>V+0xc8, 0x41fdca0: empty.</summary>
    protected override void Slot0C8()
    {
    }

    /// <summary>
    /// V+0xcc, 0x41fdc6c "SetDeviceActive": always deselect (+0x7c(True)); dead code as in TPcNetMusicProxy, without
    /// log.
    /// </summary>
    protected override void SetDeviceActive(int value)
    {
        var device = Device;
        DeviceInvoke(() => device.DeactivateLocallySelected(true));
    }

    /// <summary>V+0xd0, 0x41fdda4: device.+0x80.</summary>
    protected override void DeviceDeblank()
    {
        var device = Device;
        DeviceInvoke(device.Deblank);
    }

    /// <summary>V+0xd4, 0x41fdd88: 0x41da9d4.</summary>
    protected override void SetDevicePosition(byte value)
    {
        var device = Device;
        DeviceInvoke(() => device.SetPosition(value));
    }

    /// <summary>
    /// V+0xd8, 0x41fdcc4: ODS "Remedy 79026-BUGFIX", report "LocallySelected" (0x41f780c), then 0 → deselect
    /// (+0x7c(True)), otherwise select locally (+0x78(3)).
    /// </summary>
    protected override void SetDeviceLocallySelected(int value)
    {
        Beoutils.OutputDebugString("Remedy 79026-BUGFIX: " + value);
        PublishLocallySelected(value);
        var device = Device;
        DeviceInvoke(() =>
        {
            if (value == 0)
                device.DeactivateLocallySelected(true);
            else
                device.ActivateLocallySelected(3);
        });
    }

    /// <summary>V+0xdc, 0x41fdca4 "SetDeviceDistributing": device.+0x80 (the value is not used).</summary>
    protected override void SetDeviceDistributing(int value) => DeviceDeblank();

    /// <summary>V+0xe0, 0x41fddc4: empty.</summary>
    protected override void AfterLocalSelect()
    {
    }

    /// <summary>V+0xe4, 0x41fdde4.</summary>
    public override int DeviceAudioVideoIdent() => -1;

    /// <summary>V+0xe8, 0x41fdde8.</summary>
    public override int DeviceVideoIdent() => -1;

    /// <summary>V+0xec, 0x41fe088.</summary>
    public override int GetDeviceSignalWanted() => -1;

    /// <summary>V+0xf0, 0x41fe08c.</summary>
    public override int Slot0F0() => -1;

    /// <summary>V+0x108, 0x41fe6bc: read and clear device+0x61 (sender of LINK_CONNECT_COMMAND).</summary>
    protected override int ActivatedFromVM()
    {
        var device = Device;
        return Admin.Invoke(() =>
        {
            var x = device.LinkConnectSender;
            device.LinkConnectSender = 0;
            return (int)x;
        });
    }

    /// <summary>V+0xf8, 0x41fe054: TMlSourceProxy.ActivateSourceInTobler, then TSystem.UpdateMLDistributing (0x420af00).</summary>
    public override void ActivateSourceInTobler(bool activate)
    {
        base.ActivateSourceInTobler(activate);
        mainSystem()?.UpdateMLDistributing();
    }

    /// <summary>
    /// V+0xfc, 0x41fddec: TMlSourceProxy.SetDistributingPropertyInSystemNode, log, UpdateMLDistributing. On:
    /// +0x2b0 = 1; if N.MUSIC is locally selected, select N.RADIO locally ("flade" follows); InfoTag timer 1000 ms on. Off:
    /// +0x2b0 = 0, "DeactivateSound" (16 bytes; the first 12 are stack contents in the original, Assumption: 0) to the target.
    /// </summary>
    public override void SetDistributingPropertyInSystemNode(bool value)
    {
        base.SetDistributingPropertyInSystemNode(value);
        Beoutils.DWriteLn($"{GetType().Name}.SetDistributingPropertyInSystemNode: Value: {(value ? 1 : 0)}");
        mainSystem()?.UpdateMLDistributing();
        if (value)
        {
            distributing = true;
            if (Admin.PCsources.Music.LocallySelected)
            {
                var device = Device;
                DeviceInvoke(() => device.ActivateLocallySelected(3));
                Beoutils.OutputDebugString("We now select the N-radio locally because the \"flade\" has to follow");
            }
            infoTimer.Interval = 1000;
            infoTimer.Enabled = true;
            Beoutils.OutputDebugString("Request INFOtags");
        }
        else
        {
            distributing = false;
            Beoutils.OutputDebugString("VI SENDER STOP-Nradio");
            Client.Send(Ipc.NameId("PcNetRadio"), Ipc.NameId("DeactivateSound"), new byte[0x10]);
        }
    }

    /// <summary>0x41fe090 (name not confirmed in the original): InfoTag timer: off, RequestInfoTags.</summary>
    private void InfoTimerEvent()
    {
        infoTimer.Enabled = false;
        RequestInfoTags();
    }

    /// <summary>
    /// 0x41fe0ac (name not confirmed in the original; TSystem calls it): read StatusTag, find info entry and (without
    /// checking +0x2b0 and without stopping the timer) send as texts.
    /// </summary>
    public void RequestInfoTags()
    {
        ReadStatusTag();
        var p = StatusTag.Find(TPcNetMusicProxy.InfoTagKey, 0x82D);
        if (p is null)
            return;
        if (BitConverter.ToInt32(StatusTag.Data!, p.Value) == 1)
            SendInfoTags(StatusTag.Data!, p.Value);
        StatusTag.Release(ref p);
    }

    /// <summary>
    /// V+0xa8, 0x41fe3b4 "OnStatusTag": TIpcSourceProxy.OnStatusTag; from the target: find info entry; ID 1 and
    /// distributed (+0x2b0) → timer off, send texts; free entry.
    /// </summary>
    protected override void IpcOnStatusTag(TBeoIpcMessage message)
    {
        base.IpcOnStatusTag(message);
        if (message.Sender != GetTargetId())
            return;
        var p = StatusTag.Find(TPcNetMusicProxy.InfoTagKey, 0x82D);
        if (p is null)
            return;
        if (BitConverter.ToInt32(StatusTag.Data!, p.Value) == 1 && distributing)
        {
            infoTimer.Enabled = false;
            SendInfoTags(StatusTag.Data!, p.Value);
        }
        StatusTag.Release(ref p);
    }

    // Part of 0x41fe3b4/0x41fe0ac: device+0x64 = 'N.RADIO', display text = menu name (0x41dbe4c, 0x41da9f8), then six
    // texts (kind 1 … 6) with 12-byte header via 0x41daa60.
    private void SendInfoTags(byte[] data, int p)
    {
        var header = TPcNetMusicProxy.InfoHeader(data, p, (byte)MlSource.NRadio);
        var texts = TPcNetMusicProxy.InfoTexts(data, p);
        var device = Device;
        DeviceInvoke(() =>
        {
            device.MenuNameKey = "N.RADIO";
            device.SetDisplayText(device.GetMenuName());
            for (var kind = 1; kind <= 6; kind++)
            {
                header[0] = (byte)kind;
                device.SendStaticText(header, texts[kind - 1]);
            }
        });
    }
}
