// C++ port of MlDoorcam.cs.
#pragma once

#include "MlSource.h"

namespace BeoIpcML {

/// <summary>
/// Original: unit MlDoorcam, class TMlDoorcam (TMlSource, VMT 0x41f988c, constructor 0x41f99f0). Device
/// TMLdoorCameraDevice (TMLcentralSources +0xE4); only Key is connected. +0xF4 is not overridden.
/// </summary>
class TMlDoorcam final : public TMlSource
{
public:
    TMlDoorcam(TBeoIpc& ipc, mlsrv_TMLserverAdmin* admin, std::function<void(std::function<void()>)> post);

protected:
    /// <summary>+0xCC: −1.</summary>
    int GetType12Bits() override { return -1; }

    bool DevicePresent() override { return G() != nullptr; }

    int GetDeviceActive() override { return MlDevice::Active(G()); }

    int GetDeviceActivator() override
    {
        const auto g = G();
        return g != nullptr ? MLsrvApi::Call(&mlsrv_TMLgenericDevice_get_Activator, g) : 0;
    }

    void SetDeviceActive(int value) override { MlDevice::SetActive(Admin(), G(), value); }

    int GetDevicePosition() override { return -1; }

    /// <summary>+0xE0, 0x41f9b04: only Type12 = Bits and FVideoMode 1 (status stays).</summary>
    void GetDeviceStatus() override;

    void SetDevicePosition(int value) override { MlDevice::Number(Admin(), G(), value); }

    /// <summary>+0xEC GetAVflag: byte +0x6E of the SAT device (TMLcentralSources +0xD0).</summary>
    int GetAVflag() override;

    int IsVideoSource() override { return 1; }

private:
    // TMLdoorCameraDevice (C++ port: as its base handle).
    mlsrv_TMLgenericDevice* G() const
    {
        return reinterpret_cast<mlsrv_TMLgenericDevice*>(
            MLsrvApi::Call(&mlsrv_TMLcentralSources_get_DoorCamera, MLsrvApi::Call(&mlsrv_TMLserverAdmin_get_CentralSources, Admin())));
    }
};

} // namespace BeoIpcML
