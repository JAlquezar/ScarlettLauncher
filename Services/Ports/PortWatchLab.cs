using System.IO;
using System.Net;
using System.Net.Http;
using System.Text.Json;

namespace ScarlettLauncher.Services;

/// <summary>What the players of a port measured, all together or only those with one kind of PC.</summary>
public sealed record LabNumbers(
    double? Score, double? Fps, double? VramGb, double? RamGb, double? WorksShare, double? CrashesPerHour, int Testers)
{
    public static readonly LabNumbers None = new(null, null, null, null, null, null, 0);
}

/// <summary>A port as PortWatch Lab lists it. Its texts are written by other people: they are shown, never obeyed.</summary>
public sealed record LabPort(
    string Id, string Name, string Repo, string Status, string Developer, bool DeveloperVerified, string About, string IconUrl,
    IReadOnlyList<string> Platforms, IReadOnlyList<string> Gpus, LabNumbers Everyone, IReadOnlyDictionary<string, LabNumbers> Groups)
{
    public bool IsLive => Status.Equals("testing", StringComparison.OrdinalIgnoreCase);

    public bool RunsOnWindows => Platforms.Count == 0 || Platforms.Contains("Windows", StringComparer.OrdinalIgnoreCase);

    /// <summary>The numbers closest to this PC, and whether they really are of its maker.</summary>
    public (LabNumbers Numbers, bool OfThisMaker) For(string? vendor)
    {
        if (!string.IsNullOrEmpty(vendor))
            foreach (string group in new[] { $"{vendor}+Windows", vendor })
                if (Groups.TryGetValue(group, out LabNumbers? own) && own.Testers > 0) return (own, true);
        return (Everyone, false);
    }
}

public sealed record LabSnapshot(DateTimeOffset MeasuredAt, DateTimeOffset AskedAt, IReadOnlyList<LabPort> Ports)
{
    public LabPort? Find(string id) =>
        id.Length == 0 ? null : Ports.FirstOrDefault(p => p.Id.Equals(id, StringComparison.OrdinalIgnoreCase));
}

/// <summary>
/// Reads the ranking of PortWatch Lab: the list of ports and the measures of its testers. The site renews both
/// every minute, so that is how often it is worth asking. The last answer stays on disk for when it does not reply.
/// </summary>
public sealed class PortWatchLab(HttpClient http, string cacheDir)
{
    public const string SiteUrl = "https://portwatch-vi.xyz/lab";
    public const string PortsUrl = "https://portwatch-vi.xyz/api/lab/builds";
    public const string MeasuresUrl = "https://portwatch-vi.xyz/data/community.json";
    public static readonly TimeSpan Every = TimeSpan.FromSeconds(60);
    private const long LargestAnswer = 16 * 1024 * 1024;

    public static PortWatchLab Shared { get; } = new(CreateClient(), Path.Combine(ConfigStore.Dir, "cache", "portwatch"));

    private string _ports = "", _measures = "", _tag = "";

    public LabSnapshot? Last { get; private set; }

    private static HttpClient CreateClient()
    {
        var client = new HttpClient(new HttpClientHandler { AutomaticDecompression = DecompressionMethods.All })
        {
            Timeout = TimeSpan.FromSeconds(20),
            MaxResponseContentBufferSize = LargestAnswer,
        };
        string version = typeof(PortWatchLab).Assembly.GetName().Version?.ToString(3) ?? "2.0.0";
        client.DefaultRequestHeaders.UserAgent.ParseAdd($"ScarlettLauncher/{version}");
        return client;
    }

    /// <summary>What was known the last time, to have something to show before the site replies.</summary>
    public LabSnapshot? LoadKept()
    {
        if (Last is not null) return Last;
        try
        {
            string ports = Path.Combine(cacheDir, "builds.json"), measures = Path.Combine(cacheDir, "community.json");
            if (!File.Exists(ports) || !File.Exists(measures)) return null;
            Last = Parse(File.ReadAllText(ports), File.ReadAllText(measures), File.GetLastWriteTimeUtc(measures));
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or JsonException)
        {
            System.Diagnostics.Debug.WriteLine($"[scarlett] kept PortWatch data not read: {ex.Message}");
        }
        return Last;
    }

    /// <summary>Asks the site. True when something changed since the last time.</summary>
    public async Task<bool> RefreshAsync(CancellationToken ct)
    {
        Task<string> ports = http.GetStringAsync(PortsUrl, ct);
        using var ask = new HttpRequestMessage(HttpMethod.Get, MeasuresUrl);
        if (_tag.Length > 0) ask.Headers.TryAddWithoutValidation("If-None-Match", _tag);
        using HttpResponseMessage answer = await http.SendAsync(ask, ct);
        string measures = _measures, tag = _tag;
        if (answer.StatusCode != HttpStatusCode.NotModified)
        {
            answer.EnsureSuccessStatusCode();
            measures = await answer.Content.ReadAsStringAsync(ct);
            tag = answer.Headers.ETag?.ToString() ?? "";
        }

        string list = await ports;
        DateTimeOffset now = DateTimeOffset.UtcNow;
        if (Last is not null && list == _ports && measures == _measures)
        {
            Last = Last with { AskedAt = now };
            return false;
        }

        Last = Parse(list, measures, now);
        (_ports, _measures, _tag) = (list, measures, tag);
        Keep(list, measures);
        return true;
    }

    private void Keep(string ports, string measures)
    {
        try
        {
            Directory.CreateDirectory(cacheDir);
            File.WriteAllText(Path.Combine(cacheDir, "builds.json"), ports);
            File.WriteAllText(Path.Combine(cacheDir, "community.json"), measures);
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException)
        {
            System.Diagnostics.Debug.WriteLine($"[scarlett] PortWatch data not kept: {ex.Message}");
        }
    }

    public static LabSnapshot Parse(string portsJson, string measuresJson, DateTimeOffset askedAt)
    {
        using JsonDocument ports = JsonDocument.Parse(portsJson);
        using JsonDocument measures = JsonDocument.Parse(measuresJson);
        JsonElement byId = Child(measures.RootElement, "builds");
        var list = new List<LabPort>();
        foreach (JsonElement item in ReleaseParser.Items(ports.RootElement, "builds"))
        {
            string id = ReleaseParser.Text(item, "id");
            if (id.Length == 0) continue;
            JsonElement about = Child(item, "about"), measured = Child(byId, id);
            JsonElement developer = ReleaseParser.Items(about, "devs").FirstOrDefault();
            var groups = new Dictionary<string, LabNumbers>(StringComparer.OrdinalIgnoreCase);
            JsonElement filters = Child(measured, "filters");
            if (filters.ValueKind == JsonValueKind.Object)
                foreach (JsonProperty group in filters.EnumerateObject()) groups[group.Name] = Numbers(group.Value);

            list.Add(new LabPort(
                id, ReleaseParser.Text(item, "name", id), ReleaseParser.Text(item, "repo"), ReleaseParser.Text(item, "status"),
                ReleaseParser.Text(developer, "name"),
                measured.ValueKind == JsonValueKind.Object && ReleaseParser.Flag(measured, "devVerified"),
                PlainText(ReleaseParser.Text(about, "body")),
                ReleaseParser.Text(about, "iconUrl", ReleaseParser.Text(measured, "iconUrl")),
                Words(about, measured, "platforms"), Words(about, measured, "gpus"), Numbers(measured), groups));
        }
        string updated = ReleaseParser.Text(measures.RootElement, "updated");
        return new LabSnapshot(DateTimeOffset.TryParse(updated, out DateTimeOffset at) ? at : askedAt, askedAt, list);
    }

    private static LabNumbers Numbers(JsonElement root)
    {
        if (root.ValueKind != JsonValueKind.Object) return LabNumbers.None;
        JsonElement game = Child(root, "gta");
        return new LabNumbers(
            Decimal(Child(root, "lab"), "score"), Decimal(root, "fpsMedian") ?? Decimal(game, "fps"), Decimal(game, "vramGb"),
            Decimal(game, "ramGb"), Decimal(root, "worksShare"), Decimal(root, "crashesPerHour"), (int)ReleaseParser.Number(root, "testers"));
    }

    private static JsonElement Child(JsonElement root, string name) =>
        root.ValueKind == JsonValueKind.Object && root.TryGetProperty(name, out JsonElement child) ? child : default;

    private static double? Decimal(JsonElement root, string name) =>
        Child(root, name) is { ValueKind: JsonValueKind.Number } value && value.TryGetDouble(out double number) ? number : null;

    private static string[] Words(JsonElement first, JsonElement second, string name)
    {
        string[] own = [.. ReleaseParser.Items(first, name).Where(w => w.ValueKind == JsonValueKind.String).Select(w => w.GetString()!)];
        return own.Length > 0 ? own : [.. ReleaseParser.Items(second, name).Where(w => w.ValueKind == JsonValueKind.String).Select(w => w.GetString()!)];
    }

    /// <summary>The first paragraph of a page in Markdown, without its marks.</summary>
    public static string PlainText(string markdown)
    {
        foreach (string raw in markdown.Replace("\r", "").Split("\n\n"))
        {
            string text = System.Text.RegularExpressions.Regex.Replace(raw, @"!\[[^\]]*\]\([^)]*\)|<[^>]*>|[*_`]", "");
            text = System.Text.RegularExpressions.Regex.Replace(text, @"\[([^\]]*)\]\([^)]*\)", "$1");
            text = System.Text.RegularExpressions.Regex.Replace(text, @"\s+", " ").Trim();
            if (text.Length < 20 || text[0] is '#' or '|' or '-' or '>') continue;
            return text.Length <= 280 ? text : text[..277].TrimEnd() + "...";
        }
        return "";
    }
}
