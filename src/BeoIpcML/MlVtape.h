// C++ port of MlVtape.cs.
#pragma once

#include "MlSource.h"

namespace BeoIpcML {

/// <summary>
/// Original: unit MlVtape, class TMlVtape (TMlSource, VMT 0x420044c, constructor 0x42005ac). Participant and type name
/// "MlVTape" (as in the original). Device TMLvtapeDevice (TMLcentralSources +0xC4); connected like CD.
/// </summary>
class TMlVtape final : public TMlSource
{
public:
    TMlVtape(TBeoIpc& ipc, mlsrv_TMLserverAdmin* admin, std::function<void(std::function<void()>)> post);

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
    /// +0xE0, 0x420078c: Position, Activity, Blanking; if the tape is running (Activity 2), "VTapePlaying" to ManuelTuningIpc;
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
    // TMLvtapeDevice (C++ port: as its base handle).
    mlsrv_TMLgenericDevice* G() const
    {
        return reinterpret_cast<mlsrv_TMLgenericDevice*>(MLsrvApi::Call(&mlsrv_TMLcentralSources_get_Vtape, MLsrvApi::Call(&mlsrv_TMLserverAdmin_get_CentralSources, Admin())));
    }
};

} // namespace BeoIpcML
