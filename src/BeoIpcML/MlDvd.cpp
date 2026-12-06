// C++ port of MlDvd.cs.
#include "MlDvd.h"

#include "Beoutils.h"

#include <stdexcept>

namespace BeoIpcML {

TMlDvd::TMlDvd(TBeoIpc& ipc, mlsrv_TMLserverAdmin* admin, std::function<void(std::function<void()>)> post)
    : TMlSource(ipc, admin, std::move(post), "MlDvd", ";MlDvd")
{
    const auto g = G();
    if (g == nullptr)
        throw std::logic_error("Gerät fehlt (SystemConfiguration 2); Original: Zugriffsverletzung im Konstruktor.");
    MLsrvApi::Call(&mlsrv_TMLgenericDevice_OnStatusChange,
        g, [](void* context, mlsrv_Object*) {
            MLsrvApi::Callback([&] {
                auto self = static_cast<TMlDvd*>(context);
                self->Post([self] { self->DeviceStatusChange(); });
            });
        },
        this);
    PlayEvent = [this, g] { AdminThread::Invoke(Admin(), [g] { MLsrvApi::Call(&mlsrv_TMLgenericDevice_Play, g); }); };
    StopEvent = [this, g] { AdminThread::Invoke(Admin(), [g] { MLsrvApi::Call(&mlsrv_TMLgenericDevice_Stop, g); }); };
    StepUpEvent = [this, g] { AdminThread::Invoke(Admin(), [g] { MLsrvApi::Call(&mlsrv_TMLgenericDevice_StepUp, g); }); };
    StepDownEvent = [this, g] { AdminThread::Invoke(Admin(), [g] { MLsrvApi::Call(&mlsrv_TMLgenericDevice_StepDown, g); }); };
    WindEvent = [this, g] { AdminThread::Invoke(Admin(), [g] { MLsrvApi::Call(&mlsrv_TMLgenericDevice_Wind, g); }); };
    RewindEvent = [this, g] { AdminThread::Invoke(Admin(), [g] { MLsrvApi::Call(&mlsrv_TMLgenericDevice_Rewind, g); }); };
    KeyEvent = [this, g](uint8_t key) { AdminThread::Invoke(Admin(), [g, key] { MLsrvApi::Call(&mlsrv_TMLgenericDevice_SendKey, g, key); }); };
}

void TMlDvd::GetDeviceStatus()
{
    const auto g = G();
    SetStatus(Position, MlDevice::Pos(MLsrvApi::Call(&mlsrv_TMLgenericDevice_get_StatusPosition, g)));
    SetStatus(MediaPosition, MlDevice::Media(MLsrvApi::Call(&mlsrv_TMLgenericDevice_get_StatusMediaPosition, g)));
    SetStatus(Activity, MLsrvApi::Call(&mlsrv_TMLgenericDevice_get_StatusActivity, g));
    SetStatus(Blanking, MLsrvApi::Call(&mlsrv_TMLgenericDevice_get_Field63, g) ? 1 : 0);
    Type12 = MlDevice::Type12Bits(g);
    FVideoMode = 1;
}

} // namespace BeoIpcML
