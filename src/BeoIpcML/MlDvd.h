// C++ port of MlDvd.cs.
#pragma once

#include "MlSource.h"

namespace BeoIpcML {

/// <summary>
/// Original: unit MlDvd, class TMlDvd (TMlSource, VMT 0x41fa76c, constructor 0x41fa8c4). Device TMLdvdDevice
/// (TMLcentralSources +0xDC); connected like CD.
/// </summary>
class TMlDvd final : public TMlSource
{
public:
    TMlDvd(TBeoIpc& ipc, mlsrv_TMLserverAdmin* admin, std::function<void(std::function<void()>)> post);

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

    int GetDevicePosition() override
    {
        const auto g = G();
        return g != nullptr ? MLsrvApi::Call(&mlsrv_TMLgenericDevice_get_LastDigit, g) : 0;
    }

    /// <summary>+0xE0, 0x41faaa0: Position, MediaPosition, Activity, Blanking; Type12 = Bits; FVideoMode 1.</summary>
    void GetDeviceStatus() override;

    void SetDevicePosition(int value) override { MlDevice::Number(Admin(), G(), value); }

    int GetAVflag() override { return 0; }

    int IsVideoSource() override { return 1; }

    /// <summary>+0xF4: SetType12, then MixSound (0x42040e0).</summary>
    void SetType12(int mode) override
    {
        MlDevice::SetType12(Admin(), G(), mode);
        ApplyMixSound();
    }

private:
    // TMLdvdDevice (C++ port: as its base handle).
    mlsrv_TMLgenericDevice* G() const
    {
        return reinterpret_cast<mlsrv_TMLgenericDevice*>(MLsrvApi::Call(&mlsrv_TMLcentralSources_get_Dvd, MLsrvApi::Call(&mlsrv_TMLserverAdmin_get_CentralSources, Admin())));
    }
};

} // namespace BeoIpcML
