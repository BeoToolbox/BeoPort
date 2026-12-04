using System.IO.MemoryMappedFiles;
using System.Reflection;
using System.Runtime.InteropServices;
using BeoIpcML;

namespace BeoIpcML.Tests;

/// <summary>
/// Tests of the units BeoMemory/BeoIPC on real named regions (a separate group per test). Everything runs in the thread
/// of the test; wake-up calls arrive via the windows and are delivered with ProcessMessages.
/// </summary>
public sealed unsafe class BeoIPCTests : IDisposable
{
    private readonly string group = $"Test{Guid.NewGuid():N}";
    private readonly List<TBeoIpc> opened = [];

    public void Dispose()
    {
        for (var i = opened.Count - 1; i >= 0; i--)
            opened[i].Dispose();
    }

    // ---- Heap (TBeoMemoryManager / TBeoProcessMemory) ----

    [Fact]
    public void Bereichsgroessen_wie_im_Original()
    {
        Assert.Equal(0x138, TBeoProcessMemory.TotalSize(0x10C, 0));     // Head
        Assert.Equal(0x4048, TBeoProcessMemory.TotalSize(0x1C, 0x4000)); // Body.1
        Assert.Equal(0x8088, TBeoProcessMemory.TotalSize(0x1C, 0x8048)); // Body.2 after the first enlargement
    }

    [Fact]
    public void Neuer_Heap_hat_Originalkopf()
    {
        var memory = (byte*)NativeMemory.AllocZeroed(0x4048);
        try
        {
            var manager = new TBeoMemoryManager();
            manager.Open(memory, 0x4048, true, 0x1C);
            Assert.Equal([0x4048, 0x30, 0x38, 0x1C], Ints(memory, 0, 4));
            Assert.Equal([0x4010, 0], Ints(memory, 0x30, 2));          // one free block up to 8 bytes before the end
        }
        finally
        {
            NativeMemory.Free(memory);
        }
    }

    [Fact]
    public void Alloc_rundet_auf_16_schneidet_vorn_ab_und_liefert_nil_wenn_voll()
    {
        var memory = (byte*)NativeMemory.AllocZeroed(0x100);
        try
        {
            var manager = new TBeoMemoryManager();
            manager.Open(memory, 0x100, true, 0x1C);
            var block = manager.Alloc(0x1D); // 0x1D + 4 = 0x21 → 0x30

            Assert.Equal(0x30 + 4, (int)(block - memory));
            Assert.Equal(0x1D, Ints(memory, 0x30, 1)[0]);
            Assert.Equal(0x60, Ints(memory, 4, 1)[0]);
            Assert.Equal(0x38 + 0x30, Ints(memory, 8, 1)[0]);
            Assert.True(manager.Alloc(0x1000) == null);
        }
        finally
        {
            NativeMemory.Free(memory);
        }
    }

    [Fact]
    public void Free_verschmilzt_angrenzende_Bloecke()
    {
        var memory = (byte*)NativeMemory.AllocZeroed(0x400);
        try
        {
            var manager = new TBeoMemoryManager();
            manager.Open(memory, 0x400, true, 0x1C);
            var before = Ints(memory, 0, 4);
            var a = manager.Alloc(0x0C);
            var b = manager.Alloc(0x0C);
            var c = manager.Alloc(0x0C);

            manager.Free(a);
            manager.Free(c);
            manager.Free(b);

            Assert.Equal(before, Ints(memory, 0, 4));
            Assert.Equal([0x400 - 0x38, 0], Ints(memory, 0x30, 2));
            Assert.Equal("", manager.Check());
        }
        finally
        {
            NativeMemory.Free(memory);
        }
    }

    [Fact]
    public void Relocate_haengt_Zuwachs_an_angrenzenden_letzten_freien_Block()
    {
        var old = (byte*)NativeMemory.AllocZeroed(0x400);
        var grown = (byte*)NativeMemory.AllocZeroed(0x800);
        try
        {
            var manager = new TBeoMemoryManager();
            manager.Open(old, 0x400, true, 0x1C);
            var a = manager.Alloc(0x0C);

            manager.Relocate(grown, 0x800);

            Assert.True(manager.H == grown);
            Assert.Equal(0x800, Ints(grown, 0, 1)[0]);
            // Free remainder ended at 0x3F8 = old size − 8: merged, next 0, size + 0x400.
            Assert.Equal([0x800 - 0x48, 0], Ints(grown, 0x40, 2));
            Assert.Equal(0x0C, Ints(grown, (int)(a - old) - 4, 1)[0]);
            Assert.Equal("", manager.Check());
        }
        finally
        {
            NativeMemory.Free(old);
            NativeMemory.Free(grown);
        }
    }

    [Fact]
    public void Relocate_legt_neuen_Block_an_wenn_der_Heap_voll_war()
    {
        var old = (byte*)NativeMemory.AllocZeroed(0x118);
        var grown = (byte*)NativeMemory.AllocZeroed(0x200);
        try
        {
            var manager = new TBeoMemoryManager();
            manager.Open(old, 0x118, true, 0x1C);
            manager.Alloc(0xDC);                          // block size 0xE0 = entire free block
            Assert.Equal(0, Ints(old, 4, 1)[0]);

            manager.Relocate(grown, 0x200);

            Assert.Equal(0x118 - 8, Ints(grown, 4, 1)[0]);
            Assert.Equal([0x200 - 0x118, 0], Ints(grown, 0x118 - 8, 2));
            Assert.Equal("", manager.Check());
        }
        finally
        {
            NativeMemory.Free(old);
            NativeMemory.Free(grown);
        }
    }

    [Fact]
    public void Relocate_legt_neuen_Block_hinter_nicht_angrenzenden_letzten_freien_Block()
    {
        var old = (byte*)NativeMemory.AllocZeroed(0x108);
        var grown = (byte*)NativeMemory.AllocZeroed(0x200);
        try
        {
            var manager = new TBeoMemoryManager();
            manager.Open(old, 0x108, true, 0x1C);
            var a = manager.Alloc(0x0C);                  // 0x30..0x40
            manager.Alloc(0xBC);                          // 0x40..0x100, heap full afterwards
            manager.Free(a);                              // free list: only 0x30 (size 0x10)

            manager.Relocate(grown, 0x200);

            Assert.Equal([0x10, 0x100], Ints(grown, 0x30, 2));
            Assert.Equal([0x200 - 0x108, 0], Ints(grown, 0x100, 2));
            Assert.Equal("", manager.Check());
        }
        finally
        {
            NativeMemory.Free(old);
            NativeMemory.Free(grown);
        }
    }

    // ---- Database ----

    [Fact]
    public void Open_legt_Head_und_Body_byte_genau_wie_das_Original_an()
    {
        var first = Open();
        using var head = MemoryMappedFile.OpenExisting($"BeoIpc.{group.ToUpperInvariant()}.Head");
        using var headView = head.CreateViewAccessor();

        Assert.Equal(0x138, headView.ReadInt32(0));                               // size word
        Assert.Equal([0x138, 0x120, 0x128, 0x10C], Read(headView, 4, 4));         // heap header
        Assert.Equal(group.ToUpperInvariant(), ReadText(headView, 4 + 0x10));     // name
        Assert.Equal([0xCF, 1, 0x4000], Read(headView, 4 + 0x10 + 0x100, 3));     // ID, generation, data size
        Assert.Equal([0x10, 0], Read(headView, 4 + 0x120, 2));                    // free remainder

        using var body = MemoryMappedFile.OpenExisting($"BeoIpc.{group.ToUpperInvariant()}.Body.1");
        using var bodyView = body.CreateViewAccessor();
        Assert.Equal(0x4048, bodyView.ReadInt32(0));
        Assert.Equal(0x4048, bodyView.ReadInt32(4));
        Assert.Equal(0x1C, bodyView.ReadInt32(4 + 0xC));
        Assert.Equal(1, bodyView.ReadInt32(4 + 0x10));                            // generation
        Assert.Equal(first.ProcessNumber, bodyView.ReadInt32(4 + 0x10 + 4) - 8);  // followed by the eight standard names
    }

    [Fact]
    public void Zweites_Programm_findet_Datenbank_und_teilt_den_Zaehler()
    {
        var first = Open();
        var second = Open();

        Assert.Equal(1, first.ProcessNumber);
        Assert.Equal(2, first.NameId("OnDied"));
        Assert.Equal(9, first.NameId("OnProperty"));
        Assert.Equal(10, second.ProcessNumber);
        Assert.Equal(first.NameId("onattach"), second.NameId("OnAttach"));
        Assert.Equal(0, first.NameId("*"));
        Assert.Equal("", first.IdToName(4711));
    }

    [Fact]
    public void Body_vergroessern_wie_das_Original_und_anderes_Programm_ordnet_neu_zu()
    {
        var grower = Open();
        var other = Open();
        var name = group.ToUpperInvariant();

        // So many long names that Body.1 (0x4000 data) becomes full.
        var ids = new List<int>();
        for (var i = 0; i < 80; i++)
            ids.Add(grower.NameId($"Name{i:D3}".PadRight(200, 'x')));

        using var head = MemoryMappedFile.OpenExisting($"BeoIpc.{name}.Head");
        using var headView = head.CreateViewAccessor();
        Assert.Equal(2, headView.ReadInt32(4 + 0x10 + 0x104));
        Assert.Equal(0x8048, headView.ReadInt32(4 + 0x10 + 0x108));               // 0x4048 + 0x4000

        using var body2 = MemoryMappedFile.OpenExisting($"BeoIpc.{name}.Body.2");
        using var view = body2.CreateViewAccessor();
        Assert.Equal(0x8088, view.ReadInt32(0));
        Assert.Equal(0x8088, view.ReadInt32(4));
        Assert.Equal(0x1C, view.ReadInt32(4 + 0xC));
        Assert.Equal(2, view.ReadInt32(4 + 0x10));

        // Process records: the enlarging one has generation 2, the other still 1 and is woken (wake counter 1).
        var processes = Processes(view);
        Assert.Equal(2, processes[grower.ProcessNumber].Generation);
        Assert.Equal(1, processes[other.ProcessNumber].Generation);
        Assert.Equal(1, processes[other.ProcessNumber].WakeCount);

        // The wake-up call makes the other program map the new body.
        TBeoMessageWindow.ProcessMessages();
        processes = Processes(view);
        Assert.Equal(2, processes[other.ProcessNumber].Generation);
        Assert.Equal(0, processes[other.ProcessNumber].WakeCount);
        Assert.Equal(ids[79], other.NameId($"Name079".PadRight(200, 'x')));
    }

    [Fact]
    public void Body_vergroessern_durch_das_andere_Programm_dann_Remap_beim_Sperren()
    {
        var first = Open();
        var second = Open();
        for (var i = 0; i < 80; i++)
            second.NameId($"N{i:D3}".PadRight(200, 'y'));

        // Without wake-up call: the next lock with RefreshBody maps Body.2 (present → only append).
        Assert.Equal(second.NameId("N050".PadRight(200, 'y')), first.NameId("N050".PadRight(200, 'y')));
        Assert.Equal("N000".PadRight(200, 'y'), first.IdToName(second.NameId("N000".PadRight(200, 'y'))));
    }

    [Fact]
    public void Schliessen_nach_Vergroessern_weckt_bis_ein_anderes_Programm_den_neuen_Body_haelt()
    {
        var grower = new TBeoIpc { GroupName = group };
        Assert.True(grower.Open(false));
        var other = Open();
        for (var i = 0; i < 80; i++)
            grower.NameId($"Z{i:D3}".PadRight(200, 'z'));

        // The wake-up call from NotifyProcesses has not been picked up: Close wakes "other" itself (SendMessageTimeout).
        Assert.False(grower.Close());
        grower.Dispose();

        using var body2 = MemoryMappedFile.OpenExisting($"BeoIpc.{group.ToUpperInvariant()}.Body.2");
        using var view = body2.CreateViewAccessor();
        var processes = Processes(view);
        Assert.Single(processes);
        Assert.Equal(2, processes[other.ProcessNumber].Generation);
        Assert.NotEqual(0, other.NameId("Z001".PadRight(200, 'z')));
    }

    [Fact]
    public void Notify_haengt_an_weckt_einmal_und_das_Fenster_stellt_zu()
    {
        var player = Open();
        var server = Open();
        var received = new List<TBeoIpcMessage>();
        var radio = Client(server, "MlRadio", "Source;MlSource;MlRadio");
        radio.AddCommand("Play", (_, m) => received.Add(m));
        var tobler = Client(player, "Tobler", "Tobler");
        TBeoMessageWindow.ProcessMessages();

        var play = player.NameId("Play");
        Assert.True(tobler.Send(radio.Id, play, [1, 2, 3]));
        Assert.True(tobler.Send(radio.Id, play, [4]));
        Assert.False(tobler.Send(player.NameId("GibtEsNicht"), play, []));
        TBeoMessageWindow.ProcessMessages();

        Assert.Equal(2, received.Count);
        Assert.Equal([1, 2, 3], received[0].Data);
        Assert.Equal([4], received[1].Data);
        Assert.Equal(tobler.Id, received[0].Sender);
        Assert.Equal(radio.Id, received[0].Target);
        Assert.Equal(received[0].Serial + 1, received[1].Serial);
        Assert.True(TBeoIpcClient.IsNotCall(received[0]));
    }

    [Fact]
    public void Teilnehmer_mit_vorhandenem_Namen_wird_nicht_geoeffnet()
    {
        var database = Open();
        Client(database, "System", "System");
        var second = Client(database, "system", "System");

        Assert.False(second.Active);
    }

    [Fact]
    public void NotifyAll_nur_an_Teilnehmer_des_Typs()
    {
        var database = Open();
        var hits = new List<string>();
        var system = Client(database, "System", "System");
        var radio = Client(database, "MlRadio", "Source;MlSource");
        var cd = Client(database, "MlCd", "Source;MlSource");
        radio.AddCommand("Close", (c, _) => hits.Add(c.ClientName));
        cd.AddCommand("Close", (c, _) => hits.Add(c.ClientName));
        system.AddCommand("Close", (c, _) => hits.Add(c.ClientName));
        TBeoMessageWindow.ProcessMessages();

        Assert.True(system.SendAll([database.NameId("Source")], database.NameId("Close"), []));
        Assert.False(system.SendAll([database.NameId("GibtEsNicht")], database.NameId("Close"), []));
        TBeoMessageWindow.ProcessMessages();

        Assert.Equal(["MlCd", "MlRadio"], hits.Order());
    }

    [Fact]
    public void SetProperty_ersetzt_und_Debug_bekommt_Kopien()
    {
        var sniffer = Open();
        var server = Open();
        var copies = new List<TBeoIpcMessage>();
        var debug = Client(sniffer, "Debug", "Debug");
        debug.AddCommand("OnProperty", (_, m) => copies.Add(m));
        debug.AddCommand("OnNotify", (_, m) => copies.Add(m));
        var system = Client(server, "System", "System");
        var tobler = Client(server, "Tobler", "Tobler");
        TBeoMessageWindow.ProcessMessages();
        copies.Clear();

        var option = server.NameId("Option");
        Assert.True(server.SetProperty(system.Id, option, [1, 2, 3, 4]));
        Assert.True(server.SetProperty(system.Id, option, [9, 9, 9, 9]));
        Assert.Equal([9, 9, 9, 9], server.GetProperty(system.Id, option));
        Assert.Null(server.GetProperty(system.Id, server.NameId("GibtEsNicht")));
        Assert.False(server.SetProperty(server.NameId("GibtEsNicht"), option, []));

        system.Send(tobler.Id, server.NameId("Hallo"), [7]);
        TBeoMessageWindow.ProcessMessages();

        Assert.Equal(3, copies.Count);
        Assert.Equal(server.NameId("OnProperty"), copies[0].Name);
        Assert.Equal(option, copies[0].Sender);
        Assert.Equal(0, copies[0].Serial);
        Assert.Equal(4 + 0x24, copies[0].Data.Length);
        Assert.Equal([9, 9, 9, 9, 0], copies[1].Data[..5]);
        // OnNotify: entire block including header (target, name, sender …), running no. of the copy 0.
        var notify = copies[2];
        Assert.Equal(server.NameId("OnNotify"), notify.Name);
        Assert.Equal(system.Id, notify.Sender);
        Assert.Equal(0, notify.Serial);
        Assert.Equal(1 + 0x24, notify.Data.Length);
        Assert.Equal(tobler.Id, BitConverter.ToInt32(notify.Data, 8));
        Assert.Equal(server.NameId("Hallo"), BitConverter.ToInt32(notify.Data, 0xC));
        Assert.Equal(7, notify.Data[0x20]);
    }

    [Fact]
    public void Call_liefert_das_Ergebnis_des_Empfaengers()
    {
        var player = Open();
        var server = Open();
        var system = Client(server, "System", "System");
        system.AddCommand("LastVolume", (c, m) =>
        {
            Assert.False(TBeoIpcClient.IsNotCall(m));
            Assert.False(c.Result(m, [0x2A, 0, 0, 0]));   // like the original: always False
            Assert.True(TBeoIpcClient.IsNotCall(m));       // flag of the local copy cleared
        });
        system.AddCommand("Silent", (_, _) => { });
        var tobler = Client(player, "Tobler", "Tobler");
        TBeoMessageWindow.ProcessMessages();

        Assert.True(tobler.Call(system.Id, player.NameId("LastVolume"), [], out var result));
        Assert.Equal([0x2A, 0, 0, 0], result);
        Assert.True(tobler.Call(system.Id, player.NameId("Silent"), [1], out result));
        Assert.Null(result);
        Assert.False(tobler.Call(player.NameId("GibtEsNicht"), player.NameId("Silent"), [], out _));
    }

    [Fact]
    public void Beendetes_Programm_wird_ausgetragen_und_OnDied_gemeldet()
    {
        var player = Open();
        var died = new List<TBeoIpcMessage>();
        var tobler = Client(player, "Tobler", "Tobler");
        tobler.AddCommand("OnDied", (_, m) => died.Add(m));

        var crashed = new TBeoIpc { GroupName = group };
        Assert.True(crashed.Open(false));
        var system = Client(crashed, "System", "System");
        system.Send(0, crashed.NameId("Hallo"), []);
        TBeoMessageWindow.ProcessMessages();
        // Simulate a crash: the process mutex disappears without the program unregistering.
        ((TBeoMutex)typeof(TBeoIpc).GetField("processMutex", BindingFlags.NonPublic | BindingFlags.Instance)!.GetValue(crashed)!).Close();

        tobler.Send(0, player.NameId("Ping"), []); // broadcast cleans up first
        TBeoMessageWindow.ProcessMessages();

        Assert.Equal(system.Id, Assert.Single(died).Sender);
        Assert.False(tobler.Call(system.Id, player.NameId("Ping"), [], out _));
        // The name is free again.
        Assert.True(Client(player, "System", "System").Active);
    }

    // ---- Helpers ----

    private TBeoIpc Open()
    {
        var database = new TBeoIpc { GroupName = group };
        Assert.True(database.Open(false));
        opened.Add(database);
        return database;
    }

    private static TBeoIpcClient Client(TBeoIpc database, string name, string types)
    {
        var client = new TBeoIpcClient { ClientName = name, ClientTypes = types };
        client.SetIpc(database);
        return client;
    }

    private static int[] Ints(byte* memory, int offset, int count) =>
        Enumerable.Range(0, count).Select(i => *(int*)(memory + offset + 4 * i)).ToArray();

    private static int[] Read(MemoryMappedViewAccessor view, int offset, int count) =>
        Enumerable.Range(0, count).Select(i => view.ReadInt32(offset + 4 * i)).ToArray();

    private static string ReadText(MemoryMappedViewAccessor view, int offset)
    {
        var bytes = new List<byte>();
        for (byte b; (b = view.ReadByte(offset + bytes.Count)) != 0;)
            bytes.Add(b);
        return System.Text.Encoding.Latin1.GetString(bytes.ToArray());
    }

    // Process list (body fixed +0x10) of a body region: no. → (generation, wake counter).
    private static Dictionary<int, (int Generation, int WakeCount)> Processes(MemoryMappedViewAccessor view)
    {
        var result = new Dictionary<int, (int, int)>();
        for (var p = view.ReadInt32(4 + 0x10 + 0x10); p != 0; p = view.ReadInt32(4 + p))
            result[view.ReadInt32(4 + p + 4)] = (view.ReadInt32(4 + p + 8), view.ReadInt32(4 + p + 0x10));
        return result;
    }
}
