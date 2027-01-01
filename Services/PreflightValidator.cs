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
                .Select(c => c.IsWarningOnly ? $"[Aviso] {c.Name}: {c.Detail}" : $"[Falta] {c.Name}: {c.Detail}")
                .ToList();

            return issues.Count == 0 ? "Todas las comprobaciones previas correctas." : string.Join("\n", issues);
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
                "Carpeta del juego no seleccionada o no existe."));
            return items;
        }

        string exePath = Path.Combine(gameDir, GameLocator.ExeName);
        items.Add(File.Exists(exePath)
            ? new PreflightCheckItem(GameLocator.ExeName, true, false, "Presente.")
            : new PreflightCheckItem(GameLocator.ExeName, false, false, $"No encontrado en {gameDir}."));
        if (File.Exists(exePath) && GameBuild.Explain(GameBuild.Read(exePath)) is { } problem)
            items.Add(new PreflightCheckItem(GameLocator.ExeName, false, true, problem));

        bool hasRpf = false;
        try
        {
            hasRpf = Directory.EnumerateFiles(gameDir, "*.rpf", SearchOption.TopDirectoryOnly).Any();
        }
        catch (Exception ex)
        {
            items.Add(new PreflightCheckItem("Archivos .rpf", false, false, $"Error al leer carpeta: {ex.Message}"));
        }

        string appdataPath = Path.Combine(gameDir, "appdata0.rpf");
        bool hasAppdata = File.Exists(appdataPath);
        if (hasRpf && hasAppdata)
        {
            items.Add(new PreflightCheckItem("Archivos .rpf", true, false, "appdata0.rpf y paquetes presentes."));
        }
        else if (!hasRpf)
        {
            items.Add(new PreflightCheckItem("Archivos .rpf", false, false, "No hay archivos .rpf junto al ejecutable."));
        }
        else
        {
            items.Add(new PreflightCheckItem("appdata0.rpf", false, false, "Falta appdata0.rpf en la carpeta del juego."));
        }

        string ttdbPath = Path.Combine(gameDir, "data", "ttdb", "graphics", "ttdb_graphics.ttpf");
        items.Add(File.Exists(ttdbPath)
            ? new PreflightCheckItem("ttdb_graphics.ttpf", true, true, "Presente.")
            : new PreflightCheckItem(
                "ttdb_graphics.ttpf",
                false,
                true,
                "No encontrado en data\\ttdb\\graphics\\ (puede causar crash +0x3e42541 tras la pantalla de título)."));

        return items;
    }

    private static List<PreflightCheckItem> ValidateRunner(string runnerRoot, RunnerProfile profile, AppConfig config)
    {
        var items = new List<PreflightCheckItem>();

        if (string.IsNullOrWhiteSpace(runnerRoot) || !Directory.Exists(runnerRoot))
        {
            items.Add(new PreflightCheckItem(profile.Name, false, false, "El runner no está instalado."));
            return items;
        }

        if (!profile.IsLarpCompatible || PortLaunch.OpensOwnLauncher(profile, config))
        {
            string genericExe = profile.IsLarpCompatible ? PortLaunch.OwnLauncherPath(profile, config) : LarpInstaller.ExePath(profile, config);
            items.Add(!string.IsNullOrEmpty(genericExe) && File.Exists(genericExe)
                ? new PreflightCheckItem(Path.GetFileName(genericExe), true, false, "Ejecutable presente.")
                : new PreflightCheckItem(profile.Name, false, false, "No se encontró el ejecutable .exe del runner."));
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
            : new PreflightCheckItem(exeLabel, false, false, "Falta el ejecutable del runner."));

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
            ? new PreflightCheckItem(shaderReplaceLabel, true, false, "Shaders de reemplazo presentes.")
            : new PreflightCheckItem(shaderReplaceLabel, false, false, $"Carpeta {shaderReplaceLabel} ausente o vacía. Reinstala el port."));

        if (!usesBinLayout && Directory.Exists(shaderReplaceDir)
            && File.Exists(Path.Combine(shaderReplaceDir, ".shader-pack-version")))
        {
            items.Add(new PreflightCheckItem(
                shaderReplaceLabel,
                false,
                true,
                "Se detectaron shaders externos mezclados (.shader-pack-version). Usa Ajustes -> PC y Componentes para revisar o reinstala el port."));
        }

        items.Add(CheckAgility(runnerRoot, exeDir, hasRuntimeScript));

        if (!usesBinLayout && hasRuntimeScript)
        {
            string sdlPath = Path.Combine(exeDir, "SDL3.dll");
            string sdlLabel = Path.GetRelativePath(runnerRoot, sdlPath);
            items.Add(File.Exists(sdlPath)
                ? new PreflightCheckItem(sdlLabel, true, false, "SDL3 presente.")
                : new PreflightCheckItem(sdlLabel, false, false, "Falta SDL3.dll. Pulsa Instalar / Reparar para descargar runtimes verificados."));
        }

        string dlssDir = Path.Combine(exeDir, "dlss");
        string dlssLabel = Path.GetRelativePath(runnerRoot, dlssDir);
        items.Add(Directory.Exists(dlssDir)
            ? new PreflightCheckItem(dlssLabel, true, false, "Presente.")
            : new PreflightCheckItem(dlssLabel, false, !usesBinLayout, $"Falta carpeta {dlssLabel}."));

        string fsrDir = Path.Combine(exeDir, "fsr");
        string fsrLabel = Path.GetRelativePath(runnerRoot, fsrDir);
        items.Add(Directory.Exists(fsrDir)
            ? new PreflightCheckItem(fsrLabel, true, false, "Presente.")
            : new PreflightCheckItem(fsrLabel, false, !usesBinLayout, $"Falta carpeta {fsrLabel}."));

        return items;
    }

    private static PreflightCheckItem CheckAgility(string runnerRoot, string exeDir, bool hasRuntimeScript)
    {
        string d3d12Core = Path.Combine(exeDir, "D3D12", "D3D12Core.dll");
        string d3d12Label = Path.GetRelativePath(runnerRoot, d3d12Core);
        string missing = hasRuntimeScript
            ? "Falta D3D12Core.dll. Pulsa Instalar / Reparar para descargar runtimes verificados."
            : "Falta D3D12Core.dll. Pulsa Instalar / Reparar.";
        return File.Exists(d3d12Core)
            ? new PreflightCheckItem(d3d12Label, true, false, "Agility SDK presente.")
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
