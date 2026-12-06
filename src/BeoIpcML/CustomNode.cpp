// C++ port of CustomNode.cs.
#include "CustomNode.h"

#include <windows.h>

#include <algorithm>
#include <cstdint>
#include <cstring>

namespace BeoIpcML {

TCustomNode::TCustomNode(TBeoIpc& ipc) : client(std::make_unique<TBeoIpcClient>()), ipc(ipc)
{
    // C++ port: the address of the participant instead of RuntimeHelpers.GetHashCode (the original uses the address).
    client->SetClientName(std::format("{:08x}{:08x}{:08x}{:08x}", GetCurrentProcessId(), GetCurrentThreadId(),
        static_cast<uint32_t>(reinterpret_cast<uintptr_t>(client.get())), static_cast<uint32_t>(DotNet::TickCount())));
    client->OnOpen = [this](TBeoIpcClient&) { ClientOpened(); };
    client->OnClose = [this](TBeoIpcClient&) { ClientClosed(); };
    client->OnDispatch = [this](TBeoIpcClient&, TBeoIpcMessage& message) { Log(message); };
    AddCommand("Create", [this](TBeoIpcMessage& m) { IpcCreate(m); });
    AddCommand("Destroy", [this](TBeoIpcMessage& m) { IpcDestroy(m); });
    AddCommand("Open", [this](TBeoIpcMessage& m) { IpcOpen(m); });
    AddCommand("Close", [this](TBeoIpcMessage& m) { IpcClose(m); });
    AddCommand("KeyDown", [this](TBeoIpcMessage& m) { IpcKeyDown(m); });
    AddCommand("KeyUp", [this](TBeoIpcMessage& m) { IpcKeyUp(m); });
    AddCommand("KeyPress", [this](TBeoIpcMessage& m) { IpcKeyPress(m); });
    AddCommand("KeyDeadPress", [this](TBeoIpcMessage& m) { IpcKeyDeadPress(m); });
    AddCommand("OnCreate", [this](TBeoIpcMessage& m) { IpcOnCreate(m); });
    AddCommand("OnDestroy", [this](TBeoIpcMessage& m) { IpcOnDestroy(m); });
    AddCommand("OnDied", [this](TBeoIpcMessage& m) { IpcOnDied(m); });
    AddCommand("OnOpen", [this](TBeoIpcMessage& m) { IpcOnOpen(m); });
    AddCommand("OnClose", [this](TBeoIpcMessage& m) { IpcOnClose(m); });
}

TCustomNode::~TCustomNode()
{
    // C++ port (C# leaves the node to the garbage collector): the participant leaves the database when it is released
    // (SetIpc(nil) → OnClose); the derived parts of this node no longer exist then, so its callbacks are cleared first.
    client->OnOpen = nullptr;
    client->OnClose = nullptr;
    client->OnDispatch = nullptr;
}

bool TCustomNode::SetVersion(int a, int b, int c)
{
    version[0] = a;
    version[1] = b;
    version[2] = c;
    if (IsAttached())
        SetPropQuiet(client->Id(), ipc.NameId("Version"), Ints(version));
    return true;
}

void TCustomNode::ClientOpened()
{
    if (!IsAttached())
        return;
    SetPropQuiet(client->Id(), ipc.NameId("Version"), Ints(version));
    client->Send(0, ipc.NameId("OnCreate"), {});
    if (OnCreate)
        OnCreate(*this);
}

void TCustomNode::ClientClosed()
{
    if (!IsAttached())
        return;
    CloseNode();
    client->Send(0, ipc.NameId("OnDestroy"), {});
    if (OnDestroy)
        OnDestroy(*this);
}

void TCustomNode::DoOpen()
{
    if (!IsOpen())
        return;
    SetPropQuiet(client->Id(), ipc.NameId("Active"), Ints({1}));
    client->Send(0, ipc.NameId("OnOpen"), {});
    if (OnOpen)
        OnOpen(*this);
}

void TCustomNode::DoClose()
{
    if (IsOpen() || !IsAttached())
        return;
    SetPropQuiet(client->Id(), ipc.NameId("Active"), Ints({0}));
    client->Send(0, ipc.NameId("OnClose"), {});
    if (OnClose)
        OnClose(*this);
}

void TCustomNode::OpenNode()
{
    if (IsAttached() && !IsOpen())
        DoOpen();
}

void TCustomNode::CloseNode()
{
    if (IsOpen())
        DoClose();
}

void TCustomNode::IpcCreate(TBeoIpcMessage& message)
{
    Log(message);
    createMessage = &message;
    if (!TBeoIpcClient::IsNotCall(message))
        Result(message, {});
    else
        Reply(message, "OnCreate", {});
    createMessage = nullptr;
}

void TCustomNode::IpcDestroy(TBeoIpcMessage& message)
{
    Log(message);
    destroyMessage = &message;
    ClientClosed();
    destroyMessage = nullptr;
}

void TCustomNode::IpcOpen(TBeoIpcMessage& message)
{
    openMessage = &message;
    if (IsOpen())
    {
        if (!TBeoIpcClient::IsNotCall(message))
            Result(message, {});
        else
            Reply(message, "OnOpen", {});
    }
    else
    {
        DoOpen();
    }
    openMessage = nullptr;
}

void TCustomNode::IpcClose(TBeoIpcMessage& message)
{
    closeMessage = &message;
    if (IsOpen())
        DoClose();
    closeMessage = nullptr;
}

bool TCustomNode::GetProp(int clientId, int nameId, Bytes& buffer)
{
    if (!IsAttached())
        return false;
    const auto value = ipc.GetProperty(clientId, nameId);
    if (!value)
        return false;
    if (buffer.size() > value->size())
        std::fill(buffer.begin(), buffer.end(), uint8_t{0});
    std::copy_n(value->begin(), std::min(buffer.size(), value->size()), buffer.begin());
    return true;
}

bool TCustomNode::SetPropNotify(int clientId, int nameId, int onNameId, const Bytes& data)
{
    if (!IsAttached())
        return false;
    const auto result = SetPropQuiet(clientId, nameId, data);
    client->Send(0, onNameId, data);
    return result;
}

Bytes TCustomNode::GetProperty(const std::string& clientName, const std::string& propertyName, int size)
{
    Bytes buffer(static_cast<size_t>(size));
    GetProp(ipc.NameId(clientName), ipc.NameId(propertyName), buffer);
    return buffer;
}

void TCustomNode::AddCommand(const std::string& name, std::function<void(TBeoIpcMessage&)> handler)
{
    client->AddCommand(name, [handler = std::move(handler)](TBeoIpcClient&, TBeoIpcMessage& message) { handler(message); });
}

void TCustomNode::Log(const TBeoIpcMessage& message)
{
    DotNet::ConsoleWriteLine(std::format("{} {} -> {}: {} [{}]", DotNet::NowTimeOfDay(), Label(message.Sender()), ClientName(),
        Label(message.Name()), DotNet::ToHexString(message.Data())));
}

Bytes TCustomNode::Ints(std::span<const int> values)
{
    Bytes bytes(values.size() * sizeof(int32_t));
    if (!values.empty())
        std::memcpy(bytes.data(), values.data(), bytes.size());
    return bytes;
}

void TCustomNode::IpcKey(TBeoIpcMessage& message, const TCustomNodeKeyEvent& handler)
{
    Log(message);
    auto handled = false;
    if (message.Data().size() >= 0x14 && handler)
        handler(*this, message.Data(), handled);
    if (!TBeoIpcClient::IsNotCall(message))
        Result(message, Ints({handled ? 1 : 0}));
}

bool TCustomNode::SendKey(int target, const std::string& name, int a, int b, int c, int d, int e)
{
    if (!IsAttached())
        return false;
    std::optional<Bytes> result;
    const auto ok = client->Call(target, ipc.NameId(name), false, 1000, Ints({a, b, c, d, e}), result);
    return ok && result && result->size() >= 4 && DotNet::ToInt32(*result, 0) == 1;
}

std::string TCustomNode::Label(int id)
{
    if (id == 0)
        return "alle";
    const auto name = ipc.IdToName(id);
    return !name.empty() ? name : std::format("0x{:X}", id);
}

} // namespace BeoIpcML
