// C++ port of MLsrvConfig.cs.
#pragma once

#include "mlsrv.h"

#include <string>

namespace BeoIpcML {

/// <summary>
/// Rebuild-specific settings of BeoIpcML. The values of MLsrv come from the Registry as in the original
/// (<see cref="AttachRegistry"/>); the config file only supplies <see cref="CompatibilityMode"/>.
/// C++ port: instead of System.Text.Json a small reader in MLsrvConfig.cpp (only what this class needs).
/// </summary>
class TMLserverConfig final
{
public:
    /// <summary>File in %APPDATA%, shared with BeoPort.Cli.</summary>
    static std::string FilePath();

    /// <summary>true = behave as the original (TMLcentralSources.OriginalCompatibility).</summary>
    bool CompatibilityMode = false;

    static TMLserverConfig Load();

    /// <summary>Load all values of the keys BeoLink PC and BeoLinkMedia (HKCU) into <paramref name="settings"/> and store its writes there.</summary>
    static void AttachRegistry(mlsrv_TMLserverSettings* settings);
};

} // namespace BeoIpcML
