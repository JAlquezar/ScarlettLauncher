using System.Collections.Concurrent;
using System.IO;
using System.Text;

namespace ScarlettLauncher.Services;

/// <summary>What the program of a port reads, found in its own text without starting it.</summary>
public sealed record PortCapabilities(string Prefix, IReadOnlySet<string> Options, bool RunsTitles)
{
    public static readonly PortCapabilities Unknown = new("", new HashSet<string>(), false);
}

public enum ModLoading { Loads, OnlyWhereItIsTold, NoSign }

/// <summary>
/// The engines of the family name their variables <c>PREFIX_NAME</c>. Looking for those names in the program tells
/// which settings this very version has, and lets a port nobody described be started.
/// </summary>
public static class PortProbe
{
    private const long LargestProgram = 400L * 1024 * 1024;
    private static readonly ConcurrentDictionary<string, PortCapabilities> Known = new(StringComparer.OrdinalIgnoreCase);

    public static PortCapabilities? Cached(string exePath) => Known.TryGetValue(KeyOf(exePath), out PortCapabilities? found) ? found : null;

    public static Task<PortCapabilities> InspectAsync(string exePath, string prefix, CancellationToken ct) =>
        Task.Run(() => Inspect(exePath, prefix), ct);

    public static PortCapabilities Inspect(string exePath, string prefix = "")
    {
        string key = KeyOf(exePath);
        if (key.Length == 0) return PortCapabilities.Unknown;
        if (Known.TryGetValue(key, out PortCapabilities? known)) return known;
        PortCapabilities found;
        try
        {
            found = new FileInfo(exePath).Length > LargestProgram
                ? PortCapabilities.Unknown
                : Read(File.ReadAllBytes(exePath), prefix);
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException)
        {
            return PortCapabilities.Unknown;
        }
        Known[key] = found;
        return found;
    }

    public static PortCapabilities Read(ReadOnlySpan<byte> program, string prefix)
    {
        string used = prefix.Length > 0 ? prefix : FindPrefix(program);
        if (used.Length == 0) return PortCapabilities.Unknown;
        var options = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        foreach (PortOption option in PortOptions.All)
            if (Names(program, $"{used}_{option.Key}")) options.Add(option.Key);
        bool runs = program.IndexOf("--execute"u8) >= 0 && Names(program, $"{used}_GAME_DIR");
        return new PortCapabilities(used, options, runs);
    }

    /// <summary>
    /// The text of these programs is glued together (<c>LARP_HDRLARP_LOG</c>), so a capital letter after the name
    /// proves nothing. An underscore does: it is a longer name.
    /// </summary>
    private static bool Names(ReadOnlySpan<byte> program, string name)
    {
        byte[] wanted = Encoding.ASCII.GetBytes(name);
        while (true)
        {
            int at = program.IndexOf(wanted);
            if (at < 0) return false;
            program = program[(at + wanted.Length)..];
            if (program.Length == 0 || program[0] != (byte)'_') return true;
        }
    }

    /// <summary>The word before <c>_GAME_DIR</c>, taking the one that also stands before <c>_CACHE_DIR</c>.</summary>
    private static string FindPrefix(ReadOnlySpan<byte> program)
    {
        ReadOnlySpan<byte> rest = program, mark = "_GAME_DIR"u8;
        while (true)
        {
            int at = rest.IndexOf(mark);
            if (at < 0) return "";
            int start = at;
            while (start > 0 && at - start < 16 && rest[start - 1] is >= (byte)'A' and <= (byte)'Z') start--;
            // Glued to the name before it, the word may be longer than the prefix, and the end of the prefix is a
            // word too: the one that starts the most names is it.
            string best = "";
            int most = 3;
            for (int from = at - 2; from >= start; from--)
            {
                string candidate = Encoding.ASCII.GetString(rest[from..at]);
                if (Count(program, candidate + "_") < 12 || !Names(program, candidate + "_CACHE_DIR")) continue;
                int starts = Starts(program, candidate);
                if (starts > most) (best, most) = (candidate, starts);
            }
            if (best.Length > 0) return best;
            rest = rest[(at + mark.Length)..];
        }
    }

    /// <summary>How many names it starts: before it there is something that cannot be part of the same word.</summary>
    private static int Starts(ReadOnlySpan<byte> program, string candidate)
    {
        byte[] wanted = Encoding.ASCII.GetBytes(candidate + "_");
        int clean = 0, from = 0;
        while (true)
        {
            int at = program[from..].IndexOf(wanted);
            if (at < 0) return clean;
            at += from;
            if (at == 0 || program[at - 1] is not ((>= (byte)'A' and <= (byte)'Z') or (byte)'_')) clean++;
            from = at + wanted.Length;
        }
    }

    private static int Count(ReadOnlySpan<byte> program, string text)
    {
        byte[] wanted = Encoding.ASCII.GetBytes(text);
        int count = 0;
        for (int at; count < 12 && (at = program.IndexOf(wanted)) >= 0; count++) program = program[(at + wanted.Length)..];
        return count;
    }

    /// <summary>Whether the program loads mods, by the names that it reads. One too small to be an engine tells nothing.</summary>
    public static ModLoading ModsOf(string exePath, string prefix)
    {
        byte[] program = Text(exePath);
        if (program.Length < 64 * 1024 || Names(program, prefix + "_NO_MODS") || Names(program, prefix + "_MODS_DIR")) return ModLoading.Loads;
        return Names(program, prefix + "_MODS") ? ModLoading.OnlyWhereItIsTold : ModLoading.NoSign;
    }

    public static bool Mentions(string exePath, string word) => Text(exePath).AsSpan().IndexOf(Encoding.ASCII.GetBytes(word)) >= 0;

    private static byte[] Text(string exePath)
    {
        try { return new FileInfo(exePath).Length > LargestProgram ? [] : File.ReadAllBytes(exePath); }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException) { return []; }
    }

    private static string KeyOf(string exePath)
    {
        try
        {
            var file = new FileInfo(exePath);
            return file.Exists ? $"{file.FullName}|{file.Length}|{file.LastWriteTimeUtc.Ticks}" : "";
        }
        catch (Exception ex) when (ex is IOException or ArgumentException or UnauthorizedAccessException)
        {
            return "";
        }
    }
}
