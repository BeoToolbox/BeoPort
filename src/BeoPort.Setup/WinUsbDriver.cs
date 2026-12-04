using System.ComponentModel;
using System.Runtime.InteropServices;
using Microsoft.Win32;
using Microsoft.Win32.SafeHandles;

namespace BeoPort.Setup;

/// <summary>
/// Binds every plugged-in box (USB\VID_0CD4&amp;PID_0101) to WinUSB with the Microsoft-signed C:\Windows\INF\winusb.inf,
/// as the Device Manager does with "Let me pick" (the INF does not list the box, so pnputil cannot do it), and writes
/// DeviceInterfaceGUIDs of the old B&amp;O driver so that BeoIpcConfig shows its tabs (FormCreate 0x4237bab). Applies per
/// device instance: a box plugged into another USB port later needs another setup run.
/// </summary>
public static class WinUsbDriver
{
    private const string HardwareId = @"USB\VID_0CD4&PID_0101";
    private const string InterfaceGuid = "{0d3cb1c9-9cc6-46e2-9210-78e802c65e8e}";
    private static readonly Guid UsbDeviceClass = new("88BAE032-5A81-49F0-BC3D-A4FF138216D6");

    /// <returns>false when no box is plugged in.</returns>
    public static bool Install(Action<string> log)
    {
        var set = SetupDiGetClassDevsW(IntPtr.Zero, "USB", IntPtr.Zero, DIGCF_PRESENT | DIGCF_ALLCLASSES);
        if (set == new IntPtr(-1))
            throw new Win32Exception();
        try
        {
            var found = 0;
            var dev = new SP_DEVINFO_DATA { cbSize = Marshal.SizeOf<SP_DEVINFO_DATA>() };
            for (uint i = 0; SetupDiEnumDeviceInfo(set, i, ref dev); i++)
            {
                if (!(Property(set, ref dev, SPDRP_HARDWAREID)?.Contains(HardwareId, StringComparison.OrdinalIgnoreCase) ?? false))
                    continue;
                found++;
                if (string.Equals(Property(set, ref dev, SPDRP_SERVICE), "WinUSB", StringComparison.OrdinalIgnoreCase))
                    log("Box verwendet bereits WinUSB.");
                else
                {
                    InstallWinUsb(set, ref dev);
                    log("Box an WinUSB gebunden.");
                }
                SetInterfaceGuid(set, ref dev);
                log("DeviceInterfaceGUIDs gesetzt, Box neu gestartet.");
            }
            if (found == 0)
                log("Keine Box angesteckt: USB-Treiber nicht eingerichtet. Box anstecken und Setup erneut starten.");
            return found > 0;
        }
        finally
        {
            SetupDiDestroyDeviceInfoList(set);
        }
    }

    private static void InstallWinUsb(IntPtr set, ref SP_DEVINFO_DATA dev)
    {
        // The box may still be in another class (old B&O driver); winusb.inf offers its driver only for USBDevice.
        if (dev.ClassGuid != UsbDeviceClass)
        {
            var guid = System.Text.Encoding.Unicode.GetBytes(UsbDeviceClass.ToString("B") + "\0");
            Check(SetupDiSetDeviceRegistryPropertyW(set, ref dev, SPDRP_CLASSGUID, guid, guid.Length));
        }

        var param = new SP_DEVINSTALL_PARAMS_W { cbSize = Marshal.SizeOf<SP_DEVINSTALL_PARAMS_W>() };
        Check(SetupDiGetDeviceInstallParamsW(set, ref dev, ref param));
        param.Flags |= DI_ENUMSINGLEINF;
        param.FlagsEx |= DI_FLAGSEX_ALLOWEXCLUDEDDRVS;
        param.DriverPath = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.Windows), @"INF\winusb.inf");
        Check(SetupDiSetDeviceInstallParamsW(set, ref dev, ref param));
        Check(SetupDiBuildDriverInfoList(set, ref dev, SPDIT_CLASSDRIVER));

        var driver = new SP_DRVINFO_DATA_V2_W { cbSize = Marshal.SizeOf<SP_DRVINFO_DATA_V2_W>() };
        for (uint k = 0; ; k++)
        {
            if (!SetupDiEnumDriverInfoW(set, ref dev, SPDIT_CLASSDRIVER, k, ref driver))
                throw new InvalidOperationException("winusb.inf bietet keinen Treiber \"WinUsb Device\" für die Box an.");
            if (driver.Description.Equals("WinUsb Device", StringComparison.OrdinalIgnoreCase))
                break;
        }
        Check(SetupDiSetSelectedDriverW(set, ref dev, ref driver));
        Check(DiInstallDevice(IntPtr.Zero, set, ref dev, ref driver, 0, out _));
    }

    private static void SetInterfaceGuid(IntPtr set, ref SP_DEVINFO_DATA dev)
    {
        var handle = SetupDiOpenDevRegKey(set, ref dev, DICS_FLAG_GLOBAL, 0, DIREG_DEV, KEY_SET_VALUE);
        if (handle == new IntPtr(-1))
            throw new Win32Exception();
        using (var key = RegistryKey.FromHandle(new SafeRegistryHandle(handle, true)))
            key.SetValue("DeviceInterfaceGUIDs", new[] { InterfaceGuid }, RegistryValueKind.MultiString);

        // Restart the device so that WinUSB registers the interface.
        var change = new SP_PROPCHANGE_PARAMS
        {
            cbSize = 8, InstallFunction = DIF_PROPERTYCHANGE, StateChange = DICS_PROPCHANGE, Scope = DICS_FLAG_GLOBAL,
        };
        Check(SetupDiSetClassInstallParamsW(set, ref dev, ref change, Marshal.SizeOf<SP_PROPCHANGE_PARAMS>()));
        Check(SetupDiCallClassInstaller(DIF_PROPERTYCHANGE, set, ref dev));
    }

    private static string? Property(IntPtr set, ref SP_DEVINFO_DATA dev, int property)
    {
        var buffer = new byte[2048];
        if (!SetupDiGetDeviceRegistryPropertyW(set, ref dev, property, out _, buffer, buffer.Length, out var size))
            return null;
        return System.Text.Encoding.Unicode.GetString(buffer, 0, size).Replace('\0', '\n');
    }

    private static void Check(bool ok)
    {
        if (!ok)
            throw new Win32Exception();
    }

    private const int DIGCF_PRESENT = 2, DIGCF_ALLCLASSES = 4;
    private const int SPDRP_HARDWAREID = 1, SPDRP_SERVICE = 4, SPDRP_CLASSGUID = 8;
    private const uint SPDIT_CLASSDRIVER = 1;
    private const uint DI_ENUMSINGLEINF = 0x00010000, DI_FLAGSEX_ALLOWEXCLUDEDDRVS = 0x00000800;
    private const uint DIF_PROPERTYCHANGE = 0x12, DICS_PROPCHANGE = 3, DICS_FLAG_GLOBAL = 1, DIREG_DEV = 1;
    private const int KEY_SET_VALUE = 2;

    [StructLayout(LayoutKind.Sequential)]
    private struct SP_DEVINFO_DATA
    {
        public int cbSize;
        public Guid ClassGuid;
        public int DevInst;
        public IntPtr Reserved;
    }

    [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)]
    private struct SP_DEVINSTALL_PARAMS_W
    {
        public int cbSize;
        public uint Flags;
        public uint FlagsEx;
        public IntPtr hwndParent;
        public IntPtr InstallMsgHandler;
        public IntPtr InstallMsgHandlerContext;
        public IntPtr FileQueue;
        public UIntPtr ClassInstallReserved;
        public uint Reserved;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 260)] public string DriverPath;
    }

    [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)]
    private struct SP_DRVINFO_DATA_V2_W
    {
        public int cbSize;
        public uint DriverType;
        public UIntPtr Reserved;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 256)] public string Description;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 256)] public string MfgName;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 256)] public string ProviderName;
        public uint DriverDateLow, DriverDateHigh;
        public ulong DriverVersion;
    }

    [StructLayout(LayoutKind.Sequential)]
    private struct SP_PROPCHANGE_PARAMS
    {
        public int cbSize;   // SP_CLASSINSTALL_HEADER
        public uint InstallFunction;
        public uint StateChange;
        public uint Scope;
        public uint HwProfile;
    }

    [DllImport("setupapi.dll", CharSet = CharSet.Unicode, SetLastError = true)]
    private static extern IntPtr SetupDiGetClassDevsW(IntPtr classGuid, string? enumerator, IntPtr parent, int flags);

    [DllImport("setupapi.dll", SetLastError = true)]
    private static extern bool SetupDiEnumDeviceInfo(IntPtr set, uint index, ref SP_DEVINFO_DATA info);

    [DllImport("setupapi.dll", CharSet = CharSet.Unicode, SetLastError = true)]
    private static extern bool SetupDiGetDeviceRegistryPropertyW(IntPtr set, ref SP_DEVINFO_DATA info, int property,
        out int type, byte[] buffer, int size, out int required);

    [DllImport("setupapi.dll", CharSet = CharSet.Unicode, SetLastError = true)]
    private static extern bool SetupDiSetDeviceRegistryPropertyW(IntPtr set, ref SP_DEVINFO_DATA info, int property,
        byte[] buffer, int size);

    [DllImport("setupapi.dll", CharSet = CharSet.Unicode, SetLastError = true)]
    private static extern bool SetupDiGetDeviceInstallParamsW(IntPtr set, ref SP_DEVINFO_DATA info, ref SP_DEVINSTALL_PARAMS_W param);

    [DllImport("setupapi.dll", CharSet = CharSet.Unicode, SetLastError = true)]
    private static extern bool SetupDiSetDeviceInstallParamsW(IntPtr set, ref SP_DEVINFO_DATA info, ref SP_DEVINSTALL_PARAMS_W param);

    [DllImport("setupapi.dll", SetLastError = true)]
    private static extern bool SetupDiBuildDriverInfoList(IntPtr set, ref SP_DEVINFO_DATA info, uint type);

    [DllImport("setupapi.dll", CharSet = CharSet.Unicode, SetLastError = true)]
    private static extern bool SetupDiEnumDriverInfoW(IntPtr set, ref SP_DEVINFO_DATA info, uint type, uint index,
        ref SP_DRVINFO_DATA_V2_W driver);

    [DllImport("setupapi.dll", CharSet = CharSet.Unicode, SetLastError = true)]
    private static extern bool SetupDiSetSelectedDriverW(IntPtr set, ref SP_DEVINFO_DATA info, ref SP_DRVINFO_DATA_V2_W driver);

    [DllImport("newdev.dll", CharSet = CharSet.Unicode, SetLastError = true)]
    private static extern bool DiInstallDevice(IntPtr parent, IntPtr set, ref SP_DEVINFO_DATA info,
        ref SP_DRVINFO_DATA_V2_W driver, uint flags, out bool needReboot);

    [DllImport("setupapi.dll", SetLastError = true)]
    private static extern IntPtr SetupDiOpenDevRegKey(IntPtr set, ref SP_DEVINFO_DATA info, uint scope, uint profile,
        uint keyType, int access);

    [DllImport("setupapi.dll", CharSet = CharSet.Unicode, SetLastError = true)]
    private static extern bool SetupDiSetClassInstallParamsW(IntPtr set, ref SP_DEVINFO_DATA info,
        ref SP_PROPCHANGE_PARAMS param, int size);

    [DllImport("setupapi.dll", SetLastError = true)]
    private static extern bool SetupDiCallClassInstaller(uint function, IntPtr set, ref SP_DEVINFO_DATA info);

    [DllImport("setupapi.dll")]
    private static extern bool SetupDiDestroyDeviceInfoList(IntPtr set);
}
