using System.IO;
using System.Text.Json;
using ScarlettLauncher.Services;

namespace ScarlettLauncher;

public sealed class UserProfile
{
    public string PlayerId { get; set; } = "";
    public string Nickname { get; set; } = "";
    public string Bio { get; set; } = "";
    public string AvatarColor { get; set; } = "#E23B4E";
    public string CharacterModel { get; set; } = "auto";
}

public sealed class FavoriteServerEntry
{
    public string ServerId { get; set; } = "";
    public string Address { get; set; } = "";
    public string Name { get; set; } = "";
    public string EncryptedPassword { get; set; } = "";
    public bool RememberPassword { get; set; }
    public DateTimeOffset? LastJoinedUtc { get; set; }
    public long LastMoney { get; set; }
    public long LastBank { get; set; }
    public int LastLevel { get; set; } = 1;
}

public sealed class ModpackProfile
{
    public string Id { get; set; } = "";
    public string Name { get; set; } = "";
    public string LinkedServerAddress { get; set; } = "";
    public List<string> EnabledModIds { get; set; } = new();
}

public sealed class RecentServerEntry
{
    public string ServerId { get; set; } = "";
    public string Address { get; set; } = "";
    public string Name { get; set; } = "";
    public string Region { get; set; } = "";
    public DateTimeOffset LastJoinedUtc { get; set; } = DateTimeOffset.UtcNow;
}

public sealed class OnlineKeybinds
{
    public string KeyChat { get; set; } = "Y";
    public string KeyScoreboard { get; set; } = "F2";
    public string KeyCharacter { get; set; } = "F3";
    public string KeyShop { get; set; } = "F11";
    public string KeyVoicePtt { get; set; } = "V";
    public string KeyVoiceRadio { get; set; } = "B";
    /// <summary>The servers, the settings and the console inside the game. "NONE" takes them away.</summary>
    public string KeyMenu { get; set; } = "F1";
    public string PadChat { get; set; } = "lb_up";
    public string PadScoreboard { get; set; } = "lb_down";
    public string PadCharacter { get; set; } = "rb_right";
    public string PadShop { get; set; } = "rb_left";
    /// <summary>Held, like the key to speak. It does not take the place of the key.</summary>
    public string PadVoice { get; set; } = "rb_down";
}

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
    public string PrecompileCpuProfile { get; set; } = "max";
    public bool AsyncCompute { get; set; } = true;
    public bool AllowTearing { get; set; } = true;
    public bool LazyPipelines { get; set; }
    public string Channel { get; set; } = "nvidia";
    public string ActiveRunnerId { get; set; } = "";
    public List<RunnerProfile> CustomRunners { get; set; } = new();
    /// <summary>What the player chose for each port, by its id.</summary>
    public Dictionary<string, PortSettings> PortSettings { get; set; } = new(StringComparer.OrdinalIgnoreCase);
    /// <summary>The ports that are used where somebody else installed them, by their id. See <see cref="PortFinder"/>.</summary>
    public Dictionary<string, PortPlace> PortPlaces { get; set; } = new(StringComparer.OrdinalIgnoreCase);
    /// <summary>The programs of those that the player stopped using: they are not taken again by themselves.</summary>
    public List<string> RefusedPortPlaces { get; set; } = new();
    public bool FindInstalledPorts { get; set; } = true;
    /// <summary>Off, the list only says what the hub says, and no server sees this PC until the player looks at it.</summary>
    public bool PingServers { get; set; } = true;
    /// <summary>Goes back in without asking when the server said that it was going to restart.</summary>
    public bool ReturnAfterRestart { get; set; } = true;
    /// <summary>Entering from inside the game, how much the server is going to send is said before it starts.</summary>
    public bool AskBeforeDownloading { get; set; } = true;
    /// <summary>The servers from which the player takes whatever they send, by their address.</summary>
    public List<string> AlwaysDownloadFrom { get; set; } = new();
    public bool AutoCheckLauncherUpdates { get; set; } = true;
    public bool AutoUpdateInstalledPorts { get; set; }
    public bool AutoBackupSavesOnLaunch { get; set; } = true;
    public string Language { get; set; } = "auto";
    public bool DisableModsOnLaunch { get; set; }
    public string DisplayMode { get; set; } = "borderless";
    public string ResolutionOverride { get; set; } = "";
    public int HdrMaxNits { get; set; }
    public int HdrPaperWhite { get; set; }
    public string CoopNickname { get; set; } = "";
    public string CoopRelayAddress { get; set; } = "127.0.0.1:27019";
    public int CoopRelayPort { get; set; } = 27019;
    public string MasterServerUrl { get; set; } = "";
    public UserProfile Profile { get; set; } = new();
    public List<FavoriteServerEntry> FavoriteServers { get; set; } = new();
    public List<ServerEndpoint> SavedServers { get; set; } = new();
    public string TargetMonitorDevice { get; set; } = "";
    public long TotalPlaySeconds { get; set; }
    public List<ModpackProfile> Modpacks { get; set; } = new();
    public List<RecentServerEntry> RecentServers { get; set; } = new();
    /// <summary>The key of each server by its address. See <see cref="ServerKeys"/>.</summary>
    public Dictionary<string, string> ServerKeys { get; set; } = new();
    public bool EnableDiscordRpc { get; set; }
    public string DiscordAppId { get; set; } = "";
    public double BackdropOpacity { get; set; } = 0.78;
    public string AccentHex { get; set; } = "#E23B4E";
    public string CustomBackdropPath { get; set; } = "";
    public Dictionary<string, string> PortCoverPaths { get; set; } = new(StringComparer.OrdinalIgnoreCase);
    public string DefaultPortCoverPath { get; set; } = "";
    public bool UseIsolatedOnlineSave { get; set; } = true;
    public bool AlwaysFreshOnlineSave { get; set; } = true;
    public string OnlineSaveTemplateZip { get; set; } = "";
    public OnlineKeybinds Keybinds { get; set; } = new();
    public bool KeybindsMigratedV2 { get; set; }
    public bool KeybindsMigratedV3 { get; set; }
    public bool VoiceEnabled { get; set; } = true;
    public bool VoicePushToTalk { get; set; } = true;
    public int VoiceVolume { get; set; } = 100;
    public int VoiceRangeMeters { get; set; } = 35;
    public bool StreamerPrivacyMode { get; set; }
    /// <summary>The pages of a server do not see the network of the player.</summary>
    public bool ProtectHomeNetwork { get; set; } = true;
    /// <summary>How big the letters are in the game, in hundredths: the ones of Scarlett, and the ones of the pages that ask for it.</summary>
    public int TextSize { get; set; } = 100;
    /// <summary>The launcher asks before it starts the game when something is not as it should be.</summary>
    public bool ChecksBeforePlaying { get; set; } = true;
    public bool WebView2OfferRefused { get; set; }
    public bool OnboardingTourCompleted { get; set; }
    public int OnboardingTourVersion { get; set; }
}

public static class ConfigStore
{
    public static string Dir => LauncherProfile.Dir;

    public static string FilePath => Path.Combine(Dir, "config.json");

    private static readonly JsonSerializerOptions Json = new() { WriteIndented = true };

    public static AppConfig Load()
    {
        if (LauncherProfile.IsMain) return LoadFrom(FilePath);
        AppConfig first = LoadFrom(Path.Combine(LauncherProfile.MainDir, "config.json"));
        return File.Exists(FilePath) ? LoadFrom(FilePath) : SecondGame.Start(first);
    }

    public static AppConfig Copy(AppConfig config) => Complete(JsonSerializer.Deserialize<AppConfig>(JsonSerializer.Serialize(config, Json))!);

    // A corrupt file must never stop the launcher: the copy of the last good one, and then the defaults.
    public static AppConfig LoadFrom(string path) => Complete(Read(path) ?? Read(path + BackupSuffix) ?? new AppConfig());

    private static AppConfig Complete(AppConfig config)
    {

        if (string.IsNullOrWhiteSpace(config.ActiveRunnerId))
            config.ActiveRunnerId = RunnerCatalog.DefaultRunnerId;

        config.CustomRunners ??= new List<RunnerProfile>();
        // What JSON brings back is case sensitive, and an entry written by hand can be null.
        config.PortSettings = new Dictionary<string, PortSettings>(
            (config.PortSettings ?? []).Where(p => p.Value is not null), StringComparer.OrdinalIgnoreCase);
        config.SavedServers ??= new List<ServerEndpoint>();
        config.FavoriteServers ??= new List<FavoriteServerEntry>();
        config.Modpacks ??= new List<ModpackProfile>();
        config.RecentServers ??= new List<RecentServerEntry>();
        config.ServerKeys ??= new Dictionary<string, string>();
        config.AlwaysDownloadFrom ??= new List<string>();
        config.Profile ??= new UserProfile();

        if (string.IsNullOrWhiteSpace(config.Profile.PlayerId))
            config.Profile.PlayerId = Guid.NewGuid().ToString("N");
        if (string.IsNullOrWhiteSpace(config.Profile.Nickname))
            config.Profile.Nickname = string.IsNullOrWhiteSpace(config.CoopNickname) ? "Player" : config.CoopNickname;
        if (string.IsNullOrWhiteSpace(config.Profile.AvatarColor))
            config.Profile.AvatarColor = "#E23B4E";
        if (string.IsNullOrWhiteSpace(config.Profile.CharacterModel))
            config.Profile.CharacterModel = "auto";
        config.Keybinds ??= new OnlineKeybinds();
        if (!config.KeybindsMigratedV2)
        {
            if (string.Equals(config.Keybinds.KeyChat, "T", StringComparison.OrdinalIgnoreCase)) config.Keybinds.KeyChat = "Y";
            if (string.Equals(config.Keybinds.KeyScoreboard, "F9", StringComparison.OrdinalIgnoreCase)) config.Keybinds.KeyScoreboard = "F2";
            if (string.Equals(config.Keybinds.KeyCharacter, "F7", StringComparison.OrdinalIgnoreCase)) config.Keybinds.KeyCharacter = "F3";
            if (string.Equals(config.Keybinds.KeyShop, "F6", StringComparison.OrdinalIgnoreCase)) config.Keybinds.KeyShop = "F11";
            config.KeybindsMigratedV2 = true;
        }
        if (!config.KeybindsMigratedV3)
        {
            if (string.Equals(config.Keybinds.KeyShop, "F4", StringComparison.OrdinalIgnoreCase)) config.Keybinds.KeyShop = "F11";
            config.KeybindsMigratedV3 = true;
        }
        if (string.IsNullOrWhiteSpace(config.Keybinds.KeyChat)) config.Keybinds.KeyChat = "Y";
        if (string.IsNullOrWhiteSpace(config.Keybinds.KeyScoreboard)) config.Keybinds.KeyScoreboard = "F2";
        if (string.IsNullOrWhiteSpace(config.Keybinds.KeyCharacter)) config.Keybinds.KeyCharacter = "F3";
        if (string.IsNullOrWhiteSpace(config.Keybinds.KeyShop)) config.Keybinds.KeyShop = "F11";
        if (string.IsNullOrWhiteSpace(config.Keybinds.KeyVoicePtt)) config.Keybinds.KeyVoicePtt = "V";
        if (string.IsNullOrWhiteSpace(config.Keybinds.KeyVoiceRadio)) config.Keybinds.KeyVoiceRadio = "B";
        if (string.IsNullOrWhiteSpace(config.Keybinds.PadChat)) config.Keybinds.PadChat = "lb_up";
        if (string.IsNullOrWhiteSpace(config.Keybinds.PadScoreboard)) config.Keybinds.PadScoreboard = "lb_down";
        if (string.IsNullOrWhiteSpace(config.Keybinds.PadCharacter)) config.Keybinds.PadCharacter = "rb_right";
        if (string.IsNullOrWhiteSpace(config.Keybinds.PadShop)) config.Keybinds.PadShop = "rb_left";
        if (string.IsNullOrWhiteSpace(config.Keybinds.PadVoice)) config.Keybinds.PadVoice = "rb_down";
        config.VoiceVolume = Math.Clamp(config.VoiceVolume, 0, 150);
        config.VoiceRangeMeters = config.VoiceRangeMeters <= 0 ? 35 : Math.Clamp(config.VoiceRangeMeters, 10, 120);
        if (string.IsNullOrWhiteSpace(config.Language))
            config.Language = "auto";
        config.PrecompileCpuProfile = NormalizeCpuProfile(config.PrecompileCpuProfile);
        config.BackdropOpacity = config.BackdropOpacity <= 0 ? 0.78 : Math.Clamp(config.BackdropOpacity, 0.15, 1.0);
        if (string.IsNullOrWhiteSpace(config.AccentHex))
            config.AccentHex = "#E23B4E";
        config.PortCoverPaths = config.PortCoverPaths is null
            ? new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase)
            : new Dictionary<string, string>(config.PortCoverPaths, StringComparer.OrdinalIgnoreCase);
        config.DefaultPortCoverPath ??= "";
        return config;
    }

    public static string NormalizeCpuProfile(string? raw)
    {
        return raw?.Trim().ToLowerInvariant() switch
        {
            "auto" => "auto",
            "low" => "low",
            "medium" or "med" => "medium",
            "high" => "high",
            "max" or "full" => "max",
            _ => "max",
        };
    }

    public static void Save(AppConfig config)
    {
        Directory.CreateDirectory(Dir);
        Write(FilePath, JsonSerializer.Serialize(config, Json));
    }

    private const string BackupSuffix = ".bak";

    public static AppConfig? Read(string path)
    {
        try
        {
            return File.Exists(path) ? JsonSerializer.Deserialize<AppConfig>(File.ReadAllText(path)) : null;
        }
        catch (Exception ex) when (ex is JsonException or IOException or UnauthorizedAccessException)
        {
            return null;
        }
    }

    /// <summary>Never leaves half a file: the identity of the player is in there. The previous one stays as a copy, if it was good.</summary>
    public static void Write(string path, string text)
    {
        string tmp = $"{path}.{Environment.ProcessId}.tmp";
        File.WriteAllText(tmp, text);
        if (Read(path) is not null) File.Copy(path, path + BackupSuffix, overwrite: true);
        File.Move(tmp, path, overwrite: true);
    }
}
