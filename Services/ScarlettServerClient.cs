using System.Diagnostics;
using System.Net.Http;
using System.Net.Http.Json;
using System.Text.Json;

namespace ScarlettLauncher.Services;

public sealed record RemoteServerInfo(
    string Id,
    string Name,
    string Description,
    string Motd,
    string Region,
    string[] Tags,
    string Host,
    int RelayPort,
    int InfoPort,
    int PlayersOnline,
    int MaxPlayers,
    bool HasPassword,
    string Visibility,
    string GameVersion,
    long UptimeSeconds);

public sealed record JoinServerResult(
    bool Ok,
    string Message,
    string RelayAddress,
    string RoomCode,
    string Motd,
    string ServerName);

/// <summary>
/// HTTP client for ScarlettServer instances (FiveM-style info probe, password-protected join,
/// and public Master Server Directory fetching).
/// </summary>
public static class ScarlettServerClient
{
    private static readonly HttpClient Http = new() { Timeout = TimeSpan.FromSeconds(4) };
    private static readonly JsonSerializerOptions JsonOptions = new() { PropertyNameCaseInsensitive = true };

    static ScarlettServerClient()
    {
        string ver = typeof(ScarlettServerClient).Assembly.GetName().Version?.ToString(3) ?? "0.7.0";
        Http.DefaultRequestHeaders.UserAgent.ParseAdd($"ScarlettLauncher/{ver}");
    }

    public static string NormalizeBaseUrl(string address, int defaultPort = 27020)
    {
        string raw = (address ?? string.Empty).Trim().TrimEnd('/');
        if (string.IsNullOrWhiteSpace(raw))
            return string.Empty;

        if (!raw.StartsWith("http://", StringComparison.OrdinalIgnoreCase)
            && !raw.StartsWith("https://", StringComparison.OrdinalIgnoreCase))
        {
            (string host, int port) = OnlineDirectory.ParseHostPort(raw, defaultPort);
            return string.IsNullOrWhiteSpace(host) ? string.Empty : $"http://{host}:{port}";
        }

        return raw;
    }

    public static async Task<RemoteServerInfo?> GetServerInfoAsync(string address, CancellationToken ct)
    {
        string baseUrl = NormalizeBaseUrl(address);
        if (string.IsNullOrEmpty(baseUrl))
            return null;

        try
        {
            using var res = await Http.GetAsync($"{baseUrl}/api/info", ct);
            if (!res.IsSuccessStatusCode)
                return null;

            string json = await res.Content.ReadAsStringAsync(ct);
            return JsonSerializer.Deserialize<RemoteServerInfo>(json, JsonOptions);
        }
        catch (OperationCanceledException)
        {
            throw;
        }
        catch (Exception ex)
        {
            Debug.WriteLine($"[scarlett] server info probe failed ({baseUrl}): {ex.Message}");
            return null;
        }
    }

    public static async Task<JoinServerResult> JoinServerAsync(
        string address,
        string playerName,
        string? password,
        CancellationToken ct)
    {
        string baseUrl = NormalizeBaseUrl(address);
        if (string.IsNullOrEmpty(baseUrl))
            return new JoinServerResult(false, "Dirección de servidor inválida.", "", "", "", "");

        var payload = new
        {
            playerName = string.IsNullOrWhiteSpace(playerName) ? "Player" : playerName.Trim(),
            password = password ?? string.Empty,
        };

        try
        {
            using var res = await Http.PostAsJsonAsync($"{baseUrl}/api/join", payload, ct);
            string json = await res.Content.ReadAsStringAsync(ct);
            JoinServerResult? parsed = JsonSerializer.Deserialize<JoinServerResult>(json, JsonOptions);
            if (parsed is not null)
                return parsed;

            return new JoinServerResult(res.IsSuccessStatusCode, $"HTTP {(int)res.StatusCode}", "", "", "", "");
        }
        catch (OperationCanceledException)
        {
            throw;
        }
        catch (Exception ex)
        {
            return new JoinServerResult(false, $"No se pudo conectar: {ex.Message}", "", "", "", "");
        }
    }

    public static async Task<IReadOnlyList<ServerEndpoint>> FetchMasterDirectoryAsync(string masterUrl, CancellationToken ct)
    {
        string baseUrl = NormalizeBaseUrl(masterUrl);
        if (string.IsNullOrEmpty(baseUrl))
            return Array.Empty<ServerEndpoint>();

        using var res = await Http.GetAsync($"{baseUrl}/api/directory", ct);
        res.EnsureSuccessStatusCode();
        string json = await res.Content.ReadAsStringAsync(ct);

        using var doc = JsonDocument.Parse(json);
        if (!doc.RootElement.TryGetProperty("servers", out var arr) || arr.ValueKind != JsonValueKind.Array)
            return Array.Empty<ServerEndpoint>();

        var list = new List<ServerEndpoint>();
        foreach (JsonElement item in arr.EnumerateArray())
        {
            RemoteServerInfo? info = JsonSerializer.Deserialize<RemoteServerInfo>(item.GetRawText(), JsonOptions);
            if (info is null || string.IsNullOrWhiteSpace(info.Host))
                continue;

            string tags = info.Tags is { Length: > 0 } ? $" [{string.Join(", ", info.Tags)}]" : "";
            string lockMark = info.HasPassword ? "🔒 " : "";
            list.Add(new ServerEndpoint
            {
                Id = string.IsNullOrWhiteSpace(info.Id) ? $"srv-{info.Host}-{info.InfoPort}" : info.Id,
                Name = $"{lockMark}{info.Name}",
                ProviderKind = "scarlett-server",
                Address = $"{info.Host}:{info.InfoPort}",
                Region = info.Region,
                Description = $"{info.Description}{tags}".Trim(),
                HasPassword = info.HasPassword,
                PlayersOnline = info.PlayersOnline,
                MaxPlayers = info.MaxPlayers,
                Motd = info.Motd,
                IsCustom = false,
            });
        }

        return list;
    }
}
