using System.IO;
using System.Text.Json;

namespace ScarlettLauncher;

/// <summary>Persisted launcher state. Saved as JSON in %LOCALAPPDATA%\ScarlettLauncher\config.json.</summary>
public sealed class AppConfig
{
    public string GameDir { get; set; } = "";
    public string RunnerDir { get; set; } = "";
    public string ConsoleMode { get; set; } = "series-x";
    public int FrameRate { get; set; } = 60;
    public string StreamBudget { get; set; } = "default";
    public bool SkipIntro { get; set; } = true;
    public bool Hdr { get; set; }
    public bool MfgUnlocker { get; set; }
    public string ExtraArgs { get; set; } = "";
    public string Channel { get; set; } = "nvidia";
    public bool AutoCheckLauncherUpdates { get; set; } = true;
}

public static class ConfigStore
{
    public static string Dir =>
        Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "ScarlettLauncher");

    public static string FilePath => Path.Combine(Dir, "config.json");

    private static readonly JsonSerializerOptions Json = new() { WriteIndented = true };

    public static AppConfig Load()
    {
        try
        {
            if (File.Exists(FilePath))
                return JsonSerializer.Deserialize<AppConfig>(File.ReadAllText(FilePath)) ?? new AppConfig();
        }
        catch
        {
            // A corrupt file must never stop the launcher; fall back to defaults.
        }

        return new AppConfig();
    }

    public static void Save(AppConfig config)
    {
        Directory.CreateDirectory(Dir);
        File.WriteAllText(FilePath, JsonSerializer.Serialize(config, Json));
    }
}
