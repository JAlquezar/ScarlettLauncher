using System.Diagnostics;
using System.IO;
using System.Runtime.InteropServices;
using System.Text;
using Microsoft.Win32;

namespace ScarlettLauncher.Services;

public enum ReadinessStatus
{
    Ok,
    Warn,
    Bad,
    Info,
}

public sealed record ReadinessCheck(
    string Id,
    string Title,
    ReadinessStatus Status,
    string Detail,
    string? FixActionLabel = null,
    bool RequiresAdmin = false,
    bool NeedsReboot = false);

public sealed record ReadinessReport(
    DateTimeOffset ScannedAtLocal,
    string SummaryLine,
    IReadOnlyList<ReadinessCheck> Checks);

/// <summary>
/// Clean-room Windows PC & GPU readiness scanner with 1-click remediations for driver shader heap,
/// pagefile commit headroom, HAGS, High-Performance GPU preference, VC++ runtime, Defender exclusions,
/// and VRAM preset matching.
/// </summary>
public static partial class SystemReadinessService
{
    private const string DisplayClassKey = @"SYSTEM\CurrentControlSet\Control\Class\{4d36e968-e325-11ce-bfc1-08002be10318}";
    private const string MemoryManagementKey = @"SYSTEM\CurrentControlSet\Control\Session Manager\Memory Management";
    private const string GraphicsDriversKey = @"SYSTEM\CurrentControlSet\Control\GraphicsDrivers";
    private const string UserGpuPrefKey = @"Software\Microsoft\DirectX\UserGpuPreferences";
    private const string DefenderExclusionsKey = @"SOFTWARE\Microsoft\Windows Defender\Exclusions\Paths";

    public static Task<ReadinessReport> ScanAsync(AppConfig config, RunnerProfile active, CancellationToken ct) =>
        Task.Run(() => ScanCore(config, active, ct), ct);

    private static ReadinessReport ScanCore(AppConfig config, RunnerProfile active, CancellationToken ct)
    {
        var checks = new List<ReadinessCheck>();
        (GpuInfo? gpu, _) = HardwareAdvisor.DetectHardware();
        bool isNvidia = IsNvidiaGpu(gpu);
        bool isAmd = IsAmdGpu(gpu);
        string exePath = LarpInstaller.ExePath(active, config);
        string runnerRoot = LarpInstaller.RunnerRootDir(active, config);

        checks.Add(CheckGpu(gpu, isNvidia, isAmd, config));
        if (isNvidia)
            checks.Add(CheckNvidiaDriver());

        if (isNvidia && active.NvProfileCommand.Length > 0 && File.Exists(exePath))
            checks.Add(CheckNvProfile(exePath, runnerRoot, active.NvProfileCommand));

        long ramBytes = ReadTotalPhysicalMemoryBytes();
        checks.Add(CheckPagefile(ramBytes));

        if (isNvidia)
            checks.Add(CheckHags());

        if (File.Exists(exePath))
            checks.Add(CheckGpuPreference(exePath));

        checks.Add(CheckVcRedist());
        checks.Add(EvaluateWebView2(WebView2Version()));
        checks.Add(CheckDefenderExclusions(runnerRoot, config.GameDir));
        checks.Add(CheckMemoryAndDisk(ramBytes, config.GameDir, config.RunnerDir));

        if (gpu is not null)
            checks.Add(CheckVramPreset(gpu, config));

        checks.Add(CheckConflictingOverlays());
        checks.Add(CheckGameAndShaders(config, active));
        checks.Add(PluginCopies.Check(active, config));

        int ok = checks.Count(c => c.Status == ReadinessStatus.Ok);
        int warn = checks.Count(c => c.Status == ReadinessStatus.Warn);
        int bad = checks.Count(c => c.Status == ReadinessStatus.Bad);
        string summary = I18n.F("str.ready.summary_fmt", ok, warn, bad);
        return new ReadinessReport(DateTimeOffset.Now, summary, checks);
    }

    public static bool TryParseNvidiaDriverVersion(string? raw, out int major, out int minor)
    {
        major = 0;
        minor = 0;
        if (string.IsNullOrWhiteSpace(raw))
            return false;

        string[] parts = raw.Trim().Split('.');
        if (parts.Length < 4
            || !int.TryParse(parts[^2], out int c)
            || !int.TryParse(parts[^1], out int d)
            || c < 0 || d < 0 || d > 9999)
        {
            return false;
        }

        major = (c % 10) * 100 + (d / 100);
        minor = d % 100;
        return major >= 100;
    }

    public static (ReadinessStatus Status, string Detail, bool CanFix) EvaluatePagefile(
        string[]? pagingFiles,
        long ramBytes,
        long freeBytesOnSysDrive)
    {
        if (pagingFiles is null || pagingFiles.Length == 0 || pagingFiles.All(string.IsNullOrWhiteSpace))
            return (ReadinessStatus.Bad, I18n.T("str.ready.pagefile_off"), true);

        bool hasManaged = pagingFiles.Any(line =>
        {
            string trimmed = line.Trim();
            if (trimmed.StartsWith("?:", StringComparison.OrdinalIgnoreCase))
                return true;
            string[] cols = trimmed.Split(' ', StringSplitOptions.RemoveEmptyEntries);
            return cols.Length == 1 || (cols.Length >= 3 && cols[1] == "0" && cols[2] == "0");
        });

        double freeGb = freeBytesOnSysDrive / 1073741824.0;
        if (hasManaged)
        {
            if (freeBytesOnSysDrive > 0 && freeGb < 20.0)
                return (ReadinessStatus.Warn, I18n.F("str.ready.pagefile_low_fmt", freeGb), false);

            return (ReadinessStatus.Ok, I18n.T("str.ready.pagefile_auto"), false);
        }

        long maxCustomMb = 0;
        foreach (string line in pagingFiles)
        {
            string[] cols = line.Trim().Split(' ', StringSplitOptions.RemoveEmptyEntries);
            if (cols.Length >= 3 && long.TryParse(cols[2], out long maxMb))
                maxCustomMb += maxMb;
        }

        long ramMb = Math.Max(0, ramBytes / (1024 * 1024));
        long wantedMb = Math.Max(16 * 1024, (36 * 1024) - ramMb);
        if (maxCustomMb >= wantedMb)
            return (ReadinessStatus.Ok, I18n.F("str.ready.pagefile_fixed_fmt", maxCustomMb / 1024.0), false);

        return (ReadinessStatus.Warn,
            I18n.F("str.ready.pagefile_small_fmt", maxCustomMb / 1024.0, wantedMb / 1024.0),
            true);
    }

    private static ReadinessCheck CheckGpu(GpuInfo? gpu, bool isNvidia, bool isAmd, AppConfig config)
    {
        if (gpu is null)
            return new ReadinessCheck("gpu", "GPU DXGI", ReadinessStatus.Info, I18n.T("str.ready.gpu_unknown"));

        string tag = isNvidia ? "NVIDIA" : isAmd ? "AMD" : "Other";
        bool gpuMismatch = (isNvidia && config.ActiveRunnerId.Contains("amd", StringComparison.OrdinalIgnoreCase))
            || (isAmd && config.ActiveRunnerId.Contains("nvidia", StringComparison.OrdinalIgnoreCase));
        if (gpuMismatch)
        {
            return new ReadinessCheck("gpu", I18n.T("str.ready.gpu"), ReadinessStatus.Warn,
                I18n.F("str.ready.gpu_other_fmt", gpu.Name, gpu.VramGb, config.ActiveRunnerId));
        }

        return new ReadinessCheck("gpu", I18n.F("str.ready.gpu_fmt", tag), ReadinessStatus.Ok, $"{gpu.Name} · {gpu.VramGb} GB VRAM.");
    }

    private static ReadinessCheck CheckNvidiaDriver()
    {
        try
        {
            using RegistryKey? classKey = Registry.LocalMachine.OpenSubKey(DisplayClassKey);
            if (classKey is not null)
            {
                foreach (string subName in classKey.GetSubKeyNames())
                {
                    if (!subName.StartsWith("0", StringComparison.Ordinal))
                        continue;
                    using RegistryKey? sub = classKey.OpenSubKey(subName);
                    string? desc = sub?.GetValue("DriverDesc") as string;
                    string? ver = sub?.GetValue("DriverVersion") as string;
                    if (!string.IsNullOrWhiteSpace(desc)
                        && desc.Contains("NVIDIA", StringComparison.OrdinalIgnoreCase)
                        && TryParseNvidiaDriverVersion(ver, out int maj, out int min))
                    {
                        bool recent = maj > 572 || (maj == 572 && min >= 16);
                        return recent
                            ? new ReadinessCheck("nvidia_driver", "Driver NVIDIA", ReadinessStatus.Ok, I18n.F("str.ready.driver_ok_fmt", maj, min, desc))
                            : new ReadinessCheck("nvidia_driver", "Driver NVIDIA", ReadinessStatus.Warn, I18n.F("str.ready.driver_old_fmt", maj, min));
                    }
                }
            }
        }
        catch { /* ignore registry permission limits */ }

        return new ReadinessCheck("nvidia_driver", "Driver NVIDIA", ReadinessStatus.Info, I18n.T("str.ready.driver_unknown"));
    }

    private static ReadinessCheck CheckNvProfile(string exePath, string runnerRoot, string command)
    {
        bool isVodka = command == "nvprofile";
        try
        {
            var psi = new ProcessStartInfo(exePath, command)
            {
                WorkingDirectory = runnerRoot,
                UseShellExecute = false,
                CreateNoWindow = true,
                RedirectStandardOutput = true,
                RedirectStandardError = true,
            };
            using Process? p = Process.Start(psi);
            if (p is null)
                return new ReadinessCheck("nv_profile", I18n.T("str.ready.heap"), ReadinessStatus.Info, I18n.T("str.ready.heap_ask"));

            string output = p.StandardOutput.ReadToEnd() + "\n" + p.StandardError.ReadToEnd();
            if (!p.WaitForExit(5000))
            {
                try { p.Kill(); } catch { /* timeout kill */ }
                return new ReadinessCheck("nv_profile", I18n.T("str.ready.heap"), ReadinessStatus.Info, I18n.T("str.ready.heap_late"));
            }

            if (isVodka)
            {
                return p.ExitCode switch
                {
                    0 or 3 => new ReadinessCheck("nv_profile", I18n.T("str.ready.heap"), ReadinessStatus.Ok, I18n.T("str.ready.heap_ok")),
                    2 => new ReadinessCheck("nv_profile", I18n.T("str.ready.heap"), ReadinessStatus.Warn,
                        I18n.T("str.ready.heap_small"), I18n.T("str.ready.heap_fix"), RequiresAdmin: true),
                    _ => new ReadinessCheck("nv_profile", I18n.T("str.ready.heap"), ReadinessStatus.Info, I18n.F("str.ready.heap_code_fmt", p.ExitCode)),
                };
            }

            bool configured = output.Contains("2048", StringComparison.Ordinal) || output.Contains("1024", StringComparison.Ordinal);
            return configured
                ? new ReadinessCheck("nv_profile", I18n.T("str.ready.heap"), ReadinessStatus.Ok, I18n.F("str.ready.heap_found_fmt", Path.GetFileName(exePath)))
                : new ReadinessCheck("nv_profile", I18n.T("str.ready.heap"), ReadinessStatus.Warn,
                    I18n.T("str.ready.heap_larp"), I18n.T("str.ready.heap_fix_mb"), RequiresAdmin: true);
        }
        catch
        {
            return new ReadinessCheck("nv_profile", I18n.T("str.ready.heap"), ReadinessStatus.Info, I18n.T("str.ready.heap_unknown"));
        }
    }

    private static ReadinessCheck CheckPagefile(long ramBytes)
    {
        try
        {
            using RegistryKey? key = Registry.LocalMachine.OpenSubKey(MemoryManagementKey);
            string[]? entries = key?.GetValue("PagingFiles") as string[];
            string sysDrive = Path.GetPathRoot(Environment.SystemDirectory) ?? "C:\\";
            long freeBytes = new DriveInfo(sysDrive).AvailableFreeSpace;
            (ReadinessStatus status, string detail, bool canFix) = EvaluatePagefile(entries, ramBytes, freeBytes);
            return new ReadinessCheck("pagefile", I18n.T("str.ready.pagefile"), status, detail,
                canFix ? I18n.T("str.ready.pagefile_fix") : null, RequiresAdmin: canFix, NeedsReboot: canFix);
        }
        catch
        {
            return new ReadinessCheck("pagefile", I18n.T("str.ready.pagefile"), ReadinessStatus.Info, I18n.T("str.ready.pagefile_unknown"));
        }
    }

    private static ReadinessCheck CheckHags()
    {
        try
        {
            using RegistryKey? key = Registry.LocalMachine.OpenSubKey(GraphicsDriversKey);
            int? mode = key?.GetValue("HwSchMode") as int?;
            return mode switch
            {
                2 => new ReadinessCheck("hags", "HAGS (Hardware GPU Scheduling)", ReadinessStatus.Ok, I18n.T("str.ready.hags_on")),
                1 => new ReadinessCheck("hags", "HAGS (Hardware GPU Scheduling)", ReadinessStatus.Warn,
                    I18n.T("str.ready.hags_off"), I18n.T("str.ready.hags_fix"), RequiresAdmin: true, NeedsReboot: true),
                _ => new ReadinessCheck("hags", "HAGS (Hardware GPU Scheduling)", ReadinessStatus.Info, I18n.T("str.ready.hags_default")),
            };
        }
        catch
        {
            return new ReadinessCheck("hags", "HAGS (Hardware GPU Scheduling)", ReadinessStatus.Info, I18n.T("str.ready.hags_unknown"));
        }
    }

    private static ReadinessCheck CheckGpuPreference(string exePath)
    {
        try
        {
            using RegistryKey? key = Registry.CurrentUser.OpenSubKey(UserGpuPrefKey);
            string? val = key?.GetValue(Path.GetFullPath(exePath)) as string;
            bool ok = !string.IsNullOrEmpty(val) && val.Contains("GpuPreference=2", StringComparison.OrdinalIgnoreCase);
            return ok
                ? new ReadinessCheck("gpu_pref", I18n.T("str.ready.gpu_pref"), ReadinessStatus.Ok, I18n.F("str.ready.gpu_pref_ok_fmt", Path.GetFileName(exePath)))
                : new ReadinessCheck("gpu_pref", I18n.T("str.ready.gpu_pref"), ReadinessStatus.Warn,
                    I18n.F("str.ready.gpu_pref_no_fmt", Path.GetFileName(exePath)), I18n.T("str.ready.gpu_pref_fix"), RequiresAdmin: false);
        }
        catch
        {
            return new ReadinessCheck("gpu_pref", I18n.T("str.ready.gpu_pref"), ReadinessStatus.Info, I18n.T("str.ready.gpu_pref_unknown"));
        }
    }

    private static ReadinessCheck CheckVcRedist()
    {
        bool dllOk = File.Exists(Path.Combine(Environment.SystemDirectory, "vcruntime140_1.dll"));
        bool regOk = false;
        try
        {
            using RegistryKey? key = Registry.LocalMachine.OpenSubKey(@"SOFTWARE\Microsoft\VisualStudio\14.0\VC\Runtimes\x64");
            regOk = key?.GetValue("Installed") is int i && i == 1;
        }
        catch { /* ignore */ }

        return (dllOk || regOk)
            ? new ReadinessCheck("vcredist", "Visual C++ Redistributable x64", ReadinessStatus.Ok, I18n.T("str.ready.vc_ok"))
            : new ReadinessCheck("vcredist", "Visual C++ Redistributable x64", ReadinessStatus.Bad,
                I18n.T("str.ready.vc_missing"), I18n.T("str.ready.vc_fix"), RequiresAdmin: true);
    }

    /// <summary>The version of the WebView2 of Windows, or null. It draws the pages of the resources, and Windows keeps it up to date.</summary>
    public static string? WebView2Version()
    {
        const string client = @"Microsoft\EdgeUpdate\Clients\{F3017226-FE2A-4295-8BDF-00C3A9A7E4C5}";
        foreach ((RegistryKey root, string path) in new[] { (Registry.LocalMachine, @"SOFTWARE\WOW6432Node\" + client), (Registry.LocalMachine, @"SOFTWARE\" + client), (Registry.CurrentUser, @"Software\" + client) })
        {
            try
            {
                using RegistryKey? key = root.OpenSubKey(path);
                if (key?.GetValue("pv") is string version && version.Length > 0 && version != "0.0.0.0") return version;
            }
            catch (Exception ex) when (ex is System.Security.SecurityException or UnauthorizedAccessException or IOException)
            {
                // It cannot be read there: the next place decides.
            }
        }
        return null;
    }

    public static ReadinessCheck EvaluateWebView2(string? version) => version is not null
        ? new ReadinessCheck("webview2", "Microsoft Edge WebView2", ReadinessStatus.Ok, I18n.F("str.ready.webview_ok_fmt", version))
        : new ReadinessCheck("webview2", "Microsoft Edge WebView2", ReadinessStatus.Warn,
            I18n.T("str.ready.webview_missing"), I18n.T("str.ready.webview_fix"));

    private static ReadinessCheck CheckDefenderExclusions(string runnerRoot, string gameDir)
    {
        try
        {
            using RegistryKey? key = Registry.LocalMachine.OpenSubKey(DefenderExclusionsKey);
            string[] names = key?.GetValueNames() ?? Array.Empty<string>();
            if (names.Length > 0)
            {
                bool hasRunner = names.Any(n => runnerRoot.StartsWith(n.TrimEnd('\\'), StringComparison.OrdinalIgnoreCase));
                bool hasGame = string.IsNullOrWhiteSpace(gameDir)
                    || names.Any(n => gameDir.StartsWith(n.TrimEnd('\\'), StringComparison.OrdinalIgnoreCase));
                if (hasRunner && hasGame)
                    return new ReadinessCheck("defender", I18n.T("str.ready.defender"), ReadinessStatus.Ok, I18n.T("str.ready.defender_ok"));
            }
        }
        catch
        {
            // Tamper protection restricts reading Exclusions\Paths without elevation.
        }

        return new ReadinessCheck("defender", I18n.T("str.ready.defender"), ReadinessStatus.Info,
            I18n.T("str.ready.defender_better"),
            I18n.T("str.ready.defender_fix"), RequiresAdmin: true);
    }
}
