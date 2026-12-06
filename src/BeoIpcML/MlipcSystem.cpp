// C++ port of MlipcSystem.cs.
#include "MlipcSystem.h"

#include "Beoutils.h"
#include "MlSourceProxy.h"
#include "PcNetMusicProxy.h"
#include "PcNetRadioProxy.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <optional>
#include <tuple>
#include <utility>

namespace BeoIpcML {

TSystem::TSystem(TBeoIpc& ipc, mlsrv_TMLserverAdmin* admin, std::function<void(std::function<void()>)> post,
    std::function<void()> applicationTerminate, TMlSourceProxy* pcCdProxy, TPcNetMusicProxy* nMusicProxy,
    TPcNetRadioProxy* nRadioProxy, TMlSourceProxy* navigatorProxy)
    : TIpcSystem(ipc), admin(admin), post(std::move(post)), applicationTerminate(std::move(applicationTerminate)), pcCdProxy(pcCdProxy),
      nRadioProxy(nRadioProxy), nMusicProxy(nMusicProxy), navigatorProxy(navigatorProxy)
{
    soundSent.fill(0);
    Option()[0] = -1;
    flashRetryCountMax = 2;
    flashStartAddress = 0x8000;
    flashStartAddress = Beoutils::RegReadInteger(HKEY_CURRENT_USER, Beoutils::BeolinkPC, "FlashStartAddress", 0x8000);
    flashRetryCountMax = Beoutils::RegReadInteger(HKEY_CURRENT_USER, Beoutils::BeolinkPC, "FlashRetryCountMax", 2);
    SetVersion(0, 4, 1);
    AddCommand("OnGUI", [this](TBeoIpcMessage& m) { OnGUI(m); });
    AddCommand("LastVolume", [this](TBeoIpcMessage& m) { LastVolume(m); });
    AddCommand("VolumeDn", [this](TBeoIpcMessage& m) { VolumeDn(m); });
    AddCommand("VolumeUp", [this](TBeoIpcMessage& m) { VolumeUp(m); }); // dead: TIpcSystem registers "VolumeUp" before
    AddCommand("VolumeChange", [this](TBeoIpcMessage& m) { VolumeChange(m); });
    AddCommand("TrebleChange", [this](TBeoIpcMessage& m) { TrebleChange(m); });
    AddCommand("BassChange", [this](TBeoIpcMessage& m) { BassChange(m); });
    AddCommand("BalanceChange", [this](TBeoIpcMessage& m) { BalanceChange(m); });
    AddCommand("LoudnessChange", [this](TBeoIpcMessage& m) { LoudnessChange(m); });
    AddCommand("PcTvDistributing", [this](TBeoIpcMessage& m) { PcTvDistributing(m); });
    AddCommand("PrepareForFlash", [this](TBeoIpcMessage& m) { PrepareForFlash(m); });
    AddCommand("RunFlash", [this](TBeoIpcMessage& m) { RunFlash(m); });
    AddCommand("ActivateNewFlash", [this](TBeoIpcMessage& m) { ActivateNewFlash(m); });
    AddCommand("AMExist", [this](TBeoIpcMessage& m) { AMExist(m); });
    AddCommand("ShutDown", [this](TBeoIpcMessage& m) { IpcShutDown(m); });
    AddCommand("IpcOpenBlockedFromConfig", [this](TBeoIpcMessage& m) { IpcOpenBlockedFromConfig(m); });
    AddCommand("AudioVideoSourceSystemStatus", [this](TBeoIpcMessage& m) { AudioVideoSourceSystemStatus(m); });
    AddCommand("OnScreenTerminate", [this](TBeoIpcMessage& m) { OnScreenTerminate(m); });
    AddCommand("RequestOnScreenCapabilities", [this](TBeoIpcMessage& m) { RequestOnScreenCapabilities(m); });
    AddCommand("OnScreenConfigUpdated", [this](TBeoIpcMessage& m) { OnScreenConfigUpdated(m); });
    AddCommand("OnSpeakerMode", [this](TBeoIpcMessage& m) { OnSpeakerMode(m); });
    AddCommand("SystemAudioSettingsChanged", [this](TBeoIpcMessage& m) { SystemAudioSettingsChanged(m); });
    AddCommand("DeBlank", [this](TBeoIpcMessage& m) { DeBlank(m); });
    AddCommand("DrPanic", [this](TBeoIpcMessage& m) { DrPanic(m); });
    Beoutils::DWriteLn("Create");
    created = true;
    openBlockedFromConfig = false;
    mixSound = Beoutils::RegReadInteger(HKEY_CURRENT_USER, Beoutils::BeolinkPC, "MixSound", 0);
    if (MLsrvApi::Call(&mlsrv_TMLsystem_IsConf1or6WithoutOptionsProgramming, MLsrvApi::Call(&mlsrv_TMLserverAdmin_get_MLsystem, admin)) && mixSound == 1)
        Beoutils::RegWriteInteger(HKEY_CURRENT_USER, Beoutils::BeolinkPC, "MixSound", 0); // field stays 1 (original)

    // Wire up events (original: method pointers with Data = Self).
    MLsrvApi::Call(&mlsrv_TMLserverAdmin_OnSubStateChange, // Admin +0xd0
        admin, [](void* context, mlsrv_Object*) {
            MLsrvApi::Callback([&] {
                auto self = static_cast<TSystem*>(context);
                self->post([self] { self->DeviceAdminStatusChange(); });
            });
        },
        this);
    MLsrvApi::Call(&mlsrv_TMLserverAdmin_OnStandby, // Admin +0xd8
        admin, [](void* context, mlsrv_Object*) {
            MLsrvApi::Callback([&] {
                auto self = static_cast<TSystem*>(context);
                self->post([self] { self->DeviceAdminRealStandbyDone(); });
            });
        },
        this);
    const auto postOffice = MLsrvApi::Call(&mlsrv_TMLserverAdmin_get_PostOffice, admin);
    MLsrvApi::Call(&mlsrv_THWpostOffice_OnWarning, // +0x98
        postOffice, [](void* context, mlsrv_Object*, int32_t code, const char* text) {
            MLsrvApi::Callback([&] {
                auto self = static_cast<TSystem*>(context);
                self->post([self, code, text = std::string(text != nullptr ? text : "")] { self->PostOfficeStatusWarning(code, text); });
            });
        },
        this);
    const auto central = MLsrvApi::Call(&mlsrv_TMLserverAdmin_get_CentralSources, admin);
    MLsrvApi::Call(&mlsrv_TMLcentralSources_OnActiveSourceChange, // +0x58
        central, [](void* context, mlsrv_Object*, uint8_t) {
            MLsrvApi::Callback([&] {
                auto self = static_cast<TSystem*>(context);
                self->post([self] { self->DeviceSourcesStatusChange(); });
            });
        },
        this);
    MLsrvApi::Call(&mlsrv_TMLcentralSources_OnReselected, // +0x80
        central, [](void* context, mlsrv_Object* device) {
            MLsrvApi::Callback([&] {
                auto self = static_cast<TSystem*>(context);
                self->post([self, device] { self->DeviceReactivation(reinterpret_cast<mlsrv_TMLgenericDevice*>(device)); });
            });
        },
        this);
    MLsrvApi::Call(&mlsrv_TMLcentralSources_OnNetSourceReplaced, // +0xa0
        central, [](void* context, mlsrv_Object*, uint8_t source) {
            MLsrvApi::Callback([&] {
                auto self = static_cast<TSystem*>(context);
                self->post([self, source] { self->NMusicFollow(source); });
            });
        },
        this);
    const auto pcs = MLsrvApi::Call(&mlsrv_TMLserverAdmin_get_PCsources, admin);
    MLsrvApi::Call(&mlsrv_TPCsources_OnReselect, // +0x68 → 0x4209b50
        pcs, [](void* context, mlsrv_TPCgenericDevice* device) {
            MLsrvApi::Callback([&] {
                auto self = static_cast<TSystem*>(context);
                self->post([self, device] { self->PCDeviceReactivation(device, 1); });
            });
        },
        this);
    MLsrvApi::Call(&mlsrv_TPCsources_OnReactivateFromML, // +0x70 → 0x4209b48
        pcs, [](void* context, mlsrv_TPCgenericDevice* device) {
            MLsrvApi::Callback([&] {
                auto self = static_cast<TSystem*>(context);
                self->post([self, device] { self->PCDeviceReactivation(device, 0); });
            });
        },
        this);
    const auto audio = MLsrvApi::Call(&mlsrv_TMLserverAdmin_get_BOaudio, admin);
    MLsrvApi::Call(&mlsrv_TBOaudio_OnSpeakerMute, // +0x40
        audio, [](void* context, mlsrv_Object*, int mute) {
            MLsrvApi::Callback([&] {
                auto self = static_cast<TSystem*>(context);
                self->post([self, mute] { self->DeviceAudioMuteChange(mute != 0); });
            });
        },
        this);
    MLsrvApi::Call(&mlsrv_TBOaudio_OnVolume, // +0x50
        audio, [](void* context, mlsrv_Object*) {
            MLsrvApi::Callback([&] {
                auto self = static_cast<TSystem*>(context);
                self->post([self] { self->DeviceAudioVolumeChange(); });
            });
        },
        this);
    MLsrvApi::Call(&mlsrv_TBOaudio_OnSound, // +0x38
        audio, [](void* context) {
            MLsrvApi::Callback([&] {
                auto self = static_cast<TSystem*>(context);
                self->post([self] { self->DeviceAudioStatusChange(); });
            });
        },
        this);
    Beoutils::DWriteLn("System Create 7");
    const auto masterExist = MLsrvApi::Call(&mlsrv_TMLsystem_get_MasterExist, MLsrvApi::Call(&mlsrv_TMLserverAdmin_get_MLsystem, admin));
    MLsrvApi::Call(&mlsrv_TUserMasterExistQuery_OnResult,
        MLsrvApi::Call(&mlsrv_TMasterExist_get_UserMasterExistQuery, masterExist),
        [](void* context, mlsrv_Object*, uint8_t address, int exists, mlsrv_Object*) {
            MLsrvApi::Callback([&] {
                auto self = static_cast<TSystem*>(context);
                self->post([self, address, exists] { self->MasterExistResponse(address, exists != 0); });
            });
        },
        this);
    MLsrvApi::Call(&mlsrv_TMasterExist_OnPCscreenExist,
        masterExist, [](void* context, mlsrv_Object*, uint8_t value) {
            MLsrvApi::Callback([&] {
                auto self = static_cast<TSystem*>(context);
                self->post([self, value] { self->OnScreenCapabilitiesResult(value); });
            });
        },
        this);
    AdminThread::Invoke(admin, [postOffice] { MLsrvApi::Call(&mlsrv_THWpostOffice_set_SendDebugOnConnect, postOffice, 1); });
    // Flash events (FL +0x200/+0x210/+0x208, F +0xc8): TBLactiveFlash is not rebuilt in MLsrv (HWpstOfc).
    MLsrvApi::Call(&mlsrv_THWpostOffice_OnFanStatus, // +0x90
        postOffice, [](void* context, mlsrv_Object*, const uint8_t* data, int32_t length) {
            MLsrvApi::Callback([&] {
                auto self = static_cast<TSystem*>(context);
                self->post([self, bytes = Bytes(data, data + length)] { self->FanStatus(bytes); });
            });
        },
        this);
    MLsrvApi::Call(&mlsrv_THWpostOffice_OnIRoptionsProgramming, // +0x40
        postOffice, [](void* context, mlsrv_Object*) {
            MLsrvApi::Callback([&] {
                auto self = static_cast<TSystem*>(context);
                self->post([self] { self->MLSystemRestart(); });
            });
        },
        this);
    Beoutils::DWriteLn("System Create 8");
    MLsrvApi::Call(&mlsrv_THWpostOffice_OnPowerLink, // +0x78
        postOffice, [](void* context, mlsrv_Object*, int value) {
            MLsrvApi::Callback([&] {
                auto self = static_cast<TSystem*>(context);
                self->post([self, value] { self->PLConnectChange(value != 0); });
            });
        },
        this);
    localVolumeKey = 0;
    postOfficeTimeout = 0;
    pcTvDistributing = false;
    pcOffTimer = CreateTimer<&TSystem::PcOffTimer>(1000, false);
    pcPcStartTimer = CreateTimer<&TSystem::PcPcStartTimer>(24000, false);
    fakeNMusicTimer = CreateTimer<&TSystem::FakeNMusicTimer>(10000, false);
    fakeNRadioTimer = CreateTimer<&TSystem::FakeNRadioTimer>(10000, false);
    fanTimer = CreateTimer<&TSystem::FanTimer>(30000, true);
    drPanicTimer = CreateTimer<&TSystem::DrPanicTimer>(2000, false);
    ShutDown = false;
    usaMode = Beoutils::RegReadInteger(HKEY_CURRENT_USER, Beoutils::BeolinkPC, "USAmode", 0);
    videoSource = 0;
    onGuiDone = 0;
    activator = 0;
    listenIn = 0;
    plConnect = 0;
    Beoutils::DWriteLn("System Create 9");
}

TSystem::~TSystem()
{
    for (const auto t : {drPanicTimer, fanTimer, fakeNRadioTimer, fakeNMusicTimer, pcPcStartTimer, pcOffTimer})
        MLsrvApi::Call(&mlsrv_TTimer_Destroy, t);
}

template <void (TSystem::*Handler)()>
mlsrv_TTimer* TSystem::CreateTimer(int interval, bool enabled)
{
    const auto t = MLsrvApi::Call(&mlsrv_TTimer_Create);
    MLsrvApi::Call(&mlsrv_TTimer_set_Enabled, t, 0);
    MLsrvApi::Call(&mlsrv_TTimer_set_Interval, t, interval);
    MLsrvApi::Call(&mlsrv_TTimer_OnTimer,
        t, [](void* context) {
            MLsrvApi::Callback([&] {
                auto self = static_cast<TSystem*>(context);
                self->post([self] { (self->*Handler)(); });
            });
        },
        this);
    MLsrvApi::Call(&mlsrv_TTimer_set_Enabled, t, enabled ? 1 : 0);
    return t;
}

int TSystem::RegCU(const std::string& key, const std::string& name, int defaultValue)
{
    return Beoutils::RegReadInteger(HKEY_CURRENT_USER, key, name, defaultValue);
}

int TSystem::RegLM(const std::string& name, int defaultValue)
{
    return Beoutils::RegReadInteger(HKEY_LOCAL_MACHINE, TempMon, name, defaultValue);
}

void TSystem::SimulLow(uint8_t code)
{
    const auto system = MLsrvApi::Call(&mlsrv_TMLserverAdmin_get_MLsystem, admin);
    AdminThread::Invoke(admin, [system, code] { MLsrvApi::Call(&mlsrv_TMLsystem_SendIRsimul, system, mlsrv_MlNode_Vm, mlsrv_MlNode_Am, code, 1, 0); });
}

int TSystem::To255(int value, int min, int max)
{
    return max == 0 ? 0 : static_cast<int>(std::ceil((value - min) * 255.0 / (max - min)));
}

int TSystem::From255(int value, int min, int max)
{
    return max == 0 ? 0 : static_cast<int>(std::floor((max - min) * value / 255.0 + 0.5 + min));
}

int TSystem::AudioVideoMap(int value)
{
    switch (value)
    {
    case 4:
        return 2;
    case 5:
        return 4;
    case 6:
        return 5;
    case 7:
        return 6;
    case 8:
        return 3;
    default:
        return 0;
    }
}

// ---- Tobler log ----

void TSystem::SetToblerLog(bool value)
{
    toblerLog = value;
    if (!value)
        DisplayTobler = false;
}

void TSystem::ToblerLog(const std::string& text)
{
    if (!toblerLog)
        return;
    const auto prefix = ToblerTicks ? std::format("{}: ", static_cast<uint32_t>(DotNet::TickCount())) : "";
    DotNet::ConsoleWriteLine(prefix + ClientName() + ": " + text);
}

// ---- Life cycle ----

void TSystem::ClientOpened()
{
    Beoutils::DWriteLn("DoCreate");
    SetPropNotify("Distributing", Ints({fDistributing}), "OnDistributing");
    SetPropNotify("VideoSource", Ints({videoSource}), "OnVideoSource");
    SetPropNotify("Activator", Ints({activator}), "OnActivator");
    SetPropNotify("ListenIn", Ints({listenIn}), "OnDummy");
    TIpcSystem::ClientOpened();
}

void TSystem::Connected()
{
    if (DisplayTobler)
        ToblerLog("DisplayTobler: BEGIN");
    const auto system = MLsrvApi::Call(&mlsrv_TMLserverAdmin_get_MLsystem, admin);
    const auto query = MLsrvApi::Call(&mlsrv_TMasterExist_get_UserMasterExistQuery, MLsrvApi::Call(&mlsrv_TMLsystem_get_MasterExist, system));
    AdminThread::Invoke(admin, [this, query] {
        const auto conf = SysConf();
        if (conf == 4 || conf == 5 || conf == 6)
            MLsrvApi::Call(&mlsrv_TUserMasterExistQuery_Query, query, mlsrv_MlNode_Vm, nullptr);
        else
        {
            MLsrvApi::Call(&mlsrv_TUserMasterExistQuery_Query, query, mlsrv_MlNode_Vm, nullptr);
            MLsrvApi::Call(&mlsrv_TUserMasterExistQuery_Query, query, mlsrv_MlNode_Am, nullptr);
        }
    });
    lastVolume = RegCU(Beoutils::BeolinkPC, "DefaultVolume", 0);
    defaultVolume = lastVolume;
    auto& options = Option();
    options[1] = 0;
    options[5] = 1;
    options[4] = 0;
    options[2] = MLsrvApi::Call(&mlsrv_TPCsources_get_WithSl, MLsrvApi::Call(&mlsrv_TMLserverAdmin_get_PCsources, admin)) ? 1 : 0;
    options[3] = MLsrvApi::Call(&mlsrv_TMLsystem_get_LocalTVavailable, system) ? 1 : 0;
    Beoutils::DWriteLn("UpdateOption Connected 1");
    const auto set = [&options](int value, int linkAudio, int linkVideo) {
        options[0] = value;
        options[6] = linkAudio;
        options[7] = linkVideo;
    };
    switch (MLsrvApi::Call(&mlsrv_THWpostOffice_get_OptionsProgramming, MLsrvApi::Call(&mlsrv_TMLserverAdmin_get_PostOffice, admin)))
    {
    case 1:
        Beoutils::DWriteLn("UpdateOption Connected 2");
        if (SysConf() == 2)
        {
            Beoutils::DWriteLn("UpdateOption Connected 4");
            set(0, 1, 0);
        }
        else if (SysConf() == 3)
        {
            Beoutils::DWriteLn("UpdateOption Connected 3");
            set(0, 1, MLsrvApi::Call(&mlsrv_TMLsystem_get_LocalTVavailable, system) ? 1 : 0);
        }
        break;
    case 2:
        Beoutils::DWriteLn("UpdateOption Connected 5");
        set(4, 1, 1);
        break;
    default:
        switch (SysConf())
        {
        case 1:
            Beoutils::DWriteLn("UpdateOption Connected 6");
            set(2, 0, 0);
            break;
        case 2:
            Beoutils::DWriteLn("UpdateOption Connected 7");
            set(2, 1, 0);
            break;
        case 3:
            Beoutils::DWriteLn("UpdateOption Connected 8");
            set(6, 1, 1);
            break;
        case 4:
            set(1, 1, 1);
            break;
        case 5:
            set(0, 1, 1);
            break;
        case 6:
            set(2, 1, 1);
            break;
        case 7:
            set(6, 1, 1);
            break;
        }
        if ((SysConf() == 3 || SysConf() == 4 || SysConf() == 6) && RegCU(Beoutils::BeolinkPC, "PlayTimer", 0) == 1)
            AdminThread::Invoke(admin, [this] { MLsrvApi::Call(&mlsrv_TMLserverAdmin_set_PlayTimer, admin, 1); });
        break;
    }
    ToblerLog("DisplayTobler: Calling UpdateOption() BEGIN");
    UpdateOption();
    ToblerLog("DisplayTobler: Calling UpdateOption() END");
    const auto conf = SysConf();
    if (RegCU(Beoutils::BeoLinkMedia, "BeoLinkMediaEnabled", 0) != 0 || conf == 4 || conf == 5 || conf == 6 || conf == 8)
    {
        const auto masterExist = MLsrvApi::Call(&mlsrv_TMLsystem_get_MasterExist, system);
        AdminThread::Invoke(admin, [masterExist] { MLsrvApi::Call(&mlsrv_TMasterExist_SendProductInfo, masterExist); });
    }
    ToblerLog("DisplayTobler: END");
    SetPropNotify("MLServerIsRunning", Bytes{1}, "OnMLServerIsRunning");
    Beoutils::OutputDebugString("*** Tell ipcSourceControl that MLServer is running");
}

void TSystem::IpcOpen(TBeoIpcMessage& message)
{
    Log(message);
    Beoutils::DWriteLn("IpcOpen");
    if (IsOpen())
    {
        if (TBeoIpcClient::IsNotCall(message))
            Reply(message, "OnOpen", {});
        else
            Result(message, {});
    }
    else
    {
        DoOpen();
    }
}

void TSystem::IpcClose(TBeoIpcMessage& message)
{
    Log(message);
    Beoutils::DWriteLn("System IpcClose");
    if (ShutDown)
    {
        Beoutils::DWriteLn("System IpcClose ShutDown");
        return;
    }
    if (IsOpen())
        DoClose();
}

// ---- BeforeOpen / BeforeClose ----

void TSystem::IpcBeforeOpen(TBeoIpcMessage& message)
{
    Log(message);
    UpdateMLDistributing();
    Beoutils::DWriteLn("IpcBeforeOpen");
    const auto& d = message.Data();
    if (d.size() < 0x1D)
        return;
    const auto source = DotNet::ToInt32(d, 0);
    Bytes reply(0x21);
    std::copy_n(d.begin(), 0x1D, reply.begin());
    if (ClientExists("SystemConfig"))
    {
        Beoutils::DWriteLn("IpcBeforeOpen - but freezed due to active CONFIG");
        DotNet::TryWriteBytes(reply, 0x1D, 0);
        Notify("OnBeforeOpen", reply);
        Result(message, reply);
        return;
    }
    DotNet::TryWriteBytes(reply, 0x1D, openBlockedFromConfig ? 0 : 1);
    if (!pcTvDistributing)
    {
        Beoutils::DWriteLn("IpcBeforeOpen");
        const auto audio = A();
        if (IsName(source, "PcTV") || IsName(source, "MlTV") || IsName(source, "MlSat") || IsName(source, "MlVTape")
            || IsName(source, "MlVTape2") || IsName(source, "MlDvd") || IsName(source, "MlVAux"))
        {
            MLsrvApi::Call(&mlsrv_TBOaudio_VideoSourceSelected, audio);
        }
        else
        {
            const auto tv = reinterpret_cast<mlsrv_TPCgenericDevice*>(MLsrvApi::Call(&mlsrv_TPCsources_get_Tv, MLsrvApi::Call(&mlsrv_TMLserverAdmin_get_PCsources, admin)));
            const auto central = MLsrvApi::Call(&mlsrv_TMLserverAdmin_get_CentralSources, admin);
            if (tv != nullptr && MLsrvApi::Call(&mlsrv_TPCgenericDevice_get_IsActive, tv) && central != nullptr)
            {
                const mlsrv_TMLgenericDevice* const devices[] = {
                    reinterpret_cast<mlsrv_TMLgenericDevice*>(MLsrvApi::Call(&mlsrv_TMLcentralSources_get_Tv, central)),
                    reinterpret_cast<mlsrv_TMLgenericDevice*>(MLsrvApi::Call(&mlsrv_TMLcentralSources_get_Vtape, central)),
                    reinterpret_cast<mlsrv_TMLgenericDevice*>(MLsrvApi::Call(&mlsrv_TMLcentralSources_get_Vtape2, central)),
                    reinterpret_cast<mlsrv_TMLgenericDevice*>(MLsrvApi::Call(&mlsrv_TMLcentralSources_get_Vaux, central)),
                    reinterpret_cast<mlsrv_TMLgenericDevice*>(MLsrvApi::Call(&mlsrv_TMLcentralSources_get_Sat, central)),
                    reinterpret_cast<mlsrv_TMLgenericDevice*>(MLsrvApi::Call(&mlsrv_TMLcentralSources_get_Dvd, central))};
                if (std::any_of(std::begin(devices), std::end(devices), [](const mlsrv_TMLgenericDevice* g) {
                        return g != nullptr && MLsrvApi::Call(&mlsrv_TMLgenericDevice_get_Active, const_cast<mlsrv_TMLgenericDevice*>(g));
                    }))
                {
                    MLsrvApi::Call(&mlsrv_TBOaudio_VideoSourceSelected, audio);
                }
            }
        }
        SendTo("Video", "PictureBlank", Ints({1}));
    }
    if (ClientExists("SystemConfig"))
        SendTo("SystemConfig", "ShutDown", {});
    if (IsName(source, "PcCd") || IsName(source, "PcNetMusic") || IsName(source, "MlRadio") || IsName(source, "MlCd"))
        SendTo("Video", "Close", {});
    if (IsName(source, "PcPc"))
    {
        SendTo("PcPc", "Open", {});
        for (const auto ml : {"MlCd", "MlRadio", "MlVtape", "MlVtape2", "MlAtape", "MlTv", "MlSat", "MlVaux", "MlDvd", "MlDoorcam"})
            SendTo(ml, "Close", {});
    }
    if (OnBeforeOpen)
        OnBeforeOpen(*this, d, reply);
    Notify("OnBeforeOpen", reply);
    Result(message, reply);
}

void TSystem::IpcBeforeClose(TBeoIpcMessage& message)
{
    Log(message);
    UpdateMLDistributing();
    Beoutils::DWriteLn("IpcBeforeClose");
    const auto& d = message.Data();
    if (d.size() < 0xC)
    {
        Beoutils::DWriteLn("Der er en eller anden der skal gi kage!!!!!!!!!!!!");
        return;
    }
    const auto source = DotNet::ToInt32(d, 0);
    const auto x = DotNet::ToInt32(d, 4);
    const auto successor = DotNet::ToInt32(d, 8);
    created = false;
    Beoutils::DWriteLn(std::format("TSystem.IpcBeforeClose: Source: {} Successor: {}", Ipc().IdToName(source), Ipc().IdToName(successor)));
    MLsrvApi::Call(&mlsrv_TBOaudio_VideoSourceSelected, A());
    Bytes reply(0x10);
    bool ok;
    if (successor == 0)
    {
        fDistributing = IsDeviceDistributing(source);
        ok = CloseNoSuccessor(source);
        Beoutils::DWriteLn(ok ? "IpcBeforeClose Reply.Success := ipcTrue CLOSE Source at no sucessor"
                              : "IpcBeforeClose Reply.Success := ipcFalse do NOT CLOSE Source at no sucessor");
        DotNet::TryWriteBytes(reply, 0, source);
        DotNet::TryWriteBytes(reply, 4, x);
        DotNet::TryWriteBytes(reply, 8, successor);
    }
    else
    {
        fDistributing = GetPropInt(Client().ClientName(), "Distributing");
        Beoutils::DWriteLn(std::format("TSystem.IpcBeforeClose: {} distribution: {}", Ipc().IdToName(Client().Id()), fDistributing));
        specificDistrib = IsDeviceDistributing(source);
        fDistributing = IsDeviceDistributing(source);
        ok = CloseWithSuccessor(Ipc().IdToName(source), Ipc().IdToName(successor));
        Beoutils::DWriteLn(ok ? "IpcBeforeClose Reply.Success := ipcTrue CLOSE Source" : "IpcBeforeClose Reply.Success := ipcFalse Do not CLOSE Source");
        // Original: bytes 0 … 0xB not written in this branch (stack content); Assumption 0.
    }
    DotNet::TryWriteBytes(reply, 0xC, ok ? 1 : 0);
    Notify("OnBeforeClose", reply);
    Result(message, reply);
}

int TSystem::IsDeviceDistributing(int id)
{
    const auto name = Ipc().IdToName(id);
    const std::pair<TMlSourceProxy*, const char*> proxies[] = {
        {nMusicProxy, "Nmusic"}, {nRadioProxy, "Nradio"}, {pcCdProxy, "PcCD"}, {navigatorProxy, "Navigator"}};
    for (const auto& [proxy, text] : proxies)
    {
        if (proxy != nullptr && DotNet::EqualsOrdinalIgnoreCase(name, proxy->Target()))
        {
            Beoutils::OutputDebugString(std::string("IsDeviceDistributing - ") + text);
            return proxy->DeviceDistributing();
        }
    }
    Beoutils::OutputDebugString("IsDeviceDistributing - No match");
    return 0;
}

bool TSystem::CloseNoSuccessor(int source)
{
    if (IsName(source, "PcNavigator") || IsName(source, "PcWeb") || IsName(source, "PcPhoto"))
    {
        Beoutils::DWriteLn("Nav,web,photo - allways respond true on IPCbeforeClose!");
        return true;
    }
    const auto net = IsName(source, "PcNetMusic") || IsName(source, "PcNetRadio");
    switch (SysConf())
    {
    case 5:
        if (net)
        {
            SimulLow(mlsrv_Beo4Key_Standby);
            Beoutils::DWriteLn("We now transmit SIMUL-LOW(standby 5)");
            return false;
        }
        // Original: return from unset bl (low byte of the Self pointer); Assumption: ≠ 0, so close.
        return true;
    case 7:
        if (net)
        {
            if (GetPropInt("PcNavigator", "Active") != 0)
                return true; // original: undefined bl, Assumption as above
            SimulLow(mlsrv_Beo4Key_Standby);
            Beoutils::DWriteLn("We now transmit SIMUL-LOW(standby 7)");
            return false;
        }
        return true; // original: undefined bl, Assumption as above
    }
    if (IsName(source, "PcNetMusic"))
    {
        if (nMusicProxy != nullptr && nMusicProxy->DeviceDistributing() == 1)
        {
            Beoutils::DWriteLn("NetMusic is active distributing - send false on IPCbeforeClose");
            return false;
        }
        if (GetPropInt("PcNavigator", "Active") == 1)
        {
            Beoutils::DWriteLn("Navigator is active - do not send false on IPCbeforeClose to N-music");
            return false;
        }
        Beoutils::DWriteLn("Only Nmusic is locally selected - send true on IPCbeforeClose to N-music");
        return true;
    }
    if (IsName(source, "PcNetRadio"))
    {
        if (nRadioProxy != nullptr && nRadioProxy->DeviceDistributing() == 1)
        {
            Beoutils::DWriteLn("NetRadio is active distributing - send false on IPCbeforeClose");
            return false;
        }
        if (GetPropInt("PcNavigator", "Active") == 1)
        {
            Beoutils::DWriteLn("Navigator is active - do not send false on IPCbeforeClose to N-radio");
            return false;
        }
        Beoutils::DWriteLn("Only Nradio is locally selected - send true on IPCbeforeClose to N-radio");
        return true;
    }
    Beoutils::DWriteLn("ERROR - unknown target-ID!!!!");
    return true;
}

bool TSystem::CloseWithSuccessor(const std::string& source, const std::string& successor)
{
    const auto eq = [](const std::string& a, const std::string& b) { return DotNet::EqualsOrdinalIgnoreCase(a, b); };
    const auto pcs = MLsrvApi::Call(&mlsrv_TMLserverAdmin_get_PCsources, admin);
    const auto nm = reinterpret_cast<mlsrv_TPCgenericDevice*>(MLsrvApi::Call(&mlsrv_TPCsources_get_Music, pcs));
    const auto nr = reinterpret_cast<mlsrv_TPCgenericDevice*>(MLsrvApi::Call(&mlsrv_TPCsources_get_Radio, pcs));
    const auto conf = SysConf();
    const auto s1 = conf == 4 || conf == 5 || conf == 6 || conf == 8;
    const auto fakeConnect = [this, pcs](uint8_t src) {
        AdminThread::Invoke(admin, [pcs, src] { MLsrvApi::Call(&mlsrv_TPCMLmaster_Fake_Link_Connect_Command, MLsrvApi::Call(&mlsrv_TPCsources_get_AudioMaster, pcs), src); });
    };

    if (MLsrvApi::Call(&mlsrv_TMLserverAdmin_get_BeoLinkMediaEnabled, admin) == 0 && !(conf >= 4 && conf <= 8))
    {
        Beoutils::DWriteLn("BeoLink-media Client mode");
        Beoutils::DWriteLn("FDistributing-var: " + std::to_string(fDistributing));
        if (fDistributing > 0)
        {
            if (eq(source, "PcNetMusic") && eq(successor, "PcNetRadio"))
            {
                if (s1)
                    fakeConnect(MLsrvApi::Call(&mlsrv_TPCgenericDevice_get_Source, nr));
                else
                {
                    Beoutils::DWriteLn("CheckCloseTarget - N-music is dist. and N-radio is selected on tobler");
                    Beoutils::DWriteLn("Close N-music and open N-radio and make FakeNRadio");
                    VirtualNRadio();
                }
                return true;
            }
            if (eq(source, "PcNetRadio") && eq(successor, "PcNetMusic"))
            {
                if (s1)
                    fakeConnect(MLsrvApi::Call(&mlsrv_TPCgenericDevice_get_Source, nm));
                else
                {
                    Beoutils::DWriteLn("CheckCloseTarget - N-radio is dist. and N-music is selected on tobler");
                    Beoutils::DWriteLn("Close N-radio and open N-music and make FakeNmusic");
                    VirtualNMusic();
                }
                return true;
            }
            if (eq(successor, "PcPhoto") || eq(successor, "PcCd"))
            {
                Beoutils::DWriteLn("BeoClient - we are dist. N-ra/n-mu and Photo is selected - permit to close N-ra/N-mu!");
                return true;
            }
            if (eq(source, "PcCd") && (eq(successor, "PcNetMusic") || eq(successor, "PcNetRadio")))
                return true;
            Beoutils::DWriteLn("BeoClient - LUK IKKE KILDEN - vi distribuerer!!");
            return false;
        }
        if (eq(source, successor) && navigatorProxy != nullptr && navigatorProxy->DeviceDistributing() == 1)
        {
            Beoutils::DWriteLn("N-ra/N-mus is closing and Nav is acive - do not close");
            return false;
        }
        Beoutils::DWriteLn("BeoClient - LUK KILDEN I TOBLER!");
        return true;
    }

    Beoutils::DWriteLn("BeoLink-media mode");
    Beoutils::DWriteLn("FDistributing-var: " + std::to_string(fDistributing));
    Beoutils::DWriteLn("SpecificDistrib-var: " + std::to_string(specificDistrib));
    const auto index = [&eq](const std::string& name) {
        return eq(name, "PcWeb") ? 1 : eq(name, "PcPhoto") ? 2 : eq(name, "PcNetMusic") ? 3 : eq(name, "PcNetRadio") ? 4 : eq(name, "PcDesktop") ? 5
            : eq(name, "PcNavigator") ? 6 : 0;
    };
    const auto row = index(source);
    auto navA = 0;
    if (row == 4)
        navA = GetPropInt("PcNavigator", "Active"); // row 4 reads NavA before all column comparisons
    const auto column = index(successor);
    if (row == 0)
    {
        Beoutils::DWriteLn("Action x.x ERROR!!");
        return false;
    }
    if (column == 0)
    {
        Beoutils::DWriteLn(row == 6 ? "Action 5.x ERROR!!" : std::format("Action {}.x ERROR!!", row));
        return false;
    }
    const auto text = std::format("Action {}.{}", row, column) + (row == 5 && column != 5 ? " - NOT POSSIBLE" : "");
    Beoutils::DWriteLn(text);
    const auto busy = [this] { return specificDistrib > 0 || GetPropInt("PcNavigator", "Active") == 1; };
    switch (row * 10 + column)
    {
    case 11:
    case 22:
    case 55:
    case 66:
        return !busy();
    case 12:
    case 15:
    case 21:
    case 25:
        return true;
    case 33:
        return !busy() && !MLsrvApi::Call(&mlsrv_TPCgenericDevice_get_LocallySelected, nm);
    case 44:
        return !busy() && !MLsrvApi::Call(&mlsrv_TPCgenericDevice_get_LocallySelected, nr);
    case 34:
        navA = GetPropInt("PcNavigator", "Active");
        if (fDistributing > 0 && specificDistrib > 0)
        {
            if (s1)
                fakeConnect(MLsrvApi::Call(&mlsrv_TPCgenericDevice_get_Source, nr));
            else if (navA == 1)
            {
                Beoutils::DWriteLn("We fake N.ra because Nav is active and we change source on Nav.");
                VirtualNRadio();
            }
        }
        else if (navA == 1 && SysConf() == 4 && MLsrvApi::Call(&mlsrv_TPCgenericDevice_get_LocallySelected, nm))
        {
            AdminThread::Invoke(admin, [nr] { MLsrvApi::Call(&mlsrv_TPCgenericDevice_ActivateLocallySelected, nr, 0); });
            Beoutils::DWriteLn("The BS5 has N-mu active and we change to N-ra on Nav. BS5 must follow but only in SysConf=4!");
        }
        return true;
    case 43:
        if (fDistributing > 0 && specificDistrib > 0)
        {
            if (s1)
                fakeConnect(MLsrvApi::Call(&mlsrv_TPCgenericDevice_get_Source, nm));
            else if (navA == 1)
            {
                Beoutils::DWriteLn("We fake N.mu because Nav is active and we change source on Nav.");
                VirtualNMusic();
            }
        }
        else if (navA == 1 && SysConf() == 4 && MLsrvApi::Call(&mlsrv_TPCgenericDevice_get_LocallySelected, nr))
        {
            AdminThread::Invoke(admin, [nm] { MLsrvApi::Call(&mlsrv_TPCgenericDevice_ActivateLocallySelected, nm, 0); });
            Beoutils::DWriteLn("The BS5 has N-ra active and we change to N-mu on Nav. BS5 must follow but only if SysConf=4!");
        }
        return true;
    case 35:
        ShutdownIfDistributing(nm);
        return true;
    case 45:
        ShutdownIfDistributing(nr);
        return true;
    default:
        return false;
    }
}

void TSystem::ShutdownIfDistributing(mlsrv_TPCgenericDevice* device)
{
    if (MLsrvApi::Call(&mlsrv_TPCgenericDevice_get_Distributing, device))
    {
        AdminThread::Invoke(admin, [this, device] {
            MLsrvApi::Call(&mlsrv_TPCsources_ShutdownDistributingDevice, MLsrvApi::Call(&mlsrv_TMLserverAdmin_get_PCsources, admin), MLsrvApi::Call(&mlsrv_TPCgenericDevice_get_Source, device));
        });
    }
}

void TSystem::VirtualNMusic()
{
    if (MLsrvApi::Call(&mlsrv_TMLserverAdmin_get_CentralSources, admin) == nullptr || fDistributing <= 0)
        return;
    Beoutils::DWriteLn("Make virtual NetMusic selection");
    MLsrvApi::Call(&mlsrv_TTimer_set_Interval, fakeNMusicTimer, 5000);
    MLsrvApi::Call(&mlsrv_TTimer_set_Enabled, fakeNMusicTimer, 1);
    MLsrvApi::Call(&mlsrv_TTimer_set_Tag, fakeNMusicTimer, 0);
}

void TSystem::VirtualNRadio()
{
    if (MLsrvApi::Call(&mlsrv_TMLserverAdmin_get_CentralSources, admin) == nullptr || fDistributing <= 0)
        return;
    Beoutils::DWriteLn("Make virtual NetRadio selection");
    MLsrvApi::Call(&mlsrv_TTimer_set_Interval, fakeNRadioTimer, 5000);
    MLsrvApi::Call(&mlsrv_TTimer_set_Enabled, fakeNRadioTimer, 1);
    MLsrvApi::Call(&mlsrv_TTimer_set_Tag, fakeNRadioTimer, 0);
}

void TSystem::FakeNMusicTimer()
{
    FakeTimer(fakeNMusicTimer,
        reinterpret_cast<mlsrv_TMLgenericDevice*>(MLsrvApi::Call(&mlsrv_TMLcentralSources_get_Nmusic, MLsrvApi::Call(&mlsrv_TMLserverAdmin_get_CentralSources, admin))), "NMUSIC");
}

void TSystem::FakeNRadioTimer()
{
    FakeTimer(fakeNRadioTimer,
        reinterpret_cast<mlsrv_TMLgenericDevice*>(MLsrvApi::Call(&mlsrv_TMLcentralSources_get_Nradio, MLsrvApi::Call(&mlsrv_TMLserverAdmin_get_CentralSources, admin))), "NRADIO");
}

void TSystem::FakeTimer(mlsrv_TTimer* fakeTimer, mlsrv_TMLgenericDevice* device, const std::string& name)
{
    MLsrvApi::Call(&mlsrv_TTimer_set_Enabled, fakeTimer, 0);
    std::string text;
    if (MLsrvApi::Call(&mlsrv_TTimer_get_Tag, fakeTimer) == 0)
    {
        MLsrvApi::Call(&mlsrv_TTimer_set_Tag, fakeTimer, 1);
        AdminThread::Invoke(admin, [device] { MLsrvApi::Call(&mlsrv_TMLgenericDevice_Activate, device, 0); });
        MLsrvApi::Call(&mlsrv_TTimer_set_Interval, fakeTimer, 5000);
        MLsrvApi::Call(&mlsrv_TTimer_set_Enabled, fakeTimer, 1);
        text = "START-FAKETIMER AND FAKE-" + name;
    }
    else if (!MLsrvApi::Call(&mlsrv_TMLgenericDevice_get_Active, device) && MLsrvApi::Call(&mlsrv_TTimer_get_Tag, fakeTimer) < 2)
    {
        MLsrvApi::Call(&mlsrv_TTimer_set_Tag, fakeTimer, 2);
        AdminThread::Invoke(admin, [device] { MLsrvApi::Call(&mlsrv_TMLgenericDevice_Activate, device, 0); });
        MLsrvApi::Call(&mlsrv_TTimer_set_Interval, fakeTimer, 2500);
        MLsrvApi::Call(&mlsrv_TTimer_set_Enabled, fakeTimer, 1);
        text = "RE-START-FAKETIMER AND FAKE-" + name;
    }
    else
    {
        MLsrvApi::Call(&mlsrv_TTimer_set_Tag, fakeTimer, 0);
        AdminThread::Invoke(admin, [device] { MLsrvApi::Call(&mlsrv_TMLgenericDevice_HardStandby, device, 1, 1, 0); });
        MLsrvApi::Call(&mlsrv_TTimer_set_Interval, fakeTimer, 5000);
        MLsrvApi::Call(&mlsrv_TTimer_set_Enabled, fakeTimer, 0);
        text = "STOP-FAKETIMER AND FAKE-" + name;
    }
    Beoutils::DWriteLn(text);
    Beoutils::OutputDebugString(text);
    UpdateMLDistributing();
}

void TSystem::UpdateMLDistributing()
{
    // Original without nil check of the proxies (always created in the rebuild).
    const auto value = (nMusicProxy != nullptr ? nMusicProxy->DeviceDistributing() : 0) | (nRadioProxy != nullptr ? nRadioProxy->DeviceDistributing() : 0);
    SetPropNotify("MLDistributing", Ints({value}), "OnMLDistributing");
}

// ---- Sound ----

void TSystem::UpdateSound()
{
    Beoutils::DWriteLn("UpdateSound");
    try
    {
        const auto a = A();
        const auto oldVolume = Sound()[0];
        auto [values, raw, userSound] = AdminThread::Invoke(admin, [a] {
            std::array<int, 9> v{};
            v[0] = To255(MLsrvApi::Call(&mlsrv_TBOaudio_get_Volume, a), MLsrvApi::Call(&mlsrv_TBOaudio_get_VolumeMin, a), MLsrvApi::Call(&mlsrv_TBOaudio_get_VolumeMax, a));
            if (MLsrvApi::Call(&mlsrv_TBOaudio_get_Volume, a) == 1 && v[0] == 0)
                v[0] = 1;
            v[1] = To255(MLsrvApi::Call(&mlsrv_TBOaudio_get_Bass, a), MLsrvApi::Call(&mlsrv_TBOaudio_get_BassMin, a), MLsrvApi::Call(&mlsrv_TBOaudio_get_BassMax, a));
            v[2] = To255(MLsrvApi::Call(&mlsrv_TBOaudio_get_Treble, a), MLsrvApi::Call(&mlsrv_TBOaudio_get_TrebleMin, a), MLsrvApi::Call(&mlsrv_TBOaudio_get_TrebleMax, a));
            v[3] = To255(MLsrvApi::Call(&mlsrv_TBOaudio_get_Balance, a), MLsrvApi::Call(&mlsrv_TBOaudio_get_BalanceMin, a), MLsrvApi::Call(&mlsrv_TBOaudio_get_BalanceMax, a));
            v[4] = MLsrvApi::Call(&mlsrv_TBOaudio_get_Loudness, a) ? 1 : 0;
            v[5] = MLsrvApi::Call(&mlsrv_TBOaudio_get_SpeakerMute, a) ? 1 : 0;
            v[6] = MLsrvApi::Call(&mlsrv_TBOaudio_get_HeadphoneMute, a) ? 1 : 0;
            const bool user = MLsrvApi::Call(&mlsrv_TBOaudio_get_UserSound, a);
            v[7] = user ? 0 : -1;
            if (user)
                MLsrvApi::Call(&mlsrv_TBOaudio_set_UserSound, a, 0);
            const auto volume = MLsrvApi::Call(&mlsrv_TBOaudio_get_Volume, a);
            return std::tuple(v, volume, user);
        });
        Beoutils::DWriteLn(std::format("UpdateSound Volume-raw {}", raw));
        Beoutils::DWriteLn(std::format("UpdateSound Volune-scale {}", oldVolume));
        values[8] = plConnect;
        Sound() = values;
        if (DisplayTobler)
        {
            ToblerLog("Activator-sound-objecct: " + std::to_string(userSound ? 1 : 0));
            ToblerLog("PLConnectVar = " + std::to_string(plConnect));
        }
        NotifySoundIfChanged();
        lastVolume = raw;
    }
    catch (const std::exception&)
    {
        // swallowed as in the original
    }
}

void TSystem::NotifySoundIfChanged()
{
    if (Sound() == soundSent)
        return;
    TIpcSystem::UpdateSound();
    soundSent = Sound();
}

void TSystem::MuteListenIn()
{
    Beoutils::DWriteLn("MuteListenIn");
    auto pc = false;
    for (const auto source : {"PcTv", "PcPc", "PcNetMusic", "PcNetRadio", "PcCd"})
    {
        if (GetPropInt(source, "Active") == 1)
            pc = true;
    }
    const auto central = MLsrvApi::Call(&mlsrv_TMLserverAdmin_get_CentralSources, admin);
    if (SysConf() == 3 && MLsrvApi::Call(&mlsrv_TMLcentralSources_GetActiveSource, central) == 0 && !pc)
    {
        SetPropNotify("ListenIn", Ints({1}), "OnDummy"); // field +0x218 stays unchanged
        AdminThread::Invoke(admin, [central] { MLsrvApi::Call(&mlsrv_TMLlistenInDevice_ListenIn, MLsrvApi::Call(&mlsrv_TMLcentralSources_get_ListenIn, central), 3); });
        return;
    }
    const auto a = A();
    const auto changed = AdminThread::Invoke(admin, [a] {
        if (MLsrvApi::Call(&mlsrv_TBOaudio_get_HeadphonePlugged, a))
        {
            MLsrvApi::Call(&mlsrv_TBOaudio_SetPowerLinkPower, a, !MLsrvApi::Call(&mlsrv_TBOaudio_get_PowerLinkPower, a));
            if (MLsrvApi::Call(&mlsrv_TBOaudio_get_PowerLinkPower, a) && MLsrvApi::Call(&mlsrv_TBOaudio_get_SpeakerMute, a))
                MLsrvApi::Call(&mlsrv_TBOaudio_SetSpeakerMuteNotify, a, 0);
            return false;
        }
        MLsrvApi::Call(&mlsrv_TBOaudio_SetSpeakerMuteNotify, a, !MLsrvApi::Call(&mlsrv_TBOaudio_get_SpeakerMute, a));
        return true;
    });
    if (!changed)
        return;
    Sound()[5] = MLsrvApi::Call(&mlsrv_TBOaudio_get_SpeakerMute, A()) ? 1 : 0;
    NotifySoundIfChanged();
}

void TSystem::IpcAllStandby(TBeoIpcMessage& message)
{
    TIpcSystem::IpcAllStandby(message);
    Beoutils::DWriteLn("AllStandby");
    const auto standby = MLsrvApi::Call(&mlsrv_TMLsystem_get_Standby, MLsrvApi::Call(&mlsrv_TMLserverAdmin_get_MLsystem, admin));
    AdminThread::Invoke(admin, [standby] { MLsrvApi::Call(&mlsrv_TStandby_AllStandby, standby); });
}

void TSystem::IpcTimer(TBeoIpcMessage& message)
{
    Log(message);
    Beoutils::DWriteLn("IpcTimer");
    if (!TBeoIpcClient::IsNotCall(message))
        Result(message, {});
    if (message.Data().size() != 4)
        return;
    const auto on = message.Data()[0] != 0;
    AdminThread::Invoke(admin, [this, on] { MLsrvApi::Call(&mlsrv_TMLserverAdmin_set_PlayTimer, admin, on ? 1 : 0); });
    UpdateTimer();
    Result(message, Ints({Timer()}));
}

void TSystem::IpcSound(TBeoIpcMessage& message)
{
    Log(message);
    Beoutils::DWriteLn("IpcSound");
    if (!TBeoIpcClient::IsNotCall(message))
        Result(message, {});
    const auto& d = message.Data();
    if (d.size() != 0x24)
        return;
    const auto D = [&d](int i) { return DotNet::ToInt32(d, static_cast<size_t>(i * 4)); };
    const auto a = A();
    AdminThread::Invoke(admin, [&D, a] {
        MLsrvApi::Call(&mlsrv_TBOaudio_SetSound, a, From255(D(0), MLsrvApi::Call(&mlsrv_TBOaudio_get_VolumeMin, a), MLsrvApi::Call(&mlsrv_TBOaudio_get_VolumeMax, a)),
            From255(D(3), MLsrvApi::Call(&mlsrv_TBOaudio_get_BalanceMin, a), MLsrvApi::Call(&mlsrv_TBOaudio_get_BalanceMax, a)),
            From255(D(1), MLsrvApi::Call(&mlsrv_TBOaudio_get_BassMin, a), MLsrvApi::Call(&mlsrv_TBOaudio_get_BassMax, a)),
            From255(D(2), MLsrvApi::Call(&mlsrv_TBOaudio_get_TrebleMin, a), MLsrvApi::Call(&mlsrv_TBOaudio_get_TrebleMax, a)), MLsrvApi::Call(&mlsrv_TBOaudio_get_Loudness, a));
        MLsrvApi::Call(&mlsrv_TBOaudio_SetSpeakerMute, a, static_cast<uint8_t>(~D(5)) != 0);
        MLsrvApi::Call(&mlsrv_TBOaudio_SetHeadphoneMute, a, static_cast<uint8_t>(~D(6)) != 0);
    });
    UpdateSound();
    Result(message, Ints(Sound()));
}

void TSystem::IpcSoundControl(TBeoIpcMessage& message)
{
    Log(message);
    Beoutils::DWriteLn("IpcSoundControl");
    const auto name = message.Name();
    const auto is = [this, name](const char* command) { return name == Ipc().NameId(command); };
    const auto conf = SysConf();
    const auto limit = conf == 1 || conf == 2 || conf == 3 ? 0x48 : 0x5A;
    if (conf == 5 || conf == 7)
    {
        const auto nav = Nav();
        if (conf == 7 && nav != nullptr && MLsrvApi::Call(&mlsrv_TPCgenericDevice_get_IsActive, nav))
            return;
        if (is("VolumeUp"))
            SimulLow(0x60);
        else if (is("VolumeDown"))
            SimulLow(0x64);
        else if (is("MuteSpeaker"))
            SimulLow(mlsrv_Beo4Key_Mute);
        return;
    }
    const auto a = A();
    try
    {
        if (is("VolumeUp"))
        {
            Beoutils::DWriteLn("VolumeUp");
            localVolumeKey = 1;
            AdminThread::Invoke(admin, [a, limit] {
                if (MLsrvApi::Call(&mlsrv_TBOaudio_get_Volume, a) == limit)
                    return;
                MLsrvApi::Call(&mlsrv_TBOaudio_VolumeUp, a);
                if (MLsrvApi::Call(&mlsrv_TBOaudio_get_SpeakerMute, a))
                    MLsrvApi::Call(&mlsrv_TBOaudio_SetSpeakerMute, a, 0);
            });
        }
        else if (is("VolumeDown"))
        {
            Beoutils::DWriteLn("VolumeDown");
            localVolumeKey = 1;
            AdminThread::Invoke(admin, [a] {
                MLsrvApi::Call(&mlsrv_TBOaudio_VolumeDn, a);
                if (MLsrvApi::Call(&mlsrv_TBOaudio_get_SpeakerMute, a))
                    MLsrvApi::Call(&mlsrv_TBOaudio_SetSpeakerMute, a, 0);
            });
        }
        else if (is("MuteSpeaker"))
        {
            Beoutils::DWriteLn("MuteSpeaker");
            MuteListenIn();
        }
        else if (is("BassUp"))
            AdminThread::Invoke(admin, [a] { MLsrvApi::Call(&mlsrv_TBOaudio_BassChange, a, static_cast<uint8_t>(MLsrvApi::Call(&mlsrv_TBOaudio_get_Bass, a) + 1)); });
        else if (is("BassDown"))
            AdminThread::Invoke(admin, [a] { MLsrvApi::Call(&mlsrv_TBOaudio_BassChange, a, static_cast<uint8_t>(MLsrvApi::Call(&mlsrv_TBOaudio_get_Bass, a) - 1)); });
        else if (is("TrebleUp"))
            AdminThread::Invoke(admin, [a] { MLsrvApi::Call(&mlsrv_TBOaudio_TrebleChange, a, static_cast<uint8_t>(MLsrvApi::Call(&mlsrv_TBOaudio_get_Treble, a) + 1)); });
        else if (is("TrebleDown"))
            AdminThread::Invoke(admin, [a] { MLsrvApi::Call(&mlsrv_TBOaudio_TrebleChange, a, static_cast<uint8_t>(MLsrvApi::Call(&mlsrv_TBOaudio_get_Treble, a) - 1)); }); // unreachable ("TrebelDown" is registered)
        else if (is("BalanceLeft"))
            AdminThread::Invoke(admin, [a] { MLsrvApi::Call(&mlsrv_TBOaudio_BalanceChange, a, static_cast<uint8_t>(MLsrvApi::Call(&mlsrv_TBOaudio_get_Balance, a) - 1)); });
        else if (is("BalanceRight"))
            AdminThread::Invoke(admin, [a] { MLsrvApi::Call(&mlsrv_TBOaudio_BalanceChange, a, static_cast<uint8_t>(MLsrvApi::Call(&mlsrv_TBOaudio_get_Balance, a) + 1)); });
        else if (is("Loudness"))
            AdminThread::Invoke(admin, [a] { MLsrvApi::Call(&mlsrv_TBOaudio_LoudnessChange, a, !MLsrvApi::Call(&mlsrv_TBOaudio_get_Loudness, a)); });
        else if (is("MuteHeadphone"))
        {
            AdminThread::Invoke(admin, [a] {
                MLsrvApi::Call(&mlsrv_TBOaudio_SetHeadphoneMute, a, !MLsrvApi::Call(&mlsrv_TBOaudio_get_HeadphoneMute, a));
                if (!MLsrvApi::Call(&mlsrv_TBOaudio_get_HeadphoneMute, a))
                    MLsrvApi::Call(&mlsrv_TBOaudio_VolumeChange, a, static_cast<uint8_t>(MLsrvApi::Call(&mlsrv_TBOaudio_get_Volume, a)));
            });
        }
        // SaveSound, RestoreSound, TrebelDown: no branch.
    }
    catch (const std::exception&)
    {
        // swallowed as in the original
    }
}

// ---- Own commands ----

void TSystem::LastVolume(TBeoIpcMessage& message)
{
    Log(message);
    if (!TBeoIpcClient::IsNotCall(message))
        Result(message, Ints({lastVolume}));
}

void TSystem::VolumeUp(TBeoIpcMessage& message)
{
    Log(message);
    Beoutils::DWriteLn("VolumeUp");
    const auto a = A();
    AdminThread::Invoke(admin, [a] { MLsrvApi::Call(&mlsrv_TBOaudio_VolumeUp, a); });
}

void TSystem::VolumeDn(TBeoIpcMessage& message)
{
    Log(message);
    Beoutils::DWriteLn("VolumeDn");
    const auto a = A();
    AdminThread::Invoke(admin, [a] { MLsrvApi::Call(&mlsrv_TBOaudio_VolumeDn, a); });
}

void TSystem::VolumeChange(TBeoIpcMessage& message)
{
    Log(message);
    if (message.Data().size() == 4)
    {
        const auto value = message.Data()[0];
        AdminThread::Invoke(admin, [this, value] { MLsrvApi::Call(&mlsrv_TBOaudio_VolumeChange, A(), value); });
    }
}

void TSystem::BassChange(TBeoIpcMessage& message)
{
    Change(message, "BassChange", [this](uint8_t v) { MLsrvApi::Call(&mlsrv_TBOaudio_BassChange, A(), v); });
}

void TSystem::TrebleChange(TBeoIpcMessage& message)
{
    Change(message, "TrebleChange", [this](uint8_t v) { MLsrvApi::Call(&mlsrv_TBOaudio_TrebleChange, A(), v); });
}

void TSystem::BalanceChange(TBeoIpcMessage& message)
{
    Change(message, "BalanceChange", [this](uint8_t v) { MLsrvApi::Call(&mlsrv_TBOaudio_BalanceChange, A(), v); });
}

void TSystem::LoudnessChange(TBeoIpcMessage& message)
{
    Change(message, "LoudnessChange", [this](uint8_t v) { MLsrvApi::Call(&mlsrv_TBOaudio_LoudnessChange, A(), v != 0); });
}

void TSystem::Change(TBeoIpcMessage& message, const std::string& text, const std::function<void(uint8_t)>& set)
{
    Log(message);
    Beoutils::DWriteLn(text);
    if (message.Data().size() != 4)
        return;
    const auto value = message.Data()[0];
    AdminThread::Invoke(admin, [&set, value] { set(value); });
}

void TSystem::PcTvDistributing(TBeoIpcMessage& message)
{
    Log(message);
    Beoutils::DWriteLn("PcTvDistributing");
    if (message.Data().size() == 1)
        pcTvDistributing = message.Data()[0] != 0;
}

void TSystem::IpcOpenBlockedFromConfig(TBeoIpcMessage& message)
{
    Log(message);
    Beoutils::DWriteLn("IpcOpenBlockedFromConfig");
    if (message.Data().size() != 1)
        return;
    openBlockedFromConfig = message.Data()[0] != 0;
    Beoutils::DWriteLn(openBlockedFromConfig ? "ConfigBlocked" : "Config not Blocked");
}

void TSystem::IpcShutDown(TBeoIpcMessage& message)
{
    Log(message);
    Beoutils::DWriteLn("ShutDown");
    if (OnShutDown)
        OnShutDown(*this);
    ToblerLog("Calling Application.Terminate");
    applicationTerminate();
}

void TSystem::AMExist(TBeoIpcMessage& message)
{
    Log(message);
    Beoutils::DWriteLn("TSystem.AMExist");
    if (!TBeoIpcClient::IsNotCall(message))
        Result(message, Ints({masterExistC1}));
}

void TSystem::AudioVideoSourceSystemStatus(TBeoIpcMessage& message)
{
    Log(message);
    const auto& d = message.Data();
    if (d.size() < 0xC)
        return;
    const auto map = AudioVideoMap(DotNet::ToInt32(d, 4));
    const auto nav = Nav();
    if (nav == nullptr)
        return;
    const auto p4 = d[8];
    AdminThread::Invoke(admin, [nav, map, p4] { MLsrvApi::Call(&mlsrv_TPCgenericDevice_SendSourceStatus, nav, 2, static_cast<uint8_t>(map), p4, 1, 0); });
    Notify("OnAudioVideoSourceSystemStatus", Ints({message.Sender(), DotNet::ToInt32(d, 0), DotNet::ToInt32(d, 4), DotNet::ToInt32(d, 8)}));
}

void TSystem::RequestOnScreenCapabilities(TBeoIpcMessage& message)
{
    Log(message);
    const auto masterExist = MLsrvApi::Call(&mlsrv_TMLsystem_get_MasterExist, MLsrvApi::Call(&mlsrv_TMLserverAdmin_get_MLsystem, admin));
    AdminThread::Invoke(admin, [masterExist] { MLsrvApi::Call(&mlsrv_TMasterExist_SendProductInfo, masterExist); });
}

void TSystem::DeBlank(TBeoIpcMessage& message)
{
    Log(message);
    const auto& d = message.Data();
    if (d.size() < 4)
        return;
    int v;
    switch (DotNet::ToInt32(d, 0))
    {
    case 0:
        v = 3;
        break;
    case 1:
        v = 1;
        break;
    default:
        v = 0;
        break;
    }
    if (const auto nav = Nav())
        AdminThread::Invoke(admin, [nav, v] { MLsrvApi::Call(&mlsrv_TPCgenericDevice_SendSourceStatus, nav, 0, 0, 1, static_cast<uint8_t>(v), 0); });
}

void TSystem::OnSpeakerMode(TBeoIpcMessage& message)
{
    Log(message);
    const auto& d = message.Data();
    const auto nav = Nav();
    if (d.size() < 4 || nav == nullptr)
        return;
    const auto mode = static_cast<uint8_t>(DotNet::ToInt32(d, 0));
    AdminThread::Invoke(admin, [nav, mode] {
        MLsrvApi::Call(&mlsrv_TPCgenericDevice_SendSourceStatus, nav, 0, 0, 1, 1, mode);
        MLsrvApi::Call(&mlsrv_TPCgenericDevice_SetSpeakerMode, nav, mode);
    });
}

void TSystem::OnScreenConfigUpdated(TBeoIpcMessage& message)
{
    Log(message);
    AdminThread::Invoke(admin, [this] {
        if (const auto sl = MLsrvApi::Call(&mlsrv_TPCsources_get_SLhandler, MLsrvApi::Call(&mlsrv_TMLserverAdmin_get_PCsources, admin)))
            MLsrvApi::Call(&mlsrv_TPCSLhandler_ReadScreenSettings, sl);
        MLsrvApi::Call(&mlsrv_TMLserverAdmin_LoadCompatibility, admin);
    });
}

void TSystem::OnScreenTerminate(TBeoIpcMessage& message)
{
    Log(message);
    const auto nav = Nav();
    if (nav == nullptr)
        return;
    AdminThread::Invoke(admin, [nav] {
        MLsrvApi::Call(&mlsrv_TPCgenericDevice_SetDistributingKeepActivator, nav, 0);
        MLsrvApi::Call(&mlsrv_TPCgenericDevice_SendNavigatorStatus, nav);
    });
}

void TSystem::SystemAudioSettingsChanged(TBeoIpcMessage& message)
{
    Log(message);
    if (message.Data().size() >= 0x18)
        Beoutils::OutputDebugString("We have received a IpcOnAdioSettingsChanged");
}

void TSystem::DrPanic(TBeoIpcMessage& message)
{
    Log(message);
    Beoutils::OutputDebugString("DrPanic");
    if (message.Data().size() != 4)
        return;
    switch (DotNet::ToInt32(message.Data(), 0))
    {
    case 0:
        BoxDebug({0x35});
        Beoutils::OutputDebugString("DrPanic - RESET");
        break;
    case 1:
        BoxDebug({0x32, 0x13, 0xD0});
        Beoutils::OutputDebugString("DrPanic - dump A");
        MLsrvApi::Call(&mlsrv_TTimer_set_Tag, drPanicTimer, 1);
        MLsrvApi::Call(&mlsrv_TTimer_set_Enabled, drPanicTimer, 1);
        drPanicCount = 0;
        break;
    case 2:
        BoxDebug({0x32, 0x13, 0xD6});
        Beoutils::OutputDebugString("DrPanic - dump B");
        MLsrvApi::Call(&mlsrv_TTimer_set_Tag, drPanicTimer, 2);
        MLsrvApi::Call(&mlsrv_TTimer_set_Enabled, drPanicTimer, 1);
        drPanicCount = 0;
        break;
    }
}

void TSystem::BoxDebug(std::initializer_list<uint8_t> data)
{
    const Bytes bytes(data);
    AdminThread::Invoke(admin, [this, &bytes] {
        MLsrvApi::Call(&mlsrv_THWpostOffice_Transmit, MLsrvApi::Call(&mlsrv_TMLserverAdmin_get_PostOffice, admin), mlsrv_UsbService_Wr, mlsrv_UsbObject_Debug, bytes.data(),
            static_cast<int32_t>(bytes.size()));
    });
}

void TSystem::OnGUI(TBeoIpcMessage& message)
{
    Log(message);
    Beoutils::DWriteLn("IPCONGUI");
    Beoutils::DWriteLn("IPCONGUI 1");
    const auto& d = message.Data();
    if (d.size() < 0x48 || DotNet::ToInt32(d, 0) != 1 || onGuiDone == 1)
        return;
    Beoutils::DWriteLn("IPCONGUI 3");
    Sound()[0] = To255(defaultVolume, MLsrvApi::Call(&mlsrv_TBOaudio_get_VolumeMin, A()), MLsrvApi::Call(&mlsrv_TBOaudio_get_VolumeMax, A()));
    UpdateSoundReset(); // +0x1b0 is not updated
    UpdateOption();
    if (RegCU(Beoutils::BeoLinkMedia, "BeoLinkMediaEnabled", 0) == 1)
    {
        Beoutils::RegWriteInteger(HKEY_CURRENT_USER, Beoutils::BeolinkPC, "DefaultPC", 0);
        Beoutils::OutputDebugString("Prevent PcPc to start in BeoMedia Mode");
    }
    const auto defaultPc = RegCU(Beoutils::BeolinkPC, "DefaultPC", 1);
    const auto resuming = RegCU(Beoutils::BeolinkPC, "Resuming", 0);
    if (defaultPc == 1 && resuming != 1)
    {
        if (MLsrvApi::Call(&mlsrv_THWpostOffice_get_Initialised, MLsrvApi::Call(&mlsrv_TMLserverAdmin_get_PostOffice, admin)))
        {
            SendTo("PcPc", "Open", {});
            Beoutils::OutputDebugString("START PcPc!");
        }
        else
        {
            MLsrvApi::Call(&mlsrv_TTimer_set_Enabled, pcPcStartTimer, 0);
            MLsrvApi::Call(&mlsrv_TTimer_set_Interval, pcPcStartTimer, 1000);
            MLsrvApi::Call(&mlsrv_TTimer_set_Enabled, pcPcStartTimer, 1);
            Beoutils::OutputDebugString("START TIMER");
        }
    }
    Beoutils::RegWriteInteger(HKEY_CURRENT_USER, Beoutils::BeolinkPC, "Resuming", 0);
    onGuiDone = 1;
}

// ---- Flash ----

void TSystem::PrepareForFlash(TBeoIpcMessage& message)
{
    Log(message);
    Beoutils::OutputDebugString("Entering  -  PrepareForFlash");
    const int fw = MLsrvApi::Call(&mlsrv_TUSBMLproxy_get_FirmSWver, MLsrvApi::Call(&mlsrv_THWpostOffice_get_USBproxy, MLsrvApi::Call(&mlsrv_TMLserverAdmin_get_PostOffice, admin)));
    Beoutils::OutputDebugString("Actual-firmvare ver read in HW: " + std::to_string(fw));
    Beoutils::RegWriteInteger(HKEY_CURRENT_USER, Beoutils::BeolinkPC, "FirmSWver", fw);
    const std::string file = fw < 0x185 ? "BLA_USB2.HEX" : "BLMEDIA.HEX";
    int result;
    if (fw < 0x50)
        result = 1;
    else
    {
        const auto path = FlashPath(message, file, [&file](const std::string& p, bool local) {
            Beoutils::OutputDebugString(local ? "Flash-file from local-dir used: " + file : "IPC provided flash-file :" + p);
        });
        if (DotNet::FileExists(path))
        {
            const auto line = DotNet::Trim(DotNet::ReadFirstLine(path).value_or(""));
            if (!line.empty() && line[0] == 'V')
            {
                const auto digits = line.substr(1);
                const auto text = digits.size() > 4 ? digits.substr(0, 4) : digits;
                int v;
                const auto fileVersion = DotNet::TryParseHexNumber(text, v) ? v : -1;
                if (fw >= fileVersion)
                    result = 2;
                else
                {
                    Beoutils::RegWriteInteger(HKEY_CURRENT_USER, Beoutils::BeolinkPC, "FirmSWver", fileVersion);
                    result = 5;
                }
            }
            else
                result = 3;
        }
        else
            result = 4;
    }
    SendTo("AdvancedConfigIpc", "OnPrepareForFlash", Ints({result}));
    Beoutils::OutputDebugString("Leaving  -  PrepareForFlash");
}

std::string TSystem::FlashPath(TBeoIpcMessage& message, const std::string& file, const std::function<void(const std::string&, bool)>& log)
{
    const auto& d = message.Data();
    if (d.size() == 0x100)
    {
        const auto end = std::find(d.begin(), d.end(), static_cast<uint8_t>(0));
        const auto given = DotNet::Latin1ToUtf8(d.data(), static_cast<size_t>(end - d.begin()));
        if (!given.empty() && DotNet::FileExists(given))
        {
            const auto path = DotNet::Combine(DotNet::GetDirectoryName(given), file);
            log(path, false);
            return path;
        }
    }
    const auto local = DotNet::Combine(DotNet::GetDirectoryName(DotNet::ProcessPath()), file);
    log(local, true);
    return local;
}

void TSystem::RunFlash(TBeoIpcMessage& message)
{
    Log(message);
    // FlashDebug/FlashDebugExtra/FlashDebugToFile switch debug of the main form/logger in the original.
    RegCU(Beoutils::BeolinkPC, "FlashDebug", 0);
    RegCU(Beoutils::BeolinkPC, "FlashDebugExtra", 0);
    RegCU(Beoutils::BeolinkPC, "FlashDebugToFile", 0);
    ToblerLog("RunFlash");
    const auto fileErrors = RegCU(Beoutils::BeolinkPC, "FlashSimulateFileErrorFreq", 0);
    const auto errors = RegCU(Beoutils::BeolinkPC, "FlashSimulateErrorFreq", 0);
    if (fileErrors > 0 || errors > 0)
        ToblerLog("** FLASH ERRORS WILL BE SIMULATED!");
    flashFile = "";
    const int fw = MLsrvApi::Call(&mlsrv_TUSBMLproxy_get_FirmSWver, MLsrvApi::Call(&mlsrv_THWpostOffice_get_USBproxy, MLsrvApi::Call(&mlsrv_TMLserverAdmin_get_PostOffice, admin)));
    const std::string file = fw < 0x185 ? "BLA_USB2.HEX" : "BLMEDIA.HEX";
    flashFile = FlashPath(message, file, [this, fw](const std::string&, bool local) {
        ToblerLog(local ? "Flash-file from local-dir used: BLA_USB2.HEX"
                  : fw < 0x185 ? "RunFlash-Flash-file used: BLA_USB2.HEX"
                               : "RunFlash-Flash-file used: BLMEDIA.HEX");
    });
    Client().SendAll({Ipc().NameId("MlSource")}, Ipc().NameId("Close"), {});
    SendTo("Video", "ShowPicture", Bytes{0});
    SendTo("Video", "Sound", Bytes{0});
    flashRetries = 0;
    Beoutils::DWriteLn(std::format("RunFlash: TBLactiveFlash fehlt in MLsrv – {} ab 0x{:X} wird nicht geflasht.", flashFile, flashStartAddress));
}

void TSystem::ActivateNewFlash(TBeoIpcMessage& message)
{
    Log(message);
    if (message.Data().size() == 1)
        Beoutils::DWriteLn("ActivateNewFlash: Flash-Funktion des USB-Proxys fehlt in MLsrv.");
}

// ---- Event handlers ----

void TSystem::DeviceAdminStatusChange()
{
    Beoutils::DWriteLn("DeviceAdminStatusChange:");
    UpdateOption();
    UpdateMLDistributing();
}

void TSystem::DeviceAdminRealStandbyDone()
{
    Beoutils::DWriteLn("DeviceAdminRealStandbyDone");
    if (SysConf() == 3 && fDistributing == 0 && MLsrvApi::Call(&mlsrv_TMLcentralSources_GetActiveSource, MLsrvApi::Call(&mlsrv_TMLserverAdmin_get_CentralSources, admin)) == 0)
        SendTo("Video", "ShutDown", {});
}

void TSystem::DeviceAudioMuteChange(bool mute)
{
    Beoutils::DWriteLn("DeviceAudioMuteChange");
    Sound()[5] = mute ? 1 : 0;
    Sound()[6] = MLsrvApi::Call(&mlsrv_TBOaudio_get_HeadphoneMute, A()) ? 1 : 0;
    UpdateSound();
}

void TSystem::DeviceAudioVolumeChange()
{
    Beoutils::DWriteLn("DeviceAudioVolumeChange");
    UpdateSound();
}

void TSystem::DeviceAudioStatusChange()
{
    Beoutils::DWriteLn("DeviceAudioStatusChange");
    UpdateSound();
}

void TSystem::PLConnectChange(bool value)
{
    plConnect = value ? 1 : 0;
    UpdateSound();
}

void TSystem::PostOfficeStatusWarning(int code, const std::string& text)
{
    Beoutils::DWriteLn("PostOfficeStatusWarning: " + text);
    if (!MLsrvApi::Call(&mlsrv_THWpostOffice_get_Connected, MLsrvApi::Call(&mlsrv_TMLserverAdmin_get_PostOffice, admin)) && !ShutDown)
        SendTo("Tobler", "Close", {});
    if (code == 0x18)
    {
        Beoutils::DWriteLn("PostOfficeStatusWarning: Timeout Event");
        postOfficeTimeout = 1;
    }
}

void TSystem::MasterExistResponse(uint8_t address, bool exists)
{
    Beoutils::DWriteLn("MasterExistResponse");
    if (address == mlsrv_MlNode_Am)
    {
        masterExistC1 = exists ? 1 : 0;
        Beoutils::DWriteLn(exists ? "MasterExistResponse - C1 true" : "MasterExistResponse - C1 false");
    }
    else if (address == mlsrv_MlNode_Vm)
    {
        masterExistC0 = exists ? 1 : 0;
        Beoutils::DWriteLn(exists ? "MasterExistResponse - C0 true" : "MasterExistResponse - C0 false");
    }
    Beoutils::DWriteLn(std::format("MasterExistResponse: {} {}", masterExistC1, masterExistC0));
}

void TSystem::OnScreenCapabilitiesResult(uint8_t value)
{
    const auto v = value == 1 ? 1 : 0;
    AdminThread::Invoke(admin, [this, value] { MLsrvApi::Call(&mlsrv_TMLserverAdmin_SetCompatabilityEnabled, admin, value == 1 ? 0 : 1); });
    Notify("OnRequestOnScreenCapabilities", Ints({v}));
}

void TSystem::DeviceSourcesStatusChange()
{
    Beoutils::DWriteLn("DeviceSourcesStatusChange");
    const auto central = MLsrvApi::Call(&mlsrv_TMLserverAdmin_get_CentralSources, admin);
    activator = MLsrvApi::Call(&mlsrv_TMLcentralSources_GetActivator, central) == 1 ? 1 : 0;
    SetPropNotify("Activator", Ints({activator}), "OnActivator");
    const auto running = MLsrvApi::Call(&mlsrv_TMLcentralSources_GetActiveSource, central);
    if (running != 0)
        MLsrvApi::Call(&mlsrv_TTimer_set_Enabled, pcOffTimer, 1);
    if (mixSound != 1)
        return;
    // Original without nil check (if no source runs, FindBySource returns nil).
    if (const auto device = MLsrvApi::Call(&mlsrv_TMLcentralSources_FindBySource, central, running))
    {
        const auto friendlyName = MLsrvApi::String([device](char* buffer, int32_t size) { return MLsrvApi::Call(&mlsrv_TMLgenericDevice_get_FriendlyName, device, buffer, size); });
        if (friendlyName == "A.CD" || friendlyName == "A.TUNER" || friendlyName == "A.TAPE" || friendlyName == "A.AUX")
        {
            AdminThread::Invoke(admin, [this] { MLsrvApi::Call(&mlsrv_TBOaudio_SetSoundSwSource, A(), mlsrv_SoundSwSource_Mix); });
            Beoutils::DWriteLn("MIX-MODE enabled for: " + *friendlyName);
        }
    }
}

void TSystem::PcOffTimer()
{
    Beoutils::DWriteLn("PcOffTimer");
    MLsrvApi::Call(&mlsrv_TTimer_set_Enabled, pcOffTimer, 0);
    SendTo("PcPc", "Close", {});
}

void TSystem::PcPcStartTimer()
{
    MLsrvApi::Call(&mlsrv_TTimer_set_Enabled, pcPcStartTimer, 0);
    if (MLsrvApi::Call(&mlsrv_THWpostOffice_get_Initialised, MLsrvApi::Call(&mlsrv_TMLserverAdmin_get_PostOffice, admin)))
        SendTo("PcPc", "Open", {});
    else
    {
        MLsrvApi::Call(&mlsrv_TTimer_set_Interval, pcPcStartTimer, 1000);
        MLsrvApi::Call(&mlsrv_TTimer_set_Enabled, pcPcStartTimer, 1);
    }
}

void TSystem::DeviceReactivation(mlsrv_TMLgenericDevice* device)
{
    Beoutils::DWriteLn("DeviceReactivation");
    const auto friendlyName =
        MLsrvApi::String([device](char* buffer, int32_t size) { return MLsrvApi::Call(&mlsrv_TMLgenericDevice_get_FriendlyName, device, buffer, size); }).value_or("");
    const std::pair<const char*, const char*> targets[] = {{"A.CD", "MlCd"}, {"A.TUNER", "MlRadio"}, {"A.TAPE", "MlAtape"}, {"TV", "MlTv"},
        {"SAT", "MlSat"}, {"V.TAPE", "MlVtape"}, {"V.DVD", "MlVtape2"}, // as in the original
        {"V.AUX", "MlVaux"}, {"A.AUX", "MlAaux"}, {"V.DOORCAM", "MlDoorcam"}, {"DVD", "MlDvd"}};
    const char* target = nullptr;
    for (const auto& [name, clientName] : targets)
    {
        if (friendlyName == name)
        {
            target = clientName;
            break;
        }
    }
    if (target == nullptr)
        return;
    SendTo(target, "Play", {});
    SendTo(target, "Reactivate", {});
}

void TSystem::NMusicFollow(uint8_t source)
{
    Beoutils::DWriteLn("We have had a ML-source active and now we invoke the Nmusic to follow !");
    const auto pcs = MLsrvApi::Call(&mlsrv_TMLserverAdmin_get_PCsources, admin);
    if (source == mlsrv_MlSource_NMusic)
        AdminThread::Invoke(admin, [pcs] { MLsrvApi::Call(&mlsrv_TPCgenericDevice_ActivateLocallySelected, reinterpret_cast<mlsrv_TPCgenericDevice*>(MLsrvApi::Call(&mlsrv_TPCsources_get_Music, pcs)), 0); });
    else if (source == mlsrv_MlSource_NRadio)
        AdminThread::Invoke(admin, [pcs] { MLsrvApi::Call(&mlsrv_TPCgenericDevice_ActivateLocallySelected, reinterpret_cast<mlsrv_TPCgenericDevice*>(MLsrvApi::Call(&mlsrv_TPCsources_get_Radio, pcs)), 1); });
}

void TSystem::PCDeviceReactivation(mlsrv_TPCgenericDevice* device, int f)
{
    Beoutils::DWriteLn("PCDeviceReactivation.,");
    Bytes buf(0x1D);
    const auto setInt = [&buf](int at, int value) { DotNet::TryWriteBytes(buf, static_cast<size_t>(at), value); };
    const auto name = MLsrvApi::String([device](char* buffer, int32_t size) {
        return MLsrvApi::Call(&mlsrv_TMLServerBaseComponent_get_Name, reinterpret_cast<mlsrv_TMLServerBaseComponent*>(device), buffer, size);
    }).value_or("");
    setInt(0, 1);
    std::optional<std::string> target;
    if (name == "NAVIGATOR")
    {
        const auto v = MLsrvApi::Call(&mlsrv_TPCgenericDevice_get_SlNavigatorValue, device);
        buf[0x10] = MLsrvApi::Call(&mlsrv_TPCgenericDevice_get_WantedSignal, device);
        Beoutils::OutputDebugString("ReactivationSignalWanted-x: " + std::to_string(MLsrvApi::Call(&mlsrv_TPCgenericDevice_get_WantedSignal, device)));
        Beoutils::OutputDebugString("ReactivationSignalWantedTypeChanged-x: " + std::to_string(MLsrvApi::Call(&mlsrv_TPCgenericDevice_get_WantedSignalChanged, device)));
        int sender;
        switch (v)
        {
        case 0:
            sender = 3;
            break;
        case 1:
            sender = 4;
            break;
        case 2:
            sender = 5;
            break;
        case 3:
            sender = 6;
            break;
        default:
            sender = 3;
            break;
        }
        setInt(4, sender);
        setInt(8, v == 1 || v == 2 ? 3 : -1);
        if (v == 2 || v == 3)
        {
            buf[0x11] = MLsrvApi::Call(&mlsrv_TPCgenericDevice_get_WantedSignalChanged, device);
            int video;
            switch (MLsrvApi::Call(&mlsrv_TPCgenericDevice_get_ScreenFormat, device))
            {
            case 3:
                video = 8;
                break;
            case 4:
                video = 5;
                break;
            case 5:
                video = 6;
                break;
            case 6:
                video = 7;
                break;
            default:
                video = 4;
                break;
            }
            setInt(0xC, video);
        }
        else
            setInt(0xC, 4);
        target = "PcNavigator";
    }
    else
    {
        const auto pcs = MLsrvApi::Call(&mlsrv_TMLserverAdmin_get_PCsources, admin);
        if (f == 0)
        {
            const auto nm = reinterpret_cast<mlsrv_TPCgenericDevice*>(MLsrvApi::Call(&mlsrv_TPCsources_get_Music, pcs));
            const auto nr = reinterpret_cast<mlsrv_TPCgenericDevice*>(MLsrvApi::Call(&mlsrv_TPCsources_get_Radio, pcs));
            setInt(4, 3);
            Beoutils::DWriteLn("Det er her vi skal sætte ind");
            Beoutils::DWriteLn("Activator1 er: " + std::to_string(nMusicProxy != nullptr ? nMusicProxy->DeviceActivator() : 0));
            Beoutils::DWriteLn("Activator2 er: " + std::to_string(MLsrvApi::Call(&mlsrv_TPCgenericDevice_get_Activator, nm)));
            Beoutils::DWriteLn("Position-store er: " + std::to_string(MLsrvApi::Call(&mlsrv_TPCgenericDevice_get_PositionStore, nm)));
            if (name == "N.MUSIC" && MLsrvApi::Call(&mlsrv_TPCgenericDevice_get_Activator, nm) == 2)
            {
                setInt(4, 7);
                setInt(0x15, MLsrvApi::Call(&mlsrv_TPCgenericDevice_get_PositionStore, nm));
            }
            else if (name == "N.RADIO" && MLsrvApi::Call(&mlsrv_TPCgenericDevice_get_Activator, nr) == 2)
            {
                setInt(4, 7);
                setInt(0x15, MLsrvApi::Call(&mlsrv_TPCgenericDevice_get_PositionStore, nr));
            }
            setInt(0x19, -1);
            if (name == "N.MUSIC")
            {
                if (MLsrvApi::Call(&mlsrv_TPCgenericDevice_get_LinkConnectSender, nm) == mlsrv_MlNode_Vm)
                {
                    setInt(0x19, 1);
                    if (nMusicProxy != nullptr)
                        nMusicProxy->RequestInfoTags();
                }
            }
            else if (name == "N.RADIO")
            {
                if (MLsrvApi::Call(&mlsrv_TPCgenericDevice_get_LinkConnectSender, nr) == mlsrv_MlNode_Vm)
                {
                    setInt(0x19, 1);
                    if (nRadioProxy != nullptr)
                        nRadioProxy->RequestInfoTags();
                }
            }
        }
        else if (f == 1)
            setInt(4, 2);
        else
            setInt(4, -1);
        const std::pair<const char*, const char*> targets[] = {
            {"PC", "PcPc"}, {"CD", "PcCd"}, {"N.MUSIC", "PcNetMusic"}, {"N.RADIO", "PcNetRadio"}, {"DVD", "PcDvd"}, {"TV", "PcTv"}};
        for (const auto& [deviceName, clientName] : targets)
        {
            if (name == deviceName)
            {
                target = clientName;
                break;
            }
        }
        Bytes sourceOpen;
        if (target && ClientExists(*target))
            sourceOpen = GetProperty(*target, "SourceOpen", 0x19);
        else if (ClientExists("PcNavigator"))
            sourceOpen = GetProperty("PcNavigator", "AudioVideoChanged", 0x19);
        else
            sourceOpen = Bytes(0x19);
        setInt(8, DotNet::ToInt32(sourceOpen, 4));
        setInt(0xC, DotNet::ToInt32(sourceOpen, 8));
    }
    if (target)
        SendTo(*target, "Reactivate", buf);
    UpdateMLDistributing();
}

void TSystem::FanStatus(const Bytes& b)
{
    if (MLsrvApi::Call(&mlsrv_TMLserverAdmin_get_BeoLinkMediaEnabled, admin) != 0)
        return;
    const auto mode = RegCU(Beoutils::BeoLinkMedia, "BM5FAN-Control", 0);
    const int b0 = b.size() > 0 ? b[0] : 0;
    const int b1 = b.size() > 1 ? b[1] : 0;
    Beoutils::OutputDebugString(std::format("FAN-STATUS1:{} FAN-STATUS1:{}", b0, b1));
    if (mode != 1)
        return;
    Beoutils::RegWriteInteger(HKEY_LOCAL_MACHINE, TempMon, "TempCPU", b0);
    if (b1 == 0xFF)
    {
        temperature[4] = 0xFF;
        Beoutils::RegWriteInteger(HKEY_LOCAL_MACHINE, TempMon, "FanSpeed", 0xFF);
        Beoutils::OutputDebugString("FAN-speed is UNDEFINED");
    }
    else
    {
        temperature[4] = b1 * 10;
        Beoutils::RegWriteInteger(HKEY_LOCAL_MACHINE, TempMon, "FanSpeed", temperature[4]);
        Beoutils::OutputDebugString("FAN-speed is changed to " + std::to_string(temperature[4]) + " rpm");
    }
}

void TSystem::MLSystemRestart()
{
    SendTo("SourceControl", "MLSystemRestart", Ints({10000}));
    Beoutils::OutputDebugString("MLSystemRestart");
}

void TSystem::DrPanicTimer()
{
    drPanicCount++;
    if (drPanicCount < 4)
    {
        if (MLsrvApi::Call(&mlsrv_TTimer_get_Tag, drPanicTimer) == 1)
            BoxDebug({0x32, 0x13, 0xD0});
        else if (MLsrvApi::Call(&mlsrv_TTimer_get_Tag, drPanicTimer) == 2)
            BoxDebug({0x32, 0x13, 0xD6});
        else
            MLsrvApi::Call(&mlsrv_TTimer_set_Enabled, drPanicTimer, 0);
    }
    else
    {
        drPanicCount = 0;
        MLsrvApi::Call(&mlsrv_TTimer_set_Enabled, drPanicTimer, 0);
    }
}

void TSystem::FanTimer()
{
    temperature[0] = 0;
    const auto postOffice = MLsrvApi::Call(&mlsrv_TMLserverAdmin_get_PostOffice, admin);
    if (RegCU(Beoutils::BeoLinkMedia, "BM5FANTestMode", 0) == 1 || !MLsrvApi::Call(&mlsrv_THWpostOffice_get_Initialised, postOffice)
        || MLsrvApi::Call(&mlsrv_TUSBMLproxy_get_FirmSWver, MLsrvApi::Call(&mlsrv_THWpostOffice_get_USBproxy, postOffice)) < 0x185)
        return;
    const auto mode = RegCU(Beoutils::BeoLinkMedia, "BM5FAN-Control", 0);
    Beoutils::DWriteLn("FAN-timer service routine");
    MLsrvApi::Call(&mlsrv_TTimer_set_Enabled, fanTimer, 0);
    const auto r = [](const std::string& name, int def) { return RegCU(Beoutils::BeoLinkMedia, name, def); };
    const auto warn = [](const std::string& text, int cpu, int hdd) {
        Beoutils::DWriteLn(text);
        Beoutils::OutputDebugString(text);
        Beoutils::DWriteLn("TempCPU: " + std::to_string(cpu));
        Beoutils::DWriteLn("TempHDD: " + std::to_string(hdd));
    };
    auto f = fan;
    if (mode == 1)
    {
        const auto cpu = RegLM("TempCPU", 0);
        const auto hdd = RegLM("TempHDD", 0);
        Beoutils::DWriteLn("Actual TempCPU: " + std::to_string(cpu));
        Beoutils::DWriteLn("Actual TempHDD: " + std::to_string(hdd));
        const int iCpu = r("IdealTempCPU", 0x25), hCpu = r("HysTempCPU", 5), mCpu = r("MaxTempCPU", 0x2F);
        const int iHdd = r("IdealTempHDD", 0x25), hHdd = r("HysTempHDD", 5), mHdd = r("MaxTempHDD", 0x2F);
        const auto lastCpu = temperature[3];
        const auto lastHdd = temperature[1];
        if (cpu < 5 || hdd < 5)
        {
            warn("WARNING: Invalid/Low Temp", cpu, hdd);
            f = 0xFF;
        }
        else if (cpu > mCpu || hdd > mHdd)
        {
            warn("WARNING: High Temp", cpu, hdd);
            f = 0xFF;
        }
        else if (iCpu - hCpu > cpu && iHdd - hHdd > hdd)
            f = 0;
        else if (iCpu + hCpu < cpu || iHdd + hHdd < hdd)
        {
            if (cpu >= lastCpu || hdd >= lastHdd)
                f += 25;
        }
        else if (iCpu - hCpu > lastCpu && iHdd - hHdd > lastHdd)
            f = 0x80;
        else if (lastCpu == cpu && lastHdd == hdd)
            f -= static_cast<int>(std::nearbyint((mCpu + mHdd) / (2.0 * (hCpu + hHdd)))); // Math.Round: to even
        else
            f += static_cast<int>(std::nearbyint((mCpu + mHdd) / (2.0 * (hCpu + hHdd)) * ((cpu - lastCpu) + (hdd - lastHdd)) * 2.55));
        f = std::clamp(f, 0, 255);
        temperature[0] = 1;
        temperature[1] = hdd;
        temperature[3] = cpu;
    }
    else if (mode == 0)
    {
        const auto cpu = RegLM("TempCPU", 0);
        const auto caseTemp = RegLM("TempCase", 0);
        const auto hdd = RegLM("TempHDD", 0);
        Beoutils::DWriteLn("Actual TempCPU: " + std::to_string(cpu));
        Beoutils::DWriteLn("Actual TempCase: " + std::to_string(caseTemp));
        Beoutils::DWriteLn("Actual TempHDD: " + std::to_string(hdd));
        const int iCpu = r("IdealTempCPU", 0x1E), hCpu = r("HysTempCPU", 5), mCpu = r("MaxTempCPU", 0x2D);
        const int iCase = r("IdealTempCase", 0x1E), hCase = r("HysTempCase", 5), mCase = r("MaxTempCase", 0x2D);
        const int iHdd = r("IdealTempHDD", 0x1E), hHdd = r("HysTempHDD", 5), mHdd = r("MaxTempHDD", 0x28);
        if (cpu < 5 || caseTemp < 5 || hdd < 5)
        {
            warn("WARNING: Invalid/Low Temp", cpu, hdd);
            Beoutils::DWriteLn("TempCase: " + std::to_string(caseTemp));
            f = 0x64;
        }
        else if (cpu > mCpu || caseTemp > mCase || hdd > mHdd)
        {
            warn("WARNING: High Temp", cpu, hdd);
            Beoutils::DWriteLn("TempCase: " + std::to_string(caseTemp));
            f = 0x64;
        }
        else if (cpu < iCpu - hCpu && caseTemp < iCase - hCase && hdd < iHdd - hHdd)
            f = 0;
        else if (cpu > iCpu + hCpu || caseTemp > iCase + hCase || hdd > iHdd + hHdd)
            f = 0x32;
        temperature[0] = 1;
        temperature[1] = hdd;
        temperature[2] = caseTemp;
        temperature[3] = cpu;
        temperature[4] = f * 100 / 255;
        Beoutils::DWriteLn("FAN-speed: " + std::to_string(temperature[4]) + " %");
    }
    fan = f;
    SetPropNotify("TemperatureStatus", Ints(temperature), "OnTemperatureStatus");
    const auto value = static_cast<uint8_t>(f);
    AdminThread::Invoke(admin, [postOffice, value] { MLsrvApi::Call(&mlsrv_THWpostOffice_Transmit, postOffice, mlsrv_UsbService_Wr, mlsrv_UsbObject_FanControl, &value, 1); });
    MLsrvApi::Call(&mlsrv_TTimer_set_Enabled, fanTimer, 1);
}

} // namespace BeoIpcML
