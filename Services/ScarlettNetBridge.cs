using System.IO;
using System.Security.Cryptography;
using System.Text;
using System.Text.Json;
using System.Text.RegularExpressions;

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
    int VoiceRangeMeters = 35,
    bool StreamerPrivacy = false,
    bool HomeGuard = true,
    string ServerKeyHex = "",
    bool ReturnsAlone = false,
    string KeyMenu = "F1",
    bool ServerAway = false,
    string PadVoice = "rb_down",
    int TextSize = 100);

/// <summary>
/// Clean-room bridge managing mods/scarlett_session.json, external AOB/NativeDB profiles,
/// optional ScarlettProxy DLLs, and deploying ScarlettNet.asi into the active runner folder.
/// </summary>
public static class ScarlettNetBridge
{
    private static readonly JsonSerializerOptions JsonOptions = new()
    {
        WriteIndented = true,
        PropertyNamingPolicy = JsonNamingPolicy.CamelCase,
    };

    public static string ModsDirectory(RunnerProfile runner, AppConfig config) =>
        PortFolders.Mods(runner, config);

    public static string SessionFilePath(RunnerProfile runner, AppConfig config) =>
        Path.Combine(ModsDirectory(runner, config), "scarlett_session.json");

    public static string PluginTargetPath(RunnerProfile runner, AppConfig config) =>
        Path.Combine(ModsDirectory(runner, config), "ScarlettNet.asi");

    public static string SignaturesTargetPath(RunnerProfile runner, AppConfig config) =>
        Path.Combine(ModsDirectory(runner, config), "scarlett-signatures.json");

    public static string NativeDbTargetPath(RunnerProfile runner, AppConfig config) =>
        Path.Combine(ModsDirectory(runner, config), "scarlett-nativedb.json");

    public static string ScriptRuntimeTargetPath(RunnerProfile runner, AppConfig config) =>
        Path.Combine(ModsDirectory(runner, config), "scarlett_script.dll");

    public static string OpusRuntimeTargetPath(RunnerProfile runner, AppConfig config) =>
        Path.Combine(ModsDirectory(runner, config), "scarlett_opus.dll");

    /// <summary>The process that draws the pages of the resources. The plugin starts it from its own folder.</summary>
    public static string PageHostTargetPath(RunnerProfile runner, AppConfig config) =>
        Path.Combine(ModsDirectory(runner, config), "ScarlettNui.exe");

    public static string? FindBundledPageHostPath()
    {
        string candidate = Path.Combine(AppContext.BaseDirectory, "plugins", "ScarlettNui.exe");
        return File.Exists(candidate) ? candidate : null;
    }

    public static string? FindBundledScriptRuntimePath()
    {
        string candidate = Path.Combine(AppContext.BaseDirectory, "plugins", "scarlett_script.dll");
        return File.Exists(candidate) ? candidate : null;
    }

    public static string? FindBundledOpusRuntimePath()
    {
        string candidate = Path.Combine(AppContext.BaseDirectory, "plugins", "scarlett_opus.dll");
        return File.Exists(candidate) ? candidate : null;
    }

    public static string ProxyTargetPath(RunnerProfile runner, AppConfig config, string proxyName = "version.dll") =>
        Path.Combine(LarpInstaller.RunnerRootDir(runner, config), proxyName);

    public static string MpMarkerPath(RunnerProfile runner, AppConfig config) =>
        Path.Combine(LarpInstaller.RunnerRootDir(runner, config), "scarlett-mp.enabled");

    private static readonly Regex EmbeddedVersionRegex = new(
        @"ScarlettNet v(\d+)\.(\d+)\.(\d+)",
        RegexOptions.CultureInvariant | RegexOptions.Compiled);

    public static string? FindBundledPluginPath()
    {
        string? hubCached = OnlineAssetSyncService.GetCachedBackendPluginPath();
        string candidate = Path.Combine(AppContext.BaseDirectory, "plugins", "ScarlettNet.asi");
        return SelectPreferredPluginPath(hubCached, File.Exists(candidate) ? candidate : null);
    }

    public static string? SelectPreferredPluginPath(string? hubCachedPath, string? bundledPath)
    {
        bool hasHub = !string.IsNullOrWhiteSpace(hubCachedPath) && File.Exists(hubCachedPath);
        bool hasBundled = !string.IsNullOrWhiteSpace(bundledPath) && File.Exists(bundledPath);
        if (!hasBundled)
            return hasHub ? hubCachedPath : null;
        if (!hasHub)
            return bundledPath;

        Version? hubVer = ExtractEmbeddedPluginVersion(hubCachedPath!);
        Version? bundledVer = ExtractEmbeddedPluginVersion(bundledPath!);
        if (hubVer is not null && bundledVer is not null && hubVer > bundledVer)
            return hubCachedPath;
        return bundledPath;
    }

    public static Version? ExtractEmbeddedPluginVersion(string path)
    {
        try
        {
            byte[] bytes = File.ReadAllBytes(path);
            string ascii = Encoding.ASCII.GetString(bytes);
            Match m = EmbeddedVersionRegex.Match(ascii);
            if (!m.Success)
                return null;
            return new Version(
                int.Parse(m.Groups[1].Value, System.Globalization.CultureInfo.InvariantCulture),
                int.Parse(m.Groups[2].Value, System.Globalization.CultureInfo.InvariantCulture),
                int.Parse(m.Groups[3].Value, System.Globalization.CultureInfo.InvariantCulture));
        }
        catch
        {
            return null;
        }
    }

    public static string? FindBundledCatalogFile(string fileName)
    {
        string candidate = Path.Combine(AppContext.BaseDirectory, "catalog", fileName);
        return File.Exists(candidate) ? candidate : null;
    }

    public static string? FindBundledProxyPath(string proxyName = "version.dll")
    {
        string candidate = Path.Combine(AppContext.BaseDirectory, "plugins", "proxy", proxyName);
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

    public static string SessionKeyPath(RunnerProfile runner, AppConfig config) =>
        Path.ChangeExtension(SessionFilePath(runner, config), ".key");

    /// <summary>Writes the private key of the session. Call it before <see cref="WriteSessionFile"/>: the plugin reads it when the token changes.</summary>
    public static void WriteSessionKey(RunnerProfile runner, AppConfig config, byte[] seed32)
    {
        if (seed32.Length != 32) throw new ArgumentException("The session key must have 32 bytes.", nameof(seed32));
        string path = SessionKeyPath(runner, config);
        Directory.CreateDirectory(Path.GetDirectoryName(path)!);
        string tmp = path + ".tmp";
        File.WriteAllText(tmp, Convert.ToHexString(seed32).ToLowerInvariant());
        File.Move(tmp, path, overwrite: true);
    }

    public static void ClearSessionFile(RunnerProfile runner, AppConfig config)
    {
        TryDeleteFile(SessionKeyPath(runner, config));
        TryDeleteFile(SessionFilePath(runner, config));
        TryDeleteFile(MpMarkerPath(runner, config));
    }

    public static (bool Deployed, string StatusText) EnsurePluginDeployed(RunnerProfile runner, AppConfig config)
    {
        string? bundled = FindBundledPluginPath();
        if (bundled is null)
            return (false, "ScarlettNet.asi not bundled");

        bool copyNeeded = DeployPluginFiles(bundled, runner, config);

        if (!runner.IsLarpCompatible)
            EnsureProxyDeployed(runner, config, enableMultiplayer: true);

        return (true, copyNeeded ? "ScarlettNet.asi deployed" : "ScarlettNet.asi active");
    }

    /// <summary>
    /// The game loads the plugin when it starts. Whoever updated the launcher and started the game before joining a server went on
    /// with the old one. Where there is none it stays like that: story mode does not need it.
    /// </summary>
    /// <returns>True when an older one was replaced.</returns>
    public static bool RefreshPlugin(RunnerProfile runner, AppConfig config) =>
        File.Exists(PluginTargetPath(runner, config)) && FindBundledPluginPath() is { } bundled && DeployPluginFiles(bundled, runner, config);

    private static bool DeployPluginFiles(string bundled, RunnerProfile runner, AppConfig config)
    {
        bool copied = CopyIfShaDiffers(bundled, PluginTargetPath(runner, config));

        DeployOptionalCatalogFile("scarlett-signatures.json", SignaturesTargetPath(runner, config));
        DeployOptionalCatalogFile("scarlett-nativedb.json", NativeDbTargetPath(runner, config));
        string? scriptDll = FindBundledScriptRuntimePath();
        if (scriptDll is not null)
            CopyIfShaDiffers(scriptDll, ScriptRuntimeTargetPath(runner, config));
        string? opusDll = FindBundledOpusRuntimePath();
        if (opusDll is not null)
            CopyIfShaDiffers(opusDll, OpusRuntimeTargetPath(runner, config));
        if (FindBundledPageHostPath() is { } pageHost)
            CopyIfShaDiffers(pageHost, PageHostTargetPath(runner, config));
        return copied;
    }

    public static bool EnsureProxyDeployed(
        RunnerProfile runner,
        AppConfig config,
        bool enableMultiplayer,
        string proxyName = "version.dll")
    {
        string? bundledProxy = FindBundledProxyPath(proxyName);
        if (bundledProxy is not null)
            CopyIfShaDiffers(bundledProxy, ProxyTargetPath(runner, config, proxyName));

        string marker = MpMarkerPath(runner, config);
        if (enableMultiplayer)
        {
            string? dir = Path.GetDirectoryName(marker);
            if (!string.IsNullOrEmpty(dir))
                Directory.CreateDirectory(dir);
            File.WriteAllText(marker, "1\n");
        }
        else
        {
            TryDeleteFile(marker);
        }

        return bundledProxy is not null;
    }

    private static void DeployOptionalCatalogFile(string fileName, string targetPath)
    {
        string? bundled = FindBundledCatalogFile(fileName);
        if (bundled is not null)
            CopyIfShaDiffers(bundled, targetPath);
    }

    private static bool CopyIfShaDiffers(string sourcePath, string targetPath)
    {
        string? dir = Path.GetDirectoryName(targetPath);
        if (!string.IsNullOrEmpty(dir))
            Directory.CreateDirectory(dir);

        bool copyNeeded = !File.Exists(targetPath) || !FilesMatchSha256(sourcePath, targetPath);
        if (copyNeeded)
            File.Copy(sourcePath, targetPath, overwrite: true);
        return copyNeeded;
    }

    private static void TryDeleteFile(string path)
    {
        try
        {
            if (File.Exists(path))
                File.Delete(path);
        }
        catch
        {
            // Ignore locked session/marker files during exit/disconnect.
        }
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
