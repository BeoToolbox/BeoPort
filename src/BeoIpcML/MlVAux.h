// C++ port of MlVAux.cs.
#pragma once

#include "MlSource.h"

namespace BeoIpcML {

/// <summary>
/// Original: unit MlVAux, class TMlVaux (TMlSource, VMT 0x41f9cb0, constructor 0x41f9e08). Device TMLvauxDevice
/// (TMLcentralSources +0xCC); connected like CD (the original sets Key twice).
/// </summary>
class TMlVaux final : public TMlSource
{
public:
    TMlVaux(TBeoIpc& ipc, mlsrv_TMLserverAdmin* admin, std::function<void(std::function<void()>)> post);

protected:
    int GetType12Bits() override { return MlDevice::Type12Bits(G()); }

    bool DevicePresent() override { return G() != nullptr; }

    int GetDeviceActive() override { return MlDevice::Active(G()); }

    int GetDeviceActivator() override
    {
        const auto g = G();
        return g != nullptr ? MLsrvApi::Call(&mlsrv_TMLgenericDevice_get_Activator, g) : 0;
    }

    void SetDeviceActive(int value) override { MlDevice::SetActive(Admin(), G(), value); }

    int GetDevicePosition() override { return -1; }

    /// <summary>+0xE0, 0x41fa008: Position, Activity; Type12 = Bits; FVideoMode 1.</summary>
    void GetDeviceStatus() override;

    void SetDevicePosition(int value) override { MlDevice::Number(Admin(), G(), value); }

    int GetAVflag() override { return 0; }

    int IsVideoSource() override { return 1; }

    void SetType12(int mode) override { MlDevice::SetType12(Admin(), G(), mode); }

private:
    // TMLvauxDevice (C++ port: as its base handle).
    mlsrv_TMLgenericDevice* G() const
    {
        return reinterpret_cast<mlsrv_TMLgenericDevice*>(MLsrvApi::Call(&mlsrv_TMLcentralSources_get_Vaux, MLsrvApi::Call(&mlsrv_TMLserverAdmin_get_CentralSources, Admin())));
    }
};

} // namespace BeoIpcML
