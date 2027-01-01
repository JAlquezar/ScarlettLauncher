using System.Diagnostics.CodeAnalysis;
using System.IO;
using System.Text.Json;
using Microsoft.Win32;

namespace ScarlettLauncher.Services;

/// <summary>What the settings of another launcher say of a port. Without a program, they are about the one with their name.</summary>
internal sealed record ToldPlace(string Exe, string Word, string? Data, string? Cache, string? Mods, string? ShaderReplace)
{
    public bool IsAbout(string exe) => Word.Length > 0 && Path.GetFileName(exe).StartsWith(Word, StringComparison.OrdinalIgnoreCase);
}

/// <summary>Where to look for ports. The tests give made-up folders.</summary>
public sealed record FinderPlaces(
    string Local, string Roaming, string GameDir, string OwnPorts, IReadOnlyList<string> Usual, Func<IReadOnlyList<string>> Programs, Func<string, string?> Variable)
{
    public static FinderPlaces Of(AppConfig config)
    {
        static string Known(Environment.SpecialFolder folder) => Environment.GetFolderPath(folder);
        string home = Known(Environment.SpecialFolder.UserProfile);
        return new(Known(Environment.SpecialFolder.LocalApplicationData), Known(Environment.SpecialFolder.ApplicationData), config.GameDir, config.RunnerDir,
            [Known(Environment.SpecialFolder.DesktopDirectory), Path.Combine(home, "Downloads")], InstalledPrograms, Environment.GetEnvironmentVariable);
    }

    /// <summary>The usual ones, the folder of the game, the one that has it, and where the first versions of this launcher put the ports.</summary>
    public IEnumerable<string> Near
    {
        get
        {
            if (string.IsNullOrWhiteSpace(GameDir) || !Path.IsPathRooted(GameDir)) return Usual;
            string game = Path.TrimEndingDirectorySeparator(Path.GetFullPath(GameDir));
            // A game in the root of a disk would be a look at the whole disk.
            string? above = Path.GetDirectoryName(game) is { } up && Path.GetDirectoryName(up) is not null ? up : null;
            return [.. Usual, game, .. above is null ? Array.Empty<string>() : [above], Path.Combine(game, "_port", "larpcity")];
        }
    }

    public bool IsOurs(string folder) => OwnPorts.Length > 0 && (Path.GetFullPath(folder) + '\\').StartsWith(Path.TrimEndingDirectorySeparator(Path.GetFullPath(OwnPorts)) + '\\', StringComparison.OrdinalIgnoreCase);

    /// <summary>The folders of the list of programs of Windows.</summary>
    private static IReadOnlyList<string> InstalledPrograms()
    {
        const string list = @"Software\Microsoft\Windows\CurrentVersion\Uninstall";
        var folders = new List<string>();
        foreach ((RegistryHive hive, RegistryView view) in new[] { (RegistryHive.CurrentUser, RegistryView.Default), (RegistryHive.LocalMachine, RegistryView.Registry64), (RegistryHive.LocalMachine, RegistryView.Registry32) })
        {
            try
            {
                using RegistryKey root = RegistryKey.OpenBaseKey(hive, view);
                using RegistryKey? programs = root.OpenSubKey(list);
                foreach (string name in programs?.GetSubKeyNames() ?? [])
                {
                    using RegistryKey? program = programs!.OpenSubKey(name);
                    string folder = (program?.GetValue("InstallLocation") as string ?? "").Trim().Trim('"');
                    if (folder.Length == 0 && program?.GetValue("DisplayIcon") is string icon) folder = Path.GetDirectoryName(icon.Trim().Trim('"').Split(',')[0].Trim('"')) ?? "";
                    if (Path.IsPathRooted(folder)) folders.Add(folder);
                }
            }
            catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or System.Security.SecurityException or ArgumentException)
            {
                // One that cannot be read is one that is not looked at.
            }
        }
        return folders;
    }
}

/// <summary>Reads the settings of the other launchers of ports: the folders that they pass to the game are the ones with the saves and the shaders of the player.</summary>
internal static class OtherLaunchers
{
    public static IReadOnlyList<ToldPlace> Read(FinderPlaces where, PortNames known, CancellationToken ct)
    {
        var told = new List<ToldPlace>();
        foreach (string folder in new[] { where.Local, where.Roaming }.SelectMany(PortFinder.Children))
        {
            ct.ThrowIfCancellationRequested();
            if (known.WordOf(Path.GetFileName(folder)) is not { } word || where.IsOurs(folder)) continue;
            told.AddRange(ReadFolder(folder, word, known));
        }
        return told;
    }

    public static IReadOnlyList<ToldPlace> ReadFolder(string folder, string word, PortNames known)
    {
        var told = new List<ToldPlace>();
        foreach (string file in PortFinder.Files(folder, "*.json"))
        {
            try
            {
                if (new FileInfo(file).Length > 1024 * 1024) continue;
                using JsonDocument settings = JsonDocument.Parse(File.ReadAllText(file));
                Walk(settings.RootElement, word, known, told, 0);
            }
            catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or JsonException)
            {
                // Not settings, or not for us.
            }
        }
        return told;
    }

    /// <summary>A path of another computer is not followed: asking for it would tell that computer who we are.</summary>
    public static bool IsOfThisPc([NotNullWhen(true)] string? path) => !string.IsNullOrWhiteSpace(path) && !path.Contains('\0') && Path.IsPathRooted(path) && !path.StartsWith(@"\\") && !path.StartsWith("//");

    private static void Walk(JsonElement e, string word, PortNames known, List<ToldPlace> told, int depth)
    {
        if (depth > 6) return;
        if (e.ValueKind == JsonValueKind.Array) foreach (JsonElement item in e.EnumerateArray()) Walk(item, word, known, told, depth + 1);
        else if (e.ValueKind == JsonValueKind.String && Program(e.GetString(), known) is { } alone) told.Add(new(alone, "", null, null, null, null));
        if (e.ValueKind != JsonValueKind.Object) return;

        string? data = null, cache = null, mods = null, shaders = null, exe = null;
        foreach (JsonProperty p in e.EnumerateObject())
        {
            if (p.Value.ValueKind != JsonValueKind.String) { Walk(p.Value, word, known, told, depth + 1); continue; }
            string value = p.Value.GetString()!.Trim();
            switch (p.Name.ToLowerInvariant().Replace("_", ""))
            {
                case "datadir": data = value; break;
                case "cachedir": cache = value; break;
                case "modsdir": mods = value; break;
                case "shaderreplace": shaders = value; break;
                default: exe ??= Program(value, known); break;
            }
        }
        if (exe is not null || data is not null || cache is not null || mods is not null) told.Add(new(exe ?? "", word, data, cache, mods, shaders));
    }

    private static string? Program(string? text, PortNames known)
    {
        if (!IsOfThisPc(text)) return null;
        if (File.Exists(text)) return known.IsProgram(text) ? Path.GetFullPath(text) : null;
        return new[] { text, Path.Combine(text, "bin") }.SelectMany(d => PortFinder.Files(d, "*.exe")).FirstOrDefault(known.IsProgram);
    }
}
