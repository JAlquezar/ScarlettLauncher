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
            throw new InvalidOperationException("El comando zip-logs solo está disponible para perfiles LarpCity.");

        string runnerRoot = LarpInstaller.RunnerRootDir(profile, config);
        string exe = LarpInstaller.ExePath(profile, config);
        if (!File.Exists(exe))
            throw new FileNotFoundException("No se encontró larp.exe.", exe);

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

        using var proc = Process.Start(info) ?? throw new InvalidOperationException("No se pudo ejecutar larp.exe zip-logs.");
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
        sb.AppendLine("## Scarlett Launcher · Resumen de diagnóstico");
        sb.AppendLine($"- **Launcher:** {LauncherUpdater.CurrentTag}");
        sb.AppendLine($"- **SO:** {Environment.OSVersion} (64-bit: {Environment.Is64BitOperatingSystem})");
        sb.AppendLine($"- **Port activo:** {active.Name} ({active.Id})");
        sb.AppendLine($"- **Versión runner:** {(LarpInstaller.IsInstalled(active, config) ? LarpInstaller.InstalledVersion(active, config) : "no instalado")}");
        sb.AppendLine($"- **Consola / FPS / Budget:** {config.ConsoleMode} / {config.FrameRate} fps / {config.StreamBudget}");
        sb.AppendLine($"- **Pantalla / Resolución / HDR:** {config.DisplayMode} / {(string.IsNullOrWhiteSpace(config.ResolutionOverride) ? "default" : config.ResolutionOverride)} / HDR={config.Hdr}");
        sb.AppendLine($"- **Modo seguro sin mods:** {config.DisableModsOnLaunch} (mods detectados: {installedModCount})");

        if (lastExit is not null)
        {
            sb.AppendLine($"- **Última salida:** código={lastExit.ExitCode?.ToString() ?? "null"}, manual={lastExit.StoppedByUser}, preload={lastExit.WasPreload}");
        }

        IReadOnlyList<DisplayInfo> displays = DisplayDetector.EnumerateDisplays();
        if (displays.Count > 0)
        {
            sb.AppendLine("- **Monitores:**");
            foreach (DisplayInfo d in displays)
                sb.AppendLine($"  - {d.Label}");
        }

        return sb.ToString();
    }
}
