using System.IO;
using System.Net;
using System.Net.Http;
using System.Text.Json;

namespace ScarlettLauncher;

public sealed record ReleaseAsset(string Name, string Url, long Size, string? Sha256);

public sealed record ReleaseInfo(string Tag, string Title, DateTimeOffset Published, bool Prerelease,
    IReadOnlyList<ReleaseAsset> Assets, string Body = "", string HtmlUrl = "")
{
    public ReleaseAsset? FullZip => PreferredWindowsZips()
        .FirstOrDefault(a => a.Name.Contains("FULL", StringComparison.OrdinalIgnoreCase)
                             && !a.Name.Contains("UPDATE", StringComparison.OrdinalIgnoreCase));

    public ReleaseAsset? UpdateZip => PreferredWindowsZips()
        .FirstOrDefault(a => a.Name.Contains("UPDATE", StringComparison.OrdinalIgnoreCase));

    private IEnumerable<ReleaseAsset> PreferredWindowsZips()
    {
        var zips = Assets.Where(a => a.Name.EndsWith(".zip", StringComparison.OrdinalIgnoreCase)).ToList();
        var winNonVariant = zips.Where(a =>
            !a.Name.Contains("linux", StringComparison.OrdinalIgnoreCase)
            && !a.Name.Contains("macos", StringComparison.OrdinalIgnoreCase)
            && !a.Name.Contains("darwin", StringComparison.OrdinalIgnoreCase)
            && !a.Name.Contains("amd", StringComparison.OrdinalIgnoreCase)
            && !a.Name.Contains("arc", StringComparison.OrdinalIgnoreCase)).ToList();
        return winNonVariant.Count > 0 ? winNonVariant : zips;
    }
}

/// <summary>
/// Reads GitHub Releases for the runner. Only the fields the launcher needs are parsed, so a change in
/// the rest of the payload cannot break it.
/// </summary>
public static class GitHubReleases
{
    public const string Owner = "larpcity";
    public const string Repo = "larp";

    private static readonly HttpClient Http = new()
    {
        Timeout = TimeSpan.FromMinutes(30),
    };

    static GitHubReleases()
    {
        string ver = typeof(GitHubReleases).Assembly.GetName().Version?.ToString(3) ?? "0.2.0";
        Http.DefaultRequestHeaders.UserAgent.ParseAdd($"ScarlettLauncher/{ver}");
        Http.DefaultRequestHeaders.Accept.ParseAdd("application/vnd.github+json");
    }

    public static Task<ReleaseInfo?> GetLatestReleaseAsync(string owner, string repo, CancellationToken ct) =>
        GetLatestReleaseAsync(owner, repo, tagFilter: null, includePrereleases: false, ct);

    public static async Task<ReleaseInfo?> GetLatestReleaseAsync(
        string owner,
        string repo,
        string? tagFilter,
        bool includePrereleases,
        CancellationToken ct)
    {
        bool useLatestEndpoint = string.IsNullOrWhiteSpace(tagFilter) && !includePrereleases;
        string url = useLatestEndpoint
            ? $"https://api.github.com/repos/{owner}/{repo}/releases/latest"
            : $"https://api.github.com/repos/{owner}/{repo}/releases?per_page=30";

        using var response = await Http.GetAsync(url, ct);
        if (response.StatusCode == HttpStatusCode.NotFound)
            return null;

        response.EnsureSuccessStatusCode();
        string json = await response.Content.ReadAsStringAsync(ct);
        using var doc = JsonDocument.Parse(json);

        if (doc.RootElement.ValueKind != JsonValueKind.Array)
            return Parse(doc.RootElement);

        foreach (var item in doc.RootElement.EnumerateArray())
        {
            var candidate = Parse(item);
            if (!includePrereleases && candidate.Prerelease)
                continue;
            if (!string.IsNullOrWhiteSpace(tagFilter)
                && !candidate.Tag.Contains(tagFilter, StringComparison.OrdinalIgnoreCase))
                continue;

            return candidate;
        }

        return null;
    }

    public static async Task<IReadOnlyList<ReleaseInfo>> GetRecentReleasesAsync(
        string owner,
        string repo,
        string? tagFilter,
        bool includePrereleases,
        int maxCount,
        CancellationToken ct)
    {
        int cap = Math.Clamp(maxCount, 1, 30);
        string url = $"https://api.github.com/repos/{owner}/{repo}/releases?per_page=30";
        using var response = await Http.GetAsync(url, ct);
        if (response.StatusCode == HttpStatusCode.NotFound)
            return Array.Empty<ReleaseInfo>();

        response.EnsureSuccessStatusCode();
        string json = await response.Content.ReadAsStringAsync(ct);
        using var doc = JsonDocument.Parse(json);
        if (doc.RootElement.ValueKind != JsonValueKind.Array)
            return Array.Empty<ReleaseInfo>();

        var result = new List<ReleaseInfo>(cap);
        foreach (var item in doc.RootElement.EnumerateArray())
        {
            var candidate = Parse(item);
            if (!includePrereleases && candidate.Prerelease)
                continue;
            if (!string.IsNullOrWhiteSpace(tagFilter)
                && !candidate.Tag.Contains(tagFilter, StringComparison.OrdinalIgnoreCase))
                continue;

            result.Add(candidate);
            if (result.Count >= cap)
                break;
        }

        return result;
    }

    public static async Task<string> DownloadTextAsync(string url, CancellationToken ct)
    {
        using var response = await Http.GetAsync(url, ct);
        response.EnsureSuccessStatusCode();
        return await response.Content.ReadAsStringAsync(ct);
    }

    public static async Task<ReleaseInfo> GetLatestAsync(string channel, CancellationToken ct)
    {
        bool isAmd = string.Equals(channel, "amd", StringComparison.OrdinalIgnoreCase);
        ReleaseInfo? release = await GetLatestReleaseAsync(
            Owner,
            Repo,
            tagFilter: isAmd ? "-amd" : null,
            includePrereleases: isAmd,
            ct);

        return release ?? throw new InvalidOperationException(
            isAmd ? "No AMD release found in the last 30 releases." : "No release found for larpcity/larp.");
    }

    private static ReleaseInfo Parse(JsonElement root)
    {
        var assets = new List<ReleaseAsset>();
        if (root.TryGetProperty("assets", out var array))
        {
            foreach (var asset in array.EnumerateArray())
            {
                string name = asset.GetProperty("name").GetString() ?? "";
                string url = asset.GetProperty("browser_download_url").GetString() ?? "";
                long size = asset.TryGetProperty("size", out var s) ? s.GetInt64() : 0;
                string? sha = null;
                if (asset.TryGetProperty("digest", out var digest) && digest.ValueKind == JsonValueKind.String)
                {
                    string? d = digest.GetString();
                    if (d is not null && d.StartsWith("sha256:", StringComparison.OrdinalIgnoreCase))
                        sha = d["sha256:".Length..];
                }

                assets.Add(new ReleaseAsset(name, url, size, sha));
            }
        }

        string tag = root.GetProperty("tag_name").GetString() ?? "";
        string title = root.TryGetProperty("name", out var n) ? n.GetString() ?? tag : tag;
        DateTimeOffset published = root.TryGetProperty("published_at", out var p) && p.ValueKind == JsonValueKind.String
            ? DateTimeOffset.Parse(p.GetString()!)
            : DateTimeOffset.MinValue;
        bool prerelease = root.TryGetProperty("prerelease", out var pre) && pre.ValueKind == JsonValueKind.True;
        string body = root.TryGetProperty("body", out var b) && b.ValueKind == JsonValueKind.String
            ? b.GetString() ?? ""
            : "";
        string htmlUrl = root.TryGetProperty("html_url", out var h) && h.ValueKind == JsonValueKind.String
            ? h.GetString() ?? ""
            : "";

        return new ReleaseInfo(tag, title, published, prerelease, assets, body, htmlUrl);
    }

    public static Task DownloadAsync(ReleaseAsset asset, string destination, IProgress<double>? progress,
        CancellationToken ct) =>
        DownloadCoreAsync(asset, destination, progress, ct);

    private static async Task DownloadCoreAsync(ReleaseAsset asset, string destination, IProgress<double>? progress,
        CancellationToken ct)
    {
        using var response = await Http.GetAsync(asset.Url, HttpCompletionOption.ResponseHeadersRead, ct);
        response.EnsureSuccessStatusCode();

        long total = response.Content.Headers.ContentLength ?? asset.Size;
        await using var input = await response.Content.ReadAsStreamAsync(ct);
        await using var output = File.Create(destination);

        var buffer = new byte[81920];
        long done = 0;
        int read;
        while ((read = await input.ReadAsync(buffer, ct)) > 0)
        {
            await output.WriteAsync(buffer.AsMemory(0, read), ct);
            done += read;
            if (total > 0)
                progress?.Report((double)done / total);
        }
    }
}
