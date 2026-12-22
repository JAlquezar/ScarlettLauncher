using System.Net;
using System.Net.Http;
using System.Net.Http.Json;
using System.Text;
using System.Text.Json;
using ScarlettLauncher.Services.Security;

namespace ScarlettLauncher.Services;

/// <summary>Join handshake: the launcher signs a server challenge and introduces a key used only for this session.</summary>
public static partial class ScarlettServerClient
{
    /// <summary>First server protocol that accepts signed joins and SNET2 v3.</summary>
    public const int RequiredServerProtocolVersion = 8;

    public static async Task<JoinServerResult> JoinServerAsync(
        string address,
        UserProfile profile,
        string? password,
        string[] installedModIds,
        CancellationToken ct,
        string? rulesAcceptedVersion = null,
        string? identityKeyPath = null)
    {
        string baseUrl = NormalizeBaseUrl(address);
        if (string.IsNullOrEmpty(baseUrl))
            return JoinFailure("invalid_address", I18n.T("str.online.join_invalid_address"));

        try
        {
            string? challenge = await FetchJoinChallengeAsync(baseUrl, ct);
            if (challenge is null)
                return JoinFailure("server_update_required", I18n.T("str.online.join_server_update_required"));

            (byte[] identitySeed, byte[] identityPublic) = ScarlettEd25519.LoadOrCreateIdentity(identityKeyPath ?? IdentityBackupService.DefaultKeyPath);
            (byte[] sessionSeed, byte[] sessionPublic) = ScarlettEd25519.GenerateKeyPair();
            string identityHex = Convert.ToHexString(identityPublic).ToLowerInvariant();
            string sessionHex = Convert.ToHexString(sessionPublic).ToLowerInvariant();
            string playerId = (profile.PlayerId ?? "").Trim();
            byte[] signature = ScarlettEd25519.Sign(identitySeed, BuildJoinMessage(playerId, identityHex, sessionHex, challenge));

            var payload = new
            {
                playerId,
                playerName = string.IsNullOrWhiteSpace(profile.Nickname) ? "Player" : profile.Nickname.Trim(),
                avatarColor = profile.AvatarColor,
                bio = profile.Bio,
                characterModel = CharacterCatalog.NormalizeModelSelection(profile.CharacterModel),
                password = password ?? string.Empty,
                installedModIds,
                rulesAcceptedVersion,
                publicKeyHex = identityHex,
                sessionPublicKeyHex = sessionHex,
                joinChallenge = challenge,
                identitySignatureHex = Convert.ToHexString(signature).ToLowerInvariant(),
            };

            using HttpResponseMessage res = await Http.PostAsJsonAsync($"{baseUrl}/api/join", payload, ct);
            JoinServerResult? parsed = JsonSerializer.Deserialize<JoinServerResult>(await res.Content.ReadAsStringAsync(ct), JsonOptions);
            if (parsed is null)
                return JoinFailure(null, $"HTTP {(int)res.StatusCode}");
            return parsed.Ok
                ? parsed with { SessionKeySeed = sessionSeed }
                : parsed with { Message = DescribeJoinFailure(parsed) };
        }
        catch (OperationCanceledException) when (ct.IsCancellationRequested) { throw; }
        catch (Exception ex)
        {
            return JoinFailure(null, I18n.F("str.online.join_unreachable_fmt", ex.Message));
        }
    }

    /// <summary>Bytes signed with the identity key. The server builds exactly the same text.</summary>
    public static byte[] BuildJoinMessage(string playerId, string identityKeyHex, string sessionKeyHex, string challenge) =>
        Encoding.UTF8.GetBytes($"scarlett-join-v1\n{playerId}\n{identityKeyHex}\n{sessionKeyHex}\n{challenge}");

    /// <summary>Returns null when the server is too old to offer challenges.</summary>
    private static async Task<string?> FetchJoinChallengeAsync(string baseUrl, CancellationToken ct)
    {
        using HttpResponseMessage res = await Http.GetAsync($"{baseUrl}/api/join/challenge", ct);
        if (res.StatusCode is HttpStatusCode.NotFound or HttpStatusCode.MethodNotAllowed)
            return null;
        res.EnsureSuccessStatusCode();
        using JsonDocument doc = JsonDocument.Parse(await res.Content.ReadAsStringAsync(ct));
        return doc.RootElement.TryGetProperty("challenge", out JsonElement c) && c.GetString() is { Length: > 0 } text ? text : null;
    }

    private static string DescribeJoinFailure(JoinServerResult result) => result.Code switch
    {
        "identity_mismatch" => I18n.T("str.online.join_identity_mismatch"),
        "identity_invalid" or "challenge_expired" => I18n.T("str.online.join_identity_invalid"),
        "launcher_update_required" => I18n.T("str.online.join_launcher_update_required"),
        _ => result.Message,
    };

    private static JoinServerResult JoinFailure(string? code, string message) =>
        new(false, message, "", "", "", "", Code: code);
}
