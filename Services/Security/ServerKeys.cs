using System.IO;
using System.Text.Json;

namespace ScarlettLauncher.Services.Security;

/// <summary>What is known about the key of a server before joining it.</summary>
/// <param name="Known">The one that it had the last time, or the one that the directory gives. Empty when nobody knows.</param>
/// <param name="Pinned">The one that the game kept by itself, from before the launcher did.</param>
public sealed record ExpectedKey(string Known, string Pinned)
{
    /// <param name="said">What the server says now. Empty in the servers from before, that do not say it.</param>
    public bool Fits(string said) => Known.Length > 0 ? said == Known : said.Length == 0 || Pinned.Length == 0 || said == Pinned;
}

/// <summary>The key of each server by its address, so that another server in its place is noticed.</summary>
public static class ServerKeys
{
    public static string Clean(string? hex) => hex?.Trim() is { Length: 64 } key && key.All(char.IsAsciiHexDigit) ? key.ToLowerInvariant() : "";

    /// <param name="modsDirectory">Where the game keeps its own list.</param>
    /// <param name="relayAddress">The port of the game of that server, which is how the game names it.</param>
    public static ExpectedKey Expected(AppConfig config, string address, string? ofTheDirectory, string modsDirectory, string relayAddress)
    {
        string kept = Clean(config.ServerKeys.GetValueOrDefault(NameOf(address)));
        return new(kept.Length > 0 ? kept : Clean(ofTheDirectory), PinnedByTheGame(modsDirectory, relayAddress));
    }

    /// <summary>After joining. A server that does not say its key does not erase the one that is known.</summary>
    public static void Remember(AppConfig config, string address, string key)
    {
        if (Clean(key) is { Length: > 0 } clean) config.ServerKeys[NameOf(address)] = clean;
    }

    private static string NameOf(string address) => ScarlettServerClient.NormalizeBaseUrl(address).ToLowerInvariant();

    private static string PinnedByTheGame(string modsDirectory, string relayAddress)
    {
        string path = Path.Combine(modsDirectory, "scarlett_known_servers.json");
        try
        {
            if (!File.Exists(path)) return "";
            using JsonDocument doc = JsonDocument.Parse(File.ReadAllText(path));
            return doc.RootElement.TryGetProperty(relayAddress, out JsonElement key) && key.ValueKind == JsonValueKind.String ? Clean(key.GetString()) : "";
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or JsonException or InvalidOperationException)
        {
            return "";  // the game looks at its list again when it connects
        }
    }
}
