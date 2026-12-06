// C++ port of BeoMediaCommunication.cs.
// Helper classes from BeoMediaCommunication.bpl (units BeoSync, BeoMessageWindow and others) that BeoIPC uses.
// In the original a separate package; in the rebuild they live in BeoIpcML.exe because only this program needs them.
// Unit assignment within the package: Assumption (only TBeoMutex/TBeoMessageWindow are confirmed via import names).
#pragma once

#include "DotNet.h"

#include <windows.h>

#include <any>
#include <cstdint>
#include <functional>
#include <stdexcept>
#include <string>
#include <vector>

namespace BeoIpcML {

/// <summary>Exception class of the B&amp;O libraries (original: EBeoException).</summary>
class EBeoException final : public std::runtime_error
{
public:
    explicit EBeoException(const std::string& message) : std::runtime_error(message) {}
};

/// <summary>Failed Assert (original: System.@Assert, asserts are compiled into the shipped build).</summary>
class EAssertionFailed final : public std::runtime_error
{
public:
    explicit EAssertionFailed(const std::string& message) : std::runtime_error(message) {}
};

/// <summary>
/// Named mutex (original: Beosync.TBeoMutex). Remembers the owning thread and the lock depth,
/// so that <see cref="GetLocked"/> can answer without a system call.
/// </summary>
class TBeoMutex final
{
public:
    static constexpr uint32_t Infinite = 0xFFFFFFFF;

    TBeoMutex() = default;
    ~TBeoMutex();
    TBeoMutex(const TBeoMutex&) = delete;
    TBeoMutex& operator=(const TBeoMutex&) = delete;

    /// <summary>Open(Name): CreateMutexA(nil, FALSE, Name); error → RaiseLastWin32Error.</summary>
    void Open(const std::string& name);

    /// <summary>Open(Name, var Existed): Existed = GetLastError 183 (ERROR_ALREADY_EXISTS).</summary>
    void Open(const std::string& name, bool& existed);

    /// <summary>Lock(Timeout): WaitForSingleObject; 0 or 0x80 (abandoned) = success, then remember the owner, counter +1.</summary>
    bool Lock(uint32_t timeout);

    /// <summary>GetLocked: the current thread owns the mutex.</summary>
    bool GetLocked() const;

    /// <summary>UnLock: for the owner counter −1 (at 0 clear the owner), ReleaseMutex.</summary>
    void UnLock();

    /// <summary>Close: ReleaseMutex until error, CloseHandle.</summary>
    void Close();

    void Dispose();

    HANDLE Handle() const { return handle; }

private:
    HANDLE handle = nullptr;
    DWORD owner = 0;
    int count = 0;
};

/// <summary>Named event (original: Beosync.TBeoEvent).</summary>
class TBeoEvent final
{
public:
    TBeoEvent() = default;
    ~TBeoEvent();
    TBeoEvent(const TBeoEvent&) = delete;
    TBeoEvent& operator=(const TBeoEvent&) = delete;

    /// <summary>Open(Name, ManualReset, InitialState, var Existed) = CreateEventA(nil, ManualReset, InitialState, Name).</summary>
    void Open(const std::string& name, bool manualReset, bool initialState, bool& existed);

    /// <summary>Signal = SetEvent.</summary>
    void Signal();

    /// <summary>Wait(t) = WaitForSingleObject, success at 0/0x80.</summary>
    bool Wait(uint32_t timeout);

    void Dispose();

    HANDLE Handle() const { return handle; }

private:
    HANDLE handle = nullptr;
};

/// <summary>
/// Program start (original: TBeoProcess from BeoMediaCommunication.bpl, Execute/ExecuteAsync).
/// Assumption: the parameters (False, 0x20, 1, True, 1) mean "no waiting, NORMAL_PRIORITY_CLASS, SW_SHOWNORMAL";
/// not read in the package. Execute keeps the process handle for the waiting in Launch.
/// </summary>
class TBeoProcess final
{
public:
    TBeoProcess() = default;
    ~TBeoProcess();
    TBeoProcess(const TBeoProcess&) = delete;
    TBeoProcess& operator=(const TBeoProcess&) = delete;

    /// <summary>Process handle for BeoWaitForMultipleObjects; 0 without a running process.</summary>
    HANDLE Handle() const { return process; }

    bool Execute(const std::string& application, const std::string& parameters);

    static bool ExecuteAsync(const std::string& application, const std::string& parameters);

    void Dispose();

private:
    HANDLE process = nullptr;
};

/// <summary>Free routines from BeoMediaCommunication.bpl.</summary>
namespace BeoMediaCommunication {

/// <summary>
/// BeoSendMessage(hwnd, msg, wParam, lParam, Block, Timeout): Block → SendMessageTimeoutA(…, SMTO_BLOCK, Timeout);
/// otherwise Timeout = −1 → SendMessageA; otherwise SendMessageTimeoutA(…, SMTO_NORMAL, Timeout). Error → 0.
/// </summary>
LRESULT BeoSendMessage(HWND window, UINT message, WPARAM wParam, LPARAM lParam, bool block, int timeout);

/// <summary>
/// BeoWaitForMultipleObjects([Ev, Proc], WaitAll=False, Timeout). Assumption: parameter meaning as WaitForMultipleObjects
/// (open point, 0x41ecb53).
/// </summary>
uint32_t BeoWaitForMultipleObjects(const std::vector<HANDLE>& handles, bool waitAll, uint32_t timeout);

} // namespace BeoMediaCommunication

class TBeoTimer;

/// <summary>
/// Event of an entry of <see cref="TBeoTimer"/> (original: TBeoTimerEvent = (Sender, Data, due time)).
/// C++ port: a Delphi method pointer (code and object), so that Remove/Contains can compare it like CompareEvents;
/// create it with <see cref="Of"/>.
/// </summary>
struct TBeoTimerEvent
{
    void (*Code)(void* object, TBeoTimer& sender, const std::any& data, int64_t due) = nullptr;
    void* Object = nullptr;

    template <auto Method, class C>
    static TBeoTimerEvent Of(C* object)
    {
        return {[](void* o, TBeoTimer& sender, const std::any& data, int64_t due) { (static_cast<C*>(o)->*Method)(sender, data, due); },
            object};
    }

    bool operator==(const TBeoTimerEvent&) const = default;
};

/// <summary>
/// Original: unit BeoTimer, class TBeoTimer (BeoMediaCommunication.bpl): list of one-shot jobs (Objects, Data, event,
/// due time in GetTickCount64), sorted by due time (Add, 0x40cd84; equal due time appended at the back). Refresh
/// (0x40caa4) sets a window timer to the first job; due jobs are taken out of the list and
/// then their event is called (Sender = Timer, Data, due time). Remove/Contains compare only the event
/// (CompareEvents: code and object). The threaded mode (SetThreaded) is not used by BeoIpcML.
/// Rebuild: instead of SetTimer on its own window a System.Threading.Timer that puts the check via <c>post</c> into the
/// message loop thread; so the events run in the main thread as in the original.
/// C++ port: a thread pool timer (CreateThreadpoolTimer) instead of System.Threading.Timer.
/// </summary>
class TBeoTimer final
{
public:
    explicit TBeoTimer(std::function<void(std::function<void()>)> post);
    ~TBeoTimer();
    TBeoTimer(const TBeoTimer&) = delete;
    TBeoTimer& operator=(const TBeoTimer&) = delete;

    /// <summary>Add (0x40cd84): insert the job sorted by due time, then Refresh.</summary>
    void Add(std::any objects, std::any data, TBeoTimerEvent onTimer, int64_t due);

    /// <summary>Remove (0x40ce48): remove all jobs with this event, then Refresh.</summary>
    void Remove(TBeoTimerEvent onTimer);

    /// <summary>Contains (0x40cf28): is there a job with this event?</summary>
    bool Contains(TBeoTimerEvent onTimer) const;

    void Dispose();

private:
    struct Entry
    {
        std::any Objects;
        std::any Data;
        TBeoTimerEvent Event;
        int64_t Due;
    };

    // Refresh (0x40caa4): on fire process the due jobs (first remove, then event), then set the timer to
    // the first job (in the original from 5 ms remaining time SetTimer, otherwise WM_TIMER immediately via PostMessage).
    void Refresh(bool fire);

    // Timer.Change(wait, Infinite); wait < 0 = Timeout.Infinite.
    void Change(int64_t wait);

    static void CALLBACK TimerCallback(PTP_CALLBACK_INSTANCE instance, PVOID context, PTP_TIMER timer);

    std::vector<Entry> items;  // +0x28
    std::function<void(std::function<void()>)> post;
    PTP_TIMER timer = nullptr;
};

/// <summary>Original: unit Beolinkmediainformation (BeoMediaCommunication.bpl).</summary>
namespace Beolinkmediainformation {

/// <summary>
/// ProductName (0x43017c in the package): byte set by the unit initialization (0x430374): 0 without BeoLink PC hardware,
/// 1 with, 2 if additionally a registry value decrypted with the machine key (TBeoMachineCrypt) matches a
/// specific product id. Not rebuilt because the hardware check and the decryption are part of the
/// foreign package (not BeoIpcML.exe). Assumption: 1 (box present, no special id).
/// </summary>
uint8_t ProductName();

} // namespace Beolinkmediainformation

} // namespace BeoIpcML
