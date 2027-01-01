using System.IO;
using System.Text.Json;
using System.Text.RegularExpressions;

namespace ScarlettLauncher.Services;

public sealed record DetectedExternalSource(
    string Label,
    string FolderPath,
    string SuggestedTargetPortId,
    string Hint);

public sealed record PortImportInspection(
    string SourceFolder,
    string? CompanionBinDir,
    string? CacheDir,
    string? DataDir,
    string? ModsDir,
    string? ShaderReplaceDir,
    string SuggestedTargetPortId,
    string DetectedKindLabel,
    bool HasBinaries,
    bool HasRuntimes,
    int CacheFileCount,
    long CacheBytes,
    int ShaderFileCount,
    int PipelineFileCount,
    bool HasSaves,
    int ModCount,
    string? DetectedVersionTag);

public sealed record PortImportOptions(
    PortImportInspection Source,
    RunnerProfile TargetProfile,
    bool IncludeBinaries,
    bool IncludeRuntimes,
    bool IncludeCache,
    bool IncludeSaves,
    bool IncludeMods,
    bool MoveInsteadOfCopy);

public sealed record PortImportProgress(
    int FilesProcessed,
    int TotalFiles,
    long BytesProcessed,
    string CurrentStep);

public sealed record PortImportResult(
    int FilesTransferred,
    long BytesTransferred,
    string TargetRootDir,
    string? SafetyBackupZip);

/// <summary>
/// Discovers external port installations (such as VODKA's split Roaming/Local folders, LarpCity,
/// Victory, or AmericasLauncher) and cleanly copies or moves binaries, runtimes, precompiled
/// shader/pipeline caches, saves, and mods into ScarlettLauncher's isolated port structure.
/// </summary>
public static partial class PortImportService
{
    private static readonly string[] RuntimeFolders =
        ["D3D12", "dlss", "dlss-int8", "fsr", "streamline", "mfg", "xess", "ultrawide"];

    private static readonly string[] TopBinaryExtras =
        ["shader-replace", "scripts", "licenses", "bin"];

    private static readonly string[] IgnoredRootFiles =
        ["Uninstall.exe", "launcher-config.json", "vodka-launcher.exe", "installed-runner.json"];

    /// <summary>What the player chooses to bring or not on its own.</summary>
    private static readonly string[] PlayerFolders =
        ["cache", "data", "data-online", "mods", "saves"];

    private static readonly string[] IgnoredSubdirs =
        ["webview", "EBWebView", "logs"];

    public static IReadOnlyList<DetectedExternalSource> DiscoverKnownExternalPorts(AppConfig? config = null)
    {
        string roaming = Environment.GetFolderPath(Environment.SpecialFolder.ApplicationData);
        string local = Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData);
        var list = new List<DetectedExternalSource>();

        TryAddCandidate(list, "VODKA Launcher (AppData\\Roaming)", Path.Combine(roaming, "app.skuza.vodka"), "vodka-nvidia", "Caché de shaders/pipelines y partidas");
        TryAddCandidate(list, "VODKA binarios (AppData\\Local)", Path.Combine(local, "VODKA"), "vodka-nvidia", "Ejecutable y runtimes DLSS/Streamline");

        if (config is not null && !string.IsNullOrWhiteSpace(config.GameDir))
        {
            string legacyLarp = Path.Combine(config.GameDir, "_port", "larpcity", "Larp");
            TryAddCandidate(list, "LarpCity legado (_port\\larpcity\\Larp)", legacyLarp, "larpcity-nvidia", "Runner, caché de pipelines y partidas");
        }

        TryAddCandidate(list, "CNF-Larp (AppData\\Local)", Path.Combine(local, "CNF-Larp"), "larpcity-nvidia", "Instalación externa de Larp");
        TryAddCandidate(list, "CNF-Larp-AMD (AppData\\Local)", Path.Combine(local, "CNF-Larp-AMD"), "larpcity-amd", "Instalación externa Larp AMD");
        TryAddCandidate(list, "CNF-Larp-Community", Path.Combine(local, "CNF-Larp-Community"), "larpcity-nvidia", "Instalación comunitaria de Larp");
        TryAddCandidate(list, "Victory (AppData\\Local)", Path.Combine(local, "victory"), "larpcity-nvidia", "Instalación externa Victory");
        TryAddCandidate(list, "AmericasLauncher", Path.Combine(local, "AmericasLauncher"), "larpcity-nvidia", "Datos de AmericasLauncher");

        return list;
    }

    private static void TryAddCandidate(List<DetectedExternalSource> list, string label, string path, string targetId, string hint)
    {
        try
        {
            if (Directory.Exists(path) && Directory.EnumerateFileSystemEntries(path).Any())
                list.Add(new DetectedExternalSource(label, path, targetId, hint));
        }
        catch { /* ignore inaccessible folder */ }
    }

    public static Task<PortImportInspection> InspectSourceFolderAsync(
        string folder,
        IReadOnlyList<RunnerProfile> catalog,
        CancellationToken ct) =>
        Task.Run(() => InspectCore(folder, catalog, ct), ct);

    private static PortImportInspection InspectCore(string folder, IReadOnlyList<RunnerProfile> catalog, CancellationToken ct)
    {
        if (string.IsNullOrWhiteSpace(folder) || !Directory.Exists(folder))
            throw new DirectoryNotFoundException($"La carpeta seleccionada no existe: {folder}");

        string fullSource = Path.GetFullPath(folder);
        string? companionBin = null;
        string? cacheDir = Directory.Exists(Path.Combine(fullSource, "cache")) ? Path.Combine(fullSource, "cache") : null;
        string? dataDir = Directory.Exists(Path.Combine(fullSource, "data")) ? Path.Combine(fullSource, "data") : null;
        string? modsDir = Directory.Exists(Path.Combine(fullSource, "mods")) ? Path.Combine(fullSource, "mods") : null;
        string? shaderReplaceDir = FindExistingSubdir(fullSource, "shader-replace", @"bin\shader-replace");
        bool isSplitVodka = false;

        string vodkaCfg = Path.Combine(fullSource, "launcher-config.json");
        if (File.Exists(vodkaCfg))
        {
            isSplitVodka = true;
            TryApplyVodkaConfig(vodkaCfg, ref companionBin, ref cacheDir, ref dataDir, ref shaderReplaceDir);
        }

        string roamingVodka = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ApplicationData), "app.skuza.vodka");
        string localVodka = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "VODKA");

        if (isSplitVodka && (companionBin is null || !Directory.Exists(companionBin)) && File.Exists(Path.Combine(localVodka, "vodka.exe")))
            companionBin = localVodka;

        if (File.Exists(Path.Combine(fullSource, "vodka.exe")) && cacheDir is null && Directory.Exists(Path.Combine(roamingVodka, "cache")))
        {
            isSplitVodka = true;
            companionBin = fullSource;
            cacheDir = Path.Combine(roamingVodka, "cache");
            if (Directory.Exists(Path.Combine(roamingVodka, "data")))
                dataDir = Path.Combine(roamingVodka, "data");
        }

        string binProbeRoot = companionBin ?? fullSource;
        shaderReplaceDir ??= FindExistingSubdir(binProbeRoot, "shader-replace", @"bin\shader-replace");
        if (modsDir is null && Directory.Exists(Path.Combine(binProbeRoot, "mods")))
            modsDir = Path.Combine(binProbeRoot, "mods");

        bool hasVodkaExe = File.Exists(Path.Combine(binProbeRoot, "vodka.exe"));
        bool hasLarpExe = File.Exists(Path.Combine(binProbeRoot, "bin", "larp.exe"));
        bool hasRootExe = Directory.EnumerateFiles(binProbeRoot, "*.exe", SearchOption.TopDirectoryOnly)
            .Any(p => !Path.GetFileName(p).Equals("Uninstall.exe", StringComparison.OrdinalIgnoreCase)
                   && !Path.GetFileName(p).Equals("vodka-launcher.exe", StringComparison.OrdinalIgnoreCase));
        bool hasBinaries = hasVodkaExe || hasLarpExe || hasRootExe || Directory.Exists(Path.Combine(binProbeRoot, "bin"));

        bool hasRuntimes = RuntimeFolders.Any(f =>
            Directory.Exists(Path.Combine(binProbeRoot, f))
            || Directory.Exists(Path.Combine(binProbeRoot, "bin", f))
            || Directory.Exists(Path.Combine(binProbeRoot, "runner", "bin", f)))
            || File.Exists(Path.Combine(binProbeRoot, "SDL3.dll"));

        (int cacheFiles, long cacheBytes, int shaderCount, int pipelineCount) = CountCacheMetrics(cacheDir, ct);
        bool hasSaves = dataDir is not null && Directory.Exists(Path.Combine(dataDir, "7952987A", "saves"));
        int modCount = modsDir is not null && Directory.Exists(modsDir)
            ? Directory.EnumerateFiles(modsDir, "*", SearchOption.TopDirectoryOnly).Count()
            : 0;

        (string suggestedId, string kindLabel) = ClassifySource(
            fullSource, binProbeRoot, hasVodkaExe, hasLarpExe, isSplitVodka, catalog);
        string? verTag = DetectVersionTag(fullSource, binProbeRoot);

        return new PortImportInspection(
            fullSource, companionBin, cacheDir, dataDir, modsDir, shaderReplaceDir,
            suggestedId, kindLabel, hasBinaries, hasRuntimes,
            cacheFiles, cacheBytes, shaderCount, pipelineCount, hasSaves, modCount, verTag);
    }

    private static void TryApplyVodkaConfig(
        string jsonPath,
        ref string? companionBin,
        ref string? cacheDir,
        ref string? dataDir,
        ref string? shaderReplaceDir)
    {
        try
        {
            using JsonDocument doc = JsonDocument.Parse(File.ReadAllText(jsonPath));
            if (!doc.RootElement.TryGetProperty("paths", out JsonElement paths))
                return;
            if (paths.TryGetProperty("larpExe", out var exeEl) && exeEl.GetString() is string exe && File.Exists(exe))
                companionBin = Path.GetDirectoryName(exe);
            if (paths.TryGetProperty("cacheDir", out var cEl) && cEl.GetString() is string c && Directory.Exists(c))
                cacheDir = c;
            if (paths.TryGetProperty("dataDir", out var dEl) && dEl.GetString() is string d && Directory.Exists(d))
                dataDir = d;
            if (paths.TryGetProperty("shaderReplace", out var srEl) && srEl.GetString() is string sr && Directory.Exists(sr))
                shaderReplaceDir = sr;
        }
        catch { /* ignore malformed launcher-config.json */ }
    }

    private static (int TotalFiles, long TotalBytes, int Shaders, int Pipelines) CountCacheMetrics(string? cacheDir, CancellationToken ct)
    {
        if (string.IsNullOrWhiteSpace(cacheDir) || !Directory.Exists(cacheDir))
            return (0, 0, 0, 0);

        int total = 0, shaders = 0, pipelines = 0;
        long bytes = 0;
        string shadersSub = Path.Combine(cacheDir, "shaders");
        string pipelinesSub = Path.Combine(cacheDir, "pipelines");

        foreach (string file in Directory.EnumerateFiles(cacheDir, "*", SearchOption.AllDirectories))
        {
            ct.ThrowIfCancellationRequested();
            total++;
            try { bytes += new FileInfo(file).Length; } catch { /* ignore */ }
            if (file.StartsWith(shadersSub, StringComparison.OrdinalIgnoreCase)) shaders++;
            else if (file.StartsWith(pipelinesSub, StringComparison.OrdinalIgnoreCase)) pipelines++;
        }

        return (total, bytes, shaders, pipelines);
    }

    private static (string TargetId, string Label) ClassifySource(
        string sourceFolder,
        string binRoot,
        bool hasVodkaExe,
        bool hasLarpExe,
        bool isSplitVodka,
        IReadOnlyList<RunnerProfile> catalog)
    {
        if (KnownPort(binRoot, catalog) is { } known)
            return (known.Id, known.Name);

        bool looksAmd = sourceFolder.Contains("amd", StringComparison.OrdinalIgnoreCase)
            || binRoot.Contains("amd", StringComparison.OrdinalIgnoreCase);

        if (hasVodkaExe || isSplitVodka || sourceFolder.Contains("vodka", StringComparison.OrdinalIgnoreCase))
        {
            string id = catalog.Any(r => r.Id == "vodka-nvidia") ? "vodka-nvidia" : catalog[0].Id;
            return (id, isSplitVodka ? "VODKA (instalación dividida Roaming + Local detectada)" : "VODKA (carpeta unificada)");
        }
        if (sourceFolder.Contains("sixmoon", StringComparison.OrdinalIgnoreCase))
        {
            string id = catalog.Any(r => r.Id == "sixmoon-nvidia") ? "sixmoon-nvidia" : "larpcity-nvidia";
            return (id, "SixMoon");
        }
        if (looksAmd)
        {
            string id = sourceFolder.Contains("iceboerg", StringComparison.OrdinalIgnoreCase)
                && catalog.Any(r => r.Id == "larp-iceboerg") ? "larp-iceboerg" : "larpcity-amd";
            return (id, "LarpCity / Fork AMD");
        }
        if (hasLarpExe)
            return ("larpcity-nvidia", "LarpCity (estructura bin\\larp.exe)");

        return ("larpcity-nvidia", "Carpeta de port personalizada / caché externa");
    }

    /// <summary>The port of the list whose program is in the folder. The names that several ports share say nothing.</summary>
    private static RunnerProfile? KnownPort(string folder, IReadOnlyList<RunnerProfile> catalog)
    {
        var listed = catalog.Where(p => !p.IsCustom && !p.Retired).ToList();
        return listed.FirstOrDefault(p => p.ExeRelativePath.Length > 0 && File.Exists(Path.Combine(folder, p.ExeRelativePath)))
            ?? listed.FirstOrDefault(p => p.LauncherRelativePath is { Length: > 0 } and not "launch.exe" && File.Exists(Path.Combine(folder, p.LauncherRelativePath)));
    }

    internal static string? DetectVersionTag(string primary, string secondary)
    {
        foreach (string root in new[] { secondary, primary }.Distinct(StringComparer.OrdinalIgnoreCase))
        {
            string buildTxt = Path.Combine(root, "BUILD.txt");
            if (File.Exists(buildTxt))
            {
                string? line = File.ReadLines(buildTxt).FirstOrDefault();
                Match m = Regex.Match(line ?? "", @"v\d+\.\d+(?:\.\d+)?(?:-[A-Za-z0-9.\-]+)?", RegexOptions.IgnoreCase);
                if (m.Success) return m.Value;
            }
            string readme = Path.Combine(root, "CHANGELOG.md");
            if (File.Exists(readme))
            {
                foreach (string l in File.ReadLines(readme).Take(25))
                {
                    Match m = Regex.Match(l, @"\bv\d+\.\d+\.\d+\b", RegexOptions.IgnoreCase);
                    if (m.Success) return m.Value;
                }
            }
        }
        return null;
    }

    private static string? FindExistingSubdir(string root, params string[] candidates) =>
        candidates.Select(c => Path.Combine(root, c)).FirstOrDefault(Directory.Exists);
}
