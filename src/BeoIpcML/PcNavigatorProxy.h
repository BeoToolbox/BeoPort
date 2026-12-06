// C++ port of PcNavigatorProxy.cs.
#pragma once

#include "MlSourceProxy.h"

namespace BeoIpcML {

/// <summary>
/// Original: unit PcNavigatorProxy, class TPcNavigatorProxy (TMlSourceProxy, VMT 0x41fd2b0, size 0x2BC) – proxy of
/// "PcNavigator", connected to the PC device NAVIGATOR (TPCsources +0xac). The control commands go to "SourceControl"
/// instead of to the target. Without a navigator device (DisablePCNavigator) the constructor fails as in the original.
/// </summary>
class TPcNavigatorProxy final : public TMlSourceProxy
{
public:
    /// <summary>
    /// Constructor 0x41fd404: SetVersion(0,4,1), navigator device 0x41dbd28(0) (SpeakerMode 0), target "PcNavigator", types,
    /// command "Reactivate" (0x41fd720, empty), connect device, +0x2b8 = 0.
    /// </summary>
    TPcNavigatorProxy(TBeoIpc& ipc, mlsrv_TMLserverAdmin* admin, std::function<void(std::function<void()>)> post);

    /// <summary>V+0xac, 0x41fd69c.</summary>
    int DeviceExists() override { return 1; }

    /// <summary>V+0xb0, 0x41fd58c: 0x41da568 (locally selected or distributed).</summary>
    int DeviceActive() override { return MLsrvApi::Call(&mlsrv_TPCgenericDevice_get_IsActive, Device()) ? 1 : 0; }

    /// <summary>V+0xb4, 0x41fd5ac: device+0x47.</summary>
    int DeviceActivator() override { return MLsrvApi::Call(&mlsrv_TPCgenericDevice_get_Activator, Device()); }

    /// <summary>V+0xb8, 0x41fd6a4: device+0x46.</summary>
    int DeviceLocallySelected() override { return MLsrvApi::Call(&mlsrv_TPCgenericDevice_get_LocallySelected, Device()) ? 1 : 0; }

    /// <summary>V+0xbc, 0x41fd5c8: device+0x45.</summary>
    int DeviceDistributing() override { return MLsrvApi::Call(&mlsrv_TPCgenericDevice_get_Distributing, Device()) ? 1 : 0; }

    /// <summary>V+0xc4, 0x41fd70c.</summary>
    int DevicePosition() override { return 1; }

    /// <summary>V+0xe4, 0x41fd5ec: device+0x5c (navigator value from the Connect telegram).</summary>
    int DeviceAudioVideoIdent() override { return MLsrvApi::Call(&mlsrv_TPCgenericDevice_get_SlNavigatorValue, Device()); }

    /// <summary>V+0xe8, 0x41fd608: video ID from device+0x5d (ScreenFormat).</summary>
    int DeviceVideoIdent() override { return VideoIdentOf(MLsrvApi::Call(&mlsrv_TPCgenericDevice_get_ScreenFormat, Device())); }

    /// <summary>Calculation of 0x41fd608 (rebuild: as a function for tests): 0/1/0xFF → −1, 2 → 4, 3 → 8, 4 → 5, 5 → 6, 6 → 7, otherwise 4.</summary>
    static int VideoIdentOf(uint8_t value);

    /// <summary>V+0xec, 0x41fd798 "GetDeviceSignalWanted": device+0x5e (WantedSignalType).</summary>
    int GetDeviceSignalWanted() override;

    /// <summary>V+0xf0, 0x41fd680: device+0x5f.</summary>
    int Slot0F0() override { return MLsrvApi::Call(&mlsrv_TPCgenericDevice_get_WantedSignalChanged, Device()); }

protected:
    /// <summary>V+0xc0, 0x41fd5e4.</summary>
    int AfterLocalSelectWanted() override { return 1; }

    /// <summary>V+0xc8, 0x41fd794: empty.</summary>
    void Slot0C8() override {}

    /// <summary>V+0xcc, 0x41fd6c0: value discarded (xor edx,edx) → always deselect (+0x7c(True)).</summary>
    void SetDeviceActive(int value) override;

    /// <summary>V+0xd0, 0x41fd704: empty.</summary>
    void DeviceDeblank() override {}

    /// <summary>V+0xd4, 0x41fd700: empty.</summary>
    void SetDevicePosition(uint8_t) override {}

    /// <summary>V+0xd8, 0x41fd6f8: only state +0x298 = 0.</summary>
    void SetDeviceLocallySelected(int) override { ResetState(); }

    /// <summary>V+0xdc, 0x41fd6f4: empty.</summary>
    void SetDeviceDistributing(int) override {}

    /// <summary>V+0xe0, 0x41fd708: empty.</summary>
    void AfterLocalSelect() override {}

    /// <summary>V+0x108, 0x41fd86c.</summary>
    int ActivatedFromVM() override { return 0; }

    /// <summary>V+0xa8, 0x41fd714 "OnStatusTag": empty (without TIpcSourceProxy.OnStatusTag).</summary>
    void IpcOnStatusTag(TBeoIpcMessage& message) override { Log(message); }

    /// <summary>V+0xf4, 0x41fd724: copy record, source (+4) = 0, to "SourceControl" instead of to the target.</summary>
    void SendIRCommand(int target, uint8_t a, uint8_t cmd, const Bytes& record, uint8_t c, uint8_t d) override;

private:
    // TPCnavigatorDevice (C++ port: as its base handle).
    mlsrv_TPCgenericDevice* Device() const
    {
        return reinterpret_cast<mlsrv_TPCgenericDevice*>(MLsrvApi::Call(&mlsrv_TPCsources_get_Navigator, MLsrvApi::Call(&mlsrv_TMLserverAdmin_get_PCsources, Admin())));
    }

    // 0x41fd720 "Reactivate": empty.
    void IpcReactivate(TBeoIpcMessage& message) { Log(message); }
};

} // namespace BeoIpcML
