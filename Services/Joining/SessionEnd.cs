using System.Text.Json;

namespace ScarlettLauncher.Services.Joining;

/// <summary>Why the session is over, as the server says it in <c>/api/commands/poll</c>.</summary>
/// <param name="Said">What somebody of the server wrote. Empty when nobody did.</param>
public sealed record SessionEnd(string Code, string Said)
{
    /// <summary>The player can go back in at once: nobody took them out.</summary>
    public bool CanReturn => Code is "restarted" or "unknown";

    /// <summary>The server had said that it was going to restart.</summary>
    public bool RestartWasSaid { get; init; }

    /// <param name="wasLost">Whether the server had stopped answering before this: then it is another run of it, which knows nobody.</param>
    public static SessionEnd Read(string body, bool wasLost)
    {
        bool kicked = false;
        string? code = null, said = null, reason = null;
        try
        {
            using JsonDocument doc = JsonDocument.Parse(body);
            JsonElement e = doc.RootElement;
            string? Text(string name) => e.TryGetProperty(name, out JsonElement v) && v.ValueKind == JsonValueKind.String ? v.GetString() : null;
            kicked = e.TryGetProperty("kicked", out JsonElement k) && k.ValueKind == JsonValueKind.True;
            (code, said, reason) = (Text("code"), Text("said"), Text("reason"));
        }
        catch (Exception ex) when (ex is JsonException or InvalidOperationException)
        {
            // It said no, and that is what counts.
        }
        // The servers from before do not give a code, and mix what they say with what was written.
        if (code is null) return kicked ? new("kicked", reason ?? "") : new(wasLost ? "restarted" : "unknown", "");
        return new(code == "unknown" && wasLost ? "restarted" : code, said ?? "");
    }

    public string Describe(string server) => Code switch
    {
        "kicked" => Said.Length > 0 ? I18n.F("str.end.kicked_said_fmt", server, Said) : I18n.F("str.end.kicked_fmt", server),
        "banned" => I18n.F("str.end.banned_fmt", server, Said),
        "identity_reset" => I18n.F("str.end.identity_fmt", server),
        "elsewhere" => I18n.F("str.end.elsewhere_fmt", server),
        "restarted" => I18n.F("str.end.restarted_fmt", server),
        _ => I18n.F("str.end.unknown_fmt", server),
    };
}
