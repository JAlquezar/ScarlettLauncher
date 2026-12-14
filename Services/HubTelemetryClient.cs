using System.Net.Http;
using System.Net.Http.Json;
using System.Text.Json;

namespace ScarlettLauncher.Services;

public sealed record PortGpuRecommendation(
    string RunnerId,
    string GpuVendor,
    string GpuModel,
    int SamplesCount,
    double AvgFps,
    double CrashRate,
    double StabilityScore);

/// <summary>
/// Strictly opt-in anonymous session telemetry (Port + GPU FPS/crash counters only) and Port/GPU stability recommendations.
/// Never sends PlayerId, username, paths, or IPs.
/// </summary>
public static class HubTelemetryClient
{
    private static readonly HttpClient DefaultHttp = new() { Timeout = TimeSpan.FromSeconds(4) };

    public static async Task<bool> ReportSessionAsync(
        string hubBaseUrl,
        bool optInEnabled,
        string runnerId,
        string gpuVendor,
        string gpuModel,
        double avgFps,
        int sessionSeconds,
        bool crashed,
        HttpClient? http = null,
        CancellationToken ct = default)
    {
        if (!optInEnabled) return false;
        string cleanHub = ScarlettServerClient.NormalizeBaseUrl(hubBaseUrl, 27050);
        if (string.IsNullOrWhiteSpace(cleanHub) || string.IsNullOrWhiteSpace(runnerId))
            return false;

        HttpClient client = http ?? DefaultHttp;
        try
        {
            using HttpResponseMessage res = await client.PostAsJsonAsync(
                $"{cleanHub}/api/v1/telemetry/report",
                new
                {
                    runnerId = runnerId.Trim(),
                    gpuVendor = string.IsNullOrWhiteSpace(gpuVendor) ? "unknown" : gpuVendor.Trim(),
                    gpuModel = string.IsNullOrWhiteSpace(gpuModel) ? "generic" : gpuModel.Trim(),
                    avgFps,
                    sessionSeconds,
                    crashed,
                },
                ct);
            return res.IsSuccessStatusCode;
        }
        catch
        {
            return false;
        }
    }

    public static async Task<IReadOnlyList<PortGpuRecommendation>> FetchRecommendationsAsync(
        string hubBaseUrl,
        string? gpuFilter,
        HttpClient? http = null,
        CancellationToken ct = default)
    {
        string cleanHub = ScarlettServerClient.NormalizeBaseUrl(hubBaseUrl, 27050);
        if (string.IsNullOrWhiteSpace(cleanHub)) return [];

        HttpClient client = http ?? DefaultHttp;
        try
        {
            string url = string.IsNullOrWhiteSpace(gpuFilter)
                ? $"{cleanHub}/api/v1/telemetry/recommend"
                : $"{cleanHub}/api/v1/telemetry/recommend?gpu={Uri.EscapeDataString(gpuFilter.Trim())}";
            using HttpResponseMessage res = await client.GetAsync(url, ct);
            if (!res.IsSuccessStatusCode) return [];

            using JsonDocument doc = JsonDocument.Parse(await res.Content.ReadAsStringAsync(ct));
            if (!doc.RootElement.TryGetProperty("recommendations", out JsonElement arr) || arr.ValueKind != JsonValueKind.Array)
                return [];

            var list = new List<PortGpuRecommendation>();
            foreach (JsonElement el in arr.EnumerateArray())
            {
                list.Add(new PortGpuRecommendation(
                    el.GetProperty("runnerId").GetString() ?? "",
                    el.GetProperty("gpuVendor").GetString() ?? "",
                    el.GetProperty("gpuModel").GetString() ?? "",
                    el.GetProperty("samplesCount").GetInt32(),
                    el.GetProperty("avgFps").GetDouble(),
                    el.GetProperty("crashRate").GetDouble(),
                    el.GetProperty("stabilityScore").GetDouble()));
            }
            return list;
        }
        catch
        {
            return [];
        }
    }

    public static async Task<PortGpuRecommendation?> FetchRecommendedPortAsync(
        string hubBaseUrl,
        string? gpuFilter,
        HttpClient? http = null,
        CancellationToken ct = default)
    {
        IReadOnlyList<PortGpuRecommendation> list = await FetchRecommendationsAsync(hubBaseUrl, gpuFilter, http, ct);
        return list.Count > 0 ? list[0] : null;
    }
}
