// C++ port of MlSource.cs.
#include "MlSource.h"

#include "Beoutils.h"

#include <algorithm>
#include <exception>
#include <format>

namespace BeoIpcML {

namespace {

void Stub()     // 0x42038b0 / 0x42038b4
{
}

void KeyStub(uint8_t) // 0x42038b8
{
}

} // namespace

TMlSource::TMlSource(TBeoIpc& ipc, mlsrv_TMLserverAdmin* admin, std::function<void(std::function<void()>)> post,
    const std::string& clientName, const std::string& clientTypes)
    : TIpcSource(ipc, clientName, ";MlSource" + clientTypes), admin(admin), post(std::move(post))
{
    // Ctor 0x42016a8.
    ExitOnOpen = false;
    AddCommand("Reactivate", [this](TBeoIpcMessage& m) { Reactivate(m); }); // second registration; TIpcSource.IpcReactivate (0x41ee708) stays in effect
    NextOpenKind = 2;
    const int start[] = {-1, -1, -1, 1, -1, -1, -1, -1};
    for (auto i = 0; i < static_cast<int>(std::size(start)); i++)
        SetStatus(i, start[i]);
    Status[0x20] = 0;
    ResetStatusCache();
    PlayEvent = StopEvent = StepUpEvent = StepDownEvent = WindEvent = RewindEvent = Event488 = Event498 = Stub;
    Event4A0 = Stub;
    KeyEvent = KeyStub;
    mixSound = Beoutils::RegReadInteger(HKEY_CURRENT_USER, Beoutils::BeolinkPC, "MixSound", 0);
    blankTimer = MLsrvApi::Call(&mlsrv_TTimer_Create);
    MLsrvApi::Call(&mlsrv_TTimer_set_Enabled, blankTimer, 0);
    blankInterval = 5000;
    MLsrvApi::Call(&mlsrv_TTimer_set_Interval, blankTimer, 5000);
    MLsrvApi::Call(&mlsrv_TTimer_OnTimer,
        blankTimer, [](void* context) {
            MLsrvApi::Callback([&] {
                auto self = static_cast<TMlSource*>(context);
                self->post([self] { self->BlankTimerEvent(); });
            });
        },
        this);
    BlankActive = false;
    closeLocked = false;
}

TMlSource::~TMlSource()
{
    MLsrvApi::Call(&mlsrv_TTimer_Destroy, blankTimer);
}

void TMlSource::SetType12(int)
{
}

int TMlSource::ActivatorMap(int activator)
{
    switch (activator)
    {
    case 1:
        return 2;
    case 0:
        return -1;
    case 2:
        return 7;
    case 3:
        return 0;
    default:
        return -1;
    }
}

void TMlSource::ResetStatusCache()
{
    for (auto i = 0; i < 8; i++)
        DotNet::TryWriteBytes(statusCache, static_cast<size_t>(i) * 4, -1);
    statusCache[0x20] = 0;
    videoCache[0] = videoCache[1] = -1;
    audioCache[0] = audioCache[1] = -1;
    LastPosition = -1;
}

void TMlSource::ApplyType12()
{
    const auto t = GetType12Bits();
    if (t == 0xFF)
        return;
    if (t == 1)
        SetType12(1);
    if (t == 2)
        SetType12(2);
    if (t == 3)
        SetType12(1);
}

void TMlSource::IpcOpen(TBeoIpcMessage& message)
{
    NextOpenKind = 1;
    if (ExitOnOpen && KeyEvent && IsVideoName())
    {
        KeyEvent(mlsrv_Beo4Key_Exit);
        ExitOnOpen = false;
    }
    TIpcSource::IpcOpen(message);
    if (Active != 0)
    {
        Beoutils::DWriteLn("ReOpen");
        OpenKind = 1;
        ApplyType12();
        UpdateVideo();
        PictureBlank(false, -1);
    }
}

void TMlSource::IpcClose(TBeoIpcMessage& message)
{
    Beoutils::DWriteLn("IpcCLose 2");
    if (!CloseLocked())
        TIpcSource::IpcClose(message);
}

void TMlSource::DoOpen()
{
    Beoutils::OutputDebugString("TMlSource.DoOpen - A");
    BlankPending = false;
    Active = GetDeviceActive();
    SetQuietly("Active", Ints({Active}));
    if (Active == 1)
    {
        Beoutils::OutputDebugString("TMlSource.DoOpen - B");
        const auto activator = ActivatorMap(GetDeviceActivator());
        const auto position = GetDevicePosition();
        Beoutils::OutputDebugString(std::format("*** Generation OnOpen with Activator={}, Postion={}", activator, position));
        Notify("OnOpen", Ints({activator, 1, position}));
        if (OnOpen)
            OnOpen(*this);
    }
    else
    {
        SetDeviceActive(1);
        Beoutils::OutputDebugString("TMlSource.DoOpen - C");
    }
}

void TMlSource::DoClose()
{
    if (CloseLocked())
        return;
    Active = GetDeviceActive();
    SetQuietly("Active", Ints({Active}));
    if (!BlankActive)
        PictureBlank(true, -1);
    if (Active == 0)
    {
        Display.fill(0);
        Notify("OnClose", Ints({1}));
        ResetStatusCache();
        if (OnClose)
            OnClose(*this);
    }
    else
    {
        SetDeviceActive(0);
    }
}

void TMlSource::IpcControl(TBeoIpcMessage& message)
{
    Log(message);
    const auto conf = MLsrvApi::Call(&mlsrv_TMLsystem_get_SystemConfiguration, MLsrvApi::Call(&mlsrv_TMLserverAdmin_get_MLsystem, admin));
    const auto nav = MLsrvApi::Call(&mlsrv_TPCsources_get_Navigator, MLsrvApi::Call(&mlsrv_TMLserverAdmin_get_PCsources, admin));
    const auto direct =
        conf == 5 || (conf == 7 && !(nav != nullptr && MLsrvApi::Call(&mlsrv_TPCgenericDevice_get_IsActive, reinterpret_cast<mlsrv_TPCgenericDevice*>(nav))));
    const auto name = message.Name();
    const auto is = [&](const char* command) { return name == Ipc().NameId(command); };
    if (direct)
    {
        int code;
        if (is("StepUp"))
            code = 0x1E;
        else if (is("StepDown"))
            code = 0x1F;
        else if (is("Wind"))
            code = mlsrv_Beo4Key_Wind;
        else if (is("Rewind"))
            code = mlsrv_Beo4Key_Rewind;
        else if (is("Play"))
            code = mlsrv_Beo4Key_Play;
        else if (is("Stop"))
            code = mlsrv_Beo4Key_Stop;
        else if (is("Digit") && message.Data().size() == 16 && static_cast<uint32_t>(DotNet::ToInt32(message.Data(), 8)) <= 9)
            code = DotNet::ToInt32(message.Data(), 8);
        else
            return;
        AdminThread::Invoke(admin, [this, code] {
            MLsrvApi::Call(&mlsrv_TMLsystem_SendIRsimul, MLsrvApi::Call(&mlsrv_TMLserverAdmin_get_MLsystem, admin), mlsrv_MlNode_Vm, mlsrv_MlNode_Am,
                static_cast<uint8_t>(code), 1, 0);
        });
        return;
    }
    if (is("Play"))
        IpcPlay(message);
    else if (is("Stop"))
        IpcStop(message);
    else if (is("StepUp"))
        IpcStepUp(message);
    else if (is("StepDown"))
        IpcStepDown(message);
    else if (is("Wind"))
        IpcWind(message);
    else if (is("Rewind"))
        IpcRewind(message);
    else if (is("Digit"))
        IpcDigit(message);
    else if (is("ControlYellow"))
        IpcControlYellow(message);
    else if (is("ControlRed"))
        IpcControlRed(message);
    else if (is("ControlBlue"))
        IpcControlBlue(message);
    else if (is("ControlGreen"))
        IpcControlGreen(message);
    else if (is("Language"))
        IpcLanguage(message);
    else if (is("Random"))
        IpcRandom(message);
    else if (is("ShiftDigit"))
        IpcShiftDigit(message);
}

void TMlSource::IpcPlay(TBeoIpcMessage&)
{
    if (GetDeviceActive() != 0 && PlayEvent)
        KeyEvent(mlsrv_Beo4Key_Play);
}

void TMlSource::IpcStop(TBeoIpcMessage&)
{
    if (GetDeviceActive() != 0 && StopEvent)
        KeyEvent(mlsrv_Beo4Key_Stop);
}

void TMlSource::IpcStepUp(TBeoIpcMessage&)
{
    if (GetDeviceActive() == 0 || !StepUpEvent)
        return;
    StepVideo();
    StepUpEvent();
}

void TMlSource::IpcStepDown(TBeoIpcMessage&)
{
    if (GetDeviceActive() == 0 || !StepDownEvent)
        return;
    StepVideo();
    StepDownEvent();
}

void TMlSource::StepVideo()
{
    if (IsVideoName())
    {
        MLsrvApi::Call(&mlsrv_TBOaudio_VideoSourceSelected, MLsrvApi::Call(&mlsrv_TMLserverAdmin_get_BOaudio, admin));
        Sleep(200);
    }
    if (!IsOwnName("MlDvd") && !IsOwnName("MlVaux") && !IsOwnName("MlSat"))
        PictureBlank(true, 800);
}

void TMlSource::IpcWind(TBeoIpcMessage&)
{
    if (GetDeviceActive() != 0 && WindEvent)
        KeyEvent(mlsrv_Beo4Key_Wind);
}

void TMlSource::IpcRewind(TBeoIpcMessage&)
{
    if (GetDeviceActive() != 0 && RewindEvent)
        KeyEvent(mlsrv_Beo4Key_Rewind);
}

void TMlSource::IpcDigit(TBeoIpcMessage& message)
{
    Beoutils::DWriteLn("IpcDigit");
    if (message.Data().size() != 16 || GetDeviceActive() == 0)
        return;
    if (IsVideoName())
    {
        MLsrvApi::Call(&mlsrv_TBOaudio_VideoSourceSelected, MLsrvApi::Call(&mlsrv_TMLserverAdmin_get_BOaudio, admin));
        Sleep(200);
    }
    SetDevicePosition(DotNet::ToInt32(message.Data(), 8));
}

void TMlSource::IpcLanguage(TBeoIpcMessage&)
{
    if (GetDeviceActive() == 0 || !KeyEvent)
        return;
    ExitOnOpen = true;
    KeyEvent(mlsrv_Beo4Key_Language);
}

void TMlSource::IpcShiftDigit(TBeoIpcMessage& message)
{
    if (message.Data().size() != 16)
        return;
    if (GetDeviceActive() != 0 && KeyEvent)
        KeyEvent(static_cast<uint8_t>(0xC0 + message.Data()[8]));
}

void TMlSource::KeyIfActive(uint8_t key)
{
    if (GetDeviceActive() != 0 && KeyEvent)
        KeyEvent(key);
}

void TMlSource::ClientOpened()
{
    const auto path = DotNet::GetFullPath(DotNet::ProcessPath());
    Ipc().RegisterApplication(Client().ClientName(), path);
    TIpcSource::ClientOpened();
}

void TMlSource::IpcAudio(TBeoIpcMessage& message)
{
    TIpcSource::IpcAudio(message);
    const auto& d = message.Data();
    const auto dword = [&](size_t at) { return d.size() >= at + 4 ? DotNet::ToInt32(d, at) : 0; };
    if (dword(0) == 1)
    {
        Beoutils::DWriteLn("IpcAudio fra Tobler - TYPE-1");
        Type12 = 1;
        SetType12(1);
        SoundToVideo(1);
        AudioTypeByIpc = true;
    }
    else if (dword(4) == 1)
    {
        Beoutils::DWriteLn("IpcAudio fra Tobler - TYPE-2");
        Type12 = 2;
        SetType12(2);
        SoundToVideo(0);
        AudioTypeByIpc = true;
    }
}

void TMlSource::IpcPlayFile(TBeoIpcMessage& message)
{
    TIpcSource::IpcPlayFile(message);
    const auto& data = message.Data();
    if (data.size() < 0x100)
        return;
    const auto end = std::find(data.begin(), data.end(), uint8_t{0});
    const auto text = DotNet::Latin1ToUtf8(data.data(), static_cast<size_t>(end - data.begin()));
    Beoutils::DWriteLn("AutoPlay " + text);
}

void TMlSource::DeviceStatusChange()
{
    const auto audio = MLsrvApi::Call(&mlsrv_TMLserverAdmin_get_BOaudio, admin);
    const auto system = MLsrvApi::Call(&mlsrv_TMLserverAdmin_get_MLsystem, admin);
    const auto device = GetDeviceActive();
    if (Active == 0 && device == 1 && IsVideoSource() == 1)
        MLsrvApi::Call(&mlsrv_TBOaudio_VideoSourceSelected, audio);
    if (Active == 1 && device == 0 && IsVideoSource() == 1)
        MLsrvApi::Call(&mlsrv_TBOaudio_VideoSourceSelected, audio);
    if (GetDeviceActive() == 0)
    {
        // Branch 0x4203135.
        if (Active == 1)
        {
            MLsrvApi::Call(&mlsrv_TTimer_set_Enabled, blankTimer, 0);
            DoClose();
            if (MLsrvApi::Call(&mlsrv_TMLsystem_IsConf1or6WithoutOptionsProgramming, system))
            {
                const auto pcTvActive = DotNet::ToInt32(GetProperty("PcTv", "Active", 4), 0);
                try
                {
                    if (MLsrvApi::Call(&mlsrv_TMLcentralSources_GetActiveSource, MLsrvApi::Call(&mlsrv_TMLserverAdmin_get_CentralSources, admin)) == 0
                        && pcTvActive == 0)
                    {
                        Beoutils::DWriteLn("ShutDown XXXZZ");
                        SendTo("Video", "ShutDown", {});
                    }
                }
                catch (const std::exception&)
                {
                    // swallowed as in the original
                }
            }
        }
        return;
    }

    GetDeviceStatus();
    // Assumption: these texts go to OutputDebugString (output path not read).
    Beoutils::OutputDebugString("KLU-Type12:= " + std::to_string(Type12));
    Beoutils::OutputDebugString("DeviceStatusChange - FTVCardPresent...: " + std::to_string(MLsrvApi::Call(&mlsrv_TMLsystem_get_LocalTVavailable, system) ? 1 : 0));
    Beoutils::OutputDebugString("DeviceStatusChange - FVideoMode...: " + std::to_string(FVideoMode));
    Beoutils::OutputDebugString("DeviceStatusChange-Type12:= " + std::to_string(Type12));
    Beoutils::OutputDebugString(GetAVflag() != 0 ? "GetAVflag er TRUE" : "GetAVflag er FALSE");
    if (MLsrvApi::Call(&mlsrv_TMLsystem_get_LocalTVavailable, system) && FVideoMode > 0 && GetAVflag() == 0)
    {
        Ipc().Launch("Video", "", 30000);
        Beoutils::OutputDebugString("Ipc.Launch - VIDEO");
    }
    if (Active == 0)
    {
        BlankPending = false;
        PictureBlank(true, IsOwnName("PcTv") ? 1000 : 6000);
        if (IsVideoName())
            MLsrvApi::Call(&mlsrv_TBOaudio_VideoSourceSelected, audio);
        DoOpen();
        OpenKind = NextOpenKind;
        NextOpenKind = 2;
    }
    if (Status != statusCache)
    {
        if (GetStatus(Position) != LastPosition)
        {
            if (IsVideoSource() == 1)
                MLsrvApi::Call(&mlsrv_TBOaudio_VideoSourceSelected, audio);
            LastPosition = GetStatus(Position);
            PictureBlank(true, 600);
            BlankActive = true;
        }
        UpdateStatus();
        if (GetStatus(Blanking) == 0 && BlankPending && !BlankActive)
        {
            PictureBlank(false, 800);
            BlankActive = true;
            BlankPending = false;
        }
        if (GetStatus(Blanking) == 1)
            BlankPending = true;
        statusCache = Status;
    }
    Video[0] = FVideoMode;
    if (Video != videoCache)
    {
        UpdateVideo();
        videoCache = Video;
    }
    ConvertType12ToAudio();
    if (Audio != audioCache)
    {
        UpdateAudio();
        audioCache = Audio;
        const auto activator = DotNet::ToInt32(GetProperty("System", "Activator", 4), 0);
        if (activator == 1 && Type12 == 2)
        {
            FVideoMode = 0;
            UpdateVideo();
        }
    }
}

void TMlSource::KeyToCommand(uint8_t code)
{
    Beoutils::DWriteLn("COOOOOOOOM2");
    const auto [command, value] = KeyCommand(code);
    const auto data = Ints({2, Client().Id(), value, 0});
    Client().Send(Client().Id(), Ipc().NameId(command), data);
}

std::pair<std::string, int> TMlSource::KeyCommand(uint8_t code)
{
    if (code <= 0x09)
        return {"Digit", code};
    switch (code)
    {
    case 0x1E:
        return {"StepUp", code};
    case 0x1F:
        return {"StepDown", code};
    case mlsrv_Beo4Key_Rewind:
        return {"Rewind", code};
    case mlsrv_Beo4Key_Wind:
        return {"Wind", code};
    case mlsrv_Beo4Key_Play:
        return {"Play", code};
    case mlsrv_Beo4Key_Stop:
        return {"Stop", code};
    case 0x5C:
        return {"Menu", code};
    case mlsrv_Beo4Key_Exit:
        return {"Exit", code};
    }
    if (code >= 0xC0 && code <= 0xC9)
        return {"ShiftDigit", code - 0xC0};
    switch (code)
    {
    case mlsrv_Beo4Key_Yellow:
        return {"ControlYellow", code};
    case mlsrv_Beo4Key_Green:
        return {"ControlGreen", code};
    case mlsrv_Beo4Key_Blue:
        return {"ControlBlue", code};
    case mlsrv_Beo4Key_Red:
        return {"ControlRed", code};
    default:
        return {"SourceControl", code};
    }
}

void TMlSource::UpdateVideo()
{
    Beoutils::DWriteLn("UpdateVideo");
    const auto central = MLsrvApi::Call(&mlsrv_TMLserverAdmin_get_CentralSources, admin);
    if (FVideoMode == 0)
    {
        SendTo("Video", "Close", {});
        TIpcSource::UpdateVideo();
    }
    else if (!MLsrvApi::Call(&mlsrv_TMLsystem_IsConf1or6WithoutOptionsProgramming, MLsrvApi::Call(&mlsrv_TMLserverAdmin_get_MLsystem, admin))
             && MLsrvApi::Call(&mlsrv_TMLcentralSources_GetActivator, central) == 0 && MLsrvApi::Call(&mlsrv_TMLcentralSources_GetActiveSource, central) != 0
             && FVideoMode == 1)
    {
        SendTo("Video", "Open", Ints({FVideoMode}));
    }
    else
    {
        SendTo("Video", "Open", Ints({FVideoMode, OpenKind}));
        TIpcSource::UpdateVideo();
    }
}

void TMlSource::ConvertType12ToAudio()
{
    Beoutils::DWriteLn("ConvertType12ToAudio");
    switch (Type12)
    {
    case -1:
        Beoutils::DWriteLn("Default audio type");
        Audio[0] = 1;
        Audio[1] = 1;
        break;
    case 1:
        Beoutils::DWriteLn("ConvertType12ToAudio type 1");
        Audio[0] = 1;
        Audio[1] = 0;
        break;
    case 2:
        Beoutils::DWriteLn("ConvertType12ToAudio type 2");
        Audio[0] = 0;
        Audio[1] = 1;
        break;
    case 3:
        if (!AudioTypeByIpc)
            break;
        AudioTypeByIpc = false;
        ToggleAudioType();
        break;
    }
}

void TMlSource::ToggleAudioType()
{
    audioCompare[0] = 1;
    if (Audio[0] == audioCompare[0] && Audio[1] == audioCompare[1])
    {
        Audio[0] = 0;
        Audio[1] = 1;
        AdminThread::Invoke(admin, [this] { MLsrvApi::Call(&mlsrv_TBOaudio_SetSoundSwSource, MLsrvApi::Call(&mlsrv_TMLserverAdmin_get_BOaudio, admin), mlsrv_SoundSwSource_MasterLink); });
        UpdateAudio();
        audioCache = Audio;
        Beoutils::DWriteLn("skift til TYPE 2000");
    }
    else
    {
        Audio[0] = 1;
        Audio[1] = 0;
        AdminThread::Invoke(admin, [this] { MLsrvApi::Call(&mlsrv_TBOaudio_SetSoundSwSource, MLsrvApi::Call(&mlsrv_TMLserverAdmin_get_BOaudio, admin), mlsrv_SoundSwSource_PcInput); });
        UpdateAudio();
        audioCache = Audio;
        Beoutils::DWriteLn("skift til TYPE 1000");
    }
}

void TMlSource::PictureBlank(bool blank, int milliseconds)
{
    SetStatus(Blanking, blank ? 1 : 0);
    SendTo("Video", "PictureBlank", Ints({blank ? 1 : 0}));
    if (milliseconds != -1 && blank)
    {
        Beoutils::DWriteLn("FBlankTimer Start");
        MLsrvApi::Call(&mlsrv_TTimer_set_Interval, blankTimer, milliseconds);
        MLsrvApi::Call(&mlsrv_TTimer_set_Enabled, blankTimer, 1);
    }
    else
    {
        MLsrvApi::Call(&mlsrv_TTimer_set_Enabled, blankTimer, 0);
    }
}

void TMlSource::BlankTimerEvent()
{
    Beoutils::DWriteLn("BlankTimerEvent");
    MLsrvApi::Call(&mlsrv_TTimer_set_Enabled, blankTimer, 0);
    SetStatus(Blanking, 0);
    SendTo("Video", "PictureBlank", Ints({0}));
    BlankActive = false;
    SetPropNotify(Ipc().NameId("System"), Ipc().NameId("ListenIn"), Ipc().NameId("OnDummy"), Ints({0}));
}

void TMlSource::Reactivate(TBeoIpcMessage& message)
{
    Log(message);
    Beoutils::DWriteLn(DotNet::TypeName(typeid(*this)) + ".Reactivate");
    const auto context = FVideoMode == 0 ? 0 : 2;
    if (Active == 0)
        return;
    if (IsVideoSource() == 1)
        MLsrvApi::Call(&mlsrv_TBOaudio_VideoSourceSelected, MLsrvApi::Call(&mlsrv_TMLserverAdmin_get_BOaudio, admin));
    Beoutils::DWriteLn("IrReOpen");
    SendTo("Video", "Open", Ints({FVideoMode, context}));
    PictureBlank(false, -1);
    ApplyType12();
}

void TMlSource::ApplyMixSound()
{
    if (mixSound != 1 || Type12 != 2)
        return;
    Sleep(1000);
    SoundToVideo(0);
    AdminThread::Invoke(admin, [this] { MLsrvApi::Call(&mlsrv_TBOaudio_SetSoundSwSource, MLsrvApi::Call(&mlsrv_TMLserverAdmin_get_BOaudio, admin), mlsrv_SoundSwSource_Mix); });
}

namespace MlDevice {

int Active(mlsrv_TMLgenericDevice* g)
{
    return g != nullptr && MLsrvApi::Call(&mlsrv_TMLgenericDevice_get_Active, g) ? 1 : 0;
}

int Type12Bits(mlsrv_TMLgenericDevice* g)
{
    return g != nullptr ? MLsrvApi::Call(&mlsrv_TMLgenericDevice_GetLinkBits, g) : 0;
}

void SetActive(mlsrv_TMLserverAdmin* admin, mlsrv_TMLgenericDevice* g, int value)
{
    if (g == nullptr)
        return;
    if (value == 0)
        AdminThread::Invoke(admin, [g] { MLsrvApi::Call(&mlsrv_TMLgenericDevice_HardStandby, g, 1, 1, 1); });
    else
        AdminThread::Invoke(admin, [g] { MLsrvApi::Call(&mlsrv_TMLgenericDevice_Activate, g, 3); });
}

void Number(mlsrv_TMLserverAdmin* admin, mlsrv_TMLgenericDevice* g, int value)
{
    if (g != nullptr)
        AdminThread::Invoke(admin, [g, value] { MLsrvApi::Call(&mlsrv_TMLgenericDevice_SendNumber, g, static_cast<uint8_t>(value)); });
}

void SetType12(mlsrv_TMLserverAdmin* admin, mlsrv_TMLgenericDevice* g, int mode)
{
    if (g != nullptr)
        AdminThread::Invoke(admin, [g, mode] { MLsrvApi::Call(&mlsrv_TMLgenericDevice_SetType12, g, static_cast<uint8_t>(mode)); });
}

} // namespace MlDevice

} // namespace BeoIpcML
