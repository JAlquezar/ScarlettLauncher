using System.Net.Http;
using System.Net.Http.Json;

namespace ScarlettLauncher.Services;

public sealed record WhitelistRequestRecordPayload(
    string Id,
    string PlayerId,
    string PlayerName,
    string PublicKeyHex,
    string Note,
    string Status,
    string ReviewedBy,
    string ReviewReason,
    DateTimeOffset SubmittedUtc,
    DateTimeOffset? ReviewedUtc);

public sealed record WhitelistRequestStatusPayload(
    bool Ok,
    bool Whitelisted,
    string Status,
    bool WhitelistEnabled = false,
    WhitelistRequestRecordPayload? Request = null,
    string? Message = null);

public static partial class ScarlettServerClient
{
    public static async Task<WhitelistRequestStatusPayload?> SubmitWhitelistRequestAsync(
        string serverAddress,
        string playerId,
        string playerName,
        string? note = null,
        string? publicKeyHex = null,
        CancellationToken ct = default,
        HttpClient? httpClient = null)
    {
        string? baseUrl = NormalizeBaseUrl(serverAddress);
        if (baseUrl is null || string.IsNullOrWhiteSpace(playerId)) return null;

        HttpClient client = httpClient ?? Http;
        try
        {
            using HttpResponseMessage resp = await client.PostAsJsonAsync(
                $"{baseUrl}/api/whitelist/request",
                new { playerId, playerName, note = note ?? string.Empty, publicKeyHex = publicKeyHex ?? string.Empty },
                ct);
            return await resp.Content.ReadFromJsonAsync<WhitelistRequestStatusPayload>(JsonOptions, ct);
        }
        catch (Exception ex) when (ex is not OperationCanceledException)
        {
            return new WhitelistRequestStatusPayload(false, false, "error", Message: ex.Message);
        }
    }

    public static async Task<WhitelistRequestStatusPayload?> GetWhitelistStatusAsync(
        string serverAddress,
        string playerId,
        CancellationToken ct = default,
        HttpClient? httpClient = null)
    {
        string? baseUrl = NormalizeBaseUrl(serverAddress);
        if (baseUrl is null || string.IsNullOrWhiteSpace(playerId)) return null;

        HttpClient client = httpClient ?? Http;
        try
        {
            using HttpResponseMessage resp = await client.GetAsync(
                $"{baseUrl}/api/whitelist/status?playerId={Uri.EscapeDataString(playerId)}",
                ct);
            if (!resp.IsSuccessStatusCode) return null;
            return await resp.Content.ReadFromJsonAsync<WhitelistRequestStatusPayload>(JsonOptions, ct);
        }
        catch
        {
            return null;
        }
    }
}
