using System.IO;

namespace ScarlettLauncher.Services;

public sealed record PreflightCheckItem(string Name, bool Passed, bool IsWarningOnly, string Detail);

public sealed record PreflightReport(
    IReadOnlyList<PreflightCheckItem> GameChecks,
    IReadOnlyList<PreflightCheckItem> RunnerChecks)
{
    public bool HasGameErrors => GameChecks.Any(c => !c.Passed && !c.IsWarningOnly);
    public bool HasRunnerErrors => RunnerChecks.Any(c => !c.Passed && !c.IsWarningOnly);
    public bool HasWarnings => GameChecks.Concat(RunnerChecks).Any(c => !c.Passed && c.IsWarningOnly);
    public bool IsReadyToLaunch => !HasGameErrors && !HasRunnerErrors;

    public string SummaryText
    {
        get
        {
            var issues = GameChecks.Concat(RunnerChecks)
                .Where(c => !c.Passed)
                .Select(c => c.IsWarningOnly ? I18n.F("str.pre.notice_fmt", c.Name, c.Detail) : I18n.F("str.pre.missing_fmt", c.Name, c.Detail))
                .ToList();

            return issues.Count == 0 ? I18n.T("str.pre.all_ok") : string.Join("\n", issues);
        }
    }
}

/// <summary>
/// Validates critical game and runner files before starting a port so missing assets are surfaced
/// immediately instead of failing obscurely inside the runner.
/// </summary>
public static class PreflightValidator
{
    public static PreflightReport Validate(AppConfig config) =>
        Validate(config, RunnerCatalog.BuiltInRunners()[0]);

    public static PreflightReport Validate(AppConfig config, RunnerProfile profile)
    {
        var gameChecks = ValidateGame(config.GameDir);
        var runnerChecks = ValidateRunner(LarpInstaller.RunnerRootDir(profile, config), profile, config);
        if (PluginCopies.Find(profile, config) is { Count: > 0 } copies)
            runnerChecks.Add(new PreflightCheckItem("ScarlettNet.asi", false, true, I18n.F("str.preflight.copies_found_fmt", string.Join(" · ", copies))));
        return new PreflightReport(gameChecks, runnerChecks);
    }

    private static List<PreflightCheckItem> ValidateGame(string gameDir)
    {
        var items = new List<PreflightCheckItem>();

        if (string.IsNullOrWhiteSpace(gameDir) || !Directory.Exists(gameDir))
        {
            items.Add(new PreflightCheckItem(
                GameLocator.ExeName,
                false,
                false,
                I18n.T("str.pre.no_game_dir")));
            return items;
        }

        string exePath = Path.Combine(gameDir, GameLocator.ExeName);
        items.Add(File.Exists(exePath)
            ? new PreflightCheckItem(GameLocator.ExeName, true, false, "Presente.")
            : new PreflightCheckItem(GameLocator.ExeName, false, false, I18n.F("str.pre.not_in_fmt", gameDir)));
        if (File.Exists(exePath) && GameBuild.Explain(GameBuild.Read(exePath)) is { } problem)
            items.Add(new PreflightCheckItem(GameLocator.ExeName, false, true, problem));

        bool hasRpf = false;
        try
        {
            hasRpf = Directory.EnumerateFiles(gameDir, "*.rpf", SearchOption.TopDirectoryOnly).Any();
        }
        catch (Exception ex)
        {
            items.Add(new PreflightCheckItem(I18n.T("str.pre.rpf_files"), false, false, I18n.F("str.pre.dir_error_fmt", ex.Message)));
        }

        string appdataPath = Path.Combine(gameDir, "appdata0.rpf");
        bool hasAppdata = File.Exists(appdataPath);
        if (hasRpf && hasAppdata)
        {
            items.Add(new PreflightCheckItem(I18n.T("str.pre.rpf_files"), true, false, I18n.T("str.pre.rpf_ok")));
        }
        else if (!hasRpf)
        {
            items.Add(new PreflightCheckItem(I18n.T("str.pre.rpf_files"), false, false, I18n.T("str.pre.no_rpf")));
        }
        else
        {
            items.Add(new PreflightCheckItem("appdata0.rpf", false, false, I18n.T("str.pre.no_appdata0")));
        }

        string ttdbPath = Path.Combine(gameDir, "data", "ttdb", "graphics", "ttdb_graphics.ttpf");
        items.Add(File.Exists(ttdbPath)
            ? new PreflightCheckItem("ttdb_graphics.ttpf", true, true, "Presente.")
            : new PreflightCheckItem(
                "ttdb_graphics.ttpf",
                false,
                true,
                I18n.T("str.pre.no_ttdb")));

        return items;
    }

    private static List<PreflightCheckItem> ValidateRunner(string runnerRoot, RunnerProfile profile, AppConfig config)
    {
        var items = new List<PreflightCheckItem>();

        if (string.IsNullOrWhiteSpace(runnerRoot) || !Directory.Exists(runnerRoot))
        {
            items.Add(new PreflightCheckItem(profile.Name, false, false, I18n.T("str.pre.no_runner")));
            return items;
        }

        if (!profile.IsLarpCompatible || PortLaunch.OpensOwnLauncher(profile, config))
        {
            string genericExe = profile.IsLarpCompatible ? PortLaunch.OwnLauncherPath(profile, config) : LarpInstaller.ExePath(profile, config);
            items.Add(!string.IsNullOrEmpty(genericExe) && File.Exists(genericExe)
                ? new PreflightCheckItem(Path.GetFileName(genericExe), true, false, I18n.T("str.pre.exe_ok"))
                : new PreflightCheckItem(profile.Name, false, false, I18n.T("str.pre.no_runner_exe")));
            return items;
        }

        string exePath = LarpInstaller.ExePath(profile, config);
        if (string.IsNullOrEmpty(exePath))
            exePath = Path.Combine(runnerRoot, "bin", "larp.exe");

        string exeDir = Path.GetDirectoryName(exePath) ?? runnerRoot;
        string exeLabel = Path.GetRelativePath(runnerRoot, exePath);
        bool usesBinLayout = string.Equals(Path.GetFileName(exeDir), "bin", StringComparison.OrdinalIgnoreCase);
        bool hasRuntimeScript = File.Exists(Path.Combine(runnerRoot, "scripts", "get-runtimes.ps1"));

        items.Add(File.Exists(exePath)
            ? new PreflightCheckItem(exeLabel, true, false, "Presente.")
            : new PreflightCheckItem(exeLabel, false, false, I18n.T("str.pre.exe_missing")));

        if (!profile.NeedsShaderReplace)
        {
            // These carry the shaders in the program, and do without the libraries of each card maker.
            if (profile.Runtimes.Contains("agility")) items.Add(CheckAgility(runnerRoot, exeDir, hasRuntimeScript));
            return items;
        }

        string shaderReplaceDir = usesBinLayout
            ? Path.Combine(runnerRoot, "bin", "shader-replace")
            : Path.Combine(runnerRoot, "shader-replace");
        string shaderReplaceLabel = usesBinLayout ? "bin\\shader-replace" : "shader-replace";
        items.Add(HasAtLeastOneEntry(shaderReplaceDir)
            ? new PreflightCheckItem(shaderReplaceLabel, true, false, I18n.T("str.pre.shaders_ok"))
            : new PreflightCheckItem(shaderReplaceLabel, false, false, I18n.F("str.pre.shaders_missing_fmt", shaderReplaceLabel)));

        if (!usesBinLayout && Directory.Exists(shaderReplaceDir)
            && File.Exists(Path.Combine(shaderReplaceDir, ".shader-pack-version")))
        {
            items.Add(new PreflightCheckItem(
                shaderReplaceLabel,
                false,
                true,
                I18n.T("str.pre.shaders_mixed")));
        }

        items.Add(CheckAgility(runnerRoot, exeDir, hasRuntimeScript));

        if (!usesBinLayout && hasRuntimeScript)
        {
            string sdlPath = Path.Combine(exeDir, "SDL3.dll");
            string sdlLabel = Path.GetRelativePath(runnerRoot, sdlPath);
            items.Add(File.Exists(sdlPath)
                ? new PreflightCheckItem(sdlLabel, true, false, I18n.T("str.pre.sdl_ok"))
                : new PreflightCheckItem(sdlLabel, false, false, I18n.T("str.pre.no_sdl")));
        }

        string dlssDir = Path.Combine(exeDir, "dlss");
        string dlssLabel = Path.GetRelativePath(runnerRoot, dlssDir);
        items.Add(Directory.Exists(dlssDir)
            ? new PreflightCheckItem(dlssLabel, true, false, "Presente.")
            : new PreflightCheckItem(dlssLabel, false, !usesBinLayout, I18n.F("str.pre.folder_missing_fmt", dlssLabel)));

        string fsrDir = Path.Combine(exeDir, "fsr");
        string fsrLabel = Path.GetRelativePath(runnerRoot, fsrDir);
        items.Add(Directory.Exists(fsrDir)
            ? new PreflightCheckItem(fsrLabel, true, false, "Presente.")
            : new PreflightCheckItem(fsrLabel, false, !usesBinLayout, I18n.F("str.pre.folder_missing_fmt", fsrLabel)));

        return items;
    }

    private static PreflightCheckItem CheckAgility(string runnerRoot, string exeDir, bool hasRuntimeScript)
    {
        string d3d12Core = Path.Combine(exeDir, "D3D12", "D3D12Core.dll");
        string d3d12Label = Path.GetRelativePath(runnerRoot, d3d12Core);
        string missing = hasRuntimeScript
            ? I18n.T("str.pre.no_d3d12_get")
            : I18n.T("str.pre.no_d3d12");
        return File.Exists(d3d12Core)
            ? new PreflightCheckItem(d3d12Label, true, false, I18n.T("str.pre.agility_ok"))
            : new PreflightCheckItem(d3d12Label, false, false, missing);
    }

    private static bool HasAtLeastOneEntry(string dir)
    {
        if (!Directory.Exists(dir))
            return false;

        try
        {
            return Directory.EnumerateFileSystemEntries(dir).Any();
        }
        catch
        {
            return false;
        }
    }
}
