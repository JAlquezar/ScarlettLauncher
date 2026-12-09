using System.IO;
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
    bool AllowPause = false);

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

        var srcInfo = new FileInfo(bundled);
        bool copyNeeded = !File.Exists(target) || new FileInfo(target).Length != srcInfo.Length;
        if (copyNeeded)
            File.Copy(bundled, target, overwrite: true);

        return (true, copyNeeded ? "ScarlettNet.asi deployed" : "ScarlettNet.asi active");
    }
}
