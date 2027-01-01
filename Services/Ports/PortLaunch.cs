using System.Diagnostics;
using System.IO;

namespace ScarlettLauncher.Services;

/// <summary>
/// The arguments and variables a port is started with: first what Scarlett needs, then the settings of the
/// launcher, then the ones of that port, and last what the player wrote by hand.
/// </summary>
public static class PortLaunch
{
    /// <summary>Names this launcher writes. One left over from another port must not reach this one.</summary>
    private static readonly string[] Managed =
    [
        "CACHE_DIR", "DATA_DIR", "GAME_DIR", "SHADER_REPLACE", "DLSS_PATH", "FSR_PATH", "XESS_PATH", "STREAMLINE_DIR",
        "DLSS_INT8", "DLSS_INT8_DIR", "DS_TRIGGERS", "TRAINER", "NO_MODS", "PRELOAD", "PRELOAD_THREADS", "PRELOAD_CPU",
        "MODS", "PIPELINE_WORKERS", "ASYNC_COMPUTE", "NO_TEARING", "LAZY_PIPELINES", "LOG",
        .. PortOptions.All.Select(o => o.Key),
    ];

    public static PortSettings SettingsOf(AppConfig config, RunnerProfile port) =>
        config.PortSettings.TryGetValue(port.Id, out PortSettings? settings) ? settings : new PortSettings();

    public static string OwnLauncherPath(RunnerProfile port, AppConfig config) =>
        port.LauncherRelativePath.Length == 0 ? ""
        : PortFolders.Place(port, config) is { } place && Path.GetFileName(place.Exe).Equals(Path.GetFileName(port.LauncherRelativePath), StringComparison.OrdinalIgnoreCase) ? place.Exe
        : Path.Combine(LarpInstaller.RunnerRootDir(port, config), port.LauncherRelativePath);

    /// <summary>The program of the port opens instead of the game: it has no other way, or the player prefers it.</summary>
    public static bool OpensOwnLauncher(RunnerProfile port, AppConfig config) =>
        port.UsesOwnLauncher || (SettingsOf(config, port).PreferOwnLauncher && File.Exists(OwnLauncherPath(port, config)));

    public static void Configure(
        ProcessStartInfo info, string root, AppConfig config, RunnerProfile port, string gameExe, bool preload, string? dataDirOverride)
    {
        string prefix = port.VariablePrefix + "_";
        string exeDir = Path.GetDirectoryName(info.FileName) ?? root;
        PortPlace? place = PortFolders.Place(port, config);
        string dataDir = !string.IsNullOrWhiteSpace(dataDirOverride) ? dataDirOverride : place is null ? Path.Combine(root, "data") : place.DataDir;
        string cacheDir = place is null ? Path.Combine(root, "cache") : place.CacheDir;

        foreach (string name in Managed) info.Environment.Remove(prefix + name);
        void Set(string name, string value) => info.Environment[prefix + name] = value;
        // Of a port that somebody else installed, a folder that is not known is left to it.
        void SetKnown(string name, string folder) { if (folder.Length > 0) Set(name, folder); }
        void SetFolder(string name, string folder)
        {
            string dir = RuntimeFolder(root, exeDir, folder);
            if (Directory.Exists(dir)) Set(name, dir);
        }

        info.Environment["NO_COLOR"] = "1";
        Set("LOG", "info");
        SetKnown("CACHE_DIR", cacheDir);
        Set("GAME_DIR", config.GameDir);
        SetFolder("SHADER_REPLACE", "shader-replace");
        if (place is not null)
        {
            SetKnown("SHADER_REPLACE", place.ShaderReplaceDir);
            if (place.ModsVariable.Length > 0) Set(place.ModsVariable, place.ModsDir);
        }

        if (preload && AddPrepareCommand(info, config, port, gameExe))
        {
            SetKnown("DATA_DIR", dataDir);
            return;
        }

        SetKnown("DATA_DIR", dataDir);
        SetFolder("DLSS_PATH", "dlss");
        SetFolder("FSR_PATH", "fsr");
        SetFolder("XESS_PATH", "xess");
        SetFolder("STREAMLINE_DIR", "streamline");
        SetFolder("DLSS_INT8_DIR", "dlss-int8");
        AddLauncherSettings(config, port, exeDir, Set);
        if (config.DisableModsOnLaunch) Set("NO_MODS", "1");
        foreach ((string name, string value) in PortOptions.ReadVariables(port.ModsVariables).Variables)
            if (config.DisableModsOnLaunch) info.Environment.Remove(name);
            else info.Environment[name] = value;
        if (preload)
        {
            Set("PRELOAD", "1");
            string cpu = ConfigStore.NormalizeCpuProfile(config.PrecompileCpuProfile);
            if (cpu != "auto")
            {
                Set("PRELOAD_THREADS", cpu);
                Set("PIPELINE_WORKERS", cpu);
            }
        }

        PortSettings own = SettingsOf(config, port);
        foreach (PortOption option in PortOptions.For(port, null))
            if (own.Options.TryGetValue(option.Key, out string? value) && PortOptions.Clean(option, value) is { } clean)
                Set(option.Key, clean);
        foreach ((string name, string value) in PortOptions.ReadVariables(own.Variables).Variables)
            info.Environment[name] = value;

        AddRunArguments(info, config, own, port, gameExe);
    }

    /// <summary>The folders named above, made when the port is really going to start.</summary>
    public static void PrepareFolders(RunnerProfile port, AppConfig config, string? dataDirOverride)
    {
        string root = LarpInstaller.RunnerRootDir(port, config);
        string[] folders = PortFolders.Place(port, config) is null ? [Path.Combine(root, "cache"), Path.Combine(root, "logs"), Path.Combine(root, "data")] : [];
        foreach (string folder in string.IsNullOrWhiteSpace(dataDirOverride) ? folders : [.. folders.Take(2), dataDirOverride])
            Directory.CreateDirectory(folder);
    }

    private static void AddLauncherSettings(AppConfig config, RunnerProfile port, string exeDir, Action<string, string> set)
    {
        set("FRAME_RATE", config.FrameRate.ToString());
        set("DISPLAY_MODE", string.Equals(config.DisplayMode, "windowed", StringComparison.OrdinalIgnoreCase) ? "windowed" : "borderless");
        set("NO_TEARING", config.AllowTearing ? "0" : "1");
        if (!string.IsNullOrWhiteSpace(config.ResolutionOverride)) set("RESOLUTION", config.ResolutionOverride.Trim());
        if (config.Hdr)
        {
            set("HDR", "1");
            if (config.HdrMaxNits is >= 200 and <= 10000) set("HDR_MAX_NITS", config.HdrMaxNits.ToString());
            if (config.HdrPaperWhite is >= 80 and <= 500) set("HDR_PAPER_WHITE", config.HdrPaperWhite.ToString());
        }

        bool larp = port.VariablePrefix == "LARP";
        if (config.MfgUnlocker)
        {
            string dll = Path.Combine(exeDir, "mfg", "MFGUnlocker.dll");
            set("MFG_UNLOCKER", larp && File.Exists(dll) ? dll : "1");
        }

        // Only the engines that kept the first prefix have these; the others chose their own defaults.
        if (!larp) return;
        set("DS_TRIGGERS", "1");
        set("PROMPTS", "auto");
        set("TRAINER", "1");
        set("ASYNC_COMPUTE", config.AsyncCompute ? "1" : "0");
        set("LAZY_PIPELINES", config.LazyPipelines ? "1" : "0");
    }

    private static void AddRunArguments(ProcessStartInfo info, AppConfig config, PortSettings own, RunnerProfile port, string gameExe)
    {
        info.ArgumentList.Add(port.RunCommand.Length > 0 ? port.RunCommand : "run");
        info.ArgumentList.Add(gameExe);
        info.ArgumentList.Add("--execute");
        if (config.ConsoleMode == "series-s")
        {
            info.ArgumentList.Add("--console");
            info.ArgumentList.Add("series-s");
        }
        AddBudget(info, "--stream-budget", own.StreamBudget.Length > 0 ? own.StreamBudget : config.StreamBudget);
        AddBudget(info, "--card-budget", own.CardBudget);

        info.ArgumentList.Add("--");
        if (config.SkipIntro) info.ArgumentList.Add("-skipToIIS");
        foreach (string extra in LarpRunner.SplitArgs(config.ExtraArgs)) info.ArgumentList.Add(extra);
        foreach (string extra in LarpRunner.SplitArgs(own.ExtraArgs)) info.ArgumentList.Add(extra);
    }

    private static void AddBudget(ProcessStartInfo info, string name, string value)
    {
        if (!int.TryParse(value, out int megabytes) || megabytes <= 0) return;
        info.ArgumentList.Add(name);
        info.ArgumentList.Add(megabytes.ToString());
    }

    /// <summary>False when the engine has no command for it: it prepares while it opens the game.</summary>
    private static bool AddPrepareCommand(ProcessStartInfo info, AppConfig config, RunnerProfile port, string gameExe)
    {
        if (!LarpRunner.UsesHeadlessPrecompile(port, info.FileName)) return false;
        string command = port.PrepareCommand.Length > 0 ? port.PrepareCommand : "prepare-shaders";
        info.ArgumentList.Add(command);
        if (command != "prepare-shaders")
        {
            info.ArgumentList.Add(gameExe);
            return true;
        }
        info.ArgumentList.Add(config.GameDir);
        info.ArgumentList.Add("--pipelines");
        if (LarpRunner.ResolvePrecompileJobs(config.PrecompileCpuProfile, Environment.ProcessorCount) is int jobs)
        {
            info.ArgumentList.Add("--jobs");
            info.ArgumentList.Add(jobs.ToString());
        }
        return true;
    }

    private static string RuntimeFolder(string root, string exeDir, string folder)
    {
        string beside = Path.Combine(exeDir, folder);
        return Directory.Exists(beside) ? beside : Path.Combine(root, folder);
    }

    /// <summary>The order that will be given, to read it or copy it.</summary>
    public static string Describe(ProcessStartInfo info, RunnerProfile port)
    {
        IEnumerable<string> variables = info.Environment
            .Where(v => v.Key.StartsWith(port.VariablePrefix + "_", StringComparison.OrdinalIgnoreCase))
            .OrderBy(v => v.Key, StringComparer.OrdinalIgnoreCase)
            .Select(v => $"{v.Key}={v.Value}");
        IEnumerable<string> words = info.ArgumentList.Prepend(info.FileName).Select(a => a.Contains(' ') ? $"\"{a}\"" : a);
        return string.Join(Environment.NewLine, [string.Join(' ', words), "", .. variables]);
    }
}
