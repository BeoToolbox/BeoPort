// C++ port of IpcSource.cs.
#pragma once

#include "CustomNode.h"

#include <array>
#include <functional>
#include <string>

namespace BeoIpcML {

class TIpcSource;

/// <summary>Event OnHide (Sender, Data, var value).</summary>
using TIpcSourceHideEvent = std::function<void(TIpcSource& sender, const Bytes& data, int& value)>;

/// <summary>
/// Original: unit IpcSource, class TIpcSource (VMT 0x41efd3c, parent TCustomNode) – participant of type "Source".
/// BeoPlayer selects a source with "Open" and closes it with "Close".
/// </summary>
class TIpcSource : public TCustomNode
{
public:
    // ---- Events ----

    /// <summary>OnPicture (+0x90), OnDisplay (+0x98), OnVideo (+0xA0), OnAudio (+0xA8): (Sender, data).</summary>
    std::function<void(TIpcSource&, const Bytes&)> OnPicture;

    std::function<void(TIpcSource&, const Bytes&)> OnDisplay;

    std::function<void(TIpcSource&, const Bytes&)> OnVideo;

    std::function<void(TIpcSource&, const Bytes&)> OnAudio;

    /// <summary>OnReactivate (+0xB0): (Sender, first dword, data).</summary>
    std::function<void(TIpcSource&, int, const Bytes&)> OnReactivate;

    /// <summary>OnHide (+0xB8).</summary>
    TIpcSourceHideEvent OnHide;

    /// <summary>Control commands (+0xC0 … +0x170): (Sender, d0, d2, d3).</summary>
    using ControlEvent = std::function<void(TIpcSource&, int, int, int)>;

    ControlEvent OnStepUp;

    ControlEvent OnStepDown;

    ControlEvent OnWind;

    ControlEvent OnRewind;

    ControlEvent OnGo;

    ControlEvent OnPlay;

    ControlEvent OnPause;

    ControlEvent OnStop;

    ControlEvent OnDigit;

    ControlEvent OnShiftDigit;

    ControlEvent OnControlYellow;

    ControlEvent OnControlGreen;

    ControlEvent OnControlBlue;

    ControlEvent OnControlRed;

    ControlEvent OnMenu;

    ControlEvent OnExit;

    ControlEvent OnLanguage;

    ControlEvent OnRandom;

    ControlEvent OnRecord;

    ControlEvent OnTrack;

    ControlEvent OnRepeat;

    /// <summary>OnPlayFile (+0x158): (Sender, data).</summary>
    std::function<void(TIpcSource&, const Bytes&)> OnPlayFile;

    /// <summary>OnCommand (+0x160): (Client, message), before the event of the control command.</summary>
    std::function<void(TBeoIpcClient&, TBeoIpcMessage&)> OnCommand;

    /// <summary>VMT +0x34, 0x41f036c: Active = 1.</summary>
    bool IsOpen() override { return Active == 1; }

    // ---- Keys to "SourceControl" ----

    /// <summary>VMT +0x80, 0x41f0bc0: target 0 → "SourceControl".</summary>
    bool SendKeyDeadPress(int target, int a, int b, int c, int d, int e) override
    {
        return TCustomNode::SendKeyDeadPress(KeyTarget(target), a, b, c, d, e);
    }

    /// <summary>VMT +0x84, 0x41f0aa0.</summary>
    bool SendKeyDown(int target, int a, int b, int c, int d, int e) override
    {
        return TCustomNode::SendKeyDown(KeyTarget(target), a, b, c, d, e);
    }

    /// <summary>VMT +0x88, 0x41f0b60.</summary>
    bool SendKeyPress(int target, int a, int b, int c, int d, int e) override
    {
        return TCustomNode::SendKeyPress(KeyTarget(target), a, b, c, d, e);
    }

    /// <summary>VMT +0x8C, 0x41f0b00.</summary>
    bool SendKeyUp(int target, int a, int b, int c, int d, int e) override
    {
        return TCustomNode::SendKeyUp(KeyTarget(target), a, b, c, d, e);
    }

protected:
    /// <summary>
    /// Constructor 0x41efe3c: Open data (−1, 0, 0), version (0, 4, 1), type "Source", commands.
    /// Seam of the rebuild: <paramref name="clientName"/> and the further types (appended to "Source") are set in the
    /// original by the constructors of the derived classes.
    /// </summary>
    TIpcSource(TBeoIpc& ipc, const std::string& clientName, const std::string& clientTypes);

    // ---- Fields ----

    /// <summary>
    /// Data of the property "StatusTag" (original: TBeoTaggedArray +0x178, data +4/length +8; the class does not belong
    /// to this group and is not rebuilt).
    /// </summary>
    Bytes StatusTag;

    /// <summary>Value of the property "Active" (field +0x17C).</summary>
    int Active = 0;

    /// <summary>Data of the last "Open" (field +0x180, 0x19 bytes; without data −1, 0, 0).</summary>
    Bytes OpenData = Bytes(0x19);

    /// <summary>Data of the last "Close" (field +0x19C, 8 bytes; without data −1, 0).</summary>
    Bytes CloseData = Bytes(8);

    /// <summary>Picture (+0x1A4): Contrast, Brightness, Color.</summary>
    std::array<int, 3> Picture{};

    /// <summary>Video (+0x1B0, 8 bytes).</summary>
    std::array<int, 2> Video{};

    /// <summary>Display (+0x1B8): Hidden, Window, Fullscreen.</summary>
    std::array<int, 3> Display{};

    /// <summary>Audio (+0x1C4): Type1, Type2.</summary>
    std::array<int, 2> Audio{};

    /// <summary>
    /// Status (+0x1CC, 0x120 bytes): Position, MediaPosition, Activity, Blanking, Tuning, RecordingSource,
    /// RecordingTarget, Random, Formatted (0x100 bytes text).
    /// </summary>
    Bytes Status = Bytes(0x120);

    // ---- Opening and closing ----

    /// <summary>
    /// VMT +0x44, 0x41f08d8 ("Activate"): event OnOpen or Active := 1; "Active" silently; open → report Picture, Video,
    /// Display, Audio, Status and OnOpen (12 bytes, middle 1) to all. Then reset the Open data.
    /// Assumption: the unset fields of the OnOpen data (original: stack content) are 0.
    /// </summary>
    void DoOpen() override;

    /// <summary>
    /// VMT +0x48, 0x41f09e4 ("Deactivate"): event OnClose or Active := 0; "Active" silently; closed → OnClose
    /// (4 bytes = 1) to all.
    /// </summary>
    void DoClose() override;

    /// <summary>
    /// VMT +0x54, 0x41f0c20 "Open": remember the Open data. Already open → event OnOpen, without call OnOpen
    /// {_, 1, _} to the sender. Otherwise base (DoOpen); if the source stays closed, OnOpen {_, 0, _} to the sender.
    /// Finally result (12 bytes) for synchronous calls. Assumption: unset fields 0.
    /// </summary>
    void IpcOpen(TBeoIpcMessage& message) override;

    /// <summary>
    /// VMT +0x58, 0x41f0d44 "Close": remember the Close data. Already closed → event OnClose, without call OnClose (4 bytes,
    /// 1 = closed) to the sender. Otherwise base (DoClose); if the source is still running, OnClose 0 to the sender. Finally
    /// result (4 bytes).
    /// </summary>
    void IpcClose(TBeoIpcMessage& message) override;

    // ---- Commands ----

    /// <summary>VMT +0x90, 0x41f0e58 "Hide": data ≥ 8 → event; without call OnHide (4 bytes) to the sender, otherwise result.</summary>
    virtual void IpcHide(TBeoIpcMessage& message);

    /// <summary>VMT +0x94, 0x41f0f20 "Picture": 12 bytes → event; result Picture.</summary>
    virtual void IpcPicture(TBeoIpcMessage& message);

    /// <summary>VMT +0x98, 0x41f0ee0 "Display": 12 bytes → event; result Display.</summary>
    virtual void IpcDisplay(TBeoIpcMessage& message);

    /// <summary>VMT +0x9C, 0x41f0f60 "Video": 8 bytes → event; result Video.</summary>
    virtual void IpcVideo(TBeoIpcMessage& message);

    /// <summary>VMT +0xA0, 0x41f0fa0 "Audio": 8 bytes → event; result Audio.</summary>
    virtual void IpcAudio(TBeoIpcMessage& message);

    /// <summary>VMT +0xA4, 0x41f0fe0 "Reactivate": 0x1D bytes → event (first dword, data). No reply.</summary>
    virtual void IpcReactivate(TBeoIpcMessage& message);

    /// <summary>
    /// VMT +0xA8, 0x41f100c: control command (16 bytes: d0 sender, d1 target, d2 extra, d3). Log, OnCommand, then the
    /// event for the command name with (d0, d2, d3). No reply. "ShiftDigit" is evaluated but is not registered.
    /// </summary>
    virtual void IpcControl(TBeoIpcMessage& message);

    /// <summary>VMT +0xAC, 0x41f17f0 "DebugLowSpeed": log only.</summary>
    virtual void IpcDebugLowSpeed(TBeoIpcMessage& message);

    /// <summary>VMT +0xB0, 0x41f1884 "PlayFile": data ≥ 0x100 → event.</summary>
    virtual void IpcPlayFile(TBeoIpcMessage& message);

    // ---- Report properties ----

    /// <summary>VMT +0xB4, 0x41f0528: set "Picture" (12 bytes) and OnPicture to all.</summary>
    virtual void UpdatePicture() { SetPropNotify("Picture", Ints(Picture), "OnPicture"); }

    /// <summary>VMT +0xB8, 0x41f0830: "Video" (8 bytes), OnVideo.</summary>
    virtual void UpdateVideo() { SetPropNotify("Video", Ints(Video), "OnVideo"); }

    /// <summary>VMT +0xBC, 0x41f043c: "Display" (12 bytes), OnDisplay.</summary>
    virtual void UpdateDisplay() { SetPropNotify("Display", Ints(Display), "OnDisplay"); }

    /// <summary>VMT +0xC0, 0x41f0378: "Audio" (8 bytes), OnAudio.</summary>
    virtual void UpdateAudio() { SetPropNotify("Audio", Ints(Audio), "OnAudio"); }

    /// <summary>VMT +0xC4, 0x41f0684 "UpdateStatus": "Status" (0x120 bytes), OnStatus.</summary>
    virtual void UpdateStatus() { SetPropNotify("Status", Status, "OnStatus"); }

    /// <summary>VMT +0xC8, 0x41f0614: "StatusTag", OnStatusTag.</summary>
    virtual void UpdateStatusTag() { SetPropNotify("StatusTag", StatusTag, "OnStatusTag"); }

private:
    // Target 0 → name number of "SourceControl" (only when attached).
    int KeyTarget(int target) { return IsAttached() && target == 0 ? Ipc().NameId("SourceControl") : target; }
};

} // namespace BeoIpcML
