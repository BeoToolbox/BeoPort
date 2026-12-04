namespace BeoPort.Setup;

// Setup of the B&O software with the rebuilt BeoIpcML: unpacks the user's own beoport.exe (no B&O files are shipped),
// installs the files, replaces BeoIpcML, writes the registry values no program creates itself and binds the box to WinUSB.
internal static class Program
{
    [STAThread]   // the file and folder dialogs need STA
    private static void Main()
    {
        ApplicationConfiguration.Initialize();
        Application.Run(new SetupWizard());
    }
}
