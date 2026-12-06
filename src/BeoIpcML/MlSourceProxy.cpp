// C++ port of MlSourceProxy.cs.
#include "MlSourceProxy.h"

#include "Beoutils.h"

#include <exception>
#include <format>
#include <utility>

namespace BeoIpcML {

std::mutex TMlSourceProxy::pendingLock;
std::vector<std::function<void()>>* TMlSourceProxy::pending = nullptr;

TMlSourceProxy::TMlSourceProxy(TBeoIpc& ipc, mlsrv_TMLserverAdmin* admin, std::function<void(std::function<void()>)> post)
    : TIpcSourceProxy(ipc), admin(admin), post(std::move(post)), postponeTimer(this->post)
{
    AddCommand("OnBeforeOpen", [this](TBeoIpcMessage& m) { IpcOnBeforeOpen(m); });
    AddCommand("OnBeforeClose", [this](TBeoIpcMessage& m) { IpcOnBeforeClose(m); });
    releaseTimer = MLsrvApi::Call(&mlsrv_TTimer_Create);
    MLsrvApi::Call(&mlsrv_TTimer_set_Enabled, releaseTimer, 0);
    MLsrvApi::Call(&mlsrv_TTimer_set_Interval, releaseTimer, 325);
    MLsrvApi::Call(&mlsrv_TTimer_OnTimer,
        releaseTimer, [](void* context) {
            MLsrvApi::Callback([&] {
                auto self = static_cast<TMlSourceProxy*>(context);
                self->post([self] { self->ReleaseTimerEvent(); });
            });
        },
        this);
    continueTimer = MLsrvApi::Call(&mlsrv_TTimer_Create);
    MLsrvApi::Call(&mlsrv_TTimer_set_Enabled, continueTimer, 0);
    MLsrvApi::Call(&mlsrv_TTimer_set_Interval, continueTimer, 150);
    MLsrvApi::Call(&mlsrv_TTimer_OnTimer,
        continueTimer, [](void* context) {
            MLsrvApi::Callback([&] {
                auto self = static_cast<TMlSourceProxy*>(context);
                self->post([self] { self->ContinueTimerEvent(); });
            });
        },
        this);
    state = 0;
    // Assumption: if the key cannot be opened, the field stays 0 in the original; Beoutils then returns the default.
    systemConfiguration = Beoutils::RegReadInteger(HKEY_CURRENT_USER, Beoutils::BeolinkPC, "SystemConfiguration", 3);
}

TMlSourceProxy::~TMlSourceProxy()
{
    MLsrvApi::Call(&mlsrv_TTimer_Destroy, continueTimer);
    MLsrvApi::Call(&mlsrv_TTimer_Destroy, releaseTimer);
}

void TMlSourceProxy::DeviceInvoke(const std::function<void()>& action)
{
    std::vector<std::function<void()>> list;
    std::vector<std::function<void()>>* outer;
    {
        std::lock_guard lock(pendingLock);
        outer = pending;
        pending = &list;
    }
    DotNet::TryFinally(
        [&] {
            AdminThread::Invoke(admin, action);
        },
        [&] {
            std::lock_guard lock(pendingLock);
            pending = outer;
        });
    for (const auto& e : list)
        e();
}

void TMlSourceProxy::DeviceEvent(std::function<void()> action)
{
    {
        std::lock_guard lock(pendingLock);
        if (pending != nullptr)
        {
            pending->push_back(std::move(action));
            return;
        }
    }
    Post(std::move(action));
}

void TMlSourceProxy::ConnectDevice(mlsrv_TPCgenericDevice* device)
{
    deviceEvent80 = [this, device] { DeviceInvoke([device] { MLsrvApi::Call(&mlsrv_TPCgenericDevice_Deblank, device); }); };
    MLsrvApi::Call(&mlsrv_TPCgenericDevice_OnStatus,
        device, [](void* context, mlsrv_TPCgenericDevice*) {
            MLsrvApi::Callback([&] {
                auto self = static_cast<TMlSourceProxy*>(context);
                self->DeviceEvent([self] { self->DeviceStatusChange(); });
            });
        },
        this);
    MLsrvApi::Call(&mlsrv_TPCgenericDevice_OnKey,
        device, [](void* context, mlsrv_TPCgenericDevice*, uint8_t a, uint8_t cmd, uint8_t c, uint8_t d) {
            MLsrvApi::Callback([&] {
                auto self = static_cast<TMlSourceProxy*>(context);
                self->DeviceEvent([self, a, cmd, c, d] { self->DeviceIRCommand(a, cmd, c, d); });
            });
        },
        this);
    asyncActivate = MLsrvApi::Call(&mlsrv_TMLserverAdmin_get_BeoLinkMediaEnabled, admin) > 0;
    audioVersion = MLsrvApi::Call(&mlsrv_TBOaudio_get_Version, MLsrvApi::Call(&mlsrv_TMLserverAdmin_get_BOaudio, admin)) != 0;
}

void TMlSourceProxy::IpcOnBeforeOpen(TBeoIpcMessage& message)
{
    Log(message);
    Beoutils::DWriteLn("IpcOnBeforeOpen:");
    const auto& d = message.Data();
    if (d.size() < 0x21 || DotNet::ToInt32(d, 0x1D) != 1 || DotNet::ToInt32(d, 0) != GetTargetId()
        || static_cast<uint32_t>(DotNet::ToInt32(d, 4) - 3) < 5 || !TargetIsActive())
        return;
    Beoutils::DWriteLn("IpcOnBeforeOpen: LocallySelected !!");
    SetDeviceLocallySelected(1);
    if (deviceEvent80)
        deviceEvent80();
}

void TMlSourceProxy::IpcOnBeforeClose(TBeoIpcMessage& message)
{
    Log(message);
    Beoutils::DWriteLn("IpcOnBeforeClose");
    const auto& d = message.Data();
    if (d.size() < 0x10 || DotNet::ToInt32(d, 0) != GetTargetId() || DotNet::ToInt32(d, 8) != 0)
        return;
    if (DeviceDistributing() != 0)
    {
        Beoutils::DWriteLn("IpcOnBeforeClose SECTION 21");
        SetDeviceActive(0);
        state = 2;
        SetDeviceLocallySelected(0);
    }
    else
    {
        Beoutils::DWriteLn("IpcOnBeforeClose SECTION 22");
        SetDeviceActive(0);
        state = 0;
        SetDeviceLocallySelected(0);
    }
}

void TMlSourceProxy::IpcOnOpen(TBeoIpcMessage& message)
{
    TIpcSourceProxy::IpcOnOpen(message);
    const auto target = GetTargetId();
    if ((target != Ipc().NameId("PcNetMusic") && target != Ipc().NameId("PcNetRadio")) || !positionPending)
        return;
    positionPending = false;
    for (const auto c : std::to_string(pendingPosition))
    {
        const auto digit = c - '0';
        Beoutils::DWriteLn(Ipc().ClientExists(GetTargetId()) ? "EKSISTERE" : "EKSISTERE IKKE!!!");
        Beoutils::DWriteLn("59430 - nu sendes digit: " + std::to_string(digit));
        Beoutils::DWriteLn("Source= " + std::to_string(GetTargetId()));
        Beoutils::DWriteLn("ipcPvNetMusic= " + std::to_string(Ipc().NameId("PcNetMusic")));
        Beoutils::DWriteLn("But the extra-digit function has been disabled!");
    }
}

void TMlSourceProxy::DoOpen()
{
    try
    {
        Beoutils::OutputDebugString("DoOpen_1");
        if (TargetIsActive() && state == 0)
        {
            Beoutils::DWriteLn("DoOpen 2");
            Client().Send(Ipc().NameId("Video"), Ipc().NameId("ShutDown"), {});
            Beoutils::OutputDebugString("DoOpen_2");
            Bytes so(0x19);
            GetProp(GetTargetId(), Ipc().NameId("SourceOpen"), so);
            const auto sender = DotNet::ToInt32(so, 0);
            Beoutils::OutputDebugString("TMlSourceProxy.DoOpen - Contents.Sender value: " + std::to_string(sender));
            Beoutils::OutputDebugString("Look in BeoBlayerIpc for actual value!...!");
            Beoutils::OutputDebugString("DoOpen_a");
            if (static_cast<uint32_t>(sender - 3) >= 4)
            {
                Beoutils::OutputDebugString("DoOpen_b");
                if (!asyncActivate)
                {
                    Beoutils::OutputDebugString("DoOpen_c");
                    if (systemConfiguration == 5 || systemConfiguration == 7)
                    {
                        SetDeviceLocallySelected(1);
                        Beoutils::OutputDebugString("DoOpen_d");
                    }
                    else
                    {
                        Beoutils::DWriteLn(std::format("{}.DoOpen: ATTENTION!!!!: LocallySelected. Sender: {}", DotNet::TypeName(typeid(*this)), sender));
                        state = 1;
                        SetDeviceLocallySelected(1);
                        Beoutils::OutputDebugString("DoOpen_e");
                        if (DeviceActive() != 0 && deviceEvent80)
                            deviceEvent80();
                    }
                }
            }
        }
        TIpcSourceProxy::DoOpen();
    }
    catch (const std::exception&)
    {
        Beoutils::DWriteLn("except!");
    }
}

void TMlSourceProxy::DeviceStatusChange()
{
    Beoutils::DWriteLn(std::format("DeviceStatusChange DeviceActive:{} DeviceLocallySelected:{} DeviceDistributing:{}", DeviceActive(),
        DeviceLocallySelected(), DeviceDistributing()));
    switch (state)
    {
    case 0:
        Beoutils::OutputDebugString("Vi er i SUSPEND");
        break;
    case 2:
        Beoutils::OutputDebugString("Vi er i DISTRIBUTING");
        break;
    case 1:
        Beoutils::OutputDebugString("Vi er i LOCALLYSELECTED");
        break;
    case 3:
        Beoutils::OutputDebugString("Vi er i LOCALLYSELECTED_AND_DISTRIBUTING");
        break;
    default:
        Beoutils::OutputDebugString("Vi er noget andet - ikke defineret!");
        break;
    }
    const auto is = [this](int l, int d) { return DeviceLocallySelected() == l && DeviceDistributing() == d; };
    switch (state)
    {
    case 0:
        if (is(1, 0))
        {
            Beoutils::OutputDebugString("KLU: Så har vi indvalgt lokalt - kun lokalt");
            PublishLocallySelected(1);
            ActivateSourceInTobler(true);
            DeviceDeblank();
            state = 1;
            if (AfterLocalSelectWanted() == 1)
                AfterLocalSelect();
        }
        if (is(0, 1))
        {
            Beoutils::OutputDebugString("KLU: Så distribuerer vi - kun distribution");
            ActivateSourceInTobler(true);
            SetDistributingPropertyInSystemNode(true);
            DeviceDeblank();
            state = 2;
            const auto p = DevicePosition();
            if (p > 0 && p < 0xFF && !positionDigitsSent)
            {
                pendingPosition = DevicePosition();
                positionPending = true;
                positionDigitsSent = true;
            }
        }
        if (is(1, 1))
        {
            Beoutils::OutputDebugString("KLU: Så har vi indvalgt lokalt og Distribuerende på samme tid");
            ActivateSourceInTobler(true);
            SetDistributingPropertyInSystemNode(true);
            DeviceDeblank();
            state = 2;
        }
        if (is(0, 0))
        {
            Beoutils::OutputDebugString("KLU: Suspend");
            state = 0;
        }
        break;
    case 1:
        if (is(0, 0))
        {
            Beoutils::OutputDebugString("KLU: Vi spillede lokalt - går nu i Standby");
            PublishLocallySelected(0);
            ActivateSourceInTobler(false);
            state = 0;
        }
        if (is(1, 1))
        {
            Beoutils::OutputDebugString("KLU: Vi spillede lokalt - skal nu også distribuere");
            SetDistributingPropertyInSystemNode(true);
            if (DeviceActivator() == 2)
            {
                ActivateSourceInTobler(true);
                Beoutils::DWriteLn("Activator=cDevActTimer. We ActivateSourceInTobler(True), 84075-2  ");
            }
            state = 3;
        }
        if (is(0, 0))
        {
            Beoutils::OutputDebugString("KLU: Suspend");
            state = 0;
        }
        break;
    case 2:
        if (is(0, 0))
        {
            Beoutils::OutputDebugString("KLU: Vi distribuerede - går nu i Standby");
            SetDistributingPropertyInSystemNode(false);
            ActivateSourceInTobler(false);
            state = 0;
            positionDigitsSent = false;
        }
        if (is(1, 1))
        {
            Beoutils::OutputDebugString("KLU: Vi distribuerer - skal nu også spille lokalt");
            PublishLocallySelected(1);
            state = 3;
            DeviceDeblank();
        }
        if (is(0, 0))
        {
            Beoutils::OutputDebugString("KLU: Suspend");
            state = 0;
        }
        if (is(1, 1))
        {
            Beoutils::OutputDebugString("KLU: Vi distribuerer - skal nu også spille lokalt");
            SendPositionDigits();
        }
        break;
    case 3:
        if (is(0, 1))
        {
            Beoutils::OutputDebugString("KLU: Vi spiller lokalt & distribuerer men skifter til kun at distribuere");
            PublishLocallySelected(0);
            state = 2;
        }
        if (is(1, 0))
        {
            Beoutils::OutputDebugString("KLU: Vi spiller lokalt & distribuerer men skifter til kun at spille lokalt");
            state = 1;
            SetDistributingPropertyInSystemNode(false);
            DeviceDeblank();
            positionDigitsSent = false;
        }
        if (is(0, 0))
        {
            Beoutils::DWriteLn("KLU: Suspend");
            state = 0;
        }
        if (is(1, 1))
        {
            Beoutils::OutputDebugString("KLU: Suspend");
            SendPositionDigits();
        }
        break;
    }
}

void TMlSourceProxy::SendPositionDigits()
{
    const auto p = DevicePosition();
    if (p <= 0 || p >= 0xFF || positionDigitsSent)
        return;
    Beoutils::DWriteLn(std::format("DevicePosition {}", DevicePosition()));
    for (const auto c : std::to_string(DevicePosition()))
    {
        const auto digit = c - '0';
        const auto target = GetTargetId();
        Client().Send(target, Ipc().NameId("Digit"), Ints({2, target, digit, 0}));
        Beoutils::DWriteLn(std::format("Now Sending {}", digit));
    }
    positionDigitsSent = true;
}

void TMlSourceProxy::SetDistributingPropertyInSystemNode(bool value)
{
    if (!Ipc().Lock(5000))
        return;
    DotNet::TryFinally(
        [&] {
            SetPropNotify(Ipc().NameId("System"), Ipc().NameId("Distributing"), Ipc().NameId("OnDistributing"), Ints({value ? 1 : 0}));
        },
        [&] { Ipc().Unlock(); });
}

void TMlSourceProxy::ActivateSourceInTobler(bool activate)
{
    Beoutils::DWriteLn("ActivateSourceInTobler");
    Beoutils::DWriteLn("DeviceAudioVideoIdent: " + std::to_string(DeviceAudioVideoIdent()));
    Bytes r(0x25);
    Set(r, 0x00, GetTargetId());
    Beoutils::DWriteLn("ActivateSourceInTobler 1");
    Set(r, 0x14, 0);
    Set(r, 0x04, activate ? 1 : 0);
    if (activate)
    {
        Set(r, 0x1D, DevicePosition());
        // V+0x108 is called several times as in the original (for N.MUSIC/N.RADIO reading it clears device+0x61).
        if (ActivatedFromVM() == mlsrv_MlNode_Vm)
        {
            Beoutils::DWriteLn("Activated from VM: " + std::to_string(ActivatedFromVM()));
            Set(r, 0x21, 1);
        }
        else
        {
            Beoutils::DWriteLn("Activated NOT from VM: " + std::to_string(ActivatedFromVM()));
            Set(r, 0x21, -1);
        }
    }
    else
        Set(r, 0x1D, -1);

    if (DotNet::EqualsOrdinalIgnoreCase(GetTargetName(), "PcNavigator"))
    {
        const auto postpone = TBeoTimerEvent::Of<&TMlSourceProxy::PostponeTimer>(this);
        if (activate)
        {
            if (postponeTimer.Contains(postpone))
                postponeTimer.Remove(postpone);
            Beoutils::DWriteLn("Postpone: Stop the postpone timer and let N-ra/N-mu continue. Nav is active!");
        }
        if (DeviceLocallySelected() != 0)
        {
            Set(r, 0x08, 2);
            Beoutils::OutputDebugString("IpcSenderRemoteControl");
        }
        else
        {
            int sender;
            switch (DeviceAudioVideoIdent())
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
            Set(r, 0x08, sender);
        }
        const auto audio = DeviceAudioVideoIdent();
        Set(r, 0x0C, audio == 2 || audio == 1 ? 3 : -1);
        const auto video = DeviceAudioVideoIdent();
        Set(r, 0x10, video == 2 || video == 3 ? DeviceVideoIdent() : 4);
        Set(r, 0x19, 0);
        r[0x18] = static_cast<uint8_t>(GetDeviceSignalWanted());
        if (!activate)
        {
            if (PropInt("PcNetMusic", "Active") == 1 || PropInt("PcNetRadio", "Active") == 1)
            {
                ArmPostponeTimer(r);
                Beoutils::DWriteLn("Postpone: We have now armed the closing TIMER that postpone closing");
                return;
            }
        }
        if (activate && postponeTimer.Contains(postpone))
        {
            postponeTimer.Remove(postpone);
            Beoutils::DWriteLn("Postpone: Stop the postpone timer Super Duper...!");
        }
    }
    else
    {
        if (!activate)
            Set(r, 0x14, Get(r, 0x00));
        Set(r, 0x08, 3);
        Bytes t(0x19);
        if (Ipc().ClientExists(Get(r, 0x00)))
            GetProp(Get(r, 0x00), Ipc().NameId("SourceOpen"), t);
        else if (Ipc().ClientExists(Ipc().NameId("PcNavigator")))
        {
            if (PropInt("PcNavigator", "Active") == 1)
                GetProp(Ipc().NameId("PcNavigator"), Ipc().NameId("AudioVideoChanged"), t);
            else
            {
                Set(t, 4, 0);
                Set(t, 8, 0);
            }
        }
        else
        {
            Set(t, 4, 0);
            Set(t, 8, 0);
        }
        Set(r, 0x0C, Get(t, 4));
        Set(r, 0x10, Get(t, 8));
    }

    if (asyncActivate && activate)
    {
        Beoutils::DWriteLn("ActivateSourceInTobler Async start");
        const auto target = Ipc().NameId(GetTargetName());
        if (PropInt(GetTargetName(), "Active") == 1)
        {
            Bytes so(0x19);
            GetProp(target, Ipc().NameId("SourceOpen"), so);
            Bytes data(0x1D);
            std::copy_n(so.begin(), 0x19, data.begin() + 4);
            Set(data, 0, 1);
            Set(data, 4, 3);
            Client().Send(target, Ipc().NameId("Reactivate"), data);
            Client().Send(Ipc().NameId("System"), Ipc().NameId("DeBlank"), Ints({1}));
        }
        else
        {
            Beoutils::OutputDebugString(std::format("*** Generating ipcActivateA with Sender={}, Position={} ***", Get(r, 0x08), Get(r, 0x1D)));
            Set(r, 0x08, SenderFromActivator(DeviceActivator()));
            Client().Send(Ipc().NameId("SourceControl"), Ipc().NameId("Activate"), r);
        }
        Beoutils::DWriteLn("ActivateSourceInTobler Async end");
        return;
    }

    Beoutils::DWriteLn("ActivateSourceInTobler 6");
    Beoutils::OutputDebugString("DeviceACTIVATOR= " + std::to_string(DeviceActivator()));
    Set(r, 0x08, SenderFromActivator(DeviceActivator()));
    const auto nav = PropInt("PcNavigator", "Active");
    Beoutils::OutputDebugString(nav == 1 ? "NavigatorActive.Active = ipcTrue!!!" : "NavigatorActive.Active = ipcFalse!!!");
    if (systemConfiguration == 5 && nav == 1)
    {
        const auto m5 = PropInt("PcNetMusic", "Active");
        const auto r5 = PropInt("PcNetRadio", "Active");
        if ((Ipc().NameId("PcNetMusic") == Get(r, 0x00) && m5 == 1) || (Ipc().NameId("PcNetRadio") == Get(r, 0x00) && r5 == 1))
        {
            Beoutils::DWriteLn("*********** Special Case***********");
            Beoutils::DWriteLn("N-Ra/N-Mu is NOT closed because it must continue in the Navigator and we do not have a source change");
            return;
        }
    }
    const auto music = PropInt("PcNetMusic", "Active");
    const auto radio = PropInt("PcNetRadio", "Active");
    if (DotNet::EqualsOrdinalIgnoreCase(GetTargetName(), "PcNetMusic") && radio == 1 && DeviceDistributing() == 0 && !activate)
    {
        Beoutils::DWriteLn("Løsning af 82259");
        return;
    }
    if (DotNet::EqualsOrdinalIgnoreCase(GetTargetName(), "PcNetRadio") && music == 1 && DeviceDistributing() == 0 && !activate)
    {
        Beoutils::DWriteLn("Løsning af 82259");
        return;
    }
    if (!activate && (Ipc().NameId("PcNetMusic") == Get(r, 0x00) || Ipc().NameId("PcNetRadio") == Get(r, 0x00)))
    {
        Beoutils::DWriteLn("Postpone: Do not close N-ra/N-mu until we are sure that Nav is NOT activated!!");
        ArmPostponeTimer(r);
        return;
    }
    Beoutils::OutputDebugString(std::format("*** Generating ipcActivateB with Sender={}, Position={} ***", Get(r, 0x08), Get(r, 0x1D)));
    std::optional<Bytes> result;
    Client().Call(Ipc().NameId("SourceControl"), Ipc().NameId("Activate"), r, result);
    Beoutils::DWriteLn("ActivateSourceInTobler 7");
}

void TMlSourceProxy::ArmPostponeTimer(const Bytes& r)
{
    const auto postpone = TBeoTimerEvent::Of<&TMlSourceProxy::PostponeTimer>(this);
    if (postponeTimer.Contains(postpone))
        postponeTimer.Remove(postpone);
    postponeTimer.Add(std::any(), Bytes(r), postpone, DotNet::TickCount64() + 3000);
}

void TMlSourceProxy::PostponeTimer(TBeoTimer&, const std::any& data, int64_t)
{
    const auto& r = std::any_cast<const Bytes&>(data);
    const auto nav = PropInt("PcNavigator", "Active");
    if (Get(r, 0x04) != 0)
    {
        Beoutils::DWriteLn("Postpone: Should never happens!");
        return;
    }
    const auto source = Get(r, 0x00);
    if (Ipc().NameId("PcNavigator") == source)
        Beoutils::DWriteLn("Postpone: Nav-TIMER is now closing!");
    else if (Ipc().NameId("PcNetMusic") == source && nav == 0)
        Beoutils::DWriteLn("Postpone: N-mu TIMER is now closing!");
    else if (Ipc().NameId("PcNetRadio") == source && nav == 0)
        Beoutils::DWriteLn("Postpone: N-ra TIMER is now closing!");
    else
    {
        Beoutils::DWriteLn("Postpone: Timeout - no match of conditions - dont do anything");
        return;
    }
    std::optional<Bytes> result;
    Client().Call(Ipc().NameId("SourceControl"), Ipc().NameId("Activate"), r, result);
}

int TMlSourceProxy::SenderOf(int activator, const std::function<int()>& audioVideoIdent)
{
    switch (activator)
    {
    case 1:
        return 2;
    case 2:
        return 7;
    case 3:
        return 0;
    }
    if (audioVideoIdent() == 2)
    {
        Beoutils::DWriteLn("The activator is Unkown but AudioVideoIdent = AV --> sender = ipcSenderOnScreenAudioVideo ");
        return 5;
    }
    Beoutils::DWriteLn("The activator is Unkown AND AudioVideoIdent <> AV --> sender = ipcSenderLink ");
    return 3;
}

void TMlSourceProxy::DeviceIRCommand(uint8_t a, uint8_t cmd, uint8_t c, uint8_t d)
{
    Beoutils::DWriteLn("DeviceIRCommand");
    Beoutils::DWriteLn(std::format("DeviceIRCommand DeviceActive:{} DeviceLocallySelected:{} DeviceDistributing:{}", DeviceActive(),
        DeviceLocallySelected(), DeviceDistributing()));
    DeviceStatusChange();
    auto sender = 0; // original: stack content for C = 1; Assumption 0
    switch (c)
    {
    case 0:
        sender = 3;
        break;
    case 1:
        Beoutils::OutputDebugString("DeviceIRCommand:AUDIO_ONLY");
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
    SendIRCommand(GetTargetId(), a, cmd, Ints({sender, GetTargetId(), 0, 0}), c, d);
}

std::optional<std::string> TMlSourceProxy::IrCommandName(uint8_t cmd)
{
    if (cmd <= 0x09)
        return "Digit";
    switch (cmd)
    {
    case 0x1E:
        return "StepUp";
    case 0x1F:
        return "StepDown";
    case 0x20:
        return "Track";
    case mlsrv_Beo4Key_Rewind:
        return "Rewind";
    case mlsrv_Beo4Key_Wind:
        return "Wind";
    case mlsrv_Beo4Key_Play:
        return "Play";
    case mlsrv_Beo4Key_Stop:
        return "Stop";
    case 0x5C:
        return "Menu";
    case mlsrv_Beo4Key_Exit:
        return "Exit";
    case mlsrv_Beo4Key_Random:
        return "Random";
    case 0xC3:
        return "Repeat";
    case mlsrv_Beo4Key_Yellow:
        return "ControlYellow";
    case mlsrv_Beo4Key_Green:
        return "ControlGreen";
    case mlsrv_Beo4Key_Blue:
        return "ControlBlue";
    case mlsrv_Beo4Key_Red:
        return "ControlRed";
    }
    if ((cmd >= 0x70 && cmd <= 0x73) || (cmd >= 0x75 && cmd <= 0x79))
        return "Continue";
    if (cmd == 0x7E)
        return "Release";
    return std::nullopt;
}

void TMlSourceProxy::SendIRCommand(int target, uint8_t a, uint8_t cmd, const Bytes& record, uint8_t, uint8_t d)
{
    auto s = record;
    if (a != 0)
        Set(s, 0, 2);
    Beoutils::OutputDebugString(std::format("Generic format 0x{:02x}\n", cmd));
    lastTarget = target;
    const auto name = IrCommandName(cmd);
    if (!name)
    {
        Beoutils::OutputDebugString(std::format("Unknown cmd (0x{:02x})\n", cmd));
    }
    else if (*name == "Continue")
    {
        if (a != 0)
        {
            Set(s, 0x0C, 1);
            Client().Send(target, lastCommand, s);
            keyHeld = true;
            MLsrvApi::Call(&mlsrv_TTimer_set_Enabled, releaseTimer, 0);
            MLsrvApi::Call(&mlsrv_TTimer_set_Enabled, releaseTimer, 1);
            Beoutils::OutputDebugString(std::format("Continue cmd {} (0x{:02x})\n", Ipc().IdToName(lastCommand), static_cast<uint32_t>(lastCommand)));
        }
        else if (d == 2)
        {
            Set(s, 0x0C, 1);
            Client().Send(target, lastCommand, s);
            keyHeld = true;
            MLsrvApi::Call(&mlsrv_TTimer_set_Enabled, continueTimer, 1);
        }
        else if (lastCommandValid)
        {
            keyHeld = true;
            MLsrvApi::Call(&mlsrv_TTimer_set_Enabled, releaseTimer, 0);
            Set(s, 0x0C, 1);
            Client().Send(target, lastCommand, s);
            MLsrvApi::Call(&mlsrv_TTimer_set_Enabled, releaseTimer, 1);
        }
        else
        {
            Beoutils::OutputDebugString("Error situation - gab in the stream of continues command!");
            lastCommandValid = false;
        }
    }
    else if (*name == "Release")
    {
        if (!keyHeld)
            return;
        Set(s, 0x0C, 2);
        Client().Send(target, lastCommand, s);
        keyHeld = false;
        MLsrvApi::Call(&mlsrv_TTimer_set_Enabled, continueTimer, 0);
        lastCommandValid = false;
        Beoutils::OutputDebugString(std::format("Release cmd {} (0x{:02x})\n", Ipc().IdToName(lastCommand), static_cast<uint32_t>(lastCommand)));
    }
    else
    {
        SendCmd(target, Ipc().NameId(*name), *name == "Digit" ? cmd : 0, s);
    }
}

void TMlSourceProxy::SendCmd(int target, int nameId, int parameter, Bytes& s)
{
    Set(s, 0x0C, 0);
    Set(s, 0x08, parameter);
    Client().Send(target, nameId, s);
    Beoutils::OutputDebugString(std::format("Default cmd {} (0x{:02x})\n", Ipc().IdToName(nameId), static_cast<uint32_t>(nameId)));
    lastCommand = nameId;
    lastSender = Get(s, 0);
    lastSource = Get(s, 4);
    lastCommandValid = true;
}

void TMlSourceProxy::ReleaseTimerEvent()
{
    MLsrvApi::Call(&mlsrv_TTimer_set_Enabled, releaseTimer, 0);
    if (!keyHeld)
        return;
    Client().Send(lastTarget, lastCommand, Ints({lastSender, lastSource, 0, 2}));
    keyHeld = false;
    lastCommandValid = false;
    Beoutils::OutputDebugString(std::format("Release cmd {} (0x{:02x})\n", Ipc().IdToName(lastCommand), static_cast<uint32_t>(lastCommand)));
}

void TMlSourceProxy::ContinueTimerEvent()
{
    MLsrvApi::Call(&mlsrv_TTimer_set_Enabled, continueTimer, 0);
    if (!keyHeld)
        return;
    Client().Send(lastTarget, lastCommand, Ints({lastSender, lastSource, 0, 1}));
    MLsrvApi::Call(&mlsrv_TTimer_set_Enabled, continueTimer, 1);
    Beoutils::OutputDebugString(std::format("CONTINUE-cmd {} (0x{:02x})\n", Ipc().IdToName(lastCommand), static_cast<uint32_t>(lastCommand)));
}

} // namespace BeoIpcML
