using ScarlettLauncher.Services.Joining;

namespace ScarlettLauncher.Services.InGame;

/// <summary>The servers where a player who does not choose is going to be well: near, with people, and with nothing to fill in.</summary>
public static class QuickPlay
{
    /// <summary>Servers that are tried before saying that there is none.</summary>
    public const int Tries = 3;

    public static List<ServerEndpoint> Pick(IEnumerable<ServerEndpoint> servers, IReadOnlyDictionary<string, ServerProbeResult> probes, string current) =>
        (from s in servers
         let probe = probes.GetValueOrDefault(s.Id)
         where probe is { Reachable: true, Obstacle: JoinObstacle.None } && !s.HasPassword && !s.WhitelistEnabled && s.RequiredModsCount == 0
             && (s.MaxPlayers <= 0 || s.PlayersOnline < s.MaxPlayers) && !SameAddress(s.Address, current)
         orderby Distance(probe.LatencyMs), s.PlayersOnline > 0 ? 0 : 1, s.PlayersOnline descending, probe.LatencyMs ?? int.MaxValue
         select s).Take(Tries).ToList();

    public static bool SameAddress(string one, string other) =>
        other.Length > 0 && ScarlettServerClient.NormalizeBaseUrl(one).Equals(ScarlettServerClient.NormalizeBaseUrl(other), StringComparison.OrdinalIgnoreCase);

    /// <summary>A few milliseconds more are worth it when there are people. Another continent is not.</summary>
    private static int Distance(int? ping) => ping switch { null => 3, <= 80 => 0, <= 160 => 1, _ => 2 };
}
