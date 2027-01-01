using System.Diagnostics;
using System.IO;
using System.Net.Http;
using System.Net.Http.Json;
using System.Security.Cryptography;
using System.Text.Json;
using ScarlettLauncher.Services.Security;

namespace ScarlettLauncher.Services;

public sealed record RemoteServerMod(
    string Id,
    string Name,
    string Version,
    string FileName,
    string DownloadUrl,
    string Sha256,
    long SizeBytes,
    bool Required);

public sealed record RemoteInventoryItem(string ItemId, string Name, int Quantity);

public sealed record RemotePlayerStats(
    long Money,
    long Bank,
    int Level,
    int Xp,
    int Health,
    double PosX,
    double PosY,
    double PosZ,
    RemoteInventoryItem[]? Inventory,
    string[]? OwnedVehicles = null);

public sealed record RemotePlayerProfile(
    bool Ok,
    string PlayerId,
    string Username,
    string AvatarColor,
    string Bio,
    DateTimeOffset FirstSeenUtc,
    DateTimeOffset LastSeenUtc,
    int ConnectionsCount,
    RemotePlayerStats Stats);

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
    long UptimeSeconds,
    string? TransportMode = null,
    bool EnforceRequiredMods = false,
    int RequiredModsCount = 0,
    RemoteServerMod[]? RequiredMods = null,
    int RegisteredPlayersCount = 0,
    bool WhitelistEnabled = false,
    int QueueLength = 0,
    string? BannerUrl = null,
    string? RulesText = null,
    string? DiscordUrl = null,
    string? WebsiteUrl = null,
    string? SaveTemplateSha256 = null,
    long SaveTemplateSize = 0,
    string? SaveTemplateName = null,
    string? ServerVersion = null,
    int ProtocolVersion = 0,
    bool RequireRulesAcceptance = false,
    string? GameKeyHex = null,
    int Gained = 0);

public sealed record JoinServerResult(
    bool Ok,
    string Message,
    string RelayAddress,
    string RoomCode,
    string Motd,
    string ServerName,
    string? SessionToken = null,
    string? TransportMode = null,
    RemoteServerMod[]? MissingMods = null,
    RemotePlayerStats? Stats = null,
    string? SaveTemplateSha256 = null,
    long SaveTemplateSize = 0,
    string? SaveTemplateName = null,
    bool AuthoritativeEconomy = false,
    bool RulesRequired = false,
    string? RulesVersion = null,
    string? RulesText = null,
    string? Code = null)
{
    /// <summary>Private key of this session. Only written next to the session file for the game plugin.</summary>
    [System.Text.Json.Serialization.JsonIgnore]
    public byte[]? SessionKeySeed { get; init; }

    /// <summary>The key that the server said that it has. Empty in the servers from before.</summary>
    [System.Text.Json.Serialization.JsonIgnore]
    public string ServerKeyHex { get; init; } = "";

    // The generated ToString would print the token.
    public override string ToString() => $"JoinServerResult {{ Ok = {Ok}, Code = {Code}, ServerName = {ServerName} }}";
}

/// <summary>
/// HTTP client for ScarlettServer instances (metadata, password auth, player profile/stats sync,
/// required mod discovery/download, and Master Directory fetching).
/// </summary>
public static partial class ScarlettServerClient
{
    public const int RecommendedServerProtocolVersion = RequiredServerProtocolVersion;
    private static readonly HttpClient Http = new(Passage.Passages.Handler()) { Timeout = TimeSpan.FromSeconds(5) };

    public static bool IsOutdatedServer(RemoteServerInfo? info) =>
        info is not null && info.ProtocolVersion < RecommendedServerProtocolVersion;
    private static readonly JsonSerializerOptions JsonOptions = new() { PropertyNameCaseInsensitive = true };

    static ScarlettServerClient()
    {
        string ver = typeof(ScarlettServerClient).Assembly.GetName().Version?.ToString(3) ?? "0.8.0";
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
            return string.IsNullOrWhiteSpace(host) ? string.Empty : host.Contains(':') ? $"http://[{host}]:{port}" : $"http://{host}:{port}";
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
            using var timeoutCts = CancellationTokenSource.CreateLinkedTokenSource(ct);
            timeoutCts.CancelAfter(3500);
            using var res = await Http.GetAsync($"{baseUrl}/api/info", timeoutCts.Token);
            if (!res.IsSuccessStatusCode)
                return null;

            string json = await res.Content.ReadAsStringAsync(timeoutCts.Token);
            return JsonSerializer.Deserialize<RemoteServerInfo>(json, JsonOptions);
        }
        catch (OperationCanceledException) when (ct.IsCancellationRequested) { throw; }
        catch (OperationCanceledException) { return null; }
        catch (Exception ex)
        {
            Debug.WriteLine($"[scarlett] server info probe failed ({baseUrl}): {ex.Message}");
            return null;
        }
    }

    /// <summary>The files that the server sends to the game, with their sizes. Null when it does not say it.</summary>
    public static async Task<string?> GetResourceManifestAsync(string address, CancellationToken ct)
    {
        try
        {
            using HttpResponseMessage res = await Http.GetAsync($"{NormalizeBaseUrl(address)}/api/resources/manifest", ct);
            return res.IsSuccessStatusCode ? await res.Content.ReadAsStringAsync(ct) : null;
        }
        catch (Exception ex) when (ex is HttpRequestException or OperationCanceledException && !ct.IsCancellationRequested) { return null; }
    }

    public static async Task<RemotePlayerProfile?> GetPlayerProfileAsync(string address, string playerId, CancellationToken ct)
    {
        string baseUrl = NormalizeBaseUrl(address);
        if (string.IsNullOrEmpty(baseUrl) || string.IsNullOrWhiteSpace(playerId))
            return null;

        try
        {
            using var res = await Http.GetAsync($"{baseUrl}/api/player/profile?playerId={Uri.EscapeDataString(playerId)}", ct);
            if (!res.IsSuccessStatusCode)
                return null;

            string json = await res.Content.ReadAsStringAsync(ct);
            return JsonSerializer.Deserialize<RemotePlayerProfile>(json, JsonOptions);
        }
        catch (OperationCanceledException) when (ct.IsCancellationRequested) { throw; }
        catch
        {
            return null;
        }
    }

    public static async Task<(bool Enforce, RemoteServerMod[] Mods)> GetServerModsAsync(string address, CancellationToken ct)
    {
        string baseUrl = NormalizeBaseUrl(address);
        if (string.IsNullOrEmpty(baseUrl))
            return (false, Array.Empty<RemoteServerMod>());

        using var res = await Http.GetAsync($"{baseUrl}/api/mods", ct);
        res.EnsureSuccessStatusCode();
        using JsonDocument doc = JsonDocument.Parse(await res.Content.ReadAsStringAsync(ct));
        bool enforce = doc.RootElement.TryGetProperty("enforce", out var e) && e.GetBoolean();
        RemoteServerMod[] mods = doc.RootElement.TryGetProperty("mods", out var m)
            ? (JsonSerializer.Deserialize<RemoteServerMod[]>(m.GetRawText(), JsonOptions) ?? [])
            : [];
        return (enforce, mods);
    }

    public static async Task DownloadServerModAsync(
        string address,
        RemoteServerMod mod,
        string destFile,
        CancellationToken ct,
        IProgress<double>? progress = null)
    {
        string url = !string.IsNullOrWhiteSpace(mod.DownloadUrl)
            ? mod.DownloadUrl.Trim()
            : $"{NormalizeBaseUrl(address)}/api/mods/download/{Uri.EscapeDataString(mod.FileName)}";

        await SteadyDownload.ToFileAsync(Http, new ReleaseAsset(mod.Name, url, 0, mod.Sha256), destFile, progress, ct, insist: false);
    }

    public static async Task<bool> AcceptRulesAsync(string address, string playerId, string rulesVersion, CancellationToken ct)
    {
        string baseUrl = NormalizeBaseUrl(address);
        if (string.IsNullOrEmpty(baseUrl) || string.IsNullOrWhiteSpace(playerId) || string.IsNullOrWhiteSpace(rulesVersion))
            return false;

        try
        {
            using var res = await Http.PostAsJsonAsync(
                $"{baseUrl}/api/rules/accept",
                new { playerId = playerId.Trim(), rulesVersion = rulesVersion.Trim() },
                ct);
            return res.IsSuccessStatusCode;
        }
        catch (OperationCanceledException) when (ct.IsCancellationRequested) { throw; }
        catch { return false; }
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

            var endpoint = new ServerEndpoint
            {
                Id = string.IsNullOrWhiteSpace(info.Id) ? $"srv-{info.Host}-{info.InfoPort}" : info.Id,
                Name = info.Name,
                ProviderKind = "scarlett-server",
                Address = $"{info.Host}:{info.InfoPort}",
                Region = info.Region,
                Description = info.Description,
                IsCustom = false,
            };
            ServerBrowserTools.ApplyLiveInfo(endpoint, info);
            if (string.IsNullOrWhiteSpace(info.ServerVersion)) endpoint.ProtocolVersion = -1;  // the server did not say it to the hub, and nothing is known
            endpoint.ServerKeyHex = ServerKeys.Clean(info.GameKeyHex);
            endpoint.Gained = Math.Max(0, info.Gained);
            list.Add(endpoint);
        }

        return list;
    }
}
