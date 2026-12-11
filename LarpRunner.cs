using System.Diagnostics;
using System.IO;
using System.Text;
using ScarlettLauncher.Services;

namespace ScarlettLauncher;

public sealed record RunnerExitInfo(int? ExitCode, bool StoppedByUser, bool WasPreload);

/// <summary>
/// Starts <c>Larp\bin\larp.exe</c> the way the package's own <c>series-x.cmd</c> / <c>series-s.cmd</c> do:
/// same arguments, same environment, working directory inside the package so relative folders resolve.
/// </summary>
public sealed class LarpRunner : IDisposable
{
    private readonly object _gate = new();
    private Process? _process;
    private volatile bool _stoppedByUser;

    public event Action<string>? Line;
    public event Action<RunnerExitInfo>? Exited;

    public bool IsRunning
    {
        get
        {
            lock (_gate)
            {
                try
                {
                    return _process is { HasExited: false };
                }
                catch
                {
                    return false;
                }
            }
        }
    }

    public bool IsPreloadRun { get; private set; }
    public RunnerExitInfo? LastExit { get; private set; }
    public int? ExitCode => LastExit?.ExitCode;

    public int? ProcessId
    {
        get
        {
            lock (_gate)
            {
                try { return _process is { HasExited: false } p ? p.Id : null; }
                catch { return null; }
            }
        }
    }

    public void Start(AppConfig config, string gameExe, bool preload = false) =>
        Start(config, RunnerCatalog.BuiltInRunners()[0], gameExe, preload, null);

    public void Start(AppConfig config, RunnerProfile profile, string gameExe, bool preload = false, string? dataDirOverride = null)
    {
        lock (_gate)
        {
            if (_process is { HasExited: false })
                throw new InvalidOperationException("El runner ya está en ejecución.");

            ProcessStartInfo info = BuildStartInfo(config, profile, gameExe, preload, dataDirOverride);

            _stoppedByUser = false;
            IsPreloadRun = profile.IsLarpCompatible && preload;
            LastExit = null;

            var process = new Process { StartInfo = info, EnableRaisingEvents = true };
            process.OutputDataReceived += (_, e) => Emit(e.Data);
            process.ErrorDataReceived += (_, e) => Emit(e.Data);
            process.Exited += (_, _) => HandleProcessExited(process);

            if (!process.Start())
            {
                process.Dispose();
                throw new InvalidOperationException("No se pudo iniciar el proceso del runner.");
            }

            process.BeginOutputReadLine();
            process.BeginErrorReadLine();
            _process = process;
        }
    }

    public static ProcessStartInfo BuildStartInfo(
        AppConfig config,
        RunnerProfile profile,
        string gameExe,
        bool preload = false,
        string? dataDirOverride = null)
    {
        string runnerDir = LarpInstaller.RunnerRootDir(profile, config);
        string exe = LarpInstaller.ExePath(profile, config);

        if (string.IsNullOrEmpty(exe) || !File.Exists(exe))
            throw new FileNotFoundException("Runner no instalado.", exe);
        if (!File.Exists(gameExe))
            throw new FileNotFoundException("No se encontró el ejecutable del juego.", gameExe);

        var info = new ProcessStartInfo(exe)
        {
            WorkingDirectory = runnerDir,
            UseShellExecute = false,
            CreateNoWindow = true,
            RedirectStandardOutput = true,
            RedirectStandardError = true,
            StandardOutputEncoding = Encoding.UTF8,
            StandardErrorEncoding = Encoding.UTF8,
        };

        if (profile.IsLarpCompatible)
            ConfigureLarpProcess(info, runnerDir, config, gameExe, preload, dataDirOverride);
        else
            ConfigureGenericProcess(info, config, profile, gameExe);

        return info;
    }

    private static string ResolveRuntimeSubdir(string runnerDir, string exeDir, string folder)
    {
        string besideExe = Path.Combine(exeDir, folder);
        if (Directory.Exists(besideExe))
            return besideExe;

        string inRoot = Path.Combine(runnerDir, folder);
        if (Directory.Exists(inRoot))
            return inRoot;

        return besideExe;
    }

    private static void ConfigureLarpProcess(
        ProcessStartInfo info,
        string larpDir,
        AppConfig config,
        string gameExe,
        bool preload,
        string? dataDirOverride)
    {
        string effectiveDataDir = string.IsNullOrWhiteSpace(dataDirOverride)
            ? Path.Combine(larpDir, "data")
            : dataDirOverride;
        string exeDir = Path.GetDirectoryName(info.FileName) ?? larpDir;

        Directory.CreateDirectory(Path.Combine(larpDir, "cache"));
        Directory.CreateDirectory(effectiveDataDir);
        Directory.CreateDirectory(Path.Combine(larpDir, "logs"));

        // The package launchers clear inherited LARP_* variables, so a stale one cannot redirect the run.
        foreach (string key in info.Environment.Keys.Where(k => k.StartsWith("LARP_", StringComparison.Ordinal)).ToList())
            info.Environment.Remove(key);

        info.Environment["LARP_CACHE_DIR"] = Path.Combine(larpDir, "cache");
        info.Environment["LARP_DATA_DIR"] = effectiveDataDir;
        info.Environment["LARP_FRAME_RATE"] = config.FrameRate.ToString();
        info.Environment["LARP_DLSS_PATH"] = ResolveRuntimeSubdir(larpDir, exeDir, "dlss");
        info.Environment["LARP_FSR_PATH"] = ResolveRuntimeSubdir(larpDir, exeDir, "fsr");
        string streamlineDir = ResolveRuntimeSubdir(larpDir, exeDir, "streamline");
        if (Directory.Exists(streamlineDir))
            info.Environment["LARP_STREAMLINE_DIR"] = streamlineDir;
        info.Environment["LARP_DS_TRIGGERS"] = "1";
        info.Environment["LARP_PROMPTS"] = "auto";
        info.Environment["LARP_TRAINER"] = "1";
        if (config.Hdr)
        {
            info.Environment["LARP_HDR"] = "1";
            if (config.HdrMaxNits is >= 200 and <= 10000)
                info.Environment["LARP_HDR_MAX_NITS"] = config.HdrMaxNits.ToString();
            if (config.HdrPaperWhite is >= 80 and <= 500)
                info.Environment["LARP_HDR_PAPER_WHITE"] = config.HdrPaperWhite.ToString();
        }
        if (!string.IsNullOrWhiteSpace(config.ResolutionOverride))
            info.Environment["LARP_RESOLUTION"] = config.ResolutionOverride.Trim();
        if (string.Equals(config.DisplayMode, "borderless", StringComparison.OrdinalIgnoreCase))
            info.Environment["LARP_DISPLAY_MODE"] = "borderless";
        if (config.MfgUnlocker)
        {
            string mfgDll = Path.Combine(exeDir, "mfg", "MFGUnlocker.dll");
            info.Environment["LARP_MFG_UNLOCKER"] = File.Exists(mfgDll) ? mfgDll : "1";
        }
        if (config.DisableModsOnLaunch) info.Environment["LARP_NO_MODS"] = "1";
        if (preload) info.Environment["LARP_PRELOAD"] = "1";

        info.ArgumentList.Add("run");
        info.ArgumentList.Add(gameExe);
        info.ArgumentList.Add("--execute");
        if (config.ConsoleMode == "series-s")
        {
            info.ArgumentList.Add("--console");
            info.ArgumentList.Add("series-s");
        }

        if (int.TryParse(config.StreamBudget, out int budget) && budget > 0)
        {
            info.ArgumentList.Add("--stream-budget");
            info.ArgumentList.Add(budget.ToString());
        }

        info.ArgumentList.Add("--");
        if (config.SkipIntro)
            info.ArgumentList.Add("-skipToIIS");

        foreach (string extra in SplitArgs(config.ExtraArgs))
            info.ArgumentList.Add(extra);
    }

    private static void ConfigureGenericProcess(
        ProcessStartInfo info,
        AppConfig config,
        RunnerProfile profile,
        string gameExe)
    {
        if (!string.IsNullOrWhiteSpace(profile.ExtraArgsTemplate))
        {
            foreach (string token in SplitArgs(profile.ExtraArgsTemplate))
            {
                string resolved = token
                    .Replace("{game_exe}", gameExe, StringComparison.OrdinalIgnoreCase)
                    .Replace("{game_dir}", config.GameDir, StringComparison.OrdinalIgnoreCase);
                info.ArgumentList.Add(resolved);
            }
        }

        foreach (string extra in SplitArgs(config.ExtraArgs))
            info.ArgumentList.Add(extra);
    }

    private void HandleProcessExited(Process process)
    {
        int? code = SafeExitCode(process);
        var exitInfo = new RunnerExitInfo(code, _stoppedByUser, IsPreloadRun);

        lock (_gate)
        {
            LastExit = exitInfo;
            if (ReferenceEquals(_process, process))
                _process = null;
        }

        Emit(exitInfo.StoppedByUser
            ? "[scarlett] runner stopped by user"
            : $"[scarlett] runner exited with code {code}");

        process.Dispose();
        Exited?.Invoke(exitInfo);
    }

    public void Stop()
    {
        Process? target;
        lock (_gate)
        {
            target = _process;
        }

        try
        {
            if (target is { HasExited: false })
            {
                _stoppedByUser = true;
                target.Kill(entireProcessTree: true);
            }
        }
        catch (Exception ex)
        {
            Emit($"[scarlett] stop failed: {ex.Message}");
        }
    }

    private void Emit(string? line)
    {
        if (!string.IsNullOrEmpty(line))
            Line?.Invoke(line);
    }

    private static int? SafeExitCode(Process process)
    {
        try
        {
            return process.ExitCode;
        }
        catch
        {
            return null;
        }
    }

    /// <summary>Splits a user-supplied argument string without guessing inside quotes.</summary>
    public static IEnumerable<string> SplitArgs(string text)
    {
        if (string.IsNullOrWhiteSpace(text))
            yield break;

        var current = new StringBuilder();
        bool quoted = false;
        foreach (char c in text)
        {
            if (c == '"')
            {
                quoted = !quoted;
                continue;
            }

            if (char.IsWhiteSpace(c) && !quoted)
            {
                if (current.Length > 0)
                {
                    yield return current.ToString();
                    current.Clear();
                }

                continue;
            }

            current.Append(c);
        }

        if (current.Length > 0)
            yield return current.ToString();
    }

    public void Dispose()
    {
        Stop();
        _process?.Dispose();
        _process = null;
    }
}
