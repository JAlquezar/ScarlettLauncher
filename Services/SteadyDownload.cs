using System.IO;
using System.Net;
using System.Net.Http;
using System.Net.Http.Headers;
using System.Security.Cryptography;
using System.Text;

namespace ScarlettLauncher.Services;

/// <summary>
/// Brings a file in spite of the cuts: it goes on from where it was, also in another day, and when it stops moving it does not wait forever.
/// What is not complete has a name of its own in a folder of its own, so nobody takes it for the file, and the file only appears when it is
/// whole and its SHA-256, if it is known, is right.
/// </summary>
public static class SteadyDownload
{
    private const int Attempts = 5;
    private static readonly TimeSpan Stalled = TimeSpan.FromSeconds(45), Kept = TimeSpan.FromDays(7);

    /// <summary>Where the pieces wait for the rest.</summary>
    public static string PartsFolder { get; } = Path.Combine(Path.GetTempPath(), "ScarlettLauncher-downloads");

    /// <param name="insist">Tries again a place that does not answer. Without it only a download that had begun goes on: whoever wants to play does not wait for a server that is off.</param>
    public static async Task ToFileAsync(
        HttpClient http, ReleaseAsset asset, string destination, IProgress<double>? progress, CancellationToken ct,
        bool insist = true, TimeSpan? pause = null, string? folder = null)
    {
        folder ??= PartsFolder;
        Directory.CreateDirectory(folder);
        ForgetOld(folder);
        using var part = new Part(folder, asset);
        bool old = part.Length > 0;
        while (true)
        {
            await BringAsync(http, part, progress, insist, pause, ct);
            if (part.Sha.Length == 0 || await part.IsRightAsync(ct)) break;
            part.Clear();
            // The beginning was of another day. From zero it is either right or not what was published.
            if (!old) throw new InvalidDataException($"SHA-256 mismatch: {asset.Name}");
            old = false;
        }
        part.MoveTo(destination);
    }

    private static async Task BringAsync(HttpClient http, Part part, IProgress<double>? progress, bool insist, TimeSpan? pause, CancellationToken ct)
    {
        bool begun = false;  // in this run, and then nobody changed the file in between
        for (int attempt = 1; ; attempt++)
        {
            long before = part.Length;
            try
            {
                await ContinueAsync(http, part, begun, progress, ct);
                return;
            }
            catch (Exception ex) when (!ct.IsCancellationRequested && IsPassing(ex))
            {
                // While it moves forward it is worth going on; the limit is for a server that gives nothing.
                if (part.Length > before) (attempt, begun) = (1, true);
                if (attempt >= Attempts || (!insist && !begun)) throw;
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

    private static async Task ContinueAsync(HttpClient http, Part part, bool begun, IProgress<double>? progress, CancellationToken ct)
    {
        long size = part.Asset.Size;
        if (part.Length > 0 && !begun && part.Sha.Length == 0 && part.Tag is null) part.Clear();  // nothing says that the rest is of the same file
        if (size > 0 && part.Length > size) part.Clear();
        if (size > 0 && part.Length == size) return;
        long have = part.Length;

        using var stall = CancellationTokenSource.CreateLinkedTokenSource(ct);
        stall.CancelAfter(Stalled);
        using var ask = new HttpRequestMessage(HttpMethod.Get, part.Asset.Url);
        if (have > 0)
        {
            ask.Headers.Range = new RangeHeaderValue(have, null);
            if (part.Tag is { } tag) ask.Headers.IfRange = new RangeConditionHeaderValue(tag);
        }
        using HttpResponseMessage answer = await http.SendAsync(ask, HttpCompletionOption.ResponseHeadersRead, stall.Token);
        ContentRangeHeaderValue? piece = answer.StatusCode == HttpStatusCode.PartialContent ? answer.Content.Headers.ContentRange : null;
        if (answer.StatusCode == HttpStatusCode.RequestedRangeNotSatisfiable && have > 0 && answer.Content.Headers.ContentRange?.Length == have) return;  // it was all here
        bool other = answer.StatusCode == HttpStatusCode.PartialContent && (piece?.From != have || (size > 0 && piece.Length is { } all && all != size));
        if (have > 0 && (other || answer.StatusCode == HttpStatusCode.RequestedRangeNotSatisfiable))
        {
            part.Clear();
            throw new HttpRequestException("range refused", null, HttpStatusCode.ServiceUnavailable);
        }
        answer.EnsureSuccessStatusCode();
        if (part.Sha.Length > 0 && IsAnotherFile(answer, piece is null, part))
        {
            part.Clear();
            throw new InvalidDataException($"SHA-256 mismatch: {part.Asset.Name}");  // it is known before bringing it
        }
        if (piece is null)
        {
            part.Clear();
            part.Tag = answer.Headers.ETag;
        }

        long total = size > 0 ? size : piece?.Length ?? part.Length + (answer.Content.Headers.ContentLength ?? 0);
        await using Stream input = await answer.Content.ReadAsStreamAsync(stall.Token);
        var buffer = new byte[1 << 17];
        while (true)
        {
            stall.CancelAfter(Stalled);
            int read = await input.ReadAsync(buffer, stall.Token);
            if (read == 0) break;
            if (size > 0 && part.Length + read > size)
            {
                part.Clear();
                throw new InvalidDataException($"{part.Asset.Name}: > {size}");
            }
            await part.AddAsync(buffer.AsMemory(0, read), ct);
            if (total > 0) progress?.Report(Math.Min(1, (double)part.Length / total));
        }
        if (total > 0 && part.Length < total) throw new HttpIOException(HttpRequestError.ResponseEnded, $"{part.Length} / {total}");
    }

    private static bool IsAnotherFile(HttpResponseMessage answer, bool whole, Part part) =>
        (answer.Headers.TryGetValues("X-Sha256", out IEnumerable<string>? said) && said.First().Trim() is { Length: 64 } sha && !sha.Equals(part.Sha, StringComparison.OrdinalIgnoreCase))
        || (whole && part.Asset.Size > 0 && answer.Content.Headers.ContentLength is { } length && length != part.Asset.Size);

    private static void ForgetOld(string folder)
    {
        // With the time of when they were listed: one that has just gone away would look like a very old one.
        foreach (FileInfo file in new DirectoryInfo(folder).EnumerateFiles("*.part*"))
        {
            if (DateTime.UtcNow - file.LastWriteTimeUtc <= Kept) continue;
            try { using FileStream _ = new(file.FullName, FileMode.Open, FileAccess.ReadWrite, FileShare.None, 1, FileOptions.DeleteOnClose); }
            catch (Exception ex) when (ex is IOException or UnauthorizedAccessException) { /* somebody is using it */ }
        }
    }

    /// <summary>What there is of a file, and the tag of the version that it is.</summary>
    private sealed class Part : IDisposable
    {
        private readonly string _path, _alone;
        private readonly FileStream _file;
        private readonly bool _shared;
        private EntityTagHeaderValue? _tag;
        private bool _moved;

        public Part(string folder, ReleaseAsset asset)
        {
            Asset = asset;
            string sha = (asset.Sha256 ?? "").Trim().ToLowerInvariant();
            if (sha.StartsWith("sha256:", StringComparison.Ordinal)) sha = sha["sha256:".Length..];
            Sha = sha.Length == 64 && sha.All(char.IsAsciiHexDigitLower) ? sha : "";
            string what = Sha.Length > 0 ? Sha : $"{asset.Url}|{asset.Size}";  // the same file may come from another place the next time
            string key = Convert.ToHexString(SHA256.HashData(Encoding.UTF8.GetBytes(what))).ToLowerInvariant()[..32];
            _path = Path.Combine(folder, key + ".part");
            _alone = Path.Combine(folder, $"{key}.{Guid.NewGuid():N}.part");
            try { _file = Open(_path); }
            catch (Exception ex) when (ex is IOException or UnauthorizedAccessException)
            {
                // The same file is being brought by somebody else: this one goes by itself, and leaves nothing behind.
                _shared = true;
                _path = _alone;
                _file = Open(_path);
            }
            _file.Seek(0, SeekOrigin.End);
            if (Sha.Length == 0 && File.Exists(TagPath) && EntityTagHeaderValue.TryParse(File.ReadAllText(TagPath), out EntityTagHeaderValue? tag)) _tag = tag;
        }

        public ReleaseAsset Asset { get; }
        public string Sha { get; }
        public long Length => _file.Length;
        private string TagPath => _path + ".tag";

        /// <summary>Only one that changes with each byte of the file is of use. Another day it is only needed when the SHA-256 is not known.</summary>
        public EntityTagHeaderValue? Tag
        {
            get => _tag;
            set
            {
                _tag = value is { IsWeak: false } ? value : null;
                if (Sha.Length > 0) return;
                if (_tag is null) File.Delete(TagPath);
                else File.WriteAllText(TagPath, _tag.ToString());
            }
        }

        public async Task AddAsync(ReadOnlyMemory<byte> data, CancellationToken ct) => await _file.WriteAsync(data, ct);

        public async Task<bool> IsRightAsync(CancellationToken ct)
        {
            _file.Position = 0;
            string sha = Convert.ToHexString(await SHA256.HashDataAsync(_file, ct)).ToLowerInvariant();
            _file.Seek(0, SeekOrigin.End);
            return sha == Sha;
        }

        public void Clear()
        {
            _file.SetLength(0);
            _file.Position = 0;
            Tag = null;
        }

        public void MoveTo(string destination)
        {
            // While it is still open it takes a name that nobody else looks for. With the one of before, whoever began the same file now would take it.
            _file.Flush();
            File.Delete(TagPath);
            if (!_shared) File.Move(_path, _alone);
            _moved = true;
            _file.Dispose();
            try
            {
                if (Path.GetDirectoryName(destination) is { Length: > 0 } folder) Directory.CreateDirectory(folder);
                File.Move(_alone, destination, overwrite: true);
            }
            catch
            {
                // It cannot go there, and it is whole: another try finds it under the name that it had.
                if (!_shared && !File.Exists(_path)) File.Move(_alone, _path); else File.Delete(_alone);
                throw;
            }
        }

        public void Dispose()
        {
            if (_moved) return;
            bool nothing = _file.CanRead && _file.Length == 0;
            if (!nothing && !_shared) { _file.Dispose(); return; }
            File.Delete(TagPath);
            File.Delete(_path);  // before it is let go, so that it is still the one of this download
            _file.Dispose();
        }

        private static FileStream Open(string path) => new(path, FileMode.OpenOrCreate, FileAccess.ReadWrite, FileShare.Delete, 1 << 16, FileOptions.Asynchronous);
    }
}
