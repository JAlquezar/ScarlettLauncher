using System.Net.Http;
using System.Net.Http.Json;
using System.Text;
using System.Text.Json;
using ScarlettLauncher.Services.Security;

namespace ScarlettLauncher.Services;

public sealed record HubGlobalProfileResult(
    bool Ok,
    string PlayerId,
    string Nickname,
    string PublicKeyHex,
    long IssuedUtc,
    string AttestationSignatureHex,
    string HubPublicKeyHex,
    string Message);

/// <summary>
/// Registers or refreshes optional Hub-attested cross-server Ed25519 profiles via POST /api/v1/identity/register.
/// Local Ed25519 identity continues to operate autonomously even when the Hub is unreachable or disabled.
/// </summary>
public static class HubIdentityClient
{
    private static readonly HttpClient DefaultHttp = new() { Timeout = TimeSpan.FromSeconds(5) };

    public static byte[] BuildProfileRegistrationMessage(string playerId, string nickname, long timestampUtc)
        => Encoding.UTF8.GetBytes($"profile-v1|{playerId}|{nickname}|{timestampUtc}");

    public static async Task<HubGlobalProfileResult> RegisterGlobalProfileAsync(
        string hubBaseUrl,
        string keyFilePath,
        string playerId,
        string nickname,
        HttpClient? http = null,
        CancellationToken ct = default)
    {
        string cleanHub = ScarlettServerClient.NormalizeBaseUrl(hubBaseUrl, 27050);
        if (string.IsNullOrWhiteSpace(cleanHub) || string.IsNullOrWhiteSpace(playerId))
            return new HubGlobalProfileResult(false, "", "", "", 0, "", "", "Missing hub URL or playerId.");

        (byte[] seed, byte[] pub) = ScarlettEd25519.LoadOrCreateIdentity(keyFilePath);
        string pubHex = Convert.ToHexString(pub).ToLowerInvariant();
        string cleanPid = playerId.Trim();
        string cleanNick = string.IsNullOrWhiteSpace(nickname) ? cleanPid : nickname.Trim();
        long ts = DateTimeOffset.UtcNow.ToUnixTimeSeconds();
        byte[] msg = BuildProfileRegistrationMessage(cleanPid, cleanNick, ts);
        string sigHex = Convert.ToHexString(ScarlettEd25519.Sign(seed, msg)).ToLowerInvariant();

        HttpClient client = http ?? DefaultHttp;
        try
        {
            using HttpResponseMessage res = await client.PostAsJsonAsync(
                $"{cleanHub}/api/v1/identity/register",
                new
                {
                    playerId = cleanPid,
                    nickname = cleanNick,
                    publicKeyHex = pubHex,
                    timestampUtc = ts,
                    playerSignatureHex = sigHex,
                },
                ct);

            string raw = await res.Content.ReadAsStringAsync(ct);
            using JsonDocument doc = JsonDocument.Parse(raw);
            JsonElement root = doc.RootElement;
            bool ok = res.IsSuccessStatusCode && root.TryGetProperty("ok", out var okEl) && okEl.GetBoolean();
            string msgText = root.TryGetProperty("message", out var mEl) ? (mEl.GetString() ?? "") : $"HTTP {(int)res.StatusCode}";
            if (!ok)
                return new HubGlobalProfileResult(false, cleanPid, cleanNick, pubHex, 0, "", "", msgText);

            string hubPub = root.TryGetProperty("hubPublicKeyHex", out var hpEl) ? (hpEl.GetString() ?? "") : "";
            JsonElement prof = root.GetProperty("profile");
            long issuedUtc = prof.GetProperty("issuedUtc").GetInt64();
            string attestSig = prof.GetProperty("attestationSignatureHex").GetString() ?? "";
            return new HubGlobalProfileResult(true, cleanPid, cleanNick, pubHex, issuedUtc, attestSig, hubPub, msgText);
        }
        catch (Exception ex)
        {
            return new HubGlobalProfileResult(false, cleanPid, cleanNick, pubHex, 0, "", "", ex.Message);
        }
    }
}
