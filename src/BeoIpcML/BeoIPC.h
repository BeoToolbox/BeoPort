// C++ port of BeoIPC.cs.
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
#pragma once

#include "BeoMediaCommunication.h"
#include "BeoMemory.h"
#include "BeoMessageWindow.h"
#include "DotNet.h"

#include <windows.h>

#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace BeoIpcML {

class TBeoIpcClient;

/// <summary>
/// Copy of a message block (original: PBeoIpcMessage, local buffer from GetMemRetry). Target, Name and Sender
/// are name numbers.
/// </summary>
class TBeoIpcMessage final
{
public:
    TBeoIpcMessage(int next, int flag, int target, int name, int sender, int serial, int tick, Bytes data)
        : next(next), flag(flag), target(target), name(name), sender(sender), serial(serial), tick(tick), data(std::move(data))
    {
    }

    /// <summary>+0x00: for synchronous calls reference to the call block.</summary>
    int Next() const { return next; }

    /// <summary>+0x04 reply flag: ≠ 0 = synchronous call that still expects a result (local copy only).</summary>
    int Flag() const { return flag; }

    int Target() const { return target; }

    int Name() const { return name; }

    int Sender() const { return sender; }

    int Serial() const { return serial; }

    int Tick() const { return tick; }

    const Bytes& Data() const { return data; }

private:
    friend class TBeoIpc;

    // Read header + data of a block in the database (original: Move(M^, Buf, M.Len+$24)).
    static TBeoIpcMessage Read(const uint8_t* block);

    int next;
    int flag;
    int target;
    int name;
    int sender;
    int serial;
    int tick;
    Bytes data;
};

/// <summary>Entry of the name cache (original: TBeoIpcNameItem, VMT 0x41e9454).</summary>
class TBeoIpcNameItem final
{
public:
    TBeoIpcNameItem(std::string name, int id) : id(id), name(std::move(name)) {}

    int Id() const { return id; }                     // +0x04

    const std::string& Name() const { return name; }  // +0x08

private:
    int id;
    std::string name;
};

/// <summary>
/// Shared database of the B&amp;O programs (original: TBeoIpc, VMT 0x41e94c4, parent TComponent).
/// </summary>
class TBeoIpc final
{
public:
    /// <summary>Constructor 0x41ea2e8.</summary>
    TBeoIpc();

    /// <summary>Destroy 0x41ea4fc (Dispose).</summary>
    ~TBeoIpc();

    TBeoIpc(const TBeoIpc&) = delete;
    TBeoIpc& operator=(const TBeoIpc&) = delete;

    /// <summary>Invisible message window (field +0x5C).</summary>
    TBeoMessageWindow& MessageWindow() { return messageWindow; }

    /// <summary>Own process number (field +0x38).</summary>
    int ProcessNumber() const { return processNumber; }

    /// <summary>Database open (field +0xA4).</summary>
    bool Active() const { return active; }

    /// <summary>GroupName (+0x60, setter 0x41ea5a8): on change close first.</summary>
    const std::string& GroupName() const { return groupName; }
    void SetGroupName(const std::string& value);

    /// <summary>ClientDiedName (+0x68, setter 0x41ea5d0).</summary>
    const std::string& ClientDiedName() const { return clientDiedName; }
    void SetClientDiedName(const std::string& value);

    /// <summary>ClientAttachName (+0x70, setter 0x41ea608).</summary>
    const std::string& ClientAttachName() const { return clientAttachName; }
    void SetClientAttachName(const std::string& value);

    /// <summary>ClientDetachName (+0x78, setter 0x41ea640).</summary>
    const std::string& ClientDetachName() const { return clientDetachName; }
    void SetClientDetachName(const std::string& value);

    /// <summary>DebugClientName (+0x80), number at open.</summary>
    std::string DebugClientName = "Debug";

    /// <summary>DebugNotifyName (+0x88).</summary>
    std::string DebugNotifyName = "OnNotify";

    /// <summary>DebugCallName (+0x90).</summary>
    std::string DebugCallName = "OnCall";

    /// <summary>DebugResultName (+0x98).</summary>
    std::string DebugResultName = "OnResult";

    /// <summary>DebugPropertyName (+0xA0).</summary>
    std::string DebugPropertyName = "OnProperty";

    /// <summary>OnOpen (+0xA8).</summary>
    std::function<void(TBeoIpc&)> OnOpen;

    /// <summary>OnClose (+0xB0).</summary>
    std::function<void(TBeoIpc&)> OnClose;

    /// <summary>OnDamaged (+0xB8): database unusable at open or refresh and closed.</summary>
    std::function<void(TBeoIpc&)> OnDamaged;

    UINT NotifyMessage() const { return wmNotify; }

    // ---- Opening and closing ----

    /// <summary>
    /// 0x41ea678: open or create the database, enter the process, open own participants. With
    /// <paramref name="keepLocked"/> the main mutex stays locked afterwards. Name not confirmed in the original.
    /// </summary>
    bool Open(bool keepLocked);

    /// <summary>
    /// 0x41eada4: detach. Own participants get OnClose and are closed (OnDetach to all), the
    /// process record is removed. As long as no other program has mapped the current Body Generation,
    /// the other programs are woken one after another (otherwise the Body would vanish with the last handle).
    /// Result True only if the database was already closed. Name not confirmed in the original.
    /// </summary>
    bool Close();

    /// <summary>Destroy 0x41ea4fc: Close; detach all participants from the database; free objects.</summary>
    void Dispose();

    /// <summary>0x41eb2f0: not open → False, otherwise lock the main mutex. Name not confirmed in the original.</summary>
    bool Lock(uint32_t timeout = TBeoMutex::Infinite);

    /// <summary>0x41eb308. Name not confirmed in the original.</summary>
    void Unlock();

    // ---- Body: refresh and grow ----

    /// <summary>
    /// 0x41e9d30 (Assert 0x254): if another program has grown the Body (Head Generation ≠ Body Generation),
    /// map the new Body. If it then does not fit, close the database and report OnDamaged. Name not confirmed in the original.
    /// </summary>
    void RefreshBody();

    // ---- Names ----

    /// <summary>
    /// 0x41eb100: get or assign the number for a name. Empty, "*" or closed → 0. Only self-created
    /// names go into the cache. Name not confirmed in the original.
    /// </summary>
    int NameId(const std::string& value);

    /// <summary>0x41eb044: name for a number; '' at 0, closed or unknown. Name not confirmed in the original.</summary>
    std::string IdToName(int id);

    // ---- Records ----

    /// <summary>
    /// 0x41ecd7c (Assert 0x82D): create a participant record; type list (count, numbers, 4 bytes behind) as a separate
    /// block. Name not confirmed in the original.
    /// </summary>
    int AddClient(const std::vector<int>& types, bool link);

    /// <summary>0x41ece7c (Assert 0x84A): free participant record and type list. Body+0xC (Debug) stays. Name not confirmed in the original.</summary>
    void RemoveClient(int c, bool unlink);

    /// <summary>0x41eb934 (Assert 0x57F): participant record for a name number, otherwise 0. Lock required. Name not confirmed in the original.</summary>
    int FindClient(int id);

    /// <summary>0x41ed044 (Assert 0x87B). Name not confirmed in the original.</summary>
    void RemoveProperty(int c, int e, bool unlink);

    /// <summary>0x41ed264 (Assert 0x8B7). Name not confirmed in the original.</summary>
    void RemoveMessage(int c, int m, bool unlink);

    /// <summary>0x41eb888 (Assert 0x56E): check all process records. Name not confirmed in the original.</summary>
    void Cleanup();

    // ---- Properties ----

    /// <summary>
    /// 0x41ebabc: read a participant's property (without liveness check); null if the participant or
    /// property does not exist. Name not confirmed in the original.
    /// </summary>
    std::optional<Bytes> GetProperty(int clientId, int nameId);

    /// <summary>
    /// 0x41ebb7c: create or replace a property (only for a living participant). Others learn nothing of it;
    /// only "Debug" gets OnProperty (sender = name number of the property, sequence no 0, value + 0x24 zero bytes).
    /// Name not confirmed in the original.
    /// </summary>
    bool SetProperty(int clientId, int nameId, const Bytes& data);

    // ---- Messages ----

    /// <summary>
    /// 0x41ed550 "Notify": to one participant (alive) or with target 0 to all. The sequence number only increases if there
    /// is at least one recipient; without recipient False.
    /// </summary>
    bool Notify(int sender, int target, int name, const Bytes& data);

    /// <summary>
    /// 0x41ed878 "NotifyAll": to all participants that have one of the types (a type 0 matches all).
    /// </summary>
    bool NotifyAll(int sender, const std::vector<int>& types, int name, const Bytes& data);

    /// <summary>
    /// 0x41ed964 "Call": synchronous call. The call block does not go into the queue but, as lParam of
    /// WM_BEOIPC_CALL, directly to the recipient's window (BeoSendMessage). Result True if it was accepted,
    /// even without result data.
    /// </summary>
    bool Call(int sender, int target, int name, bool block, int timeout, const Bytes& data, std::optional<Bytes>& result);

    /// <summary>
    /// 0x41eddb4: result of a synchronous call. Only if the (local) message still has a reply flag:
    /// clear the flag, create the result block, the call block then points to it, ReplyMessage(reference to call) releases
    /// the caller. Always returns False. Name not confirmed in the original.
    /// </summary>
    bool IpcResult(int clientId, TBeoIpcMessage& message, const Bytes& data);

    /// <summary>0x41eb2d8: participant into the own list. Name not confirmed in the original.</summary>
    void AddClientObject(TBeoIpcClient* client);

    /// <summary>0x41eb2e4. Name not confirmed in the original.</summary>
    void RemoveClientObject(TBeoIpcClient* client);

    /// <summary>For TBeoIpcClient: wake counter of the own process record (reference +0x10). Name not confirmed in the original.</summary>
    int32_t& ProcessWakeCount() { return B(processRecord + 0x10); }

    int DebugClientId() const { return debugClientId; }

    int ClientAttachId() const { return clientAttachId; }

    int ClientDetachId() const { return clientDetachId; }

    int32_t& DebugRecord() { return F(FDebug); }

    std::string HeadName();

    int32_t& Record(int reference) { return B(reference); }

    TBeoIpcMessage ReadMessage(int reference);

    // ---- Starting programs and waiting for participants ----

    /// <summary>
    /// VMT +0x30, 0x41ec4e8: provide a participant; if it is not running and nobody is currently starting it
    /// (mutex BeoIpc.e.&lt;path&gt;) and the program is not running (BeoIpc.a.&lt;path&gt;), start it from the registry
    /// and wait up to <paramref name="timeout"/> for the participant.
    /// Assumption/original: the run mutex of every program is named Global\BeoIpc.a.&lt;path&gt;, here it is checked
    /// without Global\ (different namespaces since Vista) – so in the original.
    /// </summary>
    bool Launch(const std::string& clientName, const std::string& parameters, int timeout);

    /// <summary>VMT +0x34, 0x41ec774: like <see cref="Launch"/>, without waiting.</summary>
    bool LaunchAsync(const std::string& clientName, const std::string& parameters);

    /// <summary>
    /// 0x41ec9c4: does the participant exist (alive)? Otherwise wait up to <paramref name="timeout"/> for its event
    /// BeoIpc.&lt;group&gt;.Client.&lt;no&gt; (or the end of the started process) and check once again.
    /// Name not confirmed in the original.
    /// </summary>
    bool WaitClient(int id, int timeout, TBeoProcess* process);

    /// <summary>0x41ecbcc. Name not confirmed in the original.</summary>
    bool WaitClient(int id, int timeout) { return WaitClient(id, timeout, nullptr); }

    /// <summary>0x41ecbd4 = WaitClient(Id, 0, nil). Name not confirmed in the original.</summary>
    bool ClientExists(int id) { return WaitClient(id, 0, nullptr); }

    /// <summary>
    /// 0x41ebe94: read HKCU\Software\Bang &amp; Olufsen\BeoIpc\&lt;group&gt;\&lt;participant&gt;: Application
    /// (upper case, full path) and Parameters ("k=v;k=v"). Exceptions are swallowed. Name not confirmed in the original.
    /// </summary>
    bool RegLookup(const std::string& clientName, std::string& application, std::map<std::string, std::string>& parameters);

    /// <summary>
    /// 0x41ec0f8/0x41ec160: for each participant from <paramref name="clientNames"/> (';') enter the first existing
    /// program path from <paramref name="exeNames"/> (';', next to the own EXE) as Application.
    /// Name not confirmed in the original.
    /// </summary>
    bool RegisterApplication(const std::string& clientNames, const std::string& exeNames);

    // ---- Unit initialization ----

    /// <summary>
    /// Unit init 0x41ee9e4 → 0x41ebcd8: lock the run mutex Global\BeoIpc.a.&lt;EXE path upper case, '\'→'/'&gt; for 500 ms;
    /// if that fails, it is released again. Name not confirmed in the original.
    /// </summary>
    static void UnitInitialization();

    /// <summary>Unit final 0x41ee9a8 → 0x41ebe84: FreeAndNil. Name not confirmed in the original.</summary>
    static void UnitFinalization();

private:
    static constexpr const char* SourceFile = "D:\\Source\\Trunk\\SharedIpc\\BeoIpc\\BeoIPC.pas";
    static constexpr int HeadFixed = 0x10C, BodyFixed = 0x1C;
    static constexpr uint32_t Infinite = TBeoMutex::Infinite;

    // Fields of the fixed Body area (offset to the start of the fixed area).
    static constexpr int FGeneration = 0, FCounter = 4, FSerial = 8, FDebug = 0xC, FProcesses = 0x10, FClients = 0x14, FNames = 0x18;

    void UpdatePointers();
    int AllocBody(int length);
    void NotifyProcesses();
    void FreeBody(int reference);
    int AddProcess();
    void RemoveProcess(int p);
    int FindProperty(int c, int id);
    int AddProperty(int c, int length, bool link);
    int NewMsg(int c, int length, bool link);
    void Unlink(int listHead, int entry);
    void Wake(int c);
    bool CheckProcess(int p);
    bool IsAlive(int c) { return CheckProcess(B(c + 8)); }
    void Deliver(int c, int serial, int sender, int name, const Bytes& data);
    void DebugCopy(int m, int length, int sender, int name);
    void MessageHandler(TMessage& message, bool& handled);

    static std::string FindExeFile(const std::string& name);
    static void Retry(const std::function<void()>& action);
    void AssertLocked(int line);
    static EAssertionFailed Assertion(int line);

    int32_t& HeadInt(int offset);
    int32_t& F(int field) { return B(bodyData + field); }
    int32_t& B(int reference);
    std::string ReadString(int reference);
    uint8_t* P(int reference) { return body.OffsetToPtr(reference); }

    static std::unique_ptr<TBeoMutex> appMutex; // [0x421c80c]

    UINT wmNotify;                                                        // +0x24
    UINT wmCall;                                                          // +0x28
    bool damaged = false;                                                 // +0x2C
    TBeoMutex mutex;                                                      // +0x30
    TBeoMutex processMutex;                                               // +0x34
    int processNumber = 0;                                                // +0x38
    int processRecord = 0;                                                // +0x3C (reference to own process record)
    TBeoProcessMemory head;                                               // +0x44
    uint8_t* headData = nullptr;                                          // +0x48
    TBeoProcessMemory body;                                               // +0x4C
    int bodyData = 0;                                                     // +0x50 (as reference)
    std::vector<TBeoIpcClient*> clients;                                  // +0x54
    std::unordered_map<std::string, TBeoIpcNameItem> cache;               // +0x58
    TBeoMessageWindow messageWindow;                                      // +0x5C
    std::string groupName;                                                // +0x60
    std::string clientDiedName = "OnDied", clientAttachName = "OnAttach", clientDetachName = "OnDetach"; // +0x68/+0x70/+0x78
    int clientDiedId = 0, clientAttachId = 0, clientDetachId = 0;        // +0x64/+0x6C/+0x74
    int debugClientId = 0, debugNotifyId = 0, debugCallId = 0, debugResultId = 0, debugPropertyId = 0; // +0x7C/+0x84/+0x8C/+0x94/+0x9C
    bool active = false;                                                  // +0xA4
};

class TBeoIpcCommands;

/// <summary>One command (original: TBeoIpcCommandItem, VMT 0x41e9884, parent TCollectionItem).</summary>
class TBeoIpcCommandItem final
{
public:
    explicit TBeoIpcCommandItem(TBeoIpcCommands* collection) : collection(collection) {}

    /// <summary>Name number (+0x0C), assigned when the participant opens.</summary>
    int Id() const { return id; }

    /// <summary>CommandName (+0x10); setter = VMT +0x14 SetDisplayName 0x41ee910.</summary>
    std::string CommandName;

    /// <summary>OnDispatch (+0x18/+0x1C, TBeoIpcDispatchEvent).</summary>
    std::function<void(TBeoIpcClient&, TBeoIpcMessage&)> OnDispatch;

    /// <summary>VMT +0x0C, 0x41ee8e8: CommandName, empty → inherited.</summary>
    std::string GetDisplayName() const { return !CommandName.empty() ? CommandName : "TBeoIpcCommandItem"; }

    /// <summary>Dynamic 0xFFFE, 0x41ee938.</summary>
    std::string GetNamePath() const;

private:
    friend class TBeoIpcClient;

    TBeoIpcCommands* collection;
    int id = 0;
};

/// <summary>
/// Commands of a participant (original: TBeoIpcCommands, VMT 0x41e97e4, parent TOwnedCollection).
/// C++ port: a deque, so that references to items stay valid when items are added.
/// </summary>
class TBeoIpcCommands final : public std::deque<TBeoIpcCommandItem>
{
public:
    explicit TBeoIpcCommands(TBeoIpcClient& owner) : owner(owner) {}

    TBeoIpcClient& Owner() const { return owner; }

    /// <summary>TCollection.Add.</summary>
    TBeoIpcCommandItem& Add();

    /// <summary>TCollection.GetNamePath (for GetNamePath of the items).</summary>
    std::string GetNamePath() const { return "Commands"; }

private:
    TBeoIpcClient& owner;
};

/// <summary>
/// A participant of the BeoIpc communication (original: TBeoIpcClient, VMT 0x41e9994, parent TComponent). As in the
/// original, commands are not in the database: a command is a message whose name is the command name.
/// </summary>
class TBeoIpcClient final
{
public:
    /// <summary>Constructor 0x41edeac.</summary>
    TBeoIpcClient() : commands(std::make_unique<TBeoIpcCommands>(*this)) {}

    /// <summary>Destroy 0x41edf00: SetIpc(nil).</summary>
    ~TBeoIpcClient();

    TBeoIpcClient(const TBeoIpcClient&) = delete;
    TBeoIpcClient& operator=(const TBeoIpcClient&) = delete;

    /// <summary>Name number (field +0x28).</summary>
    int Id() const { return id; }

    /// <summary>Opened (field +0x34).</summary>
    bool Active() const { return active; }
    void SetActive(bool value) { active = value; }

    /// <summary>Commands (field +0x40).</summary>
    TBeoIpcCommands& Commands() { return *commands; }

    /// <summary>OnOpen (+0x48).</summary>
    std::function<void(TBeoIpcClient&)> OnOpen;

    /// <summary>OnClose (+0x50).</summary>
    std::function<void(TBeoIpcClient&)> OnClose;

    /// <summary>OnDispatch (+0x58): messages without a registered command.</summary>
    std::function<void(TBeoIpcClient&, TBeoIpcMessage&)> OnDispatch;

    TBeoIpc* Ipc() const { return ipc; }

    /// <summary>ClientName (setter 0x41edf44): open → OnClose, Close, set, Open, OnOpen (under the lock).</summary>
    const std::string& ClientName() const { return clientName; }
    void SetClientName(const std::string& value);

    /// <summary>ClientTypes (setter 0x41ee01c), ';'-separated.</summary>
    const std::string& ClientTypes() const { return clientTypes; }
    void SetClientTypes(const std::string& value);

    /// <summary>0x41ee780 SetCommands: adopt; open → all numbers anew.</summary>
    void SetCommands(const TBeoIpcCommands& value);

    /// <summary>0x41ee688 SetIpc: leave the old database (OnClose, Close), set the new one and open it (OnOpen).</summary>
    void SetIpc(TBeoIpc* value);

    /// <summary>
    /// 0x41ee0f4: create the participant record (types as numbers), fetch command numbers, OnAttach to all, set event
    /// BeoIpc.&lt;group&gt;.Client.&lt;no&gt;. If the name already exists: False. Name not confirmed in the original.
    /// </summary>
    bool Open();

    /// <summary>
    /// 0x41ee40c: remove the participant (messages, properties, record), clear the Debug reference if it is "Debug",
    /// OnDetach to all. Name not confirmed in the original.
    /// </summary>
    void Close();

    /// <summary>
    /// 0x41ee514: empty the queue, deliver each message as a copy. On the first pass decrement the process's wake counter
    /// and the participant's wake flag. Name not confirmed in the original.
    /// </summary>
    void Drain();

    /// <summary>0x41ee63c. Name not confirmed in the original.</summary>
    void DeliverIfOpen(TBeoIpcMessage& message);

    /// <summary>
    /// 0x41ee648: search the first command with this name number (0x41ee708); found → its OnDispatch (if
    /// set), otherwise OnDispatch of the participant. Name not confirmed in the original.
    /// </summary>
    void Deliver(TBeoIpcMessage& message);

    /// <summary>0x41ee6ec: no effect in the rebuild (references instead of pointers, see header of the file).</summary>
    void UpdateRecord() {}

    /// <summary>0x41ee73c: register a command; open → fetch the number right away. Name not confirmed in the original.</summary>
    void AddCommand(const std::string& commandName, std::function<void(TBeoIpcClient&, TBeoIpcMessage&)> handler);

    /// <summary>0x41ee840: Ipc.Notify(own number, …); without database False. Name not confirmed in the original.</summary>
    bool Send(int target, int name, const Bytes& data) { return ipc != nullptr && ipc->Notify(id, target, name, data); }

    /// <summary>0x41ee86c: Ipc.NotifyAll(own number, …). Name not confirmed in the original.</summary>
    bool SendAll(const std::vector<int>& types, int name, const Bytes& data)
    {
        return ipc != nullptr && ipc->NotifyAll(id, types, name, data);
    }

    /// <summary>0x41ee7d0: Ipc.Call(own number, …); without database False. Name not confirmed in the original.</summary>
    bool Call(int target, int name, bool block, int timeout, const Bytes& data, std::optional<Bytes>& result);

    /// <summary>0x41ee81c: Call with Block = False, Timeout = −1 (SendMessage). Name not confirmed in the original.</summary>
    bool Call(int target, int name, const Bytes& data, std::optional<Bytes>& result) { return Call(target, name, false, -1, data, result); }

    /// <summary>0x41ee8b4: Ipc.IpcResult(own number, …). Name not confirmed in the original.</summary>
    bool Result(TBeoIpcMessage& message, const Bytes& data) { return ipc != nullptr && ipc->IpcResult(id, message, data); }

    /// <summary>0x41ee8dc: no synchronous call (reply flag 0). Name not confirmed in the original.</summary>
    static bool IsNotCall(const TBeoIpcMessage& message) { return message.Flag() == 0; }

    /// <summary>Destroy 0x41edf00: SetIpc(nil).</summary>
    void Dispose() { SetIpc(nullptr); }

private:
    // Common sequence of SetClientName/SetClientTypes.
    void Reopen(const std::function<void()>& set);

    TBeoIpc* ipc = nullptr;            // +0x24
    int id = 0;                        // +0x28
    int record = 0;                    // +0x2C (reference to participant record)
    bool active = false;               // +0x34
    std::string clientName;            // +0x38
    std::string clientTypes;           // +0x3C
    std::unique_ptr<TBeoIpcCommands> commands; // +0x40
};

inline TBeoIpcCommandItem& TBeoIpcCommands::Add()
{
    return emplace_back(this);
}

} // namespace BeoIpcML
