using System.IO;
using System.Net.Http;
using System.Text.Json;
using System.Text.RegularExpressions;

namespace ScarlettLauncher.Services;

public enum LauncherCheckState { UpToDate, Available, Unreachable }

/// <summary><paramref name="Reason"/> says why nobody could answer. It is empty in the other two states.</summary>
public sealed record LauncherUpdateCheck(LauncherCheckState State, LauncherUpdateInfo? Update, string Reason);

public static partial class LauncherUpdater
{
    public static readonly TimeSpan CheckLimit = TimeSpan.FromSeconds(25);
    private static readonly HttpClient PageHttp = new() { Timeout = TimeSpan.FromSeconds(12) };

    /// <summary>
    /// Asks the API of GitHub, then its page and then the hub. Not being able to ask is a result, not an error:
    /// this only throws when <paramref name="ct"/> is cancelled.
    /// </summary>
    public static async Task<LauncherUpdateCheck> CheckAsync(
        CancellationToken ct, TimeSpan? limit = null, HttpClient? http = null, Func<CancellationToken, Task<ReleaseInfo?>>? github = null)
    {
        http ??= PageHttp;
        github ??= stop => GitHubReleases.GetLatestReleaseAsync(RepoOwner, RepoName, stop);
        using var time = CancellationTokenSource.CreateLinkedTokenSource(ct);
        time.CancelAfter(limit ?? CheckLimit);
        try
        {
            (ReleaseInfo? release, string reason) = await AskAsync(github, time.Token);
            if (release is null)
                (release, _) = await AskAsync(stop => FetchFromPageAsync(http, stop), time.Token);
            release ??= await SignedUpdateService.FetchReleaseFromHubAsync(RepoName, BackendDiscoveryService.DefaultMasterBackendUrl, http, time.Token);
            return release is null ? Unreachable(reason) : await CompareAsync(release, time.Token);
        }
        catch (OperationCanceledException) when (!ct.IsCancellationRequested)
        {
            return Unreachable(I18n.T("str.home.update_why_timeout"));
        }
    }

    private static LauncherUpdateCheck Unreachable(string reason) => new(LauncherCheckState.Unreachable, null, reason);

    private static async Task<(ReleaseInfo? Release, string Reason)> AskAsync(Func<CancellationToken, Task<ReleaseInfo?>> ask, CancellationToken ct)
    {
        try
        {
            ReleaseInfo? release = await ask(ct);
            return (release, release is null ? I18n.T("str.home.update_why_empty") : "");
        }
        catch (HttpRequestException ex)
        {
            return (null, ex.StatusCode is { } code ? I18n.F("str.home.update_why_status_fmt", (int)code) : I18n.T("str.home.update_why_offline"));
        }
        catch (OperationCanceledException) when (!ct.IsCancellationRequested)
        {
            return (null, I18n.T("str.home.update_why_timeout"));
        }
        catch (Exception ex) when (ex is JsonException or IOException or InvalidOperationException or KeyNotFoundException)
        {
            return (null, I18n.T("str.home.update_why_empty"));
        }
    }

    private static async Task<LauncherUpdateCheck> CompareAsync(ReleaseInfo release, CancellationToken ct)
    {
        if (!LarpInstaller.IsUpdateAvailable(CurrentTag, release.Tag))
            return new LauncherUpdateCheck(LauncherCheckState.UpToDate, null, "");

        ReleaseAsset? asset = SelectWindowsZip(release.Assets);
        string? sha256 = null;
        try { if (asset is not null) sha256 = await ResolveSha256Async(asset, release.Assets, ct); }
        catch (HttpRequestException) { /* without its checksum it cannot be installed: the same as not knowing it */ }
        if (asset is null || string.IsNullOrWhiteSpace(sha256))
            return Unreachable(I18n.F("str.home.update_why_incomplete_fmt", release.Tag));

        string url = string.IsNullOrWhiteSpace(release.HtmlUrl) ? $"{RepoUrl}/releases/tag/{release.Tag}" : release.HtmlUrl;
        return new LauncherUpdateCheck(LauncherCheckState.Available, new LauncherUpdateInfo(CurrentTag, release.Tag, release.Body, url, asset, sha256), "");
    }

    /// <summary>
    /// The API answers 60 times an hour to everyone behind the same connection. The page of the last release
    /// has no such limit: its address says the version, and from it come the package and its checksum.
    /// </summary>
    private static async Task<ReleaseInfo?> FetchFromPageAsync(HttpClient http, CancellationToken ct)
    {
        using var ask = new HttpRequestMessage(HttpMethod.Head, $"{RepoUrl}/releases/latest");
        using HttpResponseMessage res = await http.SendAsync(ask, ct);
        if (!res.IsSuccessStatusCode)
            return null;

        string page = res.RequestMessage?.RequestUri?.AbsoluteUri ?? "";
        Match m = Regex.Match(page, @"/releases/tag/(v\d+\.\d+\.\d+)$");
        if (!m.Success)
            return null;

        string tag = m.Groups[1].Value;
        string zip = $"{RepoName}-{tag}-win-x64.zip";
        string files = $"{RepoUrl}/releases/download/{tag}";
        string? sha = LarpInstaller.IsUpdateAvailable(CurrentTag, tag)
            ? ShaFromSums(await http.GetStringAsync($"{files}/SHA256SUMS.txt", ct), zip)
            : null;
        return new ReleaseInfo(tag, tag, DateTimeOffset.UtcNow, false, [new ReleaseAsset(zip, $"{files}/{zip}", 0, sha)], "", page);
    }

    private static string? ShaFromSums(string sums, string fileName)
    {
        foreach (string rawLine in sums.Split('\n', StringSplitOptions.RemoveEmptyEntries))
        {
            Match m = Regex.Match(rawLine.Trim(), @"^([0-9a-fA-F]{64})\s+\*?(.+)$");
            if (m.Success && Path.GetFileName(m.Groups[2].Value.Trim()).Equals(fileName, StringComparison.OrdinalIgnoreCase))
                return m.Groups[1].Value;
        }
        return null;
    }
}
