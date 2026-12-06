// C++ port of PcPc.cs.
#pragma once

#include "MlSource.h"

namespace BeoIpcML {

/// <summary>
/// Original: unit PcPc, class TPcPc (TMlSource, VMT 0x41fcc98, constructor 0x41fcdec, size 0x4B4) – the source "PC":
/// the computer's audio via the box. Device is the PC device "PC" (TPCsources +0x94, TPCsoundDevice); its
/// status event (+0x90) goes to the status handler, the key event (+0x98) to KeyToCommand. The constructor does not
/// connect control events (they remain empty stubs).
/// </summary>
class TPcPc final : public TMlSource
{
public:
    TPcPc(TBeoIpc& ipc, mlsrv_TMLserverAdmin* admin, std::function<void(std::function<void()>)> post);

protected:
    /// <summary>
    /// VMT +0x54, 0x41fcefc "Open": a synchronous call gets a result immediately (12 bytes; original: stack contents,
    /// here 0) and the same message goes asynchronously to itself. Otherwise TMlSource.IpcOpen; with MixSound afterwards
    /// select the PC device locally (activator 3).
    /// </summary>
    void IpcOpen(TBeoIpcMessage& message) override;

    /// <summary>
    /// VMT +0x58, 0x41fcf80 "Close": with MixSound and data+4 ≠ 0 the source stays open (only result 0); otherwise without
    /// blanking (+0x2F2 = 1) TMlSource.IpcClose.
    /// </summary>
    void IpcClose(TBeoIpcMessage& message) override;

    /// <summary>+0xCC, 0x41fd21c.</summary>
    int GetType12Bits() override { return 0xFF; }

    /// <summary>+0xD0, 0x41fd19c.</summary>
    bool DevicePresent() override { return MLsrvApi::Call(&mlsrv_TMLserverAdmin_get_PCsources, Admin()) != nullptr && P() != nullptr; }

    /// <summary>+0xD4, 0x41fd148: PC device locally selected or distributed.</summary>
    int GetDeviceActive() override { return MLsrvApi::Call(&mlsrv_TPCgenericDevice_get_LocallySelected, P()) || MLsrvApi::Call(&mlsrv_TPCgenericDevice_get_Distributing, P()) ? 1 : 0; }

    /// <summary>+0xD8, 0x41fd180.</summary>
    int GetDeviceActivator() override { return MLsrvApi::Call(&mlsrv_TPCgenericDevice_get_Activator, P()); }

    /// <summary>+0xDC, 0x41fd17c.</summary>
    int GetDevicePosition() override { return -1; }

    /// <summary>+0xE0, 0x41fcfe0: only FVideoMode 0 (status remains).</summary>
    void GetDeviceStatus() override
    {
        statusRead = true;
        FVideoMode = 0;
    }

    /// <summary>
    /// +0xE4, 0x41fcff0 "SetDeviceActive: ": deselect PC device (+0x7C(1)) or select locally (+0x78(3)). With MixSound = 1
    /// SoundSw 1 beforehand (when selecting) and afterwards restore the old SoundSw source. Exceptions swallowed.
    /// </summary>
    void SetDeviceActive(int value) override;

    /// <summary>+0xE8, 0x41fd144: empty.</summary>
    void SetDevicePosition(int) override {}

    /// <summary>+0xEC, 0x41fd224.</summary>
    int GetAVflag() override { return 0; }

    /// <summary>+0xF0, 0x41fd228.</summary>
    int IsVideoSource() override { return 0; }

private:
    // TPCsoundDevice (C++ port: as its base handle).
    mlsrv_TPCgenericDevice* P() const
    {
        return reinterpret_cast<mlsrv_TPCgenericDevice*>(MLsrvApi::Call(&mlsrv_TPCsources_get_Sound, MLsrvApi::Call(&mlsrv_TMLserverAdmin_get_PCsources, Admin())));
    }

    /// <summary>0x41fd1cc (name not confirmed in the original): registry "MixSound" (read anew on every call).</summary>
    static int ReadMixSound();

    // +0x4B0 (name not confirmed in the original): IpcOpen clears, GetDeviceStatus sets; never read.
    bool statusRead = false;
};

} // namespace BeoIpcML
