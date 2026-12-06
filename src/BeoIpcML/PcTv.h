// C++ port of PcTv.cs.
#pragma once

#include "MlSource.h"

namespace BeoIpcML {

/// <summary>
/// Original: unit PcTv, class TPcTv (TMlSource, VMT 0x41fbc5c, constructor 0x41fbdb0, size 0x4C0) – the TV picture
/// on the PC (only created with LocalTVavailable). Device is the PC device "TV" (TPCsources +0x9C, TPCtvDevice). The
/// picture control runs via commands to the participant "Video"; the state (+0x4B8) follows locally selected (L) and
/// distributed (D) of the PC device.
/// C++ port: the destructor releases the timer (C#: garbage collector).
/// </summary>
class TPcTv final : public TMlSource
{
public:
    TPcTv(TBeoIpc& ipc, mlsrv_TMLserverAdmin* admin, std::function<void(std::function<void()>)> post);

    ~TPcTv() override;

protected:
    /// <summary>VMT +0x48, 0x41fcaa4: TvState, then TMlSource.DoClose.</summary>
    void DoClose() override;

    /// <summary>
    /// VMT +0x54, 0x41fc38c "Open": redirect a synchronous call to itself as in PcPc; otherwise TMlSource.IpcOpen, in
    /// state 2 select the PC device locally, blanking −1.
    /// </summary>
    void IpcOpen(TBeoIpcMessage& message) override;

    /// <summary>+0xCC, 0x41fcc04.</summary>
    int GetType12Bits() override { return 0xFF; }

    /// <summary>+0xD0, 0x41fc35c.</summary>
    bool DevicePresent() override { return P() != nullptr; }

    /// <summary>+0xD4, 0x41fc31c: 0x41da568 (L or D).</summary>
    int GetDeviceActive() override
    {
        const auto p = P();
        return p != nullptr && MLsrvApi::Call(&mlsrv_TPCgenericDevice_get_IsActive, p) ? 1 : 0;
    }

    /// <summary>+0xD8, 0x41fc33c.</summary>
    int GetDeviceActivator() override { return MLsrvApi::Call(&mlsrv_TPCgenericDevice_get_Activator, P()); }

    /// <summary>+0xDC, 0x41fc358.</summary>
    int GetDevicePosition() override { return -1; }

    /// <summary>+0xE0, 0x41fbff8: position from +0x4B4, FVideoMode 2, TvState.</summary>
    void GetDeviceStatus() override;

    /// <summary>+0xE4, 0x41fc24c: 0 → deselect PC device (+0x7C(1)), otherwise select locally (+0x78(3)); exceptions swallowed.</summary>
    void SetDeviceActive(int value) override;

    /// <summary>+0xE8, 0x41fc2ac: "Ciffer" to Video, 16 bytes {0, name number Video, number, 0}.</summary>
    void SetDevicePosition(int value) override { SendTo("Video", "Ciffer", Ints({0, Ipc().NameId("Video"), value, 0})); }

    int GetAVflag() override { return 0; }

    int IsVideoSource() override { return 1; }

    /// <summary>+0xF8, 0x41fc0cc: "Play" to Video (without check).</summary>
    void IpcPlay(TBeoIpcMessage&) override { SendTo("Video", "Play", {}); }

    /// <summary>+0xFC, 0x41fc124: "Stop" to Video.</summary>
    void IpcStop(TBeoIpcMessage&) override { SendTo("Video", "Stop", {}); }

private:
    // TPCtvDevice (C++ port: as its base handle).
    mlsrv_TPCgenericDevice* P() const
    {
        return reinterpret_cast<mlsrv_TPCgenericDevice*>(MLsrvApi::Call(&mlsrv_TPCsources_get_Tv, MLsrvApi::Call(&mlsrv_TMLserverAdmin_get_PCsources, Admin())));
    }

    // L/D of the PC device (+0x46 locally selected, +0x45 distributed).
    bool L() const { return MLsrvApi::Call(&mlsrv_TPCgenericDevice_get_LocallySelected, P()) != 0; }

    bool D() const { return MLsrvApi::Call(&mlsrv_TPCgenericDevice_get_Distributing, P()) != 0; }

    /// <summary>Command "Position" (0x41fc17c): from 16 bytes on, take over position (+8) and report status.</summary>
    void IpcPosition(TBeoIpcMessage& message);

    /// <summary>Command "Minimize" (0x41fc1f0).</summary>
    void IpcMinimize(TBeoIpcMessage& message);

    /// <summary>
    /// Command "OnBeforeClose" (0x41fcb04): own source without successor and PC device distributed → deselect (+0x7C(1)),
    /// DisplayMode 0.
    /// </summary>
    void IpcOnBeforeClose(TBeoIpcMessage& message);

    /// <summary>
    /// Command "OnBeforeOpen" (0x41fcb5c): own source, flag +0x1D = 1, activator ≠ 3 and PC device active → opening mode
    /// 1, select locally (3), deblank.
    /// </summary>
    void IpcOnBeforeOpen(TBeoIpcMessage& message);

    /// <summary>Timer +0x4BC (0x41fcbe4): off, picture bright without timer.</summary>
    void TimerEvent();

    /// <summary>0x41fc8ec (name not confirmed in the original): set system property "Distributing" under IPC lock (5000 ms).</summary>
    void SetDistributing(bool value);

    /// <summary>0x41fc9d8 (name not confirmed in the original): "Distributing" (1 byte) to Video.</summary>
    void VideoDistributing(bool value) { SendTo("Video", "Distributing", Bytes{static_cast<uint8_t>(value ? 1 : 0)}); }

    /// <summary>0x41fca3c (name not confirmed in the original): "DisplayMode" {+0x308} to Video.</summary>
    void DisplayMode() { SendTo("Video", "DisplayMode", Ints({OpenKind})); }

    /// <summary>0x41fcab8 (name not confirmed in the original): opening mode from the activator (1 → 2, 3 → 1, otherwise 0), DisplayMode.</summary>
    void OpenKindFromActivator();

    void Deblank();

    /// <summary>0x41fc410 (name not confirmed in the original): state machine by L/D of the PC device.</summary>
    void TvState();

    mlsrv_TTimer* timer = nullptr;  // +0x4BC
    int position = 0;               // +0x4B4
    uint8_t state = 0;              // +0x4B8 (0 … 3)
};

} // namespace BeoIpcML
