using System.ComponentModel;
using System.Diagnostics;
using System.Runtime.InteropServices;

// Helper classes from BeoMediaCommunication.bpl (units BeoSync, BeoMessageWindow and others) that BeoIPC uses.
// In the original a separate package; in the rebuild they live in BeoIpcML.exe because only this program needs them.
// Unit assignment within the package: Assumption (only TBeoMutex/TBeoMessageWindow are confirmed via import names).
namespace BeoIpcML;

/// <summary>Exception class of the B&amp;O libraries (original: EBeoException).</summary>
public sealed class EBeoException(string message) : Exception(message);

/// <summary>Failed Assert (original: System.@Assert, asserts are compiled into the shipped build).</summary>
public sealed class EAssertionFailed(string message) : Exception(message);

/// <summary>
/// Named mutex (original: Beosync.TBeoMutex). Remembers the owning thread and the lock depth,
/// so that <see cref="GetLocked"/> can answer without a system call.
/// </summary>
public sealed class TBeoMutex : IDisposable
{
    public const uint Infinite = 0xFFFFFFFF;

    private nint handle;
    private uint owner;
    private int count;

    /// <summary>Open(Name): CreateMutexA(nil, FALSE, Name); error → RaiseLastWin32Error.</summary>
    public void Open(string name) => Open(name, out _);

    /// <summary>Open(Name, var Existed): Existed = GetLastError 183 (ERROR_ALREADY_EXISTS).</summary>
    public void Open(string name, out bool existed)
    {
        var h = CreateMutexW(0, false, name);
        if (h == 0)
            throw new Win32Exception(Marshal.GetLastPInvokeError());
        existed = Marshal.GetLastPInvokeError() == 183;
        handle = h;
    }

    /// <summary>Lock(Timeout): WaitForSingleObject; 0 or 0x80 (abandoned) = success, then remember the owner, counter +1.</summary>
    public bool Lock(uint timeout)
    {
        var result = WaitForSingleObject(handle, timeout);
        if (result is not (0 or 0x80))
            return false;
        owner = GetCurrentThreadId();
        count++;
        return true;
    }

    /// <summary>GetLocked: the current thread owns the mutex.</summary>
    public bool GetLocked() => owner != 0 && owner == GetCurrentThreadId();

    /// <summary>UnLock: for the owner counter −1 (at 0 clear the owner), ReleaseMutex.</summary>
    public void UnLock()
    {
        if (owner == GetCurrentThreadId())
        {
            count--;
            if (count == 0)
                owner = 0;
        }
        ReleaseMutex(handle);
    }

    /// <summary>Close: ReleaseMutex until error, CloseHandle.</summary>
    public void Close()
    {
        if (handle == 0)
            return;
        while (ReleaseMutex(handle))
        {
        }
        CloseHandle(handle);
        handle = 0;
        owner = 0;
        count = 0;
    }

    public void Dispose() => Close();

    internal nint Handle => handle;

    [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
    private static extern nint CreateMutexW(nint attributes, bool initialOwner, string name);

    [DllImport("kernel32.dll")]
    private static extern uint WaitForSingleObject(nint handle, uint milliseconds);

    [DllImport("kernel32.dll")]
    private static extern bool ReleaseMutex(nint handle);

    [DllImport("kernel32.dll")]
    internal static extern bool CloseHandle(nint handle);

    [DllImport("kernel32.dll")]
    internal static extern uint GetCurrentThreadId();
}

/// <summary>Named event (original: Beosync.TBeoEvent).</summary>
public sealed class TBeoEvent : IDisposable
{
    private nint handle;

    /// <summary>Open(Name, ManualReset, InitialState, var Existed) = CreateEventA(nil, ManualReset, InitialState, Name).</summary>
    public void Open(string name, bool manualReset, bool initialState, out bool existed)
    {
        var h = CreateEventW(0, manualReset, initialState, name);
        if (h == 0)
            throw new Win32Exception(Marshal.GetLastPInvokeError());
        existed = Marshal.GetLastPInvokeError() == 183;
        handle = h;
    }

    /// <summary>Signal = SetEvent.</summary>
    public void Signal() => SetEvent(handle);

    /// <summary>Wait(t) = WaitForSingleObject, success at 0/0x80.</summary>
    public bool Wait(uint timeout) => WaitForSingleObject(handle, timeout) is 0 or 0x80;

    public void Dispose()
    {
        if (handle != 0)
            TBeoMutex.CloseHandle(handle);
        handle = 0;
    }

    internal nint Handle => handle;

    [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
    private static extern nint CreateEventW(nint attributes, bool manualReset, bool initialState, string name);

    [DllImport("kernel32.dll")]
    private static extern bool SetEvent(nint handle);

    [DllImport("kernel32.dll")]
    private static extern uint WaitForSingleObject(nint handle, uint milliseconds);
}

/// <summary>
/// Program start (original: TBeoProcess from BeoMediaCommunication.bpl, Execute/ExecuteAsync).
/// Assumption: the parameters (False, 0x20, 1, True, 1) mean "no waiting, NORMAL_PRIORITY_CLASS, SW_SHOWNORMAL";
/// not read in the package. Execute keeps the process handle for the waiting in Launch.
/// </summary>
public sealed class TBeoProcess : IDisposable
{
    private Process? process;

    /// <summary>Process handle for BeoWaitForMultipleObjects; 0 without a running process.</summary>
    public nint Handle => process?.Handle ?? 0;

    public bool Execute(string application, string parameters)
    {
        try
        {
            process = Process.Start(new ProcessStartInfo(application, parameters) { UseShellExecute = false });
            return process is not null;
        }
        catch (Exception)
        {
            return false;
        }
    }

    public static bool ExecuteAsync(string application, string parameters)
    {
        try
        {
            using var started = Process.Start(new ProcessStartInfo(application, parameters) { UseShellExecute = false });
            return started is not null;
        }
        catch (Exception)
        {
            return false;
        }
    }

    public void Dispose() => process?.Dispose();
}

/// <summary>Free routines from BeoMediaCommunication.bpl.</summary>
public static class BeoMediaCommunication
{
    /// <summary>
    /// BeoSendMessage(hwnd, msg, wParam, lParam, Block, Timeout): Block → SendMessageTimeoutA(…, SMTO_BLOCK, Timeout);
    /// otherwise Timeout = −1 → SendMessageA; otherwise SendMessageTimeoutA(…, SMTO_NORMAL, Timeout). Error → 0.
    /// </summary>
    public static nint BeoSendMessage(nint window, uint message, nint wParam, nint lParam, bool block, int timeout)
    {
        if (!block && timeout == -1)
            return SendMessageW(window, message, wParam, lParam);
        var flags = block ? 1u : 0u; // SMTO_BLOCK / SMTO_NORMAL
        return SendMessageTimeoutW(window, message, wParam, lParam, flags, (uint)timeout, out var result) == 0 ? 0 : result;
    }

    /// <summary>
    /// BeoWaitForMultipleObjects([Ev, Proc], WaitAll=False, Timeout). Assumption: parameter meaning as WaitForMultipleObjects
    /// (open point, 0x41ecb53).
    /// </summary>
    public static uint BeoWaitForMultipleObjects(nint[] handles, bool waitAll, uint timeout) =>
        WaitForMultipleObjects((uint)handles.Length, handles, waitAll, timeout);

    [DllImport("user32.dll")]
    private static extern nint SendMessageW(nint window, uint message, nint wParam, nint lParam);

    [DllImport("user32.dll")]
    private static extern nint SendMessageTimeoutW(nint window, uint message, nint wParam, nint lParam, uint flags, uint timeout, out nint result);

    [DllImport("kernel32.dll")]
    private static extern uint WaitForMultipleObjects(uint count, nint[] handles, bool waitAll, uint milliseconds);
}

/// <summary>Event of an entry of <see cref="TBeoTimer"/> (original: TBeoTimerEvent = (Sender, Data, due time)).</summary>
public delegate void TBeoTimerEvent(TBeoTimer sender, object? data, long due);

/// <summary>
/// Original: unit BeoTimer, class TBeoTimer (BeoMediaCommunication.bpl): list of one-shot jobs (Objects, Data, event,
/// due time in GetTickCount64), sorted by due time (Add, 0x40cd84; equal due time appended at the back). Refresh
/// (0x40caa4) sets a window timer to the first job; due jobs are taken out of the list and
/// then their event is called (Sender = Timer, Data, due time). Remove/Contains compare only the event
/// (CompareEvents: code and object). The threaded mode (SetThreaded) is not used by BeoIpcML.
/// Rebuild: instead of SetTimer on its own window a System.Threading.Timer that puts the check via <c>post</c> into the
/// message loop thread; so the events run in the main thread as in the original.
/// </summary>
public sealed class TBeoTimer : IDisposable
{
    private sealed record Entry(object? Objects, object? Data, TBeoTimerEvent Event, long Due);

    private readonly List<Entry> items = [];  // +0x28
    private readonly Action<Action> post;
    private readonly Timer timer;

    public TBeoTimer(Action<Action> post)
    {
        this.post = post;
        timer = new Timer(_ => this.post(() => Refresh(true)), null, Timeout.Infinite, Timeout.Infinite);
    }

    /// <summary>Add (0x40cd84): insert the job sorted by due time, then Refresh.</summary>
    public void Add(object? objects, object? data, TBeoTimerEvent onTimer, long due)
    {
        var entry = new Entry(objects, data, onTimer, due);
        var index = items.FindIndex(e => e.Due > due);
        if (index < 0)
            items.Add(entry);
        else
            items.Insert(index, entry);
        Refresh(false);
    }

    /// <summary>Remove (0x40ce48): remove all jobs with this event, then Refresh.</summary>
    public void Remove(TBeoTimerEvent onTimer)
    {
        items.RemoveAll(e => e.Event.Equals(onTimer));
        Refresh(false);
    }

    /// <summary>Contains (0x40cf28): is there a job with this event?</summary>
    public bool Contains(TBeoTimerEvent onTimer) => items.Exists(e => e.Event.Equals(onTimer));

    // Refresh (0x40caa4): on fire process the due jobs (first remove, then event), then set the timer to
    // the first job (in the original from 5 ms remaining time SetTimer, otherwise WM_TIMER immediately via PostMessage).
    private void Refresh(bool fire)
    {
        if (fire)
        {
            while (items.Count > 0 && Environment.TickCount64 >= items[0].Due)
            {
                var entry = items[0];
                items.RemoveAt(0);
                entry.Event(this, entry.Data, entry.Due);
            }
        }
        if (items.Count == 0)
        {
            timer.Change(Timeout.Infinite, Timeout.Infinite);
            return;
        }
        var wait = items[0].Due - Environment.TickCount64;
        timer.Change(wait < 5 ? 0 : wait, Timeout.Infinite);
    }

    public void Dispose() => timer.Dispose();
}

/// <summary>Original: unit Beolinkmediainformation (BeoMediaCommunication.bpl).</summary>
public static class Beolinkmediainformation
{
    /// <summary>
    /// ProductName (0x43017c in the package): byte set by the unit initialization (0x430374): 0 without BeoLink PC hardware,
    /// 1 with, 2 if additionally a registry value decrypted with the machine key (TBeoMachineCrypt) matches a
    /// specific product id. Not rebuilt because the hardware check and the decryption are part of the
    /// foreign package (not BeoIpcML.exe). Assumption: 1 (box present, no special id).
    /// </summary>
    public static byte ProductName() => 1;
}
