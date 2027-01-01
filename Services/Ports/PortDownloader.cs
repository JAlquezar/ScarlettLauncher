using System.Net.Http;

namespace ScarlettLauncher.Services;

/// <summary>Brings a file of hundreds of megabytes from sites that are often one person's server. See <see cref="SteadyDownload"/>.</summary>
public static class PortDownloader
{
    private static readonly HttpClient Shared = CreateClient();

    private static HttpClient CreateClient()
    {
        var http = new HttpClient { Timeout = Timeout.InfiniteTimeSpan };
        string version = typeof(PortDownloader).Assembly.GetName().Version?.ToString(3) ?? "2.0.0";
        http.DefaultRequestHeaders.UserAgent.ParseAdd($"ScarlettLauncher/{version}");
        return http;
    }

    public static Task DownloadAsync(
        ReleaseAsset asset, string destination, IProgress<double>? progress, CancellationToken ct,
        HttpClient? http = null, TimeSpan? pause = null) =>
        SteadyDownload.ToFileAsync(http ?? Shared, asset, destination, progress, ct, pause: pause);
}
