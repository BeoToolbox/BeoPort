// C++ port of CommandHookProxy.cs.
#pragma once

#include "IpcSourceProxy.h"

#include "mlsrv.h"

#include <functional>
#include <optional>

namespace BeoIpcML {

/// <summary>
/// Original: unit CommandHookProxy, class TIpcCommandHookProxy (TIpcSourceProxy, VMT 0x41f7988, size 0x228) – hooks
/// into the IR and ML hooks of TMLserverAdmin and, on certain telegrams, sends "Standby" or "AllStandby"
/// to the participant "PcCommandHook". In the rebuild the hooks run in the box thread; they only start timers whose
/// handlers send via <c>post</c> in the message loop thread.
/// C++ port: the destructor releases the two timers (C#: garbage collector); the hooks stay set as in C#, so the node
/// must only be released after the box thread has ended.
/// </summary>
class TIpcCommandHookProxy final : public TIpcSourceProxy
{
public:
    /// <summary>
    /// Constructor 0x41f7a84: TIpcSourceProxy.Create, Name = 'PcCommandHook' + Name, Types += ';PcCommandHookProxy',
    /// Admin +0xb8 (ML hook) = 0x41f7c78, Admin +0xb0 (IR hook) = 0x41f7dfc, two TTimer 50 ms, disabled.
    /// </summary>
    TIpcCommandHookProxy(TBeoIpc& ipc, mlsrv_TMLserverAdmin* admin, std::function<void(std::function<void()>)> post);

    ~TIpcCommandHookProxy() override;

    /// <summary>V+0x90, 0x41f7c28: attached → name number "PcCommandHook", otherwise 0.</summary>
    int GetTargetId() override { return IsAttached() ? Ipc().NameId("PcCommandHook") : 0; }

private:
    /// <summary>
    /// 0x41f7c78 (ML hook Admin +0xb8, name not confirmed in the original): Handled = False; hex text to bytes (0x41c946c,
    /// at most 0x12C, effective 99); error → ODS. 80 ?? ?? 0A ?? ?? 00 11 ?? 01 → AllStandby timer on.
    /// </summary>
    bool MLHook(mlsrv_Object* sender, const char* text);

    /// <summary>
    /// 0x41f7dfc "HookToIR" (IR hook Admin +0xb0, name from the error text): Handled = False; 00 01 ?? 0C → Standby timer,
    /// 00 0F ?? 0C → AllStandby timer.
    /// </summary>
    bool HookToIR(mlsrv_Object* sender, const char* text);

    /// <summary>0x41f7f80: off; attached → "Standby" {0, target, 0, 0} to the target (+0xC in the original stack content, Assumption 0).</summary>
    void StandbyTimerEvent();

    /// <summary>0x41f7ff4: off; attached → "AllStandby" {0, target, 0, 0} to the target (+0xC Assumption 0).</summary>
    void AllStandbyTimerEvent();

    // Bytes beyond the length are read by the original from the dynamic field or behind it; rebuild 0.
    static uint8_t At(const Bytes& b, size_t i) { return i < b.size() ? b[i] : uint8_t{0}; }

    // C++ port: TMLserverAdmin.HexTextToBytes(text, 0x12C) over the C interface.
    static std::optional<Bytes> HexTextToBytes(const char* text);

    std::function<void(std::function<void()>)> post;
    mlsrv_TTimer* standbyTimer = nullptr;     // +0x220 (50 ms)
    mlsrv_TTimer* allStandbyTimer = nullptr;  // +0x224 (50 ms)
};

} // namespace BeoIpcML
