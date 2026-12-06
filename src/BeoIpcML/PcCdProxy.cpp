// C++ port of PcCdProxy.cs.
#include "PcCdProxy.h"

namespace BeoIpcML {

TPCCdProxy::TPCCdProxy(TBeoIpc& ipc, mlsrv_TMLserverAdmin* admin, std::function<void(std::function<void()>)> post)
    : TMlSourceProxy(ipc, admin, std::move(post))
{
    SetVersion(0, 4, 1);
    SetTarget("PcCd");
    SetTypes("SourceProxy;PcSourceProxy");
    ConnectDevice(Device());
}

int TPCCdProxy::DeviceExists()
{
    const auto pcs = MLsrvApi::Call(&mlsrv_TMLserverAdmin_get_PCsources, Admin());
    return pcs != nullptr && MLsrvApi::Call(&mlsrv_TPCsources_get_Cd, pcs) != nullptr ? 1 : 0;
}

void TPCCdProxy::SetDeviceActive(int)
{
    const auto device = Device();
    DeviceInvoke([device] { MLsrvApi::Call(&mlsrv_TPCgenericDevice_DeactivateLocallySelected, device, 1); });
}

void TPCCdProxy::DeviceDeblank()
{
    const auto device = Device();
    DeviceInvoke([device] { MLsrvApi::Call(&mlsrv_TPCgenericDevice_Deblank, device); });
}

void TPCCdProxy::SetDevicePosition(uint8_t value)
{
    const auto device = Device();
    DeviceInvoke([device, value] { MLsrvApi::Call(&mlsrv_TPCgenericDevice_SetPosition, device, value); });
}

void TPCCdProxy::SetDeviceLocallySelected(int value)
{
    const auto device = Device();
    DeviceInvoke([device, value] {
        if (value == 0)
            MLsrvApi::Call(&mlsrv_TPCgenericDevice_DeactivateLocallySelected, device, 1);
        else
            MLsrvApi::Call(&mlsrv_TPCgenericDevice_ActivateLocallySelected, device, 3);
    });
}

} // namespace BeoIpcML
