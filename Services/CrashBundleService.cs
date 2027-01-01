using System;
using System.IO;
using System.IO.Compression;
using System.Text;
using System.Text.Json;

namespace ScarlettLauncher.Services;

public sealed record CrashBundleResult(
    bool Ok,
    string BundlePath,
    int IncludedFileCount,
    string Message);

/// <summary>
/// Exports a single-click ZIP diagnostic bundle with IPs, URLs, passwords, and tokens redacted via StreamerPrivacyService.
/// </summary>
public static class CrashBundleService
{
    private static readonly JsonSerializerOptions PrettyJson = new() { WriteIndented = true };

    public static CrashBundleResult ExportRedactedBundle(
        AppConfig config,
        string? gameInstallPath,
        string outputZipPath,
        string? launcherLogPath = null,
        string? modsDirectory = null)
    {
        try
        {
            string? dir = Path.GetDirectoryName(outputZipPath);
            if (!string.IsNullOrWhiteSpace(dir))
            {
                Directory.CreateDirectory(dir);
            }
            if (File.Exists(outputZipPath))
            {
                File.Delete(outputZipPath);
            }

            int included = 0;
            using var zip = ZipFile.Open(outputZipPath, ZipArchiveMode.Create);

            var summary = new StringBuilder();
            summary.AppendLine($"Scarlett Diagnostic Bundle (UTC): {DateTimeOffset.UtcNow:O}");
            summary.AppendLine($"OS: {Environment.OSVersion}");
            summary.AppendLine($"64-bit Process: {Environment.Is64BitProcess}");
            summary.AppendLine($"Language: {config.Language}");
            summary.AppendLine($"ActiveRunnerId: {config.ActiveRunnerId}");
            summary.AppendLine($"StreamerPrivacyMode: {config.StreamerPrivacyMode}");
            summary.AppendLine($"VoiceEnabled: {config.VoiceEnabled}, PTT: {config.VoicePushToTalk}, Range: {config.VoiceRangeMeters}m");
            summary.AppendLine($"GameInstallRedacted: {(string.IsNullOrWhiteSpace(gameInstallPath) ? "<none>" : "[redacted-path]")}");
            WriteZipText(zip, "summary.txt", summary.ToString());
            included++;

            var redactedConfig = new
            {
                config.Language,
                config.ActiveRunnerId,
                Nickname = config.Profile.Nickname,
                PlayerId = StreamerPrivacyService.MaskPlayerId(config.Profile.PlayerId, true),
                MasterServerUrl = StreamerPrivacyService.MaskServerAddress(config.MasterServerUrl, true),
                CoopRelayAddress = StreamerPrivacyService.MaskServerAddress(config.CoopRelayAddress, true),
                config.StreamerPrivacyMode,
                config.VoiceEnabled,
                config.VoicePushToTalk,
                config.VoiceVolume,
                config.VoiceRangeMeters,
                FavoriteCount = config.FavoriteServers.Count,
            };
            WriteZipText(zip, "config-redacted.json", JsonSerializer.Serialize(redactedConfig, PrettyJson));
            included++;

            if (!string.IsNullOrWhiteSpace(gameInstallPath))
            {
                string mods = modsDirectory ?? Path.Combine(gameInstallPath, "mods");
                included += TryAddRedactedFile(zip, Path.Combine(mods, "scarlett_net.log"), "scarlett_net.redacted.log");
                included += TryAddRedactedFile(zip, Path.Combine(mods, "ScarlettNet.log"), "ScarlettNet.redacted.log"); // old versions
                included += TryAddRedactedFile(zip, Path.Combine(mods, "ScarlettNet_crashes.log"), "crashes.redacted.log");
                included += TryAddRedactedFile(zip, Path.Combine(mods, "scarlett-signatures.json"), "scarlett-signatures.json", redact: false);
            }

            if (!string.IsNullOrWhiteSpace(launcherLogPath))
            {
                included += TryAddRedactedFile(zip, launcherLogPath, "launcher.redacted.log");
            }

            return new CrashBundleResult(true, outputZipPath, included, "OK");
        }
        catch (Exception ex)
        {
            return new CrashBundleResult(false, outputZipPath, 0, ex.Message);
        }
    }

    private static int TryAddRedactedFile(ZipArchive zip, string sourcePath, string entryName, bool redact = true)
    {
        if (!File.Exists(sourcePath)) return 0;
        try
        {
            string content = File.ReadAllText(sourcePath, Encoding.UTF8);
            if (redact)
            {
                content = StreamerPrivacyService.RedactSensitiveText(content);
            }
            WriteZipText(zip, entryName, content);
            return 1;
        }
        catch
        {
            return 0;
        }
    }

    private static void WriteZipText(ZipArchive zip, string entryName, string content)
    {
        ZipArchiveEntry entry = zip.CreateEntry(entryName, CompressionLevel.Optimal);
        using var writer = new StreamWriter(entry.Open(), new UTF8Encoding(false));
        writer.Write(content);
    }
}
