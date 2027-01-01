using System.Globalization;
using System.IO;
using System.Text;

namespace ScarlettLauncher.Services;

/// <summary>What the plugin wrote about the last time that the game closed by itself (<c>native/ScarlettNet/CrashLog.h</c>).</summary>
/// <param name="Kind"><c>fault</c>, <c>hang</c> or <c>stopped</c>: the last one is a game that stopped and never went on.</param>
/// <param name="Place">Module and offset where it fell, or where the game had stopped.</param>
/// <param name="Inside">The function of the game that Scarlett was calling in that moment, or empty.</param>
public sealed record PluginFall(DateTime AtUtc, string Kind, string Code, string Place, string Phase, string Inside, bool WaitsForAnother)
{
    public bool Hung => Kind is "hang" or "stopped";
    public string Module => Place.Split('+')[0];
}

public static class PluginFallLog
{
    public const string FileName = "ScarlettNet_crashes.log";
    private const int TailBytes = 64 * 1024;
    private const string Mark = "[crash] ";

    public static PluginFall? Last(string modsDir, DateTime sinceUtc)
    {
        try
        {
            string path = Path.Combine(modsDir, FileName);
            if (!File.Exists(path)) return null;
            using var stream = new FileStream(path, FileMode.Open, FileAccess.Read, FileShare.ReadWrite | FileShare.Delete);
            stream.Seek(Math.Max(0, stream.Length - TailBytes), SeekOrigin.Begin);
            using var reader = new StreamReader(stream, Encoding.UTF8);
            return Parse(reader.ReadToEnd()) is { } fall && fall.AtUtc >= sinceUtc ? fall : null;
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException)
        {
            return null;  // the diagnosis by the exit code is still there
        }
    }

    public static PluginFall? Parse(string log)
    {
        PluginFall? last = null;
        string pid = "";
        bool first = false;
        foreach (string raw in log.Split('\n'))
        {
            string line = raw.TrimEnd('\r');
            if (!line.StartsWith(Mark, StringComparison.Ordinal)) continue;
            string said = line[Mark.Length..];
            if (said.StartsWith("went on", StringComparison.Ordinal)) { last = null; continue; }
            if (Field(said, "kind") is { Length: > 0 } kind)
            {
                PluginFall? before = last;
                string process = Field(said, "pid");
                last = null;
                first = false;
                if (!DateTime.TryParse(said.Split(' ')[0], CultureInfo.InvariantCulture, DateTimeStyles.AdjustToUniversal | DateTimeStyles.AssumeUniversal, out DateTime at)) continue;
                // The watchdog of the game fell because the game had stopped: where it stopped was written some seconds before.
                if (kind == "hang" && before is { Kind: "stopped" } && process == pid) { last = before with { Kind = "hang", AtUtc = at }; continue; }
                pid = process;
                last = new PluginFall(at, kind, Field(said, "code"), Field(said, "at"), Field(said, "phase"), "", false);
                first = last.Place.Length == 0;
            }
            else if (last is null) { }
            else if (said.StartsWith("inside=", StringComparison.Ordinal)) last = last with { Inside = Field(said, "inside").Split(':')[^1] };
            else if (said.EndsWith(" has the lock", StringComparison.Ordinal)) last = last with { WaitsForAnother = true };
            else if (first && said.StartsWith("#0 ", StringComparison.Ordinal)) { last = last with { Place = said[3..] }; first = false; }
        }
        return last;
    }

    /// <summary>One sentence for the player, and what to do.</summary>
    public static DiagnosticResult Explain(PluginFall fall)
    {
        string module = fall.Module.ToLowerInvariant();
        string what = fall.Hung
            ? fall.Phase != "playing" ? "str.fall.hang_loading" : fall.WaitsForAnother ? "str.fall.hang_lock" : "str.fall.hang"
            : fall.Code switch
            {
                "0xC0000374" => "str.fall.heap",
                "0xC00000FD" => "str.fall.stack",
                _ when fall.Inside.Length > 0 => "str.fall.inside_fmt",
                _ when module.StartsWith("scarlett", StringComparison.Ordinal) => "str.fall.ours",
                _ when module.StartsWith("amdxc", StringComparison.Ordinal) || module.StartsWith("nvwgf", StringComparison.Ordinal)
                    || module.StartsWith("igd", StringComparison.Ordinal) || module.StartsWith("d3d12", StringComparison.Ordinal) => "str.fall.driver",
                "0x80000003" => "str.fall.assert",
                _ => "str.fall.game",
            };
        string phase = I18n.T(fall.Phase switch { "playing" => "str.fall.while_playing", "loading" => "str.fall.while_loading", _ => "str.fall.while_title" });
        bool loading = fall.Hung && fall.Phase != "playing";
        return new DiagnosticResult(
            loading ? DiagnosticSeverity.Warning : DiagnosticSeverity.Error,
            I18n.T(fall.Hung ? "str.fall.title_hang" : "str.fall.title"),
            I18n.F(what, phase, fall.Inside) + (fall.Place.Length == 0 ? "" : $" ({fall.Place})"),
            I18n.T(loading ? "str.fall.action_loading" : "str.fall.action"));
    }

    private static string Field(string line, string name)
    {
        int at = line.StartsWith(name + "=", StringComparison.Ordinal) ? 0 : line.IndexOf(" " + name + "=", StringComparison.Ordinal) + 1;
        if (at == 0 && !line.StartsWith(name + "=", StringComparison.Ordinal)) return "";
        int from = at + name.Length + 1, end = line.IndexOf(' ', from);
        return end < 0 ? line[from..] : line[from..end];
    }
}
