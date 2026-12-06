// C++ port of MlSource.cs.
#pragma once

#include "IpcSource.h"

#include "Beoutils.h"
#include "mlsrv.h"

#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <utility>

namespace BeoIpcML {

/// <summary>
/// Original: unit MlSource, class TMlSource (TIpcSource, VMT 0x4201548, size 0x4AC) – common base of the
/// Master Link sources and the sources PcPc/PcTv. The virtual slots +0xCC … +0xF4 (device access) are supplied by each
/// source itself; the operating commands (+0xF8 … +0x12C) go to events (+0x458 … +0x4A0) that the constructor of the
/// source connects to the device. Unconnected events are empty stubs (0x42038b0/0x42038b4/0x42038b8): the
/// original checks "assigned" on the code pointer, so the stubs always count as assigned.
/// Threads (rebuild): everything here runs in the thread of the message loop; calls to MLsrv go through
/// <see cref="AdminThread.Invoke"/>, device events come in via <c>post</c>.
/// C++ port: the destructor releases the blank timer (C#: garbage collector); the device events stay subscribed as in
/// C#, so a source must only be released after the box thread has ended.
/// </summary>
class TMlSource : public TIpcSource
{
public:
    ~TMlSource() override;

    /// <summary>0x4204124 (name not confirmed in the original): device activator → OnOpen activator (1→2, 0→−1, 2→7, 3→0, otherwise −1).</summary>
    static int ActivatorMap(int activator);

    /// <summary>Mapping of <see cref="KeyToCommand"/>: key code → (command, value). Name not confirmed in the original.</summary>
    static std::pair<std::string, int> KeyCommand(uint8_t code);

protected:
    // Status (+0x1CC): indices of the eight 32-bit values, followed by 0x100 bytes "Formatted".
    static constexpr int Position = 0, MediaPosition = 1, Activity = 2, Blanking = 3, Tuning = 4, RecordingSource = 5,
                         RecordingTarget = 6, Random_ = 7;

    /// <param name="admin">Owns the devices; calls to them run in its thread.</param>
    /// <param name="post">Executes an action in the thread of the message loop.</param>
    /// <param name="clientName">Name of the participant (original: SetName in the constructor of the source).</param>
    /// <param name="clientTypes">Type of the source, e.g. ";MlRadio" (appended to "Source;MlSource").</param>
    TMlSource(TBeoIpc& ipc, mlsrv_TMLserverAdmin* admin, std::function<void(std::function<void()>)> post,
        const std::string& clientName, const std::string& clientTypes);

    mlsrv_TMLserverAdmin* Admin() const { return admin; }

    /// <summary>Executes an action in the thread of the message loop (device events). Rebuild-specific.</summary>
    void Post(std::function<void()> action) { post(std::move(action)); }

    // ---- Events +0x458 … +0x4A0 (names not confirmed) ----

    std::function<void()> PlayEvent;      // +0x458

    std::function<void()> StopEvent;      // +0x460

    std::function<void()> StepUpEvent;    // +0x468

    std::function<void()> StepDownEvent;  // +0x470

    std::function<void()> WindEvent;      // +0x478

    std::function<void()> RewindEvent;    // +0x480

    /// <summary>+0x488: only PcTv sets it (PC device Deblank); never called.</summary>
    std::function<void()> Event488;

    /// <summary>+0x490: key code to the device.</summary>
    std::function<void(uint8_t)> KeyEvent;

    std::function<void()> Event498;       // +0x498, never called

    std::function<void()> Event4A0;       // +0x4A0, never called

    // ---- Fields (names not confirmed, except where stated) ----

    /// <summary>+0x2F0: on the next Open send the key Exit (0x7F) (Language sets it).</summary>
    bool ExitOnOpen = false;

    /// <summary>+0x2F1: blanking pending.</summary>
    bool BlankPending = false;

    /// <summary>+0x2F2: blanking active or blank timer running.</summary>
    bool BlankActive = false;

    /// <summary>+0x2F3: audio type changed via IPC ("Audio").</summary>
    bool AudioTypeByIpc = false;

    /// <summary>+0x2F4 "FVideoMode".</summary>
    int FVideoMode = 0;

    /// <summary>+0x2F8: Registry "MixSound".</summary>
    int MixSound() const { return mixSound; }

    /// <summary>+0x304: open mode of the next opening (1 = via IPC Open, 2 = from the device).</summary>
    int NextOpenKind = 0;

    /// <summary>+0x308: open mode of the current opening (2nd value of "Open" to Video, DisplayMode for PcTv).</summary>
    int OpenKind = 0;

    /// <summary>+0x30C "Type12".</summary>
    int Type12 = 0;

    /// <summary>+0x314: start interval of the blank timer (ctor only).</summary>
    int BlankInterval() const { return blankInterval; }

    /// <summary>+0x450: last seen position (for blanking).</summary>
    int LastPosition = 0;

    /// <summary>+0x4A8: closing locked; never set anywhere in the original, so always off.</summary>
    bool CloseLocked() const { return closeLocked; }

    // ---- Status helpers (rebuild) ----

    int GetStatus(int index) const { return DotNet::ToInt32(Status, static_cast<size_t>(index) * 4); }

    void SetStatus(int index, int value) { DotNet::TryWriteBytes(Status, static_cast<size_t>(index) * 4, value); }

    // ---- Virtual device slots (per source) ----

    /// <summary>+0xCC: Type12 bits of the device (0x41d8064), 0xFF/−1 = none. Name not confirmed in the original.</summary>
    virtual int GetType12Bits() = 0;

    /// <summary>+0xD0: device present. Name not confirmed in the original.</summary>
    virtual bool DevicePresent() = 0;

    /// <summary>+0xD4 GetDeviceActive (name not confirmed in the original): 1 = device running.</summary>
    virtual int GetDeviceActive() = 0;

    /// <summary>+0xD8: activator of the device. Name not confirmed in the original.</summary>
    virtual int GetDeviceActivator() = 0;

    /// <summary>+0xDC: position for OnOpen. Name not confirmed in the original.</summary>
    virtual int GetDevicePosition() = 0;

    /// <summary>+0xE0 GetDeviceStatus (name not confirmed in the original): status, Type12 and FVideoMode from the device.</summary>
    virtual void GetDeviceStatus() = 0;

    /// <summary>+0xE4 SetDeviceActive (debug "TMlRadio.SetDeviceActive"): 0 = HardStandby, otherwise Activate(3).</summary>
    virtual void SetDeviceActive(int value) = 0;

    /// <summary>+0xE8 SetDevicePosition (debug text in TMlTv): type a number.</summary>
    virtual void SetDevicePosition(int value) = 0;

    /// <summary>+0xEC GetAVflag (debug "GetAVflag er …").</summary>
    virtual int GetAVflag() = 0;

    /// <summary>+0xF0: 1 = video source. Name not confirmed in the original.</summary>
    virtual int IsVideoSource() = 0;

    /// <summary>+0xF4 (0x4203c64, empty in base): set Type12 on the device. Name not confirmed in the original.</summary>
    virtual void SetType12(int mode);

    // ---- Helpers ----

    /// <summary>Own name is MlDvd, MlVaux, MlSat, MlTv or PcTv (five comparisons with the name number).</summary>
    bool IsVideoName()
    {
        return IsOwnName("MlDvd") || IsOwnName("MlVaux") || IsOwnName("MlSat") || IsOwnName("MlTv") || IsOwnName("PcTv");
    }

    bool IsOwnName(const std::string& name) { return Ipc().NameId(name) == Client().Id(); }

    /// <summary>Message to a participant (0x41ee840). Name not confirmed in the original.</summary>
    void SendTo(const std::string& clientName, const std::string& messageName, const Bytes& data)
    {
        Client().Send(Ipc().NameId(clientName), Ipc().NameId(messageName), data);
    }

    // ---- Opening and closing ----

    /// <summary>VMT +0x54, 0x4201950 "Open".</summary>
    void IpcOpen(TBeoIpcMessage& message) override;

    /// <summary>VMT +0x58, 0x4201b30 "Close".</summary>
    void IpcClose(TBeoIpcMessage& message) override;

    /// <summary>
    /// VMT +0x44, 0x420285c DoOpen: "Active" = device running; if it runs, OnOpen {activator, 1, position} to all and
    /// event OnOpen; otherwise switch the device on (the device then reports via the status handler).
    /// </summary>
    void DoOpen() override;

    /// <summary>
    /// VMT +0x48, 0x4202a6c DoClose: "Active" = device running; picture blanked (if no blank active); if the device no
    /// longer runs, Display 0, OnClose {1} to all, comparison values reset and event OnClose; otherwise switch the device off.
    /// </summary>
    void DoClose() override;

    // ---- Commands ----

    /// <summary>
    /// VMT +0xA8, 0x4201b80: operating commands. In SystemConfiguration 5 (and 7 without active PC navigator) as IR-SimulLow
    /// to the video master (TMLsystem +0x40), otherwise to the virtual methods +0xF8 … +0x12C. No reply.
    /// </summary>
    void IpcControl(TBeoIpcMessage& message) override;

    // Operating methods: only with the device running and the event assigned. Play, Stop, Wind and Rewind check their own
    // event, but send via the Key event (+0x490). Names not confirmed (except IpcDigit).

    /// <summary>+0xF8, 0x4202194.</summary>
    virtual void IpcPlay(TBeoIpcMessage& message);

    /// <summary>+0xFC, 0x4202654.</summary>
    virtual void IpcStop(TBeoIpcMessage& message);

    /// <summary>+0x100, 0x4202338: video sources wait 200 ms; except MlDvd/MlVaux/MlSat picture blanked for 800 ms.</summary>
    virtual void IpcStepUp(TBeoIpcMessage& message);

    /// <summary>+0x104, 0x42021c0: like <see cref="IpcStepUp"/>.</summary>
    virtual void IpcStepDown(TBeoIpcMessage& message);

    /// <summary>+0x108, 0x42024b0.</summary>
    virtual void IpcWind(TBeoIpcMessage& message);

    /// <summary>+0x10C, 0x42024dc.</summary>
    virtual void IpcRewind(TBeoIpcMessage& message);

    /// <summary>+0x110, 0x4202680 "IpcDigit": 16 bytes, device running; number (without range check) via +0xE8.</summary>
    virtual void IpcDigit(TBeoIpcMessage& message);

    /// <summary>+0x114, 0x4202508.</summary>
    virtual void IpcControlYellow(TBeoIpcMessage&) { KeyIfActive(mlsrv_Beo4Key_Yellow); }

    /// <summary>+0x118, 0x4202534.</summary>
    virtual void IpcControlRed(TBeoIpcMessage&) { KeyIfActive(mlsrv_Beo4Key_Red); }

    /// <summary>+0x11C, 0x4202560.</summary>
    virtual void IpcControlBlue(TBeoIpcMessage&) { KeyIfActive(mlsrv_Beo4Key_Blue); }

    /// <summary>+0x120, 0x420258c.</summary>
    virtual void IpcControlGreen(TBeoIpcMessage&) { KeyIfActive(mlsrv_Beo4Key_Green); }

    /// <summary>+0x124, 0x42025b8: remembers Exit for the next Open, then key 0x46.</summary>
    virtual void IpcLanguage(TBeoIpcMessage& message);

    /// <summary>+0x128, 0x42025ec.</summary>
    virtual void IpcRandom(TBeoIpcMessage&) { KeyIfActive(mlsrv_Beo4Key_Random); }

    /// <summary>+0x12C, 0x4202618: 16 bytes; key 0xC0 + byte +8 (without range check). Not registered in the original.</summary>
    virtual void IpcShiftDigit(TBeoIpcMessage& message);

    /// <summary>
    /// VMT +0x3C, 0x42027c4 (name not confirmed in the original): enter own program path as Application of the participant
    /// (0x41ec0f8), then TCustomNode +0x3C.
    /// </summary>
    void ClientOpened() override;

    /// <summary>
    /// VMT +0xA0, 0x4202b58 "Audio": base, then (without length check; rebuild: missing bytes 0) set type 1 or type 2
    /// on the device and report the sound to Video.
    /// </summary>
    void IpcAudio(TBeoIpcMessage& message) override;

    /// <summary>VMT +0xB0, 0x4203c68 "PlayFile": base; from 0x100 bytes on "AutoPlay " + text (up to the first 0).</summary>
    void IpcPlayFile(TBeoIpcMessage& message) override;

    // ---- Status handler ----

    /// <summary>
    /// 0x4202c38 "DeviceStatusChange" (event +0x80 of the ML devices or +0x90 of the PC devices): if the device no longer
    /// runs, close the source; if it runs and the source is closed, the handler always opens it (also on selection at the
    /// master) and reports OnOpen to all. Then report status, video and audio only on change.
    /// </summary>
    void DeviceStatusChange();

    /// <summary>
    /// 0x42033f0 KeyToCommand (debug "COOOOOOOOM2"; key event +0x98 of the PC devices of PcPc and PcTv): key code
    /// as operating command to itself, data {2, own name number, value, 0}.
    /// </summary>
    void KeyToCommand(uint8_t code);

    /// <summary>0x4203854 (name not confirmed in the original): "Sound" (1 byte) to Video.</summary>
    void SoundToVideo(uint8_t value) { SendTo("Video", "Sound", Bytes{value}); }

    /// <summary>VMT +0xB8, 0x42038bc "UpdateVideo": "Open"/"Close" to Video, depending on FVideoMode.</summary>
    void UpdateVideo() override;

    /// <summary>0x4203a38 "ConvertType12ToAudio": audio record from Type12.</summary>
    void ConvertType12ToAudio();

    /// <summary>
    /// Switch type 1 ↔ type 2 (part of 0x4203a38, likewise in TMlTv/TMlSat +0xF4): SoundSw 4 or 1, report audio.
    /// Name not confirmed in the original.
    /// </summary>
    void ToggleAudioType();

    /// <summary>
    /// 0x4203cfc (name not confirmed in the original): set blanking, "PictureBlank" to Video; with duration (≠ −1) and blanked
    /// start the blank timer, otherwise stop it.
    /// </summary>
    void PictureBlank(bool blank, int milliseconds);

    /// <summary>Stop the blank timer (for PcPc/PcTv). Name not confirmed in the original.</summary>
    void StopBlankTimer() { MLsrvApi::Call(&mlsrv_TTimer_set_Enabled, blankTimer, 0); }

    /// <summary>
    /// 0x42040e0 (name not confirmed in the original; +0xF4 of Dvd, Sat, Tv, Vtape, Vtape2): with MixSound = 1 and Type12 = 2
    /// after 1 s sound to Video off and SoundSw 3.
    /// </summary>
    void ApplyMixSound();

private:
    /// <summary>0x42018d8 (name not confirmed in the original): comparison values to "invalid".</summary>
    void ResetStatusCache();

    // IpcOpen/Reactivate: take over Type12 of the device (part of 0x4201950 and 0x4203ef8). Name not confirmed in the original.
    void ApplyType12();

    void StepVideo();

    void KeyIfActive(uint8_t key);

    /// <summary>0x4203dd0 "BlankTimerEvent": picture back on; property "ListenIn" of System = 0 (OnDummy).</summary>
    void BlankTimerEvent();

    /// <summary>
    /// 0x4203ef8 "Reactivate" (second registration; never reachable via IPC because TIpcSource registers "Reactivate" first).
    /// </summary>
    void Reactivate(TBeoIpcMessage& message);

    mlsrv_TMLserverAdmin* admin;
    std::function<void(std::function<void()>)> post;
    mlsrv_TTimer* blankTimer = nullptr;      // +0x310 FBlankTimer
    Bytes statusCache = Bytes(0x120);        // +0x318
    std::array<int, 2> videoCache{};         // +0x438
    std::array<int, 2> audioCache{};         // +0x440
    std::array<int, 2> audioCompare{};       // +0x448 (only +0x448 is written)
    int mixSound = 0;
    int blankInterval = 0;
    bool closeLocked = false;
};

/// <summary>
/// Common device slots of the eleven ML sources (in the original built identically in each class; here as helpers that
/// each class calls in its slots). Rebuild-specific.
/// </summary>
namespace MlDevice {

/// <summary>+0xD4: G+0x66 &amp; 0x7F. Assumption: device missing (SystemConfiguration 2) → 0 instead of access violation.</summary>
int Active(mlsrv_TMLgenericDevice* g);

/// <summary>+0xCC: 0x41d8064 &amp; 0xFF.</summary>
int Type12Bits(mlsrv_TMLgenericDevice* g);

/// <summary>Pos(x): 0xFF → −1.</summary>
inline int Pos(uint8_t value) { return value == 0xFF ? -1 : value; }

/// <summary>+0xE4 SetDeviceActive: 0 → HardStandby(1, 1, 1), otherwise Activate(3).</summary>
void SetActive(mlsrv_TMLserverAdmin* admin, mlsrv_TMLgenericDevice* g, int value);

/// <summary>+0xE8: type a number (0x41d7ff4).</summary>
void Number(mlsrv_TMLserverAdmin* admin, mlsrv_TMLgenericDevice* g, int value);

/// <summary>+0xF4: 0x41d807c SetType12.</summary>
void SetType12(mlsrv_TMLserverAdmin* admin, mlsrv_TMLgenericDevice* g, int mode);

/// <summary>MediaPosition (Cd, Dvd): word G+0x5E, 0xFFFF or 0 → −1.</summary>
inline int Media(uint16_t value) { return value == 0xFFFF || value == 0 ? -1 : value; }

} // namespace MlDevice

} // namespace BeoIpcML
