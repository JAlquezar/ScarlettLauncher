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

    public static PipelineCacheInfo InspectCache(AppConfig config) =>
        InspectCache(config, RunnerCatalog.BuiltInRunners()[0]);

    public static PipelineCacheInfo InspectCache(AppConfig config, RunnerProfile profile)
    {
        if (!profile.IsLarpCompatible)
            return new PipelineCacheInfo(PipelineCacheState.Unknown, 0, false, $"Perfil activo: {profile.Name}");

        string larpDir = LarpInstaller.RunnerRootDir(profile, config);
        if (!Directory.Exists(larpDir))
            return new PipelineCacheInfo(PipelineCacheState.Unknown, 0, false, "Caché: runner no instalado");

        string pipelinesDir = Path.Combine(larpDir, "cache", "pipelines");
        if (!Directory.Exists(pipelinesDir))
            return new PipelineCacheInfo(
                PipelineCacheState.Cold,
                0,
                false,
                "Caché fría (vacía): se recomienda precompilar pipelines antes de jugar.");

        try
        {
            bool hasWarmManifest = false;
            int blobCount = 0;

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

            if (hasWarmManifest || blobCount >= WarmBlobThreshold)
            {
                string countText = blobCount >= WarmBlobThreshold ? $"{WarmBlobThreshold}+" : blobCount.ToString();
                return new PipelineCacheInfo(
                    PipelineCacheState.Warm,
                    blobCount,
                    hasWarmManifest,
                    $"Caché tibia/lista ({countText} blobs{(hasWarmManifest ? ", warm-manifest" : "")}).");
            }

            bool hasCreated = File.Exists(Path.Combine(pipelinesDir, "created-pipelines.bin"));
            if (blobCount > 0 || hasCreated)
            {
                return new PipelineCacheInfo(
                    PipelineCacheState.Partial,
                    blobCount,
                    false,
                    $"Caché parcial ({blobCount} blobs): puedes precompilar para acelerar el arranque.");
            }

            return new PipelineCacheInfo(
                PipelineCacheState.Cold,
                0,
                false,
                "Caché vacía: se recomienda precompilar antes de jugar.");
        }
        catch (Exception ex)
        {
            return new PipelineCacheInfo(
                PipelineCacheState.Unknown,
                0,
                false,
                $"Caché: no se pudo leer ({ex.Message}).");
        }
    }
}

public sealed partial class PipelineProgressTracker
{
    private static readonly Regex BeingMadeRegex = BeingMadePattern();
    private static readonly Regex QueuedRegex = QueuedPattern();

    public int Peak { get; private set; }
    public int Remaining { get; private set; }
    public bool IsDone { get; private set; }

    public void Reset()
    {
        Peak = 0;
        Remaining = 0;
        IsDone = false;
    }

    public bool TryParseLine(string line, out PipelineProgressSnapshot snapshot)
    {
        if (string.IsNullOrWhiteSpace(line))
        {
            snapshot = CurrentSnapshot();
            return false;
        }

        if (line.Contains("pipelines: preload done, leaving", StringComparison.OrdinalIgnoreCase))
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
                Peak > 0 ? $"Precompilado completado ({Peak:N0} pipelines)." : "Precompilado completado.");
            return true;
        }

        Match queuedMatch = QueuedRegex.Match(line);
        if (queuedMatch.Success && int.TryParse(queuedMatch.Groups[2].Value, out int queued) && queued > 0)
        {
            if (queued > Peak)
                Peak = queued;
            Remaining = queued;
            IsDone = false;
            snapshot = CurrentSnapshot();
            return true;
        }

        Match beingMadeMatch = BeingMadeRegex.Match(line);
        if (beingMadeMatch.Success && int.TryParse(beingMadeMatch.Groups[1].Value, out int beingMade))
        {
            if (beingMade > Peak)
                Peak = beingMade;
            Remaining = beingMade;
            IsDone = Peak > 0 && beingMade == 0;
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
            return new PipelineProgressSnapshot(
                0,
                0,
                0,
                0,
                IsDone,
                !IsDone,
                IsDone ? "Precompilado completado." : "Iniciando compilación de pipelines…");
        }

        int done = Math.Clamp(Peak - Remaining, 0, Peak);
        double fraction = Math.Clamp((double)done / Peak, 0, 1);
        string label = IsDone
            ? $"Pipelines listos ({Peak:N0}/{Peak:N0})."
            : $"Compilando pipelines: {done:N0} / {Peak:N0} ({Remaining:N0} restantes · {fraction:P0})";

        return new PipelineProgressSnapshot(done, Peak, Remaining, fraction, IsDone, false, label);
    }

    [GeneratedRegex(@"\((\d+)\s+being made\)", RegexOptions.IgnoreCase)]
    private static partial Regex BeingMadePattern();

    [GeneratedRegex(@"listed=(\d+)\s+queued=(\d+)", RegexOptions.IgnoreCase)]
    private static partial Regex QueuedPattern();
}
