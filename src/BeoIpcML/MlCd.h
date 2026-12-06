// C++ port of MlCd.cs.
#pragma once

#include "MlSource.h"

namespace BeoIpcML {

/// <summary>
/// Original: unit MlCd, class TMlCd (TMlSource, VMT 0x4200a54, constructor 0x4200ba8). Device TMLcdDevice
/// (TMLcentralSources +0xB8); connected are Play, Stop, StepUp, StepDown, Wind, Rewind and Key.
/// </summary>
class TMlCd final : public TMlSource
{
public:
    TMlCd(TBeoIpc& ipc, mlsrv_TMLserverAdmin* admin, std::function<void(std::function<void()>)> post);

protected:
    int GetType12Bits() override { return MlDevice::Type12Bits(G()); }

    bool DevicePresent() override { return G() != nullptr; }

    int GetDeviceActive() override { return MlDevice::Active(G()); }

    int GetDeviceActivator() override { return MLsrvApi::Call(&mlsrv_TMLgenericDevice_get_Activator, G()); }

    int GetDevicePosition() override { return MLsrvApi::Call(&mlsrv_TMLgenericDevice_get_LastDigit, G()); }

    /// <summary>
    /// +0xE0, 0x4200d84: Position, MediaPosition, Activity, Blanking (G+0x63); Type12 = Bits; FVideoMode 0 if Type12 = 2
    /// or G+0x64 = 0, otherwise 1.
    /// </summary>
    void GetDeviceStatus() override;

    void SetDeviceActive(int value) override { MlDevice::SetActive(Admin(), G(), value); }

    void SetDevicePosition(int value) override { MlDevice::Number(Admin(), G(), value); }

    int GetAVflag() override { return 0; }

    int IsVideoSource() override { return 0; }

    void SetType12(int mode) override { MlDevice::SetType12(Admin(), G(), mode); }

private:
    // TMLcdDevice (C++ port: as its base handle).
    mlsrv_TMLgenericDevice* G() const
    {
        return reinterpret_cast<mlsrv_TMLgenericDevice*>(MLsrvApi::Call(&mlsrv_TMLcentralSources_get_Cd, MLsrvApi::Call(&mlsrv_TMLserverAdmin_get_CentralSources, Admin())));
    }
};

} // namespace BeoIpcML
