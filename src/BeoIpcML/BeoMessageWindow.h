// C++ port of BeoMessageWindow.cs.
#pragma once

#include <windows.h>

#include <deque>
#include <functional>
#include <mutex>
#include <optional>

namespace BeoIpcML {

/// <summary>Window message like Delphi's TMessage: Msg, WParam, LParam, Result.</summary>
struct TMessage
{
    UINT Msg = 0;
    WPARAM WParam = 0;
    LPARAM LParam = 0;
    LRESULT Result = 0;
};

/// <summary>OnMessage of TBeoMessageWindow (Self, var Message, var Handled).</summary>
using TBeoMessageEvent = std::function<void(TMessage& message, bool& handled)>;

/// <summary>
/// Invisible window through which other programs wake this program (original: Beomessagewindow.TBeoMessageWindow
/// from BeoMediaCommunication.bpl, Open/Close/OnMessage; TBeoIpc hooks its receive routine 0x41eb320 to OnMessage).
/// In the rebuild the class lives in BeoIpcML.exe because only this program needs it. Open, <see cref="Run"/> and
/// Close belong in the same thread.
/// Rebuild-specific: <see cref="Run"/>/<see cref="Stop"/>/<see cref="Post"/>/<see cref="ProcessMessages"/> (in the original
/// Application.Run/Terminate and the VCL message loop) as well as the hook <see cref="OnForeignMessage"/>.
/// </summary>
class TBeoMessageWindow final
{
public:
    TBeoMessageWindow() = default;
    ~TBeoMessageWindow();
    TBeoMessageWindow(const TBeoMessageWindow&) = delete;
    TBeoMessageWindow& operator=(const TBeoMessageWindow&) = delete;

    /// <summary>Window handle; 0 as long as not opened.</summary>
    HWND Handle() const { return handle; }

    /// <summary>OnMessage: gets every message first; Handled = True ends the processing.</summary>
    TBeoMessageEvent OnMessage;

    /// <summary>
    /// Hook for the window messages of MLsrv.dll (rebuild-specific). In the original, TMLserverAdmin
    /// (AllocateHWnd 0x4210448) and TUSBMLproxy (window +0x78, 0x41cd574) have their own windows that get WM_QUERYENDSESSION
    /// and WM_POWERBROADCAST; in the rebuild MLsrv has no window. Whatever <see cref="OnMessage"/> does not handle
    /// goes here (message, wParam); a result ≠ null is the answer, null = DefWindowProc.
    /// </summary>
    std::function<std::optional<LRESULT>(UINT, WPARAM)> OnForeignMessage;

    /// <summary>Create the window (original: TBeoMessageWindow.Open).</summary>
    void Open();

    /// <summary>Destroy the window (original: TBeoMessageWindow.Close).</summary>
    void Close();

    /// <summary>Message loop (Application.Run); returns after <see cref="Stop"/>.</summary>
    void Run();

    /// <summary>Process the thread's pending messages without waiting (Application.ProcessMessages).</summary>
    static void ProcessMessages();

    /// <summary>
    /// Executes the action in the message loop thread; callable from any thread.
    /// This is how other threads (the box) report results without writing to the database themselves.
    /// </summary>
    void Post(std::function<void()> action);

    /// <summary>Ends <see cref="Run"/>; callable from any thread.</summary>
    void Stop();

    void Dispose() { Close(); }

private:
    static LRESULT CALLBACK WindowProcedure(HWND window, UINT message, WPARAM wParam, LPARAM lParam);

    std::mutex postedLock;
    std::deque<std::function<void()>> posted;
    HWND handle = nullptr;
};

} // namespace BeoIpcML
