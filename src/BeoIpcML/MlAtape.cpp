// C++ port of MlAtape.cs.
#include "MlAtape.h"

#include "Beoutils.h"

namespace BeoIpcML {

TMlAtape::TMlAtape(TBeoIpc& ipc, mlsrv_TMLserverAdmin* admin, std::function<void(std::function<void()>)> post)
    : TMlSource(ipc, admin, std::move(post), "MlAtape", ";MlAtape")
{
    const auto g = G();
    MLsrvApi::Call(&mlsrv_TMLgenericDevice_OnStatusChange,
        g, [](void* context, mlsrv_Object*) {
            MLsrvApi::Callback([&] {
                auto self = static_cast<TMlAtape*>(context);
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

void TMlAtape::GetDeviceStatus()
{
    SetStatus(Position, MlDevice::Pos(MLsrvApi::Call(&mlsrv_TMLgenericDevice_get_StatusPosition, G())));
    SetStatus(Activity, MLsrvApi::Call(&mlsrv_TMLgenericDevice_get_StatusActivity, G()));
    FVideoMode = 0;
}

} // namespace BeoIpcML
