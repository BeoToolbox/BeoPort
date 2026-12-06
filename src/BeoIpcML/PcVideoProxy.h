// C++ port of PcVideoProxy.cs.
#pragma once

#include "MlSourceProxy.h"

#include <string>

namespace BeoIpcML {

/// <summary>
/// Original: unit PcVideoProxy, class TPcVideoProxy (TMlSourceProxy, VMT 0x41f80f0, size 0x2B0) – proxy of "PcVideo", connected to the
/// PC device VIDEO (TPCsources +0xb8).
/// </summary>
class TPcVideoProxy final : public TMlSourceProxy
{
public:
    /// <summary>Constructor 0x41f8238: SetVersion(0,4,1), target "PcVideo", types, connect device.</summary>
    TPcVideoProxy(TBeoIpc& ipc, mlsrv_TMLserverAdmin* admin, std::function<void(std::function<void()>)> post);

    /// <summary>V+0xac, 0x41f83cc.</summary>
    int DeviceExists() override;

    /// <summary>V+0xb0, 0x41f8370: 0x41da568 (locally selected or distributed).</summary>
    int DeviceActive() override { return MLsrvApi::Call(&mlsrv_TPCgenericDevice_get_IsActive, Device()) ? 1 : 0; }

    /// <summary>V+0xb4, 0x41f8390: device+0x47.</summary>
    int DeviceActivator() override { return MLsrvApi::Call(&mlsrv_TPCgenericDevice_get_Activator, Device()); }

    /// <summary>V+0xb8, 0x41f83fc: device+0x46.</summary>
    int DeviceLocallySelected() override { return MLsrvApi::Call(&mlsrv_TPCgenericDevice_get_LocallySelected, Device()) ? 1 : 0; }

    /// <summary>V+0xbc, 0x41f83ac: device+0x45.</summary>
    int DeviceDistributing() override { return MLsrvApi::Call(&mlsrv_TPCgenericDevice_get_Distributing, Device()) ? 1 : 0; }

    /// <summary>V+0xc4, 0x41f84cc.</summary>
    int DevicePosition() override { return 0; }

    /// <summary>V+0xe4, 0x41f85a8.</summary>
    int DeviceAudioVideoIdent() override { return -1; }

    /// <summary>V+0xe8, 0x41f85ac.</summary>
    int DeviceVideoIdent() override { return -1; }

    /// <summary>V+0xec, 0x41f85b0.</summary>
    int GetDeviceSignalWanted() override { return -1; }

    /// <summary>V+0xf0, 0x41f85b4.</summary>
    int Slot0F0() override { return -1; }

protected:
    /// <summary>
    /// V+0x44, 0x41f84d0 DoOpen: if N.MUSIC (+0xa0) or N.RADIO (+0xa4) distributes in "BeoLink PC-mode" (admin +0x80 = 0), its distributing is ended.
    /// Then TMlSourceProxy.DoOpen.
    /// </summary>
    void DoOpen() override;

    /// <summary>V+0xc0, 0x41f83c8.</summary>
    int AfterLocalSelectWanted() override { return 0; }

    /// <summary>V+0xc8, 0x41f844c: empty.</summary>
    void Slot0C8() override {}

    /// <summary>
    /// V+0xcc, 0x41f8418 SetDeviceActive: the value is discarded by xor edx,edx → always deselect (+0x7c(True));
    /// the branch +0x78(3) is dead code.
    /// </summary>
    void SetDeviceActive(int value) override;

    /// <summary>V+0xd0, 0x41f84a8: device.+0x80.</summary>
    void DeviceDeblank() override;

    /// <summary>V+0xd4, 0x41f848c: 0x41da9d4.</summary>
    void SetDevicePosition(uint8_t value) override;

    /// <summary>V+0xd8, 0x41f8454: 0 → deselect (+0x7c(True)), otherwise select locally (+0x78(3)).</summary>
    void SetDeviceLocallySelected(int value) override;

    /// <summary>V+0xdc, 0x41f8450: empty.</summary>
    void SetDeviceDistributing(int) override {}

    /// <summary>V+0xe0, 0x41f84c8: empty.</summary>
    void AfterLocalSelect() override {}

    /// <summary>V+0x108, 0x41f85b8.</summary>
    int ActivatedFromVM() override { return 0; }

private:
    // TPCVideoDevice (C++ port: as its base handle).
    mlsrv_TPCgenericDevice* Device() const
    {
        return reinterpret_cast<mlsrv_TPCgenericDevice*>(MLsrvApi::Call(&mlsrv_TPCsources_get_Video, MLsrvApi::Call(&mlsrv_TMLserverAdmin_get_PCsources, Admin())));
    }

    // Part of 0x41f84d0: device distributing and admin field +0x80 = 0 → TPCsources.+0x78 (ShutdownDistributingDevice).
    void Close(mlsrv_TPCgenericDevice* device, const std::string& text);
};

} // namespace BeoIpcML
