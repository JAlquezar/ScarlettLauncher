using System.IO;
using System.IO.Compression;
using System.Security.Cryptography;
using System.Text;
using System.Text.Json;
using System.Text.Json.Nodes;
using System.Text.RegularExpressions;

namespace ScarlettLauncher.Services;

public sealed record SessionLogExportResult(bool Ok, string ZipPath, int FileCount, string Message);

/// <summary>
/// Exports a 1-click timestamped ZIP with recent client/ScarlettNet session diagnostics and binary
/// inventory while strictly excluding private Ed25519 keys and raw session/bearer tokens.
/// </summary>
public static class DiagnosticLogExporter
{
    private const int MaxTailBytes = 6 * 1024 * 1024;
    private const int MaxArchivedSessions = 5;
    private const int MaxWorldSessions = 3;
    private const int MaxBugReports = 10;

    private static readonly JsonSerializerOptions PrettyJson = new()
    {
        WriteIndented = true,
        PropertyNamingPolicy = JsonNamingPolicy.CamelCase,
    };

    private static readonly Regex TokenSecretRegex = new(
        @"(?i)(""(?:sessionToken|adminApiKey|adminKey|password|token|authorization)""\s*:\s*"")[^""]*("")|((?:Bearer\s+))[A-Za-z0-9\-_\.=]{8,}",
        RegexOptions.CultureInvariant | RegexOptions.Compiled);

    public static SessionLogExportResult ExportSessionLogsZip(
        AppConfig config,
        RunnerProfile? runner,
        string? uiLogText = null,
        string? outputDir = null,
        string? runnerRootOverride = null,
        string? bundledPluginOverride = null,
        string? hubCacheOverride = null)
    {
        try
        {
            string targetDir = ResolveOutputDirectory(outputDir);
            Directory.CreateDirectory(targetDir);
            string nickSlug = SanitizeSlug(config.Profile.Nickname, "player");
            string fileName = $"scarlett-client-logs-{nickSlug}-{DateTime.UtcNow:yyyyMMdd-HHmmss}.zip";
            string zipPath = Path.Combine(targetDir, fileName);
            if (File.Exists(zipPath))
                File.Delete(zipPath);

            string? runnerRoot = !string.IsNullOrWhiteSpace(runnerRootOverride)
                ? runnerRootOverride
                : (runner is not null && LarpInstaller.IsInstalled(runner, config)
                    ? LarpInstaller.RunnerRootDir(runner, config)
                    : null);
            string? modsDir = string.IsNullOrWhiteSpace(runnerRoot) ? null
                : string.IsNullOrWhiteSpace(runnerRootOverride) ? PortFolders.Mods(runner!, config) : Path.Combine(runnerRoot, "mods");

            string bundledPath = string.IsNullOrWhiteSpace(bundledPluginOverride)
                ? Path.Combine(AppContext.BaseDirectory, "plugins", "ScarlettNet.asi")
                : bundledPluginOverride;
            string hubCachePath = string.IsNullOrWhiteSpace(hubCacheOverride)
                ? OnlineAssetSyncService.CachedPluginPath
                : hubCacheOverride;
            string modsPluginPath = string.IsNullOrWhiteSpace(modsDir)
                ? ""
                : Path.Combine(modsDir, "ScarlettNet.asi");

            int count = 0;
            using var zip = ZipFile.Open(zipPath, ZipArchiveMode.Create);

            var manifest = new
            {
                exportedUtc = DateTimeOffset.UtcNow,
                launcherVersion = typeof(DiagnosticLogExporter).Assembly.GetName().Version?.ToString(3) ?? "2.5.4",
                os = Environment.OSVersion.ToString(),
                is64Bit = Environment.Is64BitProcess,
                activeRunnerId = config.ActiveRunnerId,
                activeRunnerName = runner?.Name ?? "",
                plugins = new
                {
                    modsScarlettNet = InspectBinary(modsPluginPath),
                    bundledScarlettNet = InspectBinary(bundledPath),
                    hubCacheScarlettNet = InspectBinary(hubCachePath),
                    modsScriptRuntime = InspectSimpleBinary(string.IsNullOrWhiteSpace(modsDir) ? "" : Path.Combine(modsDir, "scarlett_script.dll")),
                    modsPageHost = InspectSimpleBinary(string.IsNullOrWhiteSpace(modsDir) ? "" : Path.Combine(modsDir, "ScarlettNui.exe")),
                    webView2 = SystemReadinessService.WebView2Version() ?? "",
                    modsOpusRuntime = InspectSimpleBinary(string.IsNullOrWhiteSpace(modsDir) ? "" : Path.Combine(modsDir, "scarlett_opus.dll")),
                },
            };
            WriteTextEntry(zip, "manifest.json", JsonSerializer.Serialize(manifest, PrettyJson));
            count++;

            var cfgSummary = new
            {
                config.Language,
                config.ActiveRunnerId,
                nickname = config.Profile.Nickname,
                playerId = config.Profile.PlayerId,
                characterModel = config.Profile.CharacterModel,
                config.MasterServerUrl,
                config.CoopRelayAddress,
                config.StreamerPrivacyMode,
                config.VoiceEnabled,
                config.VoicePushToTalk,
                config.VoiceRangeMeters,
                favoritesCount = config.FavoriteServers.Count,
            };
            WriteTextEntry(zip, "config-redacted.json", JsonSerializer.Serialize(cfgSummary, PrettyJson));
            count++;

            if (!string.IsNullOrWhiteSpace(modsDir) && Directory.Exists(modsDir))
            {
                count += TryAddSharedText(zip, Path.Combine(modsDir, "scarlett_net.log"), "mods/scarlett_net.log");
                count += TryAddSharedText(zip, Path.Combine(modsDir, "scarlett_sync_trace.jsonl"), "mods/scarlett_sync_trace.jsonl");
                count += TryAddRecentSharedText(zip, Path.Combine(modsDir, "scarlett_sync_trace.prev.jsonl"), "mods/scarlett_sync_trace.prev.jsonl", TimeSpan.FromHours(48));
                count += TryAddRecentSharedText(zip, Path.Combine(modsDir, "scarlett_sync_trace.jsonl.1"), "mods/scarlett_sync_trace.jsonl.1", TimeSpan.FromHours(48));
                count += AddArchivedSessions(zip, Path.Combine(modsDir, "logs"));
                count += AddWorldLogs(zip, modsDir);
                count += TryAddSharedText(zip, Path.Combine(modsDir, "scarlett_events.jsonl"), "mods/scarlett_events.jsonl");
                count += TryAddSharedText(zip, Path.Combine(modsDir, "scarlett_known_servers.json"), "mods/scarlett_known_servers.json");
                count += TryAddSharedText(zip, Path.Combine(modsDir, "scarlett-signatures.json"), "mods/scarlett-signatures.json");
                count += TryAddSharedText(zip, Path.Combine(modsDir, "ScarlettNet_crashes.log"), "mods/ScarlettNet_crashes.log");
                count += TryAddRecentSharedText(zip, Path.Combine(modsDir, "ScarlettNet_crashes.log.old"), "mods/ScarlettNet_crashes.log.old", TimeSpan.FromHours(48));
                count += AddBugReports(zip, modsDir);
                count += TryAddRedactedSessionJson(zip, Path.Combine(modsDir, "scarlett_session.json"), "mods/scarlett_session.redacted.json");
            }

            if (!string.IsNullOrWhiteSpace(uiLogText))
            {
                WriteTextEntry(zip, "launcher-ui.log", ScrubTokens(uiLogText));
                count++;
            }

            string diskLauncherLog = Path.Combine(ConfigStore.Dir, "launcher.log");
            count += TryAddSharedText(zip, diskLauncherLog, "launcher.log");
            count += TryAddSharedText(zip, Path.ChangeExtension(diskLauncherLog, ".old.log"), "launcher.old.log");

            return new SessionLogExportResult(true, zipPath, count, "OK");
        }
        catch (Exception ex)
        {
            return new SessionLogExportResult(false, "", 0, ex.Message);
        }
    }

    private static object InspectBinary(string path)
    {
        if (string.IsNullOrWhiteSpace(path) || !File.Exists(path))
            return new { exists = false, version = "", sizeBytes = 0L, sha256 = "" };

        try
        {
            var fi = new FileInfo(path);
            Version? ver = ScarlettNetBridge.ExtractEmbeddedPluginVersion(path);
            return new
            {
                exists = true,
                version = ver is null ? "unknown" : $"v{ver.Major}.{ver.Minor}.{ver.Build}",
                sizeBytes = fi.Length,
                sha256 = OnlineAssetSyncService.ComputeSha256(path),
            };
        }
        catch
        {
            return new { exists = true, version = "unreadable", sizeBytes = 0L, sha256 = "" };
        }
    }

    private static object InspectSimpleBinary(string path)
    {
        if (string.IsNullOrWhiteSpace(path) || !File.Exists(path))
            return new { exists = false, sizeBytes = 0L };
        try { return new { exists = true, sizeBytes = new FileInfo(path).Length }; }
        catch { return new { exists = true, sizeBytes = 0L }; }
    }

    /// <summary>The plugin moves the log of each previous session to mods\logs, with its date in the name.</summary>
    private static int AddArchivedSessions(ZipArchive zip, string logsDir)
    {
        if (!Directory.Exists(logsDir))
            return 0;
        int count = 0;
        foreach (string pattern in new[] { "scarlett_net-*.log", "scarlett_sync_trace-*.jsonl" })
        {
            foreach (string path in Directory.EnumerateFiles(logsDir, pattern)
                         .OrderByDescending(Path.GetFileName, StringComparer.Ordinal).Take(MaxArchivedSessions))
                count += TryAddRecentSharedText(zip, path, "mods/logs/" + Path.GetFileName(path), TimeSpan.FromHours(48));
        }
        return count;
    }

    /// <summary>
    /// What appeared, moved and disappeared in the game: the one of this session and those of the last days. The plugin limits their
    /// size and there is nothing secret in them, so they go whole: they are read against those of the server and of the other games.
    /// </summary>
    private static int AddWorldLogs(ZipArchive zip, string modsDir)
    {
        int count = 0;
        var logs = new DirectoryInfo(Path.Combine(modsDir, "logs"));
        IEnumerable<FileInfo> before = !logs.Exists ? [] : logs.EnumerateFiles("scarlett_world-*.jsonl")
            .Where(f => DateTime.UtcNow - f.LastWriteTimeUtc < TimeSpan.FromHours(48))
            .OrderByDescending(f => f.Name, StringComparer.Ordinal).Take(MaxWorldSessions);
        foreach (FileInfo file in before.Prepend(new FileInfo(Path.Combine(modsDir, "scarlett_world.jsonl"))).Where(f => f.Exists).ToList())
        {
            try
            {
                using var from = new FileStream(file.FullName, FileMode.Open, FileAccess.Read, FileShare.ReadWrite | FileShare.Delete);
                string name = file.DirectoryName == logs.FullName ? "mods/logs/" : "mods/";
                using Stream to = zip.CreateEntry(name + file.Name, CompressionLevel.Optimal).Open();
                from.CopyTo(to);
                count++;
            }
            catch (Exception ex) when (ex is IOException or UnauthorizedAccessException)
            {
                // The rest of the files are worth sending without this one.
            }
        }
        return count;
    }

    /// <summary>What the player wrote with /bug in the game: a folder for each, with its date as the name.</summary>
    private static int AddBugReports(ZipArchive zip, string modsDir)
    {
        var all = new DirectoryInfo(Path.Combine(modsDir, "scarlett_bugs"));
        if (!all.Exists)
            return 0;
        int count = 0;
        foreach (DirectoryInfo one in all.EnumerateDirectories().OrderByDescending(d => d.Name, StringComparer.Ordinal).Take(MaxBugReports))
            foreach (string file in new[] { "report.txt", "scarlett_net.log", "scarlett_world.jsonl" })
                count += TryAddSharedText(zip, Path.Combine(one.FullName, file), $"mods/scarlett_bugs/{one.Name}/{file}");
        return count;
    }

    private static int TryAddRecentSharedText(ZipArchive zip, string sourcePath, string entryName, TimeSpan maxAge)
    {
        if (!File.Exists(sourcePath))
            return 0;
        try
        {
            DateTime writeUtc = File.GetLastWriteTimeUtc(sourcePath);
            if (DateTime.UtcNow - writeUtc > maxAge)
                return 0;
        }
        catch { return 0; }
        return TryAddSharedText(zip, sourcePath, entryName);
    }

    private static int TryAddSharedText(ZipArchive zip, string sourcePath, string entryName)
    {
        if (!File.Exists(sourcePath))
            return 0;
        try
        {
            string content = ReadTailTextShared(sourcePath, MaxTailBytes);
            WriteTextEntry(zip, entryName, ScrubTokens(content));
            return 1;
        }
        catch
        {
            return 0;
        }
    }

    private static int TryAddRedactedSessionJson(ZipArchive zip, string sourcePath, string entryName)
    {
        if (!File.Exists(sourcePath))
            return 0;
        try
        {
            string raw = ReadTailTextShared(sourcePath, 256 * 1024);
            JsonNode? node = JsonNode.Parse(raw);
            if (node is JsonObject obj)
            {
                foreach (string key in new[] { "sessionToken", "SessionToken", "adminToken", "AdminToken" })
                {
                    if (obj.ContainsKey(key))
                        obj[key] = "[redacted]";
                }
                WriteTextEntry(zip, entryName, obj.ToJsonString(PrettyJson));
                return 1;
            }
            WriteTextEntry(zip, entryName, ScrubTokens(raw));
            return 1;
        }
        catch
        {
            return 0;
        }
    }

    private static string ReadTailTextShared(string path, int maxBytes)
    {
        using var fs = new FileStream(path, FileMode.Open, FileAccess.Read, FileShare.ReadWrite | FileShare.Delete);
        bool truncated = false;
        if (fs.Length > maxBytes)
        {
            fs.Seek(fs.Length - maxBytes, SeekOrigin.Begin);
            truncated = true;
        }
        using var reader = new StreamReader(fs, Encoding.UTF8, detectEncodingFromByteOrderMarks: true);
        if (truncated)
            reader.ReadLine(); // drop partial first UTF-8 line
        string body = reader.ReadToEnd();
        return truncated ? $"[truncated to last {maxBytes / (1024 * 1024)} MB]\n{body}" : body;
    }

    internal static string ScrubTokens(string text)
    {
        if (string.IsNullOrEmpty(text))
            return "";
        return TokenSecretRegex.Replace(text, m =>
            m.Groups[1].Success
                ? $"{m.Groups[1].Value}[redacted]{m.Groups[2].Value}"
                : $"{m.Groups[3].Value}[redacted]");
    }

    private static string ResolveOutputDirectory(string? outputDir)
    {
        if (!string.IsNullOrWhiteSpace(outputDir))
            return outputDir;

        string downloads = Path.Combine(
            Environment.GetFolderPath(Environment.SpecialFolder.UserProfile),
            "Downloads");
        if (Directory.Exists(downloads))
            return downloads;

        string desktop = Environment.GetFolderPath(Environment.SpecialFolder.DesktopDirectory);
        return !string.IsNullOrWhiteSpace(desktop) ? desktop : ConfigStore.Dir;
    }

    private static string SanitizeSlug(string? raw, string fallback)
    {
        if (string.IsNullOrWhiteSpace(raw))
            return fallback;
        var sb = new StringBuilder(raw.Length);
        foreach (char c in raw.Trim())
        {
            if (char.IsLetterOrDigit(c) || c is '-' or '_')
                sb.Append(c);
        }
        return sb.Length > 0 ? sb.ToString()[..Math.Min(24, sb.Length)] : fallback;
    }

    private static void WriteTextEntry(ZipArchive zip, string entryName, string content)
    {
        ZipArchiveEntry entry = zip.CreateEntry(entryName, CompressionLevel.Optimal);
        using var writer = new StreamWriter(entry.Open(), new UTF8Encoding(false));
        writer.Write(content);
    }
}
