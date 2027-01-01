using System.IO;

namespace ScarlettLauncher.Services;

/// <summary>
/// Copies of ScarlettNet.asi outside of the place where the launcher keeps it up to date. The ports load every .asi of several
/// folders, so an old copy, or a "ScarlettNet (1).asi" next to the good one, goes into the game together with it.
/// </summary>
public static class PluginCopies
{
    private static readonly string[] Inside = ["", "mods", "plugins", "scripts"];

    public static IReadOnlyList<string> Find(RunnerProfile runner, AppConfig config, string? localAppData = null)
    {
        string root = LarpInstaller.RunnerRootDir(runner, config);
        string exeDir = Path.GetDirectoryName(LarpInstaller.ExePath(runner, config)) ?? "";
        localAppData ??= Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData);

        var folders = new[] { root, exeDir, config.GameDir }
            .Where(p => !string.IsNullOrWhiteSpace(p) && Path.IsPathRooted(p))
            .SelectMany(p => Inside.Select(sub => Path.Combine(p, sub)))
            .Append(Path.Combine(localAppData, "larp", "mods"));

        // The launcher can live in the folder of the game, and the copy that it installs from is not a wrong one.
        string own = Real(Path.Combine(AppContext.BaseDirectory, "plugins"));
        string good = Path.Combine(Real(ScarlettNetBridge.ModsDirectory(runner, config)), "ScarlettNet.asi");
        return folders.Select(Real).Distinct(StringComparer.OrdinalIgnoreCase)
            .Where(folder => !folder.Equals(own, StringComparison.OrdinalIgnoreCase))
            .SelectMany(Plugins)
            .Where(path => !path.Equals(good, StringComparison.OrdinalIgnoreCase))
            .ToList();
    }

    /// <summary>Renames them, so that nothing loads them and nothing is lost. Returns the ones that could not be.</summary>
    public static IReadOnlyList<string> SetAside(IEnumerable<string> copies)
    {
        var stayed = new List<string>();
        foreach (string path in copies)
        {
            string target = path + ".disabled";
            for (int n = 2; File.Exists(target); n++) target = $"{path}.{n}.disabled";
            try
            {
                File.Move(path, target);
            }
            catch (Exception ex) when (ex is IOException or UnauthorizedAccessException)
            {
                stayed.Add(path);
            }
        }
        return stayed;
    }

    public static ReadinessCheck Check(RunnerProfile runner, AppConfig config)
    {
        IReadOnlyList<string> copies = Find(runner, config);
        string title = I18n.T("str.preflight.copies_title");
        return copies.Count == 0
            ? new ReadinessCheck("plugin_copies", title, ReadinessStatus.Ok, I18n.T("str.preflight.copies_none"))
            : new ReadinessCheck("plugin_copies", title, ReadinessStatus.Warn,
                I18n.F("str.preflight.copies_found_fmt", string.Join(" · ", copies)), I18n.T("str.preflight.copies_fix"));
    }

    private static string Real(string folder)
    {
        string full = Path.TrimEndingDirectorySeparator(Path.GetFullPath(folder));
        try
        {
            return new DirectoryInfo(full).ResolveLinkTarget(returnFinalTarget: true)?.FullName is { } target
                ? Path.TrimEndingDirectorySeparator(target)
                : full;
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException)
        {
            return full;
        }
    }

    private static IEnumerable<string> Plugins(string folder)
    {
        try
        {
            return Directory.Exists(folder) ? Directory.GetFiles(folder, "ScarlettNet*.asi") : [];
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException)
        {
            return [];
        }
    }
}
