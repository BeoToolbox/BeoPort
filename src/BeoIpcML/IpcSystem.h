// C++ port of IpcSystem.cs.
#pragma once

#include "CustomNode.h"

#include <array>
#include <cstdint>
#include <functional>

namespace BeoIpcML {

/// <summary>
/// Original: unit IpcSystem, class TIpcSystem (VMT 0x41f1dcc, parent TCustomNode) – participant "System" of type
/// "System".
/// </summary>
class TIpcSystem : public TCustomNode
{
public:
    // ---- Events ----

    /// <summary>OnBeforeOpen (+0x90), OnBeforeClose (+0x98): (Sender, data, reply buffer).</summary>
    std::function<void(TIpcSystem&, const Bytes&, Bytes&)> OnBeforeOpen;

    std::function<void(TIpcSystem&, const Bytes&, Bytes&)> OnBeforeClose;

    /// <summary>OnAllStandby (+0xA0).</summary>
    std::function<void(TIpcSystem&)> OnAllStandby;

    /// <summary>OnSound (+0xA8), OnTimer (+0xB0), OnOption (+0xB8): (Sender, data).</summary>
    std::function<void(TIpcSystem&, const Bytes&)> OnSound;

    std::function<void(TIpcSystem&, const Bytes&)> OnTimer;

    std::function<void(TIpcSystem&, const Bytes&)> OnOption;

    /// <summary>Sound commands (+0xC0 … +0x120): (Sender, d0, d1).</summary>
    std::function<void(TIpcSystem&, int, int)> OnVolumeUp;

    std::function<void(TIpcSystem&, int, int)> OnVolumeDown;

    std::function<void(TIpcSystem&, int, int)> OnBassUp;

    std::function<void(TIpcSystem&, int, int)> OnBassDown;

    std::function<void(TIpcSystem&, int, int)> OnTrebleUp;

    std::function<void(TIpcSystem&, int, int)> OnTrebelDown;

    std::function<void(TIpcSystem&, int, int)> OnBalanceLeft;

    std::function<void(TIpcSystem&, int, int)> OnBalanceRight;

    std::function<void(TIpcSystem&, int, int)> OnLoudness;

    std::function<void(TIpcSystem&, int, int)> OnMuteSpeaker;

    std::function<void(TIpcSystem&, int, int)> OnMuteHeadphone;

    std::function<void(TIpcSystem&, int, int)> OnSaveSound;

    std::function<void(TIpcSystem&, int, int)> OnRestoreSound;

    /// <summary>VMT +0x34, 0x41f22cc.</summary>
    bool IsOpen() override { return open; }

    /// <summary>
    /// VMT +0xC8, 0x41f3218: received Master Link telegram to all of type "DebugMasterLink" (open and counter ≠ 0):
    /// [0] = <paramref name="value"/>, [4] = length, from 8 the bytes.
    /// </summary>
    virtual void DebugMasterLinkReceived(uint8_t value, const Bytes& telegram);

protected:
    /// <summary>Constructor 0x41f1ecc: version (0, 4, 1), name and type "System", commands. Further fields are set by TSystem.</summary>
    explicit TIpcSystem(TBeoIpc& ipc);

    /// <summary>Option (+0x12C, 9 dwords; [0] = −1 means invalid, then it is not reported).</summary>
    std::array<int, 9>& Option() { return option; }

    /// <summary>Sound (+0x150, 9 Dwords: Volume, Bass, Treble, Balance, Loudness, Speaker, Headphone, …).</summary>
    std::array<int, 9>& Sound() { return sound; }

    /// <summary>Timer (+0x174).</summary>
    int Timer() const { return timer; }
    void SetTimer(int value) { timer = value; }

    /// <summary>DebugMasterLink EnableCount (+0x178).</summary>
    int DebugMasterLinkCount() const { return debugMasterLinkCount; }
    void SetDebugMasterLinkCount(int value) { debugMasterLinkCount = value; }

    /// <summary>VMT +0x3C, 0x41f28f4: base (version, OnCreate), then open.</summary>
    void ClientOpened() override;

    /// <summary>VMT +0x44, 0x41f2908: report Option, Sound, Timer, DebugMasterLink; open; base (Active = 1, OnOpen to all).</summary>
    void DoOpen() override;

    /// <summary>VMT +0x48, 0x41f2944: closed; base (Active = 0, OnClose to all).</summary>
    void DoClose() override;

    // ---- Commands ----

    /// <summary>
    /// VMT +0x90, 0x41f2954 "BeforeOpen": data ≥ 0x1D → reply buffer 0x24 bytes with 1 at +0x1D, event,
    /// OnBeforeOpen (0x21 bytes) to all and as result. Assumption: bytes 0..0x1C (original: stack content) are 0.
    /// </summary>
    virtual void IpcBeforeOpen(TBeoIpcMessage& message);

    /// <summary>
    /// VMT +0x94, 0x41f2a00 "BeforeClose": data ≥ 12 → reply buffer 0x10 bytes with 1 at +0xC, event,
    /// OnBeforeClose to all and as result. Assumption: bytes 0..0xB are 0.
    /// </summary>
    virtual void IpcBeforeClose(TBeoIpcMessage& message);

    /// <summary>VMT +0x98, 0x41f2aac "AllStandby": event, then "Close" without data to all participants of type "Source".</summary>
    virtual void IpcAllStandby(TBeoIpcMessage& message);

    /// <summary>VMT +0x9C, 0x41f2b44 "Timer": data ≥ 4 → event; result Timer.</summary>
    virtual void IpcTimer(TBeoIpcMessage& message);

    /// <summary>VMT +0xA0, 0x41f2b84 "Option": data ≥ 0x24 → event; result Option.</summary>
    virtual void IpcOption(TBeoIpcMessage& message);

    /// <summary>VMT +0xA4, 0x41f2bc4 "Sound": data ≥ 0x24 → event; result Sound.</summary>
    virtual void IpcSound(TBeoIpcMessage& message);

    /// <summary>
    /// VMT +0xA8, 0x41f2c04: sound command (data ≥ 8: d0 sender, d1 extra). Log, then the event for the command name.
    /// No reply.
    /// </summary>
    virtual void IpcSoundControl(TBeoIpcMessage& message);

    /// <summary>VMT +0xAC, 0x41f30cc "DebugMasterLinkReceive": d0 = 1 → counter +1, otherwise −1; report.</summary>
    virtual void IpcDebugMasterLinkReceive(TBeoIpcMessage& message);

    /// <summary>VMT +0xB0, 0x41f30f8 "DebugMasterLinkTransmit": log only (telegram from +0xC).</summary>
    virtual void IpcDebugMasterLinkTransmit(TBeoIpcMessage& message);

    // ---- Report properties ----

    /// <summary>
    /// VMT +0xB4, 0x41f244c "UpdateOption": Option[0] = −1 → do not report (data invalid), otherwise set "Option" and
    /// OnOption to all.
    /// </summary>
    virtual void UpdateOption();

    /// <summary>VMT +0xB8, 0x41f2644 "UpdateSound": set "Sound", OnSound to all.</summary>
    virtual void UpdateSound() { SetPropNotify("Sound", Ints(sound), "OnSound"); }

    /// <summary>VMT +0xBC, 0x41f2798: set "Sound", OnSoundReset to all.</summary>
    virtual void UpdateSoundReset() { SetPropNotify("Sound", Ints(sound), "OnSoundReset"); }

    /// <summary>VMT +0xC0, 0x41f22d4: "Timer", OnTimer.</summary>
    virtual void UpdateTimer() { SetPropNotify("Timer", Ints({timer}), "OnTimer"); }

    /// <summary>VMT +0xC4, 0x41f2380: "DebugMasterLink", OnDebugMasterLink.</summary>
    virtual void UpdateDebugMasterLink() { SetPropNotify("DebugMasterLink", Ints({debugMasterLinkCount}), "OnDebugMasterLink"); }

private:
    /// <summary>Field +0x128: system open.</summary>
    bool open = false;

    std::array<int, 9> option{};    // +0x12C
    std::array<int, 9> sound{};     // +0x150
    int timer = 0;                  // +0x174
    int debugMasterLinkCount = 0;   // +0x178
};

} // namespace BeoIpcML
