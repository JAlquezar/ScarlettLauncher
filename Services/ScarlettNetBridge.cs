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
    int VoiceRangeMeters = 35,
    bool StreamerPrivacy = false);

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
        Path.Combine(LarpInstaller.RunnerRootDir(runner, config), "mods");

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

    public static string? FindBundledPluginPath()
    {
        string? hubCached = OnlineAssetSyncService.GetCachedBackendPluginPath();
        if (hubCached is not null)
            return hubCached;

        string candidate = Path.Combine(AppContext.BaseDirectory, "plugins", "ScarlettNet.asi");
        return File.Exists(candidate) ? candidate : null;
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

    public static void ClearSessionFile(RunnerProfile runner, AppConfig config)
    {
        TryDeleteFile(SessionFilePath(runner, config));
        TryDeleteFile(MpMarkerPath(runner, config));
    }

    public static (bool Deployed, string StatusText) EnsurePluginDeployed(RunnerProfile runner, AppConfig config)
    {
        string? bundled = FindBundledPluginPath();
        if (bundled is null)
            return (false, "ScarlettNet.asi not bundled");

        string target = PluginTargetPath(runner, config);
        bool copyNeeded = CopyIfShaDiffers(bundled, target);

        DeployOptionalCatalogFile("scarlett-signatures.json", SignaturesTargetPath(runner, config));
        DeployOptionalCatalogFile("scarlett-nativedb.json", NativeDbTargetPath(runner, config));
        string? scriptDll = FindBundledScriptRuntimePath();
        if (scriptDll is not null)
            CopyIfShaDiffers(scriptDll, ScriptRuntimeTargetPath(runner, config));
        string? opusDll = FindBundledOpusRuntimePath();
        if (opusDll is not null)
            CopyIfShaDiffers(opusDll, OpusRuntimeTargetPath(runner, config));

        if (!runner.IsLarpCompatible)
            EnsureProxyDeployed(runner, config, enableMultiplayer: true);

        return (true, copyNeeded ? "ScarlettNet.asi deployed" : "ScarlettNet.asi active");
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
