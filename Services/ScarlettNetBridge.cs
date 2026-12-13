using System.IO;
using System.Security.Cryptography;
using System.Text.Json;

namespace ScarlettLauncher.Services;

public sealed record ScarlettSessionFile(
    string ServerUrl,
    string ServerName,
    string SessionToken,
    string PlayerId,
    string PlayerName,
    string RelayAddress,
    string RoomCode,
    string TransportMode,
    DateTimeOffset WrittenUtc,
    bool AllowPause = false,
    string Language = "en",
    string CharacterModel = "",
    string KeyChat = "Y",
    string KeyScoreboard = "F2",
    string KeyCharacter = "F3",
    string KeyShop = "F11",
    string PadChat = "lb_up",
    string PadScoreboard = "lb_down",
    string PadCharacter = "rb_right",
    string PadShop = "rb_left",
    bool VoiceEnabled = true,
    bool VoicePushToTalk = true,
    string KeyVoicePtt = "V",
    string KeyVoiceRadio = "B",
    int VoiceVolume = 100,
    int VoiceRangeMeters = 35);

/// <summary>
/// Clean-room bridge managing mods/scarlett_session.json and deploying the native ScarlettNet.asi
/// runtime plugin into the active runner mods folder.
/// </summary>
public static class ScarlettNetBridge
{
    private static readonly JsonSerializerOptions JsonOptions = new()
    {
        WriteIndented = true,
        PropertyNamingPolicy = JsonNamingPolicy.CamelCase,
    };

    public static string ModsDirectory(RunnerProfile runner, AppConfig config) =>
        Path.Combine(LarpInstaller.RunnerRootDir(runner, config), "mods");

    public static string SessionFilePath(RunnerProfile runner, AppConfig config) =>
        Path.Combine(ModsDirectory(runner, config), "scarlett_session.json");

    public static string PluginTargetPath(RunnerProfile runner, AppConfig config) =>
        Path.Combine(ModsDirectory(runner, config), "ScarlettNet.asi");

    public static string? FindBundledPluginPath()
    {
        string? hubCached = OnlineAssetSyncService.GetCachedBackendPluginPath();
        if (hubCached is not null)
            return hubCached;

        string candidate = Path.Combine(AppContext.BaseDirectory, "plugins", "ScarlettNet.asi");
        return File.Exists(candidate) ? candidate : null;
    }

    public static string WriteSessionFile(RunnerProfile runner, AppConfig config, ScarlettSessionFile session)
    {
        string path = SessionFilePath(runner, config);
        string? dir = Path.GetDirectoryName(path);
        if (!string.IsNullOrEmpty(dir))
            Directory.CreateDirectory(dir);

        string tmp = path + ".tmp";
        File.WriteAllText(tmp, JsonSerializer.Serialize(session, JsonOptions));
        File.Move(tmp, path, overwrite: true);
        return path;
    }

    public static void ClearSessionFile(RunnerProfile runner, AppConfig config)
    {
        try
        {
            string path = SessionFilePath(runner, config);
            if (File.Exists(path))
                File.Delete(path);
        }
        catch
        {
            // Ignore locked session file during exit/disconnect.
        }
    }

    public static (bool Deployed, string StatusText) EnsurePluginDeployed(RunnerProfile runner, AppConfig config)
    {
        string? bundled = FindBundledPluginPath();
        if (bundled is null)
            return (false, "ScarlettNet.asi not bundled");

        string target = PluginTargetPath(runner, config);
        string? dir = Path.GetDirectoryName(target);
        if (!string.IsNullOrEmpty(dir))
            Directory.CreateDirectory(dir);

        bool copyNeeded = !File.Exists(target) || !FilesMatchSha256(bundled, target);
        if (copyNeeded)
            File.Copy(bundled, target, overwrite: true);

        return (true, copyNeeded ? "ScarlettNet.asi deployed" : "ScarlettNet.asi active");
    }

    private static bool FilesMatchSha256(string pathA, string pathB)
    {
        try
        {
            if (new FileInfo(pathA).Length != new FileInfo(pathB).Length)
                return false;

            byte[] hashA = SHA256.HashData(File.ReadAllBytes(pathA));
            byte[] hashB = SHA256.HashData(File.ReadAllBytes(pathB));
            return hashA.AsSpan().SequenceEqual(hashB);
        }
        catch
        {
            return false;
        }
    }
}
