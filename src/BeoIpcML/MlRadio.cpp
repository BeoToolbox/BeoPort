// C++ port of MlRadio.cs.
#include "MlRadio.h"

#include "Beoutils.h"

#include <format>

namespace BeoIpcML {

TMlRadio::TMlRadio(TBeoIpc& ipc, mlsrv_TMLserverAdmin* admin, std::function<void(std::function<void()>)> post)
    : TMlSource(ipc, admin, std::move(post), "MlRadio", ";MlRadio")
{
    const auto g = G();
    MLsrvApi::Call(&mlsrv_TMLgenericDevice_OnStatusChange,
        g, [](void* context, mlsrv_Object*) {
            MLsrvApi::Callback([&] {
                auto self = static_cast<TMlRadio*>(context);
                self->Post([self] { self->DeviceStatusChange(); });
            });
        },
        this);
    StepUpEvent = [this, g] { AdminThread::Invoke(Admin(), [g] { MLsrvApi::Call(&mlsrv_TMLgenericDevice_StepUp, g); }); };
    StepDownEvent = [this, g] { AdminThread::Invoke(Admin(), [g] { MLsrvApi::Call(&mlsrv_TMLgenericDevice_StepDown, g); }); };
    KeyEvent = [this, g](uint8_t key) { AdminThread::Invoke(Admin(), [g, key] { MLsrvApi::Call(&mlsrv_TMLgenericDevice_SendKey, g, key); }); };
}

void TMlRadio::GetDeviceStatus()
{
    SetStatus(Position, MlDevice::Pos(MLsrvApi::Call(&mlsrv_TMLgenericDevice_get_StatusPosition, G())));
    SetStatus(Activity, MLsrvApi::Call(&mlsrv_TMLgenericDevice_get_StatusActivity, G()));
    FVideoMode = 0;
}

void TMlRadio::SetDeviceActive(int value)
{
    Beoutils::OutputDebugString(std::format("TMlRadio.SetDeviceActive({})", value == 0 ? 0 : 1));
    MlDevice::SetActive(Admin(), G(), value);
}

} // namespace BeoIpcML
