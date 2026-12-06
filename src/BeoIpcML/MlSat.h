// C++ port of MlSat.cs.
#pragma once

#include "MlSource.h"

namespace BeoIpcML {

/// <summary>
/// Original: unit MlSat, class TMlSat (TMlSource, VMT 0x41fad34, constructor 0x41fae8c, size 0x4B4). Device
/// TMLsatDevice (TMLcentralSources +0xD0); connected are StepUp, StepDown and Key; command "OnEscape".
/// </summary>
class TMlSat final : public TMlSource
{
public:
    TMlSat(TBeoIpc& ipc, mlsrv_TMLserverAdmin* admin, std::function<void(std::function<void()>)> post);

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
    /// +0xE0, 0x41fb014: Position, Activity, Blanking; Type12 = Bits; FVideoMode = G+0x64; then type switching on the
    /// device depending on the picture (G+0x64) and the remembered type 2 (+0x4B0).
    /// </summary>
    void GetDeviceStatus() override;

    void SetDevicePosition(int value) override { MlDevice::Number(Admin(), G(), value); }

    /// <summary>+0xEC GetAVflag: G+0x6E.</summary>
    int GetAVflag() override
    {
        const auto g = G();
        return g != nullptr && MLsrvApi::Call(&mlsrv_TMLgenericDevice_get_SelectedByIrType2, g) ? 1 : 0;
    }

    int IsVideoSource() override { return 1; }

    /// <summary>+0xF4, 0x41fb288 ("SetAudioType12: %d" twice): Bits ≠ 3 → SetType12 and MixSound; otherwise switch.</summary>
    void SetType12(int mode) override;

private:
    // TMLsatDevice (C++ port: as its base handle).
    mlsrv_TMLgenericDevice* G() const
    {
        return reinterpret_cast<mlsrv_TMLgenericDevice*>(MLsrvApi::Call(&mlsrv_TMLcentralSources_get_Sat, MLsrvApi::Call(&mlsrv_TMLserverAdmin_get_CentralSources, Admin())));
    }

    /// <summary>Command "OnEscape" (0x41fb43c): key 0x7F to the SAT device.</summary>
    void OnEscape(TBeoIpcMessage& message);

    // +0x4B0 (name not confirmed in the original): type 2 remembered while the picture is off.
    bool type2Remembered = false;
};

} // namespace BeoIpcML
