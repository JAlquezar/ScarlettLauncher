using System.IO;
using System.Net.Http;
using System.Text.Json;

namespace ScarlettLauncher.Services;

public sealed record BackendStatusInfo(
    bool Online,
    int PublicServersCount,
    string GlobalNotice,
    string RecommendedLauncherVersion,
    bool DefaultOnlineSaveAvailable = false,
    string DefaultOnlineSaveName = "",
    string DefaultOnlineSaveSha256 = "",
    long DefaultOnlineSaveSize = 0,
    bool ScarlettNetAvailable = false,
    string ScarlettNetVersion = "",
    string ScarlettNetSha256 = "",
    long ScarlettNetSize = 0);

/// <summary>
/// Discovers the central ScarlettBackend Hub from user settings, local catalog/backend.json,
/// or GitHub raw catalog/backend.json so public servers, mods, and ports appear automatically.
/// </summary>
public static class BackendDiscoveryService
{
    public const string DiscoveryCatalogUrl =
        "https://raw.githubusercontent.com/JAlquezar/ScarlettLauncher/main/catalog/backend.json";
    public const string DefaultMasterBackendUrl = "https://scarlett-api.jalquezar.com";

    private static readonly HttpClient Http = new() { Timeout = TimeSpan.FromSeconds(4.0) };
    private static readonly JsonSerializerOptions JsonOptions = new() { PropertyNameCaseInsensitive = true };

    private static string _cachedRemoteUrl = "";
    private static DateTimeOffset _cachedAtUtc = DateTimeOffset.MinValue;

    public static async Task<string> ResolveEffectiveBackendUrlAsync(string? configuredMasterUrl, CancellationToken ct)
    {
        if (!string.IsNullOrWhiteSpace(configuredMasterUrl))
            return ScarlettServerClient.NormalizeBaseUrl(configuredMasterUrl, 27050);

        if (!string.IsNullOrWhiteSpace(_cachedRemoteUrl)
            && (DateTimeOffset.UtcNow - _cachedAtUtc).TotalMinutes < 10)
        {
            return _cachedRemoteUrl;
        }

        string localPath = Path.Combine(AppContext.BaseDirectory, "catalog", "backend.json");
        if (File.Exists(localPath))
        {
            try
            {
                string found = ExtractMasterUrl(await File.ReadAllTextAsync(localPath, ct));
                if (!string.IsNullOrEmpty(found))
                {
                    _cachedRemoteUrl = found;
                    _cachedAtUtc = DateTimeOffset.UtcNow;
                    return found;
                }
            }
            catch { /* continue to remote */ }
        }

        try
        {
            using var res = await Http.GetAsync(DiscoveryCatalogUrl, ct);
            if (res.IsSuccessStatusCode)
            {
                string found = ExtractMasterUrl(await res.Content.ReadAsStringAsync(ct));
                _cachedRemoteUrl = found;
                _cachedAtUtc = DateTimeOffset.UtcNow;
                return found;
            }
        }
        catch { /* offline */ }

        return DefaultMasterBackendUrl;
    }

    public static async Task<BackendStatusInfo?> FetchBackendStatusAsync(string? backendUrl, CancellationToken ct)
    {
        string baseUrl = ScarlettServerClient.NormalizeBaseUrl(backendUrl ?? "", 27050);
        if (string.IsNullOrEmpty(baseUrl))
            return null;

        try
        {
            using var res = await Http.GetAsync($"{baseUrl}/api/status", ct);
            if (!res.IsSuccessStatusCode) return null;
            using JsonDocument doc = JsonDocument.Parse(await res.Content.ReadAsStringAsync(ct));
            JsonElement root = doc.RootElement;
            bool online = root.TryGetProperty("online", out var o) && o.GetBoolean();
            int srvCount = root.TryGetProperty("publicServersCount", out var p) ? p.GetInt32() : 0;
            string notice = root.TryGetProperty("globalNotice", out var n) ? (n.GetString() ?? "") : "";
            string recVer = root.TryGetProperty("recommendedLauncherVersion", out var v) ? (v.GetString() ?? "") : "";

            bool saveAvail = false;
            string saveName = "", saveSha = "";
            long saveSize = 0;
            if (root.TryGetProperty("defaultOnlineSave", out JsonElement saveEl) && saveEl.ValueKind == JsonValueKind.Object)
            {
                saveAvail = saveEl.TryGetProperty("available", out var sa) && sa.GetBoolean();
                saveName = saveEl.TryGetProperty("fileName", out var sn) ? (sn.GetString() ?? "") : "";
                saveSha = saveEl.TryGetProperty("sha256", out var ss) ? (ss.GetString() ?? "") : "";
                saveSize = saveEl.TryGetProperty("size", out var sz) ? sz.GetInt64() : 0;
            }

            bool netAvail = false;
            string netVer = "", netSha = "";
            long netSize = 0;
            if (root.TryGetProperty("scarlettNet", out JsonElement netEl) && netEl.ValueKind == JsonValueKind.Object)
            {
                netAvail = netEl.TryGetProperty("available", out var na) && na.GetBoolean();
                netVer = netEl.TryGetProperty("version", out var nv) ? (nv.GetString() ?? "") : "";
                netSha = netEl.TryGetProperty("sha256", out var ns) ? (ns.GetString() ?? "") : "";
                netSize = netEl.TryGetProperty("size", out var nz) ? nz.GetInt64() : 0;
            }

            return new BackendStatusInfo(online, srvCount, notice, recVer, saveAvail, saveName, saveSha, saveSize, netAvail, netVer, netSha, netSize);
        }
        catch (OperationCanceledException) when (ct.IsCancellationRequested) { throw; }
        catch { return null; }
    }

    private static string ExtractMasterUrl(string json)
    {
        using JsonDocument doc = JsonDocument.Parse(json);
        if (!doc.RootElement.TryGetProperty("masterBackendUrl", out JsonElement el))
            return string.Empty;
        string raw = (el.GetString() ?? "").Trim();
        return string.IsNullOrWhiteSpace(raw) ? string.Empty : ScarlettServerClient.NormalizeBaseUrl(raw, 27050);
    }
}
