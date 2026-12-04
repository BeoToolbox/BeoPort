using System.Text;
using MLsrv;

namespace BeoIpcML;

/// <summary>
/// Original: unit PcNetMusicProxy, class TPcNetMusicProxy (TMlSourceProxy, VMT 0x41fe768, size 0x2B8) – proxy of
/// "PcNetMusic" (BeoNetMusic.exe), connected to the PC device N.MUSIC (TPCsources +0xa0). When distributing it fetches the
/// title details ("InfoTags") from the target's property "StatusTag" and sends them as texts into the network.
/// </summary>
public sealed class TPcNetMusicProxy : TMlSourceProxy
{
    /// <summary>Key of the info entry in the StatusTag (GUID at 0x421a730 via [0x421a8f4]).</summary>
    public static readonly byte[] InfoTagKey = [0xA8, 0x30, 0x11, 0x8D, 0xA7, 0x05, 0xB5, 0x48, 0xBA, 0xEF, 0xE6, 0xD5, 0x28, 0xAF, 0x90, 0x78];

    private readonly Func<TSystem?> mainSystem;
    private bool distributing;          // +0x2b0 "distributing on" (V+0xfc)
    private readonly TTimer infoTimer;  // +0x2b4

    /// <summary>
    /// Constructor 0x41fe8bc: SetVersion(0,4,1), target "PcNetMusic", types, connect device, +0x2b4 = TTimer 250 ms →
    /// 0x41ff8c4, off. <paramref name="mainSystem"/> supplies TSystem (main form +0x41c, rebuild: created only after the
    /// proxies).
    /// </summary>
    public TPcNetMusicProxy(TBeoIpc ipc, TMLserverAdmin admin, Action<Action> post, Func<TSystem?> mainSystem)
        : base(ipc, admin, post)
    {
        this.mainSystem = mainSystem;
        SetVersion(0, 4, 1);
        SetTarget("PcNetMusic");
        SetTypes("SourceProxy;PcSourceProxy");
        ConnectDevice(Device);
        infoTimer = new TTimer { Enabled = false };
        infoTimer.Interval = 250;
        infoTimer.OnTimer = () => Post(InfoTimerEvent);
    }

    private TPCmusicDevice Device => Admin.PCsources.Music;

    /// <summary>V+0xac, 0x41feacc.</summary>
    public override int DeviceExists() => Admin.PCsources is not null && Admin.PCsources.Music is not null ? 1 : 0;

    /// <summary>V+0xb0, 0x41fea70: 0x41da568 (locally selected or distributed).</summary>
    public override int DeviceActive() => Device.IsActive ? 1 : 0;

    /// <summary>V+0xb4, 0x41fea90: device+0x47.</summary>
    public override int DeviceActivator() => Device.Activator;

    /// <summary>V+0xb8, 0x41feafc: device+0x46.</summary>
    public override int DeviceLocallySelected() => Device.LocallySelected ? 1 : 0;

    /// <summary>V+0xbc, 0x41feaac: device+0x45.</summary>
    public override int DeviceDistributing() => Device.Distributing ? 1 : 0;

    /// <summary>V+0xc0, 0x41feac8.</summary>
    protected override int AfterLocalSelectWanted() => 0;

    /// <summary>V+0xc4, 0x41ff068: device+0x4a (previous position).</summary>
    public override int DevicePosition() => Device.PositionStore;

    /// <summary>V+0xc8, 0x41fece0: empty.</summary>
    protected override void Slot0C8()
    {
    }

    /// <summary>
    /// V+0xcc, 0x41feb18 "SetDeviceActive": ODS, then always deselect (+0x7c(True)). Dead code (value discarded by xor edx,edx):
    /// SystemConfiguration 7 and navigator not active → "Sending IR SimulLow" (TMLsystem +0x40(0xC0, 0xC1,
    /// device+0x36, device+0x35, 0)), otherwise "ActivateLocallySelected" (+0x78(3)).
    /// </summary>
    protected override void SetDeviceActive(int value)
    {
        Beoutils.OutputDebugString("** TPcNetMusicProxy.SetDeviceActive(" + value + ")");
        var device = Device;
        DeviceInvoke(() => device.DeactivateLocallySelected(true));
    }

    /// <summary>V+0xd0, 0x41ff044: device.+0x80.</summary>
    protected override void DeviceDeblank()
    {
        var device = Device;
        DeviceInvoke(device.Deblank);
    }

    /// <summary>V+0xd4, 0x41ff028: 0x41da9d4.</summary>
    protected override void SetDevicePosition(byte value)
    {
        var device = Device;
        DeviceInvoke(() => device.SetPosition(value));
    }

    /// <summary>
    /// V+0xd8, 0x41fee4c: ODS "Remedy 79026-BUGFIX", report "LocallySelected" (0x41f780c), log by value and
    /// device+0x46, then 0 → deselect (+0x7c(True)), otherwise select locally (+0x78(3)).
    /// </summary>
    protected override void SetDeviceLocallySelected(int value)
    {
        Beoutils.OutputDebugString("Remedy 79026-BUGFIX: " + value);
        PublishLocallySelected(value);
        var device = Device;
        if (value == 1 && device.LocallySelected)
            Beoutils.DWriteLn("Vi gen-aktiverer !!");
        if (value == 0 && !device.LocallySelected)
            Beoutils.DWriteLn("Vi dobbelt-slukker !!");
        if (value == 0 && device.LocallySelected)
            Beoutils.DWriteLn("Vi slukker");
        if (value == 1 && !device.LocallySelected)
            Beoutils.DWriteLn("Vi tænder!!");
        DeviceInvoke(() =>
        {
            if (value == 0)
                device.DeactivateLocallySelected(true);
            else
                device.ActivateLocallySelected(3);
        });
    }

    /// <summary>V+0xdc, 0x41fece4 "SetDeviceDistributing": log, then device.+0x80 (the value is not used).</summary>
    protected override void SetDeviceDistributing(int value)
    {
        Beoutils.OutputDebugString("** TPcNetMusicProxy.SetDeviceDistributing(" + value + ")");
        Beoutils.DWriteLn($"{GetType().Name}.SetDeviceDistributing: Value: {value}");
        DeviceDeblank();
    }

    /// <summary>V+0xe0, 0x41ff064: empty.</summary>
    protected override void AfterLocalSelect()
    {
    }

    /// <summary>V+0xe4, 0x41ff8e0.</summary>
    public override int DeviceAudioVideoIdent() => -1;

    /// <summary>V+0xe8, 0x41ff8e4.</summary>
    public override int DeviceVideoIdent() => -1;

    /// <summary>V+0xec, 0x41ff91c.</summary>
    public override int GetDeviceSignalWanted() => -1;

    /// <summary>V+0xf0, 0x41ff920.</summary>
    public override int Slot0F0() => -1;

    /// <summary>V+0x108, 0x41ff924: read and clear device+0x61 (sender of LINK_CONNECT_COMMAND).</summary>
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

    /// <summary>V+0xf8, 0x41ff8e8: TMlSourceProxy.ActivateSourceInTobler, then TSystem.UpdateMLDistributing (0x420af00).</summary>
    public override void ActivateSourceInTobler(bool activate)
    {
        base.ActivateSourceInTobler(activate);
        mainSystem()?.UpdateMLDistributing();
    }

    /// <summary>
    /// V+0xfc, 0x41ff65c: TMlSourceProxy.SetDistributingPropertyInSystemNode, log, UpdateMLDistributing. On:
    /// +0x2b0 = 1; if N.RADIO is locally selected, select N.MUSIC locally ("flade" follows); InfoTag timer 1000 ms on. Off:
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
            if (Admin.PCsources.Radio.LocallySelected)
            {
                var device = Device;
                DeviceInvoke(() => device.ActivateLocallySelected(3));
                Beoutils.OutputDebugString("We now select the N-music locally because the \"flade\" has to follow");
            }
            infoTimer.Interval = 1000;
            infoTimer.Enabled = true;
            Beoutils.OutputDebugString("Request INFOtags");
        }
        else
        {
            distributing = false;
            Beoutils.OutputDebugString("VI SENDER STOP-Nmusic");
            Client.Send(Ipc.NameId("PcNetMusic"), Ipc.NameId("DeactivateSound"), new byte[0x10]);
        }
    }

    /// <summary>0x41ff8c4 (name not confirmed in the original): InfoTag timer: off, RequestInfoTags.</summary>
    private void InfoTimerEvent()
    {
        infoTimer.Enabled = false;
        RequestInfoTags();
    }

    /// <summary>
    /// 0x41ff38c (name not confirmed in the original; TSystem calls it): read StatusTag, find info entry and (without
    /// checking +0x2b0 and without stopping the timer) send as texts.
    /// </summary>
    public void RequestInfoTags()
    {
        ReadStatusTag();
        var p = StatusTag.Find(InfoTagKey, 0x82D);
        if (p is null)
            return;
        if (BitConverter.ToInt32(StatusTag.Data!, p.Value) == 1)
            SendInfoTags(StatusTag.Data!, p.Value);
        StatusTag.Release(ref p);
    }

    /// <summary>
    /// V+0xa8, 0x41ff084 "OnStatusTag": TIpcSourceProxy.OnStatusTag; from the target: find info entry; ID 1 and
    /// distributed (+0x2b0) → timer off, send texts; free entry.
    /// </summary>
    protected override void IpcOnStatusTag(TBeoIpcMessage message)
    {
        base.IpcOnStatusTag(message);
        if (message.Sender != GetTargetId())
            return;
        var p = StatusTag.Find(InfoTagKey, 0x82D);
        if (p is null)
            return;
        if (BitConverter.ToInt32(StatusTag.Data!, p.Value) == 1 && distributing)
        {
            infoTimer.Enabled = false;
            SendInfoTags(StatusTag.Data!, p.Value);
        }
        StatusTag.Release(ref p);
    }

    // Part of 0x41ff084/0x41ff38c: device+0x64 = 'N.MUSIC', display text = menu name (0x41dbe4c, 0x41da9f8), then six
    // texts (kind 1 … 6) with 12-byte header via 0x41daa60.
    private void SendInfoTags(byte[] data, int p)
    {
        var header = InfoHeader(data, p, (byte)MlSource.NMusic);
        var texts = InfoTexts(data, p);
        var device = Device;
        DeviceInvoke(() =>
        {
            device.MenuNameKey = "N.MUSIC";
            device.SetDisplayText(device.GetMenuName());
            for (var kind = 1; kind <= 6; kind++)
            {
                header[0] = (byte)kind;
                device.SendStaticText(header, texts[kind - 1]);
            }
        });
    }

    /// <summary>
    /// Header of the info record (type 0x41da328, rebuild as a function for tests): [1..2] word p+0x614 (high, low), [3] kind
    /// from p+0x828 (0x41fea38), [4] source (N.MUSIC 0x7A, N.RADIO 0xA1), [5] p+0x824, [6..7] p+0x618, [8..9] p+0x620,
    /// [10..11] p+0x61c. Byte 0 is set by the caller (kind 1 … 6).
    /// </summary>
    public static byte[] InfoHeader(byte[] data, int p, byte source)
    {
        var h = new byte[12];
        h[1] = data[p + 0x615];
        h[2] = data[p + 0x614];
        h[3] = InfoMode(data[p + 0x828]);
        h[4] = source;
        h[5] = data[p + 0x824];
        h[6] = data[p + 0x619];
        h[7] = data[p + 0x618];
        h[8] = data[p + 0x621];
        h[9] = data[p + 0x620];
        h[10] = data[p + 0x61D];
        h[11] = data[p + 0x61C];
        return h;
    }

    /// <summary>0x41fea38 (name not confirmed in the original; N.RADIO has an identical copy): 0 → 2, 1 → 1, 2 → 0, 3 → 3, 4 → 4, otherwise 2.</summary>
    public static byte InfoMode(byte value) => value switch
    {
        0 => 2,
        1 => 1,
        2 => 0,
        3 => 3,
        4 => 4,
        _ => 2,
    };

    /// <summary>
    /// Texts of kinds 1 … 6: ShortStrings at p+0x304, +0x204, +0x104, +0x4, +0x624, +0x724 (0x4191218, Assumption:
    /// ShortString → AnsiString).
    /// </summary>
    public static string[] InfoTexts(byte[] data, int p) =>
        [.. ((int[])[0x304, 0x204, 0x104, 0x4, 0x624, 0x724]).Select(o => ShortString(data, p + o))];

    private static string ShortString(byte[] data, int offset) =>
        Encoding.Latin1.GetString(data, offset + 1, Math.Min(data[offset], data.Length - offset - 1));
}
