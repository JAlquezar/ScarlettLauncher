using System.Diagnostics;
using System.IO;
using System.Net.Http;
using System.Text;
using System.Text.Json;
using System.Text.RegularExpressions;
using Microsoft.Win32;

namespace ScarlettLauncher.Services;

public enum AmericasMListState { Ok, Offline, BadAnswer }

public sealed record AmericasMList(AmericasMListState State, IReadOnlyList<ServerEndpoint> Servers);

/// <summary>
/// Servers of AmericasM (https://americasm.tech), a separate multiplayer program with a protocol of its own.
/// They are listed and opened in the installed AmericasM: never probed, joined, saved or mixed with Scarlett servers.
/// </summary>
public sealed class AmericasMProvider : IServerProvider
{
    public const string KindName = "americasm";
    public string Kind => KindName;
    public string DisplayName => "AmericasM";

    /// <summary>Nothing is sent to the server: its own directory already says how many players it has.</summary>
    public Task<ServerProbeResult> ProbeAsync(ServerEndpoint server, CancellationToken ct) =>
        Task.FromResult(new ServerProbeResult(server.Id, false, null, "—"));

    public string BuildConnectGuide(ServerEndpoint server) => I18n.T("str.americasm.about");
}

/// <summary>
/// Reads the public list of AmericasM and builds the link that opens one of its servers.
/// Written only against that public list and the format of the link.
/// </summary>
public static partial class AmericasMDirectory
{
    public const string ListUrl = "https://americasm.tech/v1/directory";
    public const string SiteUrl = "https://americasm.tech";
    private const int MaxAnswerBytes = 4 * 1024 * 1024;
    private const int MaxServers = 500;

    private static readonly HttpClient SharedHttp = CreateHttp();

    [GeneratedRegex(@"\Acta:[0-9a-f]{32}\z", RegexOptions.CultureInvariant)]
    private static partial Regex ServerIdPattern();

    private static HttpClient CreateHttp()
    {
        string ver = typeof(AmericasMDirectory).Assembly.GetName().Version?.ToString(3) ?? "0.0.0";
        var http = new HttpClient(new HttpClientHandler { AllowAutoRedirect = false, UseCookies = false })
        {
            Timeout = TimeSpan.FromSeconds(15),
            MaxResponseContentBufferSize = MaxAnswerBytes,
        };
        http.DefaultRequestHeaders.UserAgent.ParseAdd($"ScarlettLauncher/{ver}");
        return http;
    }

    public static async Task<AmericasMList> FetchAsync(CancellationToken ct, HttpClient? http = null)
    {
        try
        {
            using HttpResponseMessage response = await (http ?? SharedHttp).GetAsync(ListUrl, ct);
            if (!response.IsSuccessStatusCode)
                return new AmericasMList(AmericasMListState.BadAnswer, []);
            IReadOnlyList<ServerEndpoint>? servers = Parse(await response.Content.ReadAsByteArrayAsync(ct));
            return servers is null
                ? new AmericasMList(AmericasMListState.BadAnswer, [])
                : new AmericasMList(AmericasMListState.Ok, servers);
        }
        catch (OperationCanceledException) when (ct.IsCancellationRequested) { throw; }
        catch (HttpRequestException ex) when (ex.HttpRequestError == HttpRequestError.ConfigurationLimitExceeded)
        {
            return new AmericasMList(AmericasMListState.BadAnswer, []);
        }
        catch (Exception ex) when (ex is HttpRequestException or OperationCanceledException or IOException)
        {
            Debug.WriteLine($"[scarlett] AmericasM list not reached: {ex.Message}");
            return new AmericasMList(AmericasMListState.Offline, []);
        }
    }

    /// <summary>Fullest servers first. Entries that are not well formed are skipped; null when the answer is not a list.</summary>
    public static IReadOnlyList<ServerEndpoint>? Parse(byte[] utf8Json)
    {
        try
        {
            using JsonDocument doc = JsonDocument.Parse(utf8Json);
            if (doc.RootElement.ValueKind != JsonValueKind.Array)
                return null;

            var servers = new List<ServerEndpoint>();
            var seen = new HashSet<string>(StringComparer.Ordinal);
            foreach (JsonElement entry in doc.RootElement.EnumerateArray())
            {
                if (servers.Count >= MaxServers) break;
                if (entry.ValueKind != JsonValueKind.Object) continue;
                string id = Text(entry, "server_id");
                string name = CleanText(Text(entry, "name"), 80);
                if (!IsServerId(id) || name.Length == 0 || !seen.Add(id)) continue;
                servers.Add(new ServerEndpoint
                {
                    Id = id,
                    Name = name,
                    ProviderKind = AmericasMProvider.KindName,
                    Region = "",
                    Description = CleanText(Text(entry, "description"), 200),
                    Tags = Tags(entry),
                    PlayersOnline = Count(entry, "players"),
                    MaxPlayers = Count(entry, "max_players"),
                    WhitelistEnabled = entry.TryGetProperty("whitelisted", out JsonElement w) && w.ValueKind == JsonValueKind.True,
                });
            }
            return servers.OrderByDescending(s => s.PlayersOnline).ToList();
        }
        catch (Exception ex) when (ex is JsonException or InvalidOperationException)
        {
            return null;
        }
    }

    public static bool IsServerId(string? id) => id is not null && ServerIdPattern().IsMatch(id);

    /// <summary>Null when the id does not have the exact form: nothing else ever goes into the link.</summary>
    public static string? BuildLink(string? id) => IsServerId(id) ? $"americasm://connect/{id}" : null;

    /// <summary>Whoever runs a server writes its texts: one short line, without control or direction characters.</summary>
    public static string CleanText(string text, int maxLetters)
    {
        var line = new StringBuilder();
        int letters = 0;
        bool gap = false;
        foreach (Rune rune in text.EnumerateRunes())
        {
            if (Rune.IsWhiteSpace(rune) || Rune.IsControl(rune)) { gap = line.Length > 0; continue; }
            if (Rune.GetUnicodeCategory(rune) == System.Globalization.UnicodeCategory.Format || rune == Rune.ReplacementChar) continue;
            if (letters + (gap ? 1 : 0) >= maxLetters) return line.Append('…').ToString();
            if (gap) { line.Append(' '); letters++; gap = false; }
            line.Append(rune.ToString());
            letters++;
        }
        return line.ToString();
    }

    /// <summary>Installed when Windows has a program for its links and that program is still there.</summary>
    public static bool IsInstalled()
    {
        try
        {
            using RegistryKey? key = Registry.ClassesRoot.OpenSubKey(@"americasm\shell\open\command");
            return ProgramOf(key?.GetValue(null) as string) is { } program && File.Exists(program);
        }
        catch (Exception ex) when (ex is System.Security.SecurityException or UnauthorizedAccessException or IOException)
        {
            return false;
        }
    }

    public static string? ProgramOf(string? command)
    {
        string trimmed = command?.Trim() ?? "";
        string program = trimmed.StartsWith('"')
            ? trimmed[1..].Split('"')[0]
            : trimmed.Split(' ', 2)[0];
        return program.Length == 0 ? null : program;
    }

    private static string Text(JsonElement entry, string name) =>
        entry.TryGetProperty(name, out JsonElement value) ? Text(value) : "";

    /// <summary>Half of a surrogate pair is valid JSON but no text: it must not cost the player the whole list.</summary>
    private static string Text(JsonElement value)
    {
        try { return value.ValueKind == JsonValueKind.String ? value.GetString() ?? "" : ""; }
        catch (InvalidOperationException) { return ""; }
    }

    private static int Count(JsonElement entry, string name) =>
        entry.TryGetProperty(name, out JsonElement value) && value.ValueKind == JsonValueKind.Number
        && value.TryGetInt32(out int number) && number is >= 0 and <= 100_000 ? number : 0;

    private static string[] Tags(JsonElement entry) =>
        !entry.TryGetProperty("tags", out JsonElement tags) || tags.ValueKind != JsonValueKind.Array
            ? []
            : tags.EnumerateArray()
                .Select(t => CleanText(Text(t), 24))
                .Where(t => t.Length > 0)
                .Take(4)
                .ToArray();
}
