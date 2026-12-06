// C++ port of PcPhotoProxy.cs.
#pragma once

#include "MlSourceProxy.h"

#include <string>

namespace BeoIpcML {

/// <summary>
/// Original: unit PcPhotoProxy, class TPcPhotoProxy (TMlSourceProxy, VMT 0x41f8d18, size 0x2B0) – proxy of "PcPhoto", connected to the
/// PC device PHOTO (TPCsources +0xb0).
/// </summary>
class TPcPhotoProxy final : public TMlSourceProxy
{
public:
    /// <summary>Constructor 0x41f8e60: SetVersion(0,4,1), target "PcPhoto", types, connect device.</summary>
    TPcPhotoProxy(TBeoIpc& ipc, mlsrv_TMLserverAdmin* admin, std::function<void(std::function<void()>)> post);

    /// <summary>V+0xac, 0x41f8ff4.</summary>
    int DeviceExists() override;

    /// <summary>V+0xb0, 0x41f8f98: 0x41da568 (locally selected or distributed).</summary>
    int DeviceActive() override { return MLsrvApi::Call(&mlsrv_TPCgenericDevice_get_IsActive, Device()) ? 1 : 0; }

    /// <summary>V+0xb4, 0x41f8fb8: device+0x47.</summary>
    int DeviceActivator() override { return MLsrvApi::Call(&mlsrv_TPCgenericDevice_get_Activator, Device()); }

    /// <summary>V+0xb8, 0x41f9024: device+0x46.</summary>
    int DeviceLocallySelected() override { return MLsrvApi::Call(&mlsrv_TPCgenericDevice_get_LocallySelected, Device()) ? 1 : 0; }

    /// <summary>V+0xbc, 0x41f8fd4: device+0x45.</summary>
    int DeviceDistributing() override { return MLsrvApi::Call(&mlsrv_TPCgenericDevice_get_Distributing, Device()) ? 1 : 0; }

    /// <summary>V+0xc4, 0x41f90c0.</summary>
    int DevicePosition() override { return 0; }

    /// <summary>V+0xe4, 0x41f92d0.</summary>
    int DeviceAudioVideoIdent() override { return -1; }

    /// <summary>V+0xe8, 0x41f92d4.</summary>
    int DeviceVideoIdent() override { return -1; }

    /// <summary>V+0xec, 0x41f92d8.</summary>
    int GetDeviceSignalWanted() override { return -1; }

    /// <summary>V+0xf0, 0x41f92dc.</summary>
    int Slot0F0() override { return -1; }

protected:
    /// <summary>
    /// V+0x44, 0x41f90c4 DoOpen: only with Beolinkmediainformation.ProductName = 2, like TPcWebProxy for N.MUSIC, N.RADIO and CD (+0x98); the texts for N.MUSIC and N.RADIO are swapped in the original.
    /// Then TMlSourceProxy.DoOpen.
    /// </summary>
    void DoOpen() override;

    /// <summary>V+0xc0, 0x41f8ff0.</summary>
    int AfterLocalSelectWanted() override { return 0; }

    /// <summary>V+0xc8, 0x41f9074: empty.</summary>
    void Slot0C8() override {}

    /// <summary>
    /// V+0xcc, 0x41f9040 SetDeviceActive: the value is discarded by xor edx,edx → always deselect (+0x7c(True));
    /// the branch +0x78(3) is dead code.
    /// </summary>
    void SetDeviceActive(int value) override;

    /// <summary>V+0xd0, 0x41f909c: device.+0x80.</summary>
    void DeviceDeblank() override;

    /// <summary>V+0xd4, 0x41f9080: 0x41da9d4.</summary>
    void SetDevicePosition(uint8_t value) override;

    /// <summary>V+0xd8, 0x41f907c: empty.</summary>
    void SetDeviceLocallySelected(int) override {}

    /// <summary>V+0xdc, 0x41f9078: empty.</summary>
    void SetDeviceDistributing(int) override {}

    /// <summary>V+0xe0, 0x41f90bc: empty.</summary>
    void AfterLocalSelect() override {}

    /// <summary>V+0x108, 0x41f92e0.</summary>
    int ActivatedFromVM() override { return 0; }

private:
    // TPCPhotoDevice (C++ port: as its base handle).
    mlsrv_TPCgenericDevice* Device() const
    {
        return reinterpret_cast<mlsrv_TPCgenericDevice*>(MLsrvApi::Call(&mlsrv_TPCsources_get_Photo, MLsrvApi::Call(&mlsrv_TMLserverAdmin_get_PCsources, Admin())));
    }

    // Part of 0x41f90c4: device distributing and admin field +0x80 = 0 and TBOaudio +0x77 ≠ 1 → TPCsources.+0x78 (ShutdownDistributingDevice).
    void Close(mlsrv_TPCgenericDevice* device, const std::string& text);
};

} // namespace BeoIpcML
