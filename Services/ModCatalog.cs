using System.Diagnostics;
using System.IO;
using System.Text.Json;
using System.Text.Json.Serialization;

namespace ScarlettLauncher.Services;

public sealed class ModCatalogEntry
{
    public string Id { get; set; } = "";
    public string Name { get; set; } = "";
    public string Author { get; set; } = "";
    public string Category { get; set; } = "Mod";
    public string Description { get; set; } = "";
    public string RepoOwner { get; set; } = "";
    public string RepoName { get; set; } = "";
    public string AssetPattern { get; set; } = "";
    public bool IncludePrereleases { get; set; }
    public string InstallTarget { get; set; } = "mods-dir";
    public string HotkeyHint { get; set; } = "";
    public List<string> PreservePaths { get; set; } = new();
    public List<string> ExcludePatterns { get; set; } = new();
    public Dictionary<string, string> FileRenames { get; set; } = new(StringComparer.OrdinalIgnoreCase);

    [JsonIgnore]
    public bool HasGitHubRepo => !string.IsNullOrWhiteSpace(RepoOwner) && !string.IsNullOrWhiteSpace(RepoName);

    [JsonIgnore]
    public string RepoSlug => HasGitHubRepo ? $"{RepoOwner}/{RepoName}" : "";

    [JsonIgnore]
    public string RepoUrl => HasGitHubRepo ? $"https://github.com/{RepoOwner}/{RepoName}" : "";
}

internal sealed class ModCatalogDocument
{
    public int SchemaVersion { get; set; } = 1;
    public List<ModCatalogEntry> Mods { get; set; } = new();
}

/// <summary>
/// Loads the curated mod catalog (<c>catalog/mods.json</c>, remote or local/built-in fallback).
/// </summary>
public static class ModCatalog
{
    public const string CatalogUrl =
        "https://raw.githubusercontent.com/JAlquezar/ScarlettLauncher/main/catalog/mods.json";

    private static readonly JsonSerializerOptions JsonOptions = new()
    {
        PropertyNameCaseInsensitive = true,
        ReadCommentHandling = JsonCommentHandling.Skip,
        AllowTrailingCommas = true,
    };

    public static IReadOnlyList<ModCatalogEntry> BuiltInMods() =>
    [
        new ModCatalogEntry
        {
            Id = "vise",
            Name = "VISE — VI Script Extender",
            Author = "letilav0",
            Category = "Framework",
            Description = "Cargador de mods .asi (C++) y scripts Luau con hot-reload, menú integrado y soporte ratón/teclado (MIT).",
            RepoOwner = "letilav0",
            RepoName = "VISE",
            AssetPattern = "VISE-Runner-Bundle",
            InstallTarget = "runner-bin",
            HotkeyHint = "F4 / Insert",
            PreservePaths = ["vise.ini", "plugins", "scripts"],
            ExcludePatterns = ["Install-VISE.cmd", "Uninstall-VISE.cmd"],
        },
        new ModCatalogEntry
        {
            Id = "menyoo-dx12",
            Name = "Menyoo DX12 (Trainer & Co-Op)",
            Author = "joeplenty",
            Category = "Trainer / Co-Op",
            Description = "Menú trainer DX12 4K, spawner, personalización de vehículos y modo multijugador Co-Op P2P con salas y relay.",
            RepoOwner = "joeplenty",
            RepoName = "menyoo-dx12",
            AssetPattern = "Windows-x64",
            InstallTarget = "mods-dir",
            HotkeyHint = "F7 / RB + D-Pad Abajo",
            PreservePaths = ["menyooStuff/menyooConfig.ini"],
            ExcludePatterns = ["Install-Menyoo.cmd", "Uninstall-Menyoo.cmd"],
            FileRenames = new(StringComparer.OrdinalIgnoreCase) { ["dxgi.dll"] = "MenyooDX12.dll" },
        },
    ];

    public static IReadOnlyList<ModCatalogEntry> LoadLocalOrBuiltIn()
    {
        try
        {
            string localPath = Path.Combine(AppContext.BaseDirectory, "catalog", "mods.json");
            if (File.Exists(localPath))
            {
                var parsed = ParseCatalogJson(File.ReadAllText(localPath));
                if (parsed.Count > 0)
                    return parsed;
            }
        }
        catch (Exception ex)
        {
            Debug.WriteLine($"[scarlett] local mod catalog read failed: {ex.Message}");
        }

        return BuiltInMods();
    }

    public static async Task<IReadOnlyList<ModCatalogEntry>> FetchRemoteCatalogAsync(
        CancellationToken ct,
        string? backendUrl = null)
    {
        if (!string.IsNullOrWhiteSpace(backendUrl))
        {
            try
            {
                string apiUrl = backendUrl.Trim().TrimEnd('/') + "/api/catalog/mods";
                string json = await GitHubReleases.DownloadTextAsync(apiUrl, ct);
                var parsed = ParseCatalogJson(json);
                if (parsed.Count > 0)
                    return parsed;
            }
            catch (OperationCanceledException) { throw; }
            catch (Exception ex)
            {
                Debug.WriteLine($"[scarlett] backend mod catalog fallback: {ex.Message}");
            }
        }

        try
        {
            string json = await GitHubReleases.DownloadTextAsync(CatalogUrl, ct);
            var parsed = ParseCatalogJson(json);
            if (parsed.Count > 0)
                return parsed;
        }
        catch (OperationCanceledException)
        {
            throw;
        }
        catch (Exception ex)
        {
            Debug.WriteLine($"[scarlett] remote mod catalog fetch fallback: {ex.Message}");
        }

        return LoadLocalOrBuiltIn();
    }

    public static IReadOnlyList<ModCatalogEntry> ParseCatalogJson(string json)
    {
        var doc = JsonSerializer.Deserialize<ModCatalogDocument>(json, JsonOptions);
        if (doc?.Mods is { Count: > 0 })
            return doc.Mods.Where(m => !string.IsNullOrWhiteSpace(m.Id)).ToList();

        return Array.Empty<ModCatalogEntry>();
    }
}
