using System.Collections.Concurrent;
using System.Runtime.InteropServices;

namespace BeoIpcML;

/// <summary>Window message like Delphi's TMessage: Msg, WParam, LParam, Result.</summary>
public struct TMessage
{
    public uint Msg;
    public nint WParam;
    public nint LParam;
    public nint Result;
}

/// <summary>OnMessage of TBeoMessageWindow (Self, var Message, var Handled).</summary>
public delegate void TBeoMessageEvent(ref TMessage message, ref bool handled);

/// <summary>
/// Invisible window through which other programs wake this program (original: Beomessagewindow.TBeoMessageWindow
/// from BeoMediaCommunication.bpl, Open/Close/OnMessage; TBeoIpc hooks its receive routine 0x41eb320 to OnMessage).
/// In the rebuild the class lives in BeoIpcML.exe because only this program needs it. Open, <see cref="Run"/> and
/// Close belong in the same thread.
/// Rebuild-specific: <see cref="Run"/>/<see cref="Stop"/>/<see cref="Post"/>/<see cref="ProcessMessages"/> (in the original
/// Application.Run/Terminate and the VCL message loop) as well as the hook <see cref="OnForeignMessage"/>.
/// </summary>
public sealed class TBeoMessageWindow : IDisposable
{
    private const uint WmClose = 0x0010;
    private const uint WmApp = 0x8000;
    private const string ClassName = "TBeoMessageWindow";

    private static readonly WndProc Procedure = WindowProcedure; // keeps the delegate alive
    private static readonly ConcurrentDictionary<nint, TBeoMessageWindow> Windows = new();
    private static readonly Lock RegisterLock = new();
    private static bool registered;

    private readonly ConcurrentQueue<Action> posted = new();

    /// <summary>Window handle; 0 as long as not opened.</summary>
    public nint Handle { get; private set; }

    /// <summary>OnMessage: gets every message first; Handled = True ends the processing.</summary>
    public TBeoMessageEvent? OnMessage { get; set; }

    /// <summary>
    /// Hook for the window messages of MLsrv.dll (rebuild-specific). In the original, TMLserverAdmin
    /// (AllocateHWnd 0x4210448) and TUSBMLproxy (window +0x78, 0x41cd574) have their own windows that get WM_QUERYENDSESSION
    /// and WM_POWERBROADCAST; in the rebuild MLsrv has no window. Whatever <see cref="OnMessage"/> does not handle
    /// goes here (message, wParam); a result ≠ null is the answer, null = DefWindowProc.
    /// </summary>
    public Func<uint, nint, nint?>? OnForeignMessage { get; set; }

    /// <summary>Create the window (original: TBeoMessageWindow.Open).</summary>
    public void Open()
    {
        if (Handle != 0)
            return;
        var instance = GetModuleHandleW(null);
        lock (RegisterLock)
        {
            if (!registered)
            {
                var windowClass = new WndClass { lpfnWndProc = Procedure, hInstance = instance, lpszClassName = ClassName };
                if (RegisterClassW(ref windowClass) == 0 && Marshal.GetLastPInvokeError() != 1410)
                    throw new InvalidOperationException($"RegisterClass schlug fehl ({Marshal.GetLastPInvokeError()}).");
                registered = true;
            }
        }
        var handle = CreateWindowExW(0, ClassName, "", 0, 0, 0, 0, 0, 0, 0, instance, 0);
        if (handle == 0)
            throw new InvalidOperationException($"CreateWindowEx schlug fehl ({Marshal.GetLastPInvokeError()}).");
        Windows[handle] = this;
        Handle = handle;
    }

    /// <summary>Destroy the window (original: TBeoMessageWindow.Close).</summary>
    public void Close()
    {
        if (Handle == 0)
            return;
        var handle = Handle;
        Handle = 0;
        DestroyWindow(handle);
        Windows.TryRemove(handle, out _);
    }

    /// <summary>Message loop (Application.Run); returns after <see cref="Stop"/>.</summary>
    public void Run()
    {
        while (GetMessageW(out var message, 0, 0, 0) > 0)
            DispatchMessageW(ref message);
    }

    /// <summary>Process the thread's pending messages without waiting (Application.ProcessMessages).</summary>
    public static void ProcessMessages()
    {
        while (PeekMessageW(out var message, 0, 0, 0, 1))
            DispatchMessageW(ref message);
    }

    /// <summary>
    /// Executes the action in the message loop thread; callable from any thread.
    /// This is how other threads (the box) report results without writing to the database themselves.
    /// </summary>
    public void Post(Action action)
    {
        posted.Enqueue(action);
        PostMessageW(Handle, WmApp, 0, 0);
    }

    /// <summary>Ends <see cref="Run"/>; callable from any thread.</summary>
    public void Stop() => PostMessageW(Handle, WmClose, 0, 0);

    public void Dispose() => Close();

    private static nint WindowProcedure(nint window, uint message, nint wParam, nint lParam)
    {
        if (!Windows.TryGetValue(window, out var self))
            return DefWindowProcW(window, message, wParam, lParam);

        // Like Application.HandleException: an exception in the handler is reported, the program keeps running
        // (an exception through the window procedure would end the .NET process).
        try
        {
            if (message == WmClose)
            {
                PostQuitMessage(0);
                return 0;
            }

            if (message == WmApp)
            {
                while (self.posted.TryDequeue(out var action))
                    action();
                return 0;
            }

            var msg = new TMessage { Msg = message, WParam = wParam, LParam = lParam };
            var handled = false;
            self.OnMessage?.Invoke(ref msg, ref handled);
            if (handled)
                return msg.Result;

            if (self.OnForeignMessage?.Invoke(message, wParam) is { } result)
                return result;
        }
        catch (Exception ex)
        {
            Console.WriteLine($"Exception: {ex.GetType().Name}: {ex.Message}");
        }

        return DefWindowProcW(window, message, wParam, lParam);
    }

    private delegate nint WndProc(nint window, uint message, nint wParam, nint lParam);

    [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)]
    private struct WndClass
    {
        public uint style;
        public WndProc lpfnWndProc;
        public int cbClsExtra;
        public int cbWndExtra;
        public nint hInstance;
        public nint hIcon;
        public nint hCursor;
        public nint hbrBackground;
        public string? lpszMenuName;
        public string lpszClassName;
    }

    [StructLayout(LayoutKind.Sequential)]
    private struct Msg
    {
        public nint hwnd;
        public uint message;
        public nint wParam;
        public nint lParam;
        public uint time;
        public int x;
        public int y;
    }

    [DllImport("user32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
    private static extern ushort RegisterClassW(ref WndClass windowClass);

    [DllImport("user32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
    private static extern nint CreateWindowExW(uint exStyle, string className, string windowName, uint style,
        int x, int y, int width, int height, nint parent, nint menu, nint instance, nint param);

    [DllImport("user32.dll")]
    private static extern bool DestroyWindow(nint window);

    [DllImport("user32.dll")]
    private static extern nint DefWindowProcW(nint window, uint message, nint wParam, nint lParam);

    [DllImport("user32.dll")]
    private static extern bool PostMessageW(nint window, uint message, nint wParam, nint lParam);

    [DllImport("user32.dll")]
    private static extern int GetMessageW(out Msg message, nint window, uint min, uint max);

    [DllImport("user32.dll")]
    private static extern bool PeekMessageW(out Msg message, nint window, uint min, uint max, uint remove);

    [DllImport("user32.dll")]
    private static extern nint DispatchMessageW(ref Msg message);

    [DllImport("user32.dll")]
    private static extern void PostQuitMessage(int exitCode);

    [DllImport("kernel32.dll", CharSet = CharSet.Unicode)]
    private static extern nint GetModuleHandleW(string? name);
}
