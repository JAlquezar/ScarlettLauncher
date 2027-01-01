using System.Diagnostics.CodeAnalysis;
using System.IO;
using System.Text.Json;
using System.Text.RegularExpressions;
using ScarlettLauncher.Services;

namespace ScarlettLauncher;

internal sealed record InstalledRunnerMetadata(string Id, string Tag, string AssetName, DateTimeOffset InstalledAtUtc);

/// <summary>
/// Finds, downloads, verifies and lays out the package of any <see cref="RunnerProfile"/>.
/// </summary>
public static class LarpInstaller
{
    private const string MetadataFileName = "installed-runner.json";

    public static string RunnerRootDir(RunnerProfile profile, AppConfig config) => PortFolders.Root(profile, config);

    public static string ExePath(RunnerProfile profile, AppConfig config)
    {
        if (PortFolders.Place(profile, config) is { } place) return place.Exe;
        string root = RunnerRootDir(profile, config);
        if (!string.IsNullOrWhiteSpace(profile.ExeRelativePath))
            return Path.Combine(root, profile.ExeRelativePath);
        if (!string.IsNullOrWhiteSpace(profile.LauncherRelativePath))
            return Path.Combine(root, profile.LauncherRelativePath);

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

    public static string InstalledVersion(RunnerProfile profile, AppConfig config)
    {
        string root = RunnerRootDir(profile, config);
        if (PortFolders.Place(profile, config) is not null)
            return PortImportService.DetectVersionTag(root, root) is { } version ? $"{profile.Name} {version}" : profile.Name;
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
            return $"{profile.Name} {ShortTag(profile, meta.Tag)}";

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

    /// <summary>Some repositories repeat the name of the port in each version.</summary>
    public static string ShortTag(RunnerProfile port, string tag)
    {
        foreach (string name in new[] { port.Repo?.Name ?? "", port.Id, port.Name, "launcher" })
            if (name.Length > 0 && tag.Length > name.Length + 1 && tag.StartsWith(name, StringComparison.OrdinalIgnoreCase) && tag[name.Length] is '-' or '_' or ' ')
                return tag[(name.Length + 1)..];
        return tag;
    }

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

    public static async Task<ReleaseInfo?> CheckLatestReleaseAsync(RunnerProfile profile, CancellationToken ct, bool force = false) =>
        (await ListRecentReleasesAsync(profile, 1, ct, force)).FirstOrDefault();

    /// <summary>The versions this PC can install, newest first, from the first of its places that answers.</summary>
    public static async Task<IReadOnlyList<ReleaseInfo>> ListRecentReleasesAsync(
        RunnerProfile profile, int maxCount, CancellationToken ct, bool force = false, RepoReleases? releases = null)
    {
        if (!profile.HasReleases) return [];
        RepoUnavailableException? last = null;
        foreach (RepoSource source in profile.Mirrors.Select(RepoSource.Parse).Prepend(profile.Repo).OfType<RepoSource>())
        {
            try
            {
                IReadOnlyList<ReleaseInfo> usable = Usable(profile, await (releases ?? RepoReleases.Shared).GetAsync(source, force, ct));
                if (usable.Count > 0) return [.. usable.Take(maxCount)];
            }
            catch (RepoUnavailableException ex)
            {
                last = ex;
            }
        }
        return last is null ? [] : throw last;
    }

    private static IReadOnlyList<ReleaseInfo> Usable(RunnerProfile profile, IReadOnlyList<ReleaseInfo> all)
    {
        var fitting = all
            .Where(r => profile.TagFilter.Length == 0 || r.Tag.Contains(profile.TagFilter, StringComparison.OrdinalIgnoreCase))
            .Where(r => SelectAsset(profile, r, isUpdate: false) is not null)
            .ToList();
        return profile.IncludePrereleases ? fitting : [.. fitting.Where(r => !r.Prerelease)];
    }

    public static async Task<ReleaseInfo> InstallAsync(RunnerProfile profile, AppConfig config, IProgress<string> log,
        IProgress<double> progress, CancellationToken ct, bool forceFull = false)
    {
        log.Report("[scarlett] " + I18n.F("str.ports.install_asking_fmt", profile.Name));
        ReleaseInfo release = await CheckLatestReleaseAsync(profile, ct, force: true)
            ?? throw new InvalidOperationException(I18n.F("str.ports.err_no_package_fmt", profile.Name, profile.RepoSlug));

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
        PortFolders.EnsureOurs(profile, config);
        log.Report("[scarlett] " + I18n.F("str.ports.install_preparing_fmt", profile.Name, ShortTag(profile, release.Tag)));

        bool update = !forceFull && IsInstalled(profile, config);
        ReleaseAsset asset = SelectAsset(profile, release, update)
            ?? throw new InvalidOperationException(I18n.F("str.ports.err_no_package_fmt", profile.Name, release.Tag));
        PortPackage.EnsureRoom(config.RunnerDir, asset);

        if (createBackup && IsInstalled(profile, config))
        {
            try
            {
                PortVersionSnapshot? snap = RunnerVersionService.CreateSnapshotBackup(
                    profile, config, $"Auto-backup pre-{release.Tag}");
                if (snap is not null)
                    log.Report("[scarlett] " + I18n.F("str.ports.install_copy_fmt", snap.FileName, $"{snap.SizeBytes / 1048576.0:F1}"));
            }
            catch (Exception ex)
            {
                log.Report("[scarlett] " + I18n.F("str.ports.install_copy_failed_fmt", ex.Message));
            }
        }

        Directory.CreateDirectory(config.RunnerDir);
        string rootDir = RunnerRootDir(profile, config);
        string temp = Path.Combine(Path.GetTempPath(), $"scarlett-{Guid.NewGuid():N}.zip");

        try
        {
            await PortPackage.DownloadAsync(asset, release.Assets, temp, log, progress, ct);
            log.Report("[scarlett] " + I18n.T("str.ports.install_extracting"));
            if (PortPackage.IsProgram(asset.Name)) PortPackage.PlaceProgram(profile, rootDir, temp, asset.Name, log);
            else await Task.Run(() => RunnerArchive.ExtractForProfile(profile, config.RunnerDir, rootDir, temp, log), ct);
            if (profile.IsCustom) await PortPackage.DescribeAsync(profile, rootDir, log, ct);

            WriteInstalledMetadata(rootDir, profile.Id, release.Tag, asset.Name);

            await RunnerArchive.EnsureBundledRuntimesAsync(rootDir, log, ct);
            await PortPackage.AddMissingRuntimesAsync(profile, config, log, progress, ct);

            if (profile.IsLarpCompatible && Directory.Exists(config.GameDir))
                File.WriteAllText(Path.Combine(rootDir, "game-dir.txt"), config.GameDir);

            log.Report("[scarlett] " + I18n.F("str.ports.install_ready_fmt", profile.Name, ShortTag(profile, release.Tag), rootDir));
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
        if (profile.AssetRegex.Length > 0)
            return release.Assets.FirstOrDefault(a => Regex.IsMatch(a.Name, profile.AssetRegex, RegexOptions.IgnoreCase, TimeSpan.FromSeconds(1)));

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
