using System;
using System.IO;
using System.Security.Cryptography;
using System.Text;
using System.Text.Json;
using ScarlettLauncher.Services.Security;

namespace ScarlettLauncher.Services;

public sealed record IdentityBackupPayload(
    string Format,
    string PlayerId,
    string Nickname,
    string PublicKeyBase64,
    string SeedBase64,
    string SelfSignatureBase64,
    DateTimeOffset CreatedUtc);

public sealed record IdentityRestoreResult(
    bool Ok,
    string PlayerId,
    string Nickname,
    string Message);

/// <summary>
/// Exports and restores Ed25519 player identities with a self-signed integrity signature (clean-room JSON backup).
/// </summary>
public static class IdentityBackupService
{
    public const string FormatId = "scarlett-identity-ed25519-v1";
    private static readonly JsonSerializerOptions JsonOptions = new() { WriteIndented = true, PropertyNameCaseInsensitive = true };

    public static string DefaultKeyPath => Path.Combine(ConfigStore.Dir, "identity_ed25519.json");

    public static bool ExportIdentityBackup(string keyFilePath, string backupFilePath, string playerId, string nickname)
    {
        if (string.IsNullOrWhiteSpace(backupFilePath)) return false;

        (byte[] seed, byte[] publicKey) = ScarlettEd25519.LoadOrCreateIdentity(keyFilePath);
        string pubB64 = Convert.ToBase64String(publicKey);
        byte[] msg = BuildBackupCanonicalBytes(playerId ?? string.Empty, nickname ?? string.Empty, pubB64);
        byte[] sig = ScarlettEd25519.Sign(seed, msg);

        var payload = new IdentityBackupPayload(
            FormatId,
            playerId ?? string.Empty,
            nickname ?? string.Empty,
            pubB64,
            Convert.ToBase64String(seed),
            Convert.ToBase64String(sig),
            DateTimeOffset.UtcNow);

        string? dir = Path.GetDirectoryName(backupFilePath);
        if (!string.IsNullOrWhiteSpace(dir)) Directory.CreateDirectory(dir);
        File.WriteAllText(backupFilePath, JsonSerializer.Serialize(payload, JsonOptions), new UTF8Encoding(false));
        return true;
    }

    public static IdentityRestoreResult RestoreIdentityBackup(string backupFilePath, string destinationKeyFilePath)
    {
        if (!File.Exists(backupFilePath))
            return new IdentityRestoreResult(false, string.Empty, string.Empty, "Backup file does not exist.");

        try
        {
            string raw = File.ReadAllText(backupFilePath, Encoding.UTF8);
            IdentityBackupPayload? payload = JsonSerializer.Deserialize<IdentityBackupPayload>(raw, JsonOptions);
            if (payload is null || !string.Equals(payload.Format, FormatId, StringComparison.Ordinal))
                return new IdentityRestoreResult(false, string.Empty, string.Empty, "Invalid identity backup format.");

            byte[] seed = Convert.FromBase64String(payload.SeedBase64);
            byte[] pub = Convert.FromBase64String(payload.PublicKeyBase64);
            byte[] sig = Convert.FromBase64String(payload.SelfSignatureBase64);
            if (seed.Length != 32 || pub.Length != 32 || sig.Length != 64)
                return new IdentityRestoreResult(false, string.Empty, string.Empty, "Invalid Ed25519 key or signature length.");

            byte[] derived = ScarlettEd25519.PublicKeyFromSeed(seed);
            if (!CryptographicOperations.FixedTimeEquals(derived, pub))
                return new IdentityRestoreResult(false, string.Empty, string.Empty, "Seed does not match stored public key.");

            byte[] msg = BuildBackupCanonicalBytes(payload.PlayerId, payload.Nickname, payload.PublicKeyBase64);
            if (!ScarlettEd25519.Verify(pub, msg, sig))
                return new IdentityRestoreResult(false, string.Empty, string.Empty, "Backup integrity signature verification failed.");

            string? dir = Path.GetDirectoryName(destinationKeyFilePath);
            if (!string.IsNullOrWhiteSpace(dir)) Directory.CreateDirectory(dir);
            // The same as LoadOrCreateIdentity reads. The key that was there stays beside it.
            string tmp = destinationKeyFilePath + ".tmp";
            File.WriteAllText(tmp, Convert.ToHexString(seed).ToLowerInvariant(), new UTF8Encoding(false));
            if (File.Exists(destinationKeyFilePath)) File.Copy(destinationKeyFilePath, destinationKeyFilePath + ".before-restore", overwrite: true);
            File.Move(tmp, destinationKeyFilePath, overwrite: true);
            return new IdentityRestoreResult(true, payload.PlayerId, payload.Nickname, "Identity restored.");
        }
        catch (Exception ex)
        {
            return new IdentityRestoreResult(false, string.Empty, string.Empty, ex.Message);
        }
    }

    private static byte[] BuildBackupCanonicalBytes(string playerId, string nickname, string pubB64)
        => Encoding.UTF8.GetBytes($"{FormatId}|{playerId}|{nickname}|{pubB64}");
}
