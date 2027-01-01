namespace ScarlettLauncher.Services.Joining;

public enum JoinObstacle { None, ServerTooOld, LauncherTooOld, GamePortSilent }

/// <summary>What would stop a player from entering, known before trying. See <see cref="GamePortPing"/>.</summary>
public static class JoinCheck
{
    /// <param name="port">What the port of the game answered, or null when it did not.</param>
    public static JoinObstacle Of(RemoteServerInfo info, GamePortAnswer? port)
    {
        if (ScarlettServerClient.IsOutdatedServer(info) || port is { Fits: false, Protocol: < GamePortPing.OldestProtocol }) return JoinObstacle.ServerTooOld;
        if (port is { Fits: false }) return JoinObstacle.LauncherTooOld;
        return port is null && UsesGamePort(info) ? JoinObstacle.GamePortSilent : JoinObstacle.None;
    }

    /// <summary>With another relay, the port is of a program that does not understand the question.</summary>
    public static bool UsesGamePort(RemoteServerInfo info) => info.RelayPort > 0 && (string.IsNullOrWhiteSpace(info.TransportMode) || info.TransportMode.Equals("native-udp", StringComparison.OrdinalIgnoreCase));

    public static async Task<GamePortAnswer?> AskAsync(string address, RemoteServerInfo info, CancellationToken ct) =>
        UsesGamePort(info) && Uri.TryCreate(ScarlettServerClient.NormalizeBaseUrl(address), UriKind.Absolute, out Uri? url) ? await GamePortPing.AskAsync(url.IdnHost, info.RelayPort, ct) : null;

    public static string Explain(JoinObstacle why, RemoteServerInfo info)
    {
        string version = string.IsNullOrWhiteSpace(info.ServerVersion) ? "?" : $"v{info.ServerVersion}";
        return why switch
        {
            JoinObstacle.ServerTooOld => I18n.F("str.join.server_old_fmt", info.Name, version),
            JoinObstacle.LauncherTooOld => I18n.F("str.join.launcher_old_fmt", info.Name, version, LauncherUpdater.CurrentTag),
            JoinObstacle.GamePortSilent => I18n.F("str.join.port_silent_fmt", info.Name, info.RelayPort),
            _ => "",
        };
    }

    /// <summary>The same in two or three words, for the list.</summary>
    public static string Short(JoinObstacle why) => why switch
    {
        JoinObstacle.ServerTooOld => I18n.T("str.online.outdated_badge"),
        JoinObstacle.LauncherTooOld => I18n.T("str.join.launcher_old_badge"),
        JoinObstacle.GamePortSilent => I18n.T("str.join.port_silent_badge"),
        _ => "",
    };
}
