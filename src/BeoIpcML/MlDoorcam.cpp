// C++ port of MlDoorcam.cs.
#include "MlDoorcam.h"

#include "Beoutils.h"

#include <stdexcept>

namespace BeoIpcML {

TMlDoorcam::TMlDoorcam(TBeoIpc& ipc, mlsrv_TMLserverAdmin* admin, std::function<void(std::function<void()>)> post)
    : TMlSource(ipc, admin, std::move(post), "MlDoorcam", ";MlDoorcam")
{
    const auto g = G();
    if (g == nullptr)
        throw std::logic_error("Gerät fehlt (SystemConfiguration 2); Original: Zugriffsverletzung im Konstruktor.");
    MLsrvApi::Call(&mlsrv_TMLgenericDevice_OnStatusChange,
        g, [](void* context, mlsrv_Object*) {
            MLsrvApi::Callback([&] {
                auto self = static_cast<TMlDoorcam*>(context);
                self->Post([self] { self->DeviceStatusChange(); });
            });
        },
        this);
    KeyEvent = [this, g](uint8_t key) { AdminThread::Invoke(Admin(), [g, key] { MLsrvApi::Call(&mlsrv_TMLgenericDevice_SendKey, g, key); }); };
}

void TMlDoorcam::GetDeviceStatus()
{
    Type12 = MlDevice::Type12Bits(G());
    FVideoMode = 1;
}

int TMlDoorcam::GetAVflag()
{
    const auto sat = reinterpret_cast<mlsrv_TMLgenericDevice*>(MLsrvApi::Call(&mlsrv_TMLcentralSources_get_Sat, MLsrvApi::Call(&mlsrv_TMLserverAdmin_get_CentralSources, Admin())));
    return sat != nullptr && MLsrvApi::Call(&mlsrv_TMLgenericDevice_get_SelectedByIrType2, sat) ? 1 : 0;
}

} // namespace BeoIpcML
