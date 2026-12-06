// C++ port of IpcSource.cs.
#include "IpcSource.h"

#include <algorithm>
#include <utility>
#include <vector>

namespace BeoIpcML {

TIpcSource::TIpcSource(TBeoIpc& ipc, const std::string& clientName, const std::string& clientTypes) : TCustomNode(ipc)
{
    DotNet::TryWriteBytes(OpenData, 0, -1);
    SetVersion(0, 4, 1);
    Client().SetClientTypes("Source" + clientTypes);
    Client().SetClientName(clientName);
    AddCommand("Picture", [this](TBeoIpcMessage& m) { IpcPicture(m); });
    AddCommand("Display", [this](TBeoIpcMessage& m) { IpcDisplay(m); });
    AddCommand("Video", [this](TBeoIpcMessage& m) { IpcVideo(m); });
    AddCommand("Audio", [this](TBeoIpcMessage& m) { IpcAudio(m); });
    AddCommand("Reactivate", [this](TBeoIpcMessage& m) { IpcReactivate(m); });
    AddCommand("Hide", [this](TBeoIpcMessage& m) { IpcHide(m); });
    for (const auto* name : {"StepUp", "StepDown", "Wind", "Rewind", "Go", "Play", "Pause", "Stop", "Digit", "ControlYellow",
             "ControlGreen", "ControlBlue", "ControlRed", "Track", "Repeat", "Menu", "Exit", "Language", "Random", "Repeat",
             "Record"})
        AddCommand(name, [this](TBeoIpcMessage& m) { IpcControl(m); });
    AddCommand("PlayFile", [this](TBeoIpcMessage& m) { IpcPlayFile(m); });
    AddCommand("DebugLowSpeed", [this](TBeoIpcMessage& m) { IpcDebugLowSpeed(m); });
}

void TIpcSource::DoOpen()
{
    Log("Activate");
    if (OnOpen)
        OnOpen(*this);
    else
        Active = 1;
    SetPropQuiet(Client().Id(), Ipc().NameId("Active"), Ints({Active}));
    if (Active == 1)
    {
        UpdatePicture();
        UpdateVideo();
        UpdateDisplay();
        UpdateAudio();
        UpdateStatus();
        Client().Send(0, Ipc().NameId("OnOpen"), Ints({0, 1, 0}));
    }
    std::fill(OpenData.begin(), OpenData.end(), uint8_t{0});
    DotNet::TryWriteBytes(OpenData, 0, -1);
}

void TIpcSource::DoClose()
{
    Log("Deactivate");
    if (OnClose)
        OnClose(*this);
    else
        Active = 0;
    SetPropQuiet(Client().Id(), Ipc().NameId("Active"), Ints({Active}));
    if (Active == 0)
        Client().Send(0, Ipc().NameId("OnClose"), Ints({1}));
}

void TIpcSource::IpcOpen(TBeoIpcMessage& message)
{
    Log(message);
    if (message.Data().size() >= 0x19)
    {
        std::copy_n(message.Data().begin(), 0x19, OpenData.begin());
    }
    else
    {
        std::fill(OpenData.begin(), OpenData.end(), uint8_t{0});
        DotNet::TryWriteBytes(OpenData, 0, -1);
    }

    int r;
    if (IsOpen())
    {
        if (OnOpen)
            OnOpen(*this);
        r = IsOpen() ? 1 : 0;
        if (TBeoIpcClient::IsNotCall(message))
            Reply(message, "OnOpen", Ints({0, r, 0}));
    }
    else
    {
        TCustomNode::IpcOpen(message);
        if (IsOpen())
        {
            r = 1;
        }
        else
        {
            r = 0;
            if (TBeoIpcClient::IsNotCall(message))
                Reply(message, "OnOpen", Ints({0, 0, 0}));
        }
    }
    Result(message, Ints({0, r, 0}));
}

void TIpcSource::IpcClose(TBeoIpcMessage& message)
{
    Log(message);
    if (message.Data().size() >= 8)
    {
        std::copy_n(message.Data().begin(), 8, CloseData.begin());
    }
    else
    {
        std::fill(CloseData.begin(), CloseData.end(), uint8_t{0});
        DotNet::TryWriteBytes(CloseData, 0, -1);
    }

    int r;
    if (!IsOpen())
    {
        if (OnClose)
            OnClose(*this);
        r = IsOpen() ? 0 : 1;
        if (TBeoIpcClient::IsNotCall(message))
            Reply(message, "OnClose", Ints({r}));
    }
    else
    {
        TCustomNode::IpcClose(message);
        if (!IsOpen())
        {
            r = 1;
        }
        else
        {
            r = 0;
            if (TBeoIpcClient::IsNotCall(message))
                Reply(message, "OnClose", Ints({0}));
        }
    }
    Result(message, Ints({r}));
}

void TIpcSource::IpcHide(TBeoIpcMessage& message)
{
    Log(message);
    if (message.Data().size() < 8)
        return;
    auto value = 0;
    if (OnHide)
        OnHide(*this, message.Data(), value);
    if (TBeoIpcClient::IsNotCall(message))
        Reply(message, "OnHide", Ints({value}));
    else
        Result(message, Ints({value}));
}

void TIpcSource::IpcPicture(TBeoIpcMessage& message)
{
    Log(message);
    if (message.Data().size() != 12)
        return;
    if (OnPicture)
        OnPicture(*this, message.Data());
    Result(message, Ints(Picture));
}

void TIpcSource::IpcDisplay(TBeoIpcMessage& message)
{
    Log(message);
    if (message.Data().size() != 12)
        return;
    if (OnDisplay)
        OnDisplay(*this, message.Data());
    Result(message, Ints(Display));
}

void TIpcSource::IpcVideo(TBeoIpcMessage& message)
{
    Log(message);
    if (message.Data().size() != 8)
        return;
    if (OnVideo)
        OnVideo(*this, message.Data());
    Result(message, Ints(Video));
}

void TIpcSource::IpcAudio(TBeoIpcMessage& message)
{
    Log(message);
    if (message.Data().size() != 8)
        return;
    if (OnAudio)
        OnAudio(*this, message.Data());
    Result(message, Ints(Audio));
}

void TIpcSource::IpcReactivate(TBeoIpcMessage& message)
{
    Log(message);
    if (message.Data().size() == 0x1D && OnReactivate)
        OnReactivate(*this, DotNet::ToInt32(message.Data(), 0), message.Data());
}

void TIpcSource::IpcControl(TBeoIpcMessage& message)
{
    Log(message);
    if (message.Data().size() != 0x10)
        return;
    const auto d0 = DotNet::ToInt32(message.Data(), 0);
    const auto d1 = DotNet::ToInt32(message.Data(), 4);
    const auto d2 = DotNet::ToInt32(message.Data(), 8);
    const auto d3 = DotNet::ToInt32(message.Data(), 12);
    LogFmt("{0}\n  Sender: {1}; Target: {2}; Extra: {3}", Ipc().IdToName(message.Name()), d0, d1, d2);
    if (OnCommand)
        OnCommand(Client(), message);
    const ControlEvent* handler = nullptr;
    const std::pair<const char*, const ControlEvent*> candidates[] = {{"StepUp", &OnStepUp}, {"StepDown", &OnStepDown},
        {"Wind", &OnWind}, {"Rewind", &OnRewind}, {"Go", &OnGo}, {"Play", &OnPlay}, {"Pause", &OnPause}, {"Stop", &OnStop},
        {"Digit", &OnDigit}, {"ShiftDigit", &OnShiftDigit}, {"ControlYellow", &OnControlYellow},
        {"ControlGreen", &OnControlGreen}, {"ControlBlue", &OnControlBlue}, {"ControlRed", &OnControlRed}, {"Menu", &OnMenu},
        {"Exit", &OnExit}, {"Language", &OnLanguage}, {"Random", &OnRandom}, {"Record", &OnRecord}, {"Track", &OnTrack},
        {"Repeat", &OnRepeat}};
    for (const auto& [name, candidate] : candidates)
    {
        if (message.Name() == Ipc().NameId(name))
        {
            handler = candidate;
            break;
        }
    }
    if (handler != nullptr && *handler)
        (*handler)(*this, d0, d2, d3);
}

void TIpcSource::IpcDebugLowSpeed(TBeoIpcMessage& message)
{
    Log(message);
    if (message.Data().size() != 0x10)
        return;
    LogFmt("DebugLowSpeed\n  Sender: {0}; Target: {1}; Extra: {2}; Key: {3}", DotNet::ToInt32(message.Data(), 0),
        DotNet::ToInt32(message.Data(), 4), DotNet::ToInt32(message.Data(), 8), DotNet::ToInt32(message.Data(), 12));
}

void TIpcSource::IpcPlayFile(TBeoIpcMessage& message)
{
    Log(message);
    if (message.Data().size() >= 0x100 && OnPlayFile)
        OnPlayFile(*this, message.Data());
}

} // namespace BeoIpcML
