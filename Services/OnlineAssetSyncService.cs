using System.IO;
using System.Net.Http;
using System.Security.Cryptography;

namespace ScarlettLauncher.Services;

public sealed record ResolvedSaveTemplate(
    string? ZipPath,
    string Sha256,
    string SourceKind,
    string DisplayName);

/// <summary>
/// Resolves 100% Online Save templates (3-tier: Server -> Backend Hub -> Local) and dynamically syncs
/// verified ScarlettNet.asi binaries from ScarlettBackend into %LOCALAPPDATA%\ScarlettLauncher\cache.
/// </summary>
public static class OnlineAssetSyncService
{
    private const int MinPeBytes = 4096;
    private static readonly HttpClient SharedHttp = new() { Timeout = TimeSpan.FromSeconds(15) };

    public static string OnlineSaveCacheDir => Path.Combine(ConfigStore.Dir, "cache", "online-saves");
    public static string PluginsCacheDir => Path.Combine(ConfigStore.Dir, "cache", "plugins");
    public static string CachedPluginPath => Path.Combine(PluginsCacheDir, "ScarlettNet.asi");

    public static string? GetCachedBackendPluginPath()
        => IsValidPeBinary(CachedPluginPath) ? CachedPluginPath : null;

    public static async Task<ResolvedSaveTemplate> ResolveOnlineSaveTemplateAsync(
        string serverAddress,
        string? serverTemplateSha256,
        string? serverTemplateName,
        RunnerProfile runner,
        AppConfig config,
        string? backendUrl,
        CancellationToken ct,
        HttpClient? http = null)
    {
        HttpClient client = http ?? SharedHttp;

        // Tier 1: Server-provided 100% save template
        string srvBase = ScarlettServerClient.NormalizeBaseUrl(serverAddress);
        string? cleanSrvSha = NormalizeSha(serverTemplateSha256);
        if (!string.IsNullOrEmpty(srvBase) && !string.IsNullOrEmpty(cleanSrvSha))
        {
            string cachedPath = Path.Combine(OnlineSaveCacheDir, $"srv_{cleanSrvSha[..16]}.zip");
            if (MatchesSha256(cachedPath, cleanSrvSha))
            {
                string label = string.IsNullOrWhiteSpace(serverTemplateName) ? Path.GetFileName(cachedPath) : serverTemplateName.Trim();
                return new ResolvedSaveTemplate(cachedPath, cleanSrvSha, "server", label);
            }

            try
            {
                if (await DownloadAndVerifyAsync(client, $"{srvBase}/api/save-template", cachedPath, cleanSrvSha, ct))
                {
                    string label = string.IsNullOrWhiteSpace(serverTemplateName) ? Path.GetFileName(cachedPath) : serverTemplateName.Trim();
                    return new ResolvedSaveTemplate(cachedPath, cleanSrvSha, "server", label);
                }
            }
            catch (OperationCanceledException) { throw; }
            catch { /* Fall through to Tier 2 */ }
        }

        // Tier 2: Backend Hub default 100% save template
        string beBase = ScarlettServerClient.NormalizeBaseUrl(backendUrl ?? "", 27050);
        if (!string.IsNullOrEmpty(beBase))
        {
            try
            {
                BackendStatusInfo? st = await BackendDiscoveryService.FetchBackendStatusAsync(beBase, ct);
                string? cleanHubSha = NormalizeSha(st?.DefaultOnlineSaveSha256);
                if (st is { DefaultOnlineSaveAvailable: true } && !string.IsNullOrEmpty(cleanHubSha))
                {
                    string cachedPath = Path.Combine(OnlineSaveCacheDir, $"hub_{cleanHubSha[..16]}.zip");
                    if (MatchesSha256(cachedPath, cleanHubSha)
                        || await DownloadAndVerifyAsync(client, $"{beBase}/api/assets/default-online-save", cachedPath, cleanHubSha, ct))
                    {
                        string label = string.IsNullOrWhiteSpace(st.DefaultOnlineSaveName) ? Path.GetFileName(cachedPath) : st.DefaultOnlineSaveName;
                        return new ResolvedSaveTemplate(cachedPath, cleanHubSha, "backend", label);
                    }
                }
            }
            catch (OperationCanceledException) { throw; }
            catch { /* Fall through to Tier 3 */ }
        }

        // Tier 3: Local template or detected 100% backup zip
        string? localZip = OnlineSaveProfileService.FindDefaultTemplateZip(runner, config);
        if (!string.IsNullOrEmpty(localZip) && File.Exists(localZip))
        {
            string sha = ComputeSha256(localZip);
            return new ResolvedSaveTemplate(localZip, sha, "local", Path.GetFileName(localZip));
        }

        return new ResolvedSaveTemplate(null, "", "none", "");
    }

    public static async Task<(bool Updated, string Status)> SyncScarlettNetPluginFromBackendAsync(
        string? backendUrl,
        CancellationToken ct,
        HttpClient? http = null)
    {
        string beBase = ScarlettServerClient.NormalizeBaseUrl(backendUrl ?? "", 27050);
        if (string.IsNullOrEmpty(beBase))
            return (false, "no backend url");

        HttpClient client = http ?? SharedHttp;
        try
        {
            BackendStatusInfo? st = await BackendDiscoveryService.FetchBackendStatusAsync(beBase, ct);
            string? expectedSha = NormalizeSha(st?.ScarlettNetSha256);
            if (st is not { ScarlettNetAvailable: true } || string.IsNullOrEmpty(expectedSha))
                return (false, "hub has no ScarlettNet binary");

            string bundledPath = Path.Combine(AppContext.BaseDirectory, "plugins", "ScarlettNet.asi");
            Version? bundledVer = File.Exists(bundledPath) ? ScarlettNetBridge.ExtractEmbeddedPluginVersion(bundledPath) : null;
            Version? hubVer = TryParseSemVer(st.ScarlettNetVersion);
            if (bundledVer is not null && hubVer is not null && bundledVer > hubVer)
            {
                CleanStaleCacheIfOlderThan(bundledVer);
                return (false, $"local bundled ScarlettNet.asi (v{bundledVer.ToString(3)}) is newer than hub ({st.ScarlettNetVersion})");
            }

            if (MatchesSha256(CachedPluginPath, expectedSha) && IsValidPeBinary(CachedPluginPath))
                return (false, $"hub ScarlettNet.asi ({st.ScarlettNetVersion}) up to date");

            string tmp = CachedPluginPath + ".dl";
            if (await DownloadAndVerifyAsync(client, $"{beBase}/api/assets/scarlett-net", tmp, expectedSha, ct))
            {
                if (!IsValidPeBinary(tmp))
                {
                    File.Delete(tmp);
                    return (false, "rejected invalid PE from hub");
                }
                Version? dlVer = ScarlettNetBridge.ExtractEmbeddedPluginVersion(tmp);
                if (bundledVer is not null && dlVer is not null && bundledVer > dlVer)
                {
                    File.Delete(tmp);
                    return (false, $"skipped hub ScarlettNet.asi (v{dlVer.ToString(3)}) older than bundled v{bundledVer.ToString(3)}");
                }
                Directory.CreateDirectory(PluginsCacheDir);
                File.Move(tmp, CachedPluginPath, overwrite: true);
                return (true, $"synced ScarlettNet.asi ({st.ScarlettNetVersion}) from hub");
            }
            return (false, "hub download failed or checksum mismatch");
        }
        catch (OperationCanceledException) { throw; }
        catch (Exception ex) { return (false, ex.Message); }
    }

    public static string ComputeSha256(string filePath)
    {
        using FileStream fs = File.OpenRead(filePath);
        return Convert.ToHexString(SHA256.HashData(fs)).ToLowerInvariant();
    }

    private static async Task<bool> DownloadAndVerifyAsync(
        HttpClient client,
        string url,
        string targetPath,
        string expectedSha256,
        CancellationToken ct)
    {
        Directory.CreateDirectory(Path.GetDirectoryName(targetPath)!);
        using HttpResponseMessage res = await client.GetAsync(url, HttpCompletionOption.ResponseHeadersRead, ct);
        if (!res.IsSuccessStatusCode)
            return false;

        if (res.Headers.TryGetValues("X-Sha256", out IEnumerable<string>? hdrVals))
        {
            string? hdrSha = NormalizeSha(hdrVals.FirstOrDefault());
            if (!string.IsNullOrEmpty(hdrSha) && !hdrSha.Equals(expectedSha256, StringComparison.OrdinalIgnoreCase))
                return false;
        }

        string tmp = targetPath + ".tmp";
        await using (FileStream fs = File.Create(tmp))
        await using (Stream src = await res.Content.ReadAsStreamAsync(ct))
        {
            await src.CopyToAsync(fs, ct);
        }

        if (!MatchesSha256(tmp, expectedSha256))
        {
            try { File.Delete(tmp); } catch { /* ignore */ }
            return false;
        }

        File.Move(tmp, targetPath, overwrite: true);
        return true;
    }

    private static bool MatchesSha256(string filePath, string expectedSha)
        => File.Exists(filePath) && ComputeSha256(filePath).Equals(expectedSha, StringComparison.OrdinalIgnoreCase);

    private static string? NormalizeSha(string? sha)
    {
        if (string.IsNullOrWhiteSpace(sha)) return null;
        string clean = sha.Trim().ToLowerInvariant();
        return clean.Length == 64 ? clean : null;
    }

    private static void CleanStaleCacheIfOlderThan(Version bundledVer)
    {
        try
        {
            if (!File.Exists(CachedPluginPath)) return;
            Version? cachedVer = ScarlettNetBridge.ExtractEmbeddedPluginVersion(CachedPluginPath);
            if (cachedVer is not null && cachedVer < bundledVer)
                File.Delete(CachedPluginPath);
        }
        catch { }
    }

    private static Version? TryParseSemVer(string? raw)
    {
        if (string.IsNullOrWhiteSpace(raw)) return null;
        string s = raw.Trim().TrimStart('v', 'V');
        int dash = s.IndexOf('-');
        if (dash >= 0) s = s[..dash];
        return Version.TryParse(s, out Version? v) ? v : null;
    }

    private static bool IsValidPeBinary(string path)
    {
        try
        {
            var fi = new FileInfo(path);
            if (!fi.Exists || fi.Length <= MinPeBytes) return false;
            using FileStream fs = File.OpenRead(path);
            return fs.ReadByte() == 'M' && fs.ReadByte() == 'Z';
        }
        catch { return false; }
    }
}
