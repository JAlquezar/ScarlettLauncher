using System.IO;
using System.Net.Http;
using System.Text.RegularExpressions;

namespace ScarlettLauncher.Services;

/// <summary>The steps between a published file and a port that starts.</summary>
public static class PortPackage
{
    public static bool IsProgram(string name) => name.EndsWith(".exe", StringComparison.OrdinalIgnoreCase);

    /// <summary>Downloads the file, or its parts one after another, and checks it against what its developer published.</summary>
    public static async Task DownloadAsync(
        ReleaseAsset asset, IReadOnlyList<ReleaseAsset> all, string temp, IProgress<string> log, IProgress<double> progress, CancellationToken ct)
    {
        IReadOnlyList<ReleaseAsset> parts = PartsOf(asset, all);
        if (parts.Count <= 1)
        {
            log.Report("[scarlett] " + I18n.F("str.ports.install_downloading_fmt", asset.Name, $"{asset.Size / 1048576.0:F1}"));
            await PortDownloader.DownloadAsync(asset, temp, progress, ct);
            await RunnerArchive.VerifyIntegrityAsync(asset, all, temp, log, ct);
            return;
        }

        await using FileStream whole = File.Create(temp);
        for (int i = 0; i < parts.Count; i++)
        {
            string piece = $"{temp}.{i:D3}";
            try
            {
                int done = i;
                log.Report("[scarlett] " + I18n.F("str.ports.install_downloading_fmt", parts[i].Name, $"{parts[i].Size / 1048576.0:F1}"));
                await PortDownloader.DownloadAsync(parts[i], piece, new Progress<double>(p => progress.Report((done + p) / parts.Count)), ct);
                await RunnerArchive.VerifyIntegrityAsync(parts[i], all, piece, log, ct);
                await using FileStream input = File.OpenRead(piece);
                await input.CopyToAsync(whole, ct);
            }
            finally
            {
                File.Delete(piece);
            }
        }
    }

    /// <summary><c>name.zip.001</c>, <c>.002</c>… are one file cut in pieces.</summary>
    public static IReadOnlyList<ReleaseAsset> PartsOf(ReleaseAsset asset, IReadOnlyList<ReleaseAsset> all)
    {
        Match first = Regex.Match(asset.Name, @"^(?<name>.+\.zip)\.0*1$", RegexOptions.IgnoreCase);
        if (!first.Success) return [asset];
        string name = first.Groups["name"].Value;
        return [.. all
            .Select(a => (Asset: a, Part: Regex.Match(a.Name, $@"^{Regex.Escape(name)}\.(\d{{1,3}})$", RegexOptions.IgnoreCase)))
            .Where(p => p.Part.Success)
            .OrderBy(p => int.Parse(p.Part.Groups[1].Value))
            .Select(p => p.Asset)];
    }

    /// <summary>A port that is one program: it takes the place its profile gives it.</summary>
    public static void PlaceProgram(RunnerProfile profile, string rootDir, string temp, string assetName, IProgress<string> log)
    {
        using (FileStream file = File.OpenRead(temp))
            if (file.ReadByte() != 'M' || file.ReadByte() != 'Z')
                throw new InvalidDataException(I18n.F("str.ports.err_not_program_fmt", assetName));

        string relative = profile.ExeRelativePath.Length > 0 ? profile.ExeRelativePath
            : profile.LauncherRelativePath.Length > 0 ? profile.LauncherRelativePath
            : Path.GetFileName(assetName);
        string target = Path.Combine(rootDir, relative);
        Directory.CreateDirectory(Path.GetDirectoryName(target)!);
        File.Copy(temp, target, overwrite: true);
        log.Report($"[scarlett] {relative}");
    }

    /// <summary>It needs the download, what is inside, and room for the shaders it makes the first time.</summary>
    public static void EnsureRoom(string runnerDir, ReleaseAsset asset)
    {
        string? root = Path.GetPathRoot(Path.GetFullPath(runnerDir));
        if (string.IsNullOrEmpty(root)) return;
        long needed = asset.Size * 3 + 512L * 1024 * 1024;
        long free;
        try
        {
            free = new DriveInfo(root).AvailableFreeSpace;
        }
        catch (Exception ex) when (ex is IOException or ArgumentException or UnauthorizedAccessException)
        {
            return;
        }
        if (free < needed)
            throw new IOException(I18n.F("str.ports.err_room_fmt", root, $"{needed / 1073741824.0:F1}", $"{free / 1073741824.0:F1}"));
    }

    /// <summary>Libraries that the package leaves out, from their makers. Only the first one is worth stopping for.</summary>
    public static async Task AddMissingRuntimesAsync(
        RunnerProfile profile, AppConfig config, IProgress<string> log, IProgress<double> progress, CancellationToken ct)
    {
        if (profile.Runtimes.Count == 0) return;
        bool nvidia = HardwareAdvisor.DetectHardware().Item1?.Name.Contains("NVIDIA", StringComparison.OrdinalIgnoreCase) != false;
        var missing = RuntimeComponentsService.InspectComponents(profile, config)
            .Where(c => !c.IsInstalled && profile.Runtimes.Contains(c.Id))
            .Where(c => nvidia || !(c.Id.StartsWith("dlss", StringComparison.Ordinal) || c.Id == "streamline"));
        foreach (RuntimeComponentStatus component in missing)
        {
            try
            {
                await RuntimeComponentsService.InstallComponentAsync(component.Id, profile, config, log, progress, ct);
            }
            catch (Exception ex) when (component.Id != "agility" && ex is IOException or HttpRequestException or InvalidDataException)
            {
                log.Report($"[components] {component.Title}: {ex.Message}");
            }
        }
    }

    /// <summary>
    /// A port added by hand comes without a description. Its engine is the program that reads the variables of the
    /// family; without one, the port is opened by its own launcher.
    /// </summary>
    public static async Task DescribeAsync(RunnerProfile profile, string rootDir, IProgress<string> log, CancellationToken ct)
    {
        string full = Path.GetFullPath(rootDir);
        var programs = Directory.EnumerateFiles(full, "*.exe", SearchOption.AllDirectories)
            .Where(p => !Regex.IsMatch(Path.GetFileName(p), "unins|setup|crash|redist|webview", RegexOptions.IgnoreCase))
            .Select(p => new FileInfo(p))
            .OrderBy(f => Path.GetRelativePath(full, f.FullName).Count(c => c is '\\' or '/'))
            .ThenByDescending(f => f.Length)
            .Take(12)
            .ToList();

        FileInfo? launcher = programs.FirstOrDefault(f => f.Name.Contains("launcher", StringComparison.OrdinalIgnoreCase));
        profile.LauncherRelativePath = launcher is null ? "" : Path.GetRelativePath(full, launcher.FullName);
        profile.ExeRelativePath = "";
        profile.EnvPrefix = "";
        profile.LaunchKind = "launcher";
        foreach (FileInfo program in programs.Where(p => p != launcher && p.Length > 4 * 1024 * 1024))
        {
            PortCapabilities found = await PortProbe.InspectAsync(program.FullName, "", ct);
            if (!found.RunsTitles) continue;
            profile.ExeRelativePath = Path.GetRelativePath(full, program.FullName);
            profile.EnvPrefix = found.Prefix;
            profile.LaunchKind = "larp";
            log.Report($"[scarlett] {profile.ExeRelativePath}: {found.Prefix}_*");
            return;
        }
        if (launcher is null && programs.Count > 0)
            profile.LauncherRelativePath = Path.GetRelativePath(full, programs[0].FullName);
        log.Report($"[scarlett] {profile.LauncherRelativePath}");
    }
}
