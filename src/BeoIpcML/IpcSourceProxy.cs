using System.Text;

namespace BeoIpcML;

/// <summary>
/// Original: unit IpcSourceProxy, class TIpcSourceProxy (TCustomNode, VMT 0x41f3378, size 0x220) – a participant
/// that observes a source in another program (target, e.g. "PcNetMusic"). The target is in its own name
/// ("&lt;target&gt;Proxy:&lt;id&gt;", SetTarget 0x41f3860); the proxy is open as long as the target reports "Active" = 1
/// (+0x90). The target's status messages are only logged and passed on as events.
/// </summary>
public class TIpcSourceProxy : TCustomNode
{
    private int targetActive; // +0x90

    /// <summary>
    /// Constructor V+0x2c, 0x41f3464: +0x1dc = TBeoTaggedArray (release callback 0x41f379c), TCustomNode.Create,
    /// SetVersion(0,4,1), Name = 'Proxy:' + Name, Types = 'SourceProxy', commands OnStatus (+0xa4), OnStatusTag (+0xa8),
    /// OnDisplay (+0x9c), OnVideo (+0x98), OnAudio (+0xa0), OnPicture (+0x94).
    /// </summary>
    public TIpcSourceProxy(TBeoIpc ipc)
        : base(ipc)
    {
        StatusTag = new TBeoTaggedArray { OnFree = FreeStatusTag };
        SetVersion(0, 4, 1);
        Client.ClientName = "Proxy:" + Client.ClientName;
        Client.ClientTypes = "SourceProxy";
        AddCommand("OnStatus", IpcOnStatus);
        AddCommand("OnStatusTag", IpcOnStatusTag);
        AddCommand("OnDisplay", IpcOnDisplay);
        AddCommand("OnVideo", IpcOnVideo);
        AddCommand("OnAudio", IpcOnAudio);
        AddCommand("OnPicture", IpcOnPicture);
    }

    /// <summary>Property "StatusTag" of the target (+0x1dc).</summary>
    public TBeoTaggedArray StatusTag { get; }

    /// <summary>Events OnPicture (+0x1f0), OnVideo (+0x1f8), OnDisplay (+0x200), OnAudio (+0x208), OnStatus (+0x210), OnStatusTag (+0x218).</summary>
    public Action<TIpcSourceProxy>? OnPicture { get; set; }

    public Action<TIpcSourceProxy>? OnVideo { get; set; }

    public Action<TIpcSourceProxy>? OnDisplay { get; set; }

    public Action<TIpcSourceProxy>? OnAudio { get; set; }

    public Action<TIpcSourceProxy>? OnStatus { get; set; }

    public Action<TIpcSourceProxy>? OnStatusTag { get; set; }

    /// <summary>Name of the observed source (GetTargetName 0x41f3818); TSystem compares against it.</summary>
    public string Target => GetTargetName();

    /// <summary>V+0x34, 0x41f367c: open = +0x90 is 1.</summary>
    public override bool IsOpen => targetActive == 1;

    /// <summary>V+0x90, 0x41f3688 (name not confirmed in the original): attached → name number of the target, otherwise 0.</summary>
    public virtual int GetTargetId() => IsAttached ? Ipc.NameId(GetTargetName()) : 0;

    /// <summary>0x41f36e8 (name not confirmed in the original): property "Active" of the target is 1.</summary>
    protected bool TargetIsActive()
    {
        var buffer = new byte[4];
        GetProp(GetTargetId(), Ipc.NameId("Active"), buffer);
        return BitConverter.ToInt32(buffer) == 1;
    }

    /// <summary>0x41f3818 (name not confirmed in the original): part of its own name before "Proxy" (AnsiPos), without "Proxy" the whole name.</summary>
    protected string GetTargetName() => TargetNameOf(Client.ClientName);

    /// <summary>Computation of 0x41f3818 (rebuild: as a function for tests).</summary>
    public static string TargetNameOf(string name)
    {
        var p = name.IndexOf("Proxy", StringComparison.Ordinal);
        return p >= 0 ? name[..p] : name;
    }

    /// <summary>0x41f3860 (name not confirmed in the original): enter or replace the target in Name and Types.</summary>
    protected void SetTarget(string value)
    {
        var (name, types) = TargetNamesOf(Client.ClientName, Client.ClientTypes, value);
        Client.ClientTypes = types;
        Client.ClientName = name;
    }

    /// <summary>
    /// Computation of 0x41f3860 (rebuild: as a function for tests): old = previous target; equal → nothing. old empty →
    /// old := 'Proxy', otherwise old += 'Proxy' and, if Types (case-insensitive) end with old, cut off ';' + old there. New
    /// target ≠ '' → Types += ';' + target + 'Proxy'. Name = (target + 'Proxy' if ≠ '') + rest of the name after old.
    /// </summary>
    public static (string Name, string Types) TargetNamesOf(string name, string types, string value)
    {
        var old = TargetNameOf(name);
        if (old == value)
            return (name, types);
        if (old.Length == 0)
            old = "Proxy";
        else
        {
            old += "Proxy";
            if (types.Length >= old.Length && string.Compare(types[^old.Length..], old, StringComparison.OrdinalIgnoreCase) == 0)
                types = types[..Math.Max(0, types.Length - old.Length - 1)];
        }
        if (value.Length > 0)
            types = types + ";" + value + "Proxy";
        var rest = name.Length > old.Length ? name[old.Length..] : "";
        return (value.Length == 0 ? rest : value + "Proxy" + rest, types);
    }

    /// <summary>0x41f39ec (name not confirmed in the original): Types = value + ';' + target + 'Proxy' (without target only the value).</summary>
    protected void SetTypes(string value) => Client.ClientTypes = TypesOf(GetTargetName(), value);

    /// <summary>Computation of 0x41f39ec (rebuild: as a function for tests).</summary>
    public static string TypesOf(string target, string value)
    {
        if (target.Length == 0)
            return value;
        return value.Length == 0 ? target + "Proxy" : value + ";" + target + "Proxy";
    }

    /// <summary>V+0x3c, 0x41f3730: TCustomNode.DoCreate, then DoOpen.</summary>
    protected override void ClientOpened()
    {
        base.ClientOpened();
        DoOpen();
    }

    /// <summary>V+0x44, 0x41f3744: +0x90 = target active, then TCustomNode.DoOpen.</summary>
    protected override void DoOpen()
    {
        targetActive = TargetIsActive() ? 1 : 0;
        base.DoOpen();
    }

    /// <summary>V+0x48, 0x41f3770: +0x90 = target active, then TCustomNode.DoClose.</summary>
    protected override void DoClose()
    {
        targetActive = TargetIsActive() ? 1 : 0;
        base.DoClose();
    }

    /// <summary>V+0x78, 0x41f3ac4 "OnOpen": from the target → open (0x41ef0f0).</summary>
    protected override void IpcOnOpen(TBeoIpcMessage message)
    {
        Log(message);
        if (message.Sender == GetTargetId())
            OpenNode();
    }

    /// <summary>V+0x7c, 0x41f3ae4 "OnClose": from the target → close (0x41ef114).</summary>
    protected override void IpcOnClose(TBeoIpcMessage message)
    {
        Log(message);
        if (message.Sender == GetTargetId())
            CloseNode();
    }

    /// <summary>V+0x94, 0x41f3c44 "OnPicture": from the target, from 12 bytes → log, event +0x1f0.</summary>
    protected virtual void IpcOnPicture(TBeoIpcMessage message)
    {
        Log(message);
        var d = message.Data;
        if (message.Sender != GetTargetId() || d.Length < 0x0C)
            return;
        LogFmt("OnPicture\n  Contrast: {0}; Brightness: {1}; Color: {2}", I(d, 0), I(d, 4), I(d, 8));
        OnPicture?.Invoke(this);
    }

    /// <summary>V+0x98, 0x41f3e84 "OnVideo": from the target, from 8 bytes → log, event +0x1f8.</summary>
    protected virtual void IpcOnVideo(TBeoIpcMessage message)
    {
        Log(message);
        var d = message.Data;
        if (message.Sender != GetTargetId() || d.Length < 8)
            return;
        LogFmt("OnVideo\n  Video: {0}", I(d, 0));
        OnVideo?.Invoke(this);
    }

    /// <summary>V+0x9c, 0x41f3b94 "OnDisplay": from the target, from 12 bytes → log, event +0x200.</summary>
    protected virtual void IpcOnDisplay(TBeoIpcMessage message)
    {
        Log(message);
        var d = message.Data;
        if (message.Sender != GetTargetId() || d.Length < 0x0C)
            return;
        LogFmt("OnDisplay\n  Hidden: {0}; Window: {1}, Fullscreen: {2}", I(d, 0), I(d, 4), I(d, 8));
        OnDisplay?.Invoke(this);
    }

    /// <summary>V+0xa0, 0x41f3b04 "OnAudio": from the target, from 8 bytes → log, event +0x208.</summary>
    protected virtual void IpcOnAudio(TBeoIpcMessage message)
    {
        Log(message);
        var d = message.Data;
        if (message.Sender != GetTargetId() || d.Length < 8)
            return;
        LogFmt("OnAudio\n  Type1: {0}; Type2: {1}", I(d, 0), I(d, 4));
        OnAudio?.Invoke(this);
    }

    /// <summary>V+0xa4, 0x41f3cf4 "OnStatus": from the target, from 0x120 bytes → log (8 Int, ShortString at +0x20), event +0x210.</summary>
    protected virtual void IpcOnStatus(TBeoIpcMessage message)
    {
        Log(message);
        var d = message.Data;
        if (message.Sender != GetTargetId() || d.Length < 0x120)
            return;
        var formatted = Encoding.Latin1.GetString(d, 0x21, Math.Min(d[0x20], d.Length - 0x21));
        LogFmt("OnStatus\n  Position: {0}; MediaPosition: {1}; Activity: {2}; Blanking: {3}; Tuning: {4}; RecordingSource: {5}; " +
            "RecordingTarget: {6}; Random: {7}; Formatted: {8}",
            I(d, 0), I(d, 4), I(d, 8), I(d, 0x0C), I(d, 0x10), I(d, 0x14), I(d, 0x18), I(d, 0x1C), formatted);
        OnStatus?.Invoke(this);
    }

    /// <summary>V+0xa8, 0x41f3e60 "OnStatusTag": read StatusTag without sender check, event +0x218.</summary>
    protected virtual void IpcOnStatusTag(TBeoIpcMessage message)
    {
        Log(message);
        ReadStatusTag();
        OnStatusTag?.Invoke(this);
    }

    /// <summary>
    /// 0x41f37ac (name not confirmed in the original): attached → fetch a copy of the target's property "StatusTag"
    /// (0x41ef004) and adopt it (TBeoTaggedArray.Update; invalid content → EBeoException).
    /// </summary>
    protected void ReadStatusTag()
    {
        if (!IsAttached)
            return;
        if (GetPropRaw(GetTargetId(), Ipc.NameId("StatusTag")) is { } data)
            StatusTag.Update(data);
    }

    // 0x41f379c: release callback of the StatusTag buffer (FreeMem 0x41ef03c); in .NET without a task.
    private static void FreeStatusTag(byte[] data)
    {
    }

    private static int I(byte[] d, int offset) => BitConverter.ToInt32(d, offset);
}
