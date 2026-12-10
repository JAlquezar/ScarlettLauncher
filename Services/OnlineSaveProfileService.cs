using System.IO;
using System.Text;

namespace ScarlettLauncher.Services;

public sealed record OnlineSavePrepResult(
    string DataDir,
    bool SeededFromTemplate,
    string? TemplateName);

/// <summary>
/// Manages isolated per-server LARP_DATA_DIR profiles (<c>Larp\data-online\&lt;server&gt;</c>)
/// seeded safely from a 100% completion backup zip without modifying Story Mode saves.
/// </summary>
public static class OnlineSaveProfileService
{
    private const string TitleDataId = "7952987A";
    private static readonly string[] CopiedIniFiles = ["settings.ini", "menu_style.ini", "controls.ini"];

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

        string backupsDir = SaveBackupService.BackupsDir(runner.Id);
        if (!Directory.Exists(backupsDir))
            return null;

        IReadOnlyList<SaveBackupEntry> all = SaveBackupService.ListBackups(runner);
        SaveBackupEntry? best = all.FirstOrDefault(b =>
            b.FileName.Contains("completed", StringComparison.OrdinalIgnoreCase)
            || b.FileName.Contains("100", StringComparison.OrdinalIgnoreCase)
            || b.Note.Contains("100%", StringComparison.OrdinalIgnoreCase)
            || b.Note.Contains("complet", StringComparison.OrdinalIgnoreCase));

        return best?.FilePath;
    }

    public static OnlineSavePrepResult PrepareIsolatedDataDir(
        RunnerProfile runner,
        AppConfig config,
        string? serverAddress,
        bool forceReseed = false)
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

        bool hasSaves = Directory.EnumerateFiles(savesDir, "*", SearchOption.AllDirectories).Any();
        if (hasSaves && !forceReseed)
            return new OnlineSavePrepResult(dataDir, false, null);

        string? templateZip = FindDefaultTemplateZip(runner, config);
        if (templateZip is null || !File.Exists(templateZip))
            return new OnlineSavePrepResult(dataDir, false, null);

        SaveBackupService.ExtractArchiveToTitleDir(templateZip, titleDir);
        return new OnlineSavePrepResult(dataDir, true, Path.GetFileName(templateZip));
    }
}
