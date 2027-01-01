using System.Diagnostics;
using System.IO;
using System.IO.Compression;
using System.Text.RegularExpressions;

namespace ScarlettLauncher.Services;

/// <summary>
/// Manages mod installation, SHA-256 verification, local import, manifest-backed enable/disable
/// stashing, and clean uninstallation inside the active runner's root directory.
/// </summary>
public static class ModManager
{
    public static string ModsFolder(string runnerRoot) => Path.Combine(runnerRoot, "mods");

    public static IReadOnlyList<InstalledModRecord> LoadAllMods(RunnerProfile runner, AppConfig config)
    {
        string runnerRoot = PortFolders.ModsRoot(runner, config);
        if (!Directory.Exists(runnerRoot))
            return Array.Empty<InstalledModRecord>();

        ModManifestDocument doc = ModManifestStore.Load(runnerRoot);
        var tracked = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        foreach (var mod in doc.Mods)
            foreach (string file in mod.Files)
                tracked.Add(file.Replace('/', '\\'));

        var list = new List<InstalledModRecord>(doc.Mods);
        ModManifestStore.ScanLooseMods(ModsFolder(runnerRoot), runnerRoot, tracked, list, [".dll", ".asi"], "mods-dir", "Mod local");

        string binDir = ResolveBinDir(runner, config, runnerRoot);
        ModManifestStore.ScanLooseMods(Path.Combine(binDir, "scripts"), runnerRoot, tracked, list, [".luau", ".lua"], "vise-scripts", "Script Luau");
        return list;
    }

    public static Task<ReleaseInfo?> CheckLatestReleaseAsync(ModCatalogEntry entry, CancellationToken ct)
    {
        if (!entry.HasGitHubRepo)
            return Task.FromResult<ReleaseInfo?>(null);

        return GitHubReleases.GetLatestReleaseAsync(
            entry.RepoOwner, entry.RepoName, tagFilter: null, entry.IncludePrereleases, ct);
    }

    public static async Task<ReleaseInfo> InstallFromCatalogAsync(
        ModCatalogEntry entry,
        RunnerProfile runner,
        AppConfig config,
        IProgress<string> log,
        IProgress<double> progress,
        CancellationToken ct)
    {
        log.Report($"[scarlett] consultando release de {entry.Name} ({entry.RepoSlug})");
        ReleaseInfo release = await CheckLatestReleaseAsync(entry, ct)
            ?? throw new InvalidOperationException($"No se encontró ninguna release para {entry.RepoSlug}.");

        var zips = release.Assets.Where(a => a.Name.EndsWith(".zip", StringComparison.OrdinalIgnoreCase)).ToList();
        ReleaseAsset? asset = string.IsNullOrWhiteSpace(entry.AssetPattern)
            ? zips.FirstOrDefault()
            : zips.FirstOrDefault(a => a.Name.Contains(entry.AssetPattern, StringComparison.OrdinalIgnoreCase))
              ?? zips.FirstOrDefault();

        if (asset is null)
            throw new InvalidOperationException($"La release {release.Tag} no tiene archivo .zip compatible.");

        string tempZip = Path.Combine(Path.GetTempPath(), $"scarlett-mod-{Guid.NewGuid():N}.zip");
        try
        {
            log.Report($"[scarlett] descargando {asset.Name} ({asset.Size / 1048576.0:F1} MB)");
            await GitHubReleases.DownloadAsync(asset, tempZip, progress, ct);
            await RunnerArchive.VerifyIntegrityAsync(asset, release.Assets, tempZip, log, ct);
            InstallCatalogZip(entry, release.Tag, tempZip, runner, config, log);
            return release;
        }
        finally
        {
            TryDeleteFile(tempZip);
        }
    }

    public static InstalledModRecord InstallCatalogZip(
        ModCatalogEntry entry,
        string versionTag,
        string zipPath,
        RunnerProfile runner,
        AppConfig config,
        IProgress<string> log)
    {
        string runnerRoot = PortFolders.ModsRoot(runner, config);
        string targetBase = ResolveTargetDir(entry.InstallTarget, runner, config, runnerRoot);
        Directory.CreateDirectory(targetBase);

        TryDeleteDir(ModManifestStore.DisabledDir(runnerRoot, entry.Id));

        var trackedFiles = new List<string>();
        int written = 0, preserved = 0;

        using (var archive = ZipFile.OpenRead(zipPath))
        {
            string stripPrefix = DetectSingleTopDirectory(archive);
            string baseFull = Path.GetFullPath(targetBase);

            foreach (var entryItem in archive.Entries)
            {
                string rel = entryItem.FullName.Replace('\\', '/');
                if (!string.IsNullOrEmpty(stripPrefix) && rel.StartsWith(stripPrefix, StringComparison.OrdinalIgnoreCase))
                    rel = rel[stripPrefix.Length..];

                if (string.IsNullOrWhiteSpace(rel) || string.IsNullOrEmpty(entryItem.Name))
                    continue;

                if (MatchesAnyPattern(entryItem.Name, entry.ExcludePatterns))
                    continue;

                rel = ApplyRename(rel, entry.FileRenames);
                string destPath = Path.GetFullPath(Path.Combine(baseFull, rel));
                if (!destPath.StartsWith(baseFull, StringComparison.OrdinalIgnoreCase))
                    throw new InvalidDataException($"Zip entry escapes target folder: {entryItem.FullName}");

                trackedFiles.Add(Path.GetRelativePath(Path.GetFullPath(runnerRoot), destPath));

                if (MatchesPreserved(rel, entry.PreservePaths) && File.Exists(destPath))
                {
                    preserved++;
                    continue;
                }

                Directory.CreateDirectory(Path.GetDirectoryName(destPath)!);
                entryItem.ExtractToFile(destPath, overwrite: true);
                written++;
            }
        }

        var record = new InstalledModRecord
        {
            Id = entry.Id,
            Name = entry.Name,
            Version = versionTag,
            Category = entry.Category,
            Source = "catalog",
            RepoOwner = entry.RepoOwner,
            RepoName = entry.RepoName,
            InstallTarget = entry.InstallTarget,
            HotkeyHint = entry.HotkeyHint,
            Enabled = true,
            InstalledAtUtc = DateTimeOffset.UtcNow,
            Files = trackedFiles.Distinct(StringComparer.OrdinalIgnoreCase).ToList(),
        };

        ModManifestStore.Upsert(runnerRoot, record);
        log.Report($"[scarlett] mod {entry.Name} {versionTag}: {written} escritos, {preserved} conservados");
        return record;
    }

    public static InstalledModRecord ImportLocalMod(
        string sourcePath,
        RunnerProfile runner,
        AppConfig config,
        IProgress<string> log)
    {
        if (!File.Exists(sourcePath))
            throw new FileNotFoundException("No se encontró el archivo seleccionado.", sourcePath);

        string runnerRoot = PortFolders.ModsRoot(runner, config);
        string ext = Path.GetExtension(sourcePath).ToLowerInvariant();
        string baseName = Path.GetFileNameWithoutExtension(sourcePath);
        string modId = "local-" + Regex.Replace(baseName.ToLowerInvariant(), @"[^a-z0-9\-]+", "-").Trim('-');
        if (modId == "local-") modId = $"local-{Guid.NewGuid():N}"[..14];

        var tracked = new List<string>();
        string targetKind = "mods-dir";

        if (ext is ".dll" or ".asi")
        {
            string modsDir = ModsFolder(runnerRoot);
            Directory.CreateDirectory(modsDir);
            string dest = Path.Combine(modsDir, Path.GetFileName(sourcePath));
            File.Copy(sourcePath, dest, overwrite: true);
            tracked.Add(Path.GetRelativePath(runnerRoot, dest));
        }
        else if (ext is ".luau" or ".lua")
        {
            targetKind = "vise-scripts";
            string scriptsDir = Path.Combine(ResolveBinDir(runner, config, runnerRoot), "scripts");
            Directory.CreateDirectory(scriptsDir);
            string dest = Path.Combine(scriptsDir, Path.GetFileName(sourcePath));
            File.Copy(sourcePath, dest, overwrite: true);
            tracked.Add(Path.GetRelativePath(runnerRoot, dest));
        }
        else if (ext == ".zip")
        {
            ExtractLocalZip(sourcePath, runnerRoot, tracked);
        }
        else
        {
            throw new NotSupportedException($"Formato no soportado ({ext}). Usa .zip, .dll, .asi o .luau.");
        }

        var record = new InstalledModRecord
        {
            Id = modId,
            Name = baseName,
            Version = "local",
            Category = ext is ".luau" or ".lua" ? "Script Luau" : "Mod local",
            Source = "local",
            InstallTarget = targetKind,
            Enabled = true,
            InstalledAtUtc = DateTimeOffset.UtcNow,
            Files = tracked,
        };

        ModManifestStore.Upsert(runnerRoot, record);
        log.Report($"[scarlett] mod local importado: {record.Name} ({record.Files.Count} archivo(s))");
        return record;
    }

    public static void SetModEnabled(string modId, bool enable, RunnerProfile runner, AppConfig config)
    {
        string runnerRoot = PortFolders.ModsRoot(runner, config);
        ModManifestDocument doc = ModManifestStore.Load(runnerRoot);
        InstalledModRecord? record = doc.Mods.FirstOrDefault(m => m.Id.Equals(modId, StringComparison.OrdinalIgnoreCase));

        if (record is null)
        {
            record = LoadAllMods(runner, config).FirstOrDefault(m => m.Id.Equals(modId, StringComparison.OrdinalIgnoreCase));
            if (record is null)
                throw new InvalidOperationException($"Mod no encontrado: {modId}");
            doc.Mods.Add(record);
        }

        string stashRoot = ModManifestStore.DisabledDir(runnerRoot, record.Id);
        if (!enable && record.Enabled)
        {
            MoveTrackedFiles(record.Files, runnerRoot, stashRoot);
            record.Enabled = false;
        }
        else if (enable && !record.Enabled)
        {
            MoveTrackedFiles(record.Files, stashRoot, runnerRoot);
            TryDeleteDir(stashRoot);
            record.Enabled = true;
        }

        ModManifestStore.Save(runnerRoot, doc);
    }

    public static void UninstallMod(string modId, RunnerProfile runner, AppConfig config)
    {
        string runnerRoot = PortFolders.ModsRoot(runner, config);
        ModManifestDocument doc = ModManifestStore.Load(runnerRoot);
        InstalledModRecord? record = doc.Mods.FirstOrDefault(m => m.Id.Equals(modId, StringComparison.OrdinalIgnoreCase))
            ?? LoadAllMods(runner, config).FirstOrDefault(m => m.Id.Equals(modId, StringComparison.OrdinalIgnoreCase));

        if (record is null)
            return;

        string stashRoot = ModManifestStore.DisabledDir(runnerRoot, record.Id);
        foreach (string rel in record.Files)
        {
            TryDeleteFile(Path.Combine(runnerRoot, rel));
            TryDeleteFile(Path.Combine(stashRoot, rel));
        }

        TryDeleteDir(stashRoot);
        doc.Mods.RemoveAll(m => m.Id.Equals(modId, StringComparison.OrdinalIgnoreCase));
        ModManifestStore.Save(runnerRoot, doc);
    }

    private static void ExtractLocalZip(string zipPath, string runnerRoot, List<string> tracked)
    {
        string modsDir = ModsFolder(runnerRoot);
        Directory.CreateDirectory(modsDir);
        string baseFull = Path.GetFullPath(modsDir);
        using var archive = ZipFile.OpenRead(zipPath);
        string strip = DetectSingleTopDirectory(archive);
        foreach (var item in archive.Entries)
        {
            string rel = item.FullName.Replace('\\', '/');
            if (!string.IsNullOrEmpty(strip) && rel.StartsWith(strip, StringComparison.OrdinalIgnoreCase))
                rel = rel[strip.Length..];
            if (string.IsNullOrWhiteSpace(rel) || string.IsNullOrEmpty(item.Name))
                continue;

            string dest = Path.GetFullPath(Path.Combine(baseFull, rel));
            if (!dest.StartsWith(baseFull, StringComparison.OrdinalIgnoreCase))
                throw new InvalidDataException($"Zip entry escapes mods folder: {item.FullName}");

            Directory.CreateDirectory(Path.GetDirectoryName(dest)!);
            item.ExtractToFile(dest, overwrite: true);
            tracked.Add(Path.GetRelativePath(runnerRoot, dest));
        }
    }

    private static void MoveTrackedFiles(IEnumerable<string> relFiles, string fromRoot, string toRoot)
    {
        foreach (string rel in relFiles)
        {
            string src = Path.Combine(fromRoot, rel);
            if (!File.Exists(src)) continue;
            string dst = Path.Combine(toRoot, rel);
            Directory.CreateDirectory(Path.GetDirectoryName(dst)!);
            File.Move(src, dst, overwrite: true);
        }
    }

    private static string ResolveBinDir(RunnerProfile runner, AppConfig config, string runnerRoot)
    {
        string exe = LarpInstaller.ExePath(runner, config);
        string? dir = string.IsNullOrEmpty(exe) ? null : Path.GetDirectoryName(exe);
        return string.IsNullOrEmpty(dir) ? Path.Combine(runnerRoot, "bin") : dir;
    }

    private static string ResolveTargetDir(string installTarget, RunnerProfile runner, AppConfig config, string runnerRoot)
    {
        string dir = installTarget.ToLowerInvariant() switch
        {
            "runner-bin" => ResolveBinDir(runner, config, runnerRoot),
            "vise-plugins" => Path.Combine(ResolveBinDir(runner, config, runnerRoot), "plugins"),
            "vise-scripts" => Path.Combine(ResolveBinDir(runner, config, runnerRoot), "scripts"),
            _ => ModsFolder(runnerRoot),
        };
        // The list of what was installed is kept by its path from that folder: what goes elsewhere could not be taken away later.
        string path = Path.GetRelativePath(runnerRoot, dir);
        return Path.IsPathRooted(path) || path.StartsWith("..", StringComparison.Ordinal) ? throw new NotSupportedException(I18n.F("str.ports.err_mod_elsewhere_fmt", runner.Name)) : dir;
    }

    private static bool MatchesAnyPattern(string fileName, List<string> patterns) =>
        patterns.Any(p => !string.IsNullOrWhiteSpace(p) && fileName.Equals(p.Trim(), StringComparison.OrdinalIgnoreCase));

    private static string ApplyRename(string rel, Dictionary<string, string> renames)
    {
        if (renames.TryGetValue(rel, out string? exact)) return exact;
        string fileName = Path.GetFileName(rel);
        if (renames.TryGetValue(fileName, out string? renamed))
        {
            string? dir = Path.GetDirectoryName(rel)?.Replace('\\', '/');
            return string.IsNullOrEmpty(dir) ? renamed : $"{dir}/{renamed}";
        }
        return rel;
    }

    private static bool MatchesPreserved(string rel, List<string> preservePaths)
    {
        string norm = rel.Replace('\\', '/');
        foreach (string p in preservePaths)
        {
            string clean = p.Replace('\\', '/').Trim('/');
            if (clean.Length > 0 && (norm.Equals(clean, StringComparison.OrdinalIgnoreCase)
                || norm.StartsWith(clean + "/", StringComparison.OrdinalIgnoreCase)))
                return true;
        }
        return false;
    }

    private static string DetectSingleTopDirectory(ZipArchive archive)
    {
        string? top = null;
        foreach (var entry in archive.Entries)
        {
            string normalized = entry.FullName.Replace('\\', '/');
            int slash = normalized.IndexOf('/');
            if (slash <= 0) return string.Empty;
            string candidate = normalized[..(slash + 1)];
            if (top is null) top = candidate;
            else if (!top.Equals(candidate, StringComparison.OrdinalIgnoreCase)) return string.Empty;
        }
        return top ?? string.Empty;
    }

    private static void TryDeleteFile(string path)
    {
        try { if (File.Exists(path)) File.Delete(path); }
        catch (Exception ex) { Debug.WriteLine($"[scarlett] delete skipped ({path}): {ex.Message}"); }
    }

    private static void TryDeleteDir(string path)
    {
        try { if (Directory.Exists(path)) Directory.Delete(path, recursive: true); }
        catch (Exception ex) { Debug.WriteLine($"[scarlett] rmdir skipped ({path}): {ex.Message}"); }
    }
}
