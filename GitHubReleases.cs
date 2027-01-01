using System.IO;
using System.Net;
using System.Net.Http;
using System.Text.Json;
using ScarlettLauncher.Services;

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
/// Reads GitHub Releases for the launcher and the mods; the ports go through <see cref="RepoReleases"/>. Only the fields the launcher needs are parsed, so a change in
/// the rest of the payload cannot break it.
/// </summary>
public static class GitHubReleases
{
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
            return ReleaseParser.FromGitHubLike(doc.RootElement);

        foreach (var item in doc.RootElement.EnumerateArray())
        {
            if (ReleaseParser.FromGitHubLike(item) is not { } candidate)
                continue;
            if (!includePrereleases && candidate.Prerelease)
                continue;
            if (!string.IsNullOrWhiteSpace(tagFilter)
                && !candidate.Tag.Contains(tagFilter, StringComparison.OrdinalIgnoreCase))
                continue;

            return candidate;
        }

        return null;
    }

    public static async Task<string> DownloadTextAsync(string url, CancellationToken ct)
    {
        using var response = await Http.GetAsync(url, ct);
        response.EnsureSuccessStatusCode();
        return await response.Content.ReadAsStringAsync(ct);
    }

    public static Task DownloadAsync(ReleaseAsset asset, string destination, IProgress<double>? progress,
        CancellationToken ct, HttpClient? http = null) =>
        DownloadCoreAsync(asset, destination, progress, http ?? Http, ct);

    private static async Task DownloadCoreAsync(ReleaseAsset asset, string destination, IProgress<double>? progress,
        HttpClient http, CancellationToken ct)
    {
        using var response = await http.GetAsync(asset.Url, HttpCompletionOption.ResponseHeadersRead, ct);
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
