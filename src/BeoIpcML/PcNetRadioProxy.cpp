// C++ port of PcNetRadioProxy.cs.
#include "PcNetRadioProxy.h"

#include "Beoutils.h"
#include "MlipcSystem.h"
#include "PcNetMusicProxy.h"

#include <format>
#include <utility>

namespace BeoIpcML {

TPcNetRadioProxy::TPcNetRadioProxy(TBeoIpc& ipc, mlsrv_TMLserverAdmin* admin, std::function<void(std::function<void()>)> post,
    std::function<TSystem*()> mainSystem)
    : TMlSourceProxy(ipc, admin, std::move(post)), mainSystem(std::move(mainSystem))
{
    SetVersion(0, 4, 1);
    SetTarget("PcNetRadio");
    SetTypes("SourceProxy;PcSourceProxy");
    ConnectDevice(Device());
    infoTimer = MLsrvApi::Call(&mlsrv_TTimer_Create);
    MLsrvApi::Call(&mlsrv_TTimer_set_Enabled, infoTimer, 0);
    MLsrvApi::Call(&mlsrv_TTimer_set_Interval, infoTimer, 250);
    MLsrvApi::Call(&mlsrv_TTimer_OnTimer,
        infoTimer, [](void* context) {
            MLsrvApi::Callback([&] {
                auto self = static_cast<TPcNetRadioProxy*>(context);
                self->Post([self] { self->InfoTimerEvent(); });
            });
        },
        this);
}

TPcNetRadioProxy::~TPcNetRadioProxy()
{
    MLsrvApi::Call(&mlsrv_TTimer_Destroy, infoTimer);
}

int TPcNetRadioProxy::DeviceExists()
{
    const auto pcs = MLsrvApi::Call(&mlsrv_TMLserverAdmin_get_PCsources, Admin());
    return pcs != nullptr && MLsrvApi::Call(&mlsrv_TPCsources_get_Radio, pcs) != nullptr ? 1 : 0;
}

void TPcNetRadioProxy::SetDeviceActive(int)
{
    const auto device = Device();
    DeviceInvoke([device] { MLsrvApi::Call(&mlsrv_TPCgenericDevice_DeactivateLocallySelected, device, 1); });
}

void TPcNetRadioProxy::DeviceDeblank()
{
    const auto device = Device();
    DeviceInvoke([device] { MLsrvApi::Call(&mlsrv_TPCgenericDevice_Deblank, device); });
}

void TPcNetRadioProxy::SetDevicePosition(uint8_t value)
{
    const auto device = Device();
    DeviceInvoke([device, value] { MLsrvApi::Call(&mlsrv_TPCgenericDevice_SetPosition, device, value); });
}

void TPcNetRadioProxy::SetDeviceLocallySelected(int value)
{
    Beoutils::OutputDebugString("Remedy 79026-BUGFIX: " + std::to_string(value));
    PublishLocallySelected(value);
    const auto device = Device();
    DeviceInvoke([device, value] {
        if (value == 0)
            MLsrvApi::Call(&mlsrv_TPCgenericDevice_DeactivateLocallySelected, device, 1);
        else
            MLsrvApi::Call(&mlsrv_TPCgenericDevice_ActivateLocallySelected, device, 3);
    });
}

int TPcNetRadioProxy::ActivatedFromVM()
{
    const auto device = Device();
    return AdminThread::Invoke(Admin(), [device] {
        const auto x = MLsrvApi::Call(&mlsrv_TPCgenericDevice_get_LinkConnectSender, device);
        MLsrvApi::Call(&mlsrv_TPCgenericDevice_set_LinkConnectSender, device, 0);
        return static_cast<int>(x);
    });
}

void TPcNetRadioProxy::ActivateSourceInTobler(bool activate)
{
    TMlSourceProxy::ActivateSourceInTobler(activate);
    if (const auto system = mainSystem())
        system->UpdateMLDistributing();
}

void TPcNetRadioProxy::SetDistributingPropertyInSystemNode(bool value)
{
    TMlSourceProxy::SetDistributingPropertyInSystemNode(value);
    Beoutils::DWriteLn(std::format("{}.SetDistributingPropertyInSystemNode: Value: {}", DotNet::TypeName(typeid(*this)), value ? 1 : 0));
    if (const auto system = mainSystem())
        system->UpdateMLDistributing();
    if (value)
    {
        distributing = true;
        const auto music = reinterpret_cast<mlsrv_TPCgenericDevice*>(MLsrvApi::Call(&mlsrv_TPCsources_get_Music, MLsrvApi::Call(&mlsrv_TMLserverAdmin_get_PCsources, Admin())));
        if (MLsrvApi::Call(&mlsrv_TPCgenericDevice_get_LocallySelected, music))
        {
            const auto device = Device();
            DeviceInvoke([device] { MLsrvApi::Call(&mlsrv_TPCgenericDevice_ActivateLocallySelected, device, 3); });
            Beoutils::OutputDebugString("We now select the N-radio locally because the \"flade\" has to follow");
        }
        MLsrvApi::Call(&mlsrv_TTimer_set_Interval, infoTimer, 1000);
        MLsrvApi::Call(&mlsrv_TTimer_set_Enabled, infoTimer, 1);
        Beoutils::OutputDebugString("Request INFOtags");
    }
    else
    {
        distributing = false;
        Beoutils::OutputDebugString("VI SENDER STOP-Nradio");
        Client().Send(Ipc().NameId("PcNetRadio"), Ipc().NameId("DeactivateSound"), Bytes(0x10));
    }
}

void TPcNetRadioProxy::InfoTimerEvent()
{
    MLsrvApi::Call(&mlsrv_TTimer_set_Enabled, infoTimer, 0);
    RequestInfoTags();
}

void TPcNetRadioProxy::RequestInfoTags()
{
    ReadStatusTag();
    auto p = StatusTag().Find(TPcNetMusicProxy::InfoTagKey, 0x82D);
    if (!p)
        return;
    if (DotNet::ToInt32(*StatusTag().Data(), static_cast<size_t>(*p)) == 1)
        SendInfoTags(*StatusTag().Data(), *p);
    StatusTag().Release(p);
}

void TPcNetRadioProxy::IpcOnStatusTag(TBeoIpcMessage& message)
{
    TMlSourceProxy::IpcOnStatusTag(message);
    if (message.Sender() != GetTargetId())
        return;
    auto p = StatusTag().Find(TPcNetMusicProxy::InfoTagKey, 0x82D);
    if (!p)
        return;
    if (DotNet::ToInt32(*StatusTag().Data(), static_cast<size_t>(*p)) == 1 && distributing)
    {
        MLsrvApi::Call(&mlsrv_TTimer_set_Enabled, infoTimer, 0);
        SendInfoTags(*StatusTag().Data(), *p);
    }
    StatusTag().Release(p);
}

void TPcNetRadioProxy::SendInfoTags(const Bytes& data, int p)
{
    auto header = TPcNetMusicProxy::InfoHeader(data, p, mlsrv_MlSource_NRadio);
    const auto texts = TPcNetMusicProxy::InfoTexts(data, p);
    const auto device = Device();
    DeviceInvoke([&header, &texts, device] {
        MLsrvApi::Call(&mlsrv_TPCgenericDevice_set_MenuNameKey, device, "N.RADIO");
        const auto menuName = MLsrvApi::String([device](char* buffer, int32_t size) { return MLsrvApi::Call(&mlsrv_TPCgenericDevice_GetMenuName, device, buffer, size); });
        MLsrvApi::Call(&mlsrv_TPCgenericDevice_SetDisplayText, device, menuName ? menuName->c_str() : nullptr);
        for (auto kind = 1; kind <= 6; kind++)
        {
            header[0] = static_cast<uint8_t>(kind);
            MLsrvApi::Call(&mlsrv_TPCgenericDevice_SendStaticText, device, header.data(), static_cast<int32_t>(header.size()), texts[static_cast<size_t>(kind - 1)].c_str());
        }
    });
}

} // namespace BeoIpcML
