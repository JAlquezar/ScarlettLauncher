using System.Globalization;
using System.Text.Json;

namespace ScarlettLauncher.Services;

/// <summary>Turns what each site answers into the same <see cref="ReleaseInfo"/>. Only the fields in use are read.</summary>
public static class ReleaseParser
{
    public static IReadOnlyList<ReleaseInfo> Parse(RepoHostKind kind, string json, RepoSource? source = null)
    {
        using JsonDocument doc = JsonDocument.Parse(json);
        JsonElement root = doc.RootElement;
        IEnumerable<JsonElement> items = root.ValueKind switch
        {
            JsonValueKind.Array when kind != RepoHostKind.Radicle => root.EnumerateArray(),
            JsonValueKind.Object when kind == RepoHostKind.Radicle => Items(root, "releases"),
            _ => [],
        };
        var delegates = Items(root, "delegates").Select(d => Text(d, "id")).Where(id => id.Length > 0).ToHashSet(StringComparer.Ordinal);
        var list = new List<ReleaseInfo>();
        foreach (JsonElement item in items)
        {
            if (item.ValueKind != JsonValueKind.Object) continue;
            ReleaseInfo? release = kind switch
            {
                RepoHostKind.GitLab => FromGitLab(item),
                RepoHostKind.Radicle => FromRadicle(item, source, delegates),
                _ => FromGitHubLike(item),
            };
            if (release is not null && release.Tag.Length > 0) list.Add(release);
        }
        return [.. list.OrderByDescending(r => r.Published)];
    }

    /// <summary>GitHub, and Forgejo and Gitea, which answer the same.</summary>
    public static ReleaseInfo? FromGitHubLike(JsonElement root)
    {
        if (Flag(root, "draft")) return null;
        var assets = new List<ReleaseAsset>();
        foreach (JsonElement asset in Items(root, "assets"))
        {
            string digest = Text(asset, "digest");
            AddAsset(assets, Text(asset, "name"), Text(asset, "browser_download_url"), Number(asset, "size"),
                digest.StartsWith("sha256:", StringComparison.OrdinalIgnoreCase) ? digest["sha256:".Length..] : null);
        }
        string tag = Text(root, "tag_name");
        return new ReleaseInfo(tag, Text(root, "name", tag), Date(root, "published_at"), Flag(root, "prerelease"),
            assets, Text(root, "body"), Text(root, "html_url"));
    }

    private static ReleaseInfo FromGitLab(JsonElement root)
    {
        var assets = new List<ReleaseAsset>();
        if (root.TryGetProperty("assets", out JsonElement box) && box.ValueKind == JsonValueKind.Object)
            foreach (JsonElement link in Items(box, "links"))
                AddAsset(assets, Text(link, "name"), Text(link, "direct_asset_url", Text(link, "url")), 0, null);
        string tag = Text(root, "tag_name");
        string page = root.TryGetProperty("_links", out JsonElement links) ? Text(links, "self") : "";
        return new ReleaseInfo(tag, Text(root, "name", tag), Date(root, "released_at"), Flag(root, "upcoming_release"),
            assets, Text(root, "description"), page);
    }

    /// <summary>
    /// In Radicle anyone can add a release to a project they host. The address of the project only vouches for
    /// what its own delegates publish, and a file without a web address can only be had with their program.
    /// </summary>
    private static ReleaseInfo? FromRadicle(JsonElement root, RepoSource? source, HashSet<string> delegates)
    {
        string creator = Identity(root, "creator");
        if (!delegates.Contains(creator)) return null;
        var assets = new List<ReleaseAsset>();
        foreach (JsonElement artifact in Items(root, "artifacts"))
        {
            if (Items(artifact, "redactions").Any() || Identity(artifact, "author") != creator) continue;
            string url = Items(artifact, "locations")
                .Where(l => Identity(l, "user") == creator)
                .Select(l => Text(l, "url"))
                .FirstOrDefault(u => u.StartsWith("https://", StringComparison.OrdinalIgnoreCase)) ?? "";
            long size = artifact.TryGetProperty("metadata", out JsonElement meta) ? Number(meta, "sizeBytes") : 0;
            AddAsset(assets, Text(artifact, "name"), url, size, null);
        }
        string tag = Text(root, "tagName");
        return new ReleaseInfo(tag, Text(root, "title", tag),
            DateTimeOffset.FromUnixTimeSeconds(Math.Clamp(Number(root, "createdAt"), 0, 253402300799)),
            false, assets, "", source?.WebUrl ?? "");
    }

    private static void AddAsset(List<ReleaseAsset> assets, string name, string url, long size, string? sha)
    {
        if (name.Length > 0 && url.StartsWith("https://", StringComparison.OrdinalIgnoreCase))
            assets.Add(new ReleaseAsset(name, url, size, sha));
    }

    private static string Identity(JsonElement root, string name) =>
        root.TryGetProperty(name, out JsonElement who) && who.ValueKind == JsonValueKind.Object ? Text(who, "id") : "";

    internal static IEnumerable<JsonElement> Items(JsonElement root, string name) =>
        root.ValueKind == JsonValueKind.Object && root.TryGetProperty(name, out JsonElement list) && list.ValueKind == JsonValueKind.Array
            ? list.EnumerateArray()
            : [];

    internal static string Text(JsonElement root, string name, string fallback = "") =>
        root.ValueKind == JsonValueKind.Object && root.TryGetProperty(name, out JsonElement value)
        && value.ValueKind == JsonValueKind.String && value.GetString() is { Length: > 0 } text ? text : fallback;

    internal static long Number(JsonElement root, string name) =>
        root.ValueKind == JsonValueKind.Object && root.TryGetProperty(name, out JsonElement value)
        && value.ValueKind == JsonValueKind.Number && value.TryGetInt64(out long number) ? number : 0;

    internal static bool Flag(JsonElement root, string name) =>
        root.TryGetProperty(name, out JsonElement value) && value.ValueKind == JsonValueKind.True;

    private static DateTimeOffset Date(JsonElement root, string name) =>
        DateTimeOffset.TryParse(Text(root, name), CultureInfo.InvariantCulture, DateTimeStyles.AssumeUniversal, out DateTimeOffset date)
            ? date
            : DateTimeOffset.MinValue;
}
