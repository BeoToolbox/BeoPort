// C++ port of MlAaux.cs.
#pragma once

#include "MlSource.h"

namespace BeoIpcML {

/// <summary>
/// Original: unit MlAaux, class TMlAaux (TMlSource, VMT 0x41f9368, constructor 0x41f94c0). Device TMLaauxDevice
/// (TMLcentralSources +0xE0); connected are Play, Stop, StepUp, StepDown, Wind, Rewind and Key.
/// </summary>
class TMlAaux final : public TMlSource
{
public:
    TMlAaux(TBeoIpc& ipc, mlsrv_TMLserverAdmin* admin, std::function<void(std::function<void()>)> post);

protected:
    int GetType12Bits() override { return MlDevice::Type12Bits(G()); }

    bool DevicePresent() override { return G() != nullptr; }

    int GetDeviceActive() override { return MlDevice::Active(G()); }

    int GetDeviceActivator() override { return MLsrvApi::Call(&mlsrv_TMLgenericDevice_get_Activator, G()); }

    int GetDevicePosition() override { return -1; }

    /// <summary>+0xE0, 0x41f969c: Position, Activity; FVideoMode 0.</summary>
    void GetDeviceStatus() override;

    void SetDeviceActive(int value) override { MlDevice::SetActive(Admin(), G(), value); }

    void SetDevicePosition(int value) override { MlDevice::Number(Admin(), G(), value); }

    int GetAVflag() override { return 0; }

    int IsVideoSource() override { return 0; }

    void SetType12(int mode) override { MlDevice::SetType12(Admin(), G(), mode); }

private:
    // TMLaauxDevice (C++ port: as its base handle).
    mlsrv_TMLgenericDevice* G() const
    {
        return reinterpret_cast<mlsrv_TMLgenericDevice*>(MLsrvApi::Call(&mlsrv_TMLcentralSources_get_Aaux, MLsrvApi::Call(&mlsrv_TMLserverAdmin_get_CentralSources, Admin())));
    }
};

} // namespace BeoIpcML
