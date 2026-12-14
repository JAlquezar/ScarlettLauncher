using System.Net;
using System.Net.Sockets;
using System.Text;
using System.Text.Json;

namespace ScarlettLauncher.Services;

/// <summary>
/// UDP broadcast / loopback discovery client for local ScarlettServer instances answering SCARLETT_LAN_DISCOVER_V1.
/// </summary>
public static class LanDiscoveryClient
{
    public const string ProbeToken = "SCARLETT_LAN_DISCOVER_V1";
    public const string ReplyPrefix = "SCARLETT_LAN_SERVER_V1:";
    public const int DefaultPort = 27029;

    public static async Task<IReadOnlyList<ServerEndpoint>> DiscoverAsync(
        int port = DefaultPort,
        int timeoutMs = 900,
        IPAddress? targetAddress = null,
        CancellationToken ct = default)
    {
        var results = new List<ServerEndpoint>();
        var seenAddresses = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        using var udp = new UdpClient();
        udp.EnableBroadcast = targetAddress is null || Equals(targetAddress, IPAddress.Broadcast);

        IPEndPoint targetEp = new(targetAddress ?? IPAddress.Broadcast, port is <= 0 or > 65535 ? DefaultPort : port);
        byte[] probeBytes = Encoding.UTF8.GetBytes(ProbeToken);
        await udp.SendAsync(probeBytes, probeBytes.Length, targetEp);

        DateTime deadline = DateTime.UtcNow.AddMilliseconds(Math.Clamp(timeoutMs, 150, 5000));
        while (!ct.IsCancellationRequested)
        {
            TimeSpan remaining = deadline - DateTime.UtcNow;
            if (remaining <= TimeSpan.Zero) break;

            try
            {
                using var waitCts = CancellationTokenSource.CreateLinkedTokenSource(ct);
                waitCts.CancelAfter(remaining);
                UdpReceiveResult rx = await udp.ReceiveAsync(waitCts.Token);
                string text = Encoding.UTF8.GetString(rx.Buffer);
                if (!text.StartsWith(ReplyPrefix, StringComparison.Ordinal))
                    continue;

                if (TryParseServerReply(text[ReplyPrefix.Length..], rx.RemoteEndPoint.Address.ToString(), out ServerEndpoint? ep)
                    && ep is not null
                    && seenAddresses.Add(ep.Address))
                {
                    results.Add(ep);
                }
            }
            catch (OperationCanceledException)
            {
                break;
            }
            catch
            {
                break;
            }
        }

        return results;
    }

    private static bool TryParseServerReply(string json, string sourceIp, out ServerEndpoint? endpoint)
    {
        endpoint = null;
        try
        {
            using JsonDocument doc = JsonDocument.Parse(json);
            JsonElement root = doc.RootElement;
            string id = root.TryGetProperty("id", out var idEl) ? (idEl.GetString() ?? "") : "";
            string name = root.TryGetProperty("name", out var nameEl) ? (nameEl.GetString() ?? "LAN Server") : "LAN Server";
            int infoPort = root.TryGetProperty("infoPort", out var pEl) && pEl.TryGetInt32(out int p) ? p : 27020;
            int players = root.TryGetProperty("playersOnline", out var plEl) && plEl.TryGetInt32(out int pl) ? pl : 0;
            int max = root.TryGetProperty("maxPlayers", out var mxEl) && mxEl.TryGetInt32(out int mx) ? mx : 32;
            bool hasPass = root.TryGetProperty("hasPassword", out var pwEl) && pwEl.ValueKind == JsonValueKind.True;
            string region = root.TryGetProperty("region", out var rgEl) ? (rgEl.GetString() ?? "LAN") : "LAN";

            string host = root.TryGetProperty("host", out var hEl) ? (hEl.GetString() ?? "") : "";
            if (string.IsNullOrWhiteSpace(host) || host == "0.0.0.0") host = sourceIp;
            if (string.IsNullOrWhiteSpace(host)) return false;

            string address = $"http://{host}:{infoPort}";
            endpoint = new ServerEndpoint
            {
                Id = string.IsNullOrWhiteSpace(id) ? address : id,
                Name = name,
                ProviderKind = "scarlett-lan",
                Address = address,
                Region = region,
                PlayersOnline = players,
                MaxPlayers = max,
                HasPassword = hasPass,
                TransportMode = "snet2",
            };
            return true;
        }
        catch
        {
            return false;
        }
    }
}
