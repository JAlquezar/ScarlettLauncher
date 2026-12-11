using System.Diagnostics.CodeAnalysis;
using System.IO;
using System.Text.Json;
using System.Text.RegularExpressions;
using ScarlettLauncher.Services;

namespace ScarlettLauncher;

internal sealed record InstalledRunnerMetadata(string Id, string Tag, string AssetName, DateTimeOffset InstalledAtUtc);

/// <summary>
/// Downloads, verifies, and lays out runner packages for any <see cref="RunnerProfile"/> while
/// keeping full backwards compatibility with LarpCity's <c>Larp\</c> layout.
/// </summary>
public static class LarpInstaller
{
    private const string MetadataFileName = "installed-runner.json";

    public static string LarpDir(AppConfig config) => Path.Combine(config.RunnerDir, "Larp");

    public static string ExePath(AppConfig config) => Path.Combine(LarpDir(config), "bin", "larp.exe");

    public static bool IsInstalled(AppConfig config) => File.Exists(ExePath(config));

    public static string RunnerRootDir(RunnerProfile profile, AppConfig config)
    {
        string sub = string.IsNullOrWhiteSpace(profile.Subfolder) ? "Larp" : profile.Subfolder;
        return Path.Combine(config.RunnerDir, sub);
    }

    public static string ExePath(RunnerProfile profile, AppConfig config)
    {
        string root = RunnerRootDir(profile, config);
        if (!string.IsNullOrWhiteSpace(profile.ExeRelativePath))
            return Path.Combine(root, profile.ExeRelativePath);

        if (!Directory.Exists(root))
            return string.Empty;

        try
        {
            string binDir = Path.Combine(root, "bin");
            if (Directory.Exists(binDir))
            {
                string? binExe = Directory.EnumerateFiles(binDir, "*.exe", SearchOption.TopDirectoryOnly).FirstOrDefault();
                if (binExe is not null)
                    return binExe;
            }

            return Directory.EnumerateFiles(root, "*.exe", SearchOption.TopDirectoryOnly).FirstOrDefault()
                ?? Directory.EnumerateFiles(root, "*.exe", SearchOption.AllDirectories)
                    .FirstOrDefault(p => !p.Contains("unins", StringComparison.OrdinalIgnoreCase))
                ?? string.Empty;
        }
        catch
        {
            return string.Empty;
        }
    }

    public static bool IsInstalled(RunnerProfile profile, AppConfig config)
    {
        string exe = ExePath(profile, config);
        return !string.IsNullOrEmpty(exe) && File.Exists(exe);
    }

    public static string InstalledVersion(AppConfig config) =>
        InstalledVersion(RunnerCatalog.BuiltInRunners()[0], config);

    public static string InstalledVersion(RunnerProfile profile, AppConfig config)
    {
        string root = RunnerRootDir(profile, config);
        if (profile.IsLarpCompatible)
        {
            string build = Path.Combine(root, "BUILD.txt");
            try
            {
                if (File.Exists(build))
                    return File.ReadLines(build).FirstOrDefault() ?? "installed";
            }
            catch
            {
                // Fall through to metadata or status label.
            }
        }

        InstalledRunnerMetadata? meta = ReadMetadata(root);
        if (meta is not null && !string.IsNullOrWhiteSpace(meta.Tag))
            return $"{profile.Name} {meta.Tag}";

        string fallbackBuild = Path.Combine(root, "BUILD.txt");
        try
        {
            if (File.Exists(fallbackBuild))
                return File.ReadLines(fallbackBuild).FirstOrDefault() ?? "installed";
        }
        catch
        {
            // Ignore unreadable BUILD.txt.
        }

        return IsInstalled(profile, config) ? "instalado" : "";
    }

    public static string? InstalledTag(AppConfig config) =>
        InstalledTag(RunnerCatalog.BuiltInRunners()[0], config);

    public static string? InstalledTag(RunnerProfile profile, AppConfig config)
    {
        InstalledRunnerMetadata? meta = ReadMetadata(RunnerRootDir(profile, config));
        if (meta is not null && !string.IsNullOrWhiteSpace(meta.Tag)
            && string.Equals(meta.Id, profile.Id, StringComparison.OrdinalIgnoreCase))
        {
            return meta.Tag;
        }

        string versionLine = InstalledVersion(profile, config);
        if (string.IsNullOrWhiteSpace(versionLine))
            return null;

        Match match = Regex.Match(versionLine, @"\bv\d+\.\d+(?:\.\d+)?(?:-[A-Za-z0-9.\-]+)?\b", RegexOptions.IgnoreCase);
        return match.Success ? match.Value : null;
    }

    public static bool IsUpdateAvailable(string? installedTag, string? latestTag)
    {
        if (string.IsNullOrWhiteSpace(installedTag) || string.IsNullOrWhiteSpace(latestTag))
            return false;

        string installed = installedTag.Trim();
        string latest = latestTag.Trim();
        if (installed.Equals(latest, StringComparison.OrdinalIgnoreCase))
            return false;

        if (TryParseVersionCore(installed, out Version? installedVer)
            && TryParseVersionCore(latest, out Version? latestVer))
        {
            int cmp = latestVer.CompareTo(installedVer);
            if (cmp < 0)
                return false;
            if (cmp > 0)
                return true;
        }

        return true;
    }

    public static Task<ReleaseInfo?> CheckLatestReleaseAsync(RunnerProfile profile, CancellationToken ct)
    {
        if (!profile.HasGitHubRepo)
            return Task.FromResult<ReleaseInfo?>(null);

        return GitHubReleases.GetLatestReleaseAsync(
            profile.RepoOwner,
            profile.RepoName,
            string.IsNullOrWhiteSpace(profile.TagFilter) ? null : profile.TagFilter,
            profile.IncludePrereleases,
            ct);
    }

    public static async Task<IReadOnlyList<ReleaseInfo>> ListRecentReleasesAsync(
        RunnerProfile profile,
        int maxCount,
        CancellationToken ct)
    {
        if (!profile.HasGitHubRepo)
            return Array.Empty<ReleaseInfo>();

        bool isLarpNvidia = string.Equals(profile.Id, "larpcity-nvidia", StringComparison.OrdinalIgnoreCase);
        IReadOnlyList<ReleaseInfo> raw = await GitHubReleases.GetRecentReleasesAsync(
            profile.RepoOwner,
            profile.RepoName,
            string.IsNullOrWhiteSpace(profile.TagFilter) ? null : profile.TagFilter,
            profile.IncludePrereleases || isLarpNvidia,
            isLarpNvidia ? 30 : maxCount,
            ct);

        if (!isLarpNvidia)
            return raw;

        return raw.Where(r =>
                !r.Tag.Contains("-amd", StringComparison.OrdinalIgnoreCase)
                && !r.Tag.Contains("-linux", StringComparison.OrdinalIgnoreCase)
                && !r.Tag.Contains("-arc", StringComparison.OrdinalIgnoreCase)
                && SelectAsset(profile, r, isUpdate: false) is not null)
            .Take(maxCount)
            .ToList();
    }

    public static Task<ReleaseInfo> InstallAsync(AppConfig config, IProgress<string> log,
        IProgress<double> progress, CancellationToken ct, bool forceFull = false) =>
        InstallAsync(RunnerCatalog.BuiltInRunners()[0], config, log, progress, ct, forceFull);

    public static async Task<ReleaseInfo> InstallAsync(RunnerProfile profile, AppConfig config, IProgress<string> log,
        IProgress<double> progress, CancellationToken ct, bool forceFull = false)
    {
        log.Report($"[scarlett] consultando releases de {profile.Name} ({profile.RepoSlug})");
        ReleaseInfo release = await CheckLatestReleaseAsync(profile, ct)
            ?? throw new InvalidOperationException($"No se encontraron releases en {profile.RepoSlug}.");

        return await InstallReleaseAsync(profile, release, config, log, progress, ct, forceFull, createBackup: true);
    }

    public static async Task<ReleaseInfo> InstallReleaseAsync(
        RunnerProfile profile,
        ReleaseInfo release,
        AppConfig config,
        IProgress<string> log,
        IProgress<double> progress,
        CancellationToken ct,
        bool forceFull = false,
        bool createBackup = true)
    {
        log.Report($"[scarlett] preparando release: {release.Tag} ({release.Published:yyyy-MM-dd})");

        bool update = !forceFull && IsInstalled(profile, config);
        ReleaseAsset asset = SelectAsset(profile, release, update)
            ?? throw new InvalidOperationException($"La release {release.Tag} no contiene un archivo .zip compatible.");

        if (createBackup && IsInstalled(profile, config))
        {
            try
            {
                PortVersionSnapshot? snap = RunnerVersionService.CreateSnapshotBackup(
                    profile, config, $"Auto-backup pre-{release.Tag}");
                if (snap is not null)
                    log.Report($"[scarlett] snapshot de rollback guardado: {snap.FileName} ({snap.SizeBytes / 1048576.0:F1} MB)");
            }
            catch (Exception ex)
            {
                log.Report($"[scarlett] aviso snapshot previo: {ex.Message}");
            }
        }

        Directory.CreateDirectory(config.RunnerDir);
        string rootDir = RunnerRootDir(profile, config);
        string temp = Path.Combine(Path.GetTempPath(), $"scarlett-{Guid.NewGuid():N}.zip");

        try
        {
            log.Report($"[scarlett] descargando {asset.Name} ({asset.Size / 1048576.0:F1} MB)");
            await GitHubReleases.DownloadAsync(asset, temp, progress, ct);

            await RunnerArchive.VerifyIntegrityAsync(asset, release.Assets, temp, log, ct);

            log.Report("[scarlett] extrayendo archivos");
            RunnerArchive.ExtractForProfile(profile, config.RunnerDir, rootDir, temp, log);

            WriteInstalledMetadata(rootDir, profile.Id, release.Tag, asset.Name);

            await RunnerArchive.EnsureBundledRuntimesAsync(rootDir, log, ct);

            if (profile.IsLarpCompatible && Directory.Exists(config.GameDir))
                File.WriteAllText(Path.Combine(rootDir, "game-dir.txt"), config.GameDir);

            log.Report($"[scarlett] {profile.Name} {release.Tag} listo en {rootDir}");
            return release;
        }
        finally
        {
            try
            {
                if (File.Exists(temp))
                    File.Delete(temp);
            }
            catch
            {
                // A leftover temp file is not worth failing an install over.
            }
        }
    }

    public static ReleaseAsset? SelectAsset(RunnerProfile profile, ReleaseInfo release, bool isUpdate)
    {
        var zips = release.Assets.Where(a => a.Name.EndsWith(".zip", StringComparison.OrdinalIgnoreCase)).ToList();
        if (zips.Count == 0)
            return null;

        // Multi-platform releases (e.g., larpcity/larp v1.3.0) bundle AMD, Linux, and Windows zips
        // under one tag, where "amd"/"linux" sort alphabetically before "windows". Narrow cleanly.
        var winZips = zips.Where(a =>
            !a.Name.Contains("linux", StringComparison.OrdinalIgnoreCase)
            && !a.Name.Contains("macos", StringComparison.OrdinalIgnoreCase)
            && !a.Name.Contains("darwin", StringComparison.OrdinalIgnoreCase)).ToList();
        if (winZips.Count > 0)
            zips = winZips;

        bool isAmd = profile.Id.Contains("amd", StringComparison.OrdinalIgnoreCase)
            || string.Equals(profile.GpuTag, "AMD", StringComparison.OrdinalIgnoreCase);
        bool isNvidia = profile.Id.Contains("nvidia", StringComparison.OrdinalIgnoreCase)
            || string.Equals(profile.GpuTag, "NVIDIA", StringComparison.OrdinalIgnoreCase);

        if (isAmd)
        {
            var amdZips = zips.Where(a => a.Name.Contains("amd", StringComparison.OrdinalIgnoreCase)).ToList();
            if (amdZips.Count > 0)
                zips = amdZips;
        }
        else if (isNvidia)
        {
            var nonAmd = zips.Where(a =>
                !a.Name.Contains("amd", StringComparison.OrdinalIgnoreCase)
                && !a.Name.Contains("arc", StringComparison.OrdinalIgnoreCase)).ToList();
            if (nonAmd.Count > 0)
                zips = nonAmd;
        }

        if (isUpdate && !string.IsNullOrWhiteSpace(profile.UpdateAssetPattern))
        {
            ReleaseAsset? upd = zips.FirstOrDefault(a =>
                a.Name.Contains(profile.UpdateAssetPattern, StringComparison.OrdinalIgnoreCase));
            if (upd is not null)
                return upd;
        }

        if (!string.IsNullOrWhiteSpace(profile.FullAssetPattern))
        {
            ReleaseAsset? full = zips.FirstOrDefault(a =>
                a.Name.Contains(profile.FullAssetPattern, StringComparison.OrdinalIgnoreCase)
                && (string.IsNullOrWhiteSpace(profile.UpdateAssetPattern)
                    || !a.Name.Contains(profile.UpdateAssetPattern, StringComparison.OrdinalIgnoreCase)));
            if (full is not null)
                return full;
        }

        return zips.FirstOrDefault(a =>
                a.Name.Contains("win", StringComparison.OrdinalIgnoreCase)
                || a.Name.Contains("x64", StringComparison.OrdinalIgnoreCase)
                || a.Name.Contains("x86_64", StringComparison.OrdinalIgnoreCase))
            ?? zips[0];
    }

    private static InstalledRunnerMetadata? ReadMetadata(string rootDir)
    {
        string path = Path.Combine(rootDir, MetadataFileName);
        if (!File.Exists(path))
            return null;

        try
        {
            return JsonSerializer.Deserialize<InstalledRunnerMetadata>(File.ReadAllText(path));
        }
        catch
        {
            return null;
        }
    }

    public static void WriteInstalledMetadata(string rootDir, string profileId, string tag, string assetName) =>
        WriteMetadata(rootDir, new InstalledRunnerMetadata(profileId, tag, assetName, DateTimeOffset.UtcNow));

    private static void WriteMetadata(string rootDir, InstalledRunnerMetadata meta)
    {
        Directory.CreateDirectory(rootDir);
        string path = Path.Combine(rootDir, MetadataFileName);
        File.WriteAllText(path, JsonSerializer.Serialize(meta, new JsonSerializerOptions { WriteIndented = true }));
    }

    private static bool TryParseVersionCore(string tag, [NotNullWhen(true)] out Version? version)
    {
        version = null;
        Match m = Regex.Match(tag, @"^v?(\d+(?:\.\d+){1,3})");
        return m.Success && Version.TryParse(m.Groups[1].Value, out version);
    }
}
