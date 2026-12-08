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
/// Validates critical game and runner files before starting <c>larp.exe</c> so missing assets are surfaced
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

        if (!profile.IsLarpCompatible)
        {
            string genericExe = LarpInstaller.ExePath(profile, config);
            items.Add(!string.IsNullOrEmpty(genericExe) && File.Exists(genericExe)
                ? new PreflightCheckItem(Path.GetFileName(genericExe), true, false, "Ejecutable presente.")
                : new PreflightCheckItem(profile.Name, false, false, "No se encontró el ejecutable .exe del runner."));
            return items;
        }

        string exePath = Path.Combine(runnerRoot, "bin", "larp.exe");
        items.Add(File.Exists(exePath)
            ? new PreflightCheckItem("bin\\larp.exe", true, false, "Presente.")
            : new PreflightCheckItem("bin\\larp.exe", false, false, "Falta el ejecutable del runner."));

        string shaderReplaceDir = Path.Combine(runnerRoot, "bin", "shader-replace");
        items.Add(HasAtLeastOneEntry(shaderReplaceDir)
            ? new PreflightCheckItem("bin\\shader-replace", true, false, "Shaders de reemplazo presentes.")
            : new PreflightCheckItem("bin\\shader-replace", false, false, "Carpeta ausente o vacía. Reinstala el paquete FULL."));

        string d3d12Core = Path.Combine(runnerRoot, "bin", "D3D12", "D3D12Core.dll");
        items.Add(File.Exists(d3d12Core)
            ? new PreflightCheckItem("bin\\D3D12\\D3D12Core.dll", true, false, "Agility SDK presente.")
            : new PreflightCheckItem("bin\\D3D12\\D3D12Core.dll", false, false, "Falta D3D12Core.dll. Reinstala el paquete FULL."));

        string dlssDir = Path.Combine(runnerRoot, "bin", "dlss");
        items.Add(Directory.Exists(dlssDir)
            ? new PreflightCheckItem("bin\\dlss", true, false, "Presente.")
            : new PreflightCheckItem("bin\\dlss", false, false, "Falta carpeta bin\\dlss."));

        string fsrDir = Path.Combine(runnerRoot, "bin", "fsr");
        items.Add(Directory.Exists(fsrDir)
            ? new PreflightCheckItem("bin\\fsr", true, false, "Presente.")
            : new PreflightCheckItem("bin\\fsr", false, false, "Falta carpeta bin\\fsr."));

        return items;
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
