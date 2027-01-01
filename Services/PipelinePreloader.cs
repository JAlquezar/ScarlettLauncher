using System.IO;
using System.Text.RegularExpressions;

namespace ScarlettLauncher.Services;

public enum PipelineCacheState
{
    Unknown,
    Cold,
    Partial,
    Warm
}

public sealed record PipelineCacheInfo(
    PipelineCacheState State,
    int BlobCount,
    bool HasWarmManifest,
    string Summary);

public sealed record PipelineProgressSnapshot(
    int Done,
    int Peak,
    int Remaining,
    double Fraction,
    bool IsDone,
    bool IsIndeterminate,
    string Label);

/// <summary>
/// Read-only inspection of <c>Larp\cache\pipelines</c> plus live log progress tracking for
/// <c>LARP_PRELOAD=1</c> and first-launch pipeline compilation.
/// </summary>
public static class PipelinePreloader
{
    private const int WarmBlobThreshold = 1000;
    private const int WarmShaderThreshold = 500;
    private const int ShaderScanCap = 50_000;

    public static PipelineCacheInfo InspectCache(AppConfig config) =>
        InspectCache(config, RunnerCatalog.BuiltInRunners()[0]);

    public static PipelineCacheInfo InspectCache(AppConfig config, RunnerProfile profile)
    {
        if (!profile.IsLarpCompatible)
            return new PipelineCacheInfo(PipelineCacheState.Unknown, 0, false, I18n.F("str.cache.active_fmt", profile.Name));

        string larpDir = LarpInstaller.RunnerRootDir(profile, config);
        if (!Directory.Exists(larpDir))
            return new PipelineCacheInfo(PipelineCacheState.Unknown, 0, false, I18n.T("str.cache.no_runner"));

        string pipelinesDir = Path.Combine(PortFolders.Cache(profile, config), "pipelines");
        string shadersDir = Path.Combine(PortFolders.Cache(profile, config), "shaders");
        bool hasPipelinesDir = Directory.Exists(pipelinesDir);
        bool hasShadersDir = Directory.Exists(shadersDir);
        if (!hasPipelinesDir && !hasShadersDir)
            return new PipelineCacheInfo(
                PipelineCacheState.Cold,
                0,
                false,
                I18n.T("str.cache.cold"));

        try
        {
            bool hasWarmManifest = false;
            int blobCount = 0;

            if (hasPipelinesDir)
            {
                foreach (string blobDir in Directory.EnumerateDirectories(pipelinesDir, "blobs-*"))
                {
                    if (File.Exists(Path.Combine(blobDir, "warm-manifest-v1.bin")))
                        hasWarmManifest = true;

                    if (blobCount < WarmBlobThreshold)
                    {
                        int remaining = WarmBlobThreshold - blobCount;
                        blobCount += Directory.EnumerateFiles(blobDir, "*", SearchOption.AllDirectories)
                            .Take(remaining)
                            .Count();
                    }
                }
            }

            int shaderCount = hasShadersDir
                ? Directory.EnumerateFiles(shadersDir, "*", SearchOption.AllDirectories).Take(ShaderScanCap).Count()
                : 0;

            if (hasWarmManifest || blobCount >= WarmBlobThreshold || shaderCount >= WarmShaderThreshold)
            {
                string blobPart = blobCount >= WarmBlobThreshold ? $"{WarmBlobThreshold}+ blobs" : $"{blobCount:N0} blobs";
                string shaderPart = shaderCount >= ShaderScanCap ? $"{ShaderScanCap:N0}+ shaders" : $"{shaderCount:N0} shaders";
                var parts = new List<string>();
                if (shaderCount > 0) parts.Add(shaderPart);
                if (blobCount > 0) parts.Add(blobPart);
                if (hasWarmManifest) parts.Add("warm-manifest");
                string summaryText = parts.Count > 0 ? string.Join(", ", parts) : "warm-manifest";
                return new PipelineCacheInfo(
                    PipelineCacheState.Warm,
                    blobCount > 0 ? blobCount : shaderCount,
                    hasWarmManifest,
                    I18n.F("str.cache.ready_fmt", summaryText));
            }

            bool hasCreated = hasPipelinesDir && File.Exists(Path.Combine(pipelinesDir, "created-pipelines.bin"));
            int partialTotal = blobCount + shaderCount;
            if (partialTotal > 0 || hasCreated)
            {
                return new PipelineCacheInfo(
                    PipelineCacheState.Partial,
                    partialTotal,
                    false,
                    I18n.F("str.cache.partial_fmt", shaderCount, blobCount));
            }

            return new PipelineCacheInfo(
                PipelineCacheState.Cold,
                0,
                false,
                I18n.T("str.cache.empty"));
        }
        catch (Exception ex)
        {
            return new PipelineCacheInfo(
                PipelineCacheState.Unknown,
                0,
                false,
                I18n.F("str.cache.unreadable_fmt", ex.Message));
        }
    }
}

public sealed partial class PipelineProgressTracker
{
    private static readonly Regex AnsiRegex = AnsiPattern();
    private static readonly Regex BeingMadeRegex = BeingMadePattern();
    private static readonly Regex QueuedRegex = QueuedPattern();
    private static readonly Regex HeadlessProgressRegex = HeadlessProgressPattern();
    private static readonly Regex TranslatedRegex = TranslatedPattern();
    private static readonly Regex ScanningShadersRegex = ScanningShadersPattern();

    public int Peak { get; private set; }
    public int Remaining { get; private set; }
    public bool IsDone { get; private set; }
    public bool IsHeadless { get; private set; }
    private string _customStatusLabel = string.Empty;

    public static string StripAnsi(string text) =>
        string.IsNullOrEmpty(text) ? string.Empty : AnsiRegex.Replace(text, string.Empty);

    public void Reset()
    {
        Peak = 0;
        Remaining = 0;
        IsDone = false;
        IsHeadless = false;
        _customStatusLabel = string.Empty;
    }

    public bool TryParseLine(string line, out PipelineProgressSnapshot snapshot)
    {
        string clean = StripAnsi(line);
        if (string.IsNullOrWhiteSpace(clean))
        {
            snapshot = CurrentSnapshot();
            return false;
        }

        if (clean.Contains("pipelines: preload done, leaving", StringComparison.OrdinalIgnoreCase))
        {
            IsDone = true;
            Remaining = 0;
            snapshot = new PipelineProgressSnapshot(
                Peak,
                Peak,
                0,
                1.0,
                true,
                false,
                Peak > 0 ? I18n.F("str.cache.done_fmt", Peak) : I18n.T("str.cache.done"));
            return true;
        }

        Match headlessMatch = HeadlessProgressRegex.Match(clean);
        if (headlessMatch.Success
            && int.TryParse(headlessMatch.Groups[1].Value, out int hpDone)
            && int.TryParse(headlessMatch.Groups[2].Value, out int hpTotal)
            && hpTotal > 0)
        {
            IsHeadless = true;
            Peak = hpTotal;
            int clamped = Math.Clamp(hpDone, 0, hpTotal);
            Remaining = hpTotal - clamped;
            IsDone = clamped >= hpTotal;
            _customStatusLabel = string.Empty;
            snapshot = CurrentSnapshot();
            return true;
        }

        Match translatedMatch = TranslatedRegex.Match(clean);
        if (translatedMatch.Success
            && int.TryParse(translatedMatch.Groups[1].Value, out int trDone)
            && int.TryParse(translatedMatch.Groups[2].Value, out int trTotal)
            && trTotal > 0)
        {
            IsHeadless = true;
            Peak = trTotal;
            int clamped = Math.Clamp(trDone, 0, trTotal);
            Remaining = trTotal - clamped;
            IsDone = clamped >= trTotal;
            _customStatusLabel = string.Empty;
            snapshot = CurrentSnapshot();
            return true;
        }

        Match scanMatch = ScanningShadersRegex.Match(clean);
        if (scanMatch.Success
            && int.TryParse(scanMatch.Groups[1].Value, out int scannedFiles)
            && int.TryParse(scanMatch.Groups[2].Value, out int uniqueShaders))
        {
            IsHeadless = true;
            _customStatusLabel = I18n.F("str.cache.scanning_fmt", scannedFiles, uniqueShaders);
            snapshot = CurrentSnapshot();
            return true;
        }

        Match queuedMatch = QueuedRegex.Match(clean);
        if (queuedMatch.Success && int.TryParse(queuedMatch.Groups[2].Value, out int queued) && queued > 0)
        {
            if (queued > Peak)
                Peak = queued;
            Remaining = queued;
            IsDone = false;
            _customStatusLabel = string.Empty;
            snapshot = CurrentSnapshot();
            return true;
        }

        Match beingMadeMatch = BeingMadeRegex.Match(clean);
        if (beingMadeMatch.Success && int.TryParse(beingMadeMatch.Groups[1].Value, out int beingMade))
        {
            if (beingMade > Peak)
                Peak = beingMade;
            Remaining = beingMade;
            IsDone = Peak > 0 && beingMade == 0;
            _customStatusLabel = string.Empty;
            snapshot = CurrentSnapshot();
            return true;
        }

        snapshot = CurrentSnapshot();
        return false;
    }

    private PipelineProgressSnapshot CurrentSnapshot()
    {
        if (Peak <= 0)
        {
            string pendingLabel = !string.IsNullOrEmpty(_customStatusLabel)
                ? _customStatusLabel
                : (IsDone ? I18n.T("str.cache.done") : I18n.T("str.cache.starting"));
            return new PipelineProgressSnapshot(
                0,
                0,
                0,
                0,
                IsDone,
                !IsDone,
                pendingLabel);
        }

        int done = Math.Clamp(Peak - Remaining, 0, Peak);
        double fraction = Math.Clamp((double)done / Peak, 0, 1);
        string label = IsDone
            ? I18n.F("str.cache.pipelines_ready_fmt", Peak)
            : IsHeadless
                ? I18n.F("str.cache.compiling_fmt", done, Peak, fraction)
                : I18n.F("str.cache.pipelines_fmt", done, Peak, Remaining, fraction);

        return new PipelineProgressSnapshot(done, Peak, Remaining, fraction, IsDone, false, label);
    }

    [GeneratedRegex(@"\x1B\[[0-9;]*[A-Za-z]")]
    private static partial Regex AnsiPattern();

    [GeneratedRegex(@"\((\d+)\s+being made\)", RegexOptions.IgnoreCase)]
    private static partial Regex BeingMadePattern();

    [GeneratedRegex(@"listed=(\d+)\s+queued=(\d+)", RegexOptions.IgnoreCase)]
    private static partial Regex QueuedPattern();

    [GeneratedRegex(@"\bPROGRESS\s+(\d+)\s*/\s*(\d+)", RegexOptions.IgnoreCase)]
    private static partial Regex HeadlessProgressPattern();

    [GeneratedRegex(@"\bprograms\s+(\d+)\s+translated\s+of\s+(\d+)", RegexOptions.IgnoreCase)]
    private static partial Regex TranslatedPattern();

    [GeneratedRegex(@"scanning\s+for\s+shaders\s*\(files\s+scanned:\s*(\d+),\s*unique\s+shaders:\s*(\d+)\)", RegexOptions.IgnoreCase)]
    private static partial Regex ScanningShadersPattern();
}
