// C++ port of BeoIPC.cs.
#include "BeoIPC.h"

#include <algorithm>
#include <cstring>
#include <format>
#include <thread>

namespace BeoIpcML {

using DotNet::TryFinally;

namespace {

void CopyTo(const Bytes& data, uint8_t* target)
{
    std::copy(data.begin(), data.end(), target);
}

void WriteInt32(Bytes& bytes, size_t index, int32_t value)
{
    std::memcpy(bytes.data() + index, &value, sizeof(value));
}

HWND Window(int32_t value)
{
    return reinterpret_cast<HWND>(static_cast<intptr_t>(value));
}

// RegistryKey.GetValue(name) as string; null if missing or not a string.
std::optional<std::string> RegString(HKEY key, const std::string& name)
{
    const auto wideName = DotNet::Wide(name);
    DWORD size = 0;
    if (RegGetValueW(key, nullptr, wideName.c_str(), RRF_RT_REG_SZ, nullptr, nullptr, &size) != ERROR_SUCCESS)
        return std::nullopt;
    std::wstring value(size / sizeof(wchar_t), L'\0');
    if (RegGetValueW(key, nullptr, wideName.c_str(), RRF_RT_REG_SZ, nullptr, value.data(), &size) != ERROR_SUCCESS)
        return std::nullopt;
    value.resize(wcsnlen(value.c_str(), value.size()));
    return DotNet::Utf8(value);
}

// Registry.CurrentUser.CreateSubKey(key) with SetValue(name, string) for each pair.
void RegCreate(const std::string& key, const std::vector<std::pair<std::string, std::string>>& values)
{
    HKEY k;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, DotNet::Wide(key).c_str(), 0, nullptr, 0, KEY_WRITE, nullptr, &k, nullptr) != ERROR_SUCCESS)
        return;
    for (const auto& [name, value] : values)
    {
        const auto wide = DotNet::Wide(value);
        RegSetValueExW(k, DotNet::Wide(name).c_str(), 0, REG_SZ, reinterpret_cast<const BYTE*>(wide.c_str()),
            static_cast<DWORD>((wide.size() + 1) * sizeof(wchar_t)));
    }
    RegCloseKey(k);
}

} // namespace

// ---- TBeoIpcMessage ----

TBeoIpcMessage TBeoIpcMessage::Read(const uint8_t* block)
{
    int32_t m[8];
    std::memcpy(m, block, sizeof(m));
    Bytes data(block + 0x20, block + 0x20 + m[7]);
    return TBeoIpcMessage(m[0], m[1], m[2], m[3], m[4], m[5], m[6], std::move(data));
}

// ---- TBeoIpc ----

std::unique_ptr<TBeoMutex> TBeoIpc::appMutex;

TBeoIpc::TBeoIpc()
{
    wmNotify = RegisterWindowMessageW(L"WM_BEOIPC_NOTIFY");
    wmCall = RegisterWindowMessageW(L"WM_BEOIPC_CALL");
    messageWindow.OnMessage = [this](TMessage& message, bool& handled) { MessageHandler(message, handled); };
}

TBeoIpc::~TBeoIpc()
{
    Dispose();
}

void TBeoIpc::SetGroupName(const std::string& value)
{
    if (value != groupName)
        Close();
    groupName = value;
}

void TBeoIpc::SetClientDiedName(const std::string& value)
{
    clientDiedName = value;
    if (active)
        clientDiedId = NameId(value);
}

void TBeoIpc::SetClientAttachName(const std::string& value)
{
    clientAttachName = value;
    if (active)
        clientAttachId = NameId(value);
}

void TBeoIpc::SetClientDetachName(const std::string& value)
{
    clientDetachName = value;
    if (active)
        clientDetachId = NameId(value);
}

// ---- Opening and closing ----

bool TBeoIpc::Open(bool keepLocked)
{
    if (active)
    {
        if (keepLocked)
            mutex.Lock(Infinite);
        return true;
    }

    damaged = true;
    const auto n = DotNet::ToUpperInvariant(groupName);
    Retry([&] { mutex.Open(std::format("BeoIpc.{}.Mutex", n)); });
    mutex.Lock(Infinite);
    // C++ port: the body returns a value only where C# returns inside try.
    const auto early = TryFinally(
        [&]() -> std::optional<bool> {
            head.Open(std::format("BeoIpc.{}.Head", n), mutex, HeadFixed, 0);
            headData = head.FixedData();
            if (head.FixedSize() != HeadFixed)
                return false;
            if (HeadInt(0x100) == 0)
            {
                // New: name, id 0xCF, Generation 1, data size of the Body 0x4000.
                const auto bytes = DotNet::Utf8ToLatin1(n);
                const auto length = std::min<size_t>(bytes.size(), 0x100);
                std::copy(bytes.begin(), bytes.begin() + static_cast<std::ptrdiff_t>(length), headData);
                headData[length] = 0;
                HeadInt(0x100) = 0xCF;
                HeadInt(0x104) = 1;
                HeadInt(0x108) = 0x4000;
                body.Open(std::format("BeoIpc.{}.Body.{}", n, HeadInt(0x104)), mutex, BodyFixed, HeadInt(0x108));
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
                body.Open(std::format("BeoIpc.{}.Body.{}", n, HeadInt(0x104)), mutex, BodyFixed, HeadInt(0x108));
                bodyData = body.PtrToOffset(body.FixedData());
                if (body.FixedSize() != BodyFixed || F(FGeneration) != HeadInt(0x104))
                    return false;
            }

            F(FCounter)++;
            processNumber = F(FCounter);
            auto existed = false;
            Retry([&] { processMutex.Open(std::format("BeoIpc.{}.Mutex.{}", n, processNumber), existed); });
            processMutex.Lock(Infinite);
            if (existed)
                return false;
            Retry([&] { messageWindow.Open(); });
            processRecord = AddProcess();
            active = true;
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
            if (OnOpen)
                OnOpen(*this);

            if (active)
            {
                auto ok = true;
                for (const auto client : std::vector<TBeoIpcClient*>(clients))
                {
                    ok = client->Open();
                    if (!ok)
                        break;
                }
                if (ok)
                {
                    for (const auto client : std::vector<TBeoIpcClient*>(clients))
                    {
                        if (client->OnOpen)
                            client->OnOpen(*client);
                    }
                }
                else
                {
                    for (const auto client : std::vector<TBeoIpcClient*>(clients))
                        client->Close();
                    if (OnClose)
                        OnClose(*this);
                    active = false;
                }
            }
            return std::nullopt;
        },
        [&] {
            if (active)
            {
                if (!keepLocked)
                    mutex.UnLock();
            }
            else
            {
                if (processRecord != 0)
                {
                    const auto record = processRecord;
                    processRecord = 0;
                    RemoveProcess(record);
                }
                messageWindow.Close();
                body.Close();
                head.Close();
                processMutex.Close();
                mutex.Close();
                bodyData = 0;
                headData = nullptr;
                if (damaged && OnDamaged)
                    OnDamaged(*this);
            }
        });
    return early ? *early : active;
}

bool TBeoIpc::Close()
{
    const auto wasClosed = !active;
    if (wasClosed)
        return true;
    Lock(Infinite);
    TryFinally(
        [&] {
            TryFinally(
                [&] {
                    for (const auto client : std::vector<TBeoIpcClient*>(clients))
                    {
                        if (client->Active() && client->OnClose)
                            client->OnClose(*client);
                    }
                    if (OnClose)
                        OnClose(*this);
                },
                [&] {
                    for (const auto client : std::vector<TBeoIpcClient*>(clients))
                        client->Close();
                });
        },
        [&] {
            std::vector<int> woken;
            while (true)
            {
                RefreshBody();
                if (processRecord != 0)
                {
                    const auto record = processRecord;
                    processRecord = 0;
                    RemoveProcess(record);
                }
                Cleanup();

                // Has another program mapped the current Generation (or is there none left)?
                auto entry = F(FProcesses);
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
                while (std::find(woken.begin(), woken.end(), entry) != woken.end())
                {
                    entry = B(entry);
                    if (entry == 0)
                    {
                        woken.clear();
                        entry = F(FProcesses);
                    }
                }
                woken.push_back(entry);
                const auto window = Window(B(entry + 0xC));
                const auto number = B(entry + 4);
                while (mutex.GetLocked())
                    Unlock();
                DWORD_PTR ignored;
                SendMessageTimeoutW(window, wmNotify, static_cast<WPARAM>(number), 0, SMTO_BLOCK, 200, &ignored);
                Lock(Infinite);
            }

            messageWindow.Close();
            body.Close();
            head.Close();
            processMutex.Close();
            mutex.Close();
            cache.clear();
            bodyData = 0;
            headData = nullptr;
            active = false;
        });
    return wasClosed;
}

void TBeoIpc::Dispose()
{
    Close();
    while (!clients.empty())
        clients[0]->SetIpc(nullptr);
    messageWindow.Dispose();
    body.Dispose();
    head.Dispose();
    processMutex.Dispose();
    mutex.Dispose();
}

bool TBeoIpc::Lock(uint32_t timeout)
{
    return active && mutex.Lock(timeout);
}

void TBeoIpc::Unlock()
{
    mutex.UnLock();
}

// ---- Body: refresh and grow ----

void TBeoIpc::RefreshBody()
{
    if (!mutex.GetLocked())
        throw Assertion(0x254);
    if (HeadInt(0x104) == F(FGeneration))
        return;
    body.Remap(std::format("BeoIpc.{}.Body.{}", HeadName(), HeadInt(0x104)), HeadInt(0x108));
    UpdatePointers();
    if (body.FixedSize() == BodyFixed && F(FGeneration) == HeadInt(0x104))
        return;

    damaged = true;
    for (const auto client : clients)
        client->SetActive(false);
    messageWindow.Close();
    body.Close();
    head.Close();
    processMutex.Close();
    mutex.Close();
    processRecord = 0;
    bodyData = 0;
    headData = nullptr;
    active = false;
    if (OnDamaged)
        OnDamaged(*this);
}

/// <summary>
/// 0x41e9c48 (Assert 0x240/0x242): mapping after remap; the own process record takes over the Body Generation
/// (from this other programs see at close that the new Body is held). Name not confirmed in the original.
/// </summary>
void TBeoIpc::UpdatePointers()
{
    if (!mutex.GetLocked())
        throw Assertion(0x240);
    bodyData = body.PtrToOffset(body.FixedData());
    if (HeadInt(0x104) != F(FGeneration))
        throw Assertion(0x242);
    if (processRecord != 0)
        B(processRecord + 8) = F(FGeneration);
    for (const auto client : clients)
        client->UpdateRecord();
}

/// <summary>
/// 0x41e9ff8 (Assert 0x29E/0x2B3/0x2B8): request a block in the Body; if there is no space, create a new Generation:
/// data size = previous region size + (L + 0x4000) rounded down to 0x4000, map Body.&lt;Gen&gt; anew
/// (Relocate), then wake the other programs. Result is a reference. Name not confirmed in the original.
/// </summary>
int TBeoIpc::AllocBody(int length)
{
    AssertLocked(0x29E);
    auto p = body.Alloc(length);
    if (p != nullptr)
        return body.PtrToOffset(p);

    HeadInt(0x104)++;
    HeadInt(0x108) = body.MappedSize() + ((length + 0x4000) & ~0x3FFF);
    const auto name = std::format("BeoIpc.{}.Body.{}", HeadName(), HeadInt(0x104));
    Retry([&] { body.Remap(name, HeadInt(0x108)); });
    bodyData = body.PtrToOffset(body.FixedData());
    if (body.FixedSize() != BodyFixed)
        throw Assertion(0x2B3);
    F(FGeneration) = HeadInt(0x104);
    UpdatePointers();
    p = body.Alloc(length);
    if (p == nullptr)
        throw Assertion(0x2B8);
    NotifyProcesses();
    return body.PtrToOffset(p);
}

/// <summary>
/// 0x41e9f0c (Assert 0x27F): wake every program that has not yet mapped the new Generation and is not already
/// woken, with WM_BEOIPC_NOTIFY (wParam = process number, lParam = 0). Name not confirmed in the original.
/// </summary>
void TBeoIpc::NotifyProcesses()
{
    AssertLocked(0x27F);
    Cleanup();
    for (auto entry = F(FProcesses); entry != 0;)
    {
        const auto next = B(entry);
        if (HeadInt(0x104) != B(entry + 8) && B(entry + 0x10) == 0)
        {
            B(entry + 0x10)++;
            PostMessageW(Window(B(entry + 0xC)), wmNotify, static_cast<WPARAM>(B(entry + 4)), 0);
        }
        entry = next;
    }
}

/// <summary>0x41ea254 (Assert 0x2C2). Name not confirmed in the original.</summary>
void TBeoIpc::FreeBody(int reference)
{
    AssertLocked(0x2C2);
    body.Free(body.OffsetToPtr(reference));
}

// ---- Names ----

int TBeoIpc::NameId(const std::string& value)
{
    if (value.empty() || value == "*" || !active)
        return 0;
    const auto key = DotNet::ToUpperInvariant(value);
    if (const auto item = cache.find(key); item != cache.end())
        return item->second.Id();

    int id = 0;
    Lock(Infinite);
    const auto found = TryFinally(
        [&]() -> std::optional<int> {
            RefreshBody();
            for (auto entry = F(FNames); entry != 0; entry = B(entry))
            {
                if (DotNet::EqualsOrdinalIgnoreCase(ReadString(entry + 8), value))
                    return B(entry + 4);
            }

            const auto bytes = DotNet::Utf8ToLatin1(value);
            const auto e = AllocBody(static_cast<int>(bytes.size()) + 13);
            F(FCounter)++;
            B(e + 4) = F(FCounter);
            CopyTo(bytes, P(e + 8));
            *(P(e + 8) + bytes.size()) = 0;
            B(e) = F(FNames);
            F(FNames) = e;
            id = B(e + 4);
            return std::nullopt;
        },
        [&] { Unlock(); });
    if (found)
        return *found;
    cache.insert_or_assign(key, TBeoIpcNameItem(value, id));
    return id;
}

std::string TBeoIpc::IdToName(int id)
{
    if (id == 0 || !active)
        return "";
    Lock(Infinite);
    return TryFinally(
        [&]() -> std::string {
            RefreshBody();
            for (auto entry = F(FNames); entry != 0; entry = B(entry))
            {
                if (B(entry + 4) == id)
                    return ReadString(entry + 8);
            }
            return "";
        },
        [&] { Unlock(); });
}

// ---- Records ----

/// <summary>0x41ecbdc (Assert 0x7FD): link the own process record in at the front. Name not confirmed in the original.</summary>
int TBeoIpc::AddProcess()
{
    AssertLocked(0x7FD);
    const auto p = AllocBody(0x14);
    B(p + 4) = processNumber;
    B(p + 8) = F(FGeneration);
    B(p + 0xC) = static_cast<int32_t>(reinterpret_cast<intptr_t>(messageWindow.Handle()));
    B(p) = F(FProcesses);
    F(FProcesses) = p;
    return p;
}

/// <summary>0x41ecca4 (Assert 0x80F): unlink and free the process record. Name not confirmed in the original.</summary>
void TBeoIpc::RemoveProcess(int p)
{
    AssertLocked(0x80F);
    Unlink(bodyData + FProcesses, p);
    FreeBody(p);
}

int TBeoIpc::AddClient(const std::vector<int>& types, bool link)
{
    AssertLocked(0x82D);
    auto t = 0;
    if (!types.empty())
    {
        const auto count = static_cast<int>(types.size());
        const auto size = count * 4 + 8;
        t = AllocBody(size);
        B(t) = count;
        for (auto i = 0; i < count; i++)
            B(t + 4 + 4 * i) = types[static_cast<size_t>(i)];
        B(t + 4 + 4 * count) = 0; // Original: uninitialized memory from GetMem
    }
    const auto c = AllocBody(0x1C);
    B(c + 8) = processRecord;
    B(c + 0x10) = t;
    if (link)
    {
        B(c) = F(FClients);
        F(FClients) = c;
    }
    return c;
}

void TBeoIpc::RemoveClient(int c, bool unlink)
{
    AssertLocked(0x84A);
    if (unlink)
        Unlink(bodyData + FClients, c);
    const auto types = B(c + 0x10);
    FreeBody(c);
    if (types != 0)
        FreeBody(types);
}

int TBeoIpc::FindClient(int id)
{
    AssertLocked(0x57F);
    for (auto c = F(FClients); c != 0; c = B(c))
    {
        if (B(c + 4) == id)
            return c;
    }
    return 0;
}

/// <summary>0x41eb9f0 (Assert 0x593). Name not confirmed in the original.</summary>
int TBeoIpc::FindProperty(int c, int id)
{
    AssertLocked(0x593);
    for (auto e = B(c + 0x18); e != 0; e = B(e))
    {
        if (B(e + 4) == id)
            return e;
    }
    return 0;
}

/// <summary>0x41ecf74 (Assert 0x869): create a property record, link it in at the front. Name not confirmed in the original.</summary>
int TBeoIpc::AddProperty(int c, int length, bool link)
{
    AssertLocked(0x869);
    const auto e = AllocBody(length + 0x10);
    if (link)
    {
        B(e) = B(c + 0x18);
        B(c + 0x18) = e;
    }
    return e;
}

void TBeoIpc::RemoveProperty(int c, int e, bool unlink)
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
int TBeoIpc::NewMsg(int c, int length, bool link)
{
    AssertLocked(0x89A);
    if (link && c == 0)
        throw Assertion(0x89C);
    const auto m = AllocBody(length + 0x24);
    B(m + 0x18) = DotNet::TickCount();
    B(m + 0x1C) = length;
    if (link)
    {
        if (B(c + 0x14) == 0)
        {
            B(c + 0x14) = m;
        }
        else
        {
            auto last = B(c + 0x14);
            while (B(last) != 0)
                last = B(last);
            B(last) = m;
        }
    }
    return m;
}

void TBeoIpc::RemoveMessage(int c, int m, bool unlink)
{
    AssertLocked(0x8B7);
    if (unlink)
        Unlink(c + 0x14, m);
    FreeBody(m);
}

// Unlink a record from a singly linked list (loops in 0x41ecca4, 0x41ece7c, 0x41ed044, 0x41ed264).
void TBeoIpc::Unlink(int listHead, int entry)
{
    auto current = B(listHead);
    if (current == 0)
        return;
    if (current == entry)
    {
        B(listHead) = B(entry);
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
void TBeoIpc::Wake(int c)
{
    AssertLocked(0x51F);
    if (B(c + 0xC) != 0)
        return;
    B(c + 0xC)++;
    const auto p = B(c + 8);
    B(p + 0x10)++;
    PostMessageW(Window(B(p + 0xC)), wmNotify, static_cast<WPARAM>(B(p + 4)), static_cast<LPARAM>(B(c + 4)));
}

// ---- Liveness check ----

/// <summary>
/// 0x41eb5c8 (Assert 0x537): a program is alive as long as its process mutex exists (CreateMutex reports 183).
/// Otherwise remove its participants including messages and properties, delete the process record and for each
/// participant OnDied (sender = participant) to all. Name not confirmed in the original.
/// </summary>
bool TBeoIpc::CheckProcess(int p)
{
    AssertLocked(0x537);
    if (B(p + 4) == processNumber)
        return true;
    auto existed = false;
    TBeoMutex probe;
    Retry([&] { probe.Open(std::format("BeoIpc.{}.Mutex.{}", HeadName(), B(p + 4)), existed); });
    probe.Dispose();
    if (existed)
        return true;

    std::vector<int> died;
    for (auto c = F(FClients); c != 0;)
    {
        const auto next = B(c);
        if (B(c + 8) == p)
        {
            died.push_back(B(c + 4));
            for (auto m = B(c + 0x14); m != 0; m = B(c + 0x14))
                RemoveMessage(c, m, true);
            for (auto e = B(c + 0x18); e != 0; e = B(c + 0x18))
                RemoveProperty(c, e, true);
            RemoveClient(c, true);
        }
        c = next;
    }
    RemoveProcess(p);
    for (const auto id : died)
        Notify(id, 0, clientDiedId, {});
    return false;
}

void TBeoIpc::Cleanup()
{
    AssertLocked(0x56E);
    for (auto p = F(FProcesses); p != 0;)
    {
        const auto next = B(p);
        CheckProcess(p);
        p = next;
    }
}

// ---- Properties ----

std::optional<Bytes> TBeoIpc::GetProperty(int clientId, int nameId)
{
    Lock(Infinite);
    return TryFinally(
        [&]() -> std::optional<Bytes> {
            RefreshBody();
            const auto c = FindClient(clientId);
            if (c == 0)
                return std::nullopt;
            const auto e = FindProperty(c, nameId);
            if (e == 0)
                return std::nullopt;
            return Bytes(P(e + 0xC), P(e + 0xC) + B(e + 8));
        },
        [&] { Unlock(); });
}

bool TBeoIpc::SetProperty(int clientId, int nameId, const Bytes& data)
{
    Lock(Infinite);
    return TryFinally(
        [&] {
            RefreshBody();
            const auto c = FindClient(clientId);
            if (c == 0 || !IsAlive(c))
                return false;
            const auto old = FindProperty(c, nameId);
            if (old != 0)
                RemoveProperty(c, old, true);
            const auto length = static_cast<int>(data.size());
            const auto e = AddProperty(c, length, true);
            B(e + 4) = nameId;
            B(e + 8) = length;
            CopyTo(data, P(e + 0xC));

            if (F(FDebug) != 0 && debugClientId != clientId)
            {
                const auto m = NewMsg(F(FDebug), length + 0x24, true);
                B(m + 0x10) = nameId;
                B(m + 8) = debugClientId;
                B(m + 0xC) = debugPropertyId;
                CopyTo(data, P(m + 0x20));
                Wake(F(FDebug));
            }
            return true;
        },
        [&] { Unlock(); });
}

// ---- Messages ----

bool TBeoIpc::Notify(int sender, int target, int name, const Bytes& data)
{
    if (!active)
        throw EBeoException("TBeoIpc.Notify: Not active");
    Lock(Infinite);
    return TryFinally(
        [&] {
            RefreshBody();
            auto result = false;
            if (target != 0)
            {
                const auto c = FindClient(target);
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
                for (auto c = F(FClients); c != 0;)
                {
                    const auto next = B(c);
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
        },
        [&] { Unlock(); });
}

bool TBeoIpc::NotifyAll(int sender, const std::vector<int>& types, int name, const Bytes& data)
{
    if (!active)
        throw EBeoException("TBeoIpc.NotifyAll: Not active");
    Lock(Infinite);
    return TryFinally(
        [&] {
            RefreshBody();
            // 0x41ed74c
            auto result = false;
            Cleanup();
            const auto contains = [&](int value) { return std::find(types.begin(), types.end(), value) != types.end(); };
            for (auto c = F(FClients); c != 0;)
            {
                const auto next = B(c);
                auto match = contains(0);
                const auto t = B(c + 0x10);
                if (!match && t != 0)
                {
                    for (auto i = 0; i < B(t) && !match; i++)
                        match = contains(B(t + 4 + 4 * i));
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
        },
        [&] { Unlock(); });
}

/// <summary>
/// 0x41ed350 / 0x41ed618: append the message to the participant's queue and wake it; "Debug" gets
/// a copy of the whole block as OnNotify (sequence no 0) if neither sender nor recipient is "Debug".
/// Name not confirmed in the original.
/// </summary>
void TBeoIpc::Deliver(int c, int serial, int sender, int name, const Bytes& data)
{
    const auto length = static_cast<int>(data.size());
    const auto m = NewMsg(c, length, true);
    B(m + 8) = B(c + 4);
    B(m + 0x10) = sender;
    B(m + 0xC) = name;
    B(m + 0x14) = serial;
    CopyTo(data, P(m + 0x20));
    Wake(c);
    if (F(FDebug) != 0 && sender != debugClientId && B(c + 4) != debugClientId)
        DebugCopy(m, length + 0x24, sender, debugNotifyId);
}

// Copy of a block to "Debug" (common part of 0x41ed350 and 0x41ed964).
void TBeoIpc::DebugCopy(int m, int length, int sender, int name)
{
    const auto d = NewMsg(F(FDebug), length, true);
    B(d + 0x10) = sender;
    B(d + 8) = debugClientId;
    B(d + 0xC) = name;
    B(d + 0x14) = 0;
    std::memmove(P(d + 0x20), P(m), static_cast<size_t>(length));
    Wake(F(FDebug));
}

bool TBeoIpc::Call(int sender, int target, int name, bool block, int timeout, const Bytes& data, std::optional<Bytes>& result)
{
    result.reset();
    if (!active)
        throw EBeoException("TBeoIpc.Call: Not active");
    if (mutex.GetLocked())
        throw EBeoException("TBeoIpc.Call: Locked");

    HWND window = nullptr;
    int number = 0, serial = 0, mo = 0;
    const auto length = static_cast<int>(data.size());
    Lock(Infinite);
    const auto accepted = TryFinally(
        [&] {
            RefreshBody();
            const auto c = FindClient(target);
            if (c == 0 || !IsAlive(c))
                return false;
            const auto p = B(c + 8);
            number = B(p + 4);
            window = Window(B(p + 0xC));
            F(FSerial)++;
            serial = F(FSerial);
            mo = NewMsg(0, length, false);
            B(mo + 0x14) = serial;
            B(mo) = mo;
            B(mo + 4) = -1;
            B(mo + 0x10) = sender;
            B(mo + 8) = target;
            B(mo + 0xC) = name;
            B(mo + 0x1C) = length;
            CopyTo(data, P(mo + 0x20));
            if (F(FDebug) != 0 && debugClientId != sender && debugClientId != target)
            {
                const auto d = NewMsg(F(FDebug), length + 0x24, true);
                B(d + 0x10) = sender;
                B(d + 8) = debugClientId;
                B(d + 0xC) = debugCallId;
                std::memmove(P(d + 0x20), P(mo), static_cast<size_t>(B(d + 0x1C)));
                Wake(F(FDebug));
            }
            return true;
        },
        [&] { Unlock(); });
    if (!accepted)
        return false;

    const auto r = mutex.GetLocked()
        ? 0
        : BeoMediaCommunication::BeoSendMessage(window, wmCall, static_cast<WPARAM>(number), static_cast<LPARAM>(mo), block, timeout);

    Lock(Infinite);
    return TryFinally(
        [&] {
            RefreshBody();
            auto ok = r == mo;
            Bytes header(0x24);
            if (ok && B(mo + 4) == 0)
            {
                const auto a = B(mo);
                ok = B(a) == mo;
                if (ok)
                {
                    if (F(FDebug) != 0)
                        std::memcpy(header.data(), P(a), 0x24);
                    if (B(a + 0x1C) > 0)
                        result = Bytes(P(a + 0x20), P(a + 0x20) + B(a + 0x1C));
                    RemoveMessage(0, a, false);
                }
            }
            RemoveMessage(0, mo, false);

            if (F(FDebug) != 0 && debugClientId != sender && debugClientId != target)
            {
                if (!result)
                {
                    // +0 and +0x18 remain undetermined in the original (stack content); here 0.
                    WriteInt32(header, 4, -1);
                    WriteInt32(header, 8, sender);
                    WriteInt32(header, 0xC, name);
                    WriteInt32(header, 0x10, target);
                    WriteInt32(header, 0x14, serial);
                    WriteInt32(header, 0x1C, 0);
                }
                const auto resultLength = result ? static_cast<int>(result->size()) : 0;
                const auto d = NewMsg(F(FDebug), resultLength + 0x24, true);
                B(d + 0x10) = sender;
                B(d + 8) = debugClientId;
                B(d + 0xC) = debugResultId;
                CopyTo(header, P(d + 0x20));
                if (result)
                    CopyTo(*result, P(d + 0x20 + 0x24));
                Wake(F(FDebug));
            }
            return ok;
        },
        [&] { Unlock(); });
}

bool TBeoIpc::IpcResult(int clientId, TBeoIpcMessage& message, const Bytes& data)
{
    if (!active || message.flag == 0)
        return false;
    message.flag = 0;
    Lock(Infinite);
    TryFinally(
        [&] {
            RefreshBody();
            const auto length = static_cast<int>(data.size());
            const auto r = NewMsg(0, length, false);
            B(r) = message.Next();
            B(r + 8) = message.Sender();
            B(r + 0x10) = clientId;
            B(r + 0xC) = message.Name();
            B(r + 0x14) = message.Serial();
            B(r + 0x1C) = length;
            CopyTo(data, P(r + 0x20));
            const auto a = message.Next();
            B(a + 4) = 0;
            B(a) = r;
        },
        [&] { Unlock(); });
    ReplyMessage(static_cast<LRESULT>(message.Next()));
    return false;
}

// ---- Window messages ----

/// <summary>
/// 0x41eb320 (OnMessage of the message window): WM_BEOIPC_NOTIFY with participant number → empty its queue,
/// without → only decrement the wake counter (after RefreshBody, so the program maps a new Body);
/// WM_BEOIPC_CALL → copy the call block and deliver it to the participant. Name not confirmed in the original.
/// </summary>
void TBeoIpc::MessageHandler(TMessage& message, bool& handled)
{
    if (!active || static_cast<int>(message.WParam) != processNumber)
        return;
    if (message.Msg == wmNotify)
    {
        handled = true;
        message.Result = static_cast<LRESULT>(message.WParam);
        if (message.LParam != 0)
        {
            for (const auto client : std::vector<TBeoIpcClient*>(clients))
            {
                if (client->Active() && client->Id() == static_cast<int>(message.LParam))
                {
                    client->Drain();
                    return;
                }
            }
        }
        Lock(Infinite);
        TryFinally(
            [&] {
                RefreshBody();
                if (B(processRecord + 0x10) != 0)
                    B(processRecord + 0x10)--;
            },
            [&] { Unlock(); });
    }
    else if (message.Msg == wmCall)
    {
        handled = true;
        message.Result = message.LParam;
        TBeoIpcClient* receiver = nullptr;
        std::optional<TBeoIpcMessage> copy;
        Lock(Infinite);
        TryFinally(
            [&] {
                RefreshBody();
                const auto m = static_cast<int>(message.LParam);
                if (B(m) == m)
                {
                    for (const auto client : clients)
                    {
                        if (client->Id() == B(m + 8))
                        {
                            receiver = client;
                            copy = TBeoIpcMessage::Read(P(m));
                            break;
                        }
                    }
                }
            },
            [&] { Unlock(); });
        if (copy)
            receiver->DeliverIfOpen(*copy);
    }
}

void TBeoIpc::AddClientObject(TBeoIpcClient* client)
{
    clients.push_back(client);
}

void TBeoIpc::RemoveClientObject(TBeoIpcClient* client)
{
    // C#: List.Remove (first occurrence).
    const auto it = std::find(clients.begin(), clients.end(), client);
    if (it != clients.end())
        clients.erase(it);
}

std::string TBeoIpc::HeadName()
{
    if (headData == nullptr)
        throw EBeoException("Access violation: Head is not open");
    size_t length = 0;
    while (length < 0x100 && headData[length] != 0)
        length++;
    return DotNet::Latin1ToUtf8(headData, length);
}

TBeoIpcMessage TBeoIpc::ReadMessage(int reference)
{
    return TBeoIpcMessage::Read(P(reference));
}

// ---- Starting programs and waiting for participants ----

bool TBeoIpc::Launch(const std::string& clientName, const std::string& parameters, int timeout)
{
    if (active && WaitClient(NameId(clientName), 0, nullptr))
        return true;
    std::string application;
    std::map<std::string, std::string> ignored;
    if (!RegLookup(clientName, application, ignored))
        return false;
    const auto path = DotNet::Replace(application, '\\', '/');
    TBeoMutex starting;
    starting.Open(std::format("BeoIpc.e.{}", path));
    auto result = !starting.Lock(1000);
    if (!result)
    {
        TBeoMutex running;
        running.Open(std::format("BeoIpc.a.{}", path));
        result = !running.Lock(1000);
        running.Dispose();
    }
    std::unique_ptr<TBeoProcess> process;
    if (!result)
    {
        process = std::make_unique<TBeoProcess>();
        result = process->Execute(application, parameters);
    }
    if (result && active)
        result = WaitClient(NameId(clientName), timeout, process.get());
    if (process)
        process->Dispose();
    starting.Dispose();
    return result;
}

bool TBeoIpc::LaunchAsync(const std::string& clientName, const std::string& parameters)
{
    if (active && WaitClient(NameId(clientName), 0, nullptr))
        return true;
    std::string application;
    std::map<std::string, std::string> ignored;
    if (!RegLookup(clientName, application, ignored))
        return false;
    const auto path = DotNet::Replace(application, '\\', '/');
    TBeoMutex starting;
    starting.Open(std::format("BeoIpc.e.{}", path));
    auto result = !starting.Lock(1000);
    if (!result)
    {
        TBeoMutex running;
        running.Open(std::format("BeoIpc.a.{}", path));
        result = !running.Lock(1000);
        running.Dispose();
    }
    if (!result)
        result = TBeoProcess::ExecuteAsync(application, parameters);
    starting.Dispose();
    return result;
}

bool TBeoIpc::WaitClient(int id, int timeout, TBeoProcess* process)
{
    if (id == 0)
        return false;
    while (true)
    {
        std::unique_ptr<TBeoEvent> signal;
        Lock(Infinite);
        const auto done = TryFinally(
            [&]() -> std::optional<bool> {
                RefreshBody();
                const auto c = FindClient(id);
                const auto result = c != 0 && IsAlive(c);
                if (result || timeout == 0)
                    return result;
                signal = std::make_unique<TBeoEvent>();
                const auto name = std::format("BeoIpc.{}.Client.{}", HeadName(), id);
                Retry([&] {
                    bool existed;
                    signal->Open(name, true, false, existed);
                });
                return std::nullopt;
            },
            [&] { Unlock(); });
        if (done)
            return *done;
        if (process == nullptr)
            signal->Wait(static_cast<uint32_t>(timeout));
        else
            BeoMediaCommunication::BeoWaitForMultipleObjects({signal->Handle(), process->Handle()}, false, static_cast<uint32_t>(timeout));
        timeout = 0;
        signal->Dispose();
    }
}

bool TBeoIpc::RegLookup(const std::string& clientName, std::string& application, std::map<std::string, std::string>& parameters)
{
    application = "";
    parameters.clear();
    if (groupName.empty())
        return false;
    HKEY key;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, DotNet::Wide(std::format("Software\\Bang & Olufsen\\BeoIpc\\{}\\{}", groupName, clientName)).c_str(),
            0, KEY_READ, &key) != ERROR_SUCCESS)
        return false;
    application = RegString(key, "Application").value_or("");
    if (!application.empty())
        application = DotNet::ToUpperInvariant(DotNet::GetFullPath(application));
    for (const auto& part : DotNet::Split(RegString(key, "Parameters").value_or(""), ';'))
    {
        const auto equals = part.find('=');
        parameters[equals == std::string::npos ? "" : part.substr(0, equals)] =
            equals == std::string::npos ? part : part.substr(equals + 1);
    }
    RegCloseKey(key);
    return true;
}

bool TBeoIpc::RegisterApplication(const std::string& clientNames, const std::string& exeNames)
{
    if (groupName.empty())
        return false;
    for (const auto& exe : DotNet::Split(exeNames, ';'))
    {
        const auto path = FindExeFile(exe);
        if (path.empty())
            continue;
        RegCreate("Software\\Bang & Olufsen", {});
        RegCreate("Software\\Bang & Olufsen\\BeoIpc", {});
        RegCreate(std::format("Software\\Bang & Olufsen\\BeoIpc\\{}", groupName), {});
        for (const auto& client : DotNet::Split(clientNames, ';'))
            RegCreate(std::format("Software\\Bang & Olufsen\\BeoIpc\\{}\\{}", groupName, client), {{"Application", path}, {"Parameters", ""}});
        return true;
    }
    return false;
}

/// <summary>
/// 0x41e9b5c: directory of the own EXE + name in upper case, otherwise only the name; '' if not present.
/// Assumption: ExpandUNCFileName = full path (local drives). Name not confirmed in the original.
/// </summary>
std::string TBeoIpc::FindExeFile(const std::string& name)
{
    const auto own = DotNet::Combine(DotNet::GetDirectoryName(DotNet::ProcessPath()), DotNet::ToUpperInvariant(name));
    if (DotNet::FileExists(own))
        return DotNet::GetFullPath(own);
    return DotNet::FileExists(name) ? DotNet::GetFullPath(name) : "";
}

// ---- Unit initialization ----

void TBeoIpc::UnitInitialization()
{
    if (appMutex)
        return;
    appMutex = std::make_unique<TBeoMutex>();
    const auto exe = DotNet::Replace(DotNet::ToUpperInvariant(DotNet::GetFullPath(DotNet::ProcessPath())), '\\', '/');
    appMutex->Open(std::format("Global\\BeoIpc.a.{}", exe));
    if (!appMutex->Lock(500))
    {
        appMutex->Dispose();
        appMutex.reset();
    }
}

void TBeoIpc::UnitFinalization()
{
    if (appMutex)
        appMutex->Dispose();
    appMutex.reset();
}

// ---- Helpers ----

// Repeat until it succeeds (original: try … except Sleep(1000) in a loop).
void TBeoIpc::Retry(const std::function<void()>& action)
{
    while (true)
    {
        try
        {
            action();
            return;
        }
        catch (const std::exception&)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(1000));
        }
    }
}

void TBeoIpc::AssertLocked(int line)
{
    if (!mutex.GetLocked() || HeadInt(0x104) != F(FGeneration))
        throw Assertion(line);
}

EAssertionFailed TBeoIpc::Assertion(int line)
{
    return EAssertionFailed(std::format("Assertion failure ({}, line {})", SourceFile, line));
}

// Accesses to Head and Body. After closing (also in the damage branch of RefreshBody) the pointers are nil; the
// original then runs into an EAccessViolation that the VCL catches. .NET cannot catch access violations beyond the first
// 64 KB and ends the process, hence a catchable exception here.
int32_t& TBeoIpc::HeadInt(int offset)
{
    if (headData == nullptr)
        throw EBeoException("Access violation: Head is not open");
    return *reinterpret_cast<int32_t*>(headData + offset);
}

int32_t& TBeoIpc::B(int reference)
{
    if (body.H() == nullptr)
        throw EBeoException("Access violation: Body is not open");
    return *reinterpret_cast<int32_t*>(body.OffsetToPtr(reference));
}

std::string TBeoIpc::ReadString(int reference)
{
    const auto p = body.OffsetToPtr(reference);
    size_t length = 0;
    while (p[length] != 0)
        length++;
    return DotNet::Latin1ToUtf8(p, length);
}

// ---- TBeoIpcCommandItem ----

std::string TBeoIpcCommandItem::GetNamePath() const
{
    return collection == nullptr || CommandName.empty() ? "TBeoIpcCommandItem" : collection->GetNamePath() + CommandName;
}

// ---- TBeoIpcClient ----

TBeoIpcClient::~TBeoIpcClient()
{
    Dispose();
}

void TBeoIpcClient::SetClientName(const std::string& value)
{
    if (value == clientName)
        return;
    Reopen([&] { clientName = value; });
}

void TBeoIpcClient::SetClientTypes(const std::string& value)
{
    if (value == clientTypes)
        return;
    Reopen([&] { clientTypes = value; });
}

void TBeoIpcClient::SetCommands(const TBeoIpcCommands& value)
{
    auto copy = std::make_unique<TBeoIpcCommands>(*this);
    for (const auto& item : value)
    {
        auto& added = copy->Add();
        added.CommandName = item.CommandName;
        added.OnDispatch = item.OnDispatch;
    }
    commands = std::move(copy);
    if (active)
    {
        for (auto& item : *commands)
            item.id = ipc->NameId(item.CommandName);
    }
}

void TBeoIpcClient::SetIpc(TBeoIpc* value)
{
    if (value == ipc)
        return;
    if (active && OnClose)
        OnClose(*this);
    Close();
    if (ipc != nullptr)
        ipc->RemoveClientObject(this);
    ipc = value;
    if (ipc != nullptr)
        ipc->AddClientObject(this);
    Open();
    if (active && OnOpen)
        OnOpen(*this);
}

bool TBeoIpcClient::Open()
{
    if (active || ipc == nullptr || !ipc->Active())
        return false;
    ipc->Lock();
    return TryFinally(
        [&] {
            ipc->RefreshBody();
            ipc->Cleanup();
            id = ipc->NameId(clientName);
            if (ipc->FindClient(id) != 0)
                return false;
            std::vector<int> types;
            for (const auto& type : DotNet::Split(clientTypes, ';'))
                types.push_back(ipc->NameId(type));
            if (clientTypes.empty())
                types.clear();
            const auto c = ipc->AddClient(types, true);
            ipc->Record(c + 4) = id;
            record = c;
            if (id == ipc->DebugClientId())
                ipc->DebugRecord() = record;
            active = true;
            for (auto& item : *commands)
                item.id = ipc->NameId(item.CommandName);
            ipc->Notify(id, 0, ipc->ClientAttachId(), {});
            TBeoEvent signal;
            const auto name = std::format("BeoIpc.{}.Client.{}", ipc->HeadName(), id);
            while (true)
            {
                try
                {
                    bool existed;
                    signal.Open(name, true, false, existed);
                    break;
                }
                catch (const std::exception&)
                {
                    std::this_thread::sleep_for(std::chrono::milliseconds(1000));
                }
            }
            signal.Signal();
            signal.Dispose();
            return true;
        },
        [&] { ipc->Unlock(); });
}

void TBeoIpcClient::Close()
{
    if (!active)
        return;
    ipc->Lock();
    TryFinally(
        [&] {
            ipc->RefreshBody();
            active = false;
            if (id == ipc->DebugClientId())
                ipc->DebugRecord() = 0;
            for (auto m = ipc->Record(record + 0x14); m != 0; m = ipc->Record(record + 0x14))
                ipc->RemoveMessage(record, m, true);
            for (auto e = ipc->Record(record + 0x18); e != 0; e = ipc->Record(record + 0x18))
                ipc->RemoveProperty(record, e, true);
            ipc->RemoveClient(record, true);
            ipc->Notify(id, 0, ipc->ClientDetachId(), {});
        },
        [&] { ipc->Unlock(); });
}

void TBeoIpcClient::Drain()
{
    auto i = 0;
    while (active)
    {
        std::optional<TBeoIpcMessage> message;
        ipc->Lock();
        TryFinally(
            [&] {
                ipc->RefreshBody();
                if (i == 0)
                {
                    if (ipc->ProcessWakeCount() > 0)
                        ipc->ProcessWakeCount()--;
                    if (ipc->Record(record + 0xC) > 0)
                        ipc->Record(record + 0xC)--;
                }
                const auto m = ipc->Record(record + 0x14);
                if (m != 0)
                {
                    message = ipc->ReadMessage(m);
                    ipc->RemoveMessage(record, m, true);
                }
            },
            [&] { ipc->Unlock(); });
        if (!message)
            break;
        Deliver(*message);
        i++;
    }
}

void TBeoIpcClient::DeliverIfOpen(TBeoIpcMessage& message)
{
    if (active)
        Deliver(message);
}

void TBeoIpcClient::Deliver(TBeoIpcMessage& message)
{
    const auto item = std::find_if(commands->begin(), commands->end(), [&](const TBeoIpcCommandItem& c) { return c.id == message.Name(); });
    if (item == commands->end())
    {
        if (OnDispatch)
            OnDispatch(*this, message);
    }
    else if (item->OnDispatch)
    {
        item->OnDispatch(*this, message);
    }
}

void TBeoIpcClient::AddCommand(const std::string& commandName, std::function<void(TBeoIpcClient&, TBeoIpcMessage&)> handler)
{
    auto& item = commands->Add();
    item.CommandName = commandName;
    item.OnDispatch = std::move(handler);
    if (active)
        item.id = ipc->NameId(commandName);
}

bool TBeoIpcClient::Call(int target, int name, bool block, int timeout, const Bytes& data, std::optional<Bytes>& result)
{
    if (ipc == nullptr)
    {
        result.reset();
        return false;
    }
    return ipc->Call(id, target, name, block, timeout, data, result);
}

void TBeoIpcClient::Reopen(const std::function<void()>& set)
{
    if (!active)
    {
        set();
        return;
    }
    ipc->Lock();
    TryFinally(
        [&] {
            if (OnClose)
                OnClose(*this);
            Close();
            set();
            Open();
            if (active && OnOpen)
                OnOpen(*this);
        },
        [&] { ipc->Unlock(); });
}

} // namespace BeoIpcML
