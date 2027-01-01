using System.IO;
using System.IO.Compression;
using System.Text;
using System.Text.Json;
using System.Text.RegularExpressions;

namespace ScarlettLauncher.Services;

public sealed record PortVersionSnapshot(
    string FilePath,
    string FileName,
    string Tag,
    DateTime CreatedLocal,
    long SizeBytes,
    string Note);

internal sealed record PortVersionManifest(
    string RunnerId,
    string RunnerName,
    string Tag,
    DateTimeOffset CreatedUtc,
    string Note);

/// <summary>
/// Creates lightweight pre-update snapshots of compatibility runner binaries/configs (strictly excluding
/// <c>cache/</c>, <c>data/</c>, <c>data-online/</c>, <c>mods/</c>, <c>logs/</c>, and heavy runtime DLL folders)
/// and restores them cleanly with anti zip-slip checks for 1-click version rollback.
/// </summary>
public static class RunnerVersionService
{
    private const int MaxSnapshotsPerRunner = 8;
    private const long MaxSnapshotBytes = 2L * 1024 * 1024 * 1024;
    private const string ManifestEntryName = "_scarlett_version.json";

    private static readonly JsonSerializerOptions JsonOptions = new()
    {
        WriteIndented = true,
        PropertyNameCaseInsensitive = true,
    };

    private static readonly string[] ExcludedDirsOnSnapshot =
    [
        "cache", "data", "data-online", "mods", "logs",
        "D3D12", "dlss", "fsr", "streamline", "mfg", "xess", "dlss-int8", "ultrawide",
    ];

    private static readonly string[] PreservedDirsOnRollback =
    [
        "cache", "data", "data-online", "mods", "logs",
        "D3D12", "dlss", "fsr", "streamline", "mfg", "xess", "dlss-int8", "ultrawide",
    ];

    public static string SnapshotsDir(string runnerId)
    {
        string safeId = Regex.Replace(string.IsNullOrWhiteSpace(runnerId) ? "default" : runnerId.Trim(), @"[^a-zA-Z0-9_\-]+", "-");
        return Path.Combine(ConfigStore.Dir, "port-versions", safeId);
    }

    public static PortVersionSnapshot? CreateSnapshotBackup(RunnerProfile profile, AppConfig config, string? note = null)
    {
        if (!LarpInstaller.IsInstalled(profile, config))
            return null;

        string rootDir = Path.GetFullPath(LarpInstaller.RunnerRootDir(profile, config));
        if (!Directory.Exists(rootDir))
            return null;

        string? tag = LarpInstaller.InstalledTag(profile, config);
        if (string.IsNullOrWhiteSpace(tag))
            tag = "local";

        string safeTag = Regex.Replace(tag.Trim(), @"[^a-zA-Z0-9._\-]+", "_");
        string dir = SnapshotsDir(profile.Id);
        Directory.CreateDirectory(dir);

        string stamp = DateTime.Now.ToString("yyyyMMdd_HHmmss");
        string fileName = $"{safeTag}_{stamp}.zip";
        string zipPath = Path.Combine(dir, fileName);
        int suffix = 1;
        while (File.Exists(zipPath))
        {
            fileName = $"{safeTag}_{stamp}_{suffix++}.zip";
            zipPath = Path.Combine(dir, fileName);
        }

        string cleanNote = (note ?? string.Empty).Trim();
        var manifest = new PortVersionManifest(profile.Id, profile.Name, tag, DateTimeOffset.UtcNow, cleanNote);

        string tmpPath = zipPath + ".tmp";
        int packed = 0;
        try
        {
            using (FileStream fs = File.Create(tmpPath))
            using (var archive = new ZipArchive(fs, ZipArchiveMode.Create))
            {
                foreach (string filePath in Directory.EnumerateFiles(rootDir, "*", SearchOption.AllDirectories))
                {
                    string rel = Path.GetRelativePath(rootDir, filePath).Replace('\\', '/');
                    if (MatchesTopDir(rel, ExcludedDirsOnSnapshot))
                        continue;

                    try
                    {
                        archive.CreateEntryFromFile(filePath, rel, CompressionLevel.Optimal);
                        packed++;
                    }
                    catch
                    {
                        // Skip transiently locked auxiliary files without failing the backup.
                    }
                }

                if (packed == 0)
                    return null;

                ZipArchiveEntry metaEntry = archive.CreateEntry(ManifestEntryName, CompressionLevel.Fastest);
                using var writer = new StreamWriter(metaEntry.Open(), new UTF8Encoding(false));
                writer.Write(JsonSerializer.Serialize(manifest, JsonOptions));
            }

            File.Move(tmpPath, zipPath, overwrite: true);
            PruneOldSnapshots(dir);
        }
        catch
        {
            try { if (File.Exists(tmpPath)) File.Delete(tmpPath); } catch { /* cleanup */ }
            throw;
        }

        var fi = new FileInfo(zipPath);
        return new PortVersionSnapshot(zipPath, fi.Name, tag, fi.LastWriteTime, fi.Length, cleanNote);
    }

    public static IReadOnlyList<PortVersionSnapshot> ListSnapshots(RunnerProfile profile)
    {
        string dir = SnapshotsDir(profile.Id);
        if (!Directory.Exists(dir))
            return Array.Empty<PortVersionSnapshot>();

        var result = new List<PortVersionSnapshot>();
        foreach (string path in Directory.EnumerateFiles(dir, "*.zip", SearchOption.TopDirectoryOnly))
        {
            try
            {
                var fi = new FileInfo(path);
                PortVersionManifest? meta = ReadManifest(path);
                string tag = meta is { Tag.Length: > 0 } ? meta.Tag : InferTagFromFilename(fi.Name);
                result.Add(new PortVersionSnapshot(path, fi.Name, tag, fi.LastWriteTime, fi.Length, meta?.Note ?? ""));
            }
            catch
            {
                // Ignore corrupt/partial zips.
            }
        }

        return result.OrderByDescending(s => s.CreatedLocal).ToList();
    }

    public static string RollbackSnapshot(string zipPath, RunnerProfile profile, AppConfig config, IProgress<string> log)
    {
        if (!File.Exists(zipPath))
            throw new FileNotFoundException("No se encontró el snapshot de versión.", zipPath);
        PortFolders.EnsureOurs(profile, config);

        string rootDir = Path.GetFullPath(LarpInstaller.RunnerRootDir(profile, config));
        Directory.CreateDirectory(rootDir);
        string rootPrefix = rootDir.TrimEnd(Path.DirectorySeparatorChar, Path.AltDirectorySeparatorChar)
            + Path.DirectorySeparatorChar;

        PortVersionManifest? meta = ReadManifest(zipPath);
        string tag = meta is { Tag.Length: > 0 } ? meta.Tag : InferTagFromFilename(Path.GetFileName(zipPath));

        int written = 0, preserved = 0;
        using (ZipArchive archive = ZipFile.OpenRead(zipPath))
        {
            foreach (ZipArchiveEntry entry in archive.Entries)
            {
                if (string.IsNullOrEmpty(entry.Name))
                    continue;

                string rel = entry.FullName.Replace('\\', '/').TrimStart('/');
                if (string.IsNullOrWhiteSpace(rel) || rel.Equals(ManifestEntryName, StringComparison.OrdinalIgnoreCase))
                    continue;

                if (MatchesTopDir(rel, PreservedDirsOnRollback))
                {
                    preserved++;
                    continue;
                }

                string target = Path.GetFullPath(Path.Combine(rootDir, rel));
                if (!target.StartsWith(rootPrefix, StringComparison.OrdinalIgnoreCase))
                    throw new InvalidDataException($"Entrada insegura en snapshot bloqueada: {entry.FullName}");

                Directory.CreateDirectory(Path.GetDirectoryName(target)!);
                entry.ExtractToFile(target, overwrite: true);
                written++;
            }
        }

        LarpInstaller.WriteInstalledMetadata(rootDir, profile.Id, tag, Path.GetFileName(zipPath));
        log.Report($"[scarlett] rollback a {profile.Name} {tag} completado ({written} archivos restaurados, {preserved} preservados)");
        return tag;
    }

    public static void DeleteSnapshot(string zipPath)
    {
        if (File.Exists(zipPath))
            File.Delete(zipPath);
    }

    private static bool MatchesTopDir(string normalizedRelPath, string[] dirs)
    {
        foreach (string dir in dirs)
        {
            if (normalizedRelPath.Equals(dir, StringComparison.OrdinalIgnoreCase)
                || normalizedRelPath.StartsWith(dir + "/", StringComparison.OrdinalIgnoreCase))
            {
                return true;
            }
        }

        return false;
    }

    private static PortVersionManifest? ReadManifest(string zipPath)
    {
        using ZipArchive archive = ZipFile.OpenRead(zipPath);
        ZipArchiveEntry? entry = archive.GetEntry(ManifestEntryName);
        if (entry is null)
            return null;

        using var reader = new StreamReader(entry.Open(), Encoding.UTF8);
        return JsonSerializer.Deserialize<PortVersionManifest>(reader.ReadToEnd(), JsonOptions);
    }

    private static string InferTagFromFilename(string fileName)
    {
        Match m = Regex.Match(fileName, @"^(?<tag>.+?)_\d{8}_\d{6}");
        return m.Success ? m.Groups["tag"].Value : "snapshot";
    }

    private static void PruneOldSnapshots(string dir)
    {
        long kept = 0;
        int count = 0;
        foreach (FileInfo old in Directory.EnumerateFiles(dir, "*.zip", SearchOption.TopDirectoryOnly)
            .Select(p => new FileInfo(p))
            .OrderByDescending(fi => fi.LastWriteTimeUtc)
            .ToList())
        {
            // Some ports weigh half a gigabyte: the two newest copies always stay, the rest while they fit.
            kept += old.Length;
            if (++count <= 2 || (count <= MaxSnapshotsPerRunner && kept <= MaxSnapshotBytes)) continue;
            try { old.Delete(); } catch { /* best-effort cleanup */ }
        }
    }
}
