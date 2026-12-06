// C++ port of IpcSourceControlProxy.cs.
#include "IpcSourceControlProxy.h"

namespace BeoIpcML {

TIpcSourceControlProxy::TIpcSourceControlProxy(TBeoIpc& ipc) : TCustomNode(ipc)
{
    SetVersion(0, 4, 1);
    Client().SetClientName("SourceControlProxy:" + Client().ClientName());
    Client().SetClientTypes("SourceControlProxy");
    AddCommand("OnFocused", [this](TBeoIpcMessage& m) { IpcOnFocused(m); });
}

bool TIpcSourceControlProxy::TargetActive()
{
    Bytes buffer(4);
    GetProp(sourceControl, Ipc().NameId("Active"), buffer);
    return DotNet::ToInt32(buffer, 0) == 1;
}

void TIpcSourceControlProxy::ClientOpened()
{
    sourceControl = Ipc().NameId("SourceControl");
    TCustomNode::ClientOpened();
    DoOpen();
}

void TIpcSourceControlProxy::ClientClosed()
{
    TCustomNode::ClientClosed();
    sourceControl = 0;
}

void TIpcSourceControlProxy::DoOpen()
{
    targetActive = TargetActive();
    Bytes buffer(4);
    GetProp(Ipc().NameId("SourceControl"), Ipc().NameId("Focused"), buffer);
    focused = DotNet::ToInt32(buffer, 0);
    TCustomNode::DoOpen();
}

void TIpcSourceControlProxy::DoClose()
{
    targetActive = TargetActive();
    TCustomNode::DoClose();
}

void TIpcSourceControlProxy::IpcOnOpen(TBeoIpcMessage& message)
{
    Log(message);
    if (message.Sender() == sourceControl)
        OpenNode();
}

void TIpcSourceControlProxy::IpcOnClose(TBeoIpcMessage& message)
{
    Log(message);
    if (message.Sender() == sourceControl)
        CloseNode();
}

void TIpcSourceControlProxy::IpcOnFocused(TBeoIpcMessage& message)
{
    Log(message);
    if (!IsAttached() || message.Sender() != sourceControl || message.Data().size() < 4)
        return;
    LogFmt("OnFocused\n  Focused: {0}", Ipc().IdToName(DotNet::ToInt32(message.Data(), 0)));
    if (OnFocused)
        OnFocused(*this);
}

} // namespace BeoIpcML
