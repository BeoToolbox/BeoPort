// C++ port of PcNavigatorProxy.cs.
#include "PcNavigatorProxy.h"

#include "Beoutils.h"

#include <string>

namespace BeoIpcML {

TPcNavigatorProxy::TPcNavigatorProxy(TBeoIpc& ipc, mlsrv_TMLserverAdmin* admin, std::function<void(std::function<void()>)> post)
    : TMlSourceProxy(ipc, admin, std::move(post))
{
    SetVersion(0, 4, 1);
    const auto device = Device();
    DeviceInvoke([device] { MLsrvApi::Call(&mlsrv_TPCgenericDevice_SetSpeakerMode, device, 0); });
    SetTarget("PcNavigator");
    SetTypes("SourceProxy;PcSourceProxy");
    AddCommand("Reactivate", [this](TBeoIpcMessage& m) { IpcReactivate(m); });
    ConnectDevice(device);
    // +0x2b8 (name not confirmed in the original) = 0; otherwise unused, omitted in the rebuild.
}

int TPcNavigatorProxy::VideoIdentOf(uint8_t value)
{
    switch (value)
    {
    case 0:
    case 1:
    case 0xFF:
        return -1;
    case 2:
        return 4;
    case 3:
        return 8;
    case 4:
        return 5;
    case 5:
        return 6;
    case 6:
        return 7;
    default:
        return 4;
    }
}

int TPcNavigatorProxy::GetDeviceSignalWanted()
{
    const int value = MLsrvApi::Call(&mlsrv_TPCgenericDevice_get_WantedSignal, Device());
    Beoutils::OutputDebugString("TPcNavigatorProxy.GetDeviceSignalWanted: " + std::to_string(value));
    return value;
}

void TPcNavigatorProxy::SetDeviceActive(int)
{
    const auto device = Device();
    DeviceInvoke([device] { MLsrvApi::Call(&mlsrv_TPCgenericDevice_DeactivateLocallySelected, device, 1); });
}

void TPcNavigatorProxy::SendIRCommand(int, uint8_t a, uint8_t cmd, const Bytes& record, uint8_t c, uint8_t d)
{
    auto s = record;
    DotNet::TryWriteBytes(s, 4, 0);
    TMlSourceProxy::SendIRCommand(Ipc().NameId("SourceControl"), a, cmd, s, c, d);
}

} // namespace BeoIpcML
