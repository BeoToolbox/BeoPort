// C++ port of MlRadio.cs.
#pragma once

#include "MlSource.h"

namespace BeoIpcML {

/// <summary>
/// Original: unit MlRadio, class TMlRadio (TMlSource, VMT 0x4201030, constructor 0x4201190). Device TMLradioDevice
/// (TMLcentralSources +0xB4); connected are StepUp, StepDown and Key.
/// </summary>
class TMlRadio final : public TMlSource
{
public:
    TMlRadio(TBeoIpc& ipc, mlsrv_TMLserverAdmin* admin, std::function<void(std::function<void()>)> post);

protected:
    int GetType12Bits() override { return MlDevice::Type12Bits(G()); }

    bool DevicePresent() override { return G() != nullptr; }

    int GetDeviceActive() override { return MlDevice::Active(G()); }

    int GetDeviceActivator() override { return MLsrvApi::Call(&mlsrv_TMLgenericDevice_get_Activator, G()); }

    int GetDevicePosition() override { return MLsrvApi::Call(&mlsrv_TMLgenericDevice_get_LastDigit, G()); }

    /// <summary>+0xE0, 0x42012ec: Position, Activity; FVideoMode 0.</summary>
    void GetDeviceStatus() override;

    /// <summary>+0xE4 "TMlRadio.SetDeviceActive".</summary>
    void SetDeviceActive(int value) override;

    void SetDevicePosition(int value) override { MlDevice::Number(Admin(), G(), value); }

    int GetAVflag() override { return 0; }

    int IsVideoSource() override { return 0; }

    void SetType12(int mode) override { MlDevice::SetType12(Admin(), G(), mode); }

private:
    // TMLradioDevice (C++ port: as its base handle).
    mlsrv_TMLgenericDevice* G() const
    {
        return reinterpret_cast<mlsrv_TMLgenericDevice*>(MLsrvApi::Call(&mlsrv_TMLcentralSources_get_Radio, MLsrvApi::Call(&mlsrv_TMLserverAdmin_get_CentralSources, Admin())));
    }
};

} // namespace BeoIpcML
