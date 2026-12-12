using System.IO;
using System.Text;
using System.Text.Json;

namespace ScarlettLauncher.Services;

public sealed record OnlineSavePrepResult(
    string DataDir,
    bool SeededFromTemplate,
    string? TemplateName,
    string SourceKind = "none",
    bool MissingTemplateWarning = false);

internal sealed record OnlineSaveMarker(
    string TemplateSha256,
    string TemplateName,
    string SourceKind,
    DateTimeOffset SeededUtc);

/// <summary>
/// Manages isolated per-server LARP_DATA_DIR profiles (<c>Larp\data-online\&lt;server&gt;</c>)
/// seeded safely from a 100% completion template zip without modifying Story Mode saves.
/// </summary>
public static class OnlineSaveProfileService
{
    private const string TitleDataId = "7952987A";
    private const string MarkerFileName = ".scarlett_save_template.json";
    private static readonly string[] CopiedIniFiles = ["settings.ini", "menu_style.ini", "controls.ini"];
    private static readonly JsonSerializerOptions JsonOptions = new()
    {
        PropertyNameCaseInsensitive = true,
        WriteIndented = true,
    };

    public static string SanitizeServerKey(string? serverAddress)
    {
        string raw = (serverAddress ?? "default").Trim().ToLowerInvariant();
        if (raw.StartsWith("http://", StringComparison.Ordinal)) raw = raw[7..];
        else if (raw.StartsWith("https://", StringComparison.Ordinal)) raw = raw[8..];
        raw = raw.TrimEnd('/');

        var sb = new StringBuilder(raw.Length);
        foreach (char c in raw)
        {
            if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_')
                sb.Append(c);
            else if (c == ':' || c == '.' || c == '/')
                sb.Append('_');
        }
        string key = sb.ToString().Trim('_');
        return string.IsNullOrWhiteSpace(key) ? "default" : key;
    }

    public static string IsolatedDataDir(RunnerProfile runner, AppConfig config, string? serverAddress) =>
        Path.Combine(
            LarpInstaller.RunnerRootDir(runner, config),
            "data-online",
            SanitizeServerKey(serverAddress));

    public static string? FindDefaultTemplateZip(RunnerProfile runner, AppConfig config)
    {
        if (!string.IsNullOrWhiteSpace(config.OnlineSaveTemplateZip)
            && File.Exists(config.OnlineSaveTemplateZip))
        {
            return config.OnlineSaveTemplateZip;
        }

        IReadOnlyList<SaveBackupEntry> runnerBackups = SaveBackupService.ListBackups(runner);
        SaveBackupEntry? best = runnerBackups.FirstOrDefault(IsCompletionBackup);
        if (best is not null)
            return best.FilePath;

        string rootBackupsDir = Path.Combine(ConfigStore.Dir, "backups");
        if (!Directory.Exists(rootBackupsDir))
            return null;

        foreach (string subDir in Directory.EnumerateDirectories(rootBackupsDir))
        {
            string portId = Path.GetFileName(subDir);
            IReadOnlyList<SaveBackupEntry> entries = SaveBackupService.ListBackups(new RunnerProfile { Id = portId });
            SaveBackupEntry? match = entries.FirstOrDefault(IsCompletionBackup);
            if (match is not null)
                return match.FilePath;

            string? zipMatch = Directory.EnumerateFiles(subDir, "*.zip")
                .OrderByDescending(File.GetLastWriteTimeUtc)
                .FirstOrDefault(p => IsCompletionName(Path.GetFileName(p)));
            if (zipMatch is not null)
                return zipMatch;
        }

        return null;
    }

    public static OnlineSavePrepResult PrepareIsolatedDataDir(
        RunnerProfile runner,
        AppConfig config,
        string? serverAddress,
        bool forceReseed = false,
        string? explicitTemplateZip = null,
        string? explicitTemplateSha256 = null,
        string templateSource = "local")
    {
        string dataDir = IsolatedDataDir(runner, config, serverAddress);
        string titleDir = Path.Combine(dataDir, TitleDataId);
        string savesDir = Path.Combine(titleDir, "saves");
        string storageDir = Path.Combine(titleDir, "storage");
        Directory.CreateDirectory(savesDir);
        Directory.CreateDirectory(storageDir);

        string storyTitleDir = SaveBackupService.TitleDataDir(runner, config);
        foreach (string iniName in CopiedIniFiles)
        {
            string srcIni = Path.Combine(storyTitleDir, iniName);
            string dstIni = Path.Combine(titleDir, iniName);
            if (File.Exists(srcIni) && !File.Exists(dstIni))
                File.Copy(srcIni, dstIni, overwrite: false);
        }

        string? templateZip = !string.IsNullOrWhiteSpace(explicitTemplateZip) && File.Exists(explicitTemplateZip)
            ? explicitTemplateZip
            : FindDefaultTemplateZip(runner, config);

        bool hasSaves = Directory.EnumerateFiles(savesDir, "*", SearchOption.AllDirectories).Any();
        if (templateZip is null || !File.Exists(templateZip))
            return new OnlineSavePrepResult(dataDir, false, null, "none", MissingTemplateWarning: !hasSaves);

        string targetSha = !string.IsNullOrWhiteSpace(explicitTemplateSha256)
            ? explicitTemplateSha256.Trim().ToLowerInvariant()
            : OnlineAssetSyncService.ComputeSha256(templateZip);

        string markerPath = Path.Combine(dataDir, MarkerFileName);
        OnlineSaveMarker? marker = TryReadMarker(markerPath);

        bool reseedNeeded = forceReseed
            || config.AlwaysFreshOnlineSave
            || !hasSaves
            || marker is null
            || !string.Equals(marker.TemplateSha256, targetSha, StringComparison.OrdinalIgnoreCase);

        if (!reseedNeeded)
            return new OnlineSavePrepResult(dataDir, false, marker?.TemplateName ?? Path.GetFileName(templateZip), marker?.SourceKind ?? templateSource, false);

        // Wipe ONLY the isolated online saves\ folder (never Story Mode data\) before seeding cleanly.
        if (Directory.Exists(savesDir))
        {
            Directory.Delete(savesDir, recursive: true);
            Directory.CreateDirectory(savesDir);
        }

        SaveBackupService.ExtractArchiveToTitleDir(templateZip, titleDir);
        string tplName = Path.GetFileName(templateZip);
        var nextMarker = new OnlineSaveMarker(targetSha, tplName, templateSource, DateTimeOffset.UtcNow);
        File.WriteAllText(markerPath, JsonSerializer.Serialize(nextMarker, JsonOptions));

        return new OnlineSavePrepResult(dataDir, true, tplName, templateSource, false);
    }

    public static void ResetIsolatedOnlineSave(RunnerProfile runner, AppConfig config, string? serverAddress)
    {
        string dataDir = IsolatedDataDir(runner, config, serverAddress);
        string savesDir = Path.Combine(dataDir, TitleDataId, "saves");
        string markerPath = Path.Combine(dataDir, MarkerFileName);
        if (Directory.Exists(savesDir))
        {
            Directory.Delete(savesDir, recursive: true);
            Directory.CreateDirectory(savesDir);
        }
        if (File.Exists(markerPath))
            File.Delete(markerPath);
    }

    private static bool IsCompletionBackup(SaveBackupEntry entry) =>
        IsCompletionName(entry.FileName)
        || entry.Note.Contains("100%", StringComparison.OrdinalIgnoreCase)
        || entry.Note.Contains("complet", StringComparison.OrdinalIgnoreCase);

    private static bool IsCompletionName(string name) =>
        name.Contains("completed", StringComparison.OrdinalIgnoreCase)
        || name.Contains("100", StringComparison.OrdinalIgnoreCase)
        || name.Contains("complet", StringComparison.OrdinalIgnoreCase);

    private static OnlineSaveMarker? TryReadMarker(string markerPath)
    {
        try
        {
            return File.Exists(markerPath)
                ? JsonSerializer.Deserialize<OnlineSaveMarker>(File.ReadAllText(markerPath), JsonOptions)
                : null;
        }
        catch { return null; }
    }
}
