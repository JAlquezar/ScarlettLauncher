using System.IO;
using System.Net;
using System.Net.Http;
using System.Net.Http.Headers;

namespace ScarlettLauncher.Services;

/// <summary>
/// Brings a file of hundreds of megabytes from sites that are often one person's server: when the connection
/// falls it goes on from where it was, and when it stops moving it does not wait forever.
/// </summary>
public static class PortDownloader
{
    private const int Attempts = 5;
    private static readonly TimeSpan Stalled = TimeSpan.FromSeconds(45);
    private static readonly HttpClient Shared = CreateClient();

    private static HttpClient CreateClient()
    {
        var http = new HttpClient { Timeout = Timeout.InfiniteTimeSpan };
        string version = typeof(PortDownloader).Assembly.GetName().Version?.ToString(3) ?? "2.0.0";
        http.DefaultRequestHeaders.UserAgent.ParseAdd($"ScarlettLauncher/{version}");
        return http;
    }

    public static async Task DownloadAsync(
        ReleaseAsset asset, string destination, IProgress<double>? progress, CancellationToken ct,
        HttpClient? http = null, TimeSpan? pause = null)
    {
        for (int attempt = 1; ; attempt++)
        {
            long before = File.Exists(destination) ? new FileInfo(destination).Length : 0;
            try
            {
                await ContinueAsync(http ?? Shared, asset, destination, progress, ct);
                return;
            }
            catch (Exception ex) when (!ct.IsCancellationRequested && IsPassing(ex))
            {
                // While it moves forward it is worth going on; the limit is for a server that gives nothing.
                long after = File.Exists(destination) ? new FileInfo(destination).Length : 0;
                if (after > before) attempt = 1;
                if (attempt >= Attempts) throw;
                await Task.Delay(pause ?? TimeSpan.FromSeconds(attempt * 2), ct);
            }
        }
    }

    private static bool IsPassing(Exception ex) => ex switch
    {
        HttpRequestException { StatusCode: { } code } => (int)code >= 500 || code is HttpStatusCode.RequestTimeout or HttpStatusCode.TooManyRequests,
        HttpRequestException or HttpIOException or OperationCanceledException => true,
        IOException { InnerException: System.Net.Sockets.SocketException } => true,
        _ => false,
    };

    private static async Task ContinueAsync(HttpClient http, ReleaseAsset asset, string destination, IProgress<double>? progress, CancellationToken ct)
    {
        long have = File.Exists(destination) ? new FileInfo(destination).Length : 0;
        if (asset.Size > 0 && have == asset.Size) return;
        if (asset.Size > 0 && have > asset.Size) have = 0;

        using var stall = CancellationTokenSource.CreateLinkedTokenSource(ct);
        stall.CancelAfter(Stalled);
        using var ask = new HttpRequestMessage(HttpMethod.Get, asset.Url);
        if (have > 0) ask.Headers.Range = new RangeHeaderValue(have, null);
        using HttpResponseMessage answer = await http.SendAsync(ask, HttpCompletionOption.ResponseHeadersRead, stall.Token);
        if (answer.StatusCode == HttpStatusCode.RequestedRangeNotSatisfiable && have > 0)
        {
            File.Delete(destination);
            throw new HttpRequestException("range refused", null, HttpStatusCode.ServiceUnavailable);
        }
        answer.EnsureSuccessStatusCode();

        bool continues = answer.StatusCode == HttpStatusCode.PartialContent && answer.Content.Headers.ContentRange?.From == have;
        long done = continues ? have : 0;
        long total = asset.Size > 0 ? asset.Size : done + (answer.Content.Headers.ContentLength ?? 0);
        await using Stream input = await answer.Content.ReadAsStreamAsync(stall.Token);
        await using var output = new FileStream(destination, continues ? FileMode.Append : FileMode.Create, FileAccess.Write, FileShare.Read);
        var buffer = new byte[1 << 17];
        while (true)
        {
            stall.CancelAfter(Stalled);
            int read = await input.ReadAsync(buffer, stall.Token);
            if (read == 0) break;
            await output.WriteAsync(buffer.AsMemory(0, read), ct);
            done += read;
            if (total > 0) progress?.Report(Math.Min(1, (double)done / total));
        }
        if (total > 0 && done < total) throw new HttpIOException(HttpRequestError.ResponseEnded, $"{done} / {total}");
    }
}
