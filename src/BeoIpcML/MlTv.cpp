// C++ port of MlTv.cs.
#include "MlTv.h"

#include "Beoutils.h"

#include <stdexcept>

namespace BeoIpcML {

TMlTv::TMlTv(TBeoIpc& ipc, mlsrv_TMLserverAdmin* admin, std::function<void(std::function<void()>)> post)
    : TMlSource(ipc, admin, std::move(post), "MlTv", ";MlTv")
{
    const auto g = G();
    if (g == nullptr)
        throw std::logic_error("Gerät fehlt (SystemConfiguration 2); Original: Zugriffsverletzung im Konstruktor.");
    MLsrvApi::Call(&mlsrv_TMLgenericDevice_OnStatusChange,
        g, [](void* context, mlsrv_Object*) {
            MLsrvApi::Callback([&] {
                auto self = static_cast<TMlTv*>(context);
                self->Post([self] { self->DeviceStatusChange(); });
            });
        },
        this);
    StepUpEvent = [this, g] { AdminThread::Invoke(Admin(), [g] { MLsrvApi::Call(&mlsrv_TMLgenericDevice_StepUp, g); }); };
    StepDownEvent = [this, g] { AdminThread::Invoke(Admin(), [g] { MLsrvApi::Call(&mlsrv_TMLgenericDevice_StepDown, g); }); };
    KeyEvent = [this, g](uint8_t key) { AdminThread::Invoke(Admin(), [g, key] { MLsrvApi::Call(&mlsrv_TMLgenericDevice_SendKey, g, key); }); };
}

void TMlTv::GetDeviceStatus()
{
    const auto g = G();
    SetStatus(Position, MlDevice::Pos(MLsrvApi::Call(&mlsrv_TMLgenericDevice_get_StatusPosition, g)));
    SetStatus(Activity, MLsrvApi::Call(&mlsrv_TMLgenericDevice_get_StatusActivity, g));
    SetStatus(Blanking, MLsrvApi::Call(&mlsrv_TMLgenericDevice_get_Field63, g) ? 1 : 0);
    const int link = MLsrvApi::Call(&mlsrv_TMLcentralSources_get_VideoLinkStatus, MLsrvApi::Call(&mlsrv_TMLserverAdmin_get_CentralSources, Admin()));
    if (link != 0)
        SendTo("AdvancedConfigIpc", "MlTvLinkFrequency", Ints({link}));
    Type12 = MlDevice::Type12Bits(g);
    if (DotNet::ToInt32(GetProperty("System", "ListenIn", 4), 0) == 0)
        FVideoMode = 1;
}

void TMlTv::SetDevicePosition(int value)
{
    Beoutils::DWriteLn("SetDevicePosition");
    MlDevice::Number(Admin(), G(), value);
}

void TMlTv::SetType12(int mode)
{
    if (MlDevice::Type12Bits(G()) != 3)
    {
        MlDevice::SetType12(Admin(), G(), mode);
        ApplyMixSound();
    }
    else
    {
        ToggleAudioType();
    }
}

} // namespace BeoIpcML
