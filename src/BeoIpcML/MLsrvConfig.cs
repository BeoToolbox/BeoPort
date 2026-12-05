using System.Text.Json;
using System.Text.Json.Serialization;
using Microsoft.Win32;
using MLsrv;

namespace BeoIpcML;

/// <summary>
/// Rebuild-specific settings of BeoIpcML. The values of MLsrv come from the Registry as in the original
/// (<see cref="AttachRegistry"/>); the config file only supplies <see cref="CompatibilityMode"/>.
/// </summary>
public sealed class TMLserverConfig
{
    /// <summary>File in %APPDATA%, shared with BeoPort.Cli.</summary>
    public static string FilePath { get; } = Path.Combine(
        Environment.GetFolderPath(Environment.SpecialFolder.ApplicationData), "Bang & Olufsen", "BeoPort", "beoport.config.json");

    /// <summary>true = behave as the original (TMLcentralSources.OriginalCompatibility).</summary>
    public bool CompatibilityMode { get; set; }

    public static TMLserverConfig Load() =>
        File.Exists(FilePath)
            ? JsonSerializer.Deserialize(File.ReadAllText(FilePath), TMLserverConfigJson.Default.TMLserverConfig) ?? new TMLserverConfig()
            : new TMLserverConfig();

    /// <summary>Load all values of the keys BeoLink PC and BeoLinkMedia (HKCU) into <paramref name="settings"/> and store its writes there.</summary>
    public static void AttachRegistry(TMLserverSettings settings)
    {
        foreach (var keyName in new[] { TMLserverSettings.BeoLinkPC, TMLserverSettings.BeoLinkMedia })
        {
            using var key = Registry.CurrentUser.OpenSubKey(keyName);
            if (key is null)
                continue;
            foreach (var name in key.GetValueNames())
            {
                switch (key.GetValue(name))
                {
                    case int value:
                        settings.Load(keyName, name, value);
                        break;
                    case byte[] data:
                        settings.Load(keyName, name, data);
                        break;
                }
            }
        }
        settings.OnWriteInteger += (key, name, value) =>
        {
            using var regKey = Registry.CurrentUser.CreateSubKey(key);
            regKey.SetValue(name, value, RegistryValueKind.DWord);
        };
        settings.OnWriteBinary += (key, name, value) =>
        {
            using var regKey = Registry.CurrentUser.CreateSubKey(key);
            regKey.SetValue(name, value, RegistryValueKind.Binary);
        };
    }
}

[JsonSerializable(typeof(TMLserverConfig))]
internal partial class TMLserverConfigJson : JsonSerializerContext;
