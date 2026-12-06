// C++ port of PcCdProxy.cs.
#pragma once

#include "MlSourceProxy.h"

namespace BeoIpcML {

/// <summary>
/// Original: unit PcCdProxy, class TPCCdProxy (TMlSourceProxy, VMT 0x41ff9d0, size 0x2B0) – proxy of "PcCd"
/// (BeoPcCd.exe), connected to the PC device CD (TPCsources +0x98).
/// </summary>
class TPCCdProxy final : public TMlSourceProxy
{
public:
    /// <summary>Constructor 0x41ffb10: SetVersion(0,4,1), target "PcCd", types, connect device.</summary>
    TPCCdProxy(TBeoIpc& ipc, mlsrv_TMLserverAdmin* admin, std::function<void(std::function<void()>)> post);

    /// <summary>V+0xac, 0x41ffca4.</summary>
    int DeviceExists() override;

    /// <summary>V+0xb0, 0x41ffc48: 0x41da568 (locally selected or distributed).</summary>
    int DeviceActive() override { return MLsrvApi::Call(&mlsrv_TPCgenericDevice_get_IsActive, Device()) ? 1 : 0; }

    /// <summary>V+0xb4, 0x41ffc68: device+0x47.</summary>
    int DeviceActivator() override { return MLsrvApi::Call(&mlsrv_TPCgenericDevice_get_Activator, Device()); }

    /// <summary>V+0xb8, 0x41ffcd4: device+0x46.</summary>
    int DeviceLocallySelected() override { return MLsrvApi::Call(&mlsrv_TPCgenericDevice_get_LocallySelected, Device()) ? 1 : 0; }

    /// <summary>V+0xbc, 0x41ffc84: device+0x45.</summary>
    int DeviceDistributing() override { return MLsrvApi::Call(&mlsrv_TPCgenericDevice_get_Distributing, Device()) ? 1 : 0; }

    /// <summary>V+0xc4, 0x41ffda4.</summary>
    int DevicePosition() override { return 0; }

    /// <summary>V+0xe4, 0x41ffda8.</summary>
    int DeviceAudioVideoIdent() override { return -1; }

    /// <summary>V+0xe8, 0x41ffdac.</summary>
    int DeviceVideoIdent() override { return -1; }

    /// <summary>V+0xec, 0x41ffdb0.</summary>
    int GetDeviceSignalWanted() override { return -1; }

    /// <summary>V+0xf0, 0x41ffdb4.</summary>
    int Slot0F0() override { return -1; }

protected:
    /// <summary>V+0xc0, 0x41ffca0.</summary>
    int AfterLocalSelectWanted() override { return 0; }

    /// <summary>V+0xc8, 0x41ffd24: empty.</summary>
    void Slot0C8() override {}

    /// <summary>
    /// V+0xcc, 0x41ffcf0 SetDeviceActive: the value is discarded by xor edx,edx → always deselect (+0x7c(True));
    /// the branch +0x78(3) is dead code.
    /// </summary>
    void SetDeviceActive(int value) override;

    /// <summary>V+0xd0, 0x41ffd80: device.+0x80.</summary>
    void DeviceDeblank() override;

    /// <summary>V+0xd4, 0x41ffd64: 0x41da9d4.</summary>
    void SetDevicePosition(uint8_t value) override;

    /// <summary>V+0xd8, 0x41ffd2c: 0 → deselect (+0x7c(True)), otherwise select locally (+0x78(3)); without "LocallySelected".</summary>
    void SetDeviceLocallySelected(int value) override;

    /// <summary>V+0xdc, 0x41ffd28: empty.</summary>
    void SetDeviceDistributing(int) override {}

    /// <summary>V+0xe0, 0x41ffda0: empty.</summary>
    void AfterLocalSelect() override {}

    /// <summary>V+0x108, 0x41ffdb8.</summary>
    int ActivatedFromVM() override { return 0; }

private:
    // TPCcdDevice (C++ port: as its base handle).
    mlsrv_TPCgenericDevice* Device() const
    {
        return reinterpret_cast<mlsrv_TPCgenericDevice*>(MLsrvApi::Call(&mlsrv_TPCsources_get_Cd, MLsrvApi::Call(&mlsrv_TMLserverAdmin_get_PCsources, Admin())));
    }
};

} // namespace BeoIpcML
