// C++ port of PcNetMusicProxy.cs.
#pragma once

#include "MlSourceProxy.h"

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace BeoIpcML {

class TSystem;

/// <summary>
/// Original: unit PcNetMusicProxy, class TPcNetMusicProxy (TMlSourceProxy, VMT 0x41fe768, size 0x2B8) – proxy of
/// "PcNetMusic" (BeoNetMusic.exe), connected to the PC device N.MUSIC (TPCsources +0xa0). When distributing it fetches the
/// title details ("InfoTags") from the target's property "StatusTag" and sends them as texts into the network.
/// C++ port: the destructor releases the InfoTag timer (C#: garbage collector).
/// </summary>
class TPcNetMusicProxy final : public TMlSourceProxy
{
public:
    /// <summary>Key of the info entry in the StatusTag (GUID at 0x421a730 via [0x421a8f4]).</summary>
    static const Bytes InfoTagKey;

    /// <summary>
    /// Constructor 0x41fe8bc: SetVersion(0,4,1), target "PcNetMusic", types, connect device, +0x2b4 = TTimer 250 ms →
    /// 0x41ff8c4, off. <paramref name="mainSystem"/> supplies TSystem (main form +0x41c, rebuild: created only after the
    /// proxies).
    /// </summary>
    TPcNetMusicProxy(TBeoIpc& ipc, mlsrv_TMLserverAdmin* admin, std::function<void(std::function<void()>)> post,
        std::function<TSystem*()> mainSystem);

    ~TPcNetMusicProxy() override;

    /// <summary>V+0xac, 0x41feacc.</summary>
    int DeviceExists() override;

    /// <summary>V+0xb0, 0x41fea70: 0x41da568 (locally selected or distributed).</summary>
    int DeviceActive() override { return MLsrvApi::Call(&mlsrv_TPCgenericDevice_get_IsActive, Device()) ? 1 : 0; }

    /// <summary>V+0xb4, 0x41fea90: device+0x47.</summary>
    int DeviceActivator() override { return MLsrvApi::Call(&mlsrv_TPCgenericDevice_get_Activator, Device()); }

    /// <summary>V+0xb8, 0x41feafc: device+0x46.</summary>
    int DeviceLocallySelected() override { return MLsrvApi::Call(&mlsrv_TPCgenericDevice_get_LocallySelected, Device()) ? 1 : 0; }

    /// <summary>V+0xbc, 0x41feaac: device+0x45.</summary>
    int DeviceDistributing() override { return MLsrvApi::Call(&mlsrv_TPCgenericDevice_get_Distributing, Device()) ? 1 : 0; }

    /// <summary>V+0xc4, 0x41ff068: device+0x4a (previous position).</summary>
    int DevicePosition() override { return MLsrvApi::Call(&mlsrv_TPCgenericDevice_get_PositionStore, Device()); }

    /// <summary>V+0xe4, 0x41ff8e0.</summary>
    int DeviceAudioVideoIdent() override { return -1; }

    /// <summary>V+0xe8, 0x41ff8e4.</summary>
    int DeviceVideoIdent() override { return -1; }

    /// <summary>V+0xec, 0x41ff91c.</summary>
    int GetDeviceSignalWanted() override { return -1; }

    /// <summary>V+0xf0, 0x41ff920.</summary>
    int Slot0F0() override { return -1; }

    /// <summary>V+0xf8, 0x41ff8e8: TMlSourceProxy.ActivateSourceInTobler, then TSystem.UpdateMLDistributing (0x420af00).</summary>
    void ActivateSourceInTobler(bool activate) override;

    /// <summary>
    /// V+0xfc, 0x41ff65c: TMlSourceProxy.SetDistributingPropertyInSystemNode, log, UpdateMLDistributing. On:
    /// +0x2b0 = 1; if N.RADIO is locally selected, select N.MUSIC locally ("flade" follows); InfoTag timer 1000 ms on. Off:
    /// +0x2b0 = 0, "DeactivateSound" (16 bytes; the first 12 are stack contents in the original, Assumption: 0) to the target.
    /// </summary>
    void SetDistributingPropertyInSystemNode(bool value) override;

    /// <summary>
    /// 0x41ff38c (name not confirmed in the original; TSystem calls it): read StatusTag, find info entry and (without
    /// checking +0x2b0 and without stopping the timer) send as texts.
    /// </summary>
    void RequestInfoTags();

    /// <summary>
    /// Header of the info record (type 0x41da328, rebuild as a function for tests): [1..2] word p+0x614 (high, low), [3] kind
    /// from p+0x828 (0x41fea38), [4] source (N.MUSIC 0x7A, N.RADIO 0xA1), [5] p+0x824, [6..7] p+0x618, [8..9] p+0x620,
    /// [10..11] p+0x61c. Byte 0 is set by the caller (kind 1 … 6).
    /// </summary>
    static Bytes InfoHeader(const Bytes& data, int p, uint8_t source);

    /// <summary>0x41fea38 (name not confirmed in the original; N.RADIO has an identical copy): 0 → 2, 1 → 1, 2 → 0, 3 → 3, 4 → 4, otherwise 2.</summary>
    static uint8_t InfoMode(uint8_t value);

    /// <summary>
    /// Texts of kinds 1 … 6: ShortStrings at p+0x304, +0x204, +0x104, +0x4, +0x624, +0x724 (0x4191218, Assumption:
    /// ShortString → AnsiString).
    /// </summary>
    static std::vector<std::string> InfoTexts(const Bytes& data, int p);

protected:
    /// <summary>V+0xc0, 0x41feac8.</summary>
    int AfterLocalSelectWanted() override { return 0; }

    /// <summary>V+0xc8, 0x41fece0: empty.</summary>
    void Slot0C8() override {}

    /// <summary>
    /// V+0xcc, 0x41feb18 "SetDeviceActive": ODS, then always deselect (+0x7c(True)). Dead code (value discarded by xor edx,edx):
    /// SystemConfiguration 7 and navigator not active → "Sending IR SimulLow" (TMLsystem +0x40(0xC0, 0xC1,
    /// device+0x36, device+0x35, 0)), otherwise "ActivateLocallySelected" (+0x78(3)).
    /// </summary>
    void SetDeviceActive(int value) override;

    /// <summary>V+0xd0, 0x41ff044: device.+0x80.</summary>
    void DeviceDeblank() override;

    /// <summary>V+0xd4, 0x41ff028: 0x41da9d4.</summary>
    void SetDevicePosition(uint8_t value) override;

    /// <summary>
    /// V+0xd8, 0x41fee4c: ODS "Remedy 79026-BUGFIX", report "LocallySelected" (0x41f780c), log by value and
    /// device+0x46, then 0 → deselect (+0x7c(True)), otherwise select locally (+0x78(3)).
    /// </summary>
    void SetDeviceLocallySelected(int value) override;

    /// <summary>V+0xdc, 0x41fece4 "SetDeviceDistributing": log, then device.+0x80 (the value is not used).</summary>
    void SetDeviceDistributing(int value) override;

    /// <summary>V+0xe0, 0x41ff064: empty.</summary>
    void AfterLocalSelect() override {}

    /// <summary>V+0x108, 0x41ff924: read and clear device+0x61 (sender of LINK_CONNECT_COMMAND).</summary>
    int ActivatedFromVM() override;

    /// <summary>
    /// V+0xa8, 0x41ff084 "OnStatusTag": TIpcSourceProxy.OnStatusTag; from the target: find info entry; ID 1 and
    /// distributed (+0x2b0) → timer off, send texts; free entry.
    /// </summary>
    void IpcOnStatusTag(TBeoIpcMessage& message) override;

private:
    // TPCmusicDevice (C++ port: as its base handle).
    mlsrv_TPCgenericDevice* Device() const
    {
        return reinterpret_cast<mlsrv_TPCgenericDevice*>(MLsrvApi::Call(&mlsrv_TPCsources_get_Music, MLsrvApi::Call(&mlsrv_TMLserverAdmin_get_PCsources, Admin())));
    }

    /// <summary>0x41ff8c4 (name not confirmed in the original): InfoTag timer: off, RequestInfoTags.</summary>
    void InfoTimerEvent();

    // Part of 0x41ff084/0x41ff38c: device+0x64 = 'N.MUSIC', display text = menu name (0x41dbe4c, 0x41da9f8), then six
    // texts (kind 1 … 6) with 12-byte header via 0x41daa60.
    void SendInfoTags(const Bytes& data, int p);

    static std::string ShortString(const Bytes& data, int offset);

    std::function<TSystem*()> mainSystem;
    bool distributing = false;          // +0x2b0 "distributing on" (V+0xfc)
    mlsrv_TTimer* infoTimer = nullptr;  // +0x2b4
};

} // namespace BeoIpcML
