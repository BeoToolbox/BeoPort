// C++ port of BeoMediaCommunication.cs.
#include "BeoMediaCommunication.h"

#include <algorithm>
#include <system_error>

namespace BeoIpcML {

// ---- TBeoMutex ----

TBeoMutex::~TBeoMutex()
{
    Dispose();
}

void TBeoMutex::Open(const std::string& name)
{
    bool existed;
    Open(name, existed);
}

void TBeoMutex::Open(const std::string& name, bool& existed)
{
    const auto h = CreateMutexW(nullptr, FALSE, DotNet::Wide(name).c_str());
    const auto error = GetLastError();
    if (h == nullptr)
        throw std::system_error(static_cast<int>(error), std::system_category());
    existed = error == ERROR_ALREADY_EXISTS;
    handle = h;
}

bool TBeoMutex::Lock(uint32_t timeout)
{
    const auto result = WaitForSingleObject(handle, timeout);
    if (!(result == 0 || result == 0x80))
        return false;
    owner = GetCurrentThreadId();
    count++;
    return true;
}

bool TBeoMutex::GetLocked() const
{
    return owner != 0 && owner == GetCurrentThreadId();
}

void TBeoMutex::UnLock()
{
    if (owner == GetCurrentThreadId())
    {
        count--;
        if (count == 0)
            owner = 0;
    }
    ReleaseMutex(handle);
}

void TBeoMutex::Close()
{
    if (handle == nullptr)
        return;
    while (ReleaseMutex(handle))
    {
    }
    CloseHandle(handle);
    handle = nullptr;
    owner = 0;
    count = 0;
}

void TBeoMutex::Dispose()
{
    Close();
}

// ---- TBeoEvent ----

TBeoEvent::~TBeoEvent()
{
    Dispose();
}

void TBeoEvent::Open(const std::string& name, bool manualReset, bool initialState, bool& existed)
{
    const auto h = CreateEventW(nullptr, manualReset, initialState, DotNet::Wide(name).c_str());
    const auto error = GetLastError();
    if (h == nullptr)
        throw std::system_error(static_cast<int>(error), std::system_category());
    existed = error == ERROR_ALREADY_EXISTS;
    handle = h;
}

void TBeoEvent::Signal()
{
    SetEvent(handle);
}

bool TBeoEvent::Wait(uint32_t timeout)
{
    const auto result = WaitForSingleObject(handle, timeout);
    return result == 0 || result == 0x80;
}

void TBeoEvent::Dispose()
{
    if (handle != nullptr)
        CloseHandle(handle);
    handle = nullptr;
}

// ---- TBeoProcess ----

namespace {

// Process.Start(new ProcessStartInfo(application, parameters) { UseShellExecute = false }); null on error.
HANDLE Start(const std::string& application, const std::string& parameters)
{
    auto commandLine = DotNet::Wide("\"" + application + "\"" + (parameters.empty() ? "" : " " + parameters));
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION information{};
    if (!CreateProcessW(DotNet::Wide(application).c_str(), commandLine.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr,
            &startup, &information))
        return nullptr;
    CloseHandle(information.hThread);
    return information.hProcess;
}

} // namespace

TBeoProcess::~TBeoProcess()
{
    Dispose();
}

bool TBeoProcess::Execute(const std::string& application, const std::string& parameters)
{
    process = Start(application, parameters);
    return process != nullptr;
}

bool TBeoProcess::ExecuteAsync(const std::string& application, const std::string& parameters)
{
    const auto started = Start(application, parameters);
    if (started == nullptr)
        return false;
    CloseHandle(started);
    return true;
}

void TBeoProcess::Dispose()
{
    if (process != nullptr)
        CloseHandle(process);
    process = nullptr;
}

// ---- BeoMediaCommunication ----

namespace BeoMediaCommunication {

LRESULT BeoSendMessage(HWND window, UINT message, WPARAM wParam, LPARAM lParam, bool block, int timeout)
{
    if (!block && timeout == -1)
        return SendMessageW(window, message, wParam, lParam);
    const UINT flags = block ? SMTO_BLOCK : SMTO_NORMAL;
    DWORD_PTR result = 0;
    return SendMessageTimeoutW(window, message, wParam, lParam, flags, static_cast<UINT>(timeout), &result) == 0
        ? 0
        : static_cast<LRESULT>(result);
}

uint32_t BeoWaitForMultipleObjects(const std::vector<HANDLE>& handles, bool waitAll, uint32_t timeout)
{
    return WaitForMultipleObjects(static_cast<DWORD>(handles.size()), handles.data(), waitAll, timeout);
}

} // namespace BeoMediaCommunication

// ---- TBeoTimer ----

TBeoTimer::TBeoTimer(std::function<void(std::function<void()>)> post) : post(std::move(post))
{
    timer = CreateThreadpoolTimer(&TimerCallback, this, nullptr);
}

TBeoTimer::~TBeoTimer()
{
    Dispose();
}

void CALLBACK TBeoTimer::TimerCallback(PTP_CALLBACK_INSTANCE, PVOID context, PTP_TIMER)
{
    auto self = static_cast<TBeoTimer*>(context);
    self->post([self] { self->Refresh(true); });
}

void TBeoTimer::Add(std::any objects, std::any data, TBeoTimerEvent onTimer, int64_t due)
{
    Entry entry{std::move(objects), std::move(data), onTimer, due};
    const auto index = std::find_if(items.begin(), items.end(), [due](const Entry& e) { return e.Due > due; });
    items.insert(index, std::move(entry));
    Refresh(false);
}

void TBeoTimer::Remove(TBeoTimerEvent onTimer)
{
    std::erase_if(items, [&](const Entry& e) { return e.Event == onTimer; });
    Refresh(false);
}

bool TBeoTimer::Contains(TBeoTimerEvent onTimer) const
{
    return std::any_of(items.begin(), items.end(), [&](const Entry& e) { return e.Event == onTimer; });
}

void TBeoTimer::Refresh(bool fire)
{
    if (fire)
    {
        while (!items.empty() && DotNet::TickCount64() >= items[0].Due)
        {
            auto entry = items[0];
            items.erase(items.begin());
            entry.Event.Code(entry.Event.Object, *this, entry.Data, entry.Due);
        }
    }
    if (items.empty())
    {
        Change(-1);
        return;
    }
    const auto wait = items[0].Due - DotNet::TickCount64();
    Change(wait < 5 ? 0 : wait);
}

void TBeoTimer::Change(int64_t wait)
{
    if (timer == nullptr)
        return;
    if (wait < 0)
    {
        SetThreadpoolTimer(timer, nullptr, 0, 0);
        return;
    }
    // Negative FILETIME = relative time in 100 ns units.
    ULARGE_INTEGER relative;
    relative.QuadPart = static_cast<ULONGLONG>(-wait * 10000);
    FILETIME dueTime;
    dueTime.dwLowDateTime = relative.LowPart;
    dueTime.dwHighDateTime = relative.HighPart;
    SetThreadpoolTimer(timer, &dueTime, 0, 0);
}

void TBeoTimer::Dispose()
{
    if (timer == nullptr)
        return;
    SetThreadpoolTimer(timer, nullptr, 0, 0);
    WaitForThreadpoolTimerCallbacks(timer, TRUE);
    CloseThreadpoolTimer(timer);
    timer = nullptr;
}

// ---- Beolinkmediainformation ----

namespace Beolinkmediainformation {

uint8_t ProductName()
{
    return 1;
}

} // namespace Beolinkmediainformation

} // namespace BeoIpcML
