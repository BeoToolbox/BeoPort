// C++ port of CommandHookProxy.cs.
#include "CommandHookProxy.h"

#include "Beoutils.h"

#include <utility>

namespace BeoIpcML {

TIpcCommandHookProxy::TIpcCommandHookProxy(TBeoIpc& ipc, mlsrv_TMLserverAdmin* admin, std::function<void(std::function<void()>)> post)
    : TIpcSourceProxy(ipc), post(std::move(post))
{
    Client().SetClientName("PcCommandHook" + Client().ClientName());
    Client().SetClientTypes(Client().ClientTypes() + ";" + "PcCommandHook" + "Proxy");
    // C++ port: an exception in a hook returns 0 (C#: the hook returns nothing; MLsrv treats it as not handled).
    MLsrvApi::Call(&mlsrv_TMLserverAdmin_set_MLHook,
        admin, [](void* context, mlsrv_Object* sender, const char* text) -> int { int result = 0; MLsrvApi::Callback([&] { result = static_cast<TIpcCommandHookProxy*>(context)->MLHook(sender, text); }); return result; },
        this);
    MLsrvApi::Call(&mlsrv_TMLserverAdmin_set_IRHook,
        admin, [](void* context, mlsrv_Object* sender, const char* text) -> int { int result = 0; MLsrvApi::Callback([&] { result = static_cast<TIpcCommandHookProxy*>(context)->HookToIR(sender, text); }); return result; },
        this);
    standbyTimer = MLsrvApi::Call(&mlsrv_TTimer_Create);
    MLsrvApi::Call(&mlsrv_TTimer_set_Enabled, standbyTimer, 0);
    MLsrvApi::Call(&mlsrv_TTimer_set_Interval, standbyTimer, 50);
    MLsrvApi::Call(&mlsrv_TTimer_OnTimer,
        standbyTimer, [](void* context) {
            MLsrvApi::Callback([&] {
                auto self = static_cast<TIpcCommandHookProxy*>(context);
                self->post([self] { self->StandbyTimerEvent(); });
            });
        },
        this);
    allStandbyTimer = MLsrvApi::Call(&mlsrv_TTimer_Create);
    MLsrvApi::Call(&mlsrv_TTimer_set_Enabled, allStandbyTimer, 0);
    MLsrvApi::Call(&mlsrv_TTimer_set_Interval, allStandbyTimer, 50);
    MLsrvApi::Call(&mlsrv_TTimer_OnTimer,
        allStandbyTimer, [](void* context) {
            MLsrvApi::Callback([&] {
                auto self = static_cast<TIpcCommandHookProxy*>(context);
                self->post([self] { self->AllStandbyTimerEvent(); });
            });
        },
        this);
}

TIpcCommandHookProxy::~TIpcCommandHookProxy()
{
    MLsrvApi::Call(&mlsrv_TTimer_Destroy, allStandbyTimer);
    MLsrvApi::Call(&mlsrv_TTimer_Destroy, standbyTimer);
}

std::optional<Bytes> TIpcCommandHookProxy::HexTextToBytes(const char* text)
{
    return MLsrvApi::Array<uint8_t>([text](uint8_t* buffer, int32_t size) { return MLsrvApi::Call(&mlsrv_TMLserverAdmin_HexTextToBytes, text, 0x12C, buffer, size); });
}

bool TIpcCommandHookProxy::MLHook(mlsrv_Object*, const char* text)
{
    const auto b = HexTextToBytes(text);
    if (!b)
    {
        Beoutils::OutputDebugString("ERROR - TIpcCommandHookProxy.HookToIR conversion error");
        return false;
    }
    if (At(*b, 0) == mlsrv_MlNode_All && At(*b, 3) == mlsrv_MlTelegramType_CommandA
        && At(*b, 7) == static_cast<uint8_t>(mlsrv_MlPayload_StandbyHard) && At(*b, 6) == 0 && At(*b, 9) == 1)
        MLsrvApi::Call(&mlsrv_TTimer_set_Enabled, allStandbyTimer, 1);
    return false;
}

bool TIpcCommandHookProxy::HookToIR(mlsrv_Object*, const char* text)
{
    const auto b = HexTextToBytes(text);
    if (!b)
    {
        Beoutils::OutputDebugString("ERROR - TIpcCommandHookProxy.HookToIR conversion error");
        return false;
    }
    if (At(*b, 0) == 0 && At(*b, 1) == 1 && At(*b, 3) == mlsrv_Beo4Key_Standby)
        MLsrvApi::Call(&mlsrv_TTimer_set_Enabled, standbyTimer, 1);
    else if (At(*b, 0) == 0 && At(*b, 1) == 0x0F && At(*b, 3) == mlsrv_Beo4Key_Standby)
        MLsrvApi::Call(&mlsrv_TTimer_set_Enabled, allStandbyTimer, 1);
    return false;
}

void TIpcCommandHookProxy::StandbyTimerEvent()
{
    MLsrvApi::Call(&mlsrv_TTimer_set_Enabled, standbyTimer, 0);
    if (IsAttached())
        Client().Send(GetTargetId(), Ipc().NameId("Standby"), Ints({0, GetTargetId(), 0, 0}));
}

void TIpcCommandHookProxy::AllStandbyTimerEvent()
{
    MLsrvApi::Call(&mlsrv_TTimer_set_Enabled, allStandbyTimer, 0);
    if (IsAttached())
        Client().Send(GetTargetId(), Ipc().NameId("AllStandby"), Ints({0, GetTargetId(), 0, 0}));
}

} // namespace BeoIpcML
