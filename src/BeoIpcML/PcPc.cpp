// C++ port of PcPc.cs.
#include "PcPc.h"

#include "Beoutils.h"

#include <exception>

namespace BeoIpcML {

TPcPc::TPcPc(TBeoIpc& ipc, mlsrv_TMLserverAdmin* admin, std::function<void(std::function<void()>)> post)
    : TMlSource(ipc, admin, std::move(post), "PcPc", ";PcPc")
{
    const auto p = P();
    MLsrvApi::Call(&mlsrv_TPCgenericDevice_OnStatus,
        p, [](void* context, mlsrv_TPCgenericDevice*) {
            MLsrvApi::Callback([&] {
                auto self = static_cast<TPcPc*>(context);
                self->Post([self] { self->DeviceStatusChange(); });
            });
        },
        this);
    MLsrvApi::Call(&mlsrv_TPCgenericDevice_OnKey,
        p, [](void* context, mlsrv_TPCgenericDevice*, uint8_t, uint8_t key, uint8_t, uint8_t) {
            MLsrvApi::Callback([&] {
                auto self = static_cast<TPcPc*>(context);
                self->Post([self, key] { self->KeyToCommand(key); });
            });
        },
        this);
    AdminThread::Invoke(Admin(), [this] { MLsrvApi::Call(&mlsrv_TBOaudio_SetSoundSwSource, MLsrvApi::Call(&mlsrv_TMLserverAdmin_get_BOaudio, Admin()), mlsrv_SoundSwSource_PcInput); });
}

int TPcPc::ReadMixSound()
{
    return Beoutils::RegReadInteger(HKEY_CURRENT_USER, Beoutils::BeolinkPC, "MixSound", 0);
}

void TPcPc::IpcOpen(TBeoIpcMessage& message)
{
    statusRead = false;
    if (!TBeoIpcClient::IsNotCall(message))
    {
        Result(message, Bytes(12));
        Client().Send(Client().Id(), message.Name(), message.Data());
        return;
    }
    TMlSource::IpcOpen(message);
    if (ReadMixSound() != 0)
    {
        const auto p = P();
        AdminThread::Invoke(Admin(), [p] { MLsrvApi::Call(&mlsrv_TPCgenericDevice_ActivateLocallySelected, p, 3); });
    }
}

void TPcPc::IpcClose(TBeoIpcMessage& message)
{
    if (CloseLocked())
        return;
    if (message.Data().size() >= 8 && ReadMixSound() != 0 && DotNet::ToInt32(message.Data(), 4) != 0)
    {
        Result(message, Ints({0}));
        return;
    }
    BlankActive = true;
    TMlSource::IpcClose(message);
}

void TPcPc::SetDeviceActive(int value)
{
    Beoutils::DWriteLn("SetDeviceActive: " + std::to_string(value));
    try
    {
        const auto p = P();
        const auto audio = MLsrvApi::Call(&mlsrv_TMLserverAdmin_get_BOaudio, Admin());
        if (ReadMixSound() == 1)
        {
            AdminThread::Invoke(Admin(), [value, p, audio] {
                if (value == 1)
                {
                    MLsrvApi::Call(&mlsrv_TBOaudio_SetSoundSwSource, audio, mlsrv_SoundSwSource_PcInput);
                }
                const auto source = MLsrvApi::Call(&mlsrv_TBOaudio_get_SoundSwSource, audio);
                if (value == 0)
                    MLsrvApi::Call(&mlsrv_TPCgenericDevice_DeactivateLocallySelected, p, 1);
                else
                    MLsrvApi::Call(&mlsrv_TPCgenericDevice_ActivateLocallySelected, p, 3);
                MLsrvApi::Call(&mlsrv_TBOaudio_SetSoundSwSource, audio, source);
            });
        }
        else
        {
            AdminThread::Invoke(Admin(), [value, p] {
                if (value == 0)
                    MLsrvApi::Call(&mlsrv_TPCgenericDevice_DeactivateLocallySelected, p, 1);
                else
                    MLsrvApi::Call(&mlsrv_TPCgenericDevice_ActivateLocallySelected, p, 3);
            });
        }
    }
    catch (const std::exception&)
    {
        // swallowed as in the original
    }
}

} // namespace BeoIpcML
