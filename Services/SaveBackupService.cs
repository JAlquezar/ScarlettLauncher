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
/// with support for nested community save archives, stale slot cleanup, anti zip-slip validation,
/// and automatic pre-restore safety snapshots.
/// </summary>
public static class SaveBackupService
{
    private const string TitleDataId = "7952987A";
    private const string DefaultSaveScope = "saves/0009000000000001/00000000-0000-0000-0000-00007952987a";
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

    public static int RestoreBackup(string zipPath, RunnerProfile runner, AppConfig config)
    {
        if (!File.Exists(zipPath))
            throw new FileNotFoundException("No se encontró el archivo de copia de seguridad.", zipPath);

        string titleDir = Path.GetFullPath(TitleDataDir(runner, config));
        Directory.CreateDirectory(titleDir);
        string savesDir = Path.Combine(titleDir, "saves");
        string storageDir = Path.Combine(titleDir, "storage");
        string saveScopeRel = DetectSaveScopeRelative(savesDir);
        string basePrefix = titleDir.TrimEnd(Path.DirectorySeparatorChar, Path.AltDirectorySeparatorChar)
            + Path.DirectorySeparatorChar;

        using ZipArchive archive = ZipFile.OpenRead(zipPath);
        var plan = new List<(ZipArchiveEntry Entry, string TargetPath, string? SlotDir)>();

        foreach (ZipArchiveEntry entry in archive.Entries)
        {
            if (string.IsNullOrEmpty(entry.Name))
                continue;

            if (!TryMapArchiveEntry(entry.FullName, saveScopeRel, out string mappedRel))
                continue;

            string target = Path.GetFullPath(Path.Combine(titleDir, mappedRel));
            if (!target.StartsWith(basePrefix, StringComparison.OrdinalIgnoreCase))
                throw new InvalidDataException($"Entrada insegura en zip bloqueada: {entry.FullName}");

            plan.Add((entry, target, FindSlotDirectory(titleDir, mappedRel)));
        }

        if (plan.Count == 0)
            throw new InvalidDataException("El archivo zip no contiene carpetas saves/, storage/ ni slots SARC válidos.");

        bool hasExisting = (Directory.Exists(savesDir) && Directory.EnumerateFiles(savesDir, "*", SearchOption.AllDirectories).Any())
            || (Directory.Exists(storageDir) && Directory.EnumerateFiles(storageDir, "*", SearchOption.AllDirectories).Any());

        if (hasExisting)
            CreateBackup(runner, config, "Auto-backup pre-restore");

        return ApplyPlanToTitleDir(plan);
    }

    public static int ExtractArchiveToTitleDir(string zipPath, string titleDir)
    {
        if (!File.Exists(zipPath))
            throw new FileNotFoundException("No se encontró el archivo zip de partida.", zipPath);

        string fullTitle = Path.GetFullPath(titleDir);
        Directory.CreateDirectory(fullTitle);
        string savesDir = Path.Combine(fullTitle, "saves");
        string saveScopeRel = DetectSaveScopeRelative(savesDir);
        string basePrefix = fullTitle.TrimEnd(Path.DirectorySeparatorChar, Path.AltDirectorySeparatorChar)
            + Path.DirectorySeparatorChar;

        using ZipArchive archive = ZipFile.OpenRead(zipPath);
        var plan = new List<(ZipArchiveEntry Entry, string TargetPath, string? SlotDir)>();

        foreach (ZipArchiveEntry entry in archive.Entries)
        {
            if (string.IsNullOrEmpty(entry.Name))
                continue;

            if (!TryMapArchiveEntry(entry.FullName, saveScopeRel, out string mappedRel))
                continue;

            string target = Path.GetFullPath(Path.Combine(fullTitle, mappedRel));
            if (!target.StartsWith(basePrefix, StringComparison.OrdinalIgnoreCase))
                throw new InvalidDataException($"Entrada insegura en zip bloqueada: {entry.FullName}");

            plan.Add((entry, target, FindSlotDirectory(fullTitle, mappedRel)));
        }

        if (plan.Count == 0)
            throw new InvalidDataException("El archivo zip no contiene carpetas saves/, storage/ ni slots SARC válidos.");

        return ApplyPlanToTitleDir(plan);
    }

    private static int ApplyPlanToTitleDir(List<(ZipArchiveEntry Entry, string TargetPath, string? SlotDir)> plan)
    {
        foreach (string slotDir in plan.Select(p => p.SlotDir).OfType<string>().Distinct(StringComparer.OrdinalIgnoreCase))
        {
            if (Directory.Exists(slotDir))
                Directory.Delete(slotDir, recursive: true);
        }

        foreach ((ZipArchiveEntry entry, string target, _) in plan)
        {
            string? parent = Path.GetDirectoryName(target);
            if (!string.IsNullOrEmpty(parent))
                Directory.CreateDirectory(parent);
            entry.ExtractToFile(target, overwrite: true);
        }

        return plan.Count;
    }

    public static void DeleteBackup(string zipPath)
    {
        if (File.Exists(zipPath))
            File.Delete(zipPath);
    }

    private static string DetectSaveScopeRelative(string savesDir)
    {
        try
        {
            if (Directory.Exists(savesDir))
            {
                string? accountDir = Directory.EnumerateDirectories(savesDir).FirstOrDefault();
                if (accountDir is not null)
                {
                    string? guidDir = Directory.EnumerateDirectories(accountDir).FirstOrDefault();
                    if (guidDir is not null)
                        return $"saves/{Path.GetFileName(accountDir)}/{Path.GetFileName(guidDir)}";
                }
            }
        }
        catch { /* fall back to standard scope */ }
        return DefaultSaveScope;
    }

    private static bool TryMapArchiveEntry(string fullName, string saveScopeRel, out string mappedRel)
    {
        mappedRel = string.Empty;
        string norm = fullName.Replace('\\', '/').TrimStart('/');
        if (string.IsNullOrWhiteSpace(norm) || norm.Equals(ManifestEntryName, StringComparison.OrdinalIgnoreCase))
            return false;

        string[] parts = norm.Split('/', StringSplitOptions.RemoveEmptyEntries);
        for (int i = 0; i < parts.Length - 1; i++)
        {
            if (parts[i].Equals("saves", StringComparison.OrdinalIgnoreCase)
                || parts[i].Equals("storage", StringComparison.OrdinalIgnoreCase))
            {
                mappedRel = string.Join('/', parts[i..]);
                return true;
            }

            if (parts[i].StartsWith("0009", StringComparison.OrdinalIgnoreCase))
            {
                mappedRel = "saves/" + string.Join('/', parts[i..]);
                return true;
            }

            if (IsSaveSlotSegment(parts[i]))
            {
                mappedRel = $"{saveScopeRel}/{string.Join('/', parts[i..])}";
                return true;
            }
        }

        return false;
    }

    private static bool IsSaveSlotSegment(string seg) =>
        seg.StartsWith("SARC", StringComparison.OrdinalIgnoreCase)
        || seg.StartsWith("Player~", StringComparison.OrdinalIgnoreCase)
        || seg.StartsWith("SettingsProfileSettings~", StringComparison.OrdinalIgnoreCase);

    private static string? FindSlotDirectory(string titleDir, string mappedRel)
    {
        string[] parts = mappedRel.Split('/', StringSplitOptions.RemoveEmptyEntries);
        for (int i = 0; i < parts.Length - 1; i++)
        {
            if (IsSaveSlotSegment(parts[i]))
                return Path.GetFullPath(Path.Combine(titleDir, string.Join(Path.DirectorySeparatorChar, parts[..(i + 1)])));
        }
        return null;
    }

    private static void AddFolderToZip(ZipArchive archive, string sourceDir, string prefix)
    {
        foreach (string file in Directory.EnumerateFiles(sourceDir, "*", SearchOption.AllDirectories))
        {
            string rel = Path.GetRelativePath(sourceDir, file).Replace('\\', '/');
            archive.CreateEntryFromFile(file, $"{prefix}/{rel}", CompressionLevel.Fastest);
        }
    }

    public static int TransferSavesBetweenPorts(
        RunnerProfile source,
        RunnerProfile target,
        AppConfig config,
        bool move = false)
    {
        if (string.Equals(source.Id, target.Id, StringComparison.OrdinalIgnoreCase))
            throw new InvalidOperationException("El port de origen y el de destino no pueden ser el mismo.");

        SaveBackupEntry snapshot = CreateBackup(source, config, $"Transfer -> {target.Name}");
        int restored = RestoreBackup(snapshot.FilePath, target, config);

        if (move)
        {
            string srcTitleDir = TitleDataDir(source, config);
            foreach (string sub in new[] { "saves", "storage" })
            {
                string dir = Path.Combine(srcTitleDir, sub);
                if (Directory.Exists(dir))
                    Directory.Delete(dir, recursive: true);
            }
        }

        return restored;
    }

    public static SaveBackupEntry? TryCreateAutoLaunchBackup(
        RunnerProfile runner,
        AppConfig config,
        TimeSpan minInterval)
    {
        try
        {
            string titleDir = TitleDataDir(runner, config);
            string savesDir = Path.Combine(titleDir, "saves");
            string storageDir = Path.Combine(titleDir, "storage");
            bool hasFiles = (Directory.Exists(savesDir) && Directory.EnumerateFiles(savesDir, "*", SearchOption.AllDirectories).Any())
                || (Directory.Exists(storageDir) && Directory.EnumerateFiles(storageDir, "*", SearchOption.AllDirectories).Any());
            if (!hasFiles)
                return null;

            SaveBackupEntry? latest = ListBackups(runner).FirstOrDefault();
            if (latest is not null && (DateTime.Now - latest.CreatedLocal) < minInterval)
                return null;

            return CreateBackup(runner, config, "Auto-backup launch");
        }
        catch
        {
            return null;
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
