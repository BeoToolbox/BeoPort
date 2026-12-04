using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;

namespace BeoIpcML;

/// <summary>Event OnKeyDown/OnKeyUp/OnKeyPress/OnKeyDeadPress (Sender, Data, var Handled).</summary>
public delegate void TCustomNodeKeyEvent(TCustomNode sender, byte[] data, ref bool handled);

/// <summary>
/// Original: unit CustomNode, class TCustomNode (VMT 0x41eea4c, parent TComponent) – common base of the
/// participants of BeoIpcML.exe. Unit, class and parent name come from the type information; the method names
/// of this class are not in the original (names chosen sensibly here, address per method).
/// Rebuild-specific: every command handler writes the incoming message with <see cref="Log(TBeoIpcMessage)"/> to the
/// console; messages without a command likewise (OnDispatch of the participant, not set in the original).
/// </summary>
public abstract class TCustomNode
{
    // Version (+0x28/+0x2C/+0x30), property "Version" (12 bytes).
    private readonly int[] version = new int[3];

    /// <summary>
    /// Constructor 0x41eeb10: participant with unique name '%.8x%.8x%.8x%.8x' (process, thread, object address,
    /// GetTickCount; instead of the object address the hash of the object), events OnOpen/OnClose and the base commands.
    /// <paramref name="ipc"/> is the database to which <see cref="Attach"/> attaches the participant (seam of the
    /// rebuild; in the original the main form sets Ipc).
    /// </summary>
    protected TCustomNode(TBeoIpc ipc)
    {
        Ipc = ipc;
        Client = new TBeoIpcClient();
        Client.ClientName = $"{Environment.ProcessId:x8}{GetCurrentThreadId():x8}{RuntimeHelpers.GetHashCode(Client):x8}{Environment.TickCount:x8}";
        Client.OnOpen = _ => ClientOpened();
        Client.OnClose = _ => ClientClosed();
        Client.OnDispatch = (_, message) => Log(message);
        AddCommand("Create", IpcCreate);
        AddCommand("Destroy", IpcDestroy);
        AddCommand("Open", IpcOpen);
        AddCommand("Close", IpcClose);
        AddCommand("KeyDown", IpcKeyDown);
        AddCommand("KeyUp", IpcKeyUp);
        AddCommand("KeyPress", IpcKeyPress);
        AddCommand("KeyDeadPress", IpcKeyDeadPress);
        AddCommand("OnCreate", IpcOnCreate);
        AddCommand("OnDestroy", IpcOnDestroy);
        AddCommand("OnDied", IpcOnDied);
        AddCommand("OnOpen", IpcOnOpen);
        AddCommand("OnClose", IpcOnClose);
    }

    /// <summary>Name of the participant.</summary>
    public string ClientName => Client.ClientName;

    /// <summary>The participant in the shared database (field +0x24).</summary>
    public TBeoIpcClient Client { get; }

    protected TBeoIpc Ipc { get; }

    /// <summary>Message Create/Destroy/Open/Close currently being processed (fields +0x34/+0x38/+0x3C/+0x40).</summary>
    protected TBeoIpcMessage? CreateMessage { get; private set; }

    protected TBeoIpcMessage? DestroyMessage { get; private set; }

    protected TBeoIpcMessage? OpenMessage { get; private set; }

    protected TBeoIpcMessage? CloseMessage { get; private set; }

    /// <summary>Events OnCreate (+0x48), OnDestroy (+0x50), OnOpen (+0x58), OnClose (+0x60).</summary>
    public Action<TCustomNode>? OnCreate { get; set; }

    public Action<TCustomNode>? OnDestroy { get; set; }

    public Action<TCustomNode>? OnOpen { get; set; }

    public Action<TCustomNode>? OnClose { get; set; }

    /// <summary>OnLog (+0x68).</summary>
    public Action<TCustomNode, string>? OnLog { get; set; }

    /// <summary>OnKeyDown (+0x70), OnKeyUp (+0x78), OnKeyPress (+0x80), OnKeyDeadPress (+0x88).</summary>
    public TCustomNodeKeyEvent? OnKeyDown { get; set; }

    public TCustomNodeKeyEvent? OnKeyUp { get; set; }

    public TCustomNodeKeyEvent? OnKeyPress { get; set; }

    public TCustomNodeKeyEvent? OnKeyDeadPress { get; set; }

    /// <summary>
    /// Seam of the rebuild: SetIpc (0x41eef18) with the database from the constructor. The participant opens,
    /// followed by <see cref="ClientOpened"/>.
    /// </summary>
    public void Attach() => Client.SetIpc(Ipc);

    /// <summary>0x41eef24: set version; attached → property "Version" silently (12 bytes). Name not confirmed in the original.</summary>
    protected bool SetVersion(int a, int b, int c)
    {
        version[0] = a;
        version[1] = b;
        version[2] = c;
        if (IsAttached)
            SetPropQuiet(Client.Id, Ipc.NameId("Version"), Ints(version));
        return true;
    }

    /// <summary>VMT +0x30, 0x41eef08: participant opened.</summary>
    public virtual bool IsAttached => Client.Active;

    /// <summary>VMT +0x34 (abstract): node opened.</summary>
    public abstract bool IsOpen { get; }

    /// <summary>VMT +0x3C, 0x41ef12c (OnOpen of the participant): version silently, OnCreate to all, event OnCreate.</summary>
    protected virtual void ClientOpened()
    {
        if (!IsAttached)
            return;
        SetPropQuiet(Client.Id, Ipc.NameId("Version"), Ints(version));
        Client.Send(0, Ipc.NameId("OnCreate"), []);
        OnCreate?.Invoke(this);
    }

    /// <summary>VMT +0x40, 0x41ef1b8 (OnClose of the participant): close node, OnDestroy to all, event OnDestroy.</summary>
    protected virtual void ClientClosed()
    {
        if (!IsAttached)
            return;
        CloseNode();
        Client.Send(0, Ipc.NameId("OnDestroy"), []);
        OnDestroy?.Invoke(this);
    }

    /// <summary>VMT +0x44, 0x41ef214: open → "Active" = 1 silently, OnOpen without data to all, event OnOpen.</summary>
    protected virtual void DoOpen()
    {
        if (!IsOpen)
            return;
        SetPropQuiet(Client.Id, Ipc.NameId("Active"), Ints(1));
        Client.Send(0, Ipc.NameId("OnOpen"), []);
        OnOpen?.Invoke(this);
    }

    /// <summary>VMT +0x48, 0x41ef2a0: closed and attached → "Active" = 0 silently, OnClose without data to all, event OnClose.</summary>
    protected virtual void DoClose()
    {
        if (IsOpen || !IsAttached)
            return;
        SetPropQuiet(Client.Id, Ipc.NameId("Active"), Ints(0));
        Client.Send(0, Ipc.NameId("OnClose"), []);
        OnClose?.Invoke(this);
    }

    /// <summary>0x41ef0f0: attached and not open → DoOpen.</summary>
    protected void OpenNode()
    {
        if (IsAttached && !IsOpen)
            DoOpen();
    }

    /// <summary>0x41ef114: open → DoClose.</summary>
    protected void CloseNode()
    {
        if (IsOpen)
            DoClose();
    }

    /// <summary>VMT +0x4C, 0x41ef338 "Create": call → empty result, otherwise OnCreate to the sender.</summary>
    protected virtual void IpcCreate(TBeoIpcMessage message)
    {
        Log(message);
        CreateMessage = message;
        if (!TBeoIpcClient.IsNotCall(message))
            Result(message, []);
        else
            Reply(message, "OnCreate", []);
        CreateMessage = null;
    }

    /// <summary>VMT +0x50, 0x41ef3d8 "Destroy": like closing the participant (node closed, OnDestroy to all).</summary>
    protected virtual void IpcDestroy(TBeoIpcMessage message)
    {
        Log(message);
        DestroyMessage = message;
        ClientClosed();
        DestroyMessage = null;
    }

    /// <summary>VMT +0x54, 0x41ef41c "Open": open → call: empty result, otherwise OnOpen to the sender; otherwise DoOpen.</summary>
    protected virtual void IpcOpen(TBeoIpcMessage message)
    {
        OpenMessage = message;
        if (IsOpen)
        {
            if (!TBeoIpcClient.IsNotCall(message))
                Result(message, []);
            else
                Reply(message, "OnOpen", []);
        }
        else
        {
            DoOpen();
        }
        OpenMessage = null;
    }

    /// <summary>VMT +0x58, 0x41ef4cc "Close": open → DoClose.</summary>
    protected virtual void IpcClose(TBeoIpcMessage message)
    {
        CloseMessage = message;
        if (IsOpen)
            DoClose();
        CloseMessage = null;
    }

    /// <summary>VMT +0x5C, 0x41ef51c "KeyDown".</summary>
    protected virtual void IpcKeyDown(TBeoIpcMessage message) => IpcKey(message, OnKeyDown);

    /// <summary>VMT +0x60, 0x41ef584 "KeyUp".</summary>
    protected virtual void IpcKeyUp(TBeoIpcMessage message) => IpcKey(message, OnKeyUp);

    /// <summary>VMT +0x64, 0x41ef5ec "KeyPress".</summary>
    protected virtual void IpcKeyPress(TBeoIpcMessage message) => IpcKey(message, OnKeyPress);

    /// <summary>VMT +0x68, 0x41ef65c "KeyDeadPress".</summary>
    protected virtual void IpcKeyDeadPress(TBeoIpcMessage message) => IpcKey(message, OnKeyDeadPress);

    /// <summary>VMT +0x6C, 0x41ef6cc "OnCreate" (empty).</summary>
    protected virtual void IpcOnCreate(TBeoIpcMessage message) => Log(message);

    /// <summary>VMT +0x70 "OnDestroy" (empty).</summary>
    protected virtual void IpcOnDestroy(TBeoIpcMessage message) => Log(message);

    /// <summary>VMT +0x74 "OnDied" (empty).</summary>
    protected virtual void IpcOnDied(TBeoIpcMessage message) => Log(message);

    /// <summary>VMT +0x78 "OnOpen" (empty).</summary>
    protected virtual void IpcOnOpen(TBeoIpcMessage message) => Log(message);

    /// <summary>VMT +0x7C, 0x41ef6dc "OnClose" (empty).</summary>
    protected virtual void IpcOnClose(TBeoIpcMessage message) => Log(message);

    /// <summary>VMT +0x80, 0x41ef8dc: KeyDeadPress synchronously to <paramref name="target"/>.</summary>
    public virtual bool SendKeyDeadPress(int target, int a, int b, int c, int d, int e) => SendKey(target, "KeyDeadPress", a, b, c, d, e);

    /// <summary>VMT +0x84, 0x41ef6e0.</summary>
    public virtual bool SendKeyDown(int target, int a, int b, int c, int d, int e) => SendKey(target, "KeyDown", a, b, c, d, e);

    /// <summary>VMT +0x88, 0x41ef830.</summary>
    public virtual bool SendKeyPress(int target, int a, int b, int c, int d, int e) => SendKey(target, "KeyPress", a, b, c, d, e);

    /// <summary>VMT +0x8C, 0x41ef788.</summary>
    public virtual bool SendKeyUp(int target, int a, int b, int c, int d, int e) => SendKey(target, "KeyUp", a, b, c, d, e);

    /// <summary>
    /// 0x41eef84: read a participant's property into <paramref name="buffer"/> (missing rest = 0). Not attached
    /// or not present → False, buffer unchanged.
    /// </summary>
    protected bool GetProp(int clientId, int nameId, byte[] buffer)
    {
        if (!IsAttached || Ipc.GetProperty(clientId, nameId) is not { } value)
            return false;
        if (buffer.Length > value.Length)
            Array.Clear(buffer);
        value.AsSpan(0, Math.Min(buffer.Length, value.Length)).CopyTo(buffer);
        return true;
    }

    /// <summary>0x41ef004: copy of the property (FreeProp 0x41ef03c is dropped in .NET).</summary>
    protected byte[]? GetPropRaw(int clientId, int nameId) => IsAttached ? Ipc.GetProperty(clientId, nameId) : null;

    /// <summary>0x41ef054: set property silently (only when attached).</summary>
    protected bool SetPropQuiet(int clientId, int nameId, ReadOnlySpan<byte> data) =>
        IsAttached && Ipc.SetProperty(clientId, nameId, data);

    /// <summary>0x41ef08c: set property silently and report the value as <paramref name="onNameId"/> to all.</summary>
    protected bool SetPropNotify(int clientId, int nameId, int onNameId, ReadOnlySpan<byte> data)
    {
        if (!IsAttached)
            return false;
        var result = SetPropQuiet(clientId, nameId, data);
        Client.Send(0, onNameId, data);
        return result;
    }

    /// <summary>Short form of 0x41ef08c for the own participant with name (rebuild).</summary>
    protected bool SetPropNotify(string name, ReadOnlySpan<byte> data, string onName) =>
        SetPropNotify(Client.Id, Ipc.NameId(name), Ipc.NameId(onName), data);

    /// <summary>Short form of 0x41ef054 for the own participant with name (rebuild).</summary>
    protected void SetQuietly(string name, byte[] value) => SetPropQuiet(Client.Id, Ipc.NameId(name), value);

    /// <summary>
    /// Short form of 0x41eef84 with name (rebuild): always <paramref name="size"/> bytes, missing parts or a missing
    /// participant yield zeros.
    /// </summary>
    protected byte[] GetProperty(string clientName, string propertyName, int size)
    {
        var buffer = new byte[size];
        GetProp(Ipc.NameId(clientName), Ipc.NameId(propertyName), buffer);
        return buffer;
    }

    /// <summary>0x41eedf0: text to OnLog.</summary>
    protected void Log(string text) => OnLog?.Invoke(this, text);

    /// <summary>0x41eee08: formatted text to OnLog; invalid format → 'Illegal Format String: ' + Format.</summary>
    protected void LogFmt(string format, params object[] args)
    {
        string text;
        try
        {
            text = string.Format(format, args);
        }
        catch (FormatException)
        {
            text = "Illegal Format String: " + format;
        }
        Log(text);
    }

    /// <summary>Reply to the sender of a message (Client.Send to Msg.sender). Name not confirmed in the original.</summary>
    protected void Reply(TBeoIpcMessage message, string messageName, byte[] data) =>
        Client.Send(message.Sender, Ipc.NameId(messageName), data);

    /// <summary>Result of a synchronous call (Client.Result 0x41ee8b4; like the original always returns False).</summary>
    protected bool Result(TBeoIpcMessage message, byte[] data) => Client.Result(message, data);

    /// <summary>Message with data to all (Client.Send(0, …)). Name not confirmed in the original.</summary>
    protected void Notify(string messageName, byte[] data) => Client.Send(0, Ipc.NameId(messageName), data);

    /// <summary>Message without data to all. Name not confirmed in the original.</summary>
    protected void Notify(string messageName) => Client.Send(0, Ipc.NameId(messageName), []);

    /// <summary>Register a command at the participant (Client.AddCommand 0x41ee73c with handler of this node).</summary>
    protected void AddCommand(string name, Action<TBeoIpcMessage> handler) =>
        Client.AddCommand(name, (_, message) => handler(message));

    /// <summary>Write an incoming message to the console (rebuild-specific).</summary>
    protected void Log(TBeoIpcMessage message) =>
        Console.WriteLine($"{DateTime.Now:HH:mm:ss.fff} {Label(message.Sender)} -> {ClientName}: {Label(message.Name)} [{Convert.ToHexString(message.Data)}]");

    protected static byte[] Ints(params int[] values) => MemoryMarshal.AsBytes(values.AsSpan()).ToArray();

    // 0x41ef51c ff.: data ≥ 0x14 and event → event(Self, data, h); only on a call result 4 bytes (1/0).
    private void IpcKey(TBeoIpcMessage message, TCustomNodeKeyEvent? handler)
    {
        Log(message);
        var handled = false;
        if (message.Data.Length >= 0x14 && handler is not null)
            handler(this, message.Data, ref handled);
        if (!TBeoIpcClient.IsNotCall(message))
            Result(message, Ints(handled ? 1 : 0));
    }

    // 0x41ef6e0 ff.: 20 bytes {a..e} synchronously (Block = False, 1000 ms); success if the result starts with 1.
    private bool SendKey(int target, string name, int a, int b, int c, int d, int e)
    {
        if (!IsAttached)
            return false;
        var ok = Client.Call(target, Ipc.NameId(name), false, 1000, Ints(a, b, c, d, e), out var result);
        return ok && result is { Length: >= 4 } && BitConverter.ToInt32(result) == 1;
    }

    private string Label(int id) => id == 0 ? "alle" : Ipc.IdToName(id) is { Length: > 0 } name ? name : $"0x{id:X}";

    [DllImport("kernel32.dll")]
    private static extern uint GetCurrentThreadId();
}
