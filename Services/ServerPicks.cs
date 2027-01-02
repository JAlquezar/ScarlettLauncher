using ScarlettLauncher.Services.InGame;
using ScarlettLauncher.Services.Joining;

namespace ScarlettLauncher.Services;

public enum ServerTone { Plain, Good, Notice, Bad }

/// <summary>What the list says of a server, in the words of the player.</summary>
/// <param name="Note">The one thing that is worth knowing before choosing it, or nothing.</param>
/// <param name="Dark">It does not answer.</param>
public sealed record ServerFace(string Name, string About, string People, string Ping, string Place, string Note, ServerTone Tone, bool Dark)
{
    public static ServerFace Of(ServerEndpoint server, ServerProbeResult? probe, bool here, bool knowsPassword)
    {
        bool dark = probe is { Reachable: false };
        (string note, ServerTone tone) = NoteOf(server, probe, here, knowsPassword);
        return new ServerFace(
            string.IsNullOrWhiteSpace(server.LiveHostName) ? server.Name : server.LiveHostName,
            OneLine(!string.IsNullOrWhiteSpace(server.Motd) ? server.Motd : I18n.Or($"str.serverdesc.{server.Id}", server.Description)),
            server.MaxPlayers > 0 && !dark ? $"{server.PlayersOnline}/{server.MaxPlayers}" : "",
            probe is { Reachable: true, LatencyMs: { } ms } ? $"{ms} ms" : "",
            PlaceOf(server), note, tone, dark);
    }

    /// <summary>The biggest letters with which the name fits in two lines without cutting a word.</summary>
    public static double TitleSize(string name, double width)
    {
        string[] words = name.Split((char[]?)null, StringSplitOptions.RemoveEmptyEntries);
        foreach (double size in new double[] { 72, 64, 56, 48, 42, 36, 32, 28 })
        {
            (double room, int lines, double used) = (width / (size * 0.56), 1, 0);
            foreach (string word in words)
            {
                if (used > 0 && used + 1 + word.Length > room) (lines, used) = (lines + 1, 0);
                used += (used > 0 ? 1 : 0) + word.Length;
                if (word.Length > room) lines = int.MaxValue / 2;
            }
            if (lines <= 2) return size;
        }
        return 24;
    }

    private static string PlaceOf(ServerEndpoint server) => server.Region.Trim().ToUpperInvariant() switch
    {
        "EU" => I18n.T("str.servers.region_eu"),
        "NA" => I18n.T("str.servers.region_na"),
        "LATAM" => I18n.T("str.servers.region_latam"),
        "LOCAL" or "LAN" or "LOCAL / LAN" => I18n.T("str.servers.region_local"),
        "PRIVATE / CUSTOM" or "—" => "",
        _ => server.Region.Trim(),
    };

    private static (string, ServerTone) NoteOf(ServerEndpoint server, ServerProbeResult? probe, bool here, bool knowsPassword)
    {
        if (here) return (I18n.T("str.servers.here"), ServerTone.Good);
        if (probe is { Reachable: false }) return (I18n.T("str.servers.silent"), ServerTone.Bad);
        if (!ServerPicks.CanJoin(server)) return (OnlineDirectory.GetProvider(server.ProviderKind).DisplayName, ServerTone.Plain);
        if (probe is { Obstacle: not JoinObstacle.None }) return (JoinCheck.Short(probe.Obstacle), ServerTone.Notice);
        if (server.ProtocolVersion >= 0 && server.ProtocolVersion < ScarlettServerClient.RecommendedServerProtocolVersion) return (I18n.T("str.online.outdated_badge"), ServerTone.Notice);
        if (server.MaxPlayers > 0 && server.PlayersOnline >= server.MaxPlayers) return (I18n.T("str.servers.full"), ServerTone.Notice);
        if (server.HasPassword) return (I18n.T(knowsPassword ? "str.servers.password_known" : "str.servers.password"), ServerTone.Plain);
        if (server.WhitelistEnabled) return (I18n.T("str.servers.by_list"), ServerTone.Plain);
        if (server.RequiredModsCount > 0) return (I18n.F("str.servers.needs_mods_fmt", server.RequiredModsCount), ServerTone.Plain);
        return server.Gained > 0 ? (I18n.F("str.online.gained_fmt", server.Gained), ServerTone.Good) : ("", ServerTone.Plain);
    }

    private static string OneLine(string text) => string.Join(' ', text.Split((char[]?)null, StringSplitOptions.RemoveEmptyEntries));
}

/// <summary>Which server goes first on the page, and what there is in all of them together.</summary>
public static class ServerPicks
{
    /// <summary>The rest are relays and addresses of other programs: they are shown how to use, and not entered.</summary>
    public static bool CanJoin(ServerEndpoint server) => server.ProviderKind is "scarlett-server" or "scarlett-lan";

    /// <summary>The relay of Menyoo that comes with the launcher has its own tab. One that the player saved stays.</summary>
    public static List<ServerEndpoint> OfThePage(IEnumerable<ServerEndpoint> servers) => [.. servers.Where(s => CanJoin(s) || s.IsCustom)];

    public static List<ServerEndpoint> RelaysLast(IEnumerable<ServerEndpoint> servers) => [.. servers.OrderBy(s => CanJoin(s) ? 0 : 1)];

    public static bool Same(ServerEndpoint one, ServerEndpoint other) =>
        one.Id.Length > 0 && one.Id.Equals(other.Id, StringComparison.OrdinalIgnoreCase) || QuickPlay.SameAddress(one.Address, other.Address);

    /// <summary>The one that is shown big when nobody has chosen: where the player is, where they played last, or where there are people.</summary>
    public static ServerEndpoint? First(IReadOnlyList<ServerEndpoint> all, AppConfig config, IReadOnlyDictionary<string, ServerProbeResult> probes, string current)
    {
        List<ServerEndpoint> may = [.. all.Where(CanJoin)];
        if (may.FirstOrDefault(s => QuickPlay.SameAddress(s.Address, current)) is { } here) return here;
        bool Silent(ServerEndpoint s) => probes.GetValueOrDefault(s.Id) is { Reachable: false };
        return config.RecentServers.OrderByDescending(r => r.LastJoinedUtc)
                   .Select(r => may.FirstOrDefault(s => !Silent(s) && ServerRows.Is(s, r.ServerId, r.Address))).FirstOrDefault(s => s is not null)
               ?? may.OrderBy(s => Silent(s) ? 1 : 0).ThenBy(s => s.HasPassword || s.WhitelistEnabled ? 1 : 0).ThenByDescending(s => s.PlayersOnline).FirstOrDefault();
    }

    /// <summary>The one that stays big when the list comes again. It only changes by itself if it is gone, or if nobody chose it and it does not answer.</summary>
    public static ServerEndpoint? Stay(ServerEndpoint? before, bool chosen, IReadOnlyList<ServerEndpoint> all, AppConfig config, IReadOnlyDictionary<string, ServerProbeResult> probes, string current)
    {
        ServerEndpoint? still = before is null ? null : all.FirstOrDefault(s => Same(s, before));
        bool silent = still is not null && probes.GetValueOrDefault(still.Id) is { Reachable: false };
        return still is not null && (chosen || !silent) ? still : First(all, config, probes, current);
    }

    public static (int Servers, int People) Crowd(IEnumerable<ServerEndpoint> all, IReadOnlyDictionary<string, ServerProbeResult> probes)
    {
        List<ServerEndpoint> open = [.. all.Where(s => CanJoin(s) && probes.GetValueOrDefault(s.Id) is not { Reachable: false })];
        return (open.Count, open.Sum(s => Math.Max(0, s.PlayersOnline)));
    }
}
