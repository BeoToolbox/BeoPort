// C++ port of WinUsbDriver.cs.
#pragma once

#include <functional>
#include <string>

namespace BeoPortSetup {

/// <summary>
/// Binds every plugged-in box (USB\VID_0CD4&amp;PID_0101) to WinUSB with the Microsoft-signed C:\Windows\INF\winusb.inf,
/// as the Device Manager does with "Let me pick" (the INF does not list the box, so pnputil cannot do it), and writes
/// DeviceInterfaceGUIDs of the old B&amp;O driver so that BeoIpcConfig shows its tabs (FormCreate 0x4237bab). Applies per
/// device instance: a box plugged into another USB port later needs another setup run.
/// </summary>
namespace WinUsbDriver {

/// <returns>false when no box is plugged in. Errors → SetupError.</returns>
bool Install(const std::function<void(const std::wstring&)>& log);

} // namespace WinUsbDriver

} // namespace BeoPortSetup
