using System.Globalization;
using System.Runtime.InteropServices;
using System.Text;
using System.Text.RegularExpressions;

namespace ScarlettLauncher.Services;

public sealed record LiveTelemetrySnapshot(bool Found, double? Fps, double? FrameMs, int? Draws, string RawTitle);

/// <summary>
/// Parses live FPS, frame-time (ms/frame), and draw counts from the game window title
/// without hooking or modifying game memory, plus formats play-time counters.
/// </summary>
public static partial class WindowTelemetry
{
    public static LiveTelemetrySnapshot ParseTitle(string? title)
    {
        if (string.IsNullOrWhiteSpace(title))
            return new LiveTelemetrySnapshot(false, null, null, null, string.Empty);

        double? fps = null;
        double? ms = null;
        int? draws = null;

        Match mFps = FpsRegex().Match(title);
        if (mFps.Success && double.TryParse(mFps.Groups[1].Value, NumberStyles.Float, CultureInfo.InvariantCulture, out double fVal))
            fps = fVal;

        Match mMs = FrameMsRegex().Match(title);
        if (mMs.Success && double.TryParse(mMs.Groups[1].Value, NumberStyles.Float, CultureInfo.InvariantCulture, out double msVal))
            ms = msVal;

        Match mDraws = DrawsRegex().Match(title);
        if (mDraws.Success && int.TryParse(mDraws.Groups[1].Value, NumberStyles.Integer, CultureInfo.InvariantCulture, out int dVal))
            draws = dVal;

        return new LiveTelemetrySnapshot(fps.HasValue || ms.HasValue || draws.HasValue, fps, ms, draws, title);
    }

    public static LiveTelemetrySnapshot ReadForProcess(int pid)
    {
        if (pid <= 0)
            return new LiveTelemetrySnapshot(false, null, null, null, string.Empty);

        LiveTelemetrySnapshot best = new(false, null, null, null, string.Empty);
        EnumWindows((hWnd, _) =>
        {
            GetWindowThreadProcessId(hWnd, out uint winPid);
            if (winPid != (uint)pid || !IsWindowVisible(hWnd))
                return true;

            var sb = new StringBuilder(512);
            if (GetWindowText(hWnd, sb, sb.Capacity) > 0)
            {
                LiveTelemetrySnapshot parsed = ParseTitle(sb.ToString());
                if (parsed.Found)
                {
                    best = parsed;
                    return false;
                }
            }
            return true;
        }, IntPtr.Zero);

        return best;
    }

    public static string FormatPlayTime(long totalSeconds)
    {
        if (totalSeconds < 60)
            return $"{Math.Max(0, totalSeconds)} s";
        TimeSpan ts = TimeSpan.FromSeconds(totalSeconds);
        int hours = (int)ts.TotalHours;
        return hours > 0 ? $"{hours} h {ts.Minutes} m" : $"{ts.Minutes} m";
    }

    [GeneratedRegex(@"(\d+(?:\.\d+)?)\s*fps", RegexOptions.IgnoreCase)]
    private static partial Regex FpsRegex();

    [GeneratedRegex(@"(\d+(?:\.\d+)?)\s*ms/frame", RegexOptions.IgnoreCase)]
    private static partial Regex FrameMsRegex();

    [GeneratedRegex(@"(\d+)\s*draws/frame", RegexOptions.IgnoreCase)]
    private static partial Regex DrawsRegex();

    private delegate bool EnumWindowsProc(IntPtr hWnd, IntPtr lParam);

    [DllImport("user32.dll")]
    private static extern bool EnumWindows(EnumWindowsProc lpEnumFunc, IntPtr lParam);

    [DllImport("user32.dll")]
    private static extern uint GetWindowThreadProcessId(IntPtr hWnd, out uint lpdwProcessId);

    [DllImport("user32.dll", CharSet = CharSet.Unicode)]
    private static extern int GetWindowText(IntPtr hWnd, StringBuilder lpString, int nMaxCount);

    [DllImport("user32.dll")]
    private static extern bool IsWindowVisible(IntPtr hWnd);
}
