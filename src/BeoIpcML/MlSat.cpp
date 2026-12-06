// C++ port of MlSat.cs.
#include "MlSat.h"

#include "Beoutils.h"

#include <format>
#include <stdexcept>

namespace BeoIpcML {

TMlSat::TMlSat(TBeoIpc& ipc, mlsrv_TMLserverAdmin* admin, std::function<void(std::function<void()>)> post)
    : TMlSource(ipc, admin, std::move(post), "MlSat", ";MlSat")
{
    const auto g = G();
    if (g == nullptr)
        throw std::logic_error("Gerät fehlt (SystemConfiguration 2); Original: Zugriffsverletzung im Konstruktor.");
    MLsrvApi::Call(&mlsrv_TMLgenericDevice_OnStatusChange,
        g, [](void* context, mlsrv_Object*) {
            MLsrvApi::Callback([&] {
                auto self = static_cast<TMlSat*>(context);
                self->Post([self] { self->DeviceStatusChange(); });
            });
        },
        this);
    StepUpEvent = [this, g] { AdminThread::Invoke(Admin(), [g] { MLsrvApi::Call(&mlsrv_TMLgenericDevice_StepUp, g); }); };
    StepDownEvent = [this, g] { AdminThread::Invoke(Admin(), [g] { MLsrvApi::Call(&mlsrv_TMLgenericDevice_StepDown, g); }); };
    KeyEvent = [this, g](uint8_t key) { AdminThread::Invoke(Admin(), [g, key] { MLsrvApi::Call(&mlsrv_TMLgenericDevice_SendKey, g, key); }); };
    AddCommand("OnEscape", [this](TBeoIpcMessage& m) { OnEscape(m); });
    type2Remembered = false;
}

void TMlSat::GetDeviceStatus()
{
    const auto g = G();
    SetStatus(Position, MlDevice::Pos(MLsrvApi::Call(&mlsrv_TMLgenericDevice_get_StatusPosition, g)));
    SetStatus(Activity, MLsrvApi::Call(&mlsrv_TMLgenericDevice_get_StatusActivity, g));
    SetStatus(Blanking, MLsrvApi::Call(&mlsrv_TMLgenericDevice_get_Field63, g) ? 1 : 0);
    Type12 = MlDevice::Type12Bits(g);
    FVideoMode = MLsrvApi::Call(&mlsrv_TMLgenericDevice_get_Field64, g) ? 1 : 0;
    if (!MLsrvApi::Call(&mlsrv_TMLgenericDevice_get_Field64, g) && Type12 == 1)
        AdminThread::Invoke(Admin(), [g] { MLsrvApi::Call(&mlsrv_TMLgenericDevice_SetType12, g, 2); });
    if (Type12 == 2 && !MLsrvApi::Call(&mlsrv_TMLgenericDevice_get_Field64, g))
        type2Remembered = true;
    if (Type12 == 2 && MLsrvApi::Call(&mlsrv_TMLgenericDevice_get_Field64, g) && type2Remembered
        && MLsrvApi::Call(&mlsrv_TMLsystem_get_LocalTVavailable, MLsrvApi::Call(&mlsrv_TMLserverAdmin_get_MLsystem, Admin())))
    {
        type2Remembered = false;
        AdminThread::Invoke(Admin(), [g] { MLsrvApi::Call(&mlsrv_TMLgenericDevice_SetType12, g, 1); });
        SoundToVideo(0);
    }
}

void TMlSat::SetType12(int mode)
{
    Beoutils::DWriteLn(std::format("SetAudioType12: {}", mode));
    Beoutils::DWriteLn(std::format("SetAudioType12: {}", mode));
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

void TMlSat::OnEscape(TBeoIpcMessage& message)
{
    Log(message);
    const auto g = G();
    AdminThread::Invoke(Admin(), [g] { MLsrvApi::Call(&mlsrv_TMLgenericDevice_SendKey, g, mlsrv_Beo4Key_Exit); });
}

} // namespace BeoIpcML
