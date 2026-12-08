using System.IO;
using System.Text.Json;
using ScarlettLauncher.Services;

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
    public string ActiveRunnerId { get; set; } = "";
    public List<RunnerProfile> CustomRunners { get; set; } = new();
    public bool AutoCheckLauncherUpdates { get; set; } = true;
    public string Language { get; set; } = "auto";
    public bool DisableModsOnLaunch { get; set; }
    public string DisplayMode { get; set; } = "windowed";
    public string ResolutionOverride { get; set; } = "";
    public int HdrMaxNits { get; set; }
    public int HdrPaperWhite { get; set; }
    public string CoopNickname { get; set; } = "";
    public string CoopRelayAddress { get; set; } = "127.0.0.1:27019";
    public int CoopRelayPort { get; set; } = 27019;
    public string MasterServerUrl { get; set; } = "";
    public List<ServerEndpoint> SavedServers { get; set; } = new();
}

public static class ConfigStore
{
    public static string Dir =>
        Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "ScarlettLauncher");

    public static string FilePath => Path.Combine(Dir, "config.json");

    private static readonly JsonSerializerOptions Json = new() { WriteIndented = true };

    public static AppConfig Load()
    {
        AppConfig config = new();
        try
        {
            if (File.Exists(FilePath))
                config = JsonSerializer.Deserialize<AppConfig>(File.ReadAllText(FilePath)) ?? new AppConfig();
        }
        catch
        {
            // A corrupt file must never stop the launcher; fall back to defaults.
        }

        if (string.IsNullOrWhiteSpace(config.ActiveRunnerId))
            config.ActiveRunnerId = string.Equals(config.Channel, "amd", StringComparison.OrdinalIgnoreCase)
                ? "larpcity-amd"
                : "larpcity-nvidia";

        config.CustomRunners ??= new List<RunnerProfile>();
        config.SavedServers ??= new List<ServerEndpoint>();
        if (string.IsNullOrWhiteSpace(config.Language))
            config.Language = "auto";
        return config;
    }

    public static void Save(AppConfig config)
    {
        Directory.CreateDirectory(Dir);
        File.WriteAllText(FilePath, JsonSerializer.Serialize(config, Json));
    }
}
