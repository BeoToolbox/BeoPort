// C++ port of CustomNode.cs.
#pragma once

#include "BeoIPC.h"
#include "DotNet.h"

#include <array>
#include <format>
#include <functional>
#include <initializer_list>
#include <memory>
#include <optional>
#include <span>
#include <string>

namespace BeoIpcML {

class TCustomNode;

/// <summary>Event OnKeyDown/OnKeyUp/OnKeyPress/OnKeyDeadPress (Sender, Data, var Handled).</summary>
using TCustomNodeKeyEvent = std::function<void(TCustomNode& sender, const Bytes& data, bool& handled)>;

/// <summary>
/// Original: unit CustomNode, class TCustomNode (VMT 0x41eea4c, parent TComponent) – common base of the
/// participants of BeoIpcML.exe. Unit, class and parent name come from the type information; the method names
/// of this class are not in the original (names chosen sensibly here, address per method).
/// Rebuild-specific: every command handler writes the incoming message with <see cref="Log(TBeoIpcMessage)"/> to the
/// console; messages without a command likewise (OnDispatch of the participant, not set in the original).
/// </summary>
class TCustomNode
{
public:
    /// <summary>C++ port: clears the callbacks of the participant before it is released (see CustomNode.cpp).</summary>
    virtual ~TCustomNode();

    TCustomNode(const TCustomNode&) = delete;
    TCustomNode& operator=(const TCustomNode&) = delete;

    /// <summary>Name of the participant.</summary>
    const std::string& ClientName() const { return client->ClientName(); }

    /// <summary>The participant in the shared database (field +0x24).</summary>
    TBeoIpcClient& Client() const { return *client; }

    /// <summary>Events OnCreate (+0x48), OnDestroy (+0x50), OnOpen (+0x58), OnClose (+0x60).</summary>
    std::function<void(TCustomNode&)> OnCreate;

    std::function<void(TCustomNode&)> OnDestroy;

    std::function<void(TCustomNode&)> OnOpen;

    std::function<void(TCustomNode&)> OnClose;

    /// <summary>OnLog (+0x68).</summary>
    std::function<void(TCustomNode&, const std::string&)> OnLog;

    /// <summary>OnKeyDown (+0x70), OnKeyUp (+0x78), OnKeyPress (+0x80), OnKeyDeadPress (+0x88).</summary>
    TCustomNodeKeyEvent OnKeyDown;

    TCustomNodeKeyEvent OnKeyUp;

    TCustomNodeKeyEvent OnKeyPress;

    TCustomNodeKeyEvent OnKeyDeadPress;

    /// <summary>
    /// Seam of the rebuild: SetIpc (0x41eef18) with the database from the constructor. The participant opens,
    /// followed by <see cref="ClientOpened"/>.
    /// </summary>
    void Attach() { client->SetIpc(&ipc); }

    /// <summary>VMT +0x30, 0x41eef08: participant opened.</summary>
    virtual bool IsAttached() { return client->Active(); }

    /// <summary>VMT +0x34 (abstract): node opened.</summary>
    virtual bool IsOpen() = 0;

    /// <summary>VMT +0x80, 0x41ef8dc: KeyDeadPress synchronously to <paramref name="target"/>.</summary>
    virtual bool SendKeyDeadPress(int target, int a, int b, int c, int d, int e) { return SendKey(target, "KeyDeadPress", a, b, c, d, e); }

    /// <summary>VMT +0x84, 0x41ef6e0.</summary>
    virtual bool SendKeyDown(int target, int a, int b, int c, int d, int e) { return SendKey(target, "KeyDown", a, b, c, d, e); }

    /// <summary>VMT +0x88, 0x41ef830.</summary>
    virtual bool SendKeyPress(int target, int a, int b, int c, int d, int e) { return SendKey(target, "KeyPress", a, b, c, d, e); }

    /// <summary>VMT +0x8C, 0x41ef788.</summary>
    virtual bool SendKeyUp(int target, int a, int b, int c, int d, int e) { return SendKey(target, "KeyUp", a, b, c, d, e); }

protected:
    /// <summary>
    /// Constructor 0x41eeb10: participant with unique name '%.8x%.8x%.8x%.8x' (process, thread, object address,
    /// GetTickCount; C# takes the hash of the object instead of the object address, the C++ port the address).
    /// <paramref name="ipc"/> is the database to which <see cref="Attach"/> attaches the participant (seam of the
    /// rebuild; in the original the main form sets Ipc).
    /// </summary>
    explicit TCustomNode(TBeoIpc& ipc);

    TBeoIpc& Ipc() const { return ipc; }

    /// <summary>Message Create/Destroy/Open/Close currently being processed (fields +0x34/+0x38/+0x3C/+0x40).</summary>
    TBeoIpcMessage* CreateMessage() const { return createMessage; }

    TBeoIpcMessage* DestroyMessage() const { return destroyMessage; }

    TBeoIpcMessage* OpenMessage() const { return openMessage; }

    TBeoIpcMessage* CloseMessage() const { return closeMessage; }

    /// <summary>0x41eef24: set version; attached → property "Version" silently (12 bytes). Name not confirmed in the original.</summary>
    bool SetVersion(int a, int b, int c);

    /// <summary>VMT +0x3C, 0x41ef12c (OnOpen of the participant): version silently, OnCreate to all, event OnCreate.</summary>
    virtual void ClientOpened();

    /// <summary>VMT +0x40, 0x41ef1b8 (OnClose of the participant): close node, OnDestroy to all, event OnDestroy.</summary>
    virtual void ClientClosed();

    /// <summary>VMT +0x44, 0x41ef214: open → "Active" = 1 silently, OnOpen without data to all, event OnOpen.</summary>
    virtual void DoOpen();

    /// <summary>VMT +0x48, 0x41ef2a0: closed and attached → "Active" = 0 silently, OnClose without data to all, event OnClose.</summary>
    virtual void DoClose();

    /// <summary>0x41ef0f0: attached and not open → DoOpen.</summary>
    void OpenNode();

    /// <summary>0x41ef114: open → DoClose.</summary>
    void CloseNode();

    /// <summary>VMT +0x4C, 0x41ef338 "Create": call → empty result, otherwise OnCreate to the sender.</summary>
    virtual void IpcCreate(TBeoIpcMessage& message);

    /// <summary>VMT +0x50, 0x41ef3d8 "Destroy": like closing the participant (node closed, OnDestroy to all).</summary>
    virtual void IpcDestroy(TBeoIpcMessage& message);

    /// <summary>VMT +0x54, 0x41ef41c "Open": open → call: empty result, otherwise OnOpen to the sender; otherwise DoOpen.</summary>
    virtual void IpcOpen(TBeoIpcMessage& message);

    /// <summary>VMT +0x58, 0x41ef4cc "Close": open → DoClose.</summary>
    virtual void IpcClose(TBeoIpcMessage& message);

    /// <summary>VMT +0x5C, 0x41ef51c "KeyDown".</summary>
    virtual void IpcKeyDown(TBeoIpcMessage& message) { IpcKey(message, OnKeyDown); }

    /// <summary>VMT +0x60, 0x41ef584 "KeyUp".</summary>
    virtual void IpcKeyUp(TBeoIpcMessage& message) { IpcKey(message, OnKeyUp); }

    /// <summary>VMT +0x64, 0x41ef5ec "KeyPress".</summary>
    virtual void IpcKeyPress(TBeoIpcMessage& message) { IpcKey(message, OnKeyPress); }

    /// <summary>VMT +0x68, 0x41ef65c "KeyDeadPress".</summary>
    virtual void IpcKeyDeadPress(TBeoIpcMessage& message) { IpcKey(message, OnKeyDeadPress); }

    /// <summary>VMT +0x6C, 0x41ef6cc "OnCreate" (empty).</summary>
    virtual void IpcOnCreate(TBeoIpcMessage& message) { Log(message); }

    /// <summary>VMT +0x70 "OnDestroy" (empty).</summary>
    virtual void IpcOnDestroy(TBeoIpcMessage& message) { Log(message); }

    /// <summary>VMT +0x74 "OnDied" (empty).</summary>
    virtual void IpcOnDied(TBeoIpcMessage& message) { Log(message); }

    /// <summary>VMT +0x78 "OnOpen" (empty).</summary>
    virtual void IpcOnOpen(TBeoIpcMessage& message) { Log(message); }

    /// <summary>VMT +0x7C, 0x41ef6dc "OnClose" (empty).</summary>
    virtual void IpcOnClose(TBeoIpcMessage& message) { Log(message); }

    /// <summary>
    /// 0x41eef84: read a participant's property into <paramref name="buffer"/> (missing rest = 0). Not attached
    /// or not present → False, buffer unchanged.
    /// </summary>
    bool GetProp(int clientId, int nameId, Bytes& buffer);

    /// <summary>0x41ef004: copy of the property (FreeProp 0x41ef03c is dropped in .NET).</summary>
    std::optional<Bytes> GetPropRaw(int clientId, int nameId)
    {
        return IsAttached() ? ipc.GetProperty(clientId, nameId) : std::nullopt;
    }

    /// <summary>0x41ef054: set property silently (only when attached).</summary>
    bool SetPropQuiet(int clientId, int nameId, const Bytes& data) { return IsAttached() && ipc.SetProperty(clientId, nameId, data); }

    /// <summary>0x41ef08c: set property silently and report the value as <paramref name="onNameId"/> to all.</summary>
    bool SetPropNotify(int clientId, int nameId, int onNameId, const Bytes& data);

    /// <summary>Short form of 0x41ef08c for the own participant with name (rebuild).</summary>
    bool SetPropNotify(const std::string& name, const Bytes& data, const std::string& onName)
    {
        return SetPropNotify(client->Id(), ipc.NameId(name), ipc.NameId(onName), data);
    }

    /// <summary>Short form of 0x41ef054 for the own participant with name (rebuild).</summary>
    void SetQuietly(const std::string& name, const Bytes& value) { SetPropQuiet(client->Id(), ipc.NameId(name), value); }

    /// <summary>
    /// Short form of 0x41eef84 with name (rebuild): always <paramref name="size"/> bytes, missing parts or a missing
    /// participant yield zeros.
    /// </summary>
    Bytes GetProperty(const std::string& clientName, const std::string& propertyName, int size);

    /// <summary>0x41eedf0: text to OnLog.</summary>
    void Log(const std::string& text)
    {
        if (OnLog)
            OnLog(*this, text);
    }

    /// <summary>
    /// 0x41eee08: formatted text to OnLog; invalid format → 'Illegal Format String: ' + Format. C++ port: the format
    /// items {0}, {1} … of string.Format are those of std::format.
    /// </summary>
    template <class... Args>
    void LogFmt(const std::string& format, const Args&... args)
    {
        std::string text;
        try
        {
            text = std::vformat(format, std::make_format_args(args...));
        }
        catch (const std::format_error&)
        {
            text = "Illegal Format String: " + format;
        }
        Log(text);
    }

    /// <summary>Reply to the sender of a message (Client.Send to Msg.sender). Name not confirmed in the original.</summary>
    void Reply(const TBeoIpcMessage& message, const std::string& messageName, const Bytes& data)
    {
        client->Send(message.Sender(), ipc.NameId(messageName), data);
    }

    /// <summary>Result of a synchronous call (Client.Result 0x41ee8b4; like the original always returns False).</summary>
    bool Result(TBeoIpcMessage& message, const Bytes& data) { return client->Result(message, data); }

    /// <summary>Message with data to all (Client.Send(0, …)). Name not confirmed in the original.</summary>
    void Notify(const std::string& messageName, const Bytes& data) { client->Send(0, ipc.NameId(messageName), data); }

    /// <summary>Message without data to all. Name not confirmed in the original.</summary>
    void Notify(const std::string& messageName) { client->Send(0, ipc.NameId(messageName), {}); }

    /// <summary>Register a command at the participant (Client.AddCommand 0x41ee73c with handler of this node).</summary>
    void AddCommand(const std::string& name, std::function<void(TBeoIpcMessage&)> handler);

    /// <summary>Write an incoming message to the console (rebuild-specific).</summary>
    void Log(const TBeoIpcMessage& message);

    static Bytes Ints(std::initializer_list<int> values) { return Ints(std::span<const int>(values.begin(), values.size())); }

    static Bytes Ints(std::span<const int> values);

private:
    // 0x41ef51c ff.: data ≥ 0x14 and event → event(Self, data, h); only on a call result 4 bytes (1/0).
    void IpcKey(TBeoIpcMessage& message, const TCustomNodeKeyEvent& handler);

    // 0x41ef6e0 ff.: 20 bytes {a..e} synchronously (Block = False, 1000 ms); success if the result starts with 1.
    bool SendKey(int target, const std::string& name, int a, int b, int c, int d, int e);

    std::string Label(int id);

    // Version (+0x28/+0x2C/+0x30), property "Version" (12 bytes).
    std::array<int, 3> version{};
    std::unique_ptr<TBeoIpcClient> client;
    TBeoIpc& ipc;
    TBeoIpcMessage* createMessage = nullptr;
    TBeoIpcMessage* destroyMessage = nullptr;
    TBeoIpcMessage* openMessage = nullptr;
    TBeoIpcMessage* closeMessage = nullptr;
};

} // namespace BeoIpcML
