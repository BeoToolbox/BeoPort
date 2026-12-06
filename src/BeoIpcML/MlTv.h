// C++ port of MlTv.cs.
#pragma once

#include "MlSource.h"

namespace BeoIpcML {

/// <summary>
/// Original: unit MlTv, class TMlTv (TMlSource, VMT 0x41fb528, constructor 0x41fb67c). Device TMLtvDevice
/// (TMLcentralSources +0xC0); connected are StepUp, StepDown and Key.
/// </summary>
class TMlTv final : public TMlSource
{
public:
    TMlTv(TBeoIpc& ipc, mlsrv_TMLserverAdmin* admin, std::function<void(std::function<void()>)> post);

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

    /// <summary>
    /// +0xE0, 0x41fb7d4: Position, Activity, Blanking; if there is a video link status (TMLcentralSources +0x44),
    /// "MlTvLinkFrequency" (4 bytes) to AdvancedConfigIpc; Type12 = Bits; FVideoMode 1 as long as system "ListenIn" = 0.
    /// </summary>
    void GetDeviceStatus() override;

    /// <summary>+0xE8 "SetDevicePosition".</summary>
    void SetDevicePosition(int value) override;

    int GetAVflag() override { return 0; }

    int IsVideoSource() override { return 1; }

    /// <summary>+0xF4, 0x41fba78: Bits ≠ 3 → SetType12 and MixSound; otherwise switch type 1 ↔ 2.</summary>
    void SetType12(int mode) override;

private:
    // TMLtvDevice (C++ port: as its base handle).
    mlsrv_TMLgenericDevice* G() const
    {
        return reinterpret_cast<mlsrv_TMLgenericDevice*>(MLsrvApi::Call(&mlsrv_TMLcentralSources_get_Tv, MLsrvApi::Call(&mlsrv_TMLserverAdmin_get_CentralSources, Admin())));
    }
};

} // namespace BeoIpcML
