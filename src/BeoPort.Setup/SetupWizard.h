// C++ port of SetupWizard.cs (Win32 window with child controls instead of WinForms).
#pragma once

#include <windows.h>

namespace BeoPortSetup {

/// <summary>Wizard: mode → choose beoport.exe → target folder → install → done. Mode "Nur USB-Treiber einrichten":
/// mode → install (driver only) → done.</summary>
namespace SetupWizard {

/// <summary>Shows the wizard and runs its message loop until it is closed.</summary>
int Run(HINSTANCE instance);

} // namespace SetupWizard

} // namespace BeoPortSetup
