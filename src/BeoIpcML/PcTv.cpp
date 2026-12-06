// C++ port of PcTv.cs.
#include "PcTv.h"

#include "Beoutils.h"

#include <algorithm>
#include <exception>
#include <stdexcept>

namespace BeoIpcML {

TPcTv::TPcTv(TBeoIpc& ipc, mlsrv_TMLserverAdmin* admin, std::function<void(std::function<void()>)> post)
    : TMlSource(ipc, admin, std::move(post), "PcTv", ";PcTv")
{
    const auto p = P();
    if (p == nullptr)
        throw std::logic_error("PC-Gerät TV fehlt (LocalTVavailable aus).");
    StepUpEvent = [this] { SendTo("Video", "StepUp", {}); };      // 0x41fc018
    StepDownEvent = [this] { SendTo("Video", "StepDown", {}); };  // 0x41fc070
    Event488 = [this, p] { AdminThread::Invoke(Admin(), [p] { MLsrvApi::Call(&mlsrv_TPCgenericDevice_Deblank, p); }); };
    MLsrvApi::Call(&mlsrv_TPCgenericDevice_OnStatus,
        p, [](void* context, mlsrv_TPCgenericDevice*) {
            MLsrvApi::Callback([&] {
                auto self = static_cast<TPcTv*>(context);
                self->Post([self] { self->DeviceStatusChange(); });
            });
        },
        this);
    MLsrvApi::Call(&mlsrv_TPCgenericDevice_OnKey,
        p, [](void* context, mlsrv_TPCgenericDevice*, uint8_t, uint8_t key, uint8_t, uint8_t) {
            MLsrvApi::Callback([&] {
                auto self = static_cast<TPcTv*>(context);
                self->Post([self, key] { self->KeyToCommand(key); });
            });
        },
        this);
    AddCommand("Position", [this](TBeoIpcMessage& m) { IpcPosition(m); });
    AddCommand("OnBeforeOpen", [this](TBeoIpcMessage& m) { IpcOnBeforeOpen(m); });
    AddCommand("OnBeforeClose", [this](TBeoIpcMessage& m) { IpcOnBeforeClose(m); });
    AddCommand("Minimize", [this](TBeoIpcMessage& m) { IpcMinimize(m); });
    Display.fill(0);
    timer = MLsrvApi::Call(&mlsrv_TTimer_Create);
    MLsrvApi::Call(&mlsrv_TTimer_set_Enabled, timer, 0);
    MLsrvApi::Call(&mlsrv_TTimer_set_Interval, timer, 1000);
    MLsrvApi::Call(&mlsrv_TTimer_OnTimer,
        timer, [](void* context) {
            MLsrvApi::Callback([&] {
                auto self = static_cast<TPcTv*>(context);
                self->Post([self] { self->TimerEvent(); });
            });
        },
        this);
}

TPcTv::~TPcTv()
{
    MLsrvApi::Call(&mlsrv_TTimer_Destroy, timer);
}

void TPcTv::DoClose()
{
    TvState();
    TMlSource::DoClose();
}

void TPcTv::IpcOpen(TBeoIpcMessage& message)
{
    if (!TBeoIpcClient::IsNotCall(message))
    {
        Result(message, Bytes(12));
        Client().Send(Client().Id(), message.Name(), message.Data());
        return;
    }
    TMlSource::IpcOpen(message);
    if (state == 2)
    {
        const auto p = P();
        AdminThread::Invoke(Admin(), [p] { MLsrvApi::Call(&mlsrv_TPCgenericDevice_ActivateLocallySelected, p, 3); });
    }
    SetStatus(Blanking, -1);
}

void TPcTv::GetDeviceStatus()
{
    SetStatus(Position, position);
    FVideoMode = 2;
    TvState();
}

void TPcTv::SetDeviceActive(int value)
{
    try
    {
        const auto p = P();
        if (value == 0)
            AdminThread::Invoke(Admin(), [p] {
                MLsrvApi::Call(&mlsrv_TPCgenericDevice_DeactivateLocallySelected, p, 1);
            });
        else
            AdminThread::Invoke(Admin(), [p] {
                MLsrvApi::Call(&mlsrv_TPCgenericDevice_ActivateLocallySelected, p, 3);
            });
    }
    catch (const std::exception&)
    {
        // swallowed as in the original
    }
}

void TPcTv::IpcPosition(TBeoIpcMessage& message)
{
    Log(message);
    if (message.Data().size() < 16)
        return;
    position = DotNet::ToInt32(message.Data(), 8);
    const int values[] = {position, -1, -1, 1, -1, -1, -1, -1};
    for (auto i = 0; i < static_cast<int>(std::size(values)); i++)
        SetStatus(i, values[i]);
    std::fill_n(Status.begin() + 0x20, 0x100, uint8_t{0});
    LastPosition = position;
    UpdateStatus();
}

void TPcTv::IpcMinimize(TBeoIpcMessage& message)
{
    Log(message);
    SendTo("Video", "Minimize", {});
}

void TPcTv::IpcOnBeforeClose(TBeoIpcMessage& message)
{
    Log(message);
    const auto& d = message.Data();
    if (d.size() < 16 || DotNet::ToInt32(d, 0) != Client().Id() || DotNet::ToInt32(d, 8) != 0 || !D())
        return;
    const auto p = P();
    AdminThread::Invoke(Admin(), [p] { MLsrvApi::Call(&mlsrv_TPCgenericDevice_DeactivateLocallySelected, p, 1); });
    OpenKind = 0;
    DisplayMode();
}

void TPcTv::IpcOnBeforeOpen(TBeoIpcMessage& message)
{
    Log(message);
    const auto& d = message.Data();
    if (d.size() < 0x21 || DotNet::ToInt32(d, 0x1D) != 1 || DotNet::ToInt32(d, 0) != Client().Id() || DotNet::ToInt32(d, 4) == 3
        || GetDeviceActive() == 0)
        return;
    OpenKind = 1;
    const auto p = P();
    AdminThread::Invoke(Admin(), [p] {
        MLsrvApi::Call(&mlsrv_TPCgenericDevice_ActivateLocallySelected, p, 3);
        MLsrvApi::Call(&mlsrv_TPCgenericDevice_Deblank, p);
    });
}

void TPcTv::TimerEvent()
{
    MLsrvApi::Call(&mlsrv_TTimer_set_Enabled, timer, 0);
    PictureBlank(false, 0);
}

void TPcTv::SetDistributing(bool value)
{
    if (!Ipc().Lock(5000))
        return;
    DotNet::TryFinally(
        [&] {
            SetPropNotify(Ipc().NameId("System"), Ipc().NameId("Distributing"), Ipc().NameId("OnDistributing"), Ints({value ? 1 : 0}));
        },
        [&] { Ipc().Unlock(); });
}

void TPcTv::OpenKindFromActivator()
{
    switch (MLsrvApi::Call(&mlsrv_TPCgenericDevice_get_Activator, P()))
    {
    case 1:
        OpenKind = 2;
        break;
    case 3:
        OpenKind = 1;
        break;
    default:
        OpenKind = 0;
        break;
    }
    DisplayMode();
}

void TPcTv::Deblank()
{
    const auto p = P();
    AdminThread::Invoke(Admin(), [p] { MLsrvApi::Call(&mlsrv_TPCgenericDevice_Deblank, p); });
}

void TPcTv::TvState()
{
    const auto l = L();
    const auto d = D();
    switch (state)
    {
    case 0:
        if (l && !d)
        {
            FVideoMode = 2;
            OpenKindFromActivator();
            NextOpenKind = OpenKind;
            MLsrvApi::Call(&mlsrv_TTimer_set_Enabled, timer, 1);
            Deblank();
            state = 1;
        }
        if (!l && d)
        {
            VideoDistributing(true);
            SetDistributing(true);
            FVideoMode = 2;
            OpenKind = 0;
            NextOpenKind = 0;
            PictureBlank(false, 0);
            Deblank();
            state = 2;
        }
        if (l && d)
        {
            SetDistributing(true);
            FVideoMode = 2;
            NextOpenKind = 0;
            PictureBlank(false, 0);
            Deblank();
            state = 2;
        }
        if (!l && !d)
        {
            FVideoMode = 0;
            OpenKind = 0;
            state = 0;
        }
        break;
    case 1:
        if (!l && !d)
        {
            if (MLsrvApi::Call(&mlsrv_TMLsystem_IsConf1or6WithoutOptionsProgramming, MLsrvApi::Call(&mlsrv_TMLserverAdmin_get_MLsystem, Admin())))
                SendTo("Video", "ShutDown", {});
            state = 0;
        }
        if (l && !d)
            OpenKindFromActivator();
        if (l && d)
        {
            SetDistributing(true);
            state = 3;
            Deblank();
        }
        break;
    case 2:
        if (!l && !d)
        {
            SetDistributing(false);
            OpenKind = 0;
            FVideoMode = 0;
            SendTo("Video", "ShutDown", {});
            state = 0;
        }
        if (l && d)
        {
            state = 3;
            FVideoMode = 2;
            OpenKindFromActivator();
            PictureBlank(false, 0);
            Deblank();
        }
        break;
    case 3:
        if (!l && d)
        {
            OpenKind = 0;
            DisplayMode();
            PictureBlank(false, 0);
            FVideoMode = 2;
            state = 2;
        }
        if (l && !d)
        {
            state = 1;
            PictureBlank(false, 0);
            SetDistributing(false);
            Deblank();
        }
        if (!l && !d)
            state = 0;
        break;
    }
}

} // namespace BeoIpcML
