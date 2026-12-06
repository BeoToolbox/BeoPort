// C++ port of IpcSourceControlProxy.cs.
#pragma once

#include "CustomNode.h"

#include <functional>

namespace BeoIpcML {

/// <summary>
/// Original: unit IpcSourceControlProxy, class TIpcSourceControlProxy (TCustomNode, VMT 0x41f1934, size 0xA8) –
/// observes the participant "SourceControl" (BeoPlayer). Open as long as it reports "Active" = 1. The main form
/// hooks its event OnClose (+0x60) to Application.Terminate (0x4215e5c): if SourceControl closes, BeoIpcML ends.
/// </summary>
class TIpcSourceControlProxy final : public TCustomNode
{
public:
    /// <summary>
    /// Constructor V+0x2c, 0x41f1a1c: TCustomNode.Create, SetVersion(0,4,1), Name = 'SourceControlProxy:' + Name, Types =
    /// 'SourceControlProxy', command OnFocused (0x41f1c84).
    /// </summary>
    explicit TIpcSourceControlProxy(TBeoIpc& ipc);

    /// <summary>Event OnFocused (+0xa0/+0xa4); in the original not set outside this unit.</summary>
    std::function<void(TIpcSourceControlProxy&)> OnFocused;

    /// <summary>Property "Focused" of SourceControl at the last open (+0x98; OnFocused does not update it).</summary>
    int Focused() const { return focused; }

    /// <summary>V+0x34, 0x41f1b24: Byte +0x90.</summary>
    bool IsOpen() override { return targetActive; }

protected:
    /// <summary>V+0x3c, 0x41f1b70: +0x94 = NameId('SourceControl'), TCustomNode.DoCreate, DoOpen.</summary>
    void ClientOpened() override;

    /// <summary>V+0x40, 0x41f1bb4: TCustomNode.DoDestroy, +0x94 = 0.</summary>
    void ClientClosed() override;

    /// <summary>V+0x44, 0x41f1bc8: +0x90 = SourceControl active, +0x98 = its "Focused", TCustomNode.DoOpen.</summary>
    void DoOpen() override;

    /// <summary>V+0x48, 0x41f1c40: +0x90 = SourceControl active, TCustomNode.DoClose.</summary>
    void DoClose() override;

    /// <summary>V+0x78, 0x41f1c5c "OnOpen": from SourceControl → open.</summary>
    void IpcOnOpen(TBeoIpcMessage& message) override;

    /// <summary>V+0x7c, 0x41f1c70 "OnClose": from SourceControl → close.</summary>
    void IpcOnClose(TBeoIpcMessage& message) override;

private:
    /// <summary>0x41f1b2c (name not confirmed in the original): property "Active" of SourceControl (+0x94) is 1.</summary>
    bool TargetActive();

    /// <summary>
    /// 0x41f1c84 "OnFocused" (name not confirmed in the original): attached, from SourceControl, from 4 bytes → log
    /// with the name of the name number in Data[0] (0x41eb044), event +0xa0.
    /// </summary>
    void IpcOnFocused(TBeoIpcMessage& message);

    bool targetActive = false;  // +0x90
    int sourceControl = 0;      // +0x94 name number "SourceControl"
    int focused = 0;            // +0x98 property "Focused" of SourceControl
};

} // namespace BeoIpcML
