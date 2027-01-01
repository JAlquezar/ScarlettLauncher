using System.IO;
using System.Text.Json;

namespace ScarlettLauncher.Services.InGame;

/// <summary>What a server sends to the game, which the player can say no to before it starts.</summary>
public sealed record ServerFiles(int Count, long Bytes)
{
    /// <summary>Where the plugin keeps them, by their digest.</summary>
    public const string CacheFolder = "script_cache";

    /// <param name="manifest">The answer of /api/resources/manifest.</param>
    /// <returns>Only what is not in this PC yet. Null when it is not what was expected.</returns>
    public static ServerFiles? MissingIn(string cache, string manifest)
    {
        try
        {
            using JsonDocument doc = JsonDocument.Parse(manifest);
            var seen = new HashSet<string>(StringComparer.Ordinal);
            long bytes = 0;
            foreach (JsonElement resource in doc.RootElement.GetProperty("resources").EnumerateArray())
                foreach (JsonElement file in resource.GetProperty("assets").EnumerateArray())
                {
                    // The ones of the folder "stream" stay in the server: this game does not take them yet.
                    if (file.TryGetProperty("kind", out JsonElement kind) && kind.GetString() == "stream") continue;
                    string sha = (file.GetProperty("sha256").GetString() ?? "").ToLowerInvariant();
                    if (sha.Length != 64 || !sha.All(char.IsAsciiHexDigit) || File.Exists(Path.Combine(cache, sha[..2], sha)) || !seen.Add(sha)) continue;
                    bytes += Math.Max(0, file.GetProperty("sizeBytes").GetInt64());
                }
            return new ServerFiles(seen.Count, bytes);
        }
        catch (Exception ex) when (ex is JsonException or KeyNotFoundException or InvalidOperationException or FormatException) { return null; }
    }
}
