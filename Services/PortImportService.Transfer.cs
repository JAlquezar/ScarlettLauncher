using System.IO;

namespace ScarlettLauncher.Services;

public static partial class PortImportService
{
    public static async Task<PortImportResult> ImportAsync(
        PortImportOptions options,
        AppConfig config,
        IProgress<PortImportProgress> progress,
        IProgress<string> log,
        CancellationToken ct)
    {
        PortImportResult result = await Task.Run(() => ImportCore(options, config, progress, log, ct), ct);
        // From now on it is the one of Scarlett, and not the one that was used where it was.
        config.PortPlaces.Remove(options.TargetProfile.Id);
        return result;
    }

    private static PortImportResult ImportCore(
        PortImportOptions options,
        AppConfig config,
        IProgress<PortImportProgress> progress,
        IProgress<string> log,
        CancellationToken ct)
    {
        PortImportInspection src = options.Source;
        string targetRoot = Path.GetFullPath(PortFolders.Own(options.TargetProfile, config));
        if (targetRoot.Equals(Path.GetFullPath(src.SourceFolder), StringComparison.OrdinalIgnoreCase)
            || (!string.IsNullOrEmpty(src.CompanionBinDir)
                && targetRoot.Equals(Path.GetFullPath(src.CompanionBinDir), StringComparison.OrdinalIgnoreCase)))
        {
            throw new InvalidOperationException("La carpeta origen y la carpeta destino del port son exactamente la misma.");
        }

        string? safetyBackupZip = null;
        if (options.IncludeSaves)
        {
            try
            {
                safetyBackupZip = SaveBackupService.CreateBackup(options.TargetProfile, config, "Auto-backup pre-import").FilePath;
                log.Report($"[import] backup de seguridad creado: {safetyBackupZip}");
            }
            catch { /* Target has no existing saves yet */ }
        }

        Directory.CreateDirectory(targetRoot);
        string programDir = Path.GetDirectoryName(options.TargetProfile.ExeRelativePath) ?? "";
        string targetRuntimeDir = Path.Combine(targetRoot, programDir);

        var ops = new List<(string Src, string Dst, bool MoveFile)>();
        var createdDirs = new HashSet<string>(StringComparer.OrdinalIgnoreCase);

        if (options.IncludeBinaries)
            QueueBinaries(options.TargetProfile, src.CompanionBinDir ?? src.SourceFolder, targetRoot, targetRuntimeDir, options.MoveInsteadOfCopy, ops);
        if (options.IncludeRuntimes)
            QueueRuntimes(src.CompanionBinDir ?? src.SourceFolder, targetRoot, targetRuntimeDir, options.MoveInsteadOfCopy, ops);
        if (options.IncludeCache && !string.IsNullOrEmpty(src.CacheDir))
            QueueTree(src.CacheDir, Path.Combine(targetRoot, "cache"), options.MoveInsteadOfCopy, ops);
        if (options.IncludeSaves && !string.IsNullOrEmpty(src.DataDir))
            QueueTree(src.DataDir, Path.Combine(targetRoot, "data"), options.MoveInsteadOfCopy, ops);
        if (options.IncludeMods && !string.IsNullOrEmpty(src.ModsDir))
            QueueTree(src.ModsDir, Path.Combine(targetRoot, "mods"), options.MoveInsteadOfCopy, ops);

        int total = ops.Count;
        int done = 0;
        long bytes = 0;
        int lastTick = Environment.TickCount;

        foreach ((string srcFile, string dstFile, bool move) in ops)
        {
            ct.ThrowIfCancellationRequested();
            string? dstDir = Path.GetDirectoryName(dstFile);
            if (!string.IsNullOrEmpty(dstDir) && createdDirs.Add(dstDir))
                Directory.CreateDirectory(dstDir);

            try
            {
                long len = new FileInfo(srcFile).Length;
                if (move)
                    File.Move(srcFile, dstFile, overwrite: true);
                else
                    File.Copy(srcFile, dstFile, overwrite: true);
                bytes += len;
            }
            catch (Exception ex) when (ex is IOException or UnauthorizedAccessException)
            {
                if (move)
                {
                    File.Copy(srcFile, dstFile, overwrite: true);
                    try { File.Delete(srcFile); } catch { /* leave if locked */ }
                }
            }

            done++;
            int now = Environment.TickCount;
            if (done == total || (done % 150 == 0 && (now - lastTick) >= 200))
            {
                lastTick = now;
                progress.Report(new PortImportProgress(done, total, bytes, Path.GetFileName(dstFile)));
            }
        }

        if (options.TargetProfile.IsLarpCompatible && Directory.Exists(config.GameDir))
            File.WriteAllText(Path.Combine(targetRoot, "game-dir.txt"), config.GameDir);

        string tag = string.IsNullOrWhiteSpace(src.DetectedVersionTag) ? "imported" : src.DetectedVersionTag;
        LarpInstaller.WriteInstalledMetadata(targetRoot, options.TargetProfile.Id, tag, $"imported:{Path.GetFileName(src.SourceFolder)}");

        log.Report($"[import] completado: {done:N0} archivos ({bytes / 1048576.0:F1} MB) -> {targetRoot}");
        return new PortImportResult(done, bytes, targetRoot, safetyBackupZip);
    }

    private static void QueueBinaries(RunnerProfile port, string binRoot, string targetRoot, string targetRuntimeDir, bool move, List<(string, string, bool)> ops)
    {
        if (!Directory.Exists(binRoot)) return;
        foreach (string file in Directory.EnumerateFiles(binRoot, "*", SearchOption.TopDirectoryOnly))
        {
            string name = Path.GetFileName(file);
            if (IgnoredRootFiles.Contains(name, StringComparer.OrdinalIgnoreCase)) continue;
            string destBase = name.Equals("SDL3.dll", StringComparison.OrdinalIgnoreCase) ? targetRuntimeDir : targetRoot;
            ops.Add((file, Path.Combine(destBase, name), move));
        }
        // A folder that holds the program of this port is the port: all of it is needed, not only the usual folders.
        bool whole = new[] { port.ExeRelativePath, port.LauncherRelativePath }.Any(p => p.Length > 0 && File.Exists(Path.Combine(binRoot, p)));
        IEnumerable<string> folders = whole
            ? Directory.EnumerateDirectories(binRoot).Select(d => Path.GetFileName(d))
                .Where(d => !RuntimeFolders.Concat(IgnoredSubdirs).Concat(PlayerFolders).Contains(d, StringComparer.OrdinalIgnoreCase))
            : TopBinaryExtras;
        foreach (string sub in folders)
        {
            string subPath = Path.Combine(binRoot, sub);
            if (Directory.Exists(subPath))
                QueueTree(subPath, Path.Combine(targetRoot, sub), move, ops, skipSubdirs: sub == "bin" ? RuntimeFolders : null);
        }
    }

    private static void QueueRuntimes(string binRoot, string targetRoot, string targetRuntimeDir, bool move, List<(string, string, bool)> ops)
    {
        if (!Directory.Exists(binRoot)) return;
        string sdl = Path.Combine(binRoot, "SDL3.dll");
        if (File.Exists(sdl))
            ops.Add((sdl, Path.Combine(targetRuntimeDir, "SDL3.dll"), move));

        string programDir = Path.GetRelativePath(targetRoot, targetRuntimeDir);
        string searchBase = programDir != "." && Directory.Exists(Path.Combine(binRoot, programDir)) ? Path.Combine(binRoot, programDir)
            : Directory.Exists(Path.Combine(binRoot, "bin")) ? Path.Combine(binRoot, "bin") : binRoot;
        foreach (string folder in RuntimeFolders)
        {
            string dir = Path.Combine(searchBase, folder);
            if (Directory.Exists(dir))
                QueueTree(dir, Path.Combine(targetRuntimeDir, folder), move, ops);
        }
    }

    private static void QueueTree(string srcDir, string dstDir, bool move, List<(string, string, bool)> ops, string[]? skipSubdirs = null)
    {
        if (!Directory.Exists(srcDir)) return;
        foreach (string file in Directory.EnumerateFiles(srcDir, "*", SearchOption.AllDirectories))
        {
            string rel = Path.GetRelativePath(srcDir, file);
            if (IgnoredSubdirs.Any(s => rel.StartsWith(s + Path.DirectorySeparatorChar, StringComparison.OrdinalIgnoreCase)))
                continue;
            if (skipSubdirs is not null && skipSubdirs.Any(s => rel.StartsWith(s + Path.DirectorySeparatorChar, StringComparison.OrdinalIgnoreCase)))
                continue;
            ops.Add((file, Path.Combine(dstDir, rel), move));
        }
    }
}
