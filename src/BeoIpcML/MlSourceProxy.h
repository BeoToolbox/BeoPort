// C++ port of MlSourceProxy.cs.
#pragma once

#include "BeoMediaCommunication.h"
#include "IpcSourceProxy.h"

#include "Beoutils.h"
#include "mlsrv.h"

#include <any>
#include <cstdint>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace BeoIpcML {

/// <summary>
/// Original: unit MlSourceProxy, class TMlSourceProxy (TIpcSourceProxy, VMT 0x41f3fc0, size 0x2B0) – proxy of a
/// PC source that is connected to a PC device of the Master Link. Not created itself; the device slots
/// (V+0xac … V+0xf0, V+0x108) are abstract here and filled in the subclasses. The subclasses connect the device in
/// the constructor: event +0x270 = device method +0x80, device +0x90 → <see cref="DeviceStatusChange"/>,
/// device +0x98 → <see cref="DeviceIRCommand"/>.
/// Rebuild: the devices run in the box thread. The proxy calls device methods via <see cref="DeviceInvoke"/>; the
/// device events raised meanwhile run right afterwards in the thread of the message loop – in the original they run
/// nested in the device call, i.e. also before the caller's next step (e.g. IpcOnBeforeClose only sets the
/// state afterwards). Events the box raises on its own are queued with <c>post</c>.
/// C++ port: the destructor releases the two timers (C#: garbage collector); the device events stay subscribed as in
/// C#, so a proxy must only be released after the box thread has ended.
/// </summary>
class TMlSourceProxy : public TIpcSourceProxy
{
public:
    ~TMlSourceProxy() override;

    // ---- Device slots (abstract in the original: @AbstractError) ----

    /// <summary>V+0xac (name not confirmed in the original): device present.</summary>
    virtual int DeviceExists() = 0;

    /// <summary>V+0xb0 DeviceActive.</summary>
    virtual int DeviceActive() = 0;

    /// <summary>V+0xb4 DeviceACTIVATOR: device+0x47 (TSystem reads it).</summary>
    virtual int DeviceActivator() = 0;

    /// <summary>V+0xb8 DeviceLocallySelected.</summary>
    virtual int DeviceLocallySelected() = 0;

    /// <summary>V+0xbc DeviceDistributing (TSystem reads it).</summary>
    virtual int DeviceDistributing() = 0;

    /// <summary>V+0xc4 DevicePosition.</summary>
    virtual int DevicePosition() = 0;

    /// <summary>V+0xe4 DeviceAudioVideoIdent.</summary>
    virtual int DeviceAudioVideoIdent() = 0;

    /// <summary>V+0xe8 (name not confirmed in the original): video ident.</summary>
    virtual int DeviceVideoIdent() = 0;

    /// <summary>V+0xec GetDeviceSignalWanted.</summary>
    virtual int GetDeviceSignalWanted() = 0;

    /// <summary>V+0xf0 (name not confirmed in the original): not called in these units.</summary>
    virtual int Slot0F0() = 0;

    /// <summary>
    /// 0x41f48d8 "DeviceStatusChange" (device event +0x90): advance state +0x298 according to locally selected (L, V+0xb8)
    /// and distributing (D, V+0xbc). The conditions of a state are checked one after another, each with freshly read L/D;
    /// several can apply in the same call.
    /// </summary>
    void DeviceStatusChange();

    /// <summary>
    /// V+0xfc, 0x41f538c "SetDistributingPropertyInSystemNode": under IPC lock (5000 ms) set property "Distributing"
    /// of "System" and OnDistributing to all.
    /// </summary>
    virtual void SetDistributingPropertyInSystemNode(bool value);

    /// <summary>
    /// V+0xf8, 0x41f5478 "ActivateSourceInTobler": build record R (0x25 bytes: +0 source, +4 active, +8 sender, +0xC audio,
    /// +0x10 video, +0x14 previous source, +0x18 byte, +0x19 int, +0x1D position, +0x21 "from VM") and send it as
    /// "Activate" to "SourceControl". Closing of N.MUSIC/N.RADIO or of the navigator is delayed via the
    /// postponement timer (+0x220, 3 s); with +0x238 ("async") only asynchronously or "Reactivate".
    /// </summary>
    virtual void ActivateSourceInTobler(bool activate);

    /// <summary>
    /// Computation of 0x41f76f4 (rebuild: as a function for tests): 1 → 2 (IR), 2 → 7 (timer), 3 → 0; otherwise AudioVideoIdent
    /// 2 → 5 (ipcSenderOnScreenAudioVideo), otherwise 3 (ipcSenderLink).
    /// </summary>
    static int SenderOf(int activator, const std::function<int()>& audioVideoIdent);

    /// <summary>
    /// 0x41f678c "DeviceIRCommand" (device event +0x98: A = 0 from ML telegram, 1 from IR; Cmd, C, D): update the
    /// state, sender from C (0 → 3, 1 → not set, 2 → 5, 3 → 6, otherwise 3), then V+0xf4 to the target.
    /// </summary>
    void DeviceIRCommand(uint8_t a, uint8_t cmd, uint8_t c, uint8_t d);

    /// <summary>Command name for an operating command in V+0xf4; "Continue"/"Release" for the special cases, null if unknown (rebuild, for tests).</summary>
    static std::optional<std::string> IrCommandName(uint8_t cmd);

protected:
    /// <summary>
    /// Constructor V+0x2c, 0x41f410c: TIpcSourceProxy.Create, commands OnBeforeOpen (+0x100) and OnBeforeClose (+0x104),
    /// ten event fields +0x240 … +0x288 to empty methods (0x41f71e4/e8/ec; only +0x270 is used, see
    /// <see cref="DeviceEvent80"/>), +0x299 = +0x2a8 = 0, +0x220 TBeoTimer, +0x29c/+0x2a0 TTimer off, +0x298 = 0,
    /// +0x23c = registry "SystemConfiguration" (HKCU Beolink PC, missing → write 3, 0x41c7db4).
    /// </summary>
    TMlSourceProxy(TBeoIpc& ipc, mlsrv_TMLserverAdmin* admin, std::function<void(std::function<void()>)> post);

    mlsrv_TMLserverAdmin* Admin() const { return admin; }

    /// <summary>
    /// Execute a device method in the box thread (rebuild, see class header): waits like <see cref="AdminThread.Invoke"/>
    /// and then executes the proxies' device events raised meanwhile, in their order.
    /// C++ port: an exception of MLsrv in <paramref name="action"/> continues as an exception, as in C#.
    /// </summary>
    void DeviceInvoke(const std::function<void()>& action);

    /// <summary>Put an action into the thread of the message loop (rebuild, like TMlSource.Post).</summary>
    void Post(std::function<void()> action) { post(std::move(action)); }

    /// <summary>+0x238: admin field +0x80 ("BeoLinkMediaEnabled") &gt; 0; activate "async" (subclass constructor).</summary>
    bool AsyncActivate() const { return asyncActivate; }

    /// <summary>+0x239: copy of TBOaudio +0x77 (subclass constructor; not read in these units).</summary>
    bool AudioVersion() const { return audioVersion; }

    /// <summary>Event +0x270 (name not confirmed in the original): device method +0x80 of the own PC device ("Deblank").</summary>
    const std::function<void()>& DeviceEvent80() const { return deviceEvent80; }

    /// <summary>
    /// Common part of the subclass constructors (repeated in each constructor in the original; rebuild-specific
    /// consolidation): +0x270 = device.+0x80, device +0x90 → 0x41f48d8, device +0x98 → 0x41f678c, +0x238 = Admin+0x80 &gt; 0,
    /// +0x239 = Audio+0x77. A missing device leads to an exception as in the original (access via nil).
    /// </summary>
    void ConnectDevice(mlsrv_TPCgenericDevice* device);

    /// <summary>Set state +0x298 to 0 (SUSPEND) (TPcNavigatorProxy V+0xd8). Rebuild-specific access.</summary>
    void ResetState() { state = 0; }

    /// <summary>V+0xc0 (name not confirmed in the original): 1 → call V+0xe0 after local selection.</summary>
    virtual int AfterLocalSelectWanted() = 0;

    /// <summary>V+0xc8 (name not confirmed in the original): empty everywhere, not called in these units.</summary>
    virtual void Slot0C8() = 0;

    /// <summary>V+0xcc SetDeviceActive.</summary>
    virtual void SetDeviceActive(int value) = 0;

    /// <summary>V+0xd0 (name not confirmed in the original): device method +0x80 ("Deblank").</summary>
    virtual void DeviceDeblank() = 0;

    /// <summary>V+0xd4 (name not confirmed in the original): position to the device (0x41da9d4); not called in these units.</summary>
    virtual void SetDevicePosition(uint8_t value) = 0;

    /// <summary>V+0xd8 (name not confirmed in the original): set or clear local selection on the PC device.</summary>
    virtual void SetDeviceLocallySelected(int value) = 0;

    /// <summary>V+0xdc SetDeviceDistributing; not called in these units.</summary>
    virtual void SetDeviceDistributing(int value) = 0;

    /// <summary>V+0xe0 (name not confirmed in the original): empty everywhere.</summary>
    virtual void AfterLocalSelect() = 0;

    /// <summary>V+0x108 (name not confirmed in the original): "Activated from VM" (0xC0 = from the video master).</summary>
    virtual int ActivatedFromVM() = 0;

    // ---- Commands ----

    /// <summary>
    /// V+0x100, 0x41f4340 "IpcOnBeforeOpen": from 0x21 bytes, +0x1D = 1, source (+0) = target, activator (+4) not 3 … 7 and
    /// target active → select locally (V+0xd8(1)), then event +0x270 (Deblank).
    /// </summary>
    virtual void IpcOnBeforeOpen(TBeoIpcMessage& message);

    /// <summary>
    /// V+0x104, 0x41f43fc "IpcOnBeforeClose": from 0x10 bytes, source (+0) = target, no successor (+8 = 0) → deselect
    /// device (V+0xcc(0)), state 2 (distributing) or 0, clear local selection (V+0xd8(0)).
    /// </summary>
    virtual void IpcOnBeforeClose(TBeoIpcMessage& message);

    /// <summary>
    /// V+0x78, 0x41f71f0 "OnOpen": TIpcSourceProxy.OnOpen; for N.MUSIC/N.RADIO with pending position (+0x2a8) only
    /// a log entry per digit – the digit function is switched off in the original, nothing is sent.
    /// </summary>
    void IpcOnOpen(TBeoIpcMessage& message) override;

    /// <summary>
    /// V+0x44, 0x41f44fc "DoOpen" (entirely in try/except): target active and state 0 → "ShutDown" to Video, read
    /// "SourceOpen" of the target; sender (+0) not 3 … 6 and +0x238 off → in SystemConfiguration 5/7 only select locally,
    /// otherwise state 1, select locally and with active device event +0x270 (Deblank). Then TIpcSourceProxy.DoOpen.
    /// </summary>
    void DoOpen() override;

    /// <summary>
    /// 0x41f780c (name not confirmed in the original): set property "LocallySelected" of the target and OnLocallySelected to all (0x41ef08c).
    /// </summary>
    void PublishLocallySelected(int value)
    {
        SetPropNotify(GetTargetId(), Ipc().NameId("LocallySelected"), Ipc().NameId("OnLocallySelected"), Ints({value}));
    }

    /// <summary>
    /// V+0xf4, 0x41f6a18 (name not confirmed in the original): operating command as IPC command to <paramref name="target"/>. Record S (16 bytes:
    /// sender, source, parameter, 0 press/1 hold/2 release); A ≠ 0 (IR) → sender 2. Hold (0x70 …) repeats the
    /// last command, release (0x7E) ends it; the timers +0x29c/+0x2a0 generate missing hold/release.
    /// </summary>
    virtual void SendIRCommand(int target, uint8_t a, uint8_t cmd, const Bytes& record, uint8_t c, uint8_t d);

    /// <summary>Property (4 bytes) of a participant by name as int (0x41eef84, missing 0).</summary>
    int PropInt(const std::string& clientName, const std::string& propertyName)
    {
        return DotNet::ToInt32(GetProperty(clientName, propertyName, 4), 0);
    }

private:
    // Device event from the box thread: collect during a DeviceInvoke, otherwise queue.
    void DeviceEvent(std::function<void()> action);

    // Part of 0x41f48d8 (inline): position 1 … 254 not yet sent → per digit "Digit" {2, target, digit, 0} to the
    // target (byte +0xC is stack content in the original; Assumption 0).
    void SendPositionDigits();

    // Part of 0x41f5478: remove running postponement, copy of R (GetMem 0x25) to 0x41f6460 in 3000 ms.
    void ArmPostponeTimer(const Bytes& r);

    /// <summary>
    /// 0x41f6460 (name not confirmed in the original): postponement expired. Close records only: navigator always,
    /// N.MUSIC/N.RADIO only with inactive navigator → "Activate" synchronously to SourceControl.
    /// </summary>
    void PostponeTimer(TBeoTimer& sender, const std::any& data, int64_t due);

    /// <summary>0x41f76f4 (name not confirmed in the original): sender from the activator.</summary>
    int SenderFromActivator(int activator)
    {
        return SenderOf(activator, [this] { return DeviceAudioVideoIdent(); });
    }

    // 0x41f6904 (nested in V+0xf4): S+8 = parameter, S+0xC = 0 (press), send, remember last command.
    void SendCmd(int target, int nameId, int parameter, Bytes& s);

    /// <summary>0x41f74ac (name not confirmed in the original): release timer (325 ms): off; key held → send release afterwards.</summary>
    void ReleaseTimerEvent();

    /// <summary>0x41f75d0 (name not confirmed in the original): continue timer (150 ms): off; key held → repeat hold, on again.</summary>
    void ContinueTimerEvent();

    static void Set(Bytes& b, int offset, int value) { DotNet::TryWriteBytes(b, static_cast<size_t>(offset), value); }

    static int Get(const Bytes& b, int offset) { return DotNet::ToInt32(b, static_cast<size_t>(offset)); }

    // Rebuild: collection list of the device events during a DeviceInvoke (shared by all proxies, like the single
    // thread of the original); null outside.
    static std::mutex pendingLock;
    static std::vector<std::function<void()>>* pending;

    mlsrv_TMLserverAdmin* admin;
    std::function<void(std::function<void()>)> post;
    TBeoTimer postponeTimer;                    // +0x220 (postponement of closing, 3 s)
    bool keyHeld = false;                       // +0x224 key held (Continue/Release pending)
    int lastCommand = 0;                        // +0x228 name number of the last operating command
    int lastSender = 0;                         // +0x22c
    int lastSource = 0;                         // +0x230
    bool lastCommandValid = false;              // +0x234
    bool asyncActivate = false;                 // +0x238
    bool audioVersion = false;                  // +0x239
    int systemConfiguration = 0;                // +0x23c (own registry read)
    std::function<void()> deviceEvent80;        // +0x270
    uint8_t state = 0;                          // +0x298: 0 SUSPEND, 1 LOCALLYSELECTED, 2 DISTRIBUTING, 3 both
    bool positionDigitsSent = false;            // +0x299
    mlsrv_TTimer* releaseTimer = nullptr;       // +0x29c (325 ms)
    mlsrv_TTimer* continueTimer = nullptr;      // +0x2a0 (150 ms)
    int pendingPosition = 0;                    // +0x2a4
    bool positionPending = false;               // +0x2a8
    int lastTarget = 0;                         // +0x2ac target of the last operating command
};

} // namespace BeoIpcML
