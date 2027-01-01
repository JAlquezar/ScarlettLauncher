using System.ComponentModel;
using System.Diagnostics;
using System.IO;
using System.Text;
using ScarlettLauncher.Services;

namespace ScarlettLauncher;

public sealed record RunnerExitInfo(int? ExitCode, bool StoppedByUser, bool WasPreload);

/// <summary>
/// Starts the active port, with its folder as the working directory so its relative paths resolve, and follows
/// it until it ends. What it is started with is in <see cref="PortLaunch"/>.
/// </summary>
public sealed class LarpRunner : IDisposable
{
    public const string ClosedFile = "scarlett_closed.txt";

    private readonly object _gate = new();
    private Process? _process;
    private volatile bool _stoppedByUser;
    private string? _modsDirectory;

    public event Action<string>? Line;
    public event Action<RunnerExitInfo>? Exited;

    public bool IsRunning
    {
        get { lock (_gate) { try { return _process is { HasExited: false }; } catch { return false; } } }
    }

    public bool IsPreloadRun { get; private set; }
    public bool IsHeadlessPrecompileRun { get; private set; }
    public RunnerExitInfo? LastExit { get; private set; }
    public int? ExitCode => LastExit?.ExitCode;

    public int? ProcessId
    {
        get { lock (_gate) { try { return _process is { HasExited: false } p ? p.Id : null; } catch { return null; } } }
    }

    public void Start(AppConfig config, string gameExe, bool preload = false) =>
        Start(config, RunnerCatalog.BuiltInRunners()[0], gameExe, preload, null);

    public void Start(AppConfig config, RunnerProfile profile, string gameExe, bool preload = false, string? dataDirOverride = null)
    {
        lock (_gate)
        {
            if (_process is { HasExited: false })
                throw new InvalidOperationException(I18n.T("str.err.runner_running"));

            ProcessStartInfo info = BuildStartInfo(config, profile, gameExe, preload, dataDirOverride);
            if (profile.IsLarpCompatible) PortLaunch.PrepareFolders(profile, config, dataDirOverride);

            _stoppedByUser = false;
            _modsDirectory = PortFolders.Mods(profile, config);
            IsPreloadRun = profile.IsLarpCompatible && preload;
            IsHeadlessPrecompileRun = IsPreloadRun && UsesHeadlessPrecompile(profile, info.FileName);
            LastExit = null;

            var process = new Process { StartInfo = info, EnableRaisingEvents = true };
            process.OutputDataReceived += (_, e) => Emit(e.Data);
            process.ErrorDataReceived += (_, e) => Emit(e.Data);
            process.Exited += (_, _) => HandleProcessExited(process);

            if (!StartProcess(process))
            {
                process.Dispose();
                throw new InvalidOperationException(I18n.T("str.err.runner_start"));
            }

            _process = process;
        }
    }

    /// <summary>A program that asks for administrator permission can only be opened as Windows opens it, without its text.</summary>
    private static bool StartProcess(Process process)
    {
        try
        {
            if (!process.Start()) return false;
            process.BeginOutputReadLine();
            process.BeginErrorReadLine();
            return true;
        }
        catch (Win32Exception ex) when (ex.NativeErrorCode == 740)
        {
            process.StartInfo = new ProcessStartInfo(process.StartInfo.FileName)
            {
                WorkingDirectory = process.StartInfo.WorkingDirectory,
                UseShellExecute = true,
            };
            return process.Start();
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
        bool ownLauncher = !preload && PortLaunch.OpensOwnLauncher(profile, config);
        string exe = ownLauncher ? PortLaunch.OwnLauncherPath(profile, config) : LarpInstaller.ExePath(profile, config);

        if (string.IsNullOrEmpty(exe) || !File.Exists(exe))
            throw new FileNotFoundException(I18n.F("str.ports.err_not_installed_fmt", profile.Name), exe);
        if (!File.Exists(gameExe))
            throw new FileNotFoundException(I18n.T("str.err.no_game_exe"), gameExe);

        var info = new ProcessStartInfo(exe)
        {
            WorkingDirectory = ownLauncher ? Path.GetDirectoryName(exe) ?? runnerDir : runnerDir,
            UseShellExecute = false,
            CreateNoWindow = true,
            RedirectStandardOutput = true,
            RedirectStandardError = true,
            StandardOutputEncoding = Encoding.UTF8,
            StandardErrorEncoding = Encoding.UTF8,
        };

        if (ownLauncher)
            foreach (string extra in SplitArgs(PortLaunch.SettingsOf(config, profile).ExtraArgs)) info.ArgumentList.Add(extra);
        else if (profile.IsLarpCompatible)
            PortLaunch.Configure(info, runnerDir, config, profile, gameExe, preload, dataDirOverride);
        else
            ConfigureGenericProcess(info, config, profile, gameExe);

        bool isOnline = !string.IsNullOrWhiteSpace(dataDirOverride)
            || File.Exists(ScarlettNetBridge.SessionFilePath(profile, config));
        if (isOnline) info.Environment["SCARLETT_MP"] = "1";
        else info.Environment.Remove("SCARLETT_MP");
        if (LauncherProfile.IsMain) info.Environment.Remove(LauncherProfile.Variable);
        else info.Environment[LauncherProfile.Variable] = LauncherProfile.Name;

        return info;
    }

    public static bool UsesHeadlessPrecompile(RunnerProfile profile, string exePath) =>
        profile.SupportsHeadlessPrecompile
        || (profile.PrepareCommand.Length > 0 && profile.CanPrepare)
        || Path.GetFileName(exePath).Equals("vodka.exe", StringComparison.OrdinalIgnoreCase);

    public static int? ResolvePrecompileJobs(string? cpuProfile, int logicalCores)
    {
        int cores = Math.Max(1, logicalCores);
        return ConfigStore.NormalizeCpuProfile(cpuProfile) switch
        {
            "auto" => null,
            "low" => Math.Max(1, cores / 4),
            "medium" => Math.Max(2, cores / 2),
            "high" => Math.Clamp(cores * 3 / 4, 2, 24),
            _ => Math.Clamp(cores, 2, 32),
        };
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
        string? mods;
        lock (_gate)
        {
            target = _process;
            mods = _modsDirectory;
        }

        try
        {
            if (target is { HasExited: false })
            {
                _stoppedByUser = true;
                if (TellThePlugin(mods) is { } trouble) Emit($"[scarlett] the plugin could not be told that the game is being closed: {trouble}");
                target.Kill(entireProcessTree: true);
            }
        }
        catch (Exception ex)
        {
            Emit($"[scarlett] stop failed: {ex.Message}");
        }
    }

    /// <summary>
    /// The plugin switches off what was being tried when the game fell twice. Closed from here, it did not fall: the plugin finds this
    /// file the next time. The name is the one of <c>Trial.h</c>.
    /// </summary>
    /// <returns>Why it could not be written, or null.</returns>
    public static string? TellThePlugin(string? modsDirectory)
    {
        if (string.IsNullOrWhiteSpace(modsDirectory) || !Directory.Exists(modsDirectory)) return null;
        try { File.WriteAllText(Path.Combine(modsDirectory, ClosedFile), "closed by the launcher"); return null; }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException) { return ex.Message; }
    }

    private void Emit(string? line)
    {
        if (!string.IsNullOrEmpty(line))
            Line?.Invoke(line);
    }

    private static int? SafeExitCode(Process process)
    {
        try { return process.ExitCode; }
        catch { return null; }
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
