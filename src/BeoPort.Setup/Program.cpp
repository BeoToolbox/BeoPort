// C++ port of Program.cs.
#include "SetupWizard.h"

#include <windows.h>
#include <objbase.h>

// Setup of the B&O software with the rebuilt BeoIpcML: unpacks the user's own beoport.exe (no B&O files are shipped),
// installs the files, replaces BeoIpcML, writes the registry values no program creates itself and binds the box to WinUSB.
// C++ port: also a mode that only binds the box to WinUSB (replaces install-usb.cmd/.ps1 of the MLsrv zips).
int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int)
{
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_SYSTEM_AWARE);   // WinForms default: HighDpiMode.SystemAware
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);                   // the file and folder dialogs need STA
    const int result = BeoPortSetup::SetupWizard::Run(instance);
    CoUninitialize();
    return result;
}
