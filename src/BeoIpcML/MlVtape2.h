// C++ port of MlVtape2.cs.
#pragma once

#include "MlSource.h"

namespace BeoIpcML {

/// <summary>
/// Original: unit MlVtape2, class TMlVtape2 (TMlSource, VMT 0x41ffe40, constructor 0x41fffa0). Participant and type name
/// "MlVTape2" (as in the original). Device TMLvtape2Device (TMLcentralSources +0xC8); connected like CD.
/// </summary>
class TMlVtape2 final : public TMlSource
{
public:
    TMlVtape2(TBeoIpc& ipc, mlsrv_TMLserverAdmin* admin, std::function<void(std::function<void()>)> post);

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
    /// +0xE0, 0x4200184: Position, Activity, Blanking; if the tape is running (Activity 2), "VTapePlaying" to ManuelTuningIpc;
    /// Type12 = Bits; FVideoMode 1.
    /// </summary>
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
    // TMLvtape2Device (C++ port: as its base handle).
    mlsrv_TMLgenericDevice* G() const
    {
        return reinterpret_cast<mlsrv_TMLgenericDevice*>(MLsrvApi::Call(&mlsrv_TMLcentralSources_get_Vtape2, MLsrvApi::Call(&mlsrv_TMLserverAdmin_get_CentralSources, Admin())));
    }
};

} // namespace BeoIpcML
