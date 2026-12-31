using System.Text.RegularExpressions;

namespace ScarlettLauncher.Services;

public enum RepoHostKind { GitHub, Forgejo, GitLab, Radicle }

/// <summary>
/// Where a port is published. Understands <c>owner/repo</c> (GitHub), <c>host/owner/repo</c>, a page address,
/// and <c>rad:id@seed</c>, which are the forms PortWatch and people use.
/// </summary>
public sealed record RepoSource(RepoHostKind Kind, string Host, string BasePath, string Owner, string Name)
{
    private static readonly Regex HostRegex = new(
        @"^(?=.{4,253}$)(?:[a-z0-9](?:[a-z0-9\-]{0,61}[a-z0-9])?\.)+[a-z][a-z0-9\-]{1,62}$",
        RegexOptions.IgnoreCase | RegexOptions.CultureInvariant);
    private static readonly Regex SegmentRegex = new(@"^[A-Za-z0-9._\-]{1,100}$", RegexOptions.CultureInvariant);
    private static readonly Regex RadicleRegex = new(
        @"(?:rad:)?(?<id>z[1-9A-HJ-NP-Za-km-z]{20,60})(?:@(?<seed>[A-Za-z0-9.\-]+))?$", RegexOptions.CultureInvariant);

    /// <summary>Page words that follow the repository in an address and are not part of its name.</summary>
    private static readonly HashSet<string> PageWords = new(StringComparer.OrdinalIgnoreCase)
        { "releases", "src", "issues", "tree", "blob", "raw", "wiki", "pulls", "commits", "archive", "-", "tags" };

    public const string DefaultRadicleSeed = "iris.radicle.network";

    public string Slug => Kind == RepoHostKind.Radicle ? $"rad:{Name}" : $"{Owner}/{Name}";

    /// <summary>The name of the site, for people.</summary>
    public string SiteLabel => Kind switch
    {
        RepoHostKind.GitHub => "GitHub",
        RepoHostKind.GitLab when Host.Equals("gitlab.com", StringComparison.OrdinalIgnoreCase) => "GitLab",
        RepoHostKind.Radicle => "Radicle",
        _ => Host,
    };

    public string WebUrl => Kind == RepoHostKind.Radicle
        ? $"https://radicle.network/nodes/{Host}/rad:{Name}"
        : $"https://{Host}{BasePath}/{Owner}/{Name}";

    /// <summary>One text per repository, whatever form it was written in.</summary>
    public string Key => Kind == RepoHostKind.Radicle
        ? $"rad:{Name}"
        : $"{Host}{BasePath}/{Owner}/{Name}".ToLowerInvariant();

    public override string ToString() => Kind switch
    {
        RepoHostKind.GitHub => $"{Owner}/{Name}",
        RepoHostKind.Radicle => $"rad:{Name}@{Host}",
        _ => $"{Host}{BasePath}/{Owner}/{Name}",
    };

    public static RepoSource? Parse(string? text) => TryParse(text, out RepoSource? source) ? source : null;

    public static bool TryParse(string? text, out RepoSource? source)
    {
        source = null;
        string raw = (text ?? "").Trim().TrimEnd('/');
        if (raw.Length is 0 or > 400) return false;

        if (raw.Contains("rad:", StringComparison.Ordinal))
        {
            source = ParseRadicle(raw);
            return source is not null;
        }

        if (raw.Contains("://", StringComparison.Ordinal))
        {
            if (!raw.StartsWith("https://", StringComparison.OrdinalIgnoreCase)) return false;
            raw = raw["https://".Length..];
        }

        int query = raw.IndexOfAny(['?', '#']);
        if (query >= 0) raw = raw[..query];
        List<string> parts = [.. raw.Split('/', StringSplitOptions.RemoveEmptyEntries)];
        if (parts.Count == 2) parts.Insert(0, "github.com");
        if (parts.Count < 3 || !IsPublicHost(parts[0])) return false;

        string host = parts[0].ToLowerInvariant();
        if (host is "www.github.com") host = "github.com";
        List<string> path = parts.GetRange(1, parts.Count - 1);
        int page = path.FindIndex(2, PageWords.Contains);
        if (page > 0) path = path.GetRange(0, page);
        if (host == "github.com" && path.Count > 2) path = path.GetRange(0, 2);
        path[^1] = path[^1].EndsWith(".git", StringComparison.OrdinalIgnoreCase) ? path[^1][..^4] : path[^1];
        if (path.Any(p => !SegmentRegex.IsMatch(p) || p is "." or "..")) return false;

        if (host == "github.com")
            source = new RepoSource(RepoHostKind.GitHub, host, "", path[0], path[1]);
        else if (host == "gitlab.com" || host.StartsWith("gitlab.", StringComparison.Ordinal))
            source = new RepoSource(RepoHostKind.GitLab, host, "", string.Join('/', path.GetRange(0, path.Count - 1)), path[^1]);
        else
            source = new RepoSource(RepoHostKind.Forgejo, host,
                string.Concat(path.GetRange(0, path.Count - 2).Select(p => "/" + p)), path[^2], path[^1]);
        return true;
    }

    private static RepoSource? ParseRadicle(string raw)
    {
        Match match = RadicleRegex.Match(raw);
        if (!match.Success) return null;
        string seed = match.Groups["seed"].Success ? match.Groups["seed"].Value : "";
        if (seed.Length == 0 && Regex.Match(raw, @"/nodes/(?<seed>[A-Za-z0-9.\-]+)/") is { Success: true } page)
            seed = page.Groups["seed"].Value;
        if (seed.Length == 0) seed = DefaultRadicleSeed;
        return IsPublicHost(seed)
            ? new RepoSource(RepoHostKind.Radicle, seed.ToLowerInvariant(), "", "", match.Groups["id"].Value)
            : null;
    }

    /// <summary>
    /// The list of ports comes from outside: an address in it must never lead to this PC or its network.
    /// </summary>
    internal static bool IsPublicHost(string host) =>
        HostRegex.IsMatch(host)
        && !host.EndsWith(".local", StringComparison.OrdinalIgnoreCase)
        && !host.EndsWith(".localhost", StringComparison.OrdinalIgnoreCase)
        && !host.EndsWith(".internal", StringComparison.OrdinalIgnoreCase)
        && !host.EndsWith(".lan", StringComparison.OrdinalIgnoreCase);
}
