// C++ port of BeoIPCTests.cs.
#include "TestRunner.h"

#include "BeoIPC.h"
#include "BeoMemory.h"
#include "BeoMessageWindow.h"
#include "DotNet.h"

#include <windows.h>

#include <algorithm>
#include <cstring>
#include <format>
#include <map>
#include <memory>
#include <random>
#include <string>
#include <utility>
#include <vector>

using namespace BeoIpcML;
using namespace testrunner;

namespace {

// C#: reflection on the private field processMutex. C++ port: the explicit instantiation of a template may name a
// private member; it hands out the member pointer through a friend function (no change of TBeoIpc for the test).
struct ProcessMutexTag
{
    using Type = TBeoMutex TBeoIpc::*;
    friend Type Get(ProcessMutexTag);
};

template <class Tag, typename Tag::Type Member>
struct PrivateAccess
{
    friend typename Tag::Type Get(Tag) { return Member; }
};

template struct PrivateAccess<ProcessMutexTag, &TBeoIpc::processMutex>;

/// <summary>
/// Tests of the units BeoMemory/BeoIPC on real named regions (a separate group per test). Everything runs in the thread
/// of the test; wake-up calls arrive via the windows and are delivered with ProcessMessages.
/// C++ port: the xUnit class instance per test (constructor, Dispose) becomes this fixture.
/// </summary>
struct BeoIPCTests
{
    std::string group = NewGroup();
    // C++ port: the clients of the helper Client (C#: left to the garbage collector); declared before opened, so that the
    // databases are disposed first as in C#.
    std::vector<std::unique_ptr<TBeoIpcClient>> clients;
    std::vector<std::unique_ptr<TBeoIpc>> opened;

    ~BeoIPCTests()
    {
        for (auto i = static_cast<int>(opened.size()) - 1; i >= 0; i--)
            opened[static_cast<size_t>(i)]->Dispose();
    }

    // C#: $"Test{Guid.NewGuid():N}".
    static std::string NewGroup()
    {
        std::random_device random;
        std::string text = "Test";
        for (auto i = 0; i < 4; i++)
            text += std::format("{:08x}", random());
        return text;
    }

    TBeoIpc& Open()
    {
        auto database = std::make_unique<TBeoIpc>();
        database->SetGroupName(group);
        CHECK(database->Open(false));
        opened.push_back(std::move(database));
        return *opened.back();
    }

    static std::unique_ptr<TBeoIpcClient> NewClient(TBeoIpc& database, const std::string& name, const std::string& types)
    {
        auto client = std::make_unique<TBeoIpcClient>();
        client->SetClientName(name);
        client->SetClientTypes(types);
        client->SetIpc(&database);
        return client;
    }

    TBeoIpcClient& Client(TBeoIpc& database, const std::string& name, const std::string& types)
    {
        clients.push_back(NewClient(database, name, types));
        return *clients.back();
    }
};

std::vector<int> Ints(const uint8_t* memory, int offset, int count)
{
    std::vector<int> values;
    for (auto i = 0; i < count; i++)
    {
        int32_t value;
        std::memcpy(&value, memory + offset + 4 * i, sizeof(value));
        values.push_back(value);
    }
    return values;
}

// C#: MemoryMappedFile.OpenExisting(name).CreateViewAccessor().
class View
{
public:
    explicit View(const std::string& name)
    {
        mapping = OpenFileMappingW(FILE_MAP_READ, FALSE, DotNet::Wide(name).c_str());
        if (mapping == nullptr)
            throw std::runtime_error("OpenExisting: " + name);
        data = static_cast<const uint8_t*>(MapViewOfFile(mapping, FILE_MAP_READ, 0, 0, 0));
    }

    ~View()
    {
        UnmapViewOfFile(data);
        CloseHandle(mapping);
    }

    View(const View&) = delete;
    View& operator=(const View&) = delete;

    int ReadInt32(int offset) const { return Ints(data, offset, 1)[0]; }

    uint8_t ReadByte(int offset) const { return data[offset]; }

    std::vector<int> Read(int offset, int count) const { return Ints(data, offset, count); }

private:
    HANDLE mapping;
    const uint8_t* data;
};

std::string ReadText(const View& view, int offset)
{
    Bytes bytes;
    for (uint8_t b; (b = view.ReadByte(offset + static_cast<int>(bytes.size()))) != 0;)
        bytes.push_back(b);
    return DotNet::Latin1ToUtf8(bytes.data(), bytes.size());
}

// Process list (body fixed +0x10) of a body region: no. → (generation, wake counter).
std::map<int, std::pair<int, int>> Processes(const View& view)
{
    std::map<int, std::pair<int, int>> result;
    for (auto p = view.ReadInt32(4 + 0x10 + 0x10); p != 0; p = view.ReadInt32(4 + p))
        result[view.ReadInt32(4 + p + 4)] = {view.ReadInt32(4 + p + 8), view.ReadInt32(4 + p + 0x10)};
    return result;
}

// string.PadRight(width, c).
std::string PadRight(std::string text, size_t width, char c)
{
    if (text.size() < width)
        text.append(width - text.size(), c);
    return text;
}

int ToInt32(const Bytes& bytes, size_t index)
{
    int32_t value;
    std::memcpy(&value, bytes.data() + index, sizeof(value));
    return value;
}

} // namespace

// ---- Heap (TBeoMemoryManager / TBeoProcessMemory) ----

TEST(BeoIPCTests, Bereichsgroessen_wie_im_Original)
{
    CHECK_EQ(0x138, TBeoProcessMemory::TotalSize(0x10C, 0));     // Head
    CHECK_EQ(0x4048, TBeoProcessMemory::TotalSize(0x1C, 0x4000)); // Body.1
    CHECK_EQ(0x8088, TBeoProcessMemory::TotalSize(0x1C, 0x8048)); // Body.2 after the first enlargement
}

TEST(BeoIPCTests, Neuer_Heap_hat_Originalkopf)
{
    Bytes memory(0x4048);
    TBeoMemoryManager manager;
    manager.Open(memory.data(), 0x4048, true, 0x1C);
    CHECK_EQ((std::vector<int>{0x4048, 0x30, 0x38, 0x1C}), Ints(memory.data(), 0, 4));
    CHECK_EQ((std::vector<int>{0x4010, 0}), Ints(memory.data(), 0x30, 2)); // one free block up to 8 bytes before the end
}

TEST(BeoIPCTests, Alloc_rundet_auf_16_schneidet_vorn_ab_und_liefert_nil_wenn_voll)
{
    Bytes memory(0x100);
    TBeoMemoryManager manager;
    manager.Open(memory.data(), 0x100, true, 0x1C);
    const auto block = manager.Alloc(0x1D); // 0x1D + 4 = 0x21 → 0x30

    CHECK_EQ(0x30 + 4, static_cast<int>(block - memory.data()));
    CHECK_EQ(0x1D, Ints(memory.data(), 0x30, 1)[0]);
    CHECK_EQ(0x60, Ints(memory.data(), 4, 1)[0]);
    CHECK_EQ(0x38 + 0x30, Ints(memory.data(), 8, 1)[0]);
    CHECK(manager.Alloc(0x1000) == nullptr);
}

TEST(BeoIPCTests, Free_verschmilzt_angrenzende_Bloecke)
{
    Bytes memory(0x400);
    TBeoMemoryManager manager;
    manager.Open(memory.data(), 0x400, true, 0x1C);
    const auto before = Ints(memory.data(), 0, 4);
    const auto a = manager.Alloc(0x0C);
    const auto b = manager.Alloc(0x0C);
    const auto c = manager.Alloc(0x0C);

    manager.Free(a);
    manager.Free(c);
    manager.Free(b);

    CHECK_EQ(before, Ints(memory.data(), 0, 4));
    CHECK_EQ((std::vector<int>{0x400 - 0x38, 0}), Ints(memory.data(), 0x30, 2));
    CHECK_EQ(std::string(""), manager.Check());
}

TEST(BeoIPCTests, Relocate_haengt_Zuwachs_an_angrenzenden_letzten_freien_Block)
{
    Bytes old(0x400);
    Bytes grown(0x800);
    TBeoMemoryManager manager;
    manager.Open(old.data(), 0x400, true, 0x1C);
    const auto a = manager.Alloc(0x0C);

    manager.Relocate(grown.data(), 0x800);

    CHECK(manager.H() == grown.data());
    CHECK_EQ(0x800, Ints(grown.data(), 0, 1)[0]);
    // Free remainder ended at 0x3F8 = old size − 8: merged, next 0, size + 0x400.
    CHECK_EQ((std::vector<int>{0x800 - 0x48, 0}), Ints(grown.data(), 0x40, 2));
    CHECK_EQ(0x0C, Ints(grown.data(), static_cast<int>(a - old.data()) - 4, 1)[0]);
    CHECK_EQ(std::string(""), manager.Check());
}

TEST(BeoIPCTests, Relocate_legt_neuen_Block_an_wenn_der_Heap_voll_war)
{
    Bytes old(0x118);
    Bytes grown(0x200);
    TBeoMemoryManager manager;
    manager.Open(old.data(), 0x118, true, 0x1C);
    manager.Alloc(0xDC); // block size 0xE0 = entire free block
    CHECK_EQ(0, Ints(old.data(), 4, 1)[0]);

    manager.Relocate(grown.data(), 0x200);

    CHECK_EQ(0x118 - 8, Ints(grown.data(), 4, 1)[0]);
    CHECK_EQ((std::vector<int>{0x200 - 0x118, 0}), Ints(grown.data(), 0x118 - 8, 2));
    CHECK_EQ(std::string(""), manager.Check());
}

TEST(BeoIPCTests, Relocate_legt_neuen_Block_hinter_nicht_angrenzenden_letzten_freien_Block)
{
    Bytes old(0x108);
    Bytes grown(0x200);
    TBeoMemoryManager manager;
    manager.Open(old.data(), 0x108, true, 0x1C);
    const auto a = manager.Alloc(0x0C); // 0x30..0x40
    manager.Alloc(0xBC);                // 0x40..0x100, heap full afterwards
    manager.Free(a);                    // free list: only 0x30 (size 0x10)

    manager.Relocate(grown.data(), 0x200);

    CHECK_EQ((std::vector<int>{0x10, 0x100}), Ints(grown.data(), 0x30, 2));
    CHECK_EQ((std::vector<int>{0x200 - 0x108, 0}), Ints(grown.data(), 0x100, 2));
    CHECK_EQ(std::string(""), manager.Check());
}

// ---- Database ----

TEST(BeoIPCTests, Open_legt_Head_und_Body_byte_genau_wie_das_Original_an)
{
    BeoIPCTests t;
    auto& first = t.Open();
    const View headView(std::format("BeoIpc.{}.Head", DotNet::ToUpperInvariant(t.group)));

    CHECK_EQ(0x138, headView.ReadInt32(0));                                                 // size word
    CHECK_EQ((std::vector<int>{0x138, 0x120, 0x128, 0x10C}), headView.Read(4, 4));         // heap header
    CHECK_EQ(DotNet::ToUpperInvariant(t.group), ReadText(headView, 4 + 0x10));              // name
    CHECK_EQ((std::vector<int>{0xCF, 1, 0x4000}), headView.Read(4 + 0x10 + 0x100, 3));     // ID, generation, data size
    CHECK_EQ((std::vector<int>{0x10, 0}), headView.Read(4 + 0x120, 2));                    // free remainder

    const View bodyView(std::format("BeoIpc.{}.Body.1", DotNet::ToUpperInvariant(t.group)));
    CHECK_EQ(0x4048, bodyView.ReadInt32(0));
    CHECK_EQ(0x4048, bodyView.ReadInt32(4));
    CHECK_EQ(0x1C, bodyView.ReadInt32(4 + 0xC));
    CHECK_EQ(1, bodyView.ReadInt32(4 + 0x10));                                    // generation
    CHECK_EQ(first.ProcessNumber(), bodyView.ReadInt32(4 + 0x10 + 4) - 8);        // followed by the eight standard names
}

TEST(BeoIPCTests, Zweites_Programm_findet_Datenbank_und_teilt_den_Zaehler)
{
    BeoIPCTests t;
    auto& first = t.Open();
    auto& second = t.Open();

    CHECK_EQ(1, first.ProcessNumber());
    CHECK_EQ(2, first.NameId("OnDied"));
    CHECK_EQ(9, first.NameId("OnProperty"));
    CHECK_EQ(10, second.ProcessNumber());
    CHECK_EQ(first.NameId("onattach"), second.NameId("OnAttach"));
    CHECK_EQ(0, first.NameId("*"));
    CHECK_EQ(std::string(""), first.IdToName(4711));
}

TEST(BeoIPCTests, Body_vergroessern_wie_das_Original_und_anderes_Programm_ordnet_neu_zu)
{
    BeoIPCTests t;
    auto& grower = t.Open();
    auto& other = t.Open();
    const auto name = DotNet::ToUpperInvariant(t.group);

    // So many long names that Body.1 (0x4000 data) becomes full.
    std::vector<int> ids;
    for (auto i = 0; i < 80; i++)
        ids.push_back(grower.NameId(PadRight(std::format("Name{:03}", i), 200, 'x')));

    const View headView(std::format("BeoIpc.{}.Head", name));
    CHECK_EQ(2, headView.ReadInt32(4 + 0x10 + 0x104));
    CHECK_EQ(0x8048, headView.ReadInt32(4 + 0x10 + 0x108)); // 0x4048 + 0x4000

    const View view(std::format("BeoIpc.{}.Body.2", name));
    CHECK_EQ(0x8088, view.ReadInt32(0));
    CHECK_EQ(0x8088, view.ReadInt32(4));
    CHECK_EQ(0x1C, view.ReadInt32(4 + 0xC));
    CHECK_EQ(2, view.ReadInt32(4 + 0x10));

    // Process records: the enlarging one has generation 2, the other still 1 and is woken (wake counter 1).
    auto processes = Processes(view);
    CHECK_EQ(2, processes[grower.ProcessNumber()].first);
    CHECK_EQ(1, processes[other.ProcessNumber()].first);
    CHECK_EQ(1, processes[other.ProcessNumber()].second);

    // The wake-up call makes the other program map the new body.
    TBeoMessageWindow::ProcessMessages();
    processes = Processes(view);
    CHECK_EQ(2, processes[other.ProcessNumber()].first);
    CHECK_EQ(0, processes[other.ProcessNumber()].second);
    CHECK_EQ(ids[79], other.NameId(PadRight("Name079", 200, 'x')));
}

TEST(BeoIPCTests, Body_vergroessern_durch_das_andere_Programm_dann_Remap_beim_Sperren)
{
    BeoIPCTests t;
    auto& first = t.Open();
    auto& second = t.Open();
    for (auto i = 0; i < 80; i++)
        second.NameId(PadRight(std::format("N{:03}", i), 200, 'y'));

    // Without wake-up call: the next lock with RefreshBody maps Body.2 (present → only append).
    CHECK_EQ(second.NameId(PadRight("N050", 200, 'y')), first.NameId(PadRight("N050", 200, 'y')));
    CHECK_EQ(PadRight("N000", 200, 'y'), first.IdToName(second.NameId(PadRight("N000", 200, 'y'))));
}

TEST(BeoIPCTests, Schliessen_nach_Vergroessern_weckt_bis_ein_anderes_Programm_den_neuen_Body_haelt)
{
    BeoIPCTests t;
    auto grower = std::make_unique<TBeoIpc>();
    grower->SetGroupName(t.group);
    CHECK(grower->Open(false));
    auto& other = t.Open();
    for (auto i = 0; i < 80; i++)
        grower->NameId(PadRight(std::format("Z{:03}", i), 200, 'z'));

    // The wake-up call from NotifyProcesses has not been picked up: Close wakes "other" itself (SendMessageTimeout).
    CHECK(!grower->Close());
    grower->Dispose();

    const View view(std::format("BeoIpc.{}.Body.2", DotNet::ToUpperInvariant(t.group)));
    const auto processes = Processes(view);
    CHECK_EQ(size_t{1}, processes.size());
    CHECK_EQ(2, processes.at(other.ProcessNumber()).first);
    CHECK(other.NameId(PadRight("Z001", 200, 'z')) != 0);
}

TEST(BeoIPCTests, Notify_haengt_an_weckt_einmal_und_das_Fenster_stellt_zu)
{
    BeoIPCTests t;
    auto& player = t.Open();
    auto& server = t.Open();
    std::vector<TBeoIpcMessage> received;
    auto& radio = t.Client(server, "MlRadio", "Source;MlSource;MlRadio");
    radio.AddCommand("Play", [&](TBeoIpcClient&, TBeoIpcMessage& m) { received.push_back(m); });
    auto& tobler = t.Client(player, "Tobler", "Tobler");
    TBeoMessageWindow::ProcessMessages();

    const auto play = player.NameId("Play");
    CHECK(tobler.Send(radio.Id(), play, {1, 2, 3}));
    CHECK(tobler.Send(radio.Id(), play, {4}));
    CHECK(!tobler.Send(player.NameId("GibtEsNicht"), play, {}));
    TBeoMessageWindow::ProcessMessages();

    CHECK_EQ(size_t{2}, received.size());
    CHECK_EQ((Bytes{1, 2, 3}), received[0].Data());
    CHECK_EQ((Bytes{4}), received[1].Data());
    CHECK_EQ(tobler.Id(), received[0].Sender());
    CHECK_EQ(radio.Id(), received[0].Target());
    CHECK_EQ(received[0].Serial() + 1, received[1].Serial());
    CHECK(TBeoIpcClient::IsNotCall(received[0]));
}

TEST(BeoIPCTests, Teilnehmer_mit_vorhandenem_Namen_wird_nicht_geoeffnet)
{
    BeoIPCTests t;
    auto& database = t.Open();
    t.Client(database, "System", "System");
    auto& second = t.Client(database, "system", "System");

    CHECK(!second.Active());
}

TEST(BeoIPCTests, NotifyAll_nur_an_Teilnehmer_des_Typs)
{
    BeoIPCTests t;
    auto& database = t.Open();
    std::vector<std::string> hits;
    auto& system = t.Client(database, "System", "System");
    auto& radio = t.Client(database, "MlRadio", "Source;MlSource");
    auto& cd = t.Client(database, "MlCd", "Source;MlSource");
    const auto hit = [&](TBeoIpcClient& c, TBeoIpcMessage&) { hits.push_back(c.ClientName()); };
    radio.AddCommand("Close", hit);
    cd.AddCommand("Close", hit);
    system.AddCommand("Close", hit);
    TBeoMessageWindow::ProcessMessages();

    CHECK(system.SendAll({database.NameId("Source")}, database.NameId("Close"), {}));
    CHECK(!system.SendAll({database.NameId("GibtEsNicht")}, database.NameId("Close"), {}));
    TBeoMessageWindow::ProcessMessages();

    std::sort(hits.begin(), hits.end());
    CHECK_EQ((std::vector<std::string>{"MlCd", "MlRadio"}), hits);
}

TEST(BeoIPCTests, SetProperty_ersetzt_und_Debug_bekommt_Kopien)
{
    BeoIPCTests t;
    auto& sniffer = t.Open();
    auto& server = t.Open();
    std::vector<TBeoIpcMessage> copies;
    auto& debug = t.Client(sniffer, "Debug", "Debug");
    debug.AddCommand("OnProperty", [&](TBeoIpcClient&, TBeoIpcMessage& m) { copies.push_back(m); });
    debug.AddCommand("OnNotify", [&](TBeoIpcClient&, TBeoIpcMessage& m) { copies.push_back(m); });
    auto& system = t.Client(server, "System", "System");
    auto& tobler = t.Client(server, "Tobler", "Tobler");
    TBeoMessageWindow::ProcessMessages();
    copies.clear();

    const auto option = server.NameId("Option");
    CHECK(server.SetProperty(system.Id(), option, {1, 2, 3, 4}));
    CHECK(server.SetProperty(system.Id(), option, {9, 9, 9, 9}));
    CHECK_EQ((std::optional<Bytes>(Bytes{9, 9, 9, 9})), server.GetProperty(system.Id(), option));
    CHECK(!server.GetProperty(system.Id(), server.NameId("GibtEsNicht")));
    CHECK(!server.SetProperty(server.NameId("GibtEsNicht"), option, {}));

    system.Send(tobler.Id(), server.NameId("Hallo"), {7});
    TBeoMessageWindow::ProcessMessages();

    CHECK_EQ(size_t{3}, copies.size());
    CHECK_EQ(server.NameId("OnProperty"), copies[0].Name());
    CHECK_EQ(option, copies[0].Sender());
    CHECK_EQ(0, copies[0].Serial());
    CHECK_EQ(size_t{4 + 0x24}, copies[0].Data().size());
    CHECK_EQ((Bytes{9, 9, 9, 9, 0}), Head(copies[1].Data(), 5));
    // OnNotify: entire block including header (target, name, sender …), running no. of the copy 0.
    const auto& notify = copies[2];
    CHECK_EQ(server.NameId("OnNotify"), notify.Name());
    CHECK_EQ(system.Id(), notify.Sender());
    CHECK_EQ(0, notify.Serial());
    CHECK_EQ(size_t{1 + 0x24}, notify.Data().size());
    CHECK_EQ(tobler.Id(), ToInt32(notify.Data(), 8));
    CHECK_EQ(server.NameId("Hallo"), ToInt32(notify.Data(), 0xC));
    CHECK_EQ(7, notify.Data()[0x20]);
}

TEST(BeoIPCTests, Call_liefert_das_Ergebnis_des_Empfaengers)
{
    BeoIPCTests t;
    auto& player = t.Open();
    auto& server = t.Open();
    auto& system = t.Client(server, "System", "System");
    system.AddCommand("LastVolume", [](TBeoIpcClient& c, TBeoIpcMessage& m) {
        CHECK(!TBeoIpcClient::IsNotCall(m));
        CHECK(!c.Result(m, {0x2A, 0, 0, 0})); // like the original: always False
        CHECK(TBeoIpcClient::IsNotCall(m));   // flag of the local copy cleared
    });
    system.AddCommand("Silent", [](TBeoIpcClient&, TBeoIpcMessage&) {});
    auto& tobler = t.Client(player, "Tobler", "Tobler");
    TBeoMessageWindow::ProcessMessages();

    std::optional<Bytes> result;
    CHECK(tobler.Call(system.Id(), player.NameId("LastVolume"), {}, result));
    CHECK_EQ((std::optional<Bytes>(Bytes{0x2A, 0, 0, 0})), result);
    CHECK(tobler.Call(system.Id(), player.NameId("Silent"), {1}, result));
    CHECK(!result);
    std::optional<Bytes> ignored;
    CHECK(!tobler.Call(player.NameId("GibtEsNicht"), player.NameId("Silent"), {}, ignored));
}

TEST(BeoIPCTests, Beendetes_Programm_wird_ausgetragen_und_OnDied_gemeldet)
{
    BeoIPCTests t;
    auto& player = t.Open();
    std::vector<TBeoIpcMessage> died;
    auto& tobler = t.Client(player, "Tobler", "Tobler");
    tobler.AddCommand("OnDied", [&](TBeoIpcClient&, TBeoIpcMessage& m) { died.push_back(m); });

    // C++ port: like the C# test, "crashed" and its participant are never disposed (left alive until the end).
    auto crashed = new TBeoIpc();
    crashed->SetGroupName(t.group);
    CHECK(crashed->Open(false));
    auto system = BeoIPCTests::NewClient(*crashed, "System", "System").release();
    system->Send(0, crashed->NameId("Hallo"), {});
    TBeoMessageWindow::ProcessMessages();
    // Simulate a crash: the process mutex disappears without the program unregistering.
    ((*crashed).*Get(ProcessMutexTag{})).Close();

    tobler.Send(0, player.NameId("Ping"), {}); // broadcast cleans up first
    TBeoMessageWindow::ProcessMessages();

    CHECK_EQ(size_t{1}, died.size());
    CHECK_EQ(system->Id(), died[0].Sender());
    std::optional<Bytes> ignored;
    CHECK(!tobler.Call(system->Id(), player.NameId("Ping"), {}, ignored));
    // The name is free again.
    CHECK(t.Client(player, "System", "System").Active());
}
