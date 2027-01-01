using System.IO;

namespace ScarlettLauncher.Services;

/// <summary>Which port a program is, by its name and by what is beside it.</summary>
internal sealed class PortNames
{
    /// <summary>Launchers of other projects that say where they have a port.</summary>
    private static readonly string[] OtherWords = ["larp", "vodka", "americas", "victory", "oceandrive", "foxhound", "gimzzy", "kilo-nvidia"];

    private readonly Dictionary<string, RunnerProfile> _engines = new(StringComparer.OrdinalIgnoreCase), _launchers = new(StringComparer.OrdinalIgnoreCase);
    private readonly HashSet<string> _words = new(OtherWords, StringComparer.OrdinalIgnoreCase);
    private readonly IReadOnlyList<RunnerProfile> _catalog;

    public PortNames(IReadOnlyList<RunnerProfile> catalog)
    {
        _catalog = catalog;
        foreach (RunnerProfile port in catalog.Where(p => !p.IsCustom))
        {
            string engine = Path.GetFileName(port.ExeRelativePath), launcher = Path.GetFileName(port.LauncherRelativePath);
            if (engine.Length > 0) _engines.TryAdd(engine, port);
            // These two names are of several ports, and say nothing by themselves.
            if (launcher.Length > 0 && launcher is not ("launch.exe" or "larp-launcher.exe")) _launchers.TryAdd(launcher, port);
            if (engine.Length > 0) _words.Add(Path.GetFileNameWithoutExtension(engine));
            if (port.Subfolder.Length > 3) _words.Add(port.Subfolder);
        }
        if (Port("victory") is { } victory) _engines.TryAdd("Foxhound.exe", victory);
    }

    public bool SoundsLikeOne(string folder) => _words.Any(w => folder.Contains(w, StringComparison.OrdinalIgnoreCase));

    public string? WordOf(string folder) => _words.Where(w => folder.Contains(w, StringComparison.OrdinalIgnoreCase)).MaxBy(w => w.Length);

    public bool IsProgram(string path) => _engines.ContainsKey(Path.GetFileName(path)) || _launchers.ContainsKey(Path.GetFileName(path));

    public bool IsLauncher(string path) => !_engines.ContainsKey(Path.GetFileName(path));

    /// <param name="folder">The one that is being looked at: its name tells apart the builds that share the one of the program.</param>
    public RunnerProfile? Of(string exe, string folder)
    {
        string name = Path.GetFileName(exe), dir = Path.GetDirectoryName(exe)!;
        if (name.Equals("larp-launcher.exe", StringComparison.OrdinalIgnoreCase)) return IsLarpMoreBetter(dir) ? Port("larp-more-better") : null;
        if (_launchers.TryGetValue(name, out RunnerProfile? own) && own.UsesOwnLauncher) return own;
        if (!_engines.TryGetValue(name, out RunnerProfile? port)) return null;
        if (name.Equals("victory.exe", StringComparison.OrdinalIgnoreCase)) return PortProbe.Mentions(exe, "revictory") ? Port("revictory") : Port("victory");
        if (!name.Equals("larp.exe", StringComparison.OrdinalIgnoreCase)) return port;
        if (IsLarpMoreBetter(dir)) return null;  // its launcher is the one that starts it
        bool Says(string word) => folder.Contains(word, StringComparison.OrdinalIgnoreCase);
        return Port(Says("iceboerg") ? "larp-iceboerg" : Says("sixmoon") ? "sixmoon-nvidia" : Says("amd") ? "larpcity-amd" : "larpcity-nvidia") ?? port;
    }

    private RunnerProfile? Port(string id) => _catalog.FirstOrDefault(p => p.Id == id);

    private static bool IsLarpMoreBetter(string dir) => File.Exists(Path.Combine(dir, "larp-launcher.exe"))
        && (File.Exists(Path.Combine(dir, "larp-manifest.json")) || File.Exists(Path.Combine(dir, "larp-game-dir.txt")) || File.Exists(Path.Combine(dir, "larp_runtime.dll")) || File.Exists(Path.Combine(dir, "tools", "larp_runtime.dll")));
}
