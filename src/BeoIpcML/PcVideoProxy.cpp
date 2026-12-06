// C++ port of PcVideoProxy.cs.
#include "PcVideoProxy.h"

#include "Beoutils.h"

namespace BeoIpcML {

TPcVideoProxy::TPcVideoProxy(TBeoIpc& ipc, mlsrv_TMLserverAdmin* admin, std::function<void(std::function<void()>)> post)
    : TMlSourceProxy(ipc, admin, std::move(post))
{
    SetVersion(0, 4, 1);
    SetTarget("PcVideo");
    SetTypes("SourceProxy;PcSourceProxy");
    ConnectDevice(Device());
}

void TPcVideoProxy::DoOpen()
{
    const auto pcs = MLsrvApi::Call(&mlsrv_TMLserverAdmin_get_PCsources, Admin());
    Close(reinterpret_cast<mlsrv_TPCgenericDevice*>(MLsrvApi::Call(&mlsrv_TPCsources_get_Music, pcs)), "Close distribution in BeoLink PC-mode");
    Close(reinterpret_cast<mlsrv_TPCgenericDevice*>(MLsrvApi::Call(&mlsrv_TPCsources_get_Radio, pcs)), "Close distribution in BeoLink PC-mode");
    TMlSourceProxy::DoOpen();
}

void TPcVideoProxy::Close(mlsrv_TPCgenericDevice* device, const std::string& text)
{
    if (!MLsrvApi::Call(&mlsrv_TPCgenericDevice_get_Distributing, device) || MLsrvApi::Call(&mlsrv_TMLserverAdmin_get_BeoLinkMediaEnabled, Admin()) != 0)
        return;
    const auto pcs = MLsrvApi::Call(&mlsrv_TMLserverAdmin_get_PCsources, Admin());
    DeviceInvoke([pcs, device] { MLsrvApi::Call(&mlsrv_TPCsources_ShutdownDistributingDevice, pcs, MLsrvApi::Call(&mlsrv_TPCgenericDevice_get_Source, device)); });
    Beoutils::DWriteLn(text);
}

int TPcVideoProxy::DeviceExists()
{
    const auto pcs = MLsrvApi::Call(&mlsrv_TMLserverAdmin_get_PCsources, Admin());
    return pcs != nullptr && MLsrvApi::Call(&mlsrv_TPCsources_get_Video, pcs) != nullptr ? 1 : 0;
}

void TPcVideoProxy::SetDeviceActive(int)
{
    const auto device = Device();
    DeviceInvoke([device] { MLsrvApi::Call(&mlsrv_TPCgenericDevice_DeactivateLocallySelected, device, 1); });
}

void TPcVideoProxy::DeviceDeblank()
{
    const auto device = Device();
    DeviceInvoke([device] { MLsrvApi::Call(&mlsrv_TPCgenericDevice_Deblank, device); });
}

void TPcVideoProxy::SetDevicePosition(uint8_t value)
{
    const auto device = Device();
    DeviceInvoke([device, value] { MLsrvApi::Call(&mlsrv_TPCgenericDevice_SetPosition, device, value); });
}

void TPcVideoProxy::SetDeviceLocallySelected(int value)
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
