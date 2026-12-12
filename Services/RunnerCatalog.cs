using System.Diagnostics;
using System.IO;
using System.Text.Json;
using System.Text.Json.Serialization;
using System.Text.RegularExpressions;

namespace ScarlettLauncher.Services;

public sealed class RunnerProfile
{
    public string Id { get; set; } = "";
    public string Name { get; set; } = "";
    public string Description { get; set; } = "";
    public string GpuTag { get; set; } = "NVIDIA / AMD";
    public string RepoOwner { get; set; } = "";
    public string RepoName { get; set; } = "";
    public string TagFilter { get; set; } = "";
    public bool IncludePrereleases { get; set; }
    public string FullAssetPattern { get; set; } = "";
    public string UpdateAssetPattern { get; set; } = "";
    public string Subfolder { get; set; } = "";
    public string ExeRelativePath { get; set; } = "";
    public string LaunchKind { get; set; } = "generic";
    public string ExtraArgsTemplate { get; set; } = "";
    public List<string> PreserveDirs { get; set; } = new() { "data", "mods", "cache" };
    public bool SupportsHeadlessPrecompile { get; set; }
    public bool IsCustom { get; set; }

    [JsonIgnore]
    public bool IsLarpCompatible => string.Equals(LaunchKind, "larp", StringComparison.OrdinalIgnoreCase);

    [JsonIgnore]
    public bool HasGitHubRepo => !string.IsNullOrWhiteSpace(RepoOwner) && !string.IsNullOrWhiteSpace(RepoName);

    [JsonIgnore]
    public string RepoSlug => HasGitHubRepo ? $"{RepoOwner}/{RepoName}" : "";

    [JsonIgnore]
    public string RepoUrl => HasGitHubRepo ? $"https://github.com/{RepoOwner}/{RepoName}" : "";
}

internal sealed class RunnerCatalogDocument
{
    public int SchemaVersion { get; set; } = 1;
    public List<RunnerProfile> Runners { get; set; } = new();
}

/// <summary>
/// Loads the curated multi-port catalog (<c>catalog/runners.json</c>, remote or local fallback)
/// and merges user-added custom runners.
/// </summary>
public static class RunnerCatalog
{
    public const string CatalogUrl =
        "https://raw.githubusercontent.com/JAlquezar/ScarlettLauncher/main/catalog/runners.json";

    private static readonly JsonSerializerOptions JsonOptions = new()
    {
        PropertyNameCaseInsensitive = true,
        ReadCommentHandling = JsonCommentHandling.Skip,
        AllowTrailingCommas = true,
    };

    public static IReadOnlyList<RunnerProfile> BuiltInRunners() =>
    [
        new RunnerProfile
        {
            Id = "larpcity-nvidia",
            Name = "LarpCity (NVIDIA)",
            Description = "Capa de compatibilidad oficial LarpCity optimizada para GPUs NVIDIA RTX (DXR + DLSS).",
            GpuTag = "NVIDIA",
            RepoOwner = "larpcity",
            RepoName = "larp",
            FullAssetPattern = "FULL",
            UpdateAssetPattern = "UPDATE",
            Subfolder = "Larp",
            ExeRelativePath = @"bin\larp.exe",
            LaunchKind = "larp",
        },
        new RunnerProfile
        {
            Id = "larpcity-amd",
            Name = "LarpCity (AMD Radeon)",
            Description = "Builds oficiales [Test] de LarpCity con mitigaciones para compilador amdxc64 y RDNA.",
            GpuTag = "AMD",
            RepoOwner = "larpcity",
            RepoName = "larp",
            TagFilter = "-amd",
            IncludePrereleases = true,
            FullAssetPattern = "FULL",
            UpdateAssetPattern = "UPDATE",
            Subfolder = "Larp-AMD",
            ExeRelativePath = @"bin\larp.exe",
            LaunchKind = "larp",
        },
        new RunnerProfile
        {
            Id = "vodka-nvidia",
            Name = "VODKA (NVIDIA RTX)",
            Description = "Fork standalone Windows x64 de larp (por skuza) optimizado para NVIDIA RTX, DLSS FG/Streamline y estabilidad VRAM. Instalación 100% aislada.",
            GpuTag = "NVIDIA",
            RepoOwner = "skuza-oss",
            RepoName = "vodka",
            FullAssetPattern = "win64",
            Subfolder = "Vodka",
            ExeRelativePath = "vodka.exe",
            LaunchKind = "larp",
            SupportsHeadlessPrecompile = true,
            PreserveDirs = new()
            {
                "data", "data-online", "mods", "cache",
                "D3D12", "dlss", "fsr", "streamline", "mfg", "xess", "dlss-int8", "ultrawide",
            },
        },
        new RunnerProfile
        {
            Id = "sixmoon-nvidia",
            Name = "SixMoon (NVIDIA)",
            Description = "Port comunitario para NVIDIA con descarga de D3D12/DLSS y soporte rápido de parches.",
            GpuTag = "NVIDIA",
            RepoOwner = "srmooon",
            RepoName = "sixmoon",
            FullAssetPattern = "windows",
            Subfolder = "SixMoon",
            LaunchKind = "larp",
            PreserveDirs = new() { "data", "data-online", "mods", "cache", "D3D12", "dlss", "fsr" },
        },
        new RunnerProfile
        {
            Id = "larp-iceboerg",
            Name = "Larp-AMD (iceboerg)",
            Description = "Fork optimizado de larp para GPUs AMD Radeon RX 6000 / 7000 / 9000 (iceboerg00/larp-amd).",
            GpuTag = "AMD",
            RepoOwner = "iceboerg00",
            RepoName = "larp-amd",
            FullAssetPattern = "larp-amd",
            Subfolder = "Larp-Iceboerg",
            LaunchKind = "larp",
            PreserveDirs = new() { "data", "data-online", "mods", "cache" },
        },
        new RunnerProfile
        {
            Id = "scarlett-layer",
            Name = "Scarlett Layer",
            Description = "Capa de compatibilidad comunitaria en desarrollo activo (seguimiento en PortWatch VI).",
            GpuTag = "NVIDIA / AMD",
            RepoOwner = "jadeowaowa",
            RepoName = "scarlett-layer",
            IncludePrereleases = true,
            FullAssetPattern = "win64",
            Subfolder = "ScarlettLayer",
            LaunchKind = "generic",
            ExtraArgsTemplate = "\"{game_exe}\"",
        },
        new RunnerProfile
        {
            Id = "xvalkyrie",
            Name = "XValkyrie",
            Description = "Runtime experimental portable para Windows x64 (seguimiento en PortWatch VI).",
            GpuTag = "NVIDIA / AMD",
            RepoOwner = "sammwyy",
            RepoName = "xvalkyrie",
            IncludePrereleases = true,
            FullAssetPattern = "Win-x86_64",
            Subfolder = "XValkyrie",
            LaunchKind = "generic",
            ExtraArgsTemplate = "\"{game_exe}\"",
        },
    ];

    public static IReadOnlyList<RunnerProfile> LoadLocalOrBuiltIn()
    {
        try
        {
            string localPath = Path.Combine(AppContext.BaseDirectory, "catalog", "runners.json");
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
        if (!string.IsNullOrWhiteSpace(backendUrl))
        {
            try
            {
                string apiUrl = backendUrl.Trim().TrimEnd('/') + "/api/catalog/runners";
                string json = await GitHubReleases.DownloadTextAsync(apiUrl, ct);
                var parsed = ParseCatalogJson(json);
                if (parsed.Count > 0)
                    return MergeWithBuiltIn(parsed);
            }
            catch (OperationCanceledException) { throw; }
            catch (Exception ex)
            {
                Debug.WriteLine($"[scarlett] backend runner catalog fallback: {ex.Message}");
            }
        }

        try
        {
            string json = await GitHubReleases.DownloadTextAsync(CatalogUrl, ct);
            var parsed = ParseCatalogJson(json);
            if (parsed.Count > 0)
                return MergeWithBuiltIn(parsed);
        }
        catch (OperationCanceledException)
        {
            throw;
        }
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
        var builtInById = builtIns.ToDictionary(b => b.Id, StringComparer.OrdinalIgnoreCase);

        foreach (RunnerProfile item in primary)
        {
            if (!string.IsNullOrWhiteSpace(item.Id) && seen.Add(item.Id))
            {
                if (builtInById.TryGetValue(item.Id, out RunnerProfile? builtIn) && builtIn.SupportsHeadlessPrecompile)
                    item.SupportsHeadlessPrecompile = true;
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

    public static IReadOnlyList<RunnerProfile> ParseCatalogJson(string json)
    {
        var doc = JsonSerializer.Deserialize<RunnerCatalogDocument>(json, JsonOptions);
        if (doc?.Runners is { Count: > 0 })
            return doc.Runners.Where(r => !string.IsNullOrWhiteSpace(r.Id)).ToList();

        return Array.Empty<RunnerProfile>();
    }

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

        if (match is not null)
            return match;

        string fallbackId = string.Equals(config.Channel, "amd", StringComparison.OrdinalIgnoreCase)
            ? "larpcity-amd"
            : "larpcity-nvidia";

        return all.FirstOrDefault(r => r.Id == fallbackId) ?? all.FirstOrDefault() ?? BuiltInRunners()[0];
    }

    public static RunnerProfile CreateCustomFromGitHub(string name, string owner, string repo)
    {
        string cleanName = string.IsNullOrWhiteSpace(name) ? repo : name.Trim();
        string slug = Regex.Replace($"{owner}-{repo}".ToLowerInvariant(), @"[^a-z0-9\-]+", "-").Trim('-');
        string folder = Regex.Replace(cleanName, @"[^a-zA-Z0-9_\-]+", "");
        if (string.IsNullOrWhiteSpace(folder))
            folder = "CustomRunner";

        return new RunnerProfile
        {
            Id = $"custom-{slug}",
            Name = cleanName,
            Description = $"Port personalizado añadido desde GitHub ({owner}/{repo}).",
            GpuTag = "Personalizado",
            RepoOwner = owner.Trim(),
            RepoName = repo.Trim(),
            IncludePrereleases = true,
            Subfolder = folder,
            LaunchKind = "generic",
            ExtraArgsTemplate = "\"{game_exe}\"",
            IsCustom = true,
        };
    }
}
