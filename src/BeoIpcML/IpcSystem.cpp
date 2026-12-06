// C++ port of IpcSystem.cs.
#include "IpcSystem.h"

#include <algorithm>
#include <format>
#include <string>
#include <utility>

namespace BeoIpcML {

TIpcSystem::TIpcSystem(TBeoIpc& ipc)
    : TCustomNode(ipc)
{
    SetVersion(0, 4, 1);
    Client().SetClientName("System");
    Client().SetClientTypes("System");
    AddCommand("BeforeOpen", [this](TBeoIpcMessage& m) { IpcBeforeOpen(m); });
    AddCommand("BeforeClose", [this](TBeoIpcMessage& m) { IpcBeforeClose(m); });
    AddCommand("AllStandby", [this](TBeoIpcMessage& m) { IpcAllStandby(m); });
    AddCommand("Timer", [this](TBeoIpcMessage& m) { IpcTimer(m); });
    AddCommand("Option", [this](TBeoIpcMessage& m) { IpcOption(m); });
    AddCommand("Sound", [this](TBeoIpcMessage& m) { IpcSound(m); });
    // "TrebelDown" (sic) as in the original.
    for (const auto name : {"VolumeDown", "VolumeUp", "BassDown", "BassUp", "TrebelDown", "TrebleUp", "BalanceLeft", "BalanceRight",
             "Loudness", "MuteSpeaker", "MuteHeadphone", "SaveSound", "RestoreSound"})
        AddCommand(name, [this](TBeoIpcMessage& m) { IpcSoundControl(m); });
    AddCommand("DebugMasterLinkReceive", [this](TBeoIpcMessage& m) { IpcDebugMasterLinkReceive(m); });
    AddCommand("DebugMasterLinkTransmit", [this](TBeoIpcMessage& m) { IpcDebugMasterLinkTransmit(m); });
}

void TIpcSystem::ClientOpened()
{
    TCustomNode::ClientOpened();
    OpenNode();
}

void TIpcSystem::DoOpen()
{
    UpdateOption();
    UpdateSound();
    UpdateTimer();
    UpdateDebugMasterLink();
    open = true;
    TCustomNode::DoOpen();
}

void TIpcSystem::DoClose()
{
    open = false;
    TCustomNode::DoClose();
}

void TIpcSystem::IpcBeforeOpen(TBeoIpcMessage& message)
{
    Log(message);
    if (message.Data().size() < 0x1D)
        return;
    Log("BeforeOpen");
    Bytes reply(0x24);
    DotNet::TryWriteBytes(reply, 0x1D, 1);
    if (OnBeforeOpen)
        OnBeforeOpen(*this, message.Data(), reply);
    Notify("OnBeforeOpen", Bytes(reply.begin(), reply.begin() + 0x21));
    Result(message, Bytes(reply.begin(), reply.begin() + 0x21));
}

void TIpcSystem::IpcBeforeClose(TBeoIpcMessage& message)
{
    Log(message);
    if (message.Data().size() < 12)
        return;
    Log("BeforeClose");
    Bytes reply(0x10);
    DotNet::TryWriteBytes(reply, 0xC, 1);
    if (OnBeforeClose)
        OnBeforeClose(*this, message.Data(), reply);
    Notify("OnBeforeClose", reply);
    Result(message, reply);
}

void TIpcSystem::IpcAllStandby(TBeoIpcMessage& message)
{
    Log(message);
    Log("AllStandby");
    if (OnAllStandby)
        OnAllStandby(*this);
    Client().SendAll({Ipc().NameId("Source")}, Ipc().NameId("Close"), {});
}

void TIpcSystem::IpcTimer(TBeoIpcMessage& message)
{
    Log(message);
    if (message.Data().size() < 4)
        return;
    if (OnTimer)
        OnTimer(*this, message.Data());
    Result(message, Ints({timer}));
}

void TIpcSystem::IpcOption(TBeoIpcMessage& message)
{
    Log(message);
    if (message.Data().size() < 0x24)
        return;
    if (OnOption)
        OnOption(*this, message.Data());
    Result(message, Ints(option));
}

void TIpcSystem::IpcSound(TBeoIpcMessage& message)
{
    Log(message);
    if (message.Data().size() < 0x24)
        return;
    if (OnSound)
        OnSound(*this, message.Data());
    Result(message, Ints(sound));
}

void TIpcSystem::IpcSoundControl(TBeoIpcMessage& message)
{
    Log(message);
    if (message.Data().size() < 8)
        return;
    const auto d0 = DotNet::ToInt32(message.Data(), 0);
    const auto d1 = DotNet::ToInt32(message.Data(), 4);
    LogFmt("{0}\n  Sender: {1}; Extra: {2}", Ipc().IdToName(message.Name()), d0, d1);
    std::function<void(TIpcSystem&, int, int)>* handler = nullptr;
    const std::pair<const char*, std::function<void(TIpcSystem&, int, int)>*> handlers[] = {{"VolumeUp", &OnVolumeUp},
        {"VolumeDown", &OnVolumeDown}, {"BassUp", &OnBassUp}, {"BassDown", &OnBassDown}, {"TrebleUp", &OnTrebleUp},
        {"TrebelDown", &OnTrebelDown}, {"BalanceLeft", &OnBalanceLeft}, {"BalanceRight", &OnBalanceRight}, {"Loudness", &OnLoudness},
        {"MuteSpeaker", &OnMuteSpeaker}, {"MuteHeadphone", &OnMuteHeadphone}, {"SaveSound", &OnSaveSound},
        {"RestoreSound", &OnRestoreSound}};
    for (const auto& [name, candidate] : handlers)
    {
        if (message.Name() == Ipc().NameId(name))
        {
            handler = candidate;
            break;
        }
    }
    if (handler != nullptr && *handler)
        (*handler)(*this, d0, d1);
}

void TIpcSystem::IpcDebugMasterLinkReceive(TBeoIpcMessage& message)
{
    Log(message);
    if (message.Data().size() < 4)
        return;
    if (DotNet::ToInt32(message.Data(), 0) == 1)
        debugMasterLinkCount++;
    else
        debugMasterLinkCount--;
    UpdateDebugMasterLink();
}

void TIpcSystem::IpcDebugMasterLinkTransmit(TBeoIpcMessage& message)
{
    Log(message);
    const auto& d = message.Data();
    if (d.size() < 0x0D)
        return;
    std::string telegram;
    for (size_t i = 0xC; i < d.size(); i++)
        telegram += std::format(" ${:x}", d[i]);
    LogFmt("MasterLinkTransmit\n  ToML: {0}; ToPC: {1}; Size: {2}; Telegram:{3}", DotNet::ToInt32(d, 0), DotNet::ToInt32(d, 4),
        DotNet::ToInt32(d, 8), telegram);
}

void TIpcSystem::UpdateOption()
{
    Log("UpdateOption");
    std::string text;
    for (size_t i = 0; i < option.size(); i++)
        text += (i > 0 ? ", " : "") + std::to_string(option[i]);
    if (option[0] == -1)
    {
        DotNet::ConsoleWriteLine("UpdateOption: We are NOT sending IpcOnOption - data is NOT valid: " + text);
        return;
    }
    SetPropNotify("Option", Ints(option), "OnOption");
    DotNet::ConsoleWriteLine("UpdateOption: We ARE sending IpcOnOption - data IS valid: " + text);
}

void TIpcSystem::DebugMasterLinkReceived(uint8_t value, const Bytes& telegram)
{
    if (!IsOpen() || debugMasterLinkCount == 0)
        return;
    Bytes buffer(telegram.size() + 9);
    buffer[0] = value;
    DotNet::TryWriteBytes(buffer, 4, static_cast<int32_t>(telegram.size()));
    std::copy(telegram.begin(), telegram.end(), buffer.begin() + 8);
    Client().SendAll({Ipc().NameId("DebugMasterLink")}, Ipc().NameId("OnDebugMasterLinkReceive"), buffer);
}

} // namespace BeoIpcML
