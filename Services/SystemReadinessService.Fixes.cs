using System.Diagnostics;
using System.IO;
using System.Runtime.InteropServices;
using System.Text;
using Microsoft.Win32;

namespace ScarlettLauncher.Services;

public static partial class SystemReadinessService
{
    private static ReadinessCheck CheckMemoryAndDisk(long ramBytes, string gameDir, string runnerDir)
    {
        double ramGb = ramBytes / 1073741824.0;
        var notes = new List<string> { $"RAM: {ramGb:F0} GB" };
        bool lowRam = ramGb > 0 && ramGb < 15.5;
        bool lowDisk = false;

        foreach (string path in new[] { gameDir, runnerDir }.Where(p => !string.IsNullOrWhiteSpace(p)).Distinct(StringComparer.OrdinalIgnoreCase))
        {
            try
            {
                string? root = Path.GetPathRoot(path);
                if (!string.IsNullOrEmpty(root) && Directory.Exists(root))
                {
                    double free = new DriveInfo(root).AvailableFreeSpace / 1073741824.0;
                    notes.Add($"Disco {root.TrimEnd('\\')}: {free:F1} GB libres");
                    if (free < 20.0) lowDisk = true;
                }
            }
            catch { /* ignore invalid paths */ }
        }

        ReadinessStatus status = (lowRam || lowDisk) ? ReadinessStatus.Warn : ReadinessStatus.Ok;
        return new ReadinessCheck("memory_disk", "Memoria RAM y espacio en disco", status, string.Join(" · ", notes));
    }

    private static ReadinessCheck CheckVramPreset(GpuInfo gpu, AppConfig config)
    {
        HardwarePreset rec = HardwareAdvisor.RecommendPreset(gpu);
        bool ok = string.Equals(config.ConsoleMode, rec.ConsoleMode, StringComparison.OrdinalIgnoreCase)
            && (rec.StreamBudget == "default" || string.Equals(config.StreamBudget, rec.StreamBudget, StringComparison.OrdinalIgnoreCase));
        if (ok)
            return new ReadinessCheck("vram_preset", "Preset para tu VRAM", ReadinessStatus.Ok,
                $"Coincide con la recomendación para {gpu.VramGb} GB VRAM ({rec.ConsoleMode}, budget {rec.StreamBudget}).");

        return new ReadinessCheck("vram_preset", "Preset para tu VRAM", ReadinessStatus.Warn,
            $"Para {gpu.VramGb} GB VRAM se recomienda {rec.ConsoleMode} · budget {rec.StreamBudget} · {rec.FrameRate} FPS.",
            "Aplicar preset recomendado", RequiresAdmin: false);
    }

    private static ReadinessCheck CheckConflictingOverlays()
    {
        string[] watch = ["RTSS", "MSIAfterburner", "SpecialK64", "DS4Windows", "reWASD"];
        var found = new List<string>();
        foreach (string name in watch)
        {
            try
            {
                if (Process.GetProcessesByName(name).Length > 0)
                    found.Add(name);
            }
            catch { /* ignore */ }
        }

        return found.Count == 0
            ? new ReadinessCheck("overlays", "Overlays y remappers", ReadinessStatus.Ok, "No hay hooks conflictivos activos (RTSS/SpecialK/reWASD).")
            : new ReadinessCheck("overlays", "Overlays y remappers", ReadinessStatus.Warn,
                $"Activos en segundo plano: {string.Join(", ", found)}. Si hay crash al iniciar D3D12, ciérralos temporalmente.");
    }

    private static ReadinessCheck CheckGameAndShaders(AppConfig config, RunnerProfile active)
    {
        PreflightReport report = PreflightValidator.Validate(config, active);
        if (report.IsReadyToLaunch && !report.HasWarnings)
            return new ReadinessCheck("game_shaders", "Archivos del juego y shader-replace", ReadinessStatus.Ok, "Ejecutable, .rpf, shader-replace y DLLs críticas verificados.");

        return new ReadinessCheck("game_shaders", "Archivos del juego y shader-replace",
            report.IsReadyToLaunch ? ReadinessStatus.Warn : ReadinessStatus.Bad,
            report.SummaryText.Replace('\n', ' '));
    }

    public static async Task<string> ApplyFixAsync(string checkId, AppConfig config, RunnerProfile active, CancellationToken ct)
    {
        string exePath = LarpInstaller.ExePath(active, config);
        string runnerRoot = LarpInstaller.RunnerRootDir(active, config);
        switch (checkId)
        {
            case "gpu_pref":
            {
                if (!File.Exists(exePath)) throw new FileNotFoundException("Ejecutable del port no instalado.", exePath);
                using RegistryKey key = Registry.CurrentUser.CreateSubKey(UserGpuPrefKey);
                key.SetValue(Path.GetFullPath(exePath), "GpuPreference=2;");
                return $"Preferencia GPU Alto Rendimiento guardada para {Path.GetFileName(exePath)}.";
            }
            case "vram_preset":
            {
                (GpuInfo? gpu, _) = HardwareAdvisor.DetectHardware();
                HardwarePreset rec = HardwareAdvisor.RecommendPreset(gpu);
                config.ConsoleMode = rec.ConsoleMode;
                config.StreamBudget = rec.StreamBudget;
                config.FrameRate = rec.FrameRate;
                ConfigStore.Save(config);
                return $"Preset aplicado: {rec.ConsoleMode}, stream_budget={rec.StreamBudget}, {rec.FrameRate} FPS.";
            }
            case "nv_profile":
            {
                if (!File.Exists(exePath)) throw new FileNotFoundException("Ejecutable del port no instalado.", exePath);
                string args = active.NvProfileCommand == "nv-profile" ? "nv-profile --mb 2048" : active.NvProfileCommand;
                if (args.Length == 0) throw new InvalidOperationException(I18n.F("str.ports.err_no_nvprofile_fmt", active.Name));
                await RunElevatedCommandAsync(exePath, args, runnerRoot, ct);
                return "Perfil NVIDIA Shader Heap aplicado.";
            }
            case "hags":
            {
                await RunElevatedPowerShellAsync(
                    @"Set-ItemProperty -Path 'HKLM:\SYSTEM\CurrentControlSet\Control\GraphicsDrivers' -Name 'HwSchMode' -Type DWord -Value 2",
                    ct);
                return "HAGS activado (requiere reiniciar Windows para surtir efecto).";
            }
            case "pagefile":
            {
                string drive = (Path.GetPathRoot(Environment.SystemDirectory) ?? "C:\\").TrimEnd('\\');
                await RunElevatedPowerShellAsync(
                    $"Set-ItemProperty -Path 'HKLM:\\SYSTEM\\CurrentControlSet\\Control\\Session Manager\\Memory Management' -Name 'PagingFiles' -Type MultiString -Value @('{drive}\\pagefile.sys 0 0')",
                    ct);
                return "Pagefile configurado como Administrado por Windows (requiere reiniciar Windows).";
            }
            case "vcredist":
            {
                await RunElevatedPowerShellAsync(
                    "winget install --id Microsoft.VCRedist.2015+.x64 --accept-package-agreements --accept-source-agreements --silent",
                    ct);
                return "Instalación de VC++ x64 lanzada correctamente.";
            }
            case "webview2":
            {
                await WebView2Installer.InstallAsync(ct);
                return I18n.T("str.preflight.webview2_done");
            }
            case "plugin_copies":
            {
                IReadOnlyList<string> stayed = PluginCopies.SetAside(PluginCopies.Find(active, config));
                if (stayed.Count > 0) throw new IOException(I18n.F("str.preflight.copies_stayed_fmt", string.Join(" · ", stayed)));
                return I18n.T("str.preflight.copies_done");
            }
            case "defender":
            {
                var paths = new List<string>();
                if (!string.IsNullOrWhiteSpace(config.RunnerDir) && Directory.Exists(config.RunnerDir)) paths.Add(config.RunnerDir);
                if (Directory.Exists(runnerRoot)) paths.Add(runnerRoot);
                if (!string.IsNullOrWhiteSpace(config.GameDir) && Directory.Exists(config.GameDir)) paths.Add(config.GameDir);
                string psArray = string.Join(", ", paths.Distinct(StringComparer.OrdinalIgnoreCase).Select(p => $"'{QuotePs(p)}'"));
                if (string.IsNullOrEmpty(psArray)) throw new InvalidOperationException("No hay carpetas válidas configuradas para excluir.");
                await RunElevatedPowerShellAsync($"Add-MpPreference -ExclusionPath @({psArray})", ct);
                return "Exclusiones de Windows Defender aplicadas.";
            }
            default:
                throw new NotSupportedException($"No hay autocorrección registrada para '{checkId}'.");
        }
    }

    private static async Task RunElevatedPowerShellAsync(string script, CancellationToken ct)
    {
        string psExe = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.System), "WindowsPowerShell", "v1.0", "powershell.exe");
        string encoded = Convert.ToBase64String(Encoding.Unicode.GetBytes(script));
        await RunElevatedCommandAsync(File.Exists(psExe) ? psExe : "powershell.exe",
            $"-NoProfile -ExecutionPolicy Bypass -EncodedCommand {encoded}", null, ct);
    }

    private static async Task RunElevatedCommandAsync(string fileName, string args, string? workingDir, CancellationToken ct)
    {
        var psi = new ProcessStartInfo(fileName, args) { UseShellExecute = true, Verb = "runas" };
        if (!string.IsNullOrWhiteSpace(workingDir)) psi.WorkingDirectory = workingDir;
        using Process? proc = Process.Start(psi) ?? throw new InvalidOperationException("No se pudo iniciar el proceso elevado.");
        await proc.WaitForExitAsync(ct);
        if (proc.ExitCode != 0)
            throw new InvalidOperationException($"El proceso elevado terminó con código {proc.ExitCode}.");
    }

    private static string QuotePs(string value) => value.Replace("'", "''");

    private static bool IsNvidiaGpu(GpuInfo? gpu) =>
        gpu is not null && (gpu.Name.Contains("NVIDIA", StringComparison.OrdinalIgnoreCase)
            || gpu.Name.Contains("RTX", StringComparison.OrdinalIgnoreCase)
            || gpu.Name.Contains("GTX", StringComparison.OrdinalIgnoreCase));

    private static bool IsAmdGpu(GpuInfo? gpu) =>
        gpu is not null && (gpu.Name.Contains("AMD", StringComparison.OrdinalIgnoreCase)
            || gpu.Name.Contains("Radeon", StringComparison.OrdinalIgnoreCase));

    [StructLayout(LayoutKind.Sequential)]
    private struct MemoryStatusEx
    {
        public uint dwLength;
        public uint dwMemoryLoad;
        public ulong ullTotalPhys, ullAvailPhys, ullTotalPageFile, ullAvailPageFile, ullTotalVirtual, ullAvailVirtual, ullAvailExtendedVirtual;
    }

    [DllImport("kernel32.dll", SetLastError = true)]
    private static extern bool GlobalMemoryStatusEx(ref MemoryStatusEx lpBuffer);

    /// <summary>What can still be given to programs, with the page file.</summary>
    public static long ReadFreeMemoryBytes()
    {
        var st = new MemoryStatusEx { dwLength = (uint)Marshal.SizeOf<MemoryStatusEx>() };
        return GlobalMemoryStatusEx(ref st) ? (long)Math.Min(long.MaxValue, st.ullAvailPageFile) : 0;
    }

    private static long ReadTotalPhysicalMemoryBytes()
    {
        var st = new MemoryStatusEx { dwLength = (uint)Marshal.SizeOf<MemoryStatusEx>() };
        return GlobalMemoryStatusEx(ref st) ? (long)Math.Min(long.MaxValue, st.ullTotalPhys) : 0;
    }
}
