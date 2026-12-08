using System.Diagnostics.CodeAnalysis;
using System.IO;
using System.IO.Compression;
using System.Security.Cryptography;
using System.Text.RegularExpressions;

namespace ScarlettLauncher;

/// <summary>
/// Downloads and lays out the runner package. The package is a zip whose root is <c>Larp\</c>; it holds
/// the compatibility layer and the redistributable DLLs it needs, never game content.
/// </summary>
public static class LarpInstaller
{
    public static string LarpDir(AppConfig config) => Path.Combine(config.RunnerDir, "Larp");

    public static string ExePath(AppConfig config) => Path.Combine(LarpDir(config), "bin", "larp.exe");

    public static bool IsInstalled(AppConfig config) => File.Exists(ExePath(config));

    /// <summary>The first line of BUILD.txt, e.g. "LarpCity v1.2.4 - Windows NVIDIA (FULL)".</summary>
    public static string InstalledVersion(AppConfig config)
    {
        string build = Path.Combine(LarpDir(config), "BUILD.txt");
        try
        {
            if (File.Exists(build))
                return File.ReadLines(build).FirstOrDefault() ?? "installed";
        }
        catch
        {
            // Fall through: the exe is there, the label is cosmetic.
        }

        return IsInstalled(config) ? "installed" : "";
    }

    /// <summary>Extracts the release tag token (e.g. "v1.2.4") from BUILD.txt.</summary>
    public static string? InstalledTag(AppConfig config)
    {
        string versionLine = InstalledVersion(config);
        if (string.IsNullOrWhiteSpace(versionLine))
            return null;

        Match match = Regex.Match(versionLine, @"\bv\d+\.\d+(?:\.\d+)?(?:-[A-Za-z0-9.\-]+)?\b", RegexOptions.IgnoreCase);
        return match.Success ? match.Value : null;
    }

    /// <summary>
    /// Compares the installed tag against the latest GitHub release tag without falsely flagging an
    /// older release as an update when numeric versions can be parsed.
    /// </summary>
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

    private static bool TryParseVersionCore(string tag, [NotNullWhen(true)] out Version? version)
    {
        version = null;
        Match m = Regex.Match(tag, @"^v?(\d+(?:\.\d+){1,3})");
        return m.Success && Version.TryParse(m.Groups[1].Value, out version);
    }

    public static async Task<ReleaseInfo> InstallAsync(AppConfig config, IProgress<string> log,
        IProgress<double> progress, CancellationToken ct, bool forceFull = false)
    {
        log.Report($"[scarlett] reading releases ({config.Channel})");
        ReleaseInfo release = await GitHubReleases.GetLatestAsync(config.Channel, ct);
        log.Report($"[scarlett] latest: {release.Tag} ({release.Published:yyyy-MM-dd})");

        bool update = !forceFull && IsInstalled(config);
        ReleaseAsset? asset = update ? release.UpdateZip : release.FullZip;
        asset ??= release.FullZip ?? release.UpdateZip ?? release.Assets.FirstOrDefault(a => a.Name.EndsWith(".zip"));

        if (asset is null)
            throw new InvalidOperationException($"Release {release.Tag} has no zip asset.");

        Directory.CreateDirectory(config.RunnerDir);
        string temp = Path.Combine(Path.GetTempPath(), $"scarlett-{Guid.NewGuid():N}.zip");

        try
        {
            log.Report($"[scarlett] downloading {asset.Name} ({asset.Size / 1048576.0:F1} MB)");
            await GitHubReleases.DownloadAsync(asset, temp, progress, ct);

            if (asset.Sha256 is { Length: 64 } expected)
            {
                string actual = await Sha256Async(temp, ct);
                if (!actual.Equals(expected, StringComparison.OrdinalIgnoreCase))
                    throw new InvalidDataException("Downloaded zip does not match the release SHA-256.");

                log.Report("[scarlett] SHA-256 verified");
            }
            else
            {
                log.Report("[scarlett] no digest published; size checked only");
            }

            log.Report("[scarlett] extracting");
            Extract(temp, config.RunnerDir, log);

            if (Directory.Exists(config.GameDir))
                File.WriteAllText(Path.Combine(LarpDir(config), "game-dir.txt"), config.GameDir);

            log.Report($"[scarlett] {release.Tag} ready in {LarpDir(config)}");
            return release;
        }
        finally
        {
            try
            {
                File.Delete(temp);
            }
            catch
            {
                // A leftover temp file is not worth failing an install over.
            }
        }
    }

    private static void Extract(string zipPath, string destination, IProgress<string> log)
    {
        string root = Path.GetFullPath(destination);
        using var archive = ZipFile.OpenRead(zipPath);
        int files = 0, kept = 0;

        foreach (var entry in archive.Entries)
        {
            string target = Path.GetFullPath(Path.Combine(root, entry.FullName));
            if (!target.StartsWith(root, StringComparison.OrdinalIgnoreCase))
                throw new InvalidDataException($"Zip entry escapes the runner folder: {entry.FullName}");

            if (string.IsNullOrEmpty(entry.Name))
            {
                Directory.CreateDirectory(target);
                continue;
            }

            // Saves, mods and the shader cache belong to the player: an update never overwrites them.
            string relative = Path.GetRelativePath(root, target);
            if (relative.StartsWith(Path.Combine("Larp", "data"), StringComparison.OrdinalIgnoreCase)
                || relative.StartsWith(Path.Combine("Larp", "mods"), StringComparison.OrdinalIgnoreCase)
                || relative.StartsWith(Path.Combine("Larp", "cache"), StringComparison.OrdinalIgnoreCase))
            {
                if (File.Exists(target))
                {
                    kept++;
                    continue;
                }
            }

            Directory.CreateDirectory(Path.GetDirectoryName(target)!);
            entry.ExtractToFile(target, overwrite: true);
            files++;
        }

        log.Report($"[scarlett] {files} files written, {kept} kept from the old install");
    }

    private static async Task<string> Sha256Async(string path, CancellationToken ct)
    {
        await using var stream = File.OpenRead(path);
        byte[] hash = await SHA256.HashDataAsync(stream, ct);
        return Convert.ToHexString(hash);
    }
}
