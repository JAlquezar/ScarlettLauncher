using System.IO;
using System.Net.Http;
using System.Security.Cryptography;
using System.Text.Json;

namespace ScarlettLauncher.Services;

public sealed record RemoteResourceAsset(string Path, string Kind, string Sha256, long SizeBytes);

public sealed record RemoteResourceManifest(
    string Id,
    string Name,
    string Version,
    string UiPage,
    string[] Exports,
    RemoteResourceAsset[] Assets);

public sealed record CachedVfsAsset(
    string ResourceId,
    string RelativePath,
    string Kind,
    string Sha256,
    string LocalObjectPath,
    long SizeBytes);

public sealed class ResourceSyncSummary
{
    public int ResourceCount { get; init; }
    public int DownloadedCount { get; init; }
    public int CacheHitCount { get; init; }
    public int EvictedCount { get; init; }
    public long TotalCachedBytes { get; init; }
    public string VfsManifestPath { get; init; } = "";
}

internal sealed class LruCacheEntry
{
    public string Sha256 { get; set; } = "";
    public long SizeBytes { get; set; }
    public DateTimeOffset LastAccessUtc { get; set; } = DateTimeOffset.UtcNow;
}

/// <summary>
/// Content-addressed HTTP client resource and stream (.z*) downloader with strict
/// SHA-256 verification, atomic disk writes, bounded LRU cache eviction, and VFS manifest emission.
/// </summary>
public sealed class ResourceCacheService
{
    public const long DefaultMaxCacheBytes = 512L * 1024 * 1024;
    private static readonly JsonSerializerOptions JsonOptions = new()
    {
        WriteIndented = true,
        PropertyNameCaseInsensitive = true,
    };
    private static readonly HttpClient DefaultHttp = new() { Timeout = TimeSpan.FromSeconds(15) };

    private readonly HttpClient _http;

    public ResourceCacheService(HttpClient? httpClient = null)
    {
        _http = httpClient ?? DefaultHttp;
    }

    public async Task<ResourceSyncSummary> SyncFromServerAsync(
        string serverAddress,
        string cacheRoot,
        string vfsManifestOutPath,
        long maxCacheBytes = DefaultMaxCacheBytes,
        CancellationToken ct = default)
    {
        string baseUrl = ScarlettServerClient.NormalizeBaseUrl(serverAddress);
        if (string.IsNullOrEmpty(baseUrl))
            throw new ArgumentException("Invalid server address.", nameof(serverAddress));

        string objectsDir = Path.Combine(cacheRoot, "objects");
        string indexPath = Path.Combine(cacheRoot, "cache-index.json");
        Directory.CreateDirectory(objectsDir);

        using HttpResponseMessage manRes = await _http.GetAsync($"{baseUrl}/api/resources/manifest", ct);
        manRes.EnsureSuccessStatusCode();
        using JsonDocument doc = JsonDocument.Parse(await manRes.Content.ReadAsStringAsync(ct));

        var manifests = doc.RootElement.TryGetProperty("resources", out JsonElement arr)
            ? (JsonSerializer.Deserialize<RemoteResourceManifest[]>(arr.GetRawText(), JsonOptions) ?? [])
            : [];

        Dictionary<string, LruCacheEntry> index = LoadIndex(indexPath);
        var activePinnedShas = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        var vfsAssets = new List<CachedVfsAsset>();
        int downloaded = 0, hits = 0;

        foreach (RemoteResourceManifest res in manifests)
        {
            foreach (RemoteResourceAsset asset in res.Assets ?? [])
            {
                if (string.IsNullOrWhiteSpace(asset.Sha256) || string.IsNullOrWhiteSpace(asset.Path))
                    continue;

                string sha = asset.Sha256.Trim().ToLowerInvariant();
                if (sha.Length < 8 || sha.Any(c => !Uri.IsHexDigit(c)))
                    continue;

                activePinnedShas.Add(sha);
                string shardDir = Path.Combine(objectsDir, sha[..2]);
                string objPath = Path.Combine(shardDir, sha);

                if (File.Exists(objPath) && VerifyFileSha256(objPath, sha))
                {
                    hits++;
                }
                else
                {
                    Directory.CreateDirectory(shardDir);
                    string url = $"{baseUrl}/api/resources/file/{Uri.EscapeDataString(res.Id)}/{EscapeRelativePath(asset.Path)}";
                    await DownloadAndVerifyAsync(url, objPath, sha, ct);
                    downloaded++;
                }

                long size = new FileInfo(objPath).Length;
                index[sha] = new LruCacheEntry { Sha256 = sha, SizeBytes = size, LastAccessUtc = DateTimeOffset.UtcNow };
                vfsAssets.Add(new CachedVfsAsset(res.Id, asset.Path, asset.Kind, sha, objPath, size));
            }
        }

        int evicted = EnforceLruQuota(objectsDir, index, activePinnedShas, Math.Max(0, maxCacheBytes));
        SaveIndexAtomic(indexPath, index);

        string? vfsDir = Path.GetDirectoryName(vfsManifestOutPath);
        if (!string.IsNullOrEmpty(vfsDir)) Directory.CreateDirectory(vfsDir);
        string vfsTmp = vfsManifestOutPath + ".tmp";
        File.WriteAllText(vfsTmp, JsonSerializer.Serialize(new { syncedUtc = DateTimeOffset.UtcNow, resources = manifests, files = vfsAssets }, JsonOptions));
        File.Move(vfsTmp, vfsManifestOutPath, overwrite: true);

        return new ResourceSyncSummary
        {
            ResourceCount = manifests.Length,
            DownloadedCount = downloaded,
            CacheHitCount = hits,
            EvictedCount = evicted,
            TotalCachedBytes = index.Values.Sum(v => v.SizeBytes),
            VfsManifestPath = vfsManifestOutPath,
        };
    }

    private async Task DownloadAndVerifyAsync(string url, string destPath, string expectedSha, CancellationToken ct)
    {
        string tmp = destPath + $".{Guid.NewGuid():N}.tmp";
        try
        {
            using HttpResponseMessage res = await _http.GetAsync(url, HttpCompletionOption.ResponseHeadersRead, ct);
            res.EnsureSuccessStatusCode();
            await using (FileStream fs = File.Create(tmp))
            await using (Stream src = await res.Content.ReadAsStreamAsync(ct))
            {
                await src.CopyToAsync(fs, ct);
            }

            if (!VerifyFileSha256(tmp, expectedSha))
                throw new InvalidDataException($"SHA-256 mismatch downloading '{url}'.");

            File.Move(tmp, destPath, overwrite: true);
        }
        finally
        {
            if (File.Exists(tmp)) { try { File.Delete(tmp); } catch { } }
        }
    }

    private static int EnforceLruQuota(
        string objectsDir,
        Dictionary<string, LruCacheEntry> index,
        HashSet<string> pinnedShas,
        long maxBytes)
    {
        long total = index.Values.Sum(x => x.SizeBytes);
        if (total <= maxBytes) return 0;

        int evicted = 0;
        var candidates = index.Values
            .Where(e => !pinnedShas.Contains(e.Sha256))
            .OrderBy(e => e.LastAccessUtc)
            .ToList();

        foreach (LruCacheEntry c in candidates)
        {
            if (total <= maxBytes) break;
            string objPath = Path.Combine(objectsDir, c.Sha256[..2], c.Sha256);
            if (File.Exists(objPath)) { try { File.Delete(objPath); } catch { } }
            index.Remove(c.Sha256);
            total -= c.SizeBytes;
            evicted++;
        }
        return evicted;
    }

    private static bool VerifyFileSha256(string path, string expectedSha)
    {
        try
        {
            using FileStream fs = File.OpenRead(path);
            string actual = Convert.ToHexString(SHA256.HashData(fs)).ToLowerInvariant();
            return actual.Equals(expectedSha, StringComparison.OrdinalIgnoreCase);
        }
        catch { return false; }
    }

    private static string EscapeRelativePath(string relPath) =>
        string.Join("/", relPath.Replace('\\', '/').Split('/', StringSplitOptions.RemoveEmptyEntries).Select(Uri.EscapeDataString));

    private static Dictionary<string, LruCacheEntry> LoadIndex(string path)
    {
        try
        {
            if (!File.Exists(path)) return new(StringComparer.OrdinalIgnoreCase);
            var list = JsonSerializer.Deserialize<List<LruCacheEntry>>(File.ReadAllText(path), JsonOptions) ?? [];
            return list.Where(x => !string.IsNullOrWhiteSpace(x.Sha256)).ToDictionary(x => x.Sha256, StringComparer.OrdinalIgnoreCase);
        }
        catch { return new(StringComparer.OrdinalIgnoreCase); }
    }

    private static void SaveIndexAtomic(string path, Dictionary<string, LruCacheEntry> index)
    {
        string tmp = path + ".tmp";
        File.WriteAllText(tmp, JsonSerializer.Serialize(index.Values.ToList(), JsonOptions));
        File.Move(tmp, path, overwrite: true);
    }
}
