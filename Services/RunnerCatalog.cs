using System.Diagnostics;
using System.IO;
using System.Text.Json;
using System.Text.Json.Nodes;
using System.Text.RegularExpressions;

namespace ScarlettLauncher.Services;

internal sealed class RunnerCatalogDocument
{
    public int SchemaVersion { get; set; } = 1;
    public List<RunnerProfile> Runners { get; set; } = new();
}

/// <summary>
/// Loads the curated multi-port catalog (<c>catalog/ports.json</c>, remote or local fallback)
/// and merges user-added custom runners.
/// </summary>
public static class RunnerCatalog
{
    public const string CatalogUrl =
        "https://raw.githubusercontent.com/JAlquezar/ScarlettLauncher/main/catalog/ports.json";

    private static readonly JsonSerializerOptions JsonOptions = new()
    {
        PropertyNameCaseInsensitive = true,
        ReadCommentHandling = JsonCommentHandling.Skip,
        AllowTrailingCommas = true,
    };

    /// <summary>Everything this version knows: what is offered first, and then what only stays for who has it.</summary>
    public static IReadOnlyList<RunnerProfile> BuiltInRunners() => [.. PortDefinitions.Current(), .. PortDefinitions.Retired(), .. PortDefinitions.FoundOnly()];

    /// <summary>What to show: a retired port only appears while it is installed.</summary>
    public static IReadOnlyList<RunnerProfile> Visible(IEnumerable<RunnerProfile> all, AppConfig config) =>
        [.. all.Where(r => !r.Retired || LarpInstaller.IsInstalled(r, config))];

    public static IReadOnlyList<RunnerProfile> LoadLocalOrBuiltIn()
    {
        try
        {
            string localPath = Path.Combine(AppContext.BaseDirectory, "catalog", "ports.json");
            if (File.Exists(localPath))
            {
                var parsed = ParseCatalogJson(File.ReadAllText(localPath));
                if (parsed.Count > 0)
                    return MergeWithBuiltIn(parsed);
            }
        }
        catch (Exception ex)
        {
            Debug.WriteLine($"[scarlett] local catalog read failed: {ex.Message}");
        }

        return BuiltInRunners();
    }

    public static async Task<IReadOnlyList<RunnerProfile>> FetchRemoteCatalogAsync(
        CancellationToken ct,
        string? backendUrl = null)
    {
        IReadOnlyList<RunnerProfile> list = await FetchPublishedAsync(ct);
        if (string.IsNullOrWhiteSpace(backendUrl)) return list;
        try
        {
            // The hub adds ports. It does not change the ones known here: its copy can be older than this launcher.
            string json = await GitHubReleases.DownloadTextAsync(backendUrl.Trim().TrimEnd('/') + "/api/catalog/runners", ct);
            var known = list.Select(r => r.Id).ToHashSet(StringComparer.OrdinalIgnoreCase);
            return [.. list, .. ParseCatalogJson(json).Where(r => known.Add(r.Id))];
        }
        catch (OperationCanceledException) { throw; }
        catch (Exception ex)
        {
            Debug.WriteLine($"[scarlett] backend runner catalog skipped: {ex.Message}");
            return list;
        }
    }

    private static async Task<IReadOnlyList<RunnerProfile>> FetchPublishedAsync(CancellationToken ct)
    {
        try
        {
            var parsed = ParseCatalogJson(await GitHubReleases.DownloadTextAsync(CatalogUrl, ct));
            if (parsed.Count > 0) return MergeWithBuiltIn(parsed);
        }
        catch (OperationCanceledException) { throw; }
        catch (Exception ex)
        {
            Debug.WriteLine($"[scarlett] remote catalog fetch fallback: {ex.Message}");
        }
        return LoadLocalOrBuiltIn();
    }

    /// <summary>
    /// Ensures newly added built-in ports (such as VODKA) remain available even if a remote
    /// catalog JSON has not yet been synced.
    /// </summary>
    public static IReadOnlyList<RunnerProfile> MergeWithBuiltIn(IReadOnlyList<RunnerProfile> primary)
    {
        var list = new List<RunnerProfile>(primary.Count + 2);
        var seen = new HashSet<string>(StringComparer.OrdinalIgnoreCase);

        var builtIns = BuiltInRunners();
        foreach (RunnerProfile item in primary)
        {
            if (!string.IsNullOrWhiteSpace(item.Id) && seen.Add(item.Id))
            {
                list.Add(item);
            }
        }

        foreach (RunnerProfile builtIn in builtIns)
        {
            if (seen.Add(builtIn.Id))
                list.Add(builtIn);
        }

        return list;
    }

    /// <summary>The text of <c>catalog/ports.json</c>: only what a port has different from an empty one.</summary>
    public static string ToJson(IReadOnlyList<RunnerProfile> ports)
    {
        JsonObject empty = JsonSerializer.SerializeToNode(new RunnerProfile(), JsonOptions)!.AsObject();
        var list = new JsonArray();
        foreach (RunnerProfile port in ports)
        {
            JsonObject full = JsonSerializer.SerializeToNode(port, JsonOptions)!.AsObject();
            foreach (string name in full.Where(p => JsonNode.DeepEquals(p.Value, empty[p.Key])).Select(p => p.Key).ToList()) full.Remove(name);
            list.Add(full);
        }
        return new JsonObject { ["schemaVersion"] = 2, ["runners"] = list }.ToJsonString(new JsonSerializerOptions
        {
            WriteIndented = true, Encoder = System.Text.Encodings.Web.JavaScriptEncoder.UnsafeRelaxedJsonEscaping,
        }).Replace("\r\n", "\n") + "\n";
    }

    public static IReadOnlyList<RunnerProfile> ParseCatalogJson(string json)
    {
        var doc = JsonSerializer.Deserialize<RunnerCatalogDocument>(json, JsonOptions);
        if (doc?.Runners is { Count: > 0 })
            return doc.Runners.Where(r => r is not null && !string.IsNullOrWhiteSpace(r.Id)
                && StaysInside(r.Subfolder) && StaysInside(r.ExeRelativePath) && StaysInside(r.LauncherRelativePath) && StaysInside(r.LocalFolder)).ToList();

        return Array.Empty<RunnerProfile>();
    }

    /// <summary>A catalog comes from outside: none of its paths may lead out of the folder of the ports.</summary>
    private static bool StaysInside(string? relative) =>
        relative is not null && !Path.IsPathRooted(relative) && !relative.Split('/', '\\').Contains("..") && !relative.Contains(':');

    public static IReadOnlyList<RunnerProfile> MergeWithCustom(
        IReadOnlyList<RunnerProfile> catalog,
        IReadOnlyList<RunnerProfile> custom)
    {
        var list = new List<RunnerProfile>(catalog.Count + custom.Count);
        var seen = new HashSet<string>(StringComparer.OrdinalIgnoreCase);

        foreach (RunnerProfile item in catalog)
        {
            if (seen.Add(item.Id))
                list.Add(item);
        }

        foreach (RunnerProfile item in custom)
        {
            item.IsCustom = true;
            if (!string.IsNullOrWhiteSpace(item.Id) && seen.Add(item.Id))
                list.Add(item);
        }

        return list;
    }

    public static RunnerProfile ResolveActive(AppConfig config, IReadOnlyList<RunnerProfile> all)
    {
        RunnerProfile? match = all.FirstOrDefault(r =>
            string.Equals(r.Id, config.ActiveRunnerId, StringComparison.OrdinalIgnoreCase));
        if (match is not null && (!match.Retired || LarpInstaller.IsInstalled(match, config)))
            return match;

        return all.FirstOrDefault(r => !r.Retired && LarpInstaller.IsInstalled(r, config))
            ?? all.FirstOrDefault(r => r.Id == DefaultRunnerId)
            ?? all.FirstOrDefault()
            ?? BuiltInRunners()[0];
    }

    /// <summary>The first port of a new PC: it runs on both makers and has the folders ScarlettNet was made with.</summary>
    public const string DefaultRunnerId = "vodka-continued";

    /// <summary>A port the player adds by its repository. How to start it is found out once it is installed.</summary>
    public static RunnerProfile CreateCustom(string name, RepoSource source, string portWatchId = "", string gpuTag = "")
    {
        string cleanName = string.IsNullOrWhiteSpace(name) ? source.Name : name.Trim();
        string slug = Regex.Replace(source.Kind == RepoHostKind.GitHub ? $"{source.Owner}-{source.Name}" : source.Key,
            @"[^a-zA-Z0-9\-]+", "-").Trim('-').ToLowerInvariant();
        string folder = Regex.Replace(cleanName, @"[^a-zA-Z0-9_\-]+", "");
        return new RunnerProfile
        {
            Id = $"custom-{(slug.Length > 60 ? slug[..60] : slug)}",
            PortWatchId = portWatchId,
            Name = cleanName,
            Description = source.ToString(),
            GpuTag = string.IsNullOrWhiteSpace(gpuTag) ? "NVIDIA / AMD" : gpuTag,
            Source = source.ToString(),
            IncludePrereleases = true,
            Subfolder = folder.Length == 0 ? "CustomRunner"
                : BuiltInRunners().Any(r => r.Subfolder.Equals(folder, StringComparison.OrdinalIgnoreCase)) ? $"{folder}-custom" : folder,
            LaunchKind = "launcher",
            IsCustom = true,
        };
    }
}
