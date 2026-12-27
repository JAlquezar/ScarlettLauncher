using System.IO;
using System.Net;
using System.Net.Http;
using System.Text;
using ScarlettLauncher.Services;
using Xunit;

namespace ScarlettLauncher.Tests;

/// <summary>"Could not check" is an answer of its own: it is never shown as "you have the last version".</summary>
public sealed class LauncherUpdateCheckTests
{
    private const string Sha = "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb";

    private static ReleaseInfo Release(string tag) => new(tag, tag, DateTimeOffset.UtcNow, false,
        [new ReleaseAsset($"ScarlettLauncher-{tag}-win-x64.zip", "https://github.example/z", 10, Sha)]);

    private static Task<LauncherUpdateCheck> Check(Func<CancellationToken, Task<ReleaseInfo?>> github, string? page = null, bool hub = false, TimeSpan? limit = null)
    {
        var http = new HttpClient(new Wire(page, hub));
        return LauncherUpdater.CheckAsync(CancellationToken.None, limit, http, github);
    }

    private static Task<ReleaseInfo?> Refused(CancellationToken ct) => throw new HttpRequestException("rate limit", null, HttpStatusCode.Forbidden);

    [Fact]
    public async Task GitHub403_AndNothingElse_IsUnreachable_NotUpToDate()
    {
        LauncherUpdateCheck check = await Check(Refused);
        Assert.Equal(LauncherCheckState.Unreachable, check.State);
        Assert.Contains("403", check.Reason);
    }

    [Fact]
    public async Task GitHubAnswers_VersionsAreCompared()
    {
        Assert.Equal(LauncherCheckState.UpToDate, (await Check(_ => Task.FromResult<ReleaseInfo?>(Release(LauncherUpdater.CurrentTag)))).State);
        LauncherUpdateCheck newer = await Check(_ => Task.FromResult<ReleaseInfo?>(Release("v99.0.0")));
        Assert.Equal((LauncherCheckState.Available, "v99.0.0", Sha), (newer.State, newer.Update!.LatestTag, newer.Update.ExpectedSha256));
    }

    [Fact]
    public async Task GitHub403_ThePageOfTheReleaseAnswers()
    {
        LauncherUpdateCheck check = await Check(Refused, page: "v99.0.0");
        Assert.Equal(LauncherCheckState.Available, check.State);
        Assert.Equal(Sha, check.Update!.ExpectedSha256);
        Assert.Equal("https://github.com/JAlquezar/ScarlettLauncher/releases/download/v99.0.0/ScarlettLauncher-v99.0.0-win-x64.zip", check.Update.Asset.Url);
        Assert.Equal(LauncherCheckState.UpToDate, (await Check(Refused, page: LauncherUpdater.CurrentTag)).State);
    }

    [Fact]
    public async Task GitHub403_TheHubAnswers()
    {
        LauncherUpdateCheck check = await Check(Refused, hub: true);
        Assert.Equal((LauncherCheckState.Available, "v98.0.0"), (check.State, check.Update!.LatestTag));
    }

    [Fact]
    public async Task NoNetwork_NoRelease_AndNoChecksum_AreUnreachable()
    {
        Assert.Equal(LauncherCheckState.Unreachable, (await Check(_ => throw new HttpRequestException("no such host"))).State);
        Assert.Equal(LauncherCheckState.Unreachable, (await Check(_ => Task.FromResult<ReleaseInfo?>(null))).State);
        ReleaseInfo bare = Release("v99.0.0") with { Assets = [new ReleaseAsset("ScarlettLauncher-v99.0.0-win-x64.zip", "https://x", 1, null)] };
        Assert.Equal(LauncherCheckState.Unreachable, (await Check(_ => Task.FromResult<ReleaseInfo?>(bare))).State);
    }

    [Fact]
    public async Task ASlowAnswer_EndsInsteadOfCheckingForever()
    {
        LauncherUpdateCheck check = await Check(async ct => { await Task.Delay(Timeout.Infinite, ct); return null; }, limit: TimeSpan.FromMilliseconds(80));
        Assert.Equal(LauncherCheckState.Unreachable, check.State);
    }

    [Fact]
    public async Task CallerCancels_Throws()
    {
        using var cts = new CancellationTokenSource(40);
        await Assert.ThrowsAnyAsync<OperationCanceledException>(() => LauncherUpdater.CheckAsync(cts.Token, null, new HttpClient(new Wire(null, false)),
            async ct => { await Task.Delay(Timeout.Infinite, ct); return null; }));
    }

    private sealed class Wire(string? page, bool hub) : HttpMessageHandler
    {
        protected override Task<HttpResponseMessage> SendAsync(HttpRequestMessage request, CancellationToken ct)
        {
            ct.ThrowIfCancellationRequested();
            Uri uri = request.RequestUri!;
            if (uri.Host != "github.com")
                return Task.FromResult(hub ? Text($$"""{ "tag": "v98.0.0", "assets": [ { "name": "ScarlettLauncher-v98.0.0-win-x64.zip", "url": "https://hub.example/z", "size": 1, "sha256": "{{Sha}}" } ] }""") : new(HttpStatusCode.NotFound));
            if (page is null)
                return Task.FromResult(new HttpResponseMessage(HttpStatusCode.NotFound));
            if (uri.AbsolutePath.EndsWith("/SHA256SUMS.txt", StringComparison.Ordinal))
                return Task.FromResult(Text($"{Sha}  ScarlettLauncher-{page}-win-x64.zip\n"));
            return Task.FromResult(new HttpResponseMessage(HttpStatusCode.OK) { RequestMessage = new(HttpMethod.Head, $"https://github.com/JAlquezar/ScarlettLauncher/releases/tag/{page}") });
        }

        private static HttpResponseMessage Text(string text) => new(HttpStatusCode.OK) { Content = new StringContent(text, Encoding.UTF8, "application/json") };
    }
}
