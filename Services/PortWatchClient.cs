using System.Diagnostics;
using System.Text.Json;

namespace ScarlettLauncher.Services;

public sealed record PortWatchEffort(
    string Id,
    string Name,
    string Repo,
    string Approach,
    string Summary,
    string GpuSummary,
    int Stars,
    int Commits7d,
    bool IsMissing,
    string? DmcaDate,
    double PlayableScore,
    double BootsScore,
    double WorldScore,
    double? Fps)
{
    public string RepoOwner => SplitRepo(0);
    public string RepoName => SplitRepo(1);
    public bool HasActiveGitHubRepo => !IsMissing && !string.IsNullOrWhiteSpace(RepoOwner) && !string.IsNullOrWhiteSpace(RepoName);
    public string RepoUrl => !string.IsNullOrWhiteSpace(RepoOwner) && !string.IsNullOrWhiteSpace(RepoName)
        ? $"https://github.com/{RepoOwner}/{RepoName}"
        : string.Empty;

    public string StatusLabel
    {
        get
        {
            if (!string.IsNullOrWhiteSpace(DmcaDate)) return $"DMCA ({DmcaDate})";
            if (IsMissing) return "No disponible";
            if (PlayableScore >= 0.5) return Fps is > 0 ? $"Jugable (~{Fps:0} fps)" : "Jugable";
            if (WorldScore > 0) return "Entra al mundo";
            if (BootsScore > 0) return "Arranca";
            return "En desarrollo";
        }
    }

    private string SplitRepo(int index)
    {
        if (string.IsNullOrWhiteSpace(Repo))
            return string.Empty;

        string[] parts = Repo.Trim().Split('/', StringSplitOptions.RemoveEmptyEntries);
        return parts.Length == 2 ? parts[index] : string.Empty;
    }
}

public sealed record PortWatchSnapshot(
    DateTimeOffset? UpdatedAt,
    IReadOnlyList<PortWatchEffort> Efforts,
    string SourceUrl);

/// <summary>
/// Read-only client for PortWatch VI (<c>portwatch-vi.xyz/data/tracker.json</c>) with automatic
/// fallback to the public GitHub raw mirror.
/// </summary>
public static class PortWatchClient
{
    public const string PrimaryUrl = "https://portwatch-vi.xyz/data/tracker.json";
    public const string FallbackUrl = "https://raw.githubusercontent.com/4lwayz/portwatch-vi/main/data/tracker.json";

    public static async Task<PortWatchSnapshot> FetchAsync(CancellationToken ct)
    {
        string source = PrimaryUrl;
        string json;
        try
        {
            json = await GitHubReleases.DownloadTextAsync(PrimaryUrl, ct);
        }
        catch (OperationCanceledException)
        {
            throw;
        }
        catch (Exception ex)
        {
            Debug.WriteLine($"[scarlett] PortWatch primary failed, using mirror: {ex.Message}");
            source = FallbackUrl;
            json = await GitHubReleases.DownloadTextAsync(FallbackUrl, ct);
        }

        using var doc = JsonDocument.Parse(json);
        JsonElement root = doc.RootElement;

        DateTimeOffset? updatedAt = null;
        if (root.TryGetProperty("updated", out var u) && u.ValueKind == JsonValueKind.String
            && DateTimeOffset.TryParse(u.GetString(), out DateTimeOffset parsedDate))
        {
            updatedAt = parsedDate;
        }

        var efforts = new List<PortWatchEffort>();
        if (root.TryGetProperty("efforts", out var arr) && arr.ValueKind == JsonValueKind.Array)
        {
            foreach (JsonElement item in arr.EnumerateArray())
                efforts.Add(ParseEffort(item));
        }

        efforts.Sort((a, b) =>
        {
            int missingCmp = a.IsMissing.CompareTo(b.IsMissing);
            if (missingCmp != 0) return missingCmp;
            int playCmp = b.PlayableScore.CompareTo(a.PlayableScore);
            if (playCmp != 0) return playCmp;
            return b.Stars.CompareTo(a.Stars);
        });

        return new PortWatchSnapshot(updatedAt, efforts, source);
    }

    private static PortWatchEffort ParseEffort(JsonElement item)
    {
        string id = ReadString(item, "id");
        string name = ReadString(item, "name", id);
        string repo = ReadString(item, "repo");
        string approach = ReadString(item, "approach", "Experimental");
        string summary = ReadString(item, "summary");
        string gpuSummary = ReadGpuSummary(item);

        int stars = 0;
        int commits7d = 0;
        bool isMissing = false;
        string? dmcaDate = null;

        if (item.TryGetProperty("stats", out var stats) && stats.ValueKind == JsonValueKind.Object)
        {
            stars = ReadInt(stats, "stars");
            commits7d = ReadInt(stats, "commits7d");
            isMissing = stats.TryGetProperty("missing", out var m) && m.ValueKind == JsonValueKind.True;
            if (stats.TryGetProperty("dmca", out var dmca) && dmca.ValueKind == JsonValueKind.Object)
                dmcaDate = ReadStringNullable(dmca, "date");
        }

        double playable = 0, boots = 0, world = 0;
        double? fps = null;
        if (item.TryGetProperty("gta", out var gta) && gta.ValueKind == JsonValueKind.Object)
        {
            playable = ReadDouble(gta, "playable");
            boots = ReadDouble(gta, "boots");
            world = ReadDouble(gta, "world");
            fps = ReadDoubleNullable(gta, "fps");
        }

        return new PortWatchEffort(
            id, name, repo, approach, summary, gpuSummary,
            stars, commits7d, isMissing, dmcaDate,
            playable, boots, world, fps);
    }

    private static string ReadGpuSummary(JsonElement item)
    {
        if (!item.TryGetProperty("gpu", out var gpu) || gpu.ValueKind != JsonValueKind.Array)
            return "—";

        var list = new List<string>();
        foreach (JsonElement g in gpu.EnumerateArray())
        {
            if (g.ValueKind == JsonValueKind.String && g.GetString() is { Length: > 0 } s)
                list.Add(s);
        }

        return list.Count > 0 ? string.Join(" / ", list) : "—";
    }

    private static string ReadString(JsonElement obj, string prop, string fallback = "") =>
        obj.TryGetProperty(prop, out var val) && val.ValueKind == JsonValueKind.String
            ? val.GetString() ?? fallback
            : fallback;

    private static string? ReadStringNullable(JsonElement obj, string prop) =>
        obj.TryGetProperty(prop, out var val) && val.ValueKind == JsonValueKind.String
            ? val.GetString()
            : null;

    private static int ReadInt(JsonElement obj, string prop) =>
        obj.TryGetProperty(prop, out var val) && val.ValueKind == JsonValueKind.Number && val.TryGetInt32(out int n)
            ? n
            : 0;

    private static double ReadDouble(JsonElement obj, string prop) =>
        obj.TryGetProperty(prop, out var val) && val.ValueKind == JsonValueKind.Number && val.TryGetDouble(out double d)
            ? d
            : 0;

    private static double? ReadDoubleNullable(JsonElement obj, string prop) =>
        obj.TryGetProperty(prop, out var val) && val.ValueKind == JsonValueKind.Number && val.TryGetDouble(out double d)
            ? d
            : null;
}
