// C++ port of PcNetRadioProxy.cs.
#pragma once

#include "MlSourceProxy.h"

#include <cstdint>
#include <functional>

namespace BeoIpcML {

class TSystem;

/// <summary>
/// Original: unit PcNetRadioProxy, class TPcNetRadioProxy (TMlSourceProxy, VMT 0x41fd8f4, size 0x2B8) – proxy of
/// "PcNetRadio" (BeoNetRadio.exe), connected to the PC device N.RADIO (TPCsources +0xa4). When distributing it fetches the
/// station details ("InfoTags") from the target's property "StatusTag" and sends them as texts into the network. The
/// rebuild computes header and texts with the functions of TPcNetMusicProxy (in the original separate, identical copies).
/// C++ port: the destructor releases the InfoTag timer (C#: garbage collector).
/// </summary>
class TPcNetRadioProxy final : public TMlSourceProxy
{
public:
    /// <summary>
    /// Constructor 0x41fda48: SetVersion(0,4,1), target "PcNetRadio", types, connect device, +0x2b4 = TTimer 250 ms →
    /// 0x41fe090, off. <paramref name="mainSystem"/> supplies TSystem (main form +0x41c, rebuild: created only after the
    /// proxies).
    /// </summary>
    TPcNetRadioProxy(TBeoIpc& ipc, mlsrv_TMLserverAdmin* admin, std::function<void(std::function<void()>)> post,
        std::function<TSystem*()> mainSystem);

    ~TPcNetRadioProxy() override;

    /// <summary>V+0xac, 0x41fdc20.</summary>
    int DeviceExists() override;

    /// <summary>V+0xb0, 0x41fdbc4: 0x41da568 (locally selected or distributed).</summary>
    int DeviceActive() override { return MLsrvApi::Call(&mlsrv_TPCgenericDevice_get_IsActive, Device()) ? 1 : 0; }

    /// <summary>V+0xb4, 0x41fdbe4: device+0x47.</summary>
    int DeviceActivator() override { return MLsrvApi::Call(&mlsrv_TPCgenericDevice_get_Activator, Device()); }

    /// <summary>V+0xb8, 0x41fdc50: device+0x46.</summary>
    int DeviceLocallySelected() override { return MLsrvApi::Call(&mlsrv_TPCgenericDevice_get_LocallySelected, Device()) ? 1 : 0; }

    /// <summary>V+0xbc, 0x41fdc00: device+0x45.</summary>
    int DeviceDistributing() override { return MLsrvApi::Call(&mlsrv_TPCgenericDevice_get_Distributing, Device()) ? 1 : 0; }

    /// <summary>V+0xc4, 0x41fddc8: device+0x4a (previous position).</summary>
    int DevicePosition() override { return MLsrvApi::Call(&mlsrv_TPCgenericDevice_get_PositionStore, Device()); }

    /// <summary>V+0xe4, 0x41fdde4.</summary>
    int DeviceAudioVideoIdent() override { return -1; }

    /// <summary>V+0xe8, 0x41fdde8.</summary>
    int DeviceVideoIdent() override { return -1; }

    /// <summary>V+0xec, 0x41fe088.</summary>
    int GetDeviceSignalWanted() override { return -1; }

    /// <summary>V+0xf0, 0x41fe08c.</summary>
    int Slot0F0() override { return -1; }

    /// <summary>V+0xf8, 0x41fe054: TMlSourceProxy.ActivateSourceInTobler, then TSystem.UpdateMLDistributing (0x420af00).</summary>
    void ActivateSourceInTobler(bool activate) override;

    /// <summary>
    /// V+0xfc, 0x41fddec: TMlSourceProxy.SetDistributingPropertyInSystemNode, log, UpdateMLDistributing. On:
    /// +0x2b0 = 1; if N.MUSIC is locally selected, select N.RADIO locally ("flade" follows); InfoTag timer 1000 ms on. Off:
    /// +0x2b0 = 0, "DeactivateSound" (16 bytes; the first 12 are stack contents in the original, Assumption: 0) to the target.
    /// </summary>
    void SetDistributingPropertyInSystemNode(bool value) override;

    /// <summary>
    /// 0x41fe0ac (name not confirmed in the original; TSystem calls it): read StatusTag, find info entry and (without
    /// checking +0x2b0 and without stopping the timer) send as texts.
    /// </summary>
    void RequestInfoTags();

protected:
    /// <summary>V+0xc0, 0x41fdc1c.</summary>
    int AfterLocalSelectWanted() override { return 0; }

    /// <summary>V+0xc8, 0x41fdca0: empty.</summary>
    void Slot0C8() override {}

    /// <summary>
    /// V+0xcc, 0x41fdc6c "SetDeviceActive": always deselect (+0x7c(True)); dead code as in TPcNetMusicProxy, without
    /// log.
    /// </summary>
    void SetDeviceActive(int value) override;

    /// <summary>V+0xd0, 0x41fdda4: device.+0x80.</summary>
    void DeviceDeblank() override;

    /// <summary>V+0xd4, 0x41fdd88: 0x41da9d4.</summary>
    void SetDevicePosition(uint8_t value) override;

    /// <summary>
    /// V+0xd8, 0x41fdcc4: ODS "Remedy 79026-BUGFIX", report "LocallySelected" (0x41f780c), then 0 → deselect
    /// (+0x7c(True)), otherwise select locally (+0x78(3)).
    /// </summary>
    void SetDeviceLocallySelected(int value) override;

    /// <summary>V+0xdc, 0x41fdca4 "SetDeviceDistributing": device.+0x80 (the value is not used).</summary>
    void SetDeviceDistributing(int) override { DeviceDeblank(); }

    /// <summary>V+0xe0, 0x41fddc4: empty.</summary>
    void AfterLocalSelect() override {}

    /// <summary>V+0x108, 0x41fe6bc: read and clear device+0x61 (sender of LINK_CONNECT_COMMAND).</summary>
    int ActivatedFromVM() override;

    /// <summary>
    /// V+0xa8, 0x41fe3b4 "OnStatusTag": TIpcSourceProxy.OnStatusTag; from the target: find info entry; ID 1 and
    /// distributed (+0x2b0) → timer off, send texts; free entry.
    /// </summary>
    void IpcOnStatusTag(TBeoIpcMessage& message) override;

private:
    // TPCradioDevice (C++ port: as its base handle).
    mlsrv_TPCgenericDevice* Device() const
    {
        return reinterpret_cast<mlsrv_TPCgenericDevice*>(MLsrvApi::Call(&mlsrv_TPCsources_get_Radio, MLsrvApi::Call(&mlsrv_TMLserverAdmin_get_PCsources, Admin())));
    }

    /// <summary>0x41fe090 (name not confirmed in the original): InfoTag timer: off, RequestInfoTags.</summary>
    void InfoTimerEvent();

    // Part of 0x41fe3b4/0x41fe0ac: device+0x64 = 'N.RADIO', display text = menu name (0x41dbe4c, 0x41da9f8), then six
    // texts (kind 1 … 6) with 12-byte header via 0x41daa60.
    void SendInfoTags(const Bytes& data, int p);

    std::function<TSystem*()> mainSystem;
    bool distributing = false;          // +0x2b0 "distributing on" (V+0xfc)
    mlsrv_TTimer* infoTimer = nullptr;  // +0x2b4
};

} // namespace BeoIpcML
