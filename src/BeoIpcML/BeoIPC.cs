using System.Runtime.InteropServices;
using System.Text;
using Microsoft.Win32;

// Original: unit BeoIPC (D:\Source\Trunk\SharedIpc\BeoIpc\BeoIPC.pas), compiled into BeoIpcML.exe
// (0x41e93a4–0x41ee9fc). Classes TBeoIpcNameItem, TBeoIpc, TBeoIpcCommands, TBeoIpcCommandItem and TBeoIpcClient
// from the type information.
//
// Database "BeoIpc.<group>": Head (fixed 0x10C: name 0x100, id 0xCF, Generation, data size of the Body) and
// Body.<Generation> (fixed 0x1C: Generation, number counter, message counter, reference to participant "Debug",
// process list, participant list, name list). Records in the Body: process (0x14: next, no, Generation, hwnd, wake counter),
// participant (0x1C: next, number, process reference, wake flag, type list, queue, properties),
// property (length+0x10: next, number, length, data), message (data+0x24: next, reply flag, target, name,
// sender, sequence no, tick, length, data from +0x20).
//
// Rebuild: the original holds pointers (+0x40 process record, +0x50 fixed Body area, Client +0x30) and rebuilds them after
// every remap; the rebuild computes throughout with references (offset to H) and reads H on every access.
namespace BeoIpcML;

/// <summary>
/// Copy of a message block (original: PBeoIpcMessage, local buffer from GetMemRetry). Target, Name and Sender
/// are name numbers.
/// </summary>
public sealed class TBeoIpcMessage(int next, int flag, int target, int name, int sender, int serial, int tick, byte[] data)
{
    /// <summary>+0x00: for synchronous calls reference to the call block.</summary>
    public int Next { get; } = next;

    /// <summary>+0x04 reply flag: ≠ 0 = synchronous call that still expects a result (local copy only).</summary>
    public int Flag { get; internal set; } = flag;

    public int Target { get; } = target;

    public int Name { get; } = name;

    public int Sender { get; } = sender;

    public int Serial { get; } = serial;

    public int Tick { get; } = tick;

    public byte[] Data { get; } = data;

    // Read header + data of a block in the database (original: Move(M^, Buf, M.Len+$24)).
    internal static unsafe TBeoIpcMessage Read(byte* block)
    {
        var m = (int*)block;
        var data = new byte[m[7]];
        new ReadOnlySpan<byte>(block + 0x20, data.Length).CopyTo(data);
        return new TBeoIpcMessage(m[0], m[1], m[2], m[3], m[4], m[5], m[6], data);
    }
}

/// <summary>Entry of the name cache (original: TBeoIpcNameItem, VMT 0x41e9454).</summary>
public sealed class TBeoIpcNameItem(string name, int id)
{
    public int Id { get; } = id;          // +0x04

    public string Name { get; } = name;   // +0x08
}

/// <summary>
/// Shared database of the B&amp;O programs (original: TBeoIpc, VMT 0x41e94c4, parent TComponent).
/// </summary>
public sealed unsafe class TBeoIpc : IDisposable
{
    private const string SourceFile = @"D:\Source\Trunk\SharedIpc\BeoIpc\BeoIPC.pas";
    private const int HeadFixed = 0x10C, BodyFixed = 0x1C;
    private const uint Infinite = TBeoMutex.Infinite;

    // Fields of the fixed Body area (offset to the start of the fixed area).
    private const int FGeneration = 0, FCounter = 4, FSerial = 8, FDebug = 0xC, FProcesses = 0x10, FClients = 0x14, FNames = 0x18;

    private static readonly Encoding Ansi = Encoding.Latin1;

    private readonly uint wmNotify;                                       // +0x24
    private readonly uint wmCall;                                         // +0x28
    private bool damaged;                                                 // +0x2C
    private readonly TBeoMutex mutex = new();                             // +0x30
    private readonly TBeoMutex processMutex = new();                      // +0x34
    private int processRecord;                                            // +0x3C (reference to own process record)
    private readonly TBeoProcessMemory head = new();                      // +0x44
    private byte* headData;                                               // +0x48
    private readonly TBeoProcessMemory body = new();                      // +0x4C
    private int bodyData;                                                 // +0x50 (as reference)
    private readonly List<TBeoIpcClient> clients = [];                    // +0x54
    private readonly Dictionary<string, TBeoIpcNameItem> cache = new(StringComparer.Ordinal); // +0x58
    private string groupName = "";                                        // +0x60
    private string clientDiedName = "OnDied", clientAttachName = "OnAttach", clientDetachName = "OnDetach"; // +0x68/+0x70/+0x78
    private int clientDiedId, clientAttachId, clientDetachId;             // +0x64/+0x6C/+0x74
    private int debugClientId, debugNotifyId, debugCallId, debugResultId, debugPropertyId; // +0x7C/+0x84/+0x8C/+0x94/+0x9C

    /// <summary>Constructor 0x41ea2e8.</summary>
    public TBeoIpc()
    {
        wmNotify = RegisterWindowMessageW("WM_BEOIPC_NOTIFY");
        wmCall = RegisterWindowMessageW("WM_BEOIPC_CALL");
        MessageWindow = new TBeoMessageWindow { OnMessage = MessageHandler };
    }

    /// <summary>Invisible message window (field +0x5C).</summary>
    public TBeoMessageWindow MessageWindow { get; }

    /// <summary>Own process number (field +0x38).</summary>
    public int ProcessNumber { get; private set; }

    /// <summary>Database open (field +0xA4).</summary>
    public bool Active { get; private set; }

    /// <summary>GroupName (+0x60, setter 0x41ea5a8): on change close first.</summary>
    public string GroupName
    {
        get => groupName;
        set
        {
            if (value != groupName)
                Close();
            groupName = value;
        }
    }

    /// <summary>ClientDiedName (+0x68, setter 0x41ea5d0).</summary>
    public string ClientDiedName
    {
        get => clientDiedName;
        set
        {
            clientDiedName = value;
            if (Active)
                clientDiedId = NameId(value);
        }
    }

    /// <summary>ClientAttachName (+0x70, setter 0x41ea608).</summary>
    public string ClientAttachName
    {
        get => clientAttachName;
        set
        {
            clientAttachName = value;
            if (Active)
                clientAttachId = NameId(value);
        }
    }

    /// <summary>ClientDetachName (+0x78, setter 0x41ea640).</summary>
    public string ClientDetachName
    {
        get => clientDetachName;
        set
        {
            clientDetachName = value;
            if (Active)
                clientDetachId = NameId(value);
        }
    }

    /// <summary>DebugClientName (+0x80), number at open.</summary>
    public string DebugClientName { get; set; } = "Debug";

    /// <summary>DebugNotifyName (+0x88).</summary>
    public string DebugNotifyName { get; set; } = "OnNotify";

    /// <summary>DebugCallName (+0x90).</summary>
    public string DebugCallName { get; set; } = "OnCall";

    /// <summary>DebugResultName (+0x98).</summary>
    public string DebugResultName { get; set; } = "OnResult";

    /// <summary>DebugPropertyName (+0xA0).</summary>
    public string DebugPropertyName { get; set; } = "OnProperty";

    /// <summary>OnOpen (+0xA8).</summary>
    public Action<TBeoIpc>? OnOpen { get; set; }

    /// <summary>OnClose (+0xB0).</summary>
    public Action<TBeoIpc>? OnClose { get; set; }

    /// <summary>OnDamaged (+0xB8): database unusable at open or refresh and closed.</summary>
    public Action<TBeoIpc>? OnDamaged { get; set; }

    internal uint NotifyMessage => wmNotify;

    // ---- Opening and closing ----

    /// <summary>
    /// 0x41ea678: open or create the database, enter the process, open own participants. With
    /// <paramref name="keepLocked"/> the main mutex stays locked afterwards. Name not confirmed in the original.
    /// </summary>
    public bool Open(bool keepLocked)
    {
        if (Active)
        {
            if (keepLocked)
                mutex.Lock(Infinite);
            return true;
        }

        damaged = true;
        var n = groupName.ToUpperInvariant();
        Retry(() => mutex.Open($"BeoIpc.{n}.Mutex"));
        mutex.Lock(Infinite);
        try
        {
            head.Open($"BeoIpc.{n}.Head", mutex, HeadFixed, 0);
            headData = head.FixedData();
            if (head.FixedSize() != HeadFixed)
                return false;
            if (HeadInt(0x100) == 0)
            {
                // New: name, id 0xCF, Generation 1, data size of the Body 0x4000.
                var bytes = Ansi.GetBytes(n);
                var length = Math.Min(bytes.Length, 0x100);
                new ReadOnlySpan<byte>(bytes, 0, length).CopyTo(new Span<byte>(headData, length));
                headData[length] = 0;
                HeadInt(0x100) = 0xCF;
                HeadInt(0x104) = 1;
                HeadInt(0x108) = 0x4000;
                body.Open($"BeoIpc.{n}.Body.{HeadInt(0x104)}", mutex, BodyFixed, HeadInt(0x108));
                bodyData = body.PtrToOffset(body.FixedData());
                if (body.FixedSize() != BodyFixed || F(FGeneration) != 0)
                    return false;
                F(FGeneration) = HeadInt(0x104);
            }
            else
            {
                if (HeadInt(0x100) != 0xCF)
                    return false;
                if (HeadName() != n)
                    return false;
                body.Open($"BeoIpc.{n}.Body.{HeadInt(0x104)}", mutex, BodyFixed, HeadInt(0x108));
                bodyData = body.PtrToOffset(body.FixedData());
                if (body.FixedSize() != BodyFixed || F(FGeneration) != HeadInt(0x104))
                    return false;
            }

            F(FCounter)++;
            ProcessNumber = F(FCounter);
            var existed = false;
            Retry(() => processMutex.Open($"BeoIpc.{n}.Mutex.{ProcessNumber}", out existed));
            processMutex.Lock(Infinite);
            if (existed)
                return false;
            Retry(MessageWindow.Open);
            processRecord = AddProcess();
            Active = true;
            damaged = false;
            clientDiedId = NameId(clientDiedName);
            clientAttachId = NameId(clientAttachName);
            clientDetachId = NameId(clientDetachName);
            debugClientId = NameId(DebugClientName);
            debugNotifyId = NameId(DebugNotifyName);
            debugCallId = NameId(DebugCallName);
            debugResultId = NameId(DebugResultName);
            debugPropertyId = NameId(DebugPropertyName);
            Cleanup();
            OnOpen?.Invoke(this);

            if (Active)
            {
                var ok = true;
                foreach (var client in clients.ToArray())
                {
                    ok = client.Open();
                    if (!ok)
                        break;
                }
                if (ok)
                {
                    foreach (var client in clients.ToArray())
                        client.OnOpen?.Invoke(client);
                }
                else
                {
                    foreach (var client in clients.ToArray())
                        client.Close();
                    OnClose?.Invoke(this);
                    Active = false;
                }
            }
        }
        finally
        {
            if (Active)
            {
                if (!keepLocked)
                    mutex.UnLock();
            }
            else
            {
                if (processRecord != 0)
                {
                    var record = processRecord;
                    processRecord = 0;
                    RemoveProcess(record);
                }
                MessageWindow.Close();
                body.Close();
                head.Close();
                processMutex.Close();
                mutex.Close();
                bodyData = 0;
                headData = null;
                if (damaged)
                    OnDamaged?.Invoke(this);
            }
        }
        return Active;
    }

    /// <summary>
    /// 0x41eada4: detach. Own participants get OnClose and are closed (OnDetach to all), the
    /// process record is removed. As long as no other program has mapped the current Body Generation,
    /// the other programs are woken one after another (otherwise the Body would vanish with the last handle).
    /// Result True only if the database was already closed. Name not confirmed in the original.
    /// </summary>
    public bool Close()
    {
        var wasClosed = !Active;
        if (wasClosed)
            return true;
        Lock(Infinite);
        try
        {
            try
            {
                foreach (var client in clients.ToArray())
                {
                    if (client.Active)
                        client.OnClose?.Invoke(client);
                }
                OnClose?.Invoke(this);
            }
            finally
            {
                foreach (var client in clients.ToArray())
                    client.Close();
            }
        }
        finally
        {
            var woken = new List<int>();
            while (true)
            {
                RefreshBody();
                if (processRecord != 0)
                {
                    var record = processRecord;
                    processRecord = 0;
                    RemoveProcess(record);
                }
                Cleanup();

                // Has another program mapped the current Generation (or is there none left)?
                var entry = F(FProcesses);
                while (entry != 0)
                {
                    if (B(entry + 8) == HeadInt(0x104))
                    {
                        entry = 0;
                        break;
                    }
                    if (B(entry) == 0)
                        break;
                    entry = B(entry);
                }
                if (entry == 0)
                    break;

                // No: wake the next program not yet woken and wait until it has mapped.
                entry = F(FProcesses);
                while (woken.Contains(entry))
                {
                    entry = B(entry);
                    if (entry == 0)
                    {
                        woken.Clear();
                        entry = F(FProcesses);
                    }
                }
                woken.Add(entry);
                var window = (nint)B(entry + 0xC);
                var number = B(entry + 4);
                while (mutex.GetLocked())
                    Unlock();
                SendMessageTimeoutW(window, wmNotify, number, 0, 1, 200, out _);
                Lock(Infinite);
            }

            MessageWindow.Close();
            body.Close();
            head.Close();
            processMutex.Close();
            mutex.Close();
            cache.Clear();
            bodyData = 0;
            headData = null;
            Active = false;
        }
        return wasClosed;
    }

    /// <summary>Destroy 0x41ea4fc: Close; detach all participants from the database; free objects.</summary>
    public void Dispose()
    {
        Close();
        while (clients.Count > 0)
            clients[0].SetIpc(null);
        MessageWindow.Dispose();
        body.Dispose();
        head.Dispose();
        processMutex.Dispose();
        mutex.Dispose();
    }

    /// <summary>0x41eb2f0: not open → False, otherwise lock the main mutex. Name not confirmed in the original.</summary>
    public bool Lock(uint timeout = Infinite) => Active && mutex.Lock(timeout);

    /// <summary>0x41eb308. Name not confirmed in the original.</summary>
    public void Unlock() => mutex.UnLock();

    // ---- Body: refresh and grow ----

    /// <summary>
    /// 0x41e9d30 (Assert 0x254): if another program has grown the Body (Head Generation ≠ Body Generation),
    /// map the new Body. If it then does not fit, close the database and report OnDamaged. Name not confirmed in the original.
    /// </summary>
    internal void RefreshBody()
    {
        if (!mutex.GetLocked())
            throw Assertion(0x254);
        if (HeadInt(0x104) == F(FGeneration))
            return;
        body.Remap($"BeoIpc.{HeadName()}.Body.{HeadInt(0x104)}", HeadInt(0x108));
        UpdatePointers();
        if (body.FixedSize() == BodyFixed && F(FGeneration) == HeadInt(0x104))
            return;

        damaged = true;
        foreach (var client in clients)
            client.Active = false;
        MessageWindow.Close();
        body.Close();
        head.Close();
        processMutex.Close();
        mutex.Close();
        processRecord = 0;
        bodyData = 0;
        headData = null;
        Active = false;
        OnDamaged?.Invoke(this);
    }

    /// <summary>
    /// 0x41e9c48 (Assert 0x240/0x242): mapping after remap; the own process record takes over the Body Generation
    /// (from this other programs see at close that the new Body is held). Name not confirmed in the original.
    /// </summary>
    private void UpdatePointers()
    {
        if (!mutex.GetLocked())
            throw Assertion(0x240);
        bodyData = body.PtrToOffset(body.FixedData());
        if (HeadInt(0x104) != F(FGeneration))
            throw Assertion(0x242);
        if (processRecord != 0)
            B(processRecord + 8) = F(FGeneration);
        foreach (var client in clients)
            client.UpdateRecord();
    }

    /// <summary>
    /// 0x41e9ff8 (Assert 0x29E/0x2B3/0x2B8): request a block in the Body; if there is no space, create a new Generation:
    /// data size = previous region size + (L + 0x4000) rounded down to 0x4000, map Body.&lt;Gen&gt; anew
    /// (Relocate), then wake the other programs. Result is a reference. Name not confirmed in the original.
    /// </summary>
    private int AllocBody(int length)
    {
        AssertLocked(0x29E);
        var p = body.Alloc(length);
        if (p != null)
            return body.PtrToOffset(p);

        HeadInt(0x104)++;
        HeadInt(0x108) = body.MappedSize() + ((length + 0x4000) & ~0x3FFF);
        var name = $"BeoIpc.{HeadName()}.Body.{HeadInt(0x104)}";
        Retry(() => body.Remap(name, HeadInt(0x108)));
        bodyData = body.PtrToOffset(body.FixedData());
        if (body.FixedSize() != BodyFixed)
            throw Assertion(0x2B3);
        F(FGeneration) = HeadInt(0x104);
        UpdatePointers();
        p = body.Alloc(length);
        if (p == null)
            throw Assertion(0x2B8);
        NotifyProcesses();
        return body.PtrToOffset(p);
    }

    /// <summary>
    /// 0x41e9f0c (Assert 0x27F): wake every program that has not yet mapped the new Generation and is not already
    /// woken, with WM_BEOIPC_NOTIFY (wParam = process number, lParam = 0). Name not confirmed in the original.
    /// </summary>
    private void NotifyProcesses()
    {
        AssertLocked(0x27F);
        Cleanup();
        for (var entry = F(FProcesses); entry != 0;)
        {
            var next = B(entry);
            if (HeadInt(0x104) != B(entry + 8) && B(entry + 0x10) == 0)
            {
                B(entry + 0x10)++;
                PostMessageW((nint)B(entry + 0xC), wmNotify, B(entry + 4), 0);
            }
            entry = next;
        }
    }

    /// <summary>0x41ea254 (Assert 0x2C2). Name not confirmed in the original.</summary>
    private void FreeBody(int reference)
    {
        AssertLocked(0x2C2);
        body.Free(body.OffsetToPtr(reference));
    }

    // ---- Names ----

    /// <summary>
    /// 0x41eb100: get or assign the number for a name. Empty, "*" or closed → 0. Only self-created
    /// names go into the cache. Name not confirmed in the original.
    /// </summary>
    public int NameId(string value)
    {
        if (value.Length == 0 || value == "*" || !Active)
            return 0;
        var key = value.ToUpperInvariant();
        if (cache.TryGetValue(key, out var item))
            return item.Id;

        int id;
        Lock(Infinite);
        try
        {
            RefreshBody();
            for (var entry = F(FNames); entry != 0; entry = B(entry))
            {
                if (string.Equals(ReadString(entry + 8), value, StringComparison.OrdinalIgnoreCase))
                    return B(entry + 4);
            }

            var bytes = Ansi.GetBytes(value);
            var e = AllocBody(bytes.Length + 13);
            F(FCounter)++;
            B(e + 4) = F(FCounter);
            new ReadOnlySpan<byte>(bytes).CopyTo(new Span<byte>(body.OffsetToPtr(e + 8), bytes.Length));
            *(body.OffsetToPtr(e + 8) + bytes.Length) = 0;
            B(e) = F(FNames);
            F(FNames) = e;
            id = B(e + 4);
        }
        finally
        {
            Unlock();
        }
        cache[key] = new TBeoIpcNameItem(value, id);
        return id;
    }

    /// <summary>0x41eb044: name for a number; '' at 0, closed or unknown. Name not confirmed in the original.</summary>
    public string IdToName(int id)
    {
        if (id == 0 || !Active)
            return "";
        Lock(Infinite);
        try
        {
            RefreshBody();
            for (var entry = F(FNames); entry != 0; entry = B(entry))
            {
                if (B(entry + 4) == id)
                    return ReadString(entry + 8);
            }
            return "";
        }
        finally
        {
            Unlock();
        }
    }

    // ---- Records ----

    /// <summary>0x41ecbdc (Assert 0x7FD): link the own process record in at the front. Name not confirmed in the original.</summary>
    private int AddProcess()
    {
        AssertLocked(0x7FD);
        var p = AllocBody(0x14);
        B(p + 4) = ProcessNumber;
        B(p + 8) = F(FGeneration);
        B(p + 0xC) = (int)MessageWindow.Handle;
        B(p) = F(FProcesses);
        F(FProcesses) = p;
        return p;
    }

    /// <summary>0x41ecca4 (Assert 0x80F): unlink and free the process record. Name not confirmed in the original.</summary>
    private void RemoveProcess(int p)
    {
        AssertLocked(0x80F);
        Unlink(bodyData + FProcesses, p);
        FreeBody(p);
    }

    /// <summary>
    /// 0x41ecd7c (Assert 0x82D): create a participant record; type list (count, numbers, 4 bytes behind) as a separate
    /// block. Name not confirmed in the original.
    /// </summary>
    internal int AddClient(int[] types, bool link)
    {
        AssertLocked(0x82D);
        var t = 0;
        if (types.Length > 0)
        {
            var size = types.Length * 4 + 8;
            t = AllocBody(size);
            B(t) = types.Length;
            for (var i = 0; i < types.Length; i++)
                B(t + 4 + 4 * i) = types[i];
            B(t + 4 + 4 * types.Length) = 0; // Original: uninitialized memory from GetMem
        }
        var c = AllocBody(0x1C);
        B(c + 8) = processRecord;
        B(c + 0x10) = t;
        if (link)
        {
            B(c) = F(FClients);
            F(FClients) = c;
        }
        return c;
    }

    /// <summary>0x41ece7c (Assert 0x84A): free participant record and type list. Body+0xC (Debug) stays. Name not confirmed in the original.</summary>
    internal void RemoveClient(int c, bool unlink)
    {
        AssertLocked(0x84A);
        if (unlink)
            Unlink(bodyData + FClients, c);
        var types = B(c + 0x10);
        FreeBody(c);
        if (types != 0)
            FreeBody(types);
    }

    /// <summary>0x41eb934 (Assert 0x57F): participant record for a name number, otherwise 0. Lock required. Name not confirmed in the original.</summary>
    public int FindClient(int id)
    {
        AssertLocked(0x57F);
        for (var c = F(FClients); c != 0; c = B(c))
        {
            if (B(c + 4) == id)
                return c;
        }
        return 0;
    }

    /// <summary>0x41eb9f0 (Assert 0x593). Name not confirmed in the original.</summary>
    private int FindProperty(int c, int id)
    {
        AssertLocked(0x593);
        for (var e = B(c + 0x18); e != 0; e = B(e))
        {
            if (B(e + 4) == id)
                return e;
        }
        return 0;
    }

    /// <summary>0x41ecf74 (Assert 0x869): create a property record, link it in at the front. Name not confirmed in the original.</summary>
    private int AddProperty(int c, int length, bool link)
    {
        AssertLocked(0x869);
        var e = AllocBody(length + 0x10);
        if (link)
        {
            B(e) = B(c + 0x18);
            B(c + 0x18) = e;
        }
        return e;
    }

    /// <summary>0x41ed044 (Assert 0x87B). Name not confirmed in the original.</summary>
    internal void RemoveProperty(int c, int e, bool unlink)
    {
        AssertLocked(0x87B);
        if (unlink)
            Unlink(c + 0x18, e);
        FreeBody(e);
    }

    /// <summary>
    /// 0x41ed130 (Assert 0x89A/0x89C): create a message block (length + 0x24), set tick and length, with
    /// <paramref name="link"/> to the end of the queue of <paramref name="c"/>. Name not confirmed in the original.
    /// </summary>
    private int NewMsg(int c, int length, bool link)
    {
        AssertLocked(0x89A);
        if (link && c == 0)
            throw Assertion(0x89C);
        var m = AllocBody(length + 0x24);
        B(m + 0x18) = Environment.TickCount;
        B(m + 0x1C) = length;
        if (link)
        {
            if (B(c + 0x14) == 0)
            {
                B(c + 0x14) = m;
            }
            else
            {
                var last = B(c + 0x14);
                while (B(last) != 0)
                    last = B(last);
                B(last) = m;
            }
        }
        return m;
    }

    /// <summary>0x41ed264 (Assert 0x8B7). Name not confirmed in the original.</summary>
    internal void RemoveMessage(int c, int m, bool unlink)
    {
        AssertLocked(0x8B7);
        if (unlink)
            Unlink(c + 0x14, m);
        FreeBody(m);
    }

    // Unlink a record from a singly linked list (loops in 0x41ecca4, 0x41ece7c, 0x41ed044, 0x41ed264).
    private void Unlink(int head, int entry)
    {
        var current = B(head);
        if (current == 0)
            return;
        if (current == entry)
        {
            B(head) = B(entry);
            return;
        }
        for (; B(current) != 0; current = B(current))
        {
            if (B(current) == entry)
            {
                B(current) = B(entry);
                return;
            }
        }
    }

    /// <summary>
    /// 0x41eb514 (Assert 0x51F): wake a participant if it is not already woken: wake flag and wake counter +1,
    /// PostMessage(hwnd, WM_BEOIPC_NOTIFY, process number, participant number). Name not confirmed in the original.
    /// </summary>
    private void Wake(int c)
    {
        AssertLocked(0x51F);
        if (B(c + 0xC) != 0)
            return;
        B(c + 0xC)++;
        var p = B(c + 8);
        B(p + 0x10)++;
        PostMessageW((nint)B(p + 0xC), wmNotify, B(p + 4), B(c + 4));
    }

    // ---- Liveness check ----

    /// <summary>
    /// 0x41eb5c8 (Assert 0x537): a program is alive as long as its process mutex exists (CreateMutex reports 183).
    /// Otherwise remove its participants including messages and properties, delete the process record and for each
    /// participant OnDied (sender = participant) to all. Name not confirmed in the original.
    /// </summary>
    private bool CheckProcess(int p)
    {
        AssertLocked(0x537);
        if (B(p + 4) == ProcessNumber)
            return true;
        var existed = false;
        var probe = new TBeoMutex();
        Retry(() => probe.Open($"BeoIpc.{HeadName()}.Mutex.{B(p + 4)}", out existed));
        probe.Dispose();
        if (existed)
            return true;

        var died = new List<int>();
        for (var c = F(FClients); c != 0;)
        {
            var next = B(c);
            if (B(c + 8) == p)
            {
                died.Add(B(c + 4));
                for (var m = B(c + 0x14); m != 0; m = B(c + 0x14))
                    RemoveMessage(c, m, true);
                for (var e = B(c + 0x18); e != 0; e = B(c + 0x18))
                    RemoveProperty(c, e, true);
                RemoveClient(c, true);
            }
            c = next;
        }
        RemoveProcess(p);
        foreach (var id in died)
            Notify(id, 0, clientDiedId, []);
        return false;
    }

    /// <summary>0x41eb86c: is the participant's program alive? Name not confirmed in the original.</summary>
    private bool IsAlive(int c) => CheckProcess(B(c + 8));

    /// <summary>0x41eb888 (Assert 0x56E): check all process records. Name not confirmed in the original.</summary>
    internal void Cleanup()
    {
        AssertLocked(0x56E);
        for (var p = F(FProcesses); p != 0;)
        {
            var next = B(p);
            CheckProcess(p);
            p = next;
        }
    }

    // ---- Properties ----

    /// <summary>
    /// 0x41ebabc: read a participant's property (without liveness check); null if the participant or
    /// property does not exist. Name not confirmed in the original.
    /// </summary>
    public byte[]? GetProperty(int clientId, int nameId)
    {
        Lock(Infinite);
        try
        {
            RefreshBody();
            var c = FindClient(clientId);
            if (c == 0)
                return null;
            var e = FindProperty(c, nameId);
            if (e == 0)
                return null;
            var value = new byte[B(e + 8)];
            new ReadOnlySpan<byte>(body.OffsetToPtr(e + 0xC), value.Length).CopyTo(value);
            return value;
        }
        finally
        {
            Unlock();
        }
    }

    /// <summary>
    /// 0x41ebb7c: create or replace a property (only for a living participant). Others learn nothing of it;
    /// only "Debug" gets OnProperty (sender = name number of the property, sequence no 0, value + 0x24 zero bytes).
    /// Name not confirmed in the original.
    /// </summary>
    public bool SetProperty(int clientId, int nameId, ReadOnlySpan<byte> data)
    {
        Lock(Infinite);
        try
        {
            RefreshBody();
            var c = FindClient(clientId);
            if (c == 0 || !IsAlive(c))
                return false;
            var old = FindProperty(c, nameId);
            if (old != 0)
                RemoveProperty(c, old, true);
            var e = AddProperty(c, data.Length, true);
            B(e + 4) = nameId;
            B(e + 8) = data.Length;
            data.CopyTo(new Span<byte>(body.OffsetToPtr(e + 0xC), data.Length));

            if (F(FDebug) != 0 && debugClientId != clientId)
            {
                var m = NewMsg(F(FDebug), data.Length + 0x24, true);
                B(m + 0x10) = nameId;
                B(m + 8) = debugClientId;
                B(m + 0xC) = debugPropertyId;
                data.CopyTo(new Span<byte>(body.OffsetToPtr(m + 0x20), data.Length));
                Wake(F(FDebug));
            }
            return true;
        }
        finally
        {
            Unlock();
        }
    }

    // ---- Messages ----

    /// <summary>
    /// 0x41ed550 "Notify": to one participant (alive) or with target 0 to all. The sequence number only increases if there
    /// is at least one recipient; without recipient False.
    /// </summary>
    public bool Notify(int sender, int target, int name, ReadOnlySpan<byte> data)
    {
        if (!Active)
            throw new EBeoException($"{nameof(TBeoIpc)}.Notify: Not active");
        Lock(Infinite);
        try
        {
            RefreshBody();
            var result = false;
            if (target != 0)
            {
                var c = FindClient(target);
                if (c != 0 && IsAlive(c))
                {
                    result = true;
                    F(FSerial)++;
                    Deliver(c, F(FSerial), sender, name, data);
                }
            }
            else
            {
                Cleanup();
                for (var c = F(FClients); c != 0;)
                {
                    var next = B(c);
                    if (!result)
                    {
                        result = true;
                        F(FSerial)++;
                    }
                    Deliver(c, F(FSerial), sender, name, data);
                    c = next;
                }
            }
            return result;
        }
        finally
        {
            Unlock();
        }
    }

    /// <summary>
    /// 0x41ed878 "NotifyAll": to all participants that have one of the types (a type 0 matches all).
    /// </summary>
    public bool NotifyAll(int sender, int[] types, int name, ReadOnlySpan<byte> data)
    {
        if (!Active)
            throw new EBeoException($"{nameof(TBeoIpc)}.NotifyAll: Not active");
        Lock(Infinite);
        try
        {
            RefreshBody();
            // 0x41ed74c
            var result = false;
            Cleanup();
            for (var c = F(FClients); c != 0;)
            {
                var next = B(c);
                var match = types.Contains(0);
                var t = B(c + 0x10);
                if (!match && t != 0)
                {
                    for (var i = 0; i < B(t) && !match; i++)
                        match = types.Contains(B(t + 4 + 4 * i));
                }
                if (match)
                {
                    if (!result)
                    {
                        result = true;
                        F(FSerial)++;
                    }
                    Deliver(c, F(FSerial), sender, name, data);
                }
                c = next;
            }
            return result;
        }
        finally
        {
            Unlock();
        }
    }

    /// <summary>
    /// 0x41ed350 / 0x41ed618: append the message to the participant's queue and wake it; "Debug" gets
    /// a copy of the whole block as OnNotify (sequence no 0) if neither sender nor recipient is "Debug".
    /// Name not confirmed in the original.
    /// </summary>
    private void Deliver(int c, int serial, int sender, int name, ReadOnlySpan<byte> data)
    {
        var m = NewMsg(c, data.Length, true);
        B(m + 8) = B(c + 4);
        B(m + 0x10) = sender;
        B(m + 0xC) = name;
        B(m + 0x14) = serial;
        data.CopyTo(new Span<byte>(body.OffsetToPtr(m + 0x20), data.Length));
        Wake(c);
        if (F(FDebug) != 0 && sender != debugClientId && B(c + 4) != debugClientId)
            DebugCopy(m, data.Length + 0x24, sender, debugNotifyId);
    }

    // Copy of a block to "Debug" (common part of 0x41ed350 and 0x41ed964).
    private void DebugCopy(int m, int length, int sender, int name)
    {
        var d = NewMsg(F(FDebug), length, true);
        B(d + 0x10) = sender;
        B(d + 8) = debugClientId;
        B(d + 0xC) = name;
        B(d + 0x14) = 0;
        Buffer.MemoryCopy(body.OffsetToPtr(m), body.OffsetToPtr(d + 0x20), length, length);
        Wake(F(FDebug));
    }

    /// <summary>
    /// 0x41ed964 "Call": synchronous call. The call block does not go into the queue but, as lParam of
    /// WM_BEOIPC_CALL, directly to the recipient's window (BeoSendMessage). Result True if it was accepted,
    /// even without result data.
    /// </summary>
    public bool Call(int sender, int target, int name, bool block, int timeout, ReadOnlySpan<byte> data, out byte[]? result)
    {
        result = null;
        if (!Active)
            throw new EBeoException($"{nameof(TBeoIpc)}.Call: Not active");
        if (mutex.GetLocked())
            throw new EBeoException($"{nameof(TBeoIpc)}.Call: Locked");

        nint window;
        int number, serial, mo;
        Lock(Infinite);
        try
        {
            RefreshBody();
            var c = FindClient(target);
            if (c == 0 || !IsAlive(c))
                return false;
            var p = B(c + 8);
            number = B(p + 4);
            window = B(p + 0xC);
            F(FSerial)++;
            serial = F(FSerial);
            mo = NewMsg(0, data.Length, false);
            B(mo + 0x14) = serial;
            B(mo) = mo;
            B(mo + 4) = -1;
            B(mo + 0x10) = sender;
            B(mo + 8) = target;
            B(mo + 0xC) = name;
            B(mo + 0x1C) = data.Length;
            data.CopyTo(new Span<byte>(body.OffsetToPtr(mo + 0x20), data.Length));
            if (F(FDebug) != 0 && debugClientId != sender && debugClientId != target)
            {
                var d = NewMsg(F(FDebug), data.Length + 0x24, true);
                B(d + 0x10) = sender;
                B(d + 8) = debugClientId;
                B(d + 0xC) = debugCallId;
                Buffer.MemoryCopy(body.OffsetToPtr(mo), body.OffsetToPtr(d + 0x20), B(d + 0x1C), B(d + 0x1C));
                Wake(F(FDebug));
            }
        }
        finally
        {
            Unlock();
        }

        var r = mutex.GetLocked() ? 0 : BeoMediaCommunication.BeoSendMessage(window, wmCall, number, mo, block, timeout);

        Lock(Infinite);
        try
        {
            RefreshBody();
            var ok = r == mo;
            var header = new byte[0x24];
            if (ok && B(mo + 4) == 0)
            {
                var a = B(mo);
                ok = B(a) == mo;
                if (ok)
                {
                    if (F(FDebug) != 0)
                        new ReadOnlySpan<byte>(body.OffsetToPtr(a), 0x24).CopyTo(header);
                    if (B(a + 0x1C) > 0)
                    {
                        result = new byte[B(a + 0x1C)];
                        new ReadOnlySpan<byte>(body.OffsetToPtr(a + 0x20), result.Length).CopyTo(result);
                    }
                    RemoveMessage(0, a, false);
                }
            }
            RemoveMessage(0, mo, false);

            if (F(FDebug) != 0 && debugClientId != sender && debugClientId != target)
            {
                if (result is null)
                {
                    // +0 and +0x18 remain undetermined in the original (stack content); here 0.
                    BitConverter.TryWriteBytes(header.AsSpan(4), -1);
                    BitConverter.TryWriteBytes(header.AsSpan(8), sender);
                    BitConverter.TryWriteBytes(header.AsSpan(0xC), name);
                    BitConverter.TryWriteBytes(header.AsSpan(0x10), target);
                    BitConverter.TryWriteBytes(header.AsSpan(0x14), serial);
                    BitConverter.TryWriteBytes(header.AsSpan(0x1C), 0);
                }
                var length = result?.Length ?? 0;
                var d = NewMsg(F(FDebug), length + 0x24, true);
                B(d + 0x10) = sender;
                B(d + 8) = debugClientId;
                B(d + 0xC) = debugResultId;
                header.CopyTo(new Span<byte>(body.OffsetToPtr(d + 0x20), 0x24));
                result?.CopyTo(new Span<byte>(body.OffsetToPtr(d + 0x20 + 0x24), length));
                Wake(F(FDebug));
            }
            return ok;
        }
        finally
        {
            Unlock();
        }
    }

    /// <summary>
    /// 0x41eddb4: result of a synchronous call. Only if the (local) message still has a reply flag:
    /// clear the flag, create the result block, the call block then points to it, ReplyMessage(reference to call) releases
    /// the caller. Always returns False. Name not confirmed in the original.
    /// </summary>
    public bool IpcResult(int clientId, TBeoIpcMessage message, ReadOnlySpan<byte> data)
    {
        if (!Active || message.Flag == 0)
            return false;
        message.Flag = 0;
        Lock(Infinite);
        try
        {
            RefreshBody();
            var r = NewMsg(0, data.Length, false);
            B(r) = message.Next;
            B(r + 8) = message.Sender;
            B(r + 0x10) = clientId;
            B(r + 0xC) = message.Name;
            B(r + 0x14) = message.Serial;
            B(r + 0x1C) = data.Length;
            data.CopyTo(new Span<byte>(body.OffsetToPtr(r + 0x20), data.Length));
            var a = message.Next;
            B(a + 4) = 0;
            B(a) = r;
        }
        finally
        {
            Unlock();
        }
        ReplyMessage(message.Next);
        return false;
    }

    // ---- Window messages ----

    /// <summary>
    /// 0x41eb320 (OnMessage of the message window): WM_BEOIPC_NOTIFY with participant number → empty its queue,
    /// without → only decrement the wake counter (after RefreshBody, so the program maps a new Body);
    /// WM_BEOIPC_CALL → copy the call block and deliver it to the participant. Name not confirmed in the original.
    /// </summary>
    private void MessageHandler(ref TMessage message, ref bool handled)
    {
        if (!Active || (int)message.WParam != ProcessNumber)
            return;
        if (message.Msg == wmNotify)
        {
            handled = true;
            message.Result = message.WParam;
            if (message.LParam != 0)
            {
                foreach (var client in clients.ToArray())
                {
                    if (client.Active && client.Id == (int)message.LParam)
                    {
                        client.Drain();
                        return;
                    }
                }
            }
            Lock(Infinite);
            try
            {
                RefreshBody();
                if (B(processRecord + 0x10) != 0)
                    B(processRecord + 0x10)--;
            }
            finally
            {
                Unlock();
            }
        }
        else if (message.Msg == wmCall)
        {
            handled = true;
            message.Result = message.LParam;
            TBeoIpcClient? receiver = null;
            TBeoIpcMessage? copy = null;
            Lock(Infinite);
            try
            {
                RefreshBody();
                var m = (int)message.LParam;
                if (B(m) == m)
                {
                    foreach (var client in clients)
                    {
                        if (client.Id == B(m + 8))
                        {
                            receiver = client;
                            copy = TBeoIpcMessage.Read(body.OffsetToPtr(m));
                            break;
                        }
                    }
                }
            }
            finally
            {
                Unlock();
            }
            if (copy is not null)
                receiver!.DeliverIfOpen(copy);
        }
    }

    /// <summary>0x41eb2d8: participant into the own list. Name not confirmed in the original.</summary>
    internal void AddClientObject(TBeoIpcClient client) => clients.Add(client);

    /// <summary>0x41eb2e4. Name not confirmed in the original.</summary>
    internal void RemoveClientObject(TBeoIpcClient client) => clients.Remove(client);

    /// <summary>For TBeoIpcClient: wake counter of the own process record (reference +0x10). Name not confirmed in the original.</summary>
    internal ref int ProcessWakeCount => ref B(processRecord + 0x10);

    internal int DebugClientId => debugClientId;

    internal int ClientAttachId => clientAttachId;

    internal int ClientDetachId => clientDetachId;

    internal ref int DebugRecord => ref F(FDebug);

    internal string HeadName()
    {
        if (headData == null)
            throw new EBeoException("Access violation: Head is not open");
        var length = 0;
        while (length < 0x100 && headData[length] != 0)
            length++;
        return Ansi.GetString(headData, length);
    }

    internal ref int Record(int reference) => ref B(reference);

    internal TBeoIpcMessage ReadMessage(int reference) => TBeoIpcMessage.Read(body.OffsetToPtr(reference));

    // ---- Starting programs and waiting for participants ----

    /// <summary>
    /// VMT +0x30, 0x41ec4e8: provide a participant; if it is not running and nobody is currently starting it
    /// (mutex BeoIpc.e.&lt;path&gt;) and the program is not running (BeoIpc.a.&lt;path&gt;), start it from the registry
    /// and wait up to <paramref name="timeout"/> for the participant.
    /// Assumption/original: the run mutex of every program is named Global\BeoIpc.a.&lt;path&gt;, here it is checked
    /// without Global\ (different namespaces since Vista) – so in the original.
    /// </summary>
    public bool Launch(string clientName, string parameters, int timeout)
    {
        if (Active && WaitClient(NameId(clientName), 0, null))
            return true;
        if (!RegLookup(clientName, out var application, out _))
            return false;
        var path = application.Replace('\\', '/');
        var starting = new TBeoMutex();
        starting.Open($"BeoIpc.e.{path}");
        var result = !starting.Lock(1000);
        if (!result)
        {
            var running = new TBeoMutex();
            running.Open($"BeoIpc.a.{path}");
            result = !running.Lock(1000);
            running.Dispose();
        }
        TBeoProcess? process = null;
        if (!result)
        {
            process = new TBeoProcess();
            result = process.Execute(application, parameters);
        }
        if (result && Active)
            result = WaitClient(NameId(clientName), timeout, process);
        process?.Dispose();
        starting.Dispose();
        return result;
    }

    /// <summary>VMT +0x34, 0x41ec774: like <see cref="Launch"/>, without waiting.</summary>
    public bool LaunchAsync(string clientName, string parameters)
    {
        if (Active && WaitClient(NameId(clientName), 0, null))
            return true;
        if (!RegLookup(clientName, out var application, out _))
            return false;
        var path = application.Replace('\\', '/');
        var starting = new TBeoMutex();
        starting.Open($"BeoIpc.e.{path}");
        var result = !starting.Lock(1000);
        if (!result)
        {
            var running = new TBeoMutex();
            running.Open($"BeoIpc.a.{path}");
            result = !running.Lock(1000);
            running.Dispose();
        }
        if (!result)
            result = TBeoProcess.ExecuteAsync(application, parameters);
        starting.Dispose();
        return result;
    }

    /// <summary>
    /// 0x41ec9c4: does the participant exist (alive)? Otherwise wait up to <paramref name="timeout"/> for its event
    /// BeoIpc.&lt;group&gt;.Client.&lt;no&gt; (or the end of the started process) and check once again.
    /// Name not confirmed in the original.
    /// </summary>
    public bool WaitClient(int id, int timeout, TBeoProcess? process)
    {
        if (id == 0)
            return false;
        while (true)
        {
            TBeoEvent signal;
            Lock(Infinite);
            try
            {
                RefreshBody();
                var c = FindClient(id);
                var result = c != 0 && IsAlive(c);
                if (result || timeout == 0)
                    return result;
                signal = new TBeoEvent();
                var name = $"BeoIpc.{HeadName()}.Client.{id}";
                Retry(() => signal.Open(name, true, false, out _));
            }
            finally
            {
                Unlock();
            }
            if (process is null)
                signal.Wait((uint)timeout);
            else
                BeoMediaCommunication.BeoWaitForMultipleObjects([signal.Handle, process.Handle], false, (uint)timeout);
            timeout = 0;
            signal.Dispose();
        }
    }

    /// <summary>0x41ecbcc. Name not confirmed in the original.</summary>
    public bool WaitClient(int id, int timeout) => WaitClient(id, timeout, null);

    /// <summary>0x41ecbd4 = WaitClient(Id, 0, nil). Name not confirmed in the original.</summary>
    public bool ClientExists(int id) => WaitClient(id, 0, null);

    /// <summary>
    /// 0x41ebe94: read HKCU\Software\Bang &amp; Olufsen\BeoIpc\&lt;group&gt;\&lt;participant&gt;: Application
    /// (upper case, full path) and Parameters ("k=v;k=v"). Exceptions are swallowed. Name not confirmed in the original.
    /// </summary>
    public bool RegLookup(string clientName, out string application, out Dictionary<string, string> parameters)
    {
        application = "";
        parameters = [];
        if (groupName.Length == 0)
            return false;
        try
        {
            using var key = Registry.CurrentUser.OpenSubKey($@"Software\Bang & Olufsen\BeoIpc\{groupName}\{clientName}");
            if (key is null)
                return false;
            application = key.GetValue("Application") as string ?? "";
            if (application.Length > 0)
                application = Path.GetFullPath(application).ToUpperInvariant();
            foreach (var part in (key.GetValue("Parameters") as string ?? "").Split(';'))
            {
                var equals = part.IndexOf('=');
                parameters[equals < 0 ? "" : part[..equals]] = equals < 0 ? part : part[(equals + 1)..];
            }
            return true;
        }
        catch (Exception)
        {
            return false;
        }
    }

    /// <summary>
    /// 0x41ec0f8/0x41ec160: for each participant from <paramref name="clientNames"/> (';') enter the first existing
    /// program path from <paramref name="exeNames"/> (';', next to the own EXE) as Application.
    /// Name not confirmed in the original.
    /// </summary>
    public bool RegisterApplication(string clientNames, string exeNames)
    {
        if (groupName.Length == 0)
            return false;
        foreach (var exe in exeNames.Split(';'))
        {
            var path = FindExeFile(exe);
            if (path.Length == 0)
                continue;
            using (Registry.CurrentUser.CreateSubKey(@"Software\Bang & Olufsen"))
            using (Registry.CurrentUser.CreateSubKey(@"Software\Bang & Olufsen\BeoIpc"))
            using (Registry.CurrentUser.CreateSubKey($@"Software\Bang & Olufsen\BeoIpc\{groupName}"))
            {
            }
            foreach (var client in clientNames.Split(';'))
            {
                using var key = Registry.CurrentUser.CreateSubKey($@"Software\Bang & Olufsen\BeoIpc\{groupName}\{client}");
                key.SetValue("Application", path);
                key.SetValue("Parameters", "");
            }
            return true;
        }
        return false;
    }

    /// <summary>
    /// 0x41e9b5c: directory of the own EXE + name in upper case, otherwise only the name; '' if not present.
    /// Assumption: ExpandUNCFileName = full path (local drives). Name not confirmed in the original.
    /// </summary>
    private static string FindExeFile(string name)
    {
        var own = Path.Combine(Path.GetDirectoryName(Environment.ProcessPath) ?? "", name.ToUpperInvariant());
        if (File.Exists(own))
            return Path.GetFullPath(own);
        return File.Exists(name) ? Path.GetFullPath(name) : "";
    }

    // ---- Unit initialization ----

    private static TBeoMutex? appMutex; // [0x421c80c]

    /// <summary>
    /// Unit init 0x41ee9e4 → 0x41ebcd8: lock the run mutex Global\BeoIpc.a.&lt;EXE path upper case, '\'→'/'&gt; for 500 ms;
    /// if that fails, it is released again. Name not confirmed in the original.
    /// </summary>
    public static void UnitInitialization()
    {
        if (appMutex is not null)
            return;
        appMutex = new TBeoMutex();
        var exe = Path.GetFullPath(Environment.ProcessPath ?? "").ToUpperInvariant().Replace('\\', '/');
        appMutex.Open($@"Global\BeoIpc.a.{exe}");
        if (!appMutex.Lock(500))
        {
            appMutex.Dispose();
            appMutex = null;
        }
    }

    /// <summary>Unit final 0x41ee9a8 → 0x41ebe84: FreeAndNil. Name not confirmed in the original.</summary>
    public static void UnitFinalization()
    {
        appMutex?.Dispose();
        appMutex = null;
    }

    // ---- Helpers ----

    // Repeat until it succeeds (original: try … except Sleep(1000) in a loop).
    private static void Retry(Action action)
    {
        while (true)
        {
            try
            {
                action();
                return;
            }
            catch (Exception)
            {
                Thread.Sleep(1000);
            }
        }
    }

    private void AssertLocked(int line)
    {
        if (!mutex.GetLocked() || HeadInt(0x104) != F(FGeneration))
            throw Assertion(line);
    }

    private static EAssertionFailed Assertion(int line) => new($"Assertion failure ({SourceFile}, line {line})");

    // Accesses to Head and Body. After closing (also in the damage branch of RefreshBody) the pointers are nil; the
    // original then runs into an EAccessViolation that the VCL catches. .NET cannot catch access violations beyond the first
    // 64 KB and ends the process, hence a catchable exception here.
    private ref int HeadInt(int offset)
    {
        if (headData == null)
            throw new EBeoException("Access violation: Head is not open");
        return ref *(int*)(headData + offset);
    }

    private ref int F(int field) => ref B(bodyData + field);

    private ref int B(int reference)
    {
        if (body.H == null)
            throw new EBeoException("Access violation: Body is not open");
        return ref *(int*)body.OffsetToPtr(reference);
    }

    private string ReadString(int reference)
    {
        var p = body.OffsetToPtr(reference);
        var length = 0;
        while (p[length] != 0)
            length++;
        return Ansi.GetString(p, length);
    }

    [DllImport("user32.dll", CharSet = CharSet.Unicode)]
    private static extern uint RegisterWindowMessageW(string name);

    [DllImport("user32.dll")]
    private static extern bool PostMessageW(nint window, uint message, nint wParam, nint lParam);

    [DllImport("user32.dll")]
    private static extern nint SendMessageTimeoutW(nint window, uint message, nint wParam, nint lParam, uint flags, uint timeout, out nint result);

    [DllImport("user32.dll")]
    private static extern bool ReplyMessage(nint result);
}

/// <summary>Commands of a participant (original: TBeoIpcCommands, VMT 0x41e97e4, parent TOwnedCollection).</summary>
public sealed class TBeoIpcCommands(TBeoIpcClient owner) : List<TBeoIpcCommandItem>
{
    public TBeoIpcClient Owner { get; } = owner;

    /// <summary>TCollection.Add.</summary>
    public TBeoIpcCommandItem Add()
    {
        var item = new TBeoIpcCommandItem(this);
        Add(item);
        return item;
    }

    /// <summary>TCollection.GetNamePath (for GetNamePath of the items).</summary>
    public string GetNamePath() => "Commands";
}

/// <summary>One command (original: TBeoIpcCommandItem, VMT 0x41e9884, parent TCollectionItem).</summary>
public sealed class TBeoIpcCommandItem(TBeoIpcCommands? collection)
{
    /// <summary>Name number (+0x0C), assigned when the participant opens.</summary>
    public int Id { get; internal set; }

    /// <summary>CommandName (+0x10); setter = VMT +0x14 SetDisplayName 0x41ee910.</summary>
    public string CommandName { get; set; } = "";

    /// <summary>OnDispatch (+0x18/+0x1C, TBeoIpcDispatchEvent).</summary>
    public Action<TBeoIpcClient, TBeoIpcMessage>? OnDispatch { get; set; }

    /// <summary>VMT +0x0C, 0x41ee8e8: CommandName, empty → inherited.</summary>
    public string GetDisplayName() => CommandName.Length > 0 ? CommandName : nameof(TBeoIpcCommandItem);

    /// <summary>Dynamic 0xFFFE, 0x41ee938.</summary>
    public string GetNamePath() =>
        collection is null || CommandName.Length == 0 ? nameof(TBeoIpcCommandItem) : collection.GetNamePath() + CommandName;
}

/// <summary>
/// A participant of the BeoIpc communication (original: TBeoIpcClient, VMT 0x41e9994, parent TComponent). As in the
/// original, commands are not in the database: a command is a message whose name is the command name.
/// </summary>
public sealed class TBeoIpcClient : IDisposable
{
    private TBeoIpc? ipc;            // +0x24
    private int record;              // +0x2C (reference to participant record)
    private string clientName = "";  // +0x38
    private string clientTypes = ""; // +0x3C

    /// <summary>Constructor 0x41edeac.</summary>
    public TBeoIpcClient() => Commands = new TBeoIpcCommands(this);

    /// <summary>Name number (field +0x28).</summary>
    public int Id { get; private set; }

    /// <summary>Opened (field +0x34).</summary>
    public bool Active { get; internal set; }

    /// <summary>Commands (field +0x40).</summary>
    public TBeoIpcCommands Commands { get; private set; }

    /// <summary>OnOpen (+0x48).</summary>
    public Action<TBeoIpcClient>? OnOpen { get; set; }

    /// <summary>OnClose (+0x50).</summary>
    public Action<TBeoIpcClient>? OnClose { get; set; }

    /// <summary>OnDispatch (+0x58): messages without a registered command.</summary>
    public Action<TBeoIpcClient, TBeoIpcMessage>? OnDispatch { get; set; }

    public TBeoIpc? Ipc => ipc;

    /// <summary>ClientName (setter 0x41edf44): open → OnClose, Close, set, Open, OnOpen (under the lock).</summary>
    public string ClientName
    {
        get => clientName;
        set
        {
            if (value == clientName)
                return;
            Reopen(() => clientName = value);
        }
    }

    /// <summary>ClientTypes (setter 0x41ee01c), ';'-separated.</summary>
    public string ClientTypes
    {
        get => clientTypes;
        set
        {
            if (value == clientTypes)
                return;
            Reopen(() => clientTypes = value);
        }
    }

    /// <summary>0x41ee780 SetCommands: adopt; open → all numbers anew.</summary>
    public void SetCommands(TBeoIpcCommands value)
    {
        var commands = new TBeoIpcCommands(this);
        foreach (var item in value)
            commands.Add(new TBeoIpcCommandItem(commands) { CommandName = item.CommandName, OnDispatch = item.OnDispatch });
        Commands = commands;
        if (Active)
        {
            foreach (var item in Commands)
                item.Id = ipc!.NameId(item.CommandName);
        }
    }

    /// <summary>0x41ee688 SetIpc: leave the old database (OnClose, Close), set the new one and open it (OnOpen).</summary>
    public void SetIpc(TBeoIpc? value)
    {
        if (value == ipc)
            return;
        if (Active)
            OnClose?.Invoke(this);
        Close();
        ipc?.RemoveClientObject(this);
        ipc = value;
        ipc?.AddClientObject(this);
        Open();
        if (Active)
            OnOpen?.Invoke(this);
    }

    /// <summary>
    /// 0x41ee0f4: create the participant record (types as numbers), fetch command numbers, OnAttach to all, set event
    /// BeoIpc.&lt;group&gt;.Client.&lt;no&gt;. If the name already exists: False. Name not confirmed in the original.
    /// </summary>
    public bool Open()
    {
        if (Active || ipc is null || !ipc.Active)
            return false;
        ipc.Lock();
        try
        {
            ipc.RefreshBody();
            ipc.Cleanup();
            Id = ipc.NameId(clientName);
            if (ipc.FindClient(Id) != 0)
                return false;
            var types = clientTypes.Split(';').Select(ipc.NameId).ToArray();
            if (clientTypes.Length == 0)
                types = [];
            var c = ipc.AddClient(types, true);
            ipc.Record(c + 4) = Id;
            record = c;
            if (Id == ipc.DebugClientId)
                ipc.DebugRecord = record;
            Active = true;
            foreach (var item in Commands)
                item.Id = ipc.NameId(item.CommandName);
            ipc.Notify(Id, 0, ipc.ClientAttachId, []);
            var signal = new TBeoEvent();
            var name = $"BeoIpc.{ipc.HeadName()}.Client.{Id}";
            while (true)
            {
                try
                {
                    signal.Open(name, true, false, out _);
                    break;
                }
                catch (Exception)
                {
                    Thread.Sleep(1000);
                }
            }
            signal.Signal();
            signal.Dispose();
            return true;
        }
        finally
        {
            ipc.Unlock();
        }
    }

    /// <summary>
    /// 0x41ee40c: remove the participant (messages, properties, record), clear the Debug reference if it is "Debug",
    /// OnDetach to all. Name not confirmed in the original.
    /// </summary>
    public void Close()
    {
        if (!Active)
            return;
        ipc!.Lock();
        try
        {
            ipc.RefreshBody();
            Active = false;
            if (Id == ipc.DebugClientId)
                ipc.DebugRecord = 0;
            for (var m = ipc.Record(record + 0x14); m != 0; m = ipc.Record(record + 0x14))
                ipc.RemoveMessage(record, m, true);
            for (var e = ipc.Record(record + 0x18); e != 0; e = ipc.Record(record + 0x18))
                ipc.RemoveProperty(record, e, true);
            ipc.RemoveClient(record, true);
            ipc.Notify(Id, 0, ipc.ClientDetachId, []);
        }
        finally
        {
            ipc.Unlock();
        }
    }

    /// <summary>
    /// 0x41ee514: empty the queue, deliver each message as a copy. On the first pass decrement the process's wake counter
    /// and the participant's wake flag. Name not confirmed in the original.
    /// </summary>
    public void Drain()
    {
        var i = 0;
        while (Active)
        {
            TBeoIpcMessage? message = null;
            ipc!.Lock();
            try
            {
                ipc.RefreshBody();
                if (i == 0)
                {
                    if (ipc.ProcessWakeCount > 0)
                        ipc.ProcessWakeCount--;
                    if (ipc.Record(record + 0xC) > 0)
                        ipc.Record(record + 0xC)--;
                }
                var m = ipc.Record(record + 0x14);
                if (m != 0)
                {
                    message = ipc.ReadMessage(m);
                    ipc.RemoveMessage(record, m, true);
                }
            }
            finally
            {
                ipc.Unlock();
            }
            if (message is null)
                break;
            Deliver(message);
            i++;
        }
    }

    /// <summary>0x41ee63c. Name not confirmed in the original.</summary>
    public void DeliverIfOpen(TBeoIpcMessage message)
    {
        if (Active)
            Deliver(message);
    }

    /// <summary>
    /// 0x41ee648: search the first command with this name number (0x41ee708); found → its OnDispatch (if
    /// set), otherwise OnDispatch of the participant. Name not confirmed in the original.
    /// </summary>
    public void Deliver(TBeoIpcMessage message)
    {
        var item = Commands.FirstOrDefault(c => c.Id == message.Name);
        if (item is null)
            OnDispatch?.Invoke(this, message);
        else
            item.OnDispatch?.Invoke(this, message);
    }

    /// <summary>0x41ee6ec: no effect in the rebuild (references instead of pointers, see header of the file).</summary>
    internal void UpdateRecord()
    {
    }

    /// <summary>0x41ee73c: register a command; open → fetch the number right away. Name not confirmed in the original.</summary>
    public void AddCommand(string commandName, Action<TBeoIpcClient, TBeoIpcMessage> handler)
    {
        var item = Commands.Add();
        item.CommandName = commandName;
        item.OnDispatch = handler;
        if (Active)
            item.Id = ipc!.NameId(commandName);
    }

    /// <summary>0x41ee840: Ipc.Notify(own number, …); without database False. Name not confirmed in the original.</summary>
    public bool Send(int target, int name, ReadOnlySpan<byte> data) =>
        ipc is not null && ipc.Notify(Id, target, name, data);

    /// <summary>0x41ee86c: Ipc.NotifyAll(own number, …). Name not confirmed in the original.</summary>
    public bool SendAll(int[] types, int name, ReadOnlySpan<byte> data) =>
        ipc is not null && ipc.NotifyAll(Id, types, name, data);

    /// <summary>0x41ee7d0: Ipc.Call(own number, …); without database False. Name not confirmed in the original.</summary>
    public bool Call(int target, int name, bool block, int timeout, ReadOnlySpan<byte> data, out byte[]? result)
    {
        if (ipc is null)
        {
            result = null;
            return false;
        }
        return ipc.Call(Id, target, name, block, timeout, data, out result);
    }

    /// <summary>0x41ee81c: Call with Block = False, Timeout = −1 (SendMessage). Name not confirmed in the original.</summary>
    public bool Call(int target, int name, ReadOnlySpan<byte> data, out byte[]? result) =>
        Call(target, name, false, -1, data, out result);

    /// <summary>0x41ee8b4: Ipc.IpcResult(own number, …). Name not confirmed in the original.</summary>
    public bool Result(TBeoIpcMessage message, ReadOnlySpan<byte> data) =>
        ipc is not null && ipc.IpcResult(Id, message, data);

    /// <summary>0x41ee8dc: no synchronous call (reply flag 0). Name not confirmed in the original.</summary>
    public static bool IsNotCall(TBeoIpcMessage message) => message.Flag == 0;

    /// <summary>Destroy 0x41edf00: SetIpc(nil).</summary>
    public void Dispose() => SetIpc(null);

    // Common sequence of SetClientName/SetClientTypes.
    private void Reopen(Action set)
    {
        if (!Active)
        {
            set();
            return;
        }
        ipc!.Lock();
        try
        {
            OnClose?.Invoke(this);
            Close();
            set();
            Open();
            if (Active)
                OnOpen?.Invoke(this);
        }
        finally
        {
            ipc.Unlock();
        }
    }
}
