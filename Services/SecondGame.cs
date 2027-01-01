using System.IO;

namespace ScarlettLauncher.Services;

/// <summary>Who this launcher is open for. With <c>--profile name</c> it is another player, with its own settings, key and game.</summary>
public static class LauncherProfile
{
    /// <summary>The one that the button of the settings opens.</summary>
    public const string Second = "second";

    /// <summary>The game is told it, so that its plugin looks for the launcher that opened it and not for the other one.</summary>
    public const string Variable = "SCARLETT_LAUNCHER";

    public static string Name { get; private set; } = "";

    public static bool IsMain => Name.Length == 0;

    public static string MainDir { get; } =
        Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "ScarlettLauncher");

    public static string Dir => DirOf(Name);

    public static string DirOf(string name) => name.Length == 0 ? MainDir : Path.Combine(MainDir, "profiles", name);

    /// <summary>What Windows knows each launcher by: its only window and the pipe of its links.</summary>
    public static string Own(string name) => IsMain ? name : $"{name}.{Name}";

    public static void Choose(IReadOnlyList<string> args) => Name = Read(args);

    /// <summary>It is a folder and the name of a pipe, so only what is good for both stays.</summary>
    public static string Read(IReadOnlyList<string> args)
    {
        for (int i = 0; i + 1 < args.Count; i++)
        {
            if (!args[i].Equals("--profile", StringComparison.OrdinalIgnoreCase)) continue;
            string name = string.Concat(args[i + 1].Where(c => char.IsAsciiLetterOrDigit(c) || c is '-' or '_')).ToLowerInvariant();
            return name.Length > 24 ? name[..24] : name;
        }
        return "";
    }
}

/// <summary>
/// Two games in one PC. The second player has a copy of the port, because both games would read the same session in its folder of mods;
/// the shaders, which are gigabytes, are the ones of the first. See docs/TWO_GAMES.md.
/// </summary>
public static class SecondGame
{
    /// <summary>A port is some hundreds of megabytes. Above this, its folder has other things in it.</summary>
    private const long MostBytes = 3L << 30;

    /// <summary>What each game has of its own, besides the folders that the port was told.</summary>
    private static readonly string[] NotCopied = ["cache", "data", "data-online", "logs", "mods", "scripts"];

    /// <summary>The settings of the second player the first time: those of the first, as somebody else and in a small window.</summary>
    public static AppConfig Start(AppConfig first)
    {
        AppConfig config = ConfigStore.Copy(first);
        string name = first.Profile.Nickname.Trim();
        config.Profile.PlayerId = Guid.NewGuid().ToString("N");
        config.Profile.Nickname = (name.Length > 20 ? name[..20] : name) + "_2";
        config.DisplayMode = "windowed";
        config.ResolutionOverride = "1280x720";
        config.ConsoleMode = "series-s";
        config.Hdr = false;
        config.LazyPipelines = true;  // with little memory free, preparing all the shaders again takes longer than playing
        config.EnableDiscordRpc = false;
        config.AutoCheckLauncherUpdates = false;
        config.AutoUpdateInstalledPorts = false;
        config.AutoBackupSavesOnLaunch = false;
        config.FindInstalledPorts = false;
        config.OnboardingTourCompleted = true;
        return config;
    }

    /// <summary>The game and the port are always those of the first. Returns why it cannot be, or nothing.</summary>
    public static string Follow(AppConfig config, AppConfig first, string dir)
    {
        config.GameDir = first.GameDir;
        RunnerProfile port = Port(first);
        config.ActiveRunnerId = port.Id;
        config.CustomRunners = first.CustomRunners;
        config.RunnerDir = Path.Combine(dir, "online");
        config.PortPlaces = new Dictionary<string, PortPlace>(StringComparer.OrdinalIgnoreCase);
        if (!LarpInstaller.IsInstalled(port, first)) return I18n.F("str.second.no_port_fmt", port.Name);
        if (port.ModsOnlyInLocal) return I18n.F("str.second.port_cannot_fmt", port.Name);

        PortPlace? place = PortFolders.Place(port, first);
        string from = PortFolders.Root(port, first), to = Path.Combine(dir, "port", Path.GetFileName(PortFolders.Own(port, first)));
        config.PortPlaces[port.Id] = new PortPlace
        {
            Root = to,
            Exe = Path.Combine(to, Path.GetRelativePath(from, LarpInstaller.ExePath(port, first))),
            DataDir = Path.Combine(to, "data"),
            ModsDir = Path.Combine(to, "mods"),
            CacheDir = PortFolders.Cache(port, first),
            ShaderReplaceDir = place?.ShaderReplaceDir ?? "",
            ModsVariable = place?.ModsVariable ?? "",
            LoadsMods = place?.LoadsMods ?? true,
        };
        return "";
    }

    public static RunnerProfile Port(AppConfig config) =>
        RunnerCatalog.ResolveActive(config, RunnerCatalog.MergeWithCustom(RunnerCatalog.BuiltInRunners(), config.CustomRunners));

    /// <summary>Leaves the copy of the port as the original is now. Only what changed is copied. Returns how many bytes.</summary>
    public static long CopyPort(AppConfig config, AppConfig first, Action<long, long>? progress = null, CancellationToken ct = default)
    {
        RunnerProfile port = Port(first);
        string from = PortFolders.Root(port, first), to = config.PortPlaces[port.Id].Root;
        string[] apart = [PortFolders.Data(port, first), PortFolders.Cache(port, first), PortFolders.Mods(port, first), first.GameDir, to,
            .. NotCopied.Select(n => Path.Combine(from, n))];

        var wanted = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        var changed = new List<(FileInfo File, string To)>();
        long all = 0;
        foreach (FileInfo file in Files(new DirectoryInfo(from), apart, ct))
        {
            string target = Path.Combine(to, Path.GetRelativePath(from, file.FullName));
            wanted.Add(target);
            if ((all += file.Length) > MostBytes) throw new InvalidOperationException(I18n.F("str.second.too_big_fmt", from));
            var there = new FileInfo(target);
            if (!there.Exists || there.Length != file.Length || there.LastWriteTimeUtc != file.LastWriteTimeUtc) changed.Add((file, target));
        }

        long total = changed.Sum(c => c.File.Length), done = 0;
        foreach ((FileInfo file, string target) in changed)
        {
            ct.ThrowIfCancellationRequested();
            Directory.CreateDirectory(Path.GetDirectoryName(target)!);
            file.CopyTo(target, overwrite: true);
            progress?.Invoke(done += file.Length, total);
        }
        // A library of an older version would be loaded with the new ones.
        foreach (FileInfo old in Files(new DirectoryInfo(to), [.. NotCopied.Select(n => Path.Combine(to, n))], ct))
            if (!wanted.Contains(old.FullName)) old.Delete();
        foreach (string own in new[] { "data", "mods" }) Directory.CreateDirectory(Path.Combine(to, own));
        return total;
    }

    private static IEnumerable<FileInfo> Files(DirectoryInfo folder, string[] apart, CancellationToken ct)
    {
        ct.ThrowIfCancellationRequested();
        if (!folder.Exists) yield break;
        foreach (FileInfo file in folder.EnumerateFiles()) yield return file;
        foreach (DirectoryInfo inside in folder.EnumerateDirectories())
        {
            if (apart.Contains(Path.TrimEndingDirectorySeparator(inside.FullName), StringComparer.OrdinalIgnoreCase)) continue;
            foreach (FileInfo file in Files(inside, apart, ct)) yield return file;
        }
    }
}
