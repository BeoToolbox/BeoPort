// C++ port of IpcSourceProxy.cs.
#include "IpcSourceProxy.h"

#include <algorithm>

namespace BeoIpcML {

TIpcSourceProxy::TIpcSourceProxy(TBeoIpc& ipc) : TCustomNode(ipc)
{
    statusTag.OnFree = FreeStatusTag;
    SetVersion(0, 4, 1);
    Client().SetClientName("Proxy:" + Client().ClientName());
    Client().SetClientTypes("SourceProxy");
    AddCommand("OnStatus", [this](TBeoIpcMessage& m) { IpcOnStatus(m); });
    AddCommand("OnStatusTag", [this](TBeoIpcMessage& m) { IpcOnStatusTag(m); });
    AddCommand("OnDisplay", [this](TBeoIpcMessage& m) { IpcOnDisplay(m); });
    AddCommand("OnVideo", [this](TBeoIpcMessage& m) { IpcOnVideo(m); });
    AddCommand("OnAudio", [this](TBeoIpcMessage& m) { IpcOnAudio(m); });
    AddCommand("OnPicture", [this](TBeoIpcMessage& m) { IpcOnPicture(m); });
}

bool TIpcSourceProxy::TargetIsActive()
{
    Bytes buffer(4);
    GetProp(GetTargetId(), Ipc().NameId("Active"), buffer);
    return DotNet::ToInt32(buffer, 0) == 1;
}

std::string TIpcSourceProxy::TargetNameOf(const std::string& name)
{
    const auto p = name.find("Proxy");
    return p != std::string::npos ? name.substr(0, p) : name;
}

void TIpcSourceProxy::SetTarget(const std::string& value)
{
    const auto [name, types] = TargetNamesOf(Client().ClientName(), Client().ClientTypes(), value);
    Client().SetClientTypes(types);
    Client().SetClientName(name);
}

std::pair<std::string, std::string> TIpcSourceProxy::TargetNamesOf(const std::string& name, std::string types, const std::string& value)
{
    auto old = TargetNameOf(name);
    if (old == value)
        return {name, types};
    if (old.empty())
        old = "Proxy";
    else
    {
        old += "Proxy";
        if (types.size() >= old.size() && DotNet::EqualsOrdinalIgnoreCase(types.substr(types.size() - old.size()), old))
            types = types.substr(0, static_cast<size_t>(std::max<ptrdiff_t>(0, static_cast<ptrdiff_t>(types.size() - old.size()) - 1)));
    }
    if (!value.empty())
        types = types + ";" + value + "Proxy";
    const auto rest = name.size() > old.size() ? name.substr(old.size()) : "";
    return {value.empty() ? rest : value + "Proxy" + rest, types};
}

std::string TIpcSourceProxy::TypesOf(const std::string& target, const std::string& value)
{
    if (target.empty())
        return value;
    return value.empty() ? target + "Proxy" : value + ";" + target + "Proxy";
}

void TIpcSourceProxy::ClientOpened()
{
    TCustomNode::ClientOpened();
    DoOpen();
}

void TIpcSourceProxy::DoOpen()
{
    targetActive = TargetIsActive() ? 1 : 0;
    TCustomNode::DoOpen();
}

void TIpcSourceProxy::DoClose()
{
    targetActive = TargetIsActive() ? 1 : 0;
    TCustomNode::DoClose();
}

void TIpcSourceProxy::IpcOnOpen(TBeoIpcMessage& message)
{
    Log(message);
    if (message.Sender() == GetTargetId())
        OpenNode();
}

void TIpcSourceProxy::IpcOnClose(TBeoIpcMessage& message)
{
    Log(message);
    if (message.Sender() == GetTargetId())
        CloseNode();
}

void TIpcSourceProxy::IpcOnPicture(TBeoIpcMessage& message)
{
    Log(message);
    const auto& d = message.Data();
    if (message.Sender() != GetTargetId() || d.size() < 0x0C)
        return;
    LogFmt("OnPicture\n  Contrast: {0}; Brightness: {1}; Color: {2}", I(d, 0), I(d, 4), I(d, 8));
    if (OnPicture)
        OnPicture(*this);
}

void TIpcSourceProxy::IpcOnVideo(TBeoIpcMessage& message)
{
    Log(message);
    const auto& d = message.Data();
    if (message.Sender() != GetTargetId() || d.size() < 8)
        return;
    LogFmt("OnVideo\n  Video: {0}", I(d, 0));
    if (OnVideo)
        OnVideo(*this);
}

void TIpcSourceProxy::IpcOnDisplay(TBeoIpcMessage& message)
{
    Log(message);
    const auto& d = message.Data();
    if (message.Sender() != GetTargetId() || d.size() < 0x0C)
        return;
    LogFmt("OnDisplay\n  Hidden: {0}; Window: {1}, Fullscreen: {2}", I(d, 0), I(d, 4), I(d, 8));
    if (OnDisplay)
        OnDisplay(*this);
}

void TIpcSourceProxy::IpcOnAudio(TBeoIpcMessage& message)
{
    Log(message);
    const auto& d = message.Data();
    if (message.Sender() != GetTargetId() || d.size() < 8)
        return;
    LogFmt("OnAudio\n  Type1: {0}; Type2: {1}", I(d, 0), I(d, 4));
    if (OnAudio)
        OnAudio(*this);
}

void TIpcSourceProxy::IpcOnStatus(TBeoIpcMessage& message)
{
    Log(message);
    const auto& d = message.Data();
    if (message.Sender() != GetTargetId() || d.size() < 0x120)
        return;
    const auto formatted = DotNet::Latin1ToUtf8(d.data() + 0x21, std::min<size_t>(d[0x20], d.size() - 0x21));
    LogFmt("OnStatus\n  Position: {0}; MediaPosition: {1}; Activity: {2}; Blanking: {3}; Tuning: {4}; RecordingSource: {5}; "
           "RecordingTarget: {6}; Random: {7}; Formatted: {8}",
        I(d, 0), I(d, 4), I(d, 8), I(d, 0x0C), I(d, 0x10), I(d, 0x14), I(d, 0x18), I(d, 0x1C), formatted);
    if (OnStatus)
        OnStatus(*this);
}

void TIpcSourceProxy::IpcOnStatusTag(TBeoIpcMessage& message)
{
    Log(message);
    ReadStatusTag();
    if (OnStatusTag)
        OnStatusTag(*this);
}

void TIpcSourceProxy::ReadStatusTag()
{
    if (!IsAttached())
        return;
    if (auto data = GetPropRaw(GetTargetId(), Ipc().NameId("StatusTag")))
        statusTag.Update(std::move(*data));
}

void TIpcSourceProxy::FreeStatusTag(const Bytes&)
{
}

} // namespace BeoIpcML
