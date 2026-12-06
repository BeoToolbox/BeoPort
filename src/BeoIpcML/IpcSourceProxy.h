// C++ port of IpcSourceProxy.cs.
#pragma once

#include "BeoTaggedArray.h"
#include "CustomNode.h"

#include <functional>
#include <string>
#include <utility>

namespace BeoIpcML {

/// <summary>
/// Original: unit IpcSourceProxy, class TIpcSourceProxy (TCustomNode, VMT 0x41f3378, size 0x220) – a participant
/// that observes a source in another program (target, e.g. "PcNetMusic"). The target is in its own name
/// ("&lt;target&gt;Proxy:&lt;id&gt;", SetTarget 0x41f3860); the proxy is open as long as the target reports "Active" = 1
/// (+0x90). The target's status messages are only logged and passed on as events.
/// </summary>
class TIpcSourceProxy : public TCustomNode
{
public:
    /// <summary>
    /// Constructor V+0x2c, 0x41f3464: +0x1dc = TBeoTaggedArray (release callback 0x41f379c), TCustomNode.Create,
    /// SetVersion(0,4,1), Name = 'Proxy:' + Name, Types = 'SourceProxy', commands OnStatus (+0xa4), OnStatusTag (+0xa8),
    /// OnDisplay (+0x9c), OnVideo (+0x98), OnAudio (+0xa0), OnPicture (+0x94).
    /// </summary>
    explicit TIpcSourceProxy(TBeoIpc& ipc);

    /// <summary>Property "StatusTag" of the target (+0x1dc).</summary>
    TBeoTaggedArray& StatusTag() { return statusTag; }

    /// <summary>Events OnPicture (+0x1f0), OnVideo (+0x1f8), OnDisplay (+0x200), OnAudio (+0x208), OnStatus (+0x210), OnStatusTag (+0x218).</summary>
    std::function<void(TIpcSourceProxy&)> OnPicture;

    std::function<void(TIpcSourceProxy&)> OnVideo;

    std::function<void(TIpcSourceProxy&)> OnDisplay;

    std::function<void(TIpcSourceProxy&)> OnAudio;

    std::function<void(TIpcSourceProxy&)> OnStatus;

    std::function<void(TIpcSourceProxy&)> OnStatusTag;

    /// <summary>Name of the observed source (GetTargetName 0x41f3818); TSystem compares against it.</summary>
    std::string Target() const { return GetTargetName(); }

    /// <summary>V+0x34, 0x41f367c: open = +0x90 is 1.</summary>
    bool IsOpen() override { return targetActive == 1; }

    /// <summary>V+0x90, 0x41f3688 (name not confirmed in the original): attached → name number of the target, otherwise 0.</summary>
    virtual int GetTargetId() { return IsAttached() ? Ipc().NameId(GetTargetName()) : 0; }

    /// <summary>Computation of 0x41f3818 (rebuild: as a function for tests).</summary>
    static std::string TargetNameOf(const std::string& name);

    /// <summary>
    /// Computation of 0x41f3860 (rebuild: as a function for tests): old = previous target; equal → nothing. old empty →
    /// old := 'Proxy', otherwise old += 'Proxy' and, if Types (case-insensitive) end with old, cut off ';' + old there. New
    /// target ≠ '' → Types += ';' + target + 'Proxy'. Name = (target + 'Proxy' if ≠ '') + rest of the name after old.
    /// Result: (Name, Types).
    /// </summary>
    static std::pair<std::string, std::string> TargetNamesOf(const std::string& name, std::string types, const std::string& value);

    /// <summary>Computation of 0x41f39ec (rebuild: as a function for tests).</summary>
    static std::string TypesOf(const std::string& target, const std::string& value);

protected:
    /// <summary>0x41f36e8 (name not confirmed in the original): property "Active" of the target is 1.</summary>
    bool TargetIsActive();

    /// <summary>0x41f3818 (name not confirmed in the original): part of its own name before "Proxy" (AnsiPos), without "Proxy" the whole name.</summary>
    std::string GetTargetName() const { return TargetNameOf(Client().ClientName()); }

    /// <summary>0x41f3860 (name not confirmed in the original): enter or replace the target in Name and Types.</summary>
    void SetTarget(const std::string& value);

    /// <summary>0x41f39ec (name not confirmed in the original): Types = value + ';' + target + 'Proxy' (without target only the value).</summary>
    void SetTypes(const std::string& value) { Client().SetClientTypes(TypesOf(GetTargetName(), value)); }

    /// <summary>V+0x3c, 0x41f3730: TCustomNode.DoCreate, then DoOpen.</summary>
    void ClientOpened() override;

    /// <summary>V+0x44, 0x41f3744: +0x90 = target active, then TCustomNode.DoOpen.</summary>
    void DoOpen() override;

    /// <summary>V+0x48, 0x41f3770: +0x90 = target active, then TCustomNode.DoClose.</summary>
    void DoClose() override;

    /// <summary>V+0x78, 0x41f3ac4 "OnOpen": from the target → open (0x41ef0f0).</summary>
    void IpcOnOpen(TBeoIpcMessage& message) override;

    /// <summary>V+0x7c, 0x41f3ae4 "OnClose": from the target → close (0x41ef114).</summary>
    void IpcOnClose(TBeoIpcMessage& message) override;

    /// <summary>V+0x94, 0x41f3c44 "OnPicture": from the target, from 12 bytes → log, event +0x1f0.</summary>
    virtual void IpcOnPicture(TBeoIpcMessage& message);

    /// <summary>V+0x98, 0x41f3e84 "OnVideo": from the target, from 8 bytes → log, event +0x1f8.</summary>
    virtual void IpcOnVideo(TBeoIpcMessage& message);

    /// <summary>V+0x9c, 0x41f3b94 "OnDisplay": from the target, from 12 bytes → log, event +0x200.</summary>
    virtual void IpcOnDisplay(TBeoIpcMessage& message);

    /// <summary>V+0xa0, 0x41f3b04 "OnAudio": from the target, from 8 bytes → log, event +0x208.</summary>
    virtual void IpcOnAudio(TBeoIpcMessage& message);

    /// <summary>V+0xa4, 0x41f3cf4 "OnStatus": from the target, from 0x120 bytes → log (8 Int, ShortString at +0x20), event +0x210.</summary>
    virtual void IpcOnStatus(TBeoIpcMessage& message);

    /// <summary>V+0xa8, 0x41f3e60 "OnStatusTag": read StatusTag without sender check, event +0x218.</summary>
    virtual void IpcOnStatusTag(TBeoIpcMessage& message);

    /// <summary>
    /// 0x41f37ac (name not confirmed in the original): attached → fetch a copy of the target's property "StatusTag"
    /// (0x41ef004) and adopt it (TBeoTaggedArray.Update; invalid content → EBeoException).
    /// </summary>
    void ReadStatusTag();

private:
    // 0x41f379c: release callback of the StatusTag buffer (FreeMem 0x41ef03c); in .NET without a task.
    static void FreeStatusTag(const Bytes& data);

    static int I(const Bytes& d, int offset) { return DotNet::ToInt32(d, static_cast<size_t>(offset)); }

    int targetActive = 0; // +0x90
    TBeoTaggedArray statusTag;
};

} // namespace BeoIpcML
