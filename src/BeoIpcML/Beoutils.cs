using System.Diagnostics;
using Microsoft.Win32;
using MLsrv;
using MLsrvControl;

namespace BeoIpcML;

/// <summary>
/// Original: unit Beoutils (debug output of the IPC units) and the registry helpers 0x41c7db4/0x41c7ec0 (unit not
/// determined), as far as the group system/sources needs them. Names not confirmed in the original, except DWriteLn.
/// </summary>
public static class Beoutils
{
    /// <summary>HKCU key "Beolink PC" (spelling of the original in the IPC units).</summary>
    public const string BeolinkPC = @"Software\Bang & Olufsen\Beolink PC";

    /// <summary>HKCU key "BeoLinkMedia".</summary>
    public const string BeoLinkMedia = @"Software\Bang & Olufsen\BeoLinkMedia";

    /// <summary>0x41d0fe0/0x41d0fd8 DWriteLn: debug line. Rebuild: to the console (and thus into the log).</summary>
    public static void DWriteLn(string text) => Console.WriteLine(text);

    /// <summary>0x419178c OutputDebugStringA. Rebuild: Trace.</summary>
    public static void OutputDebugString(string text) => Trace.WriteLine(text);

    /// <summary>
    /// 0x41c7db4 (name not confirmed in the original): read an integer from the registry; if missing,
    /// <paramref name="defaultValue"/> is written and returned. Assumption: if writing fails (e.g. HKLM without
    /// rights), the default applies.
    /// </summary>
    public static int RegReadInteger(RegistryKey root, string key, string name, int defaultValue)
    {
        try
        {
            using (var read = root.OpenSubKey(key))
            {
                if (read?.GetValue(name) is int value)
                    return value;
            }
            using var k = root.CreateSubKey(key);
            k.SetValue(name, defaultValue, RegistryValueKind.DWord);
        }
        catch (Exception ex) when (ex is UnauthorizedAccessException or System.Security.SecurityException or IOException)
        {
        }
        return defaultValue;
    }

    /// <summary>0x41c7ec0 (name not confirmed in the original): write an integer. Assumption: errors while writing are swallowed.</summary>
    public static void RegWriteInteger(RegistryKey root, string key, string name, int value)
    {
        try
        {
            using var k = root.CreateSubKey(key);
            k.SetValue(name, value, RegistryValueKind.DWord);
        }
        catch (Exception ex) when (ex is UnauthorizedAccessException or System.Security.SecurityException or IOException)
        {
        }
    }
}

/// <summary>
/// Rebuild-specific: in the original, IPC participants and MLsrv run in the same thread. In the rebuild MLsrv has its own
/// thread (TMLserverControl.Post); <see cref="Invoke"/> executes an action there and waits, so that the order
/// of the calls stays as in the original. Only call from the message loop thread.
/// </summary>
public static class AdminThread
{
    /// <summary>The control that owns the box thread; set by Program before the participants are created.</summary>
    public static TMLserverControl? Control { get; set; }

    public static void Invoke(this TMLserverAdmin admin, Action action)
    {
        // Before the box thread starts, or in the box thread itself, execute directly (otherwise deadlock).
        if (Control is null || !Control.InvokeRequired)
        {
            action();
            return;
        }
        Exception? error = null;
        using var done = new ManualResetEventSlim();
        Control.Post(() =>
        {
            try
            {
                action();
            }
            catch (Exception ex)
            {
                error = ex;
            }
            finally
            {
                done.Set();
            }
        });
        done.Wait();
        if (error is not null)
            throw new InvalidOperationException("Fehler im Thread der Box: " + error.Message, error);
    }

    public static T Invoke<T>(this TMLserverAdmin admin, Func<T> func)
    {
        T result = default!;
        // Statement lambda, so that the Action overload is chosen (the expression "result = func()" would be a
        // Func<T> and would call this method itself endlessly).
        admin.Invoke(() => { result = func(); });
        return result;
    }
}
