using System.Net;
using System.Net.Http;
using System.Net.Http.Json;
using System.Text;
using System.Text.Json;
using ScarlettLauncher.Services.Joining;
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
        string? identityKeyPath = null,
        JoinDoor? door = null)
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
                canWait = door is not null,
            };

            using HttpResponseMessage res = await Http.PostAsJsonAsync($"{baseUrl}/api/join", payload, ct);
            string text = await res.Content.ReadAsStringAsync(ct);
            JoinServerResult? parsed = JsonSerializer.Deserialize<JoinServerResult>(text, JsonOptions);
            if (parsed is { Ok: false, Code: "waiting" } && door is not null)
                parsed = await WaitAtTheDoorAsync(baseUrl, text, door);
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

    /// <summary>Until the server decides, or the player leaves. The time of the connection does not count: a queue may be long.</summary>
    private static async Task<JoinServerResult?> WaitAtTheDoorAsync(string baseUrl, string first, JoinDoor door)
    {
        string text = first;
        int misses = 0;
        while (true)
        {
            JoinServerResult? now = JsonSerializer.Deserialize<JoinServerResult>(text, JsonOptions);
            if (now is not { Ok: false, Code: "waiting" } || JsonSerializer.Deserialize<JoinWait>(text, JsonOptions) is not { Ticket.Length: > 0 } wait) return now;
            door.Show(wait with { Message = wait.Message ?? "", Card = wait.Card ?? "" });
            (int Card, System.Text.Json.Nodes.JsonObject Data)? answer = null;
            while (true)
            {
                answer ??= door.TakeAnswer();
                var ask = new { ticket = wait.Ticket, seen = wait.Version, cardId = answer?.Card ?? 0, answer = answer?.Data, giveUp = door.GaveUp };
                try
                {
                    using HttpResponseMessage res = await Http.PostAsJsonAsync($"{baseUrl}/api/join/wait", ask, CancellationToken.None);
                    text = await res.Content.ReadAsStringAsync(CancellationToken.None);
                    misses = 0;
                    break;
                }
                catch (Exception ex) when (ex is HttpRequestException or TaskCanceledException && ++misses < 5 && !door.GaveUp)
                {
                    await Task.Delay(1000);  // a hiccup of the network does not lose the place
                }
            }
            if (door.GaveUp) return JoinFailure("gave_up", I18n.T("str.online.connect_cancelled"));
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
        "wrong_password" => I18n.T("str.join.wrong_password"),
        "server_full" => I18n.T("str.join.server_full"),
        "not_whitelisted" => I18n.T("str.join.not_whitelisted"),
        _ => result.Message,
    };

    private static JoinServerResult JoinFailure(string? code, string message) =>
        new(false, message, "", "", "", "", Code: code);
}
