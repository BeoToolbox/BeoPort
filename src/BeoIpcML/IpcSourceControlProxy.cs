namespace BeoIpcML;

/// <summary>
/// Original: unit IpcSourceControlProxy, class TIpcSourceControlProxy (TCustomNode, VMT 0x41f1934, size 0xA8) –
/// observes the participant "SourceControl" (BeoPlayer). Open as long as it reports "Active" = 1. The main form
/// hooks its event OnClose (+0x60) to Application.Terminate (0x4215e5c): if SourceControl closes, BeoIpcML ends.
/// </summary>
public sealed class TIpcSourceControlProxy : TCustomNode
{
    private bool targetActive;  // +0x90
    private int sourceControl;  // +0x94 name number "SourceControl"
    private int focused;        // +0x98 property "Focused" of SourceControl

    /// <summary>
    /// Constructor V+0x2c, 0x41f1a1c: TCustomNode.Create, SetVersion(0,4,1), Name = 'SourceControlProxy:' + Name, Types =
    /// 'SourceControlProxy', command OnFocused (0x41f1c84).
    /// </summary>
    public TIpcSourceControlProxy(TBeoIpc ipc)
        : base(ipc)
    {
        SetVersion(0, 4, 1);
        Client.ClientName = "SourceControlProxy:" + Client.ClientName;
        Client.ClientTypes = "SourceControlProxy";
        AddCommand("OnFocused", IpcOnFocused);
    }

    /// <summary>Event OnFocused (+0xa0/+0xa4); in the original not set outside this unit.</summary>
    public Action<TIpcSourceControlProxy>? OnFocused { get; set; }

    /// <summary>Property "Focused" of SourceControl at the last open (+0x98; OnFocused does not update it).</summary>
    public int Focused => focused;

    /// <summary>V+0x34, 0x41f1b24: Byte +0x90.</summary>
    public override bool IsOpen => targetActive;

    /// <summary>0x41f1b2c (name not confirmed in the original): property "Active" of SourceControl (+0x94) is 1.</summary>
    private bool TargetActive()
    {
        var buffer = new byte[4];
        GetProp(sourceControl, Ipc.NameId("Active"), buffer);
        return BitConverter.ToInt32(buffer) == 1;
    }

    /// <summary>V+0x3c, 0x41f1b70: +0x94 = NameId('SourceControl'), TCustomNode.DoCreate, DoOpen.</summary>
    protected override void ClientOpened()
    {
        sourceControl = Ipc.NameId("SourceControl");
        base.ClientOpened();
        DoOpen();
    }

    /// <summary>V+0x40, 0x41f1bb4: TCustomNode.DoDestroy, +0x94 = 0.</summary>
    protected override void ClientClosed()
    {
        base.ClientClosed();
        sourceControl = 0;
    }

    /// <summary>V+0x44, 0x41f1bc8: +0x90 = SourceControl active, +0x98 = its "Focused", TCustomNode.DoOpen.</summary>
    protected override void DoOpen()
    {
        targetActive = TargetActive();
        var buffer = new byte[4];
        GetProp(Ipc.NameId("SourceControl"), Ipc.NameId("Focused"), buffer);
        focused = BitConverter.ToInt32(buffer);
        base.DoOpen();
    }

    /// <summary>V+0x48, 0x41f1c40: +0x90 = SourceControl active, TCustomNode.DoClose.</summary>
    protected override void DoClose()
    {
        targetActive = TargetActive();
        base.DoClose();
    }

    /// <summary>V+0x78, 0x41f1c5c "OnOpen": from SourceControl → open.</summary>
    protected override void IpcOnOpen(TBeoIpcMessage message)
    {
        Log(message);
        if (message.Sender == sourceControl)
            OpenNode();
    }

    /// <summary>V+0x7c, 0x41f1c70 "OnClose": from SourceControl → close.</summary>
    protected override void IpcOnClose(TBeoIpcMessage message)
    {
        Log(message);
        if (message.Sender == sourceControl)
            CloseNode();
    }

    /// <summary>
    /// 0x41f1c84 "OnFocused" (name not confirmed in the original): attached, from SourceControl, from 4 bytes → log
    /// with the name of the name number in Data[0] (0x41eb044), event +0xa0.
    /// </summary>
    private void IpcOnFocused(TBeoIpcMessage message)
    {
        Log(message);
        if (!IsAttached || message.Sender != sourceControl || message.Data.Length < 4)
            return;
        LogFmt("OnFocused\n  Focused: {0}", Ipc.IdToName(BitConverter.ToInt32(message.Data, 0)));
        OnFocused?.Invoke(this);
    }
}
