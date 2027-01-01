using System.Diagnostics;
using System.IO;
using System.Text;

namespace ScarlettLauncher.Services;

/// <summary>
/// Diagnostic helpers: packages LarpCity logs via <c>larp.exe zip-logs</c> and builds
/// a paste-ready system summary for troubleshooting.
/// </summary>
public static class DiagnosticsTools
{
    public static async Task<string?> GenerateLarpLogsZipAsync(
        RunnerProfile profile,
        AppConfig config,
        IProgress<string> log,
        CancellationToken ct)
    {
        if (!profile.IsLarpCompatible)
            throw new InvalidOperationException(I18n.T("str.err.ziplogs_larp"));

        string runnerRoot = LarpInstaller.RunnerRootDir(profile, config);
        string exe = LarpInstaller.ExePath(profile, config);
        if (!File.Exists(exe))
            throw new FileNotFoundException(I18n.T("str.err.no_larp"), exe);

        var info = new ProcessStartInfo(exe)
        {
            WorkingDirectory = runnerRoot,
            UseShellExecute = false,
            CreateNoWindow = true,
            RedirectStandardOutput = true,
            RedirectStandardError = true,
            StandardOutputEncoding = Encoding.UTF8,
            StandardErrorEncoding = Encoding.UTF8,
        };
        info.ArgumentList.Add("zip-logs");

        using var proc = Process.Start(info) ?? throw new InvalidOperationException(I18n.T("str.err.ziplogs_run"));
        string stdout = await proc.StandardOutput.ReadToEndAsync(ct);
        string stderr = await proc.StandardError.ReadToEndAsync(ct);
        await proc.WaitForExitAsync(ct);

        if (!string.IsNullOrWhiteSpace(stdout)) log.Report(stdout.Trim());
        if (!string.IsNullOrWhiteSpace(stderr)) log.Report(stderr.Trim());

        string logsDir = Path.Combine(runnerRoot, "logs");
        if (!Directory.Exists(logsDir))
            return null;

        return Directory.EnumerateFiles(logsDir, "larp-logs-*.zip", SearchOption.TopDirectoryOnly)
            .OrderByDescending(File.GetLastWriteTimeUtc)
            .FirstOrDefault();
    }

    public static string BuildSystemSummary(
        AppConfig config,
        RunnerProfile active,
        int installedModCount,
        RunnerExitInfo? lastExit)
    {
        var sb = new StringBuilder();
        sb.AppendLine("## Scarlett Launcher · Diagnostic summary");
        sb.AppendLine($"- **Launcher:** {LauncherUpdater.CurrentTag}");
        sb.AppendLine($"- **System:** {Environment.OSVersion} (64-bit: {Environment.Is64BitOperatingSystem})");
        sb.AppendLine($"- **Active port:** {active.Name} ({active.Id})");
        sb.AppendLine($"- **Runner version:** {(LarpInstaller.IsInstalled(active, config) ? LarpInstaller.InstalledVersion(active, config) : "not installed")}");
        sb.AppendLine($"- **Console / FPS / Budget:** {config.ConsoleMode} / {config.FrameRate} fps / {config.StreamBudget}");
        sb.AppendLine($"- **Screen / Resolution / HDR:** {config.DisplayMode} / {(string.IsNullOrWhiteSpace(config.ResolutionOverride) ? "default" : config.ResolutionOverride)} / HDR={config.Hdr}");
        sb.AppendLine($"- **Safe mode without mods:** {config.DisableModsOnLaunch} (mods found: {installedModCount})");

        if (lastExit is not null)
        {
            sb.AppendLine($"- **Last exit:** code={lastExit.ExitCode?.ToString() ?? "null"}, manual={lastExit.StoppedByUser}, preload={lastExit.WasPreload}");
        }

        IReadOnlyList<DisplayInfo> displays = DisplayDetector.EnumerateDisplays();
        if (displays.Count > 0)
        {
            sb.AppendLine("- **Monitors:**");
            foreach (DisplayInfo d in displays)
                sb.AppendLine($"  - {d.Label}");
        }

        return sb.ToString();
    }
}
