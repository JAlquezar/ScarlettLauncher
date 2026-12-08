using System.Diagnostics;
using System.IO;
using System.Text.Json;

namespace ScarlettLauncher.Services;

public sealed class InstalledModRecord
{
    public string Id { get; set; } = "";
    public string Name { get; set; } = "";
    public string Version { get; set; } = "local";
    public string Category { get; set; } = "Mod";
    public string Source { get; set; } = "local";
    public string RepoOwner { get; set; } = "";
    public string RepoName { get; set; } = "";
    public string InstallTarget { get; set; } = "mods-dir";
    public string HotkeyHint { get; set; } = "";
    public bool Enabled { get; set; } = true;
    public DateTimeOffset InstalledAtUtc { get; set; } = DateTimeOffset.UtcNow;
    public List<string> Files { get; set; } = new();
}

internal sealed class ModManifestDocument
{
    public int SchemaVersion { get; set; } = 1;
    public List<InstalledModRecord> Mods { get; set; } = new();
}

/// <summary>
/// Persists tracked mod records under <c>.scarlett-mods\manifest.json</c> and discovers loose
/// mods placed manually inside <c>mods\</c> or <c>scripts\</c>.
/// </summary>
internal static class ModManifestStore
{
    private static readonly JsonSerializerOptions JsonOptions = new() { WriteIndented = true };

    public static string MetaDir(string runnerRoot) => Path.Combine(runnerRoot, ".scarlett-mods");
    public static string ManifestPath(string runnerRoot) => Path.Combine(MetaDir(runnerRoot), "manifest.json");
    public static string DisabledDir(string runnerRoot, string modId) => Path.Combine(MetaDir(runnerRoot), "disabled", modId);

    public static ModManifestDocument Load(string runnerRoot)
    {
        string path = ManifestPath(runnerRoot);
        if (!File.Exists(path))
            return new ModManifestDocument();

        try
        {
            return JsonSerializer.Deserialize<ModManifestDocument>(File.ReadAllText(path)) ?? new ModManifestDocument();
        }
        catch
        {
            return new ModManifestDocument();
        }
    }

    public static void Save(string runnerRoot, ModManifestDocument doc)
    {
        Directory.CreateDirectory(MetaDir(runnerRoot));
        File.WriteAllText(ManifestPath(runnerRoot), JsonSerializer.Serialize(doc, JsonOptions));
    }

    public static void Upsert(string runnerRoot, InstalledModRecord record)
    {
        ModManifestDocument doc = Load(runnerRoot);
        doc.Mods.RemoveAll(m => m.Id.Equals(record.Id, StringComparison.OrdinalIgnoreCase));
        doc.Mods.Add(record);
        Save(runnerRoot, doc);
    }

    public static void ScanLooseMods(
        string folder,
        string runnerRoot,
        HashSet<string> tracked,
        List<InstalledModRecord> target,
        string[] extensions,
        string installTarget,
        string category)
    {
        if (!Directory.Exists(folder))
            return;

        try
        {
            foreach (string file in Directory.EnumerateFiles(folder, "*", SearchOption.TopDirectoryOnly))
            {
                string ext = Path.GetExtension(file);
                if (!extensions.Contains(ext, StringComparer.OrdinalIgnoreCase))
                    continue;

                string rel = Path.GetRelativePath(runnerRoot, file);
                if (tracked.Contains(rel.Replace('/', '\\')))
                    continue;

                target.Add(new InstalledModRecord
                {
                    Id = "discovered-" + Path.GetFileName(file).ToLowerInvariant(),
                    Name = Path.GetFileNameWithoutExtension(file),
                    Version = "detectado",
                    Category = category,
                    Source = "discovered",
                    InstallTarget = installTarget,
                    Enabled = true,
                    Files = [rel],
                });
            }
        }
        catch (Exception ex)
        {
            Debug.WriteLine($"[scarlett] loose mod scan failed ({folder}): {ex.Message}");
        }
    }
}
