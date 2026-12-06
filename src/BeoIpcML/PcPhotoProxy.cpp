// C++ port of PcPhotoProxy.cs.
#include "PcPhotoProxy.h"

#include "Beoutils.h"

namespace BeoIpcML {

TPcPhotoProxy::TPcPhotoProxy(TBeoIpc& ipc, mlsrv_TMLserverAdmin* admin, std::function<void(std::function<void()>)> post)
    : TMlSourceProxy(ipc, admin, std::move(post))
{
    SetVersion(0, 4, 1);
    SetTarget("PcPhoto");
    SetTypes("SourceProxy;PcSourceProxy");
    ConnectDevice(Device());
}

void TPcPhotoProxy::DoOpen()
{
    const auto pcs = MLsrvApi::Call(&mlsrv_TMLserverAdmin_get_PCsources, Admin());
    if (Beolinkmediainformation::ProductName() == 2)
    {
        Close(reinterpret_cast<mlsrv_TPCgenericDevice*>(MLsrvApi::Call(&mlsrv_TPCsources_get_Music, pcs)), "Close Nra distribution in BeoLink PC-mode");
        Close(reinterpret_cast<mlsrv_TPCgenericDevice*>(MLsrvApi::Call(&mlsrv_TPCsources_get_Radio, pcs)), "Close N-mu distribution in BeoLink PC-mode");
        Close(reinterpret_cast<mlsrv_TPCgenericDevice*>(MLsrvApi::Call(&mlsrv_TPCsources_get_Cd, pcs)), "Close PCCD distribution in BeoLink PC-mode");
    }
    TMlSourceProxy::DoOpen();
}

void TPcPhotoProxy::Close(mlsrv_TPCgenericDevice* device, const std::string& text)
{
    if (!MLsrvApi::Call(&mlsrv_TPCgenericDevice_get_Distributing, device) || MLsrvApi::Call(&mlsrv_TMLserverAdmin_get_BeoLinkMediaEnabled, Admin()) != 0
        || MLsrvApi::Call(&mlsrv_TBOaudio_get_Version, MLsrvApi::Call(&mlsrv_TMLserverAdmin_get_BOaudio, Admin())))
        return;
    const auto pcs = MLsrvApi::Call(&mlsrv_TMLserverAdmin_get_PCsources, Admin());
    DeviceInvoke([pcs, device] { MLsrvApi::Call(&mlsrv_TPCsources_ShutdownDistributingDevice, pcs, MLsrvApi::Call(&mlsrv_TPCgenericDevice_get_Source, device)); });
    Beoutils::DWriteLn(text);
}

int TPcPhotoProxy::DeviceExists()
{
    const auto pcs = MLsrvApi::Call(&mlsrv_TMLserverAdmin_get_PCsources, Admin());
    return pcs != nullptr && MLsrvApi::Call(&mlsrv_TPCsources_get_Photo, pcs) != nullptr ? 1 : 0;
}

void TPcPhotoProxy::SetDeviceActive(int)
{
    const auto device = Device();
    DeviceInvoke([device] { MLsrvApi::Call(&mlsrv_TPCgenericDevice_DeactivateLocallySelected, device, 1); });
}

void TPcPhotoProxy::DeviceDeblank()
{
    const auto device = Device();
    DeviceInvoke([device] { MLsrvApi::Call(&mlsrv_TPCgenericDevice_Deblank, device); });
}

void TPcPhotoProxy::SetDevicePosition(uint8_t value)
{
    const auto device = Device();
    DeviceInvoke([device, value] { MLsrvApi::Call(&mlsrv_TPCgenericDevice_SetPosition, device, value); });
}

} // namespace BeoIpcML
