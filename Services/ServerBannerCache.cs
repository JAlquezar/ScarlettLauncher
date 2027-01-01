using System.Collections.Concurrent;
using System.IO;
using System.Net.Http;
using System.Windows.Media;
using System.Windows.Media.Imaging;

namespace ScarlettLauncher.Services;

/// <summary>
/// Thread-safe async HTTP fetcher and decoder for host-configured server banner artwork.
/// </summary>
public static class ServerBannerCache
{
    private const int MaxBannerBytes = 6 * 1024 * 1024;
    private static readonly ConcurrentDictionary<string, ImageSource> Cache = new(StringComparer.OrdinalIgnoreCase);
    private static readonly ConcurrentDictionary<string, bool> Failed = new(StringComparer.OrdinalIgnoreCase);
    private static readonly HttpClient Http = new(Passage.Passages.Handler()) { Timeout = TimeSpan.FromSeconds(5) };

    public static Uri? ResolveBannerUri(string? rawBannerUrl, string? serverAddress)
    {
        string raw = (rawBannerUrl ?? string.Empty).Trim();
        if (string.IsNullOrEmpty(raw))
            return null;

        if (Uri.TryCreate(raw, UriKind.Absolute, out Uri? abs))
        {
            return (abs.Scheme == Uri.UriSchemeHttp || abs.Scheme == Uri.UriSchemeHttps) ? abs : null;
        }

        if (raw.StartsWith('/') && !string.IsNullOrWhiteSpace(serverAddress))
        {
            string baseUrl = ScarlettServerClient.NormalizeBaseUrl(serverAddress);
            if (!string.IsNullOrEmpty(baseUrl)
                && Uri.TryCreate($"{baseUrl}{raw}", UriKind.Absolute, out Uri? rel)
                && (rel.Scheme == Uri.UriSchemeHttp || rel.Scheme == Uri.UriSchemeHttps))
            {
                return rel;
            }
        }

        return null;
    }

    public static ImageSource? TryGetCached(string? rawBannerUrl, string? serverAddress)
    {
        Uri? uri = ResolveBannerUri(rawBannerUrl, serverAddress);
        return uri is not null && Cache.TryGetValue(uri.ToString(), out ImageSource? img) ? img : null;
    }

    public static async Task<ImageSource?> LoadBannerAsync(string? rawBannerUrl, string? serverAddress, CancellationToken ct)
    {
        Uri? uri = ResolveBannerUri(rawBannerUrl, serverAddress);
        if (uri is null)
            return null;

        string key = uri.ToString();
        if (Cache.TryGetValue(key, out ImageSource? cached))
            return cached;
        if (Failed.ContainsKey(key))
            return null;

        try
        {
            using var req = new HttpRequestMessage(HttpMethod.Get, uri);
            using HttpResponseMessage res = await Http.SendAsync(req, HttpCompletionOption.ResponseHeadersRead, ct);
            if (!res.IsSuccessStatusCode)
            {
                Failed.TryAdd(key, true);
                return null;
            }
            if (res.Content.Headers.ContentLength is > MaxBannerBytes)
            {
                Failed.TryAdd(key, true);
                return null;
            }

            byte[] bytes = await res.Content.ReadAsByteArrayAsync(ct);
            if (bytes.Length == 0 || bytes.Length > MaxBannerBytes)
            {
                Failed.TryAdd(key, true);
                return null;
            }

            using var ms = new MemoryStream(bytes, writable: false);
            var bmp = new BitmapImage();
            bmp.BeginInit();
            bmp.CacheOption = BitmapCacheOption.OnLoad;
            bmp.DecodePixelWidth = 640;
            bmp.StreamSource = ms;
            bmp.EndInit();
            bmp.Freeze();

            Cache[key] = bmp;
            return bmp;
        }
        catch (OperationCanceledException)
        {
            throw;
        }
        catch
        {
            Failed.TryAdd(key, true);
            return null;
        }
    }
}
