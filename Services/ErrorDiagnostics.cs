using System.IO;
using System.Text;

namespace ScarlettLauncher.Services;

public enum DiagnosticSeverity
{
    Info,
    Success,
    Warning,
    Error
}

public sealed record DiagnosticResult(
    DiagnosticSeverity Severity,
    string Title,
    string Explanation,
    string ActionSteps);

/// <summary>
/// Translates LarpCity exit codes, live log lines, and <c>crashes.log</c> offsets into actionable
/// Spanish guidance for the player.
/// </summary>
public static class ErrorDiagnostics
{
    /// <param name="fall">What the plugin wrote about this time, if it did: it knows more than the exit code.</param>
    public static DiagnosticResult Diagnose(RunnerExitInfo exit, IReadOnlyList<string> recentLogLines, string larpDir, PluginFall? fall = null, string? dataDir = null)
    {
        if (exit.StoppedByUser)
        {
            return new DiagnosticResult(
                DiagnosticSeverity.Info,
                I18n.T("str.fall.stopped"),
                I18n.T("str.fall.stopped_why"),
                I18n.T("str.fall.stopped_do"));
        }

        if (exit.ExitCode == 0)
        {
            return exit.WasPreload
                ? new DiagnosticResult(
                    DiagnosticSeverity.Success,
                    I18n.T("str.fall.preload_ok"),
                    I18n.T("str.fall.preload_ok_why"),
                    I18n.T("str.fall.preload_ok_do"))
                : new DiagnosticResult(
                    DiagnosticSeverity.Success,
                    I18n.T("str.fall.ok"),
                    I18n.T("str.fall.ok_why"),
                    string.Empty);
        }

        string joinedLogs = string.Join("\n", recentLogLines);
        int? code = exit.ExitCode;

        if (code is -2005270523 or -2005270522)
        {
            string hex = code == -2005270523 ? "0x887A0005" : "0x887A0006";
            return new DiagnosticResult(
                DiagnosticSeverity.Error,
                I18n.F("str.fall.gpu_fmt", hex),
                I18n.T("str.fall.gpu_why"),
                I18n.T("str.fall.gpu_do"));
        }

        if (fall is not null && !exit.WasPreload && code != -2147483645)
            return PluginFallLog.Explain(fall);

        if (code == -1073741819)
        {
            if (exit.WasPreload)
            {
                return new DiagnosticResult(
                    DiagnosticSeverity.Error,
                    I18n.T("str.fall.preload_memory"),
                    I18n.T("str.fall.preload_memory_why"),
                    I18n.T("str.fall.preload_memory_do"));
            }

            return new DiagnosticResult(
                DiagnosticSeverity.Error,
                I18n.T("str.fall.access"),
                I18n.T("str.fall.access_why"),
                I18n.T("str.fall.access_do"));
        }

        if (code == -1073740791 || joinedLogs.Contains("WaterTarget", StringComparison.OrdinalIgnoreCase))
        {
            if (exit.WasPreload)
            {
                return new DiagnosticResult(
                    DiagnosticSeverity.Error,
                    I18n.T("str.fall.preload_commit"),
                    I18n.T("str.fall.preload_commit_why"),
                    I18n.T("str.fall.preload_commit_do"));
            }

            return new DiagnosticResult(
                DiagnosticSeverity.Error,
                I18n.T("str.fall.texture"),
                I18n.T("str.fall.texture_why"),
                I18n.T("str.fall.texture_do"));
        }

        if (code == 78 || joinedLogs.Contains("unsupported GPU", StringComparison.OrdinalIgnoreCase))
        {
            return new DiagnosticResult(
                DiagnosticSeverity.Error,
                I18n.T("str.fall.no_dxr"),
                I18n.T("str.fall.no_dxr_why"),
                I18n.T("str.fall.no_dxr_do"));
        }

        if (code == -2147483645)
            return DiagnoseBreakpoint(dataDir ?? Path.Combine(larpDir, "data"), fall);

        if (joinedLogs.Contains("no replacement shaders", StringComparison.OrdinalIgnoreCase))
        {
            return new DiagnosticResult(
                DiagnosticSeverity.Error,
                I18n.T("str.fall.no_shaders"),
                I18n.T("str.fall.no_shaders_why"),
                I18n.T("str.fall.no_shaders_do"));
        }

        string codeDisplay = code is int c
            ? $"{c} (0x{unchecked((uint)c):X8})"
            : I18n.T("str.fall.unknown_code");

        return new DiagnosticResult(
            DiagnosticSeverity.Error,
            I18n.F("str.fall.other_fmt", codeDisplay),
            I18n.T("str.fall.other_why"),
            I18n.T("str.fall.other_do"));
    }

    private static DiagnosticResult DiagnoseBreakpoint(string dataDir, PluginFall? fall)
    {
        string tail = ReadCrashLogTail(Path.Combine(dataDir, "7952987A", "crashes.log"));

        if (tail.Contains("+0x3e42541", StringComparison.OrdinalIgnoreCase))
        {
            return new DiagnosticResult(
                DiagnosticSeverity.Error,
                I18n.T("str.fall.ttdb"),
                I18n.T("str.fall.ttdb_why"),
                I18n.T("str.fall.ttdb_do"));
        }

        if (tail.Contains("+0x247af2d", StringComparison.OrdinalIgnoreCase))
        {
            return new DiagnosticResult(
                DiagnosticSeverity.Error,
                I18n.T("str.fall.resolution"),
                I18n.T("str.fall.resolution_why"),
                I18n.T("str.fall.resolution_do"));
        }

        if (tail.Contains("+0x2219650", StringComparison.OrdinalIgnoreCase))
        {
            return new DiagnosticResult(
                DiagnosticSeverity.Error,
                I18n.T("str.fall.dlaa"),
                I18n.T("str.fall.dlaa_why"),
                I18n.T("str.fall.dlaa_do"));
        }

        if (tail.Contains("+0x2237178", StringComparison.OrdinalIgnoreCase)
            || tail.Contains("+0x2237320", StringComparison.OrdinalIgnoreCase))
        {
            return new DiagnosticResult(
                DiagnosticSeverity.Error,
                I18n.T("str.fall.rpf_mount"),
                I18n.T("str.fall.rpf_mount_why"),
                I18n.T("str.fall.rpf_mount_do"));
        }

        if (tail.Contains("+0x1ce6e13", StringComparison.OrdinalIgnoreCase)
            || tail.Contains("+0x29defb1", StringComparison.OrdinalIgnoreCase))
        {
            return new DiagnosticResult(
                DiagnosticSeverity.Error,
                I18n.T("str.fall.rpf_broken"),
                I18n.T("str.fall.rpf_broken_why"),
                I18n.T("str.fall.rpf_broken_do"));
        }

        // The same place closes the game after thirty seconds of loading and after a lock that never opens.
        if (fall is not null)
            return PluginFallLog.Explain(fall);

        if (tail.Contains("+0x2215c35", StringComparison.OrdinalIgnoreCase)
            || tail.Contains("+0x23cf683", StringComparison.OrdinalIgnoreCase))
        {
            return new DiagnosticResult(
                DiagnosticSeverity.Warning,
                I18n.T("str.fall.watchdog"),
                I18n.T("str.fall.watchdog_why"),
                I18n.T("str.fall.watchdog_do"));
        }

        return new DiagnosticResult(
            DiagnosticSeverity.Error,
            I18n.T("str.fall.breakpoint"),
            I18n.T("str.fall.breakpoint_why"),
            I18n.T("str.fall.breakpoint_do"));
    }

    private static string ReadCrashLogTail(string path)
    {
        if (!File.Exists(path))
            return string.Empty;

        try
        {
            const int maxBytes = 4096;
            using var stream = new FileStream(path, FileMode.Open, FileAccess.Read, FileShare.ReadWrite);
            long start = Math.Max(0, stream.Length - maxBytes);
            stream.Seek(start, SeekOrigin.Begin);
            using var reader = new StreamReader(stream, Encoding.UTF8, detectEncodingFromByteOrderMarks: true);
            return reader.ReadToEnd();
        }
        catch
        {
            return string.Empty;
        }
    }
}
