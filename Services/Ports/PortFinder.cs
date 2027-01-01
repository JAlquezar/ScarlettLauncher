using System.IO;
using System.Text.RegularExpressions;

namespace ScarlettLauncher.Services;

public sealed record FoundPort(RunnerProfile Port, PortPlace Place);

/// <summary>
/// Finds the ports that are already on the PC, without importing them: where Windows says that it has programs, in the settings of other
/// launchers, and in the usual folders. It only reads. See docs/INSTALLED_PORTS.md.
/// </summary>
public static class PortFinder
{
    private static readonly string[] Inside = ["", "bin", @"runner\bin", "native", @"target\release"];

    /// <summary>The folders and the files that come with an engine of this family, whatever its name is.</summary>
    private static readonly string[] Signs = ["shader-replace", "D3D12", "game-dir.txt", "options.ini"];

    public static Task<IReadOnlyList<FoundPort>> FindAsync(AppConfig config, IReadOnlyList<RunnerProfile> catalog, CancellationToken ct) =>
        Find(FinderPlaces.Of(config), catalog, new Dictionary<string, PortPlace>(config.PortPlaces), ct);

    private static Task<IReadOnlyList<FoundPort>> Find(FinderPlaces where, IReadOnlyList<RunnerProfile> catalog, Dictionary<string, PortPlace> used, CancellationToken ct) =>
        Task.Run(() => Find(where, catalog, ct, used), ct);

    /// <param name="used">The ones in use. They are not read again: some are of a hundred megabytes, and this is done each time that the launcher opens.</param>
    public static IReadOnlyList<FoundPort> Find(FinderPlaces where, IReadOnlyList<RunnerProfile> catalog, CancellationToken ct, IReadOnlyDictionary<string, PortPlace>? used = null)
    {
        List<FoundPort> found = [.. (used ?? new Dictionary<string, PortPlace>()).Where(u => File.Exists(u.Value.Exe))
            .Join(catalog, u => u.Key, p => p.Id, (u, p) => new FoundPort(p, u.Value), StringComparer.OrdinalIgnoreCase)];
        var known = new PortNames(catalog);
        IReadOnlyList<ToldPlace> told = OtherLaunchers.Read(where, known, ct);
        var folders = told.Where(t => t.Exe.Length > 0).Select(t => Path.GetDirectoryName(t.Exe)!)
            .Concat(where.Programs().Where(p => !string.IsNullOrWhiteSpace(p)))
            .Concat(NamedLikeAPort(where.Local, known)).Concat(NamedLikeAPort(Path.Combine(where.Local, "Programs"), known)).Concat(NamedLikeAPort(where.Roaming, known))
            .Concat(where.Near.SelectMany(n => Children(n).Prepend(n)));

        var looked = new HashSet<string>(found.SelectMany(f => new[] { f.Place.Root, Path.GetDirectoryName(f.Place.Exe)! }), StringComparer.OrdinalIgnoreCase);
        foreach (string folder in folders)
        {
            ct.ThrowIfCancellationRequested();
            if (!looked.Add(Path.TrimEndingDirectorySeparator(folder)) || where.IsOurs(folder)) continue;
            if (Look(folder, where, known, told, inFull: false) is { } port && found.All(f => f.Port.Id != port.Port.Id)) found.Add(port);
        }
        return found;
    }

    /// <summary>The folder that the player picks: there, a program with any name is looked at.</summary>
    public static FoundPort? InFolder(string folder, FinderPlaces where, IReadOnlyList<RunnerProfile> catalog)
    {
        var known = new PortNames(catalog);
        return Look(folder, where, known, OtherLaunchers.Read(where, known, CancellationToken.None), inFull: true);
    }

    /// <summary>Starts using the found ones that are not installed here, except those that the player left. Returns them.</summary>
    public static IReadOnlyList<FoundPort> Adopt(AppConfig config, IReadOnlyList<FoundPort> found)
    {
        var taken = found.Where(f => !LarpInstaller.IsInstalled(f.Port, config) && !config.RefusedPortPlaces.Contains(f.Place.Exe, StringComparer.OrdinalIgnoreCase)).ToList();
        foreach (FoundPort port in taken) Use(config, port);
        IReadOnlyList<RunnerProfile> all = RunnerCatalog.MergeWithCustom(RunnerCatalog.BuiltInRunners(), config.CustomRunners);
        // Whoever has one chosen and installed keeps it.
        if (taken.Count > 0 && !LarpInstaller.IsInstalled(RunnerCatalog.ResolveActive(config, all), config))
            config.ActiveRunnerId = (taken.Find(t => t.Place.LoadsMods) ?? taken[0]).Port.Id;
        return taken;
    }

    public static void Use(AppConfig config, FoundPort found)
    {
        if (found.Port.IsCustom && config.CustomRunners.All(r => r.Id != found.Port.Id)) config.CustomRunners.Add(found.Port);
        config.PortPlaces[found.Port.Id] = found.Place;
        config.RefusedPortPlaces.RemoveAll(p => p.Equals(found.Place.Exe, StringComparison.OrdinalIgnoreCase));
    }

    /// <summary>Stops using it. Its folder stays as it is.</summary>
    public static void Leave(AppConfig config, RunnerProfile port)
    {
        if (!config.PortPlaces.Remove(port.Id, out PortPlace? place)) return;
        config.RefusedPortPlaces.Add(place.Exe);
        if (port.IsCustom) config.CustomRunners.RemoveAll(r => r.Id == port.Id);
    }

    private static FoundPort? Look(string folder, FinderPlaces where, PortNames known, IReadOnlyList<ToldPlace> told, bool inFull)
    {
        List<string> programs = [.. Inside.SelectMany(sub => Files(Path.Combine(folder, sub), "*.exe"))];
        // The engine first: its launcher is a way to it.
        foreach (string exe in programs.OrderBy(p => known.IsLauncher(p) ? 1 : 0))
        {
            if (known.Of(exe, folder) is { } port) return new(port, PlaceOf(port, exe, where, known, told));
        }
        if (!inFull && !Signs.Any(s => Path.Exists(Path.Combine(folder, s)) || Path.Exists(Path.Combine(folder, "bin", s)))) return null;
        foreach (string exe in programs.Where(p => !Regex.IsMatch(Path.GetFileName(p), "unins|setup|crash|redist|webview|launcher|^game_|^Scarlett", RegexOptions.IgnoreCase)).Take(4))
        {
            PortCapabilities can = PortProbe.Inspect(exe);
            if (!can.RunsTitles) continue;
            RunnerProfile port = Unknown(exe, can.Prefix);
            return new(port, PlaceOf(port, exe, where, known, told));
        }
        return null;
    }

    private static RunnerProfile Unknown(string exe, string prefix)
    {
        string name = Path.GetFileNameWithoutExtension(exe), slug = Regex.Replace(name.ToLowerInvariant(), "[^a-z0-9]+", "-").Trim('-');
        return new RunnerProfile
        {
            Id = $"local-{(slug.Length > 0 ? slug : "port")}", Name = name, Description = "", ExeRelativePath = Path.GetFileName(exe), Subfolder = $"Local-{(slug.Length > 0 ? slug : "port")}",
            LaunchKind = "larp", EnvPrefix = prefix, NvProfileCommand = "", PrepareCommand = "none", IsCustom = true,
        };
    }

    private static PortPlace PlaceOf(RunnerProfile port, string exe, FinderPlaces where, PortNames known, IReadOnlyList<ToldPlace> elsewhere)
    {
        string dir = Path.GetDirectoryName(exe)!, inside = Path.GetDirectoryName(port.ExeRelativePath) ?? "";
        string root = inside.Length > 0 && dir.EndsWith('\\' + inside, StringComparison.OrdinalIgnoreCase) ? dir[..^(inside.Length + 1)]
            : Path.GetFileName(dir).Equals("bin", StringComparison.OrdinalIgnoreCase) ? Path.GetDirectoryName(dir)! : dir;
        // A portable one keeps its settings beside it.
        List<ToldPlace> told = [.. OtherLaunchers.ReadFolder(dir, "", known), .. elsewhere];
        ToldPlace? said = told.FirstOrDefault(t => t.Exe.Equals(exe, StringComparison.OrdinalIgnoreCase)) ?? told.FirstOrDefault(t => t.Exe.Length == 0 && t.IsAbout(exe));
        string local = port.LocalFolder.Length > 0 ? Path.Combine(where.Local, port.LocalFolder) : "";

        // What its launcher says, what the player has written in Windows, what is beside it, and the folder of its family.
        string Folder(string? of, string variable, string name) =>
            new[] { of, where.Variable($"{port.VariablePrefix}_{variable}"), Path.Combine(root, name), local.Length > 0 ? Path.Combine(local, name) : null }
                .FirstOrDefault(IsFolder) ?? "";

        string? mods = port.ModsOnlyInLocal ? null : new[] { said?.Mods, where.Variable($"{port.VariablePrefix}_MODS_DIR") }.FirstOrDefault(IsFolder);
        var place = new PortPlace
        {
            Root = root, Exe = exe, DataDir = Folder(said?.Data, "DATA_DIR", "data"), CacheDir = Folder(said?.Cache, "CACHE_DIR", "cache"),
            ShaderReplaceDir = IsFolder(said?.ShaderReplace) ? said!.ShaderReplace! : "",
            ModsDir = mods ?? (port.ModsOnlyInLocal ? Path.Combine(local, "mods") : ""), ModsVariable = mods is null ? "" : "MODS_DIR",
        };
        if (!Path.GetFileName(exe).Equals("larp.exe", StringComparison.OrdinalIgnoreCase)) return place;

        // Many builds share this name, and not all of them load mods.
        switch (PortProbe.ModsOf(exe, port.VariablePrefix))
        {
            case ModLoading.OnlyWhereItIsTold when place.ModsVariable.Length == 0:
                (place.ModsVariable, place.ModsDir) = ("MODS", Path.Combine(root, "mods"));
                break;
            case ModLoading.NoSign:
                place.LoadsMods = new[] { Path.Combine(root, "mods"), Path.Combine(dir, "mods") }.Any(m => Files(m, "*.asi").Concat(Files(m, "*.dll")).Any());
                break;
        }
        return place;
    }

    private static IEnumerable<string> NamedLikeAPort(string folder, PortNames known) => Children(folder).Where(f => known.SoundsLikeOne(Path.GetFileName(f)));

    internal static IReadOnlyList<string> Children(string folder) => List(folder, () => Directory.EnumerateDirectories(folder).Take(400));

    internal static IReadOnlyList<string> Files(string folder, string pattern) => List(folder, () => Directory.EnumerateFiles(folder, pattern).Take(60));

    private static bool IsFolder(string? path) => OtherLaunchers.IsOfThisPc(path) && Directory.Exists(path);

    /// <summary>A folder that cannot be read has nothing for us.</summary>
    private static IReadOnlyList<string> List(string folder, Func<IEnumerable<string>> read)
    {
        try { return Directory.Exists(folder) ? [.. read()] : []; }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or ArgumentException) { return []; }
    }
}
