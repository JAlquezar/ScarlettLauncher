using System.IO;

namespace ScarlettLauncher.Services;

/// <summary>
/// A port that somebody else installed, used where it is. Scarlett does not update it nor take it away: it only puts its plugin in
/// the folder of mods. A folder left empty is one that nobody named, and then the port uses its own.
/// </summary>
public sealed class PortPlace
{
    public string Root { get; set; } = "";
    public string Exe { get; set; } = "";
    public string DataDir { get; set; } = "";
    public string CacheDir { get; set; } = "";
    public string ModsDir { get; set; } = "";
    public string ShaderReplaceDir { get; set; } = "";

    /// <summary>How the port is told its folder of mods: <c>MODS_DIR</c>, <c>MODS</c>, or nothing when it looks there by itself.</summary>
    public string ModsVariable { get; set; } = "";

    /// <summary>Nothing in the program says that it loads mods: with it one can play alone, not in a server.</summary>
    public bool LoadsMods { get; set; } = true;
}

/// <summary>Where the things of a port are, whoever installed it.</summary>
public static class PortFolders
{
    public static PortPlace? Place(RunnerProfile port, AppConfig config) =>
        config.PortPlaces.TryGetValue(port.Id, out PortPlace? place) && File.Exists(place.Exe) ? place : null;

    /// <summary>The folder where Scarlett installs it, and where it keeps what is played online.</summary>
    public static string Own(RunnerProfile port, AppConfig config) =>
        Path.Combine(config.RunnerDir, string.IsNullOrWhiteSpace(port.Subfolder) ? "Larp" : port.Subfolder);

    public static string Root(RunnerProfile port, AppConfig config) => Place(port, config)?.Root ?? Own(port, config);

    public static string Data(RunnerProfile port, AppConfig config) => Named(Place(port, config)?.DataDir) ?? Path.Combine(Root(port, config), "data");

    public static string Cache(RunnerProfile port, AppConfig config) => Named(Place(port, config)?.CacheDir) ?? Path.Combine(Root(port, config), "cache");

    public static string Mods(RunnerProfile port, AppConfig config) => Named(Place(port, config)?.ModsDir) ?? Path.Combine(Root(port, config), "mods");

    /// <summary>The folder that has the one of the mods, which is where the list of installed mods is kept.</summary>
    public static string ModsRoot(RunnerProfile port, AppConfig config) =>
        Path.GetFileName(Mods(port, config)).Equals("mods", StringComparison.OrdinalIgnoreCase) ? Path.GetDirectoryName(Mods(port, config))! : Root(port, config);

    /// <summary>Before writing where the port is: what somebody else installed is theirs to change.</summary>
    public static void EnsureOurs(RunnerProfile port, AppConfig config)
    {
        if (Place(port, config) is { } place) throw new InvalidOperationException(I18n.F("str.ports.err_not_ours_fmt", port.Name, place.Root));
    }

    private static string? Named(string? folder) => string.IsNullOrWhiteSpace(folder) ? null : folder;
}
