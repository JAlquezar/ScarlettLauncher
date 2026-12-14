using System.IO;
using System.Net;
using System.Net.Http;
using System.Security.Cryptography;
using System.Text;
using System.Text.Json;
using ScarlettLauncher.Services.Security;

namespace ScarlettLauncher.Services;

public sealed record SignedUpdateManifest(
    string Artifact,
    string Version,
    string Sha256,
    long SizeBytes,
    string DownloadUrl,
    string? DeltaUrl,
    string? DeltaBaseSha256,
    string? DeltaSha256,
    string SignatureHex,
    string PublicKeyHex);

public sealed record SignedUpdateApplyResult(bool UsedDelta, string FinalSha256, string TargetPath);

/// <summary>
/// Clean-room Ed25519 + SHA-256 verified update downloader with compact binary delta support
/// and transparent Hub fallback when GitHub REST API hits HTTP 403/429 rate limits.
/// </summary>
public static class SignedUpdateService
{
    private static readonly HttpClient DefaultHttp = new() { Timeout = TimeSpan.FromSeconds(25) };

    public static byte[] CanonicalPayload(SignedUpdateManifest m) =>
        Encoding.UTF8.GetBytes(
            $"SCARLETT-UPDATE-V1\n{m.Artifact}\n{m.Version}\n{m.Sha256.ToLowerInvariant()}\n{m.SizeBytes}\n{(m.DeltaBaseSha256 ?? "").ToLowerInvariant()}\n{(m.DeltaSha256 ?? "").ToLowerInvariant()}");

    public static SignedUpdateManifest SignManifest(SignedUpdateManifest m, ReadOnlySpan<byte> edSeed32)
    {
        byte[] pub = ScarlettEd25519.PublicKeyFromSeed(edSeed32);
        byte[] sig = ScarlettEd25519.Sign(edSeed32, CanonicalPayload(m));
        return m with
        {
            SignatureHex = Convert.ToHexString(sig).ToLowerInvariant(),
            PublicKeyHex = Convert.ToHexString(pub).ToLowerInvariant(),
        };
    }

    public static bool VerifyManifestSignature(SignedUpdateManifest m, ReadOnlySpan<byte> trustedPublicKey32)
    {
        if (string.IsNullOrWhiteSpace(m.SignatureHex)) return false;
        try
        {
            byte[] sig = Convert.FromHexString(m.SignatureHex.Trim());
            return ScarlettEd25519.Verify(trustedPublicKey32, CanonicalPayload(m), sig);
        }
        catch { return false; }
    }

    public static async Task<SignedUpdateApplyResult> ApplyVerifiedUpdateAsync(
        SignedUpdateManifest manifest,
        byte[] trustedPublicKey32,
        string targetFilePath,
        HttpClient? http = null,
        CancellationToken ct = default)
    {
        if (!VerifyManifestSignature(manifest, trustedPublicKey32))
            throw new UnauthorizedAccessException("Update manifest Ed25519 signature verification failed; refusing disk write.");

        HttpClient client = http ?? DefaultHttp;
        string? dir = Path.GetDirectoryName(targetFilePath);
        if (!string.IsNullOrEmpty(dir)) Directory.CreateDirectory(dir);

        string tempOut = $"{targetFilePath}.{Guid.NewGuid():N}.upd";
        bool usedDelta = false;
        try
        {
            if (File.Exists(targetFilePath)
                && !string.IsNullOrWhiteSpace(manifest.DeltaUrl)
                && !string.IsNullOrWhiteSpace(manifest.DeltaBaseSha256))
            {
                byte[] currentBytes = await File.ReadAllBytesAsync(targetFilePath, ct);
                string currentSha = Convert.ToHexString(SHA256.HashData(currentBytes)).ToLowerInvariant();
                if (currentSha.Equals(manifest.DeltaBaseSha256.Trim(), StringComparison.OrdinalIgnoreCase))
                {
                    try
                    {
                        byte[] deltaBytes = await client.GetByteArrayAsync(manifest.DeltaUrl, ct);
                        bool deltaHashOk = string.IsNullOrWhiteSpace(manifest.DeltaSha256) ||
                            Convert.ToHexString(SHA256.HashData(deltaBytes)).Equals(manifest.DeltaSha256.Trim(), StringComparison.OrdinalIgnoreCase);

                        if (deltaHashOk && BinaryDeltaPatch.ApplyDeltaVerified(currentBytes, deltaBytes, out byte[] patched, out _))
                        {
                            await File.WriteAllBytesAsync(tempOut, patched, ct);
                            usedDelta = true;
                        }
                    }
                    catch { /* fall back to full download */ }
                }
            }

            if (!usedDelta)
            {
                byte[] fullBytes = await client.GetByteArrayAsync(manifest.DownloadUrl, ct);
                await File.WriteAllBytesAsync(tempOut, fullBytes, ct);
            }

            string finalSha = Convert.ToHexString(SHA256.HashData(await File.ReadAllBytesAsync(tempOut, ct))).ToLowerInvariant();
            if (!finalSha.Equals(manifest.Sha256.Trim(), StringComparison.OrdinalIgnoreCase))
                throw new InvalidDataException("Downloaded/patched artifact failed final SHA-256 verification.");

            File.Move(tempOut, targetFilePath, overwrite: true);
            return new SignedUpdateApplyResult(usedDelta, finalSha, targetFilePath);
        }
        finally
        {
            if (File.Exists(tempOut)) { try { File.Delete(tempOut); } catch { } }
        }
    }

    public static async Task<ReleaseInfo?> FetchReleaseWithHubFallbackAsync(
        string owner,
        string repo,
        string? hubBaseUrl,
        HttpClient? http = null,
        CancellationToken ct = default,
        Func<CancellationToken, Task<ReleaseInfo?>>? githubFetcher = null)
    {
        HttpClient client = http ?? DefaultHttp;
        try
        {
            ReleaseInfo? direct = githubFetcher is not null
                ? await githubFetcher(ct)
                : await GitHubReleases.GetLatestReleaseAsync(owner, repo, ct);
            if (direct is not null) return direct;
        }
        catch (HttpRequestException ex) when (ex.StatusCode is HttpStatusCode.Forbidden or HttpStatusCode.TooManyRequests)
        {
            // Fall through to ScarlettBackend Hub mirror below.
        }
        catch (HttpRequestException) when (!string.IsNullOrWhiteSpace(hubBaseUrl))
        {
            // Fall through when offline/rate-limited and a Hub fallback URL is configured.
        }

        if (string.IsNullOrWhiteSpace(hubBaseUrl)) return null;
        string cleanHub = ScarlettServerClient.NormalizeBaseUrl(hubBaseUrl, 27050);
        if (string.IsNullOrEmpty(cleanHub)) return null;

        try
        {
            using HttpResponseMessage res = await client.GetAsync($"{cleanHub}/api/v1/releases/latest?repo={Uri.EscapeDataString(repo)}", ct);
            if (!res.IsSuccessStatusCode) return null;
            using JsonDocument doc = JsonDocument.Parse(await res.Content.ReadAsStringAsync(ct));
            JsonElement root = doc.RootElement;
            string tag = root.TryGetProperty("tag", out JsonElement t) ? (t.GetString() ?? "") : "";
            if (string.IsNullOrWhiteSpace(tag)) return null;

            string title = root.TryGetProperty("title", out JsonElement ti) ? (ti.GetString() ?? tag) : tag;
            string body = root.TryGetProperty("body", out JsonElement bd) ? (bd.GetString() ?? "") : "";
            string html = root.TryGetProperty("htmlUrl", out JsonElement hu) ? (hu.GetString() ?? "") : "";
            var assets = new List<ReleaseAsset>();
            if (root.TryGetProperty("assets", out JsonElement arr) && arr.ValueKind == JsonValueKind.Array)
            {
                foreach (JsonElement a in arr.EnumerateArray())
                {
                    string name = a.TryGetProperty("name", out JsonElement n) ? (n.GetString() ?? "") : "";
                    string url = a.TryGetProperty("url", out JsonElement u) ? (u.GetString() ?? "") : "";
                    long size = a.TryGetProperty("size", out JsonElement sz) && sz.TryGetInt64(out long sv) ? sv : 0;
                    string? sha = a.TryGetProperty("sha256", out JsonElement sh) ? sh.GetString() : null;
                    if (!string.IsNullOrWhiteSpace(name) && !string.IsNullOrWhiteSpace(url))
                        assets.Add(new ReleaseAsset(name, url, size, sha));
                }
            }
            return new ReleaseInfo(tag, title, DateTimeOffset.UtcNow, false, assets, body, html);
        }
        catch { return null; }
    }
}
