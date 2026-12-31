using System.Collections.Concurrent;
using System.IO;
using System.Net;
using System.Net.Http;
using System.Security.Cryptography;
using System.Text;
using System.Text.Json;

namespace ScarlettLauncher.Services;

public enum RepoProblem { Gone, TakenDown, RateLimited, Unreachable }

/// <summary>The site answered, or failed to answer, in a way the player can be told about.</summary>
public sealed class RepoUnavailableException(RepoProblem problem, RepoSource source, string detail, Exception? inner = null)
    : Exception(detail, inner)
{
    public RepoProblem Problem { get; } = problem;
    public RepoSource Repo { get; } = source;
}

/// <summary>
/// The releases of a repository on any of the sites ports live on. Answers are kept on disk: GitHub gives
/// 60 questions an hour to a PC, and a site that is down must not empty the list.
/// </summary>
public sealed class RepoReleases
{
    public static RepoReleases Shared { get; } = new(CreateClient(), Path.Combine(ConfigStore.Dir, "cache", "releases"));

    /// <summary>Radicle seeds that serve any public project. They fail with 503 at times, so one is not enough.</summary>
    private static readonly string[] RadicleSeeds = ["iris.radicle.network", "oak.radicle.garden", "seed.radicle.garden", "rosa.radicle.network"];

    private static readonly TimeSpan FreshFor = TimeSpan.FromMinutes(10);
    private readonly HttpClient _http;
    private readonly string _cacheDir;
    private readonly ConcurrentDictionary<string, (DateTimeOffset At, IReadOnlyList<ReleaseInfo> List)> _memory = new();
    private readonly SemaphoreSlim _gate = new(4);

    public RepoReleases(HttpClient http, string cacheDir)
    {
        _http = http;
        _cacheDir = cacheDir;
    }

    private static HttpClient CreateClient()
    {
        var http = new HttpClient { Timeout = TimeSpan.FromSeconds(25) };
        string version = typeof(RepoReleases).Assembly.GetName().Version?.ToString(3) ?? "2.0.0";
        http.DefaultRequestHeaders.UserAgent.ParseAdd($"ScarlettLauncher/{version}");
        return http;
    }

    /// <summary>Releases, newest first. With <paramref name="force"/>, what was kept is not enough.</summary>
    public async Task<IReadOnlyList<ReleaseInfo>> GetAsync(RepoSource source, bool force, CancellationToken ct)
    {
        TimeSpan limit = force ? TimeSpan.FromSeconds(30) : FreshFor;
        if (_memory.TryGetValue(source.Key, out var kept) && DateTimeOffset.UtcNow - kept.At < limit) return kept.List;

        await _gate.WaitAsync(ct);
        try
        {
            if (_memory.TryGetValue(source.Key, out kept) && DateTimeOffset.UtcNow - kept.At < limit) return kept.List;
            CachedReply? disk = ReadCache(source);
            if (disk is not null && DateTimeOffset.UtcNow - disk.At < limit) return Remember(source, disk);
            try
            {
                CachedReply reply = await AskAsync(source, disk, ct);
                IReadOnlyList<ReleaseInfo> list = Remember(source, reply);
                WriteCache(source, reply);
                return list;
            }
            catch (RepoUnavailableException ex) when (disk is not null && ex.Problem is (RepoProblem.RateLimited or RepoProblem.Unreachable))
            {
                return Remember(source, disk with { At = DateTimeOffset.UtcNow - FreshFor + TimeSpan.FromMinutes(2) });
            }
        }
        finally
        {
            _gate.Release();
        }
    }

    private IReadOnlyList<ReleaseInfo> Remember(RepoSource source, CachedReply reply)
    {
        IReadOnlyList<ReleaseInfo> list;
        try
        {
            list = ReleaseParser.Parse(source.Kind, reply.Json, source);
        }
        catch (JsonException ex)
        {
            throw new RepoUnavailableException(RepoProblem.Unreachable, source, $"{source.SiteLabel}: {ex.Message}", ex);
        }
        _memory[source.Key] = (reply.At, list);
        return list;
    }

    private async Task<CachedReply> AskAsync(RepoSource source, CachedReply? known, CancellationToken ct)
    {
        RepoUnavailableException? last = null;
        foreach (string url in ReleaseUrls(source))
        {
            try
            {
                if (source.Kind == RepoHostKind.Radicle)
                    return new CachedReply(DateTimeOffset.UtcNow, "", await AskRadicleAsync(url, ct));

                using var ask = new HttpRequestMessage(HttpMethod.Get, url);
                if (known is { ETag.Length: > 0 }) ask.Headers.TryAddWithoutValidation("If-None-Match", known.ETag);
                using HttpResponseMessage answer = await _http.SendAsync(ask, ct);
                if (answer.StatusCode == HttpStatusCode.NotModified && known is not null)
                    return known with { At = DateTimeOffset.UtcNow };
                if (answer.IsSuccessStatusCode)
                    return new CachedReply(DateTimeOffset.UtcNow, answer.Headers.ETag?.ToString() ?? "", await answer.Content.ReadAsStringAsync(ct));
                throw Explain(source, answer.StatusCode);
            }
            catch (HttpRequestException ex) when (ex.StatusCode is { } code)
            {
                last = Explain(source, code);
            }
            catch (Exception ex) when (ex is HttpRequestException or JsonException || (ex is TaskCanceledException && !ct.IsCancellationRequested))
            {
                last = new RepoUnavailableException(RepoProblem.Unreachable, source, $"{source.Host}: {ex.Message}", ex);
            }
        }
        throw last ?? new RepoUnavailableException(RepoProblem.Unreachable, source, source.Host);
    }

    /// <summary>
    /// The list alone does not say who may publish: the project does, in its delegates. Both go in one answer,
    /// so what is kept on disk can be judged again later.
    /// </summary>
    private async Task<string> AskRadicleAsync(string project, CancellationToken ct)
    {
        string about = await _http.GetStringAsync(project, ct);
        string releases = await _http.GetStringAsync(project + "/releases", ct);
        using JsonDocument doc = JsonDocument.Parse(about);
        string delegates = doc.RootElement.TryGetProperty("delegates", out JsonElement list) ? list.GetRawText() : "[]";
        return $"{{\"delegates\":{delegates},\"releases\":{releases}}}";
    }

    /// <summary>Where to ask, in order. For Radicle it is the project, in each of the seeds that may have it.</summary>
    public static IEnumerable<string> ReleaseUrls(RepoSource source) => source.Kind switch
    {
        RepoHostKind.GitHub => [$"https://api.github.com/repos/{source.Owner}/{source.Name}/releases?per_page=30"],
        RepoHostKind.GitLab => [$"https://{source.Host}/api/v4/projects/{Uri.EscapeDataString($"{source.Owner}/{source.Name}")}/releases?per_page=30"],
        RepoHostKind.Forgejo => [$"https://{source.Host}{source.BasePath}/api/v1/repos/{source.Owner}/{source.Name}/releases?limit=30"],
        _ => RadicleSeeds.Prepend(source.Host).Distinct(StringComparer.OrdinalIgnoreCase)
            .Select(seed => $"https://{seed}/api/v1/repos/rad:{source.Name}"),
    };

    private static RepoUnavailableException Explain(RepoSource source, HttpStatusCode code) => new(
        (int)code switch
        {
            451 => RepoProblem.TakenDown,
            404 or 410 => RepoProblem.Gone,
            403 or 429 => RepoProblem.RateLimited,
            _ => RepoProblem.Unreachable,
        },
        source, $"{source.SiteLabel}: HTTP {(int)code}");

    private sealed record CachedReply(DateTimeOffset At, string ETag, string Json);

    private string CachePath(RepoSource source) =>
        Path.Combine(_cacheDir, Convert.ToHexString(SHA256.HashData(Encoding.UTF8.GetBytes(source.Key)))[..24] + ".json");

    private CachedReply? ReadCache(RepoSource source)
    {
        try
        {
            string path = CachePath(source);
            return File.Exists(path) ? JsonSerializer.Deserialize<CachedReply>(File.ReadAllText(path)) : null;
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or JsonException)
        {
            return null;
        }
    }

    private void WriteCache(RepoSource source, CachedReply reply)
    {
        try
        {
            Directory.CreateDirectory(_cacheDir);
            string path = CachePath(source);
            File.WriteAllText(path + ".tmp", JsonSerializer.Serialize(reply));
            File.Move(path + ".tmp", path, overwrite: true);
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException)
        {
            System.Diagnostics.Debug.WriteLine($"[scarlett] releases of {source} not kept: {ex.Message}");
        }
    }
}
