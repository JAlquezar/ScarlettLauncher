using System.Diagnostics;
using System.IO;
using System.Net;
using System.Net.NetworkInformation;
using System.Net.Sockets;
using System.Text;
using System.Text.Json;
using System.Text.Json.Serialization;
using ScarlettLauncher.Services.Joining;

namespace ScarlettLauncher.Services;

public sealed class ServerEndpoint
{
    public string Id { get; set; } = "";
    public string Name { get; set; } = "";
    public string ProviderKind { get; set; } = "menyoo-relay";
    public string Address { get; set; } = "";
    public string Region { get; set; } = "Comunidad";
    public string Description { get; set; } = "";
    public bool IsCustom { get; set; }

    [JsonIgnore] public bool HasPassword { get; set; }
    [JsonIgnore] public int PlayersOnline { get; set; }
    [JsonIgnore] public int MaxPlayers { get; set; }
    [JsonIgnore] public string Motd { get; set; } = "";
    [JsonIgnore] public string[] Tags { get; set; } = [];
    [JsonIgnore] public string BannerUrl { get; set; } = "";
    [JsonIgnore] public string RulesText { get; set; } = "";
    [JsonIgnore] public string DiscordUrl { get; set; } = "";
    [JsonIgnore] public string WebsiteUrl { get; set; } = "";
    [JsonIgnore] public bool WhitelistEnabled { get; set; }
    [JsonIgnore] public int RequiredModsCount { get; set; }
    [JsonIgnore] public string TransportMode { get; set; } = "";
    [JsonIgnore] public string LiveHostName { get; set; } = "";
    [JsonIgnore] public string ServerVersion { get; set; } = "";
    [JsonIgnore] public int ProtocolVersion { get; set; } = -1;
    /// <summary>From the directory. Empty when it does not know it.</summary>
    [JsonIgnore] public string ServerKeyHex { get; set; } = "";
    /// <summary>From the directory: the people that it has more than half an hour ago.</summary>
    [JsonIgnore] public int Gained { get; set; }
}

internal sealed class ServerCatalogDocument
{
    public int SchemaVersion { get; set; } = 1;
    public List<ServerEndpoint> Servers { get; set; } = new();
}

public sealed record ServerProbeResult(string ServerId, bool Reachable, int? LatencyMs, string StatusText, JoinObstacle Obstacle = JoinObstacle.None);

public interface IServerProvider
{
    string Kind { get; }
    string DisplayName { get; }
    Task<ServerProbeResult> ProbeAsync(ServerEndpoint server, CancellationToken ct);
    string BuildConnectGuide(ServerEndpoint server);
}

public sealed class MenyooRelayProvider : IServerProvider
{
    public string Kind => "menyoo-relay";
    public string DisplayName => "Menyoo Co-Op Relay (UDP)";

    public async Task<ServerProbeResult> ProbeAsync(ServerEndpoint server, CancellationToken ct)
    {
        (string host, _) = OnlineDirectory.ParseHostPort(server.Address, 27019);
        if (string.IsNullOrWhiteSpace(host))
            return new ServerProbeResult(server.Id, false, null, I18n.T("str.online.bad_address"));

        if (host is "127.0.0.1" or "localhost")
            return new ServerProbeResult(server.Id, true, 0, "Local (127.0.0.1)");

        try
        {
            using var ping = new Ping();
            PingReply reply = await ping.SendPingAsync(host, 2500).WaitAsync(ct);
            if (reply.Status == IPStatus.Success)
                return new ServerProbeResult(server.Id, true, (int)reply.RoundtripTime, I18n.F("str.online.reachable_fmt", reply.RoundtripTime));
        }
        catch (Exception ex) when (ex is not OperationCanceledException)
        {
            Debug.WriteLine($"[scarlett] ping fallback for {host}: {ex.Message}");
        }

        try
        {
            IPAddress[] addrs = await Dns.GetHostAddressesAsync(host, ct);
            return addrs.Length > 0
                ? new ServerProbeResult(server.Id, true, null, I18n.T("str.online.host_found"))
                : new ServerProbeResult(server.Id, false, null, I18n.T("str.online.host_missing"));
        }
        catch
        {
            return new ServerProbeResult(server.Id, false, null, I18n.T("str.online.no_answer"));
        }
    }

    public string BuildConnectGuide(ServerEndpoint server) =>
        I18n.F("str.online.menyoo_steps_fmt", server.Address);
}

public sealed class FutureDedicatedServerProvider : IServerProvider
{
    public string Kind => "dedicated";
    public string DisplayName => I18n.T("str.online.kind_dedicated");

    public async Task<ServerProbeResult> ProbeAsync(ServerEndpoint server, CancellationToken ct)
    {
        (string host, int port) = OnlineDirectory.ParseHostPort(server.Address, 7788);
        if (string.IsNullOrWhiteSpace(host))
            return new ServerProbeResult(server.Id, false, null, I18n.T("str.online.bad_address"));

        var sw = Stopwatch.StartNew();
        try
        {
            using var tcp = new TcpClient();
            using var timeoutCts = CancellationTokenSource.CreateLinkedTokenSource(ct);
            timeoutCts.CancelAfter(3000);
            await tcp.ConnectAsync(host, port, timeoutCts.Token);
            sw.Stop();
            return new ServerProbeResult(server.Id, true, (int)sw.ElapsedMilliseconds, $"Online ({sw.ElapsedMilliseconds} ms)");
        }
        catch (OperationCanceledException) when (!ct.IsCancellationRequested)
        {
            return new ServerProbeResult(server.Id, false, null, "Timeout (3s)");
        }
        catch (Exception ex) when (ex is not OperationCanceledException)
        {
            return new ServerProbeResult(server.Id, false, null, $"Offline ({ex.Message})");
        }
    }

    public string BuildConnectGuide(ServerEndpoint server) =>
        I18n.F("str.online.dedicated_fmt", server.Address);
}

public sealed class ScarlettServerProvider : IServerProvider
{
    public string Kind => "scarlett-server";
    public string DisplayName => "Scarlett Server";

    public async Task<ServerProbeResult> ProbeAsync(ServerEndpoint server, CancellationToken ct)
    {
        RemoteServerInfo? info = await ScarlettServerClient.GetServerInfoAsync(server.Address, ct);
        // With only the port of the game open, it is there all the same.
        if (info is null && Meet.InviteCode.Clean(server.Address).Length == 0 && await Passage.Passages.OpenAsync(server.Address, null, ct) is not null)
            info = await ScarlettServerClient.GetServerInfoAsync(server.Address, ct);
        if (info is null)
            return new ServerProbeResult(server.Id, false, null, "Offline");

        ServerBrowserTools.ApplyLiveInfo(server, info);

        GamePortAnswer? port = await JoinCheck.AskAsync(server.Address, info, ct);
        string lockTag = info.HasPassword ? "🔒 " : "";
        return new ServerProbeResult(
            server.Id,
            true,
            port?.Ms,
            $"{lockTag}Online · {info.PlayersOnline}/{info.MaxPlayers}{(port is null ? "" : $" · {port.Ms} ms")}",
            JoinCheck.Of(info, port));
    }

    public string BuildConnectGuide(ServerEndpoint server) =>
        I18n.F("str.online.scarlett_ready_fmt", server.Address);
}

public static class OnlineDirectory
{
    public const string CatalogUrl =
        "https://raw.githubusercontent.com/JAlquezar/ScarlettLauncher/main/catalog/servers.json";

    private static readonly JsonSerializerOptions JsonOptions = new()
    {
        PropertyNameCaseInsensitive = true,
        ReadCommentHandling = JsonCommentHandling.Skip,
        AllowTrailingCommas = true,
    };

    private static readonly IReadOnlyList<IServerProvider> Providers =
    [
        new ScarlettServerProvider(),
        new MenyooRelayProvider(),
        new FutureDedicatedServerProvider(),
    ];

    public static IServerProvider GetProvider(string kind) =>
        Providers.FirstOrDefault(p => p.Kind.Equals(kind == "scarlett-lan" ? "scarlett-server" : kind, StringComparison.OrdinalIgnoreCase)) ?? Providers[0];

    public static IReadOnlyList<ServerEndpoint> BuiltInServers() =>
    [
        new ServerEndpoint
        {
            Id = "local-menyoo-relay",
            Name = "Relay Local Co-Op (Menyoo)",
            ProviderKind = "menyoo-relay",
            Address = "127.0.0.1:27019",
            Region = "Local / LAN",
            Description = "Relay UDP local integrado en Menyoo DX12 para crear salas con código de 6 caracteres en LAN, ZeroTier o Tailscale.",
        },
    ];

    public static IReadOnlyList<ServerEndpoint> LoadLocalOrBuiltIn()
    {
        try
        {
            string localPath = Path.Combine(AppContext.BaseDirectory, "catalog", "servers.json");
            if (File.Exists(localPath))
            {
                var doc = JsonSerializer.Deserialize<ServerCatalogDocument>(File.ReadAllText(localPath), JsonOptions);
                if (doc?.Servers is { Count: > 0 })
                    return doc.Servers;
            }
        }
        catch (Exception ex)
        {
            Debug.WriteLine($"[scarlett] local server catalog failed: {ex.Message}");
        }

        return BuiltInServers();
    }

    public static async Task<IReadOnlyList<ServerEndpoint>> FetchRemoteAsync(CancellationToken ct)
    {
        try
        {
            string json = await GitHubReleases.DownloadTextAsync(CatalogUrl, ct);
            var doc = JsonSerializer.Deserialize<ServerCatalogDocument>(json, JsonOptions);
            if (doc?.Servers is { Count: > 0 })
                return doc.Servers;
        }
        catch (OperationCanceledException) when (ct.IsCancellationRequested)
        {
            throw;
        }
        catch (Exception ex)
        {
            Debug.WriteLine($"[scarlett] remote server catalog fallback: {ex.Message}");
        }

        return LoadLocalOrBuiltIn();
    }

    /// <param name="ofThePlayer">The second ones were written by the player, and not by the launcher.</param>
    public static IReadOnlyList<ServerEndpoint> Merge(IReadOnlyList<ServerEndpoint> catalog, IReadOnlyList<ServerEndpoint> saved, bool ofThePlayer = true)
    {
        var result = new List<ServerEndpoint>(catalog.Count + saved.Count);
        var seen = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        foreach (ServerEndpoint s in catalog)
            if (seen.Add(s.Id)) result.Add(s);

        foreach (ServerEndpoint s in saved)
        {
            if (ofThePlayer) s.IsCustom = true;
            if (!string.IsNullOrWhiteSpace(s.Id) && seen.Add(s.Id))
                result.Add(s);
        }

        return result;
    }

    public static Task<ServerProbeResult> ProbeAsync(ServerEndpoint server, CancellationToken ct) =>
        GetProvider(server.ProviderKind).ProbeAsync(server, ct);

    public static (string Host, int Port) ParseHostPort(string address, int defaultPort)
    {
        if (string.IsNullOrWhiteSpace(address))
            return (string.Empty, defaultPort);

        string trimmed = address.Trim();
        if (trimmed[0] != '[' && System.Net.IPAddress.TryParse(trimmed, out System.Net.IPAddress? six) && six.AddressFamily == System.Net.Sockets.AddressFamily.InterNetworkV6)
            return (trimmed, defaultPort);  // all its colons are of the address
        int lastColon = trimmed.LastIndexOf(':');
        if (lastColon > 0 && !trimmed.EndsWith(']') && int.TryParse(trimmed[(lastColon + 1)..], out int parsedPort))
            return (trimmed[..lastColon].Trim('[', ']'), parsedPort);

        return (trimmed.Trim('[', ']'), defaultPort);
    }
}

public static class MenyooCoopHelper
{
    public static string? FindRelayExe(RunnerProfile runner, AppConfig config)
    {
        string modsDir = PortFolders.Mods(runner, config);
        string p1 = Path.Combine(modsDir, "relay", "menyoo-relay.exe");
        if (File.Exists(p1)) return p1;

        string p2 = Path.Combine(modsDir, "menyoo-relay.exe");
        return File.Exists(p2) ? p2 : null;
    }

    public static bool IsMenyooInstalled(RunnerProfile runner, AppConfig config)
    {
        string modsDir = PortFolders.Mods(runner, config);
        return File.Exists(Path.Combine(modsDir, "MenyooDX12.dll")) || File.Exists(Path.Combine(modsDir, "dxgi.dll"));
    }

    public static string MenyooConfigPath(RunnerProfile runner, AppConfig config) =>
        Path.Combine(PortFolders.Mods(runner, config), "menyooStuff", "menyooConfig.ini");

    public static void SaveRelaySettings(string configPath, string nickname, string relayAddress)
    {
        var ini = SectionedIni.Load(configPath);
        if (!string.IsNullOrWhiteSpace(nickname))
            ini.Set("multiplayer", "player_name", nickname.Trim());
        if (!string.IsNullOrWhiteSpace(relayAddress))
            ini.Set("multiplayer", "relay_server", relayAddress.Trim());
        ini.Save(configPath);
    }
}

public sealed class LocalRelayHost : IDisposable
{
    private readonly object _gate = new();
    private Process? _process;

    public event Action<string>? Line;
    public event Action<int?>? Exited;

    public bool IsRunning
    {
        get
        {
            lock (_gate)
            {
                try { return _process is { HasExited: false }; }
                catch { return false; }
            }
        }
    }

    public void Start(string relayExe, int port)
    {
        lock (_gate)
        {
            if (_process is { HasExited: false })
                throw new InvalidOperationException(I18n.T("str.err.relay_running"));

            if (!File.Exists(relayExe))
                throw new FileNotFoundException(I18n.T("str.err.no_relay"), relayExe);

            var info = new ProcessStartInfo(relayExe)
            {
                WorkingDirectory = Path.GetDirectoryName(relayExe) ?? AppContext.BaseDirectory,
                UseShellExecute = false,
                CreateNoWindow = true,
                RedirectStandardOutput = true,
                RedirectStandardError = true,
                StandardOutputEncoding = Encoding.UTF8,
                StandardErrorEncoding = Encoding.UTF8,
            };
            info.ArgumentList.Add("--bind");
            info.ArgumentList.Add($"0.0.0.0:{port}");

            var proc = new Process { StartInfo = info, EnableRaisingEvents = true };
            proc.OutputDataReceived += (_, e) => { if (!string.IsNullOrEmpty(e.Data)) Line?.Invoke(e.Data); };
            proc.ErrorDataReceived += (_, e) => { if (!string.IsNullOrEmpty(e.Data)) Line?.Invoke(e.Data); };
            proc.Exited += (_, _) =>
            {
                int? code = null;
                try { code = proc.ExitCode; } catch { /* exited */ }
                lock (_gate) { if (ReferenceEquals(_process, proc)) _process = null; }
                proc.Dispose();
                Exited?.Invoke(code);
            };

            if (!proc.Start())
            {
                proc.Dispose();
                throw new InvalidOperationException(I18n.T("str.err.relay_start"));
            }

            proc.BeginOutputReadLine();
            proc.BeginErrorReadLine();
            _process = proc;
        }
    }

    public void Stop()
    {
        Process? target;
        lock (_gate) { target = _process; }
        try
        {
            if (target is { HasExited: false })
                target.Kill(entireProcessTree: true);
        }
        catch (Exception ex)
        {
            Line?.Invoke($"[scarlett] relay stop failed: {ex.Message}");
        }
    }

    public void Dispose()
    {
        Stop();
        lock (_gate) { _process?.Dispose(); _process = null; }
    }
}
