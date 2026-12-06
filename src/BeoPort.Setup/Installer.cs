using System.Runtime.InteropServices;
using Microsoft.Win32;

namespace BeoPort.Setup;

/// <summary>Installs the unpacked B&amp;O files, replaces BeoIpcML with the rebuild and writes the registry values.</summary>
public sealed class Installer(string setupExe, string targetDir, bool installDriver, Action<string> log)
{
    /// <summary>Result of the USB driver step, for the last wizard page.</summary>
    public string DriverStatus { get; private set; } = "USB-Treiber: nicht gewählt";

    private const string Root = @"Software\Bang & Olufsen\";

    // File group in data1.hdr → folder below the target (recorded from an installation by the original setup).
    private static readonly Dictionary<string, string> Groups = new(StringComparer.OrdinalIgnoreCase)
    {
        ["Dll"] = "", ["Exe files"] = "", ["Misc"] = "", ["Hex"] = "", ["USB Driver AMD64"] = "",
        ["Guide"] = "Guide", ["Resources"] = "Resources",
    };

    /// <summary>Files of the rebuild, next to the setup; they replace the original BeoIpcML.exe.</summary>
    public static readonly string[] RebuildFiles =
        ["BeoIpcML.exe", "BeoIpcML.dll", "BeoIpcML.runtimeconfig.json", "BeoIpcML.deps.json", "MLsrv.dll",
         "LibUsbDotNet.LibUsbDotNet.dll"];

    public void Run()
    {
        CopyFiles();
        ReplaceBeoIpcML();
        WriteRegistry();
        if (!installDriver)
            return;
        try
        {
            DriverStatus = WinUsbDriver.Install(log)
                ? "USB-Treiber: erfolgreich eingerichtet"
                : "USB-Treiber: NICHT eingerichtet – keine Box angesteckt";
        }
        catch (Exception ex)
        {
            DriverStatus = "USB-Treiber: FEHLGESCHLAGEN – " + ex.Message;
        }
        log(DriverStatus);
    }

    private void CopyFiles()
    {
        log("Entpacke " + Path.GetFileName(setupExe) + " …");
        var cab = new InstallShieldCab(setupExe);
        var files = cab.Files.Where(f => Groups.ContainsKey(f.Group)).ToList();
        foreach (var f in files)
        {
            var path = Path.Combine(targetDir, Groups[f.Group], f.Directory, f.Name);
            Directory.CreateDirectory(Path.GetDirectoryName(path)!);
            File.WriteAllBytes(path, cab.Extract(f));
        }
        log($"{files.Count} Dateien nach {targetDir} installiert.");
    }

    // The original stays next to it as BeoIpcML.exe.original.
    private void ReplaceBeoIpcML()
    {
        var original = Path.Combine(targetDir, "BeoIpcML.exe");
        File.Copy(original, original + ".original", true);
        foreach (var name in RebuildFiles)
            File.Copy(Path.Combine(AppContext.BaseDirectory, name), Path.Combine(targetDir, name), true);
        log("BeoIpcML.exe durch den Nachbau ersetzt (Original als BeoIpcML.exe.original), MLsrv.dll hinzugefügt.");
    }

    // HKCU values that no original program creates itself (the HKLM value comes with the driver).
    private void WriteRegistry()
    {
        using var hkcu = RegistryKey.OpenBaseKey(RegistryHive.CurrentUser, RegistryView.Registry32);
        using (var key = hkcu.CreateSubKey(Root + "BeoReg"))
        {
            if (key.GetValue("UniqueKey") is null && UniqueKey() is { } unique)
                key.SetValue("UniqueKey", unique, RegistryValueKind.Binary);
        }
        using (var key = hkcu.CreateSubKey(Root + @"BeoPlayer\Web"))
        {
            if (key.GetValue("ShowHistory") is null)
                key.SetValue("ShowHistory", 0, RegistryValueKind.DWord);
        }
        // N.RADIO: the original registration (BeoReg2, its server is gone) stored these two. The list server still
        // answers; it accepts any UserId, "0" is our choice.
        using (var key = hkcu.CreateSubKey(Root + @"BeoPlayer\N.Radio"))
        {
            if (key.GetValue("ServerURL") is null)
                key.SetValue("ServerURL", "http://nradio.beoplayer.com/nradiodata.asp");
            if (key.GetValue("UserId") is null)
                key.SetValue("UserId", "0");
        }
        // BeoIpc participants for the configuration dialog and video; the original BeoIpcML enters them only when the
        // EXE lies next to it. Path in upper case as the original writes it.
        foreach (var (client, exe) in new[] { ("SystemConfig", "BeoIpcConfig.exe"), ("Video", "BeoIpcVideo.exe") })
        {
            using var key = hkcu.CreateSubKey(Root + @"BeoIpc\BeoLinkPC\" + client);
            key.SetValue("Application", Path.Combine(targetDir, exe).ToUpperInvariant());
            key.SetValue("Parameters", "");
        }
        log("Registry-Werte geschrieben (UniqueKey, ShowHistory, N.Radio, SystemConfig, Video).");
    }

    // BeoReg1.dll 0x10001720: machine fingerprint that BeoRegister stores after a registration. While it is missing,
    // BeoPlayer runs the registration (product dialog / "Internet connection not available") at every start.
    // Hardware IDs of the present PCI system devices (last index first), XORed with a fixed key, the index and
    // InstallDate; header 0100 F102 + length.
    private static byte[]? UniqueKey()
    {
        var system = new Guid("4D36E97D-E325-11CE-BFC1-08002BE10318");
        var set = SetupDiGetClassDevsA(ref system, "PCI", IntPtr.Zero, 2 /* DIGCF_PRESENT */);
        if (set == new IntPtr(-1))
            return null;
        try
        {
            var ids = new List<byte[]>();
            var info = new SP_DEVINFO_DATA { cbSize = Marshal.SizeOf<SP_DEVINFO_DATA>() };
            for (uint i = 0; SetupDiEnumDeviceInfo(set, i, ref info); i++)
            {
                SetupDiGetDeviceRegistryPropertyA(set, ref info, 1 /* SPDRP_HARDWAREID */, IntPtr.Zero, null, 0, out var size);
                var id = new byte[size];
                ids.Add(SetupDiGetDeviceRegistryPropertyA(set, ref info, 1, IntPtr.Zero, id, size, out _) ? id : []);
            }
            ids.Reverse();
            var data = ids.SelectMany(b => b).ToArray();
            if (data.Length == 0)
                return null;

            // 32-bit view like the original; missing value = 0.
            using var nt = RegistryKey.OpenBaseKey(RegistryHive.LocalMachine, RegistryView.Registry32)
                .OpenSubKey(@"Software\Microsoft\Windows NT\CurrentVersion");
            var date = BitConverter.GetBytes(nt?.GetValue("InstallDate") is int d ? d : 0);
            byte[] key = [0x27, 0xF8, 0x2D, 0x2E, 0xE6, 0x32, 0xB4, 0x2B];

            var result = new byte[data.Length + 8];
            result[0] = 0x00; result[1] = 0x01; result[2] = 0xF1; result[3] = 0x02;
            BitConverter.GetBytes(data.Length).CopyTo(result, 4);
            for (var i = 0; i < data.Length; i++)
                result[8 + i] = (byte)(key[i & 7] ^ date[i & 3] ^ data[i] ^ (byte)i);
            return result;
        }
        finally
        {
            SetupDiDestroyDeviceInfoList(set);
        }
    }

    [StructLayout(LayoutKind.Sequential)]
    private struct SP_DEVINFO_DATA
    {
        public int cbSize;
        public Guid ClassGuid;
        public int DevInst;
        public IntPtr Reserved;
    }

    [DllImport("setupapi.dll", CharSet = CharSet.Ansi, SetLastError = true)]
    private static extern IntPtr SetupDiGetClassDevsA(ref Guid classGuid, string enumerator, IntPtr parent, int flags);

    [DllImport("setupapi.dll", SetLastError = true)]
    private static extern bool SetupDiEnumDeviceInfo(IntPtr set, uint index, ref SP_DEVINFO_DATA info);

    [DllImport("setupapi.dll", SetLastError = true)]
    private static extern bool SetupDiGetDeviceRegistryPropertyA(IntPtr set, ref SP_DEVINFO_DATA info, int property,
        IntPtr regType, byte[]? buffer, int size, out int required);

    [DllImport("setupapi.dll")]
    private static extern bool SetupDiDestroyDeviceInfoList(IntPtr set);
}
