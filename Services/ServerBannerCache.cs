using System.Collections.Concurrent;
using System.IO;
using System.Net.Http;
using System.Windows.Media;
using System.Windows.Media.Imaging;

namespace ScarlettLauncher.Services;

/// <summary>The picture of a server: small for its row, and whole only while it is behind the page.</summary>
public sealed class ServerPicture(ImageSource small, byte[] file, int width, int height)
{
    private WeakReference<ImageSource>? _whole;

    public ImageSource Small { get; } = small;
    public bool FillsThePage => width >= 900 && height >= 420;

    public ImageSource Whole()
    {
        if (_whole is not null && _whole.TryGetTarget(out ImageSource? kept)) return kept;
        ImageSource read = Read(file, Math.Min(width, 1920));
        _whole = new WeakReference<ImageSource>(read);
        return read;
    }

    public static ServerPicture Of(byte[] file)
    {
        using var ms = new MemoryStream(file, writable: false);
        BitmapFrame frame = BitmapDecoder.Create(ms, BitmapCreateOptions.DelayCreation, BitmapCacheOption.None).Frames[0];
        return new ServerPicture(Read(file, Math.Min(frame.PixelWidth, 240)), file, frame.PixelWidth, frame.PixelHeight);
    }

    private static BitmapImage Read(byte[] file, int width)
    {
        using var ms = new MemoryStream(file, writable: false);
        var bmp = new BitmapImage();
        bmp.BeginInit();
        bmp.CacheOption = BitmapCacheOption.OnLoad;
        bmp.DecodePixelWidth = width;
        bmp.StreamSource = ms;
        bmp.EndInit();
        bmp.Freeze();
        return bmp;
    }
}

/// <summary>
/// Thread-safe async HTTP fetcher and decoder for host-configured server banner artwork.
/// </summary>
public static class ServerBannerCache
{
    private const int MaxBannerBytes = 6 * 1024 * 1024;
    private static readonly ConcurrentDictionary<string, ServerPicture> Cache = new(StringComparer.OrdinalIgnoreCase);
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

    public static ServerPicture? TryGetCached(string? rawBannerUrl, string? serverAddress)
    {
        Uri? uri = ResolveBannerUri(rawBannerUrl, serverAddress);
        return uri is not null && Cache.TryGetValue(uri.ToString(), out ServerPicture? img) ? img : null;
    }

    public static async Task<ServerPicture?> LoadBannerAsync(string? rawBannerUrl, string? serverAddress, CancellationToken ct)
    {
        Uri? uri = ResolveBannerUri(rawBannerUrl, serverAddress);
        if (uri is null)
            return null;

        string key = uri.ToString();
        if (Cache.TryGetValue(key, out ServerPicture? cached))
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

            ServerPicture picture = await Task.Run(() => ServerPicture.Of(bytes), ct);
            Cache[key] = picture;
            return picture;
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
