using System.IO;
using System.IO.Compression;
using System.Text;
using System.Text.Json;

namespace ScarlettLauncher.Services;

public sealed record SaveBackupEntry(
    string FilePath,
    string FileName,
    DateTime CreatedLocal,
    long SizeBytes,
    string Note);

internal sealed record BackupManifest(
    string RunnerId,
    string RunnerName,
    DateTimeOffset CreatedUtc,
    string Note);

/// <summary>
/// Creates, lists, restores, and deletes zip backups of <c>Larp\data\7952987A\{saves,storage}</c>
/// with anti zip-slip validation and automatic pre-restore safety snapshots.
/// </summary>
public static class SaveBackupService
{
    private const string TitleDataId = "7952987A";
    private const string ManifestEntryName = "_scarlett_backup.json";

    private static readonly JsonSerializerOptions JsonOptions = new()
    {
        WriteIndented = true,
        PropertyNameCaseInsensitive = true,
    };

    public static string BackupsDir(string runnerId)
    {
        string safeId = string.IsNullOrWhiteSpace(runnerId) ? "default" : runnerId.Trim();
        return Path.Combine(ConfigStore.Dir, "backups", safeId);
    }

    public static string TitleDataDir(RunnerProfile runner, AppConfig config) =>
        Path.Combine(LarpInstaller.RunnerRootDir(runner, config), "data", TitleDataId);

    public static SaveBackupEntry CreateBackup(RunnerProfile runner, AppConfig config, string? note = null)
    {
        string titleDir = TitleDataDir(runner, config);
        string savesDir = Path.Combine(titleDir, "saves");
        string storageDir = Path.Combine(titleDir, "storage");

        bool hasSaves = Directory.Exists(savesDir) && Directory.EnumerateFiles(savesDir, "*", SearchOption.AllDirectories).Any();
        bool hasStorage = Directory.Exists(storageDir) && Directory.EnumerateFiles(storageDir, "*", SearchOption.AllDirectories).Any();

        if (!hasSaves && !hasStorage)
            throw new InvalidOperationException("No se encontraron archivos en saves\\ ni storage\\ para respaldar.");

        string dir = BackupsDir(runner.Id);
        Directory.CreateDirectory(dir);

        string stamp = DateTime.Now.ToString("yyyyMMdd_HHmmss");
        string fileName = $"backup_{stamp}.zip";
        string zipPath = Path.Combine(dir, fileName);
        int suffix = 1;
        while (File.Exists(zipPath))
        {
            fileName = $"backup_{stamp}_{suffix++}.zip";
            zipPath = Path.Combine(dir, fileName);
        }

        string cleanNote = (note ?? string.Empty).Trim();
        var manifest = new BackupManifest(runner.Id, runner.Name, DateTimeOffset.UtcNow, cleanNote);

        string tmpPath = zipPath + ".tmp";
        try
        {
            using (FileStream fs = File.Create(tmpPath))
            using (var archive = new ZipArchive(fs, ZipArchiveMode.Create))
            {
                if (hasSaves) AddFolderToZip(archive, savesDir, "saves");
                if (hasStorage) AddFolderToZip(archive, storageDir, "storage");

                ZipArchiveEntry metaEntry = archive.CreateEntry(ManifestEntryName, CompressionLevel.Fastest);
                using var writer = new StreamWriter(metaEntry.Open(), new UTF8Encoding(false));
                writer.Write(JsonSerializer.Serialize(manifest, JsonOptions));
            }

            File.Move(tmpPath, zipPath, overwrite: true);
        }
        catch
        {
            try { if (File.Exists(tmpPath)) File.Delete(tmpPath); } catch { /* cleanup */ }
            throw;
        }

        var fi = new FileInfo(zipPath);
        return new SaveBackupEntry(zipPath, fi.Name, fi.LastWriteTime, fi.Length, cleanNote);
    }

    public static IReadOnlyList<SaveBackupEntry> ListBackups(RunnerProfile runner)
    {
        string dir = BackupsDir(runner.Id);
        if (!Directory.Exists(dir))
            return Array.Empty<SaveBackupEntry>();

        var result = new List<SaveBackupEntry>();
        foreach (string path in Directory.EnumerateFiles(dir, "*.zip", SearchOption.TopDirectoryOnly))
        {
            try
            {
                var fi = new FileInfo(path);
                string note = ReadNoteFromZip(path);
                result.Add(new SaveBackupEntry(path, fi.Name, fi.LastWriteTime, fi.Length, note));
            }
            catch
            {
                // Ignore unreadable partial zips.
            }
        }

        return result.OrderByDescending(b => b.CreatedLocal).ToList();
    }

    public static void RestoreBackup(string zipPath, RunnerProfile runner, AppConfig config)
    {
        if (!File.Exists(zipPath))
            throw new FileNotFoundException("No se encontró el archivo de copia de seguridad.", zipPath);

        string titleDir = Path.GetFullPath(TitleDataDir(runner, config));
        Directory.CreateDirectory(titleDir);

        string savesDir = Path.Combine(titleDir, "saves");
        string storageDir = Path.Combine(titleDir, "storage");
        bool hasExisting = (Directory.Exists(savesDir) && Directory.EnumerateFiles(savesDir, "*", SearchOption.AllDirectories).Any())
            || (Directory.Exists(storageDir) && Directory.EnumerateFiles(storageDir, "*", SearchOption.AllDirectories).Any());

        if (hasExisting)
            CreateBackup(runner, config, "Auto-backup pre-restore");

        string basePrefix = titleDir.TrimEnd(Path.DirectorySeparatorChar, Path.AltDirectorySeparatorChar)
            + Path.DirectorySeparatorChar;

        using ZipArchive archive = ZipFile.OpenRead(zipPath);
        foreach (ZipArchiveEntry entry in archive.Entries)
        {
            if (string.IsNullOrEmpty(entry.Name))
                continue;

            string norm = entry.FullName.Replace('\\', '/').TrimStart('/');
            if (norm.Equals(ManifestEntryName, StringComparison.OrdinalIgnoreCase))
                continue;

            if (!norm.StartsWith("saves/", StringComparison.OrdinalIgnoreCase)
                && !norm.StartsWith("storage/", StringComparison.OrdinalIgnoreCase))
            {
                continue;
            }

            string target = Path.GetFullPath(Path.Combine(titleDir, norm));
            if (!target.StartsWith(basePrefix, StringComparison.OrdinalIgnoreCase))
                throw new InvalidDataException($"Entrada insegura en zip bloqueada: {entry.FullName}");

            string? parent = Path.GetDirectoryName(target);
            if (!string.IsNullOrEmpty(parent))
                Directory.CreateDirectory(parent);

            entry.ExtractToFile(target, overwrite: true);
        }
    }

    public static void DeleteBackup(string zipPath)
    {
        if (File.Exists(zipPath))
            File.Delete(zipPath);
    }

    private static void AddFolderToZip(ZipArchive archive, string sourceDir, string prefix)
    {
        foreach (string file in Directory.EnumerateFiles(sourceDir, "*", SearchOption.AllDirectories))
        {
            string rel = Path.GetRelativePath(sourceDir, file).Replace('\\', '/');
            archive.CreateEntryFromFile(file, $"{prefix}/{rel}", CompressionLevel.Fastest);
        }
    }

    private static string ReadNoteFromZip(string zipPath)
    {
        using ZipArchive archive = ZipFile.OpenRead(zipPath);
        ZipArchiveEntry? entry = archive.GetEntry(ManifestEntryName);
        if (entry is null) return string.Empty;
        using var reader = new StreamReader(entry.Open(), Encoding.UTF8);
        BackupManifest? manifest = JsonSerializer.Deserialize<BackupManifest>(reader.ReadToEnd(), JsonOptions);
        return manifest?.Note ?? string.Empty;
    }
}
