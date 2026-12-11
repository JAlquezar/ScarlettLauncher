using System.IO;
using System.IO.Compression;
using System.Security.Cryptography;
using System.Text.RegularExpressions;

namespace ScarlettLauncher.Services;

/// <summary>
/// Integrity verification and safe zip extraction for downloaded compatibility runner packages.
/// </summary>
public static class RunnerArchive
{
    public static async Task VerifyIntegrityAsync(
        ReleaseAsset asset,
        IReadOnlyList<ReleaseAsset> allAssets,
        string tempZip,
        IProgress<string> log,
        CancellationToken ct)
    {
        if (asset.Size > 0)
        {
            long downloaded = new FileInfo(tempZip).Length;
            if (downloaded != asset.Size)
                throw new InvalidDataException($"Tamaño de descarga inesperado ({downloaded} frente a {asset.Size} bytes).");
        }

        string? expectedSha = await ResolveSha256Async(asset, allAssets, ct);
        if (!string.IsNullOrWhiteSpace(expectedSha))
        {
            string actual = await Sha256Async(tempZip, ct);
            if (!actual.Equals(expectedSha, StringComparison.OrdinalIgnoreCase))
                throw new InvalidDataException("El archivo zip descargado no coincide con el SHA-256 oficial.");

            log.Report("[scarlett] SHA-256 verificado");
        }
        else
        {
            log.Report("[scarlett] sin digest publicado; tamaño verificado");
        }
    }

    public static void ExtractForProfile(
        RunnerProfile profile,
        string runnerDir,
        string rootDir,
        string zipPath,
        IProgress<string> log)
    {
        using var archive = ZipFile.OpenRead(zipPath);
        string effectiveSubfolder = string.IsNullOrWhiteSpace(profile.Subfolder) ? "Larp" : profile.Subfolder;
        bool hasLarpWrapper = profile.IsLarpCompatible
            && string.Equals(effectiveSubfolder, "Larp", StringComparison.OrdinalIgnoreCase)
            && archive.Entries.Any(e => e.FullName.StartsWith("Larp/", StringComparison.OrdinalIgnoreCase)
                                     || e.FullName.StartsWith("Larp\\", StringComparison.OrdinalIgnoreCase));

        string destination = hasLarpWrapper ? runnerDir : rootDir;
        string stripPrefix = hasLarpWrapper ? string.Empty : DetectSingleTopDirectory(archive);

        Directory.CreateDirectory(destination);
        string destFull = Path.GetFullPath(destination);
        int files = 0, kept = 0;

        foreach (var entry in archive.Entries)
        {
            string relName = entry.FullName;
            if (!string.IsNullOrEmpty(stripPrefix) && relName.StartsWith(stripPrefix, StringComparison.Ordinal))
                relName = relName[stripPrefix.Length..];

            if (string.IsNullOrWhiteSpace(relName))
                continue;

            string target = Path.GetFullPath(Path.Combine(destFull, relName));
            if (!target.StartsWith(destFull, StringComparison.OrdinalIgnoreCase))
                throw new InvalidDataException($"Zip entry escapes the runner folder: {entry.FullName}");

            if (string.IsNullOrEmpty(entry.Name))
            {
                Directory.CreateDirectory(target);
                continue;
            }

            string relFromRoot = Path.GetRelativePath(Path.GetFullPath(rootDir), target);
            if (ShouldPreserve(relFromRoot, profile.PreserveDirs) && File.Exists(target))
            {
                kept++;
                continue;
            }

            Directory.CreateDirectory(Path.GetDirectoryName(target)!);
            entry.ExtractToFile(target, overwrite: true);
            files++;
        }

        log.Report($"[scarlett] {files} archivos escritos, {kept} conservados");
    }

    private static async Task<string?> ResolveSha256Async(
        ReleaseAsset asset,
        IReadOnlyList<ReleaseAsset> allAssets,
        CancellationToken ct)
    {
        if (asset.Sha256 is { Length: 64 } direct)
            return direct;

        ReleaseAsset? sidecar = allAssets.FirstOrDefault(a =>
            a.Name.Equals($"{asset.Name}.sha256", StringComparison.OrdinalIgnoreCase));
        if (sidecar is not null)
        {
            string text = await GitHubReleases.DownloadTextAsync(sidecar.Url, ct);
            Match m = Regex.Match(text, @"\b([0-9a-fA-F]{64})\b");
            if (m.Success)
                return m.Groups[1].Value;
        }

        ReleaseAsset? sums = allAssets.FirstOrDefault(a =>
            a.Name.Equals("SHA256SUMS.txt", StringComparison.OrdinalIgnoreCase));
        if (sums is not null)
        {
            string text = await GitHubReleases.DownloadTextAsync(sums.Url, ct);
            foreach (string line in text.Split('\n', StringSplitOptions.RemoveEmptyEntries))
            {
                Match m = Regex.Match(line.Trim(), @"^([0-9a-fA-F]{64})\s+\*?(.+)$");
                if (m.Success && Path.GetFileName(m.Groups[2].Value.Trim()).Equals(asset.Name, StringComparison.OrdinalIgnoreCase))
                    return m.Groups[1].Value;
            }
        }

        return null;
    }

    private static bool ShouldPreserve(string relPath, IReadOnlyList<string> preserveDirs)
    {
        foreach (string dir in preserveDirs)
        {
            if (string.IsNullOrWhiteSpace(dir))
                continue;

            if (relPath.Equals(dir, StringComparison.OrdinalIgnoreCase)
                || relPath.StartsWith(dir + Path.DirectorySeparatorChar, StringComparison.OrdinalIgnoreCase)
                || relPath.StartsWith(dir + Path.AltDirectorySeparatorChar, StringComparison.OrdinalIgnoreCase))
            {
                return true;
            }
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
            if (slash <= 0)
                return string.Empty;

            string candidate = normalized[..(slash + 1)];
            if (top is null)
                top = candidate;
            else if (!top.Equals(candidate, StringComparison.OrdinalIgnoreCase))
                return string.Empty;
        }

        return top ?? string.Empty;
    }

    private static async Task<string> Sha256Async(string path, CancellationToken ct)
    {
        await using var stream = File.OpenRead(path);
        byte[] hash = await SHA256.HashDataAsync(stream, ct);
        return Convert.ToHexString(hash);
    }
}
