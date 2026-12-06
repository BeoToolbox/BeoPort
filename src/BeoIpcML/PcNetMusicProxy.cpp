// C++ port of PcNetMusicProxy.cs.
#include "PcNetMusicProxy.h"

#include "Beoutils.h"
#include "MlipcSystem.h"

#include <algorithm>
#include <format>
#include <utility>

namespace BeoIpcML {

const Bytes TPcNetMusicProxy::InfoTagKey = {0xA8, 0x30, 0x11, 0x8D, 0xA7, 0x05, 0xB5, 0x48, 0xBA, 0xEF, 0xE6, 0xD5, 0x28, 0xAF, 0x90, 0x78};

TPcNetMusicProxy::TPcNetMusicProxy(TBeoIpc& ipc, mlsrv_TMLserverAdmin* admin, std::function<void(std::function<void()>)> post,
    std::function<TSystem*()> mainSystem)
    : TMlSourceProxy(ipc, admin, std::move(post)), mainSystem(std::move(mainSystem))
{
    SetVersion(0, 4, 1);
    SetTarget("PcNetMusic");
    SetTypes("SourceProxy;PcSourceProxy");
    ConnectDevice(Device());
    infoTimer = MLsrvApi::Call(&mlsrv_TTimer_Create);
    MLsrvApi::Call(&mlsrv_TTimer_set_Enabled, infoTimer, 0);
    MLsrvApi::Call(&mlsrv_TTimer_set_Interval, infoTimer, 250);
    MLsrvApi::Call(&mlsrv_TTimer_OnTimer,
        infoTimer, [](void* context) {
            MLsrvApi::Callback([&] {
                auto self = static_cast<TPcNetMusicProxy*>(context);
                self->Post([self] { self->InfoTimerEvent(); });
            });
        },
        this);
}

TPcNetMusicProxy::~TPcNetMusicProxy()
{
    MLsrvApi::Call(&mlsrv_TTimer_Destroy, infoTimer);
}

int TPcNetMusicProxy::DeviceExists()
{
    const auto pcs = MLsrvApi::Call(&mlsrv_TMLserverAdmin_get_PCsources, Admin());
    return pcs != nullptr && MLsrvApi::Call(&mlsrv_TPCsources_get_Music, pcs) != nullptr ? 1 : 0;
}

void TPcNetMusicProxy::SetDeviceActive(int value)
{
    Beoutils::OutputDebugString("** TPcNetMusicProxy.SetDeviceActive(" + std::to_string(value) + ")");
    const auto device = Device();
    DeviceInvoke([device] { MLsrvApi::Call(&mlsrv_TPCgenericDevice_DeactivateLocallySelected, device, 1); });
}

void TPcNetMusicProxy::DeviceDeblank()
{
    const auto device = Device();
    DeviceInvoke([device] { MLsrvApi::Call(&mlsrv_TPCgenericDevice_Deblank, device); });
}

void TPcNetMusicProxy::SetDevicePosition(uint8_t value)
{
    const auto device = Device();
    DeviceInvoke([device, value] { MLsrvApi::Call(&mlsrv_TPCgenericDevice_SetPosition, device, value); });
}

void TPcNetMusicProxy::SetDeviceLocallySelected(int value)
{
    Beoutils::OutputDebugString("Remedy 79026-BUGFIX: " + std::to_string(value));
    PublishLocallySelected(value);
    const auto device = Device();
    if (value == 1 && MLsrvApi::Call(&mlsrv_TPCgenericDevice_get_LocallySelected, device))
        Beoutils::DWriteLn("Vi gen-aktiverer !!");
    if (value == 0 && !MLsrvApi::Call(&mlsrv_TPCgenericDevice_get_LocallySelected, device))
        Beoutils::DWriteLn("Vi dobbelt-slukker !!");
    if (value == 0 && MLsrvApi::Call(&mlsrv_TPCgenericDevice_get_LocallySelected, device))
        Beoutils::DWriteLn("Vi slukker");
    if (value == 1 && !MLsrvApi::Call(&mlsrv_TPCgenericDevice_get_LocallySelected, device))
        Beoutils::DWriteLn("Vi tænder!!");
    DeviceInvoke([device, value] {
        if (value == 0)
            MLsrvApi::Call(&mlsrv_TPCgenericDevice_DeactivateLocallySelected, device, 1);
        else
            MLsrvApi::Call(&mlsrv_TPCgenericDevice_ActivateLocallySelected, device, 3);
    });
}

void TPcNetMusicProxy::SetDeviceDistributing(int value)
{
    Beoutils::OutputDebugString("** TPcNetMusicProxy.SetDeviceDistributing(" + std::to_string(value) + ")");
    Beoutils::DWriteLn(std::format("{}.SetDeviceDistributing: Value: {}", DotNet::TypeName(typeid(*this)), value));
    DeviceDeblank();
}

int TPcNetMusicProxy::ActivatedFromVM()
{
    const auto device = Device();
    return AdminThread::Invoke(Admin(), [device] {
        const auto x = MLsrvApi::Call(&mlsrv_TPCgenericDevice_get_LinkConnectSender, device);
        MLsrvApi::Call(&mlsrv_TPCgenericDevice_set_LinkConnectSender, device, 0);
        return static_cast<int>(x);
    });
}

void TPcNetMusicProxy::ActivateSourceInTobler(bool activate)
{
    TMlSourceProxy::ActivateSourceInTobler(activate);
    if (const auto system = mainSystem())
        system->UpdateMLDistributing();
}

void TPcNetMusicProxy::SetDistributingPropertyInSystemNode(bool value)
{
    TMlSourceProxy::SetDistributingPropertyInSystemNode(value);
    Beoutils::DWriteLn(std::format("{}.SetDistributingPropertyInSystemNode: Value: {}", DotNet::TypeName(typeid(*this)), value ? 1 : 0));
    if (const auto system = mainSystem())
        system->UpdateMLDistributing();
    if (value)
    {
        distributing = true;
        const auto radio = reinterpret_cast<mlsrv_TPCgenericDevice*>(MLsrvApi::Call(&mlsrv_TPCsources_get_Radio, MLsrvApi::Call(&mlsrv_TMLserverAdmin_get_PCsources, Admin())));
        if (MLsrvApi::Call(&mlsrv_TPCgenericDevice_get_LocallySelected, radio))
        {
            const auto device = Device();
            DeviceInvoke([device] { MLsrvApi::Call(&mlsrv_TPCgenericDevice_ActivateLocallySelected, device, 3); });
            Beoutils::OutputDebugString("We now select the N-music locally because the \"flade\" has to follow");
        }
        MLsrvApi::Call(&mlsrv_TTimer_set_Interval, infoTimer, 1000);
        MLsrvApi::Call(&mlsrv_TTimer_set_Enabled, infoTimer, 1);
        Beoutils::OutputDebugString("Request INFOtags");
    }
    else
    {
        distributing = false;
        Beoutils::OutputDebugString("VI SENDER STOP-Nmusic");
        Client().Send(Ipc().NameId("PcNetMusic"), Ipc().NameId("DeactivateSound"), Bytes(0x10));
    }
}

void TPcNetMusicProxy::InfoTimerEvent()
{
    MLsrvApi::Call(&mlsrv_TTimer_set_Enabled, infoTimer, 0);
    RequestInfoTags();
}

void TPcNetMusicProxy::RequestInfoTags()
{
    ReadStatusTag();
    auto p = StatusTag().Find(InfoTagKey, 0x82D);
    if (!p)
        return;
    if (DotNet::ToInt32(*StatusTag().Data(), static_cast<size_t>(*p)) == 1)
        SendInfoTags(*StatusTag().Data(), *p);
    StatusTag().Release(p);
}

void TPcNetMusicProxy::IpcOnStatusTag(TBeoIpcMessage& message)
{
    TMlSourceProxy::IpcOnStatusTag(message);
    if (message.Sender() != GetTargetId())
        return;
    auto p = StatusTag().Find(InfoTagKey, 0x82D);
    if (!p)
        return;
    if (DotNet::ToInt32(*StatusTag().Data(), static_cast<size_t>(*p)) == 1 && distributing)
    {
        MLsrvApi::Call(&mlsrv_TTimer_set_Enabled, infoTimer, 0);
        SendInfoTags(*StatusTag().Data(), *p);
    }
    StatusTag().Release(p);
}

void TPcNetMusicProxy::SendInfoTags(const Bytes& data, int p)
{
    auto header = InfoHeader(data, p, mlsrv_MlSource_NMusic);
    const auto texts = InfoTexts(data, p);
    const auto device = Device();
    DeviceInvoke([&header, &texts, device] {
        MLsrvApi::Call(&mlsrv_TPCgenericDevice_set_MenuNameKey, device, "N.MUSIC");
        const auto menuName = MLsrvApi::String([device](char* buffer, int32_t size) { return MLsrvApi::Call(&mlsrv_TPCgenericDevice_GetMenuName, device, buffer, size); });
        MLsrvApi::Call(&mlsrv_TPCgenericDevice_SetDisplayText, device, menuName ? menuName->c_str() : nullptr);
        for (auto kind = 1; kind <= 6; kind++)
        {
            header[0] = static_cast<uint8_t>(kind);
            MLsrvApi::Call(&mlsrv_TPCgenericDevice_SendStaticText, device, header.data(), static_cast<int32_t>(header.size()), texts[static_cast<size_t>(kind - 1)].c_str());
        }
    });
}

Bytes TPcNetMusicProxy::InfoHeader(const Bytes& data, int p, uint8_t source)
{
    const auto at = [&](int offset) { return data[static_cast<size_t>(p + offset)]; };
    Bytes h(12);
    h[1] = at(0x615);
    h[2] = at(0x614);
    h[3] = InfoMode(at(0x828));
    h[4] = source;
    h[5] = at(0x824);
    h[6] = at(0x619);
    h[7] = at(0x618);
    h[8] = at(0x621);
    h[9] = at(0x620);
    h[10] = at(0x61D);
    h[11] = at(0x61C);
    return h;
}

uint8_t TPcNetMusicProxy::InfoMode(uint8_t value)
{
    switch (value)
    {
    case 0:
        return 2;
    case 1:
        return 1;
    case 2:
        return 0;
    case 3:
        return 3;
    case 4:
        return 4;
    default:
        return 2;
    }
}

std::vector<std::string> TPcNetMusicProxy::InfoTexts(const Bytes& data, int p)
{
    std::vector<std::string> texts;
    for (const auto o : {0x304, 0x204, 0x104, 0x4, 0x624, 0x724})
        texts.push_back(ShortString(data, p + o));
    return texts;
}

std::string TPcNetMusicProxy::ShortString(const Bytes& data, int offset)
{
    const auto at = static_cast<size_t>(offset);
    return DotNet::Latin1ToUtf8(data.data() + at + 1, std::min<size_t>(data[at], data.size() - at - 1));
}

} // namespace BeoIpcML
