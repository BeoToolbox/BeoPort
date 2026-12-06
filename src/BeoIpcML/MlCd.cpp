// C++ port of MlCd.cs.
#include "MlCd.h"

#include "Beoutils.h"

namespace BeoIpcML {

TMlCd::TMlCd(TBeoIpc& ipc, mlsrv_TMLserverAdmin* admin, std::function<void(std::function<void()>)> post)
    : TMlSource(ipc, admin, std::move(post), "MlCd", ";MlCd")
{
    const auto g = G();
    MLsrvApi::Call(&mlsrv_TMLgenericDevice_OnStatusChange,
        g, [](void* context, mlsrv_Object*) {
            MLsrvApi::Callback([&] {
                auto self = static_cast<TMlCd*>(context);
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

void TMlCd::GetDeviceStatus()
{
    const auto g = G();
    SetStatus(Position, MlDevice::Pos(MLsrvApi::Call(&mlsrv_TMLgenericDevice_get_StatusPosition, g)));
    SetStatus(MediaPosition, MlDevice::Media(MLsrvApi::Call(&mlsrv_TMLgenericDevice_get_StatusMediaPosition, g)));
    SetStatus(Activity, MLsrvApi::Call(&mlsrv_TMLgenericDevice_get_StatusActivity, g));
    SetStatus(Blanking, MLsrvApi::Call(&mlsrv_TMLgenericDevice_get_Field63, g) ? 1 : 0);
    Type12 = MlDevice::Type12Bits(g);
    FVideoMode = Type12 == 2 || !MLsrvApi::Call(&mlsrv_TMLgenericDevice_get_Field64, g) ? 0 : 1;
}

} // namespace BeoIpcML
