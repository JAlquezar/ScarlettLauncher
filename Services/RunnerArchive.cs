using System.Diagnostics;
using System.IO;
using System.IO.Compression;
using System.Security.Cryptography;
using System.Text;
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
                throw new InvalidDataException(I18n.F("str.ports.err_size_fmt", downloaded, asset.Size));
        }

        string? expectedSha = await ResolveSha256Async(asset, allAssets, ct);
        if (!string.IsNullOrWhiteSpace(expectedSha))
        {
            string actual = await Sha256Async(tempZip, ct);
            if (!actual.Equals(expectedSha, StringComparison.OrdinalIgnoreCase))
                throw new InvalidDataException(I18n.T("str.ports.err_sha"));

            log.Report("[scarlett] " + I18n.T("str.ports.install_checked"));
        }
        else
        {
            log.Report("[scarlett] " + I18n.T("str.ports.install_checked_size"));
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
            // Some packages are made with "\\" between folders, which .NET takes as part of the name.
            string relName = entry.FullName.Replace('\\', '/');
            if (!string.IsNullOrEmpty(stripPrefix) && relName.StartsWith(stripPrefix, StringComparison.Ordinal))
                relName = relName[stripPrefix.Length..];

            if (string.IsNullOrWhiteSpace(relName))
                continue;

            string target = Path.GetFullPath(Path.Combine(destFull, relName));
            if (!target.StartsWith(destFull.TrimEnd(Path.DirectorySeparatorChar) + Path.DirectorySeparatorChar, StringComparison.OrdinalIgnoreCase))
                throw new InvalidDataException($"Zip entry escapes the runner folder: {entry.FullName}");

            if (relName.EndsWith('/'))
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

        log.Report("[scarlett] " + I18n.F("str.ports.install_files_fmt", files, kept));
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
            a.Name.Equals("SHA256SUMS.txt", StringComparison.OrdinalIgnoreCase)
            || a.Name.Equals("SHA256SUMS", StringComparison.OrdinalIgnoreCase));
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

    public static async Task EnsureBundledRuntimesAsync(string rootDir, IProgress<string> log, CancellationToken ct)
    {
        string scriptPath = Path.Combine(rootDir, "scripts", "get-runtimes.ps1");
        if (!File.Exists(scriptPath))
            return;

        string[] coreFiles =
        [
            Path.Combine(rootDir, "D3D12", "D3D12Core.dll"),
            Path.Combine(rootDir, "SDL3.dll"),
            Path.Combine(rootDir, "dlss", "nvngx_dlss.dll"),
            Path.Combine(rootDir, "streamline", "sl.interposer.dll"),
            Path.Combine(rootDir, "mfg", "MFGUnlocker.dll"),
            Path.Combine(rootDir, "fsr", "amd_fidelityfx_loader_dx12.dll"),
        ];

        if (coreFiles.All(File.Exists))
        {
            log.Report("[scarlett] " + I18n.T("str.ports.install_libraries_present"));
            return;
        }

        log.Report("[scarlett] " + I18n.T("str.ports.install_libraries"));

        string psExe = Path.Combine(
            Environment.GetFolderPath(Environment.SpecialFolder.System),
            "WindowsPowerShell", "v1.0", "powershell.exe");
        if (!File.Exists(psExe))
            psExe = "powershell.exe";

        var psi = new ProcessStartInfo(psExe)
        {
            WorkingDirectory = rootDir,
            UseShellExecute = false,
            CreateNoWindow = true,
            RedirectStandardOutput = true,
            RedirectStandardError = true,
            StandardOutputEncoding = Encoding.UTF8,
            StandardErrorEncoding = Encoding.UTF8,
        };
        psi.ArgumentList.Add("-NoProfile");
        psi.ArgumentList.Add("-ExecutionPolicy");
        psi.ArgumentList.Add("Bypass");
        psi.ArgumentList.Add("-File");
        psi.ArgumentList.Add(scriptPath);
        psi.ArgumentList.Add("-Destination");
        psi.ArgumentList.Add(rootDir);

        using var proc = new Process { StartInfo = psi };
        proc.OutputDataReceived += (_, e) => { if (!string.IsNullOrWhiteSpace(e.Data)) log.Report($"[runtimes] {e.Data}"); };
        proc.ErrorDataReceived += (_, e) => { if (!string.IsNullOrWhiteSpace(e.Data)) log.Report($"[runtimes!] {e.Data}"); };

        if (!proc.Start())
            throw new InvalidOperationException(I18n.T("str.ports.err_powershell"));

        proc.BeginOutputReadLine();
        proc.BeginErrorReadLine();

        using CancellationTokenRegistration reg = ct.Register(() =>
        {
            try
            {
                if (!proc.HasExited)
                    proc.Kill(entireProcessTree: true);
            }
            catch
            {
                // Ignore race if process exited right as cancellation fired.
            }
        });

        await proc.WaitForExitAsync(ct);

        if (proc.ExitCode != 0)
        {
            throw new InvalidOperationException(
                $"La descarga verificada de runtimes falló (código {proc.ExitCode}). Puedes reintentar pulsando Instalar / Reparar.");
        }

        log.Report("[scarlett] " + I18n.T("str.ports.install_libraries_ready"));
    }

    private static async Task<string> Sha256Async(string path, CancellationToken ct)
    {
        await using var stream = File.OpenRead(path);
        byte[] hash = await SHA256.HashDataAsync(stream, ct);
        return Convert.ToHexString(hash);
    }
}
