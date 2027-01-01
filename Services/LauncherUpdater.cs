using System.Diagnostics;
using System.IO;
using System.IO.Compression;
using System.Net;
using System.Net.Http;
using System.Security.Cryptography;

namespace ScarlettLauncher.Services;

public sealed record LauncherUpdateInfo(
    string CurrentTag,
    string LatestTag,
    string ReleaseNotes,
    string ReleaseUrl,
    ReleaseAsset Asset,
    string ExpectedSha256);

/// <summary>
/// Checks GitHub Releases for Scarlett Launcher updates, verifies SHA-256 integrity, applies files
/// with rename-and-rollback safety, and handles <c>--wait-pid</c> process handoff.
/// </summary>
public static partial class LauncherUpdater
{
    public const string RepoOwner = "JAlquezar";
    public const string RepoName = "ScarlettLauncher";
    private const string ExeFileName = "ScarlettLauncher.exe";
    private const string BackupSuffix = ".update-old";

    public static string InstallDir =>
        Path.GetDirectoryName(Environment.ProcessPath) ?? AppContext.BaseDirectory;

    public static string CurrentTag =>
        $"v{typeof(LauncherUpdater).Assembly.GetName().Version?.ToString(3) ?? "0.2.0"}";

    public static string RepoUrl => $"https://github.com/{RepoOwner}/{RepoName}";

    public static async Task<string> DownloadAndApplyAsync(
        LauncherUpdateInfo update,
        IProgress<string> log,
        IProgress<double> progress,
        CancellationToken ct,
        IReadOnlyList<byte[]>? keys = null,
        HttpClient? http = null,
        string? installDir = null)
    {
        installDir ??= InstallDir;
        string tempZip = Path.Combine(Path.GetTempPath(), $"scarlett-selfupdate-{Guid.NewGuid():N}.zip");
        try
        {
            SignedFile? signed = await RequireSignatureAsync(update, http ?? PageHttp, keys ?? ReleaseSignature.TrustedKeys, ct);
            string size = update.Asset.Size > 0 ? $" ({update.Asset.Size / 1048576.0:F1} MB)" : "";
            log.Report($"[scarlett] descargando {update.Asset.Name}{size}");
            string sha = signed?.Sha256 ?? update.ExpectedSha256;
            long bytes = signed?.Size ?? update.Asset.Size;
            await GitHubReleases.DownloadAsync(update.Asset with { Sha256 = sha, Size = bytes }, tempZip, progress, ct, http);
            await ApplyFromZipAsync(tempZip, sha, bytes, installDir, log, ct);
            return Path.Combine(installDir, ExeFileName);
        }
        finally
        {
            TryDeleteFile(tempZip, log);
        }
    }

    /// <summary>What the signature says of the package, or null while this version has no key to ask for one.</summary>
    private static async Task<SignedFile?> RequireSignatureAsync(LauncherUpdateInfo update, HttpClient http, IReadOnlyList<byte[]> keys, CancellationToken ct)
    {
        if (keys.Count == 0) return null;
        string? signed = null;
        string url = $"{RepoUrl}/releases/download/{Uri.EscapeDataString(update.LatestTag)}/{ReleaseSignature.FileName}";
        using (HttpResponseMessage res = await http.GetAsync(url, ct))
        {
            if (res.StatusCode != HttpStatusCode.NotFound)
                signed = await res.EnsureSuccessStatusCode().Content.ReadAsStringAsync(ct);
        }

        return ReleaseSignature.Check(signed, keys, RepoName, update.LatestTag, CurrentTag, update.Asset.Name, out SignedFile? file) switch
        {
            SignatureVerdict.Good => file,
            SignatureVerdict.Missing => throw new InvalidDataException(I18n.F("str.home.update_unsigned_fmt", update.LatestTag)),
            _ => throw new InvalidDataException(I18n.F("str.home.update_bad_signature_fmt", update.LatestTag)),
        };
    }

    public static async Task ApplyFromZipAsync(
        string zipPath,
        string expectedSha256,
        long expectedSize,
        string installDir,
        IProgress<string> log,
        CancellationToken ct)
    {
        if (expectedSize > 0)
        {
            long actualSize = new FileInfo(zipPath).Length;
            if (actualSize != expectedSize)
                throw new InvalidDataException($"Tamaño inesperado del paquete ({actualSize} bytes frente a {expectedSize}).");
        }

        string actualSha = await ComputeSha256Async(zipPath, ct);
        if (!actualSha.Equals(expectedSha256.Trim(), StringComparison.OrdinalIgnoreCase))
            throw new InvalidDataException("El archivo descargado no coincide con el SHA-256 oficial.");

        log.Report("[scarlett] SHA-256 del launcher verificado");

        string stageDir = Path.Combine(Path.GetTempPath(), $"scarlett-stage-{Guid.NewGuid():N}");
        Directory.CreateDirectory(stageDir);

        try
        {
            ExtractSafely(zipPath, stageDir);
            string payloadRoot = FindPayloadRoot(stageDir);
            log.Report("[scarlett] aplicando actualización con respaldo (.update-old)");
            SwapDirectoryWithRollback(payloadRoot, installDir, log);
            log.Report("[scarlett] actualización aplicada correctamente");
        }
        finally
        {
            TryDeleteDirectory(stageDir, log);
        }
    }

    public static void LaunchUpdatedProcess(string exePath, int currentPid)
    {
        var info = new ProcessStartInfo(exePath)
        {
            UseShellExecute = false,
            WorkingDirectory = Path.GetDirectoryName(exePath) ?? InstallDir,
        };
        info.ArgumentList.Add("--wait-pid");
        info.ArgumentList.Add(currentPid.ToString());

        Process.Start(info);
    }

    public static void WaitForPreviousProcess(string[] args)
    {
        for (int i = 0; i < args.Length - 1; i++)
        {
            if (!args[i].Equals("--wait-pid", StringComparison.OrdinalIgnoreCase))
                continue;

            if (!int.TryParse(args[i + 1], out int pid) || pid <= 0 || pid == Environment.ProcessId)
                return;

            try
            {
                using var prev = Process.GetProcessById(pid);
                prev.WaitForExit(15_000);
            }
            catch (Exception ex) when (ex is ArgumentException or InvalidOperationException)
            {
                // Previous instance already exited before we attached.
            }

            return;
        }
    }

    public static int CleanupOldUpdateFiles(string? directory = null)
    {
        string root = string.IsNullOrWhiteSpace(directory) ? InstallDir : directory;
        if (!Directory.Exists(root))
            return 0;

        int removed = 0;
        try
        {
            foreach (string oldFile in Directory.EnumerateFiles(root, $"*{BackupSuffix}", SearchOption.AllDirectories))
            {
                try
                {
                    File.Delete(oldFile);
                    removed++;
                }
                catch (Exception ex)
                {
                    Debug.WriteLine($"[scarlett] cleanup {oldFile} deferred: {ex.Message}");
                }
            }
        }
        catch (Exception ex)
        {
            Debug.WriteLine($"[scarlett] cleanup scan failed: {ex.Message}");
        }

        return removed;
    }

    private static ReleaseAsset? SelectWindowsZip(IReadOnlyList<ReleaseAsset> assets)
    {
        var zips = assets.Where(a => a.Name.EndsWith(".zip", StringComparison.OrdinalIgnoreCase)).ToList();
        return zips.FirstOrDefault(a => a.Name.Contains("win-x64", StringComparison.OrdinalIgnoreCase))
            ?? zips.FirstOrDefault(a => a.Name.Contains("ScarlettLauncher", StringComparison.OrdinalIgnoreCase))
            ?? zips.FirstOrDefault();
    }

    private static async Task<string?> ResolveSha256Async(
        ReleaseAsset asset,
        IReadOnlyList<ReleaseAsset> allAssets,
        CancellationToken ct)
    {
        if (asset.Sha256 is { Length: 64 } direct)
            return direct;

        ReleaseAsset? sumsAsset = allAssets.FirstOrDefault(a =>
            a.Name.Equals("SHA256SUMS.txt", StringComparison.OrdinalIgnoreCase));
        if (sumsAsset is null)
            return null;

        return ShaFromSums(await GitHubReleases.DownloadTextAsync(sumsAsset.Url, ct), asset.Name);
    }

    private static void ExtractSafely(string zipPath, string stageDir)
    {
        string root = Path.GetFullPath(stageDir);
        using var archive = ZipFile.OpenRead(zipPath);
        foreach (var entry in archive.Entries)
        {
            string target = Path.GetFullPath(Path.Combine(root, entry.FullName));
            if (!target.StartsWith(root, StringComparison.OrdinalIgnoreCase))
                throw new InvalidDataException($"Entrada zip fuera de destino: {entry.FullName}");

            if (string.IsNullOrEmpty(entry.Name))
            {
                Directory.CreateDirectory(target);
                continue;
            }

            Directory.CreateDirectory(Path.GetDirectoryName(target)!);
            entry.ExtractToFile(target, overwrite: true);
        }
    }

    private static string FindPayloadRoot(string stageDir)
    {
        if (File.Exists(Path.Combine(stageDir, ExeFileName)))
            return stageDir;

        var candidates = Directory.EnumerateFiles(stageDir, ExeFileName, SearchOption.AllDirectories)
            .Select(Path.GetDirectoryName)
            .Where(d => d is not null)
            .Distinct(StringComparer.OrdinalIgnoreCase)
            .ToList();

        if (candidates.Count == 1 && candidates[0] is string dir)
            return dir;

        throw new InvalidDataException($"El paquete de actualización no contiene {ExeFileName}.");
    }

    private static void SwapDirectoryWithRollback(string payloadRoot, string installDir, IProgress<string> log)
    {
        Directory.CreateDirectory(installDir);
        var renamed = new List<(string Target, string Backup)>();
        var created = new List<string>();

        try
        {
            foreach (string sourceFile in Directory.EnumerateFiles(payloadRoot, "*", SearchOption.AllDirectories))
            {
                string relative = Path.GetRelativePath(payloadRoot, sourceFile);
                string target = Path.Combine(installDir, relative);
                Directory.CreateDirectory(Path.GetDirectoryName(target)!);

                if (File.Exists(target))
                {
                    string backup = target + BackupSuffix;
                    if (File.Exists(backup))
                        File.Delete(backup);

                    File.Move(target, backup);
                    renamed.Add((target, backup));
                }

                created.Add(target); // before: a copy that fails halfway leaves a file to undo too
                File.Copy(sourceFile, target, overwrite: true);
            }
        }
        catch (Exception ex)
        {
            log.Report($"[scarlett] error durante actualización ({ex.Message}); revirtiendo cambios");
            Rollback(created, renamed, log);
            throw;
        }
    }

    private static void Rollback(
        IEnumerable<string> created,
        List<(string Target, string Backup)> renamed,
        IProgress<string> log)
    {
        foreach (string file in created)
        {
            TryDeleteFile(file, log);
        }

        for (int i = renamed.Count - 1; i >= 0; i--)
        {
            (string target, string backup) = renamed[i];
            try
            {
                if (File.Exists(backup) && !File.Exists(target))
                    File.Move(backup, target);
            }
            catch (Exception ex)
            {
                log.Report($"[scarlett] rollback warning for {target}: {ex.Message}");
            }
        }

        log.Report("[scarlett] update rolled back");
    }

    private static async Task<string> ComputeSha256Async(string path, CancellationToken ct)
    {
        await using var stream = File.OpenRead(path);
        byte[] hash = await SHA256.HashDataAsync(stream, ct);
        return Convert.ToHexString(hash);
    }

    private static void TryDeleteFile(string path, IProgress<string> log)
    {
        try
        {
            if (File.Exists(path))
                File.Delete(path);
        }
        catch (Exception ex)
        {
            log.Report($"[scarlett] temp cleanup skipped ({path}): {ex.Message}");
        }
    }

    private static void TryDeleteDirectory(string path, IProgress<string> log)
    {
        try
        {
            if (Directory.Exists(path))
                Directory.Delete(path, recursive: true);
        }
        catch (Exception ex)
        {
            log.Report($"[scarlett] staging cleanup skipped ({path}): {ex.Message}");
        }
    }
}
