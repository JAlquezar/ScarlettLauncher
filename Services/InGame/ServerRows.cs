using System.Text.Encodings.Web;
using System.Text.Json;
using System.Text.Json.Serialization;
using ScarlettLauncher.Services.Joining;

namespace ScarlettLauncher.Services.InGame;

/// <summary>A server as the page of the game draws it.</summary>
public sealed record ServerRow(string Id, string Name, string Address, string Shown, string Region, string About, string[] Tags, int Players, int Max,
    bool Password, bool List, int Mods, string Version, bool? Up, int? Ping, string Note, bool Favorite, long Last, int Gained);

/// <summary>The servers that the launcher knows, for the game: the ones of its list, the favorites and the last ones.</summary>
public static class ServerRows
{
    public static readonly JsonSerializerOptions Options = new(JsonSerializerDefaults.Web)
    {
        // It goes to a page that writes it as text, never as HTML.
        Encoder = JavaScriptEncoder.UnsafeRelaxedJsonEscaping,
        DefaultIgnoreCondition = JsonIgnoreCondition.WhenWritingNull,
        Converters = { new JsonStringEnumConverter(JsonNamingPolicy.CamelCase) },
    };
    private const int MaxAbout = 600, MaxTags = 8;

    /// <param name="extras">The ones that are not in any list, by their address. They stay, because what the server answers is kept in them.</param>
    public static List<ServerEndpoint> All(IReadOnlyList<ServerEndpoint> known, AppConfig config, Dictionary<string, ServerEndpoint> extras)
    {
        var all = known.Where(s => s.ProviderKind is "scarlett-server" or "scarlett-lan").ToList();
        foreach ((string id, string address, string name) in config.FavoriteServers.Select(f => (f.ServerId, f.Address, f.Name))
                     .Concat(config.RecentServers.Select(r => (r.ServerId, r.Address, r.Name))))
        {
            if (string.IsNullOrWhiteSpace(address) || all.Any(s => QuickPlay.SameAddress(s.Address, address) || id.Length > 0 && s.Id.Equals(id, StringComparison.OrdinalIgnoreCase))) continue;
            string key = ScarlettServerClient.NormalizeBaseUrl(address);
            if (!extras.TryGetValue(key, out ServerEndpoint? extra))
                extras[key] = extra = new ServerEndpoint { Id = id.Length > 0 ? id : address, Name = name, Address = address, ProviderKind = "scarlett-server", Region = "", IsCustom = true };
            all.Add(extra);
        }
        return all;
    }

    public static IEnumerable<ServerRow> Of(IEnumerable<ServerEndpoint> servers, AppConfig config, IReadOnlyDictionary<string, ServerProbeResult> probes) =>
        servers.Select(s =>
        {
            ServerProbeResult? probe = probes.GetValueOrDefault(s.Id);
            string about = string.IsNullOrWhiteSpace(s.Description) ? s.Motd : s.Description;
            return new ServerRow(s.Id, string.IsNullOrWhiteSpace(s.LiveHostName) ? s.Name : s.LiveHostName, s.Address, StreamerPrivacyService.MaskServerAddress(s.Address, config.StreamerPrivacyMode),
                s.Region, about.Length > MaxAbout ? about[..MaxAbout] : about, [.. s.Tags.Take(MaxTags)], s.PlayersOnline, s.MaxPlayers, s.HasPassword, s.WhitelistEnabled, s.RequiredModsCount, s.ServerVersion,
                probe?.Reachable, probe?.LatencyMs, JoinCheck.Short(probe?.Obstacle ?? JoinObstacle.None),
                config.FavoriteServers.Any(f => Is(s, f.ServerId, f.Address)),
                config.RecentServers.Where(r => Is(s, r.ServerId, r.Address)).Select(r => r.LastJoinedUtc.ToUnixTimeSeconds()).DefaultIfEmpty(0).Max(), s.Gained);
        });

    public static bool Is(ServerEndpoint server, string id, string address) =>
        id.Length > 0 && server.Id.Equals(id, StringComparison.OrdinalIgnoreCase) || QuickPlay.SameAddress(server.Address, address);
}
