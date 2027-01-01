using System.Globalization;
using System.IO;
using System.Net.Http;
using System.Text.Json;

namespace ScarlettLauncher.Services;

/// <summary>One of the news of the hub, with its texts by language: en, es and pt.</summary>
public sealed record NewsItem(string Id, string Date, Dictionary<string, string>? Title, Dictionary<string, string>? Text, string? Url)
{
    /// <summary>As it is read in a language. In English when it is not in that one, and null when it says nothing.</summary>
    public NewsLine? In(string language)
    {
        string title = Of(Title, language, HubNews.MaxTitle);
        return title.Length == 0 ? null : new NewsLine(Id ?? "", HubNews.IsDate(Date) ? Date : "", title, Of(Text, language, HubNews.MaxText), HubNews.IsSafe(Url) ? Url! : "");
    }

    private static string Of(Dictionary<string, string>? said, string language, int most)
    {
        string text = (said?.GetValueOrDefault(language) ?? said?.GetValueOrDefault("en") ?? "").Trim();
        return text.Length > most ? text[..most] : text;
    }
}

public sealed record NewsLine(string Id, string Date, string Title, string Text, string Url);

/// <summary>What the people of Scarlett tell, from the hub. An old hub does not have it, and then nothing is shown.</summary>
public static class HubNews
{
    public const int Most = 5, MaxTitle = 120, MaxText = 500;
    private const int MaxBytes = 64 << 10;
    /// <summary>They change once a day at most, so they are not asked for with each look at the list.</summary>
    public static readonly TimeSpan IsOld = TimeSpan.FromMinutes(10);

    private static readonly HttpClient Http = new() { Timeout = TimeSpan.FromSeconds(6), MaxResponseContentBufferSize = MaxBytes };
    private static readonly JsonSerializerOptions Options = new(JsonSerializerDefaults.Web);
    private sealed record Answer(string? Notice, List<NewsItem?>? News);

    /// <returns>Null when the hub did not answer with them: the ones of before stay.</returns>
    public static async Task<List<NewsItem>?> FetchAsync(string hub, CancellationToken ct)
    {
        string address = ScarlettServerClient.NormalizeBaseUrl(hub, 27050);
        if (address.Length == 0) return null;
        try
        {
            using HttpResponseMessage res = await Http.GetAsync($"{address}/api/news", ct);
            return res.IsSuccessStatusCode ? Parse(await res.Content.ReadAsStringAsync(ct)) : null;
        }
        catch (OperationCanceledException) when (ct.IsCancellationRequested) { throw; }
        catch (Exception ex) when (ex is HttpRequestException or OperationCanceledException or JsonException or IOException) { return null; }
    }

    /// <summary>The notice that the hub has written by hand goes first, because it is of today.</summary>
    public static List<NewsItem> Parse(string json)
    {
        Answer? answer = JsonSerializer.Deserialize<Answer>(json, Options);
        var all = (answer?.News ?? []).OfType<NewsItem>().Where(n => n.In("en") is not null).Take(Most).ToList();
        if (answer?.Notice?.Trim() is { Length: > 0 } notice) all.Insert(0, new NewsItem("notice", "", new() { ["en"] = notice }, null, null));
        return [.. all.Take(Most)];
    }

    public static List<NewsLine> In(IEnumerable<NewsItem> news, string language) => [.. news.Select(n => n.In(language)).OfType<NewsLine>()];

    public static bool IsDate(string? date) => DateOnly.TryParseExact(date, "yyyy-MM-dd", CultureInfo.InvariantCulture, DateTimeStyles.None, out _);
    public static bool IsSafe(string? url) => Uri.TryCreate(url, UriKind.Absolute, out Uri? there) && there.Scheme == Uri.UriSchemeHttps;
}
