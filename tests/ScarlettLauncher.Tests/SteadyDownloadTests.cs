using System.IO;
using System.Net;
using System.Net.Http;
using System.Net.Http.Headers;
using System.Security.Cryptography;
using ScarlettLauncher.Services;
using Xunit;

namespace ScarlettLauncher.Tests;

/// <summary>Downloads that are cut in the middle, today or another day, against sites that are not always honest.</summary>
public sealed class SteadyDownloadTests : IDisposable
{
    private readonly string _dir = Directory.CreateDirectory(Path.Combine(Path.GetTempPath(), $"sl-steady-{Guid.NewGuid():N}")).FullName;
    private readonly byte[] _whole = RandomNumberGenerator.GetBytes(300_000);

    public void Dispose() => Directory.Delete(_dir, recursive: true);

    private string Parts => Path.Combine(_dir, "parts");
    private string Target => Path.Combine(_dir, "out", "file.zip");
    private string[] Left => Directory.Exists(Parts) ? Directory.GetFiles(Parts) : [];
    private static string Sha(byte[] data) => Convert.ToHexString(SHA256.HashData(data)).ToLowerInvariant();

    /// <summary>A site with Range that closes the connection after some bytes, as many times as it is told.</summary>
    private sealed class Site
    {
        public byte[] Data = [];
        public string? Tag;
        public int CutsAfter, Cuts;
        public bool KnowsRange = true;
        public HttpStatusCode? Fails;
        public bool GoneAfterTheCut;
        public List<(long? From, string? IfRange)> Asked { get; } = [];
        public HttpClient Client { get; }

        public Site() => Client = new FakeSite(Answer).Client;

        private HttpResponseMessage Answer(HttpRequestMessage ask)
        {
            long? from = ask.Headers.Range?.Ranges.First().From;
            lock (Asked) Asked.Add((from, ask.Headers.IfRange?.EntityTag?.Tag));
            if (GoneAfterTheCut && Cuts <= 0) return new HttpResponseMessage(HttpStatusCode.NotFound);
            if (Fails is { } code) return new HttpResponseMessage(code);
            bool piece = KnowsRange && from is not null && (ask.Headers.IfRange is null || ask.Headers.IfRange.EntityTag?.Tag == Tag);
            byte[] data = piece ? Data[(int)from!.Value..] : Data;
            Stream body = Cuts-- > 0 ? new CutStream(data, CutsAfter) : new MemoryStream(data);
            var answer = new HttpResponseMessage(piece ? HttpStatusCode.PartialContent : HttpStatusCode.OK) { Content = new StreamContent(body) };
            answer.Content.Headers.ContentLength = data.Length;
            if (piece) answer.Content.Headers.ContentRange = new ContentRangeHeaderValue(from!.Value, Data.Length - 1, Data.Length);
            if (Tag is not null) answer.Headers.ETag = new EntityTagHeaderValue(Tag);
            return answer;
        }

        private sealed class CutStream(byte[] data, int after) : MemoryStream(data)
        {
            public override ValueTask<int> ReadAsync(Memory<byte> buffer, CancellationToken ct = default) =>
                Position >= after ? throw new HttpIOException(HttpRequestError.ResponseEnded) : base.ReadAsync(buffer[..(int)Math.Min(buffer.Length, after - Position)], ct);
        }
    }

    private Task BringAsync(Site site, string? sha = null, long size = 0, bool insist = true, CancellationToken ct = default) =>
        SteadyDownload.ToFileAsync(site.Client, new ReleaseAsset("file.zip", "https://e.org/file.zip", size, sha), Target, null, ct, insist, TimeSpan.Zero, Parts);

    [Theory]
    [InlineData(true)]
    [InlineData(false)]
    public async Task ManyCuts_AndTheFileIsWhole(bool insist)
    {
        var site = new Site { Data = _whole, Tag = "\"v1\"", CutsAfter = 70_000, Cuts = 4 };
        await BringAsync(site, Sha(_whole), insist: insist);
        Assert.Equal(_whole, File.ReadAllBytes(Target));
        Assert.Equal([null, 70_000, 140_000, 210_000, 280_000], site.Asked.Select(a => a.From));
        Assert.Empty(Left);
    }

    /// <summary>The site cuts and is not there any more, as when the player closes the launcher.</summary>
    private async Task LeaveHalfAsync(Site site, string? sha, int bytes)
    {
        (site.CutsAfter, site.Cuts, site.GoneAfterTheCut) = (bytes, 1, true);
        await Assert.ThrowsAsync<HttpRequestException>(() => BringAsync(site, sha));
        Assert.False(File.Exists(Target));
        Assert.Equal(bytes, new FileInfo(Assert.Single(Left, f => f.EndsWith(".part", StringComparison.Ordinal))).Length);
        site.GoneAfterTheCut = false;
        site.Asked.Clear();
    }

    [Theory]
    [InlineData(true)]
    [InlineData(false)]
    public async Task AnotherDay_ItGoesOn(bool knowsSha)
    {
        string? sha = knowsSha ? Sha(_whole) : null;
        var site = new Site { Data = _whole, Tag = "\"v1\"" };
        await LeaveHalfAsync(site, sha, 100_000);

        await BringAsync(site, sha);

        Assert.Equal(_whole, File.ReadAllBytes(Target));
        Assert.Equal((100_000, knowsSha ? null : "\"v1\""), Assert.Single(site.Asked));
        Assert.Empty(Left);
    }

    [Theory]
    [InlineData("\"v2\"", false)]   // the site says that it is another version
    [InlineData(null, false)]       // it does not say anything, and then nothing is taken for granted
    [InlineData("\"v1\"", true)]    // it lies, and the digest finds it out
    public async Task AnotherVersion_IsNeverMixedWithTheOld(string? tag, bool knowsSha)
    {
        byte[] now = RandomNumberGenerator.GetBytes(280_000);
        var site = new Site { Data = _whole, Tag = "\"v1\"" };
        await LeaveHalfAsync(site, knowsSha ? Sha(now) : null, 100_000);

        (site.Data, site.Tag) = (now, tag);
        await BringAsync(site, knowsSha ? Sha(now) : null);

        Assert.Equal(now, File.ReadAllBytes(Target));
        Assert.Empty(Left);
    }

    [Fact]
    public async Task ASiteWithoutRange_StartsAgain()
    {
        var site = new Site { Data = _whole, KnowsRange = false, CutsAfter = 100_000, Cuts = 2 };
        await BringAsync(site, Sha(_whole), _whole.Length);
        Assert.Equal(_whole, File.ReadAllBytes(Target));
    }

    [Fact]
    public async Task WhatIsNotTheFile_NeverAppears()
    {
        var site = new Site { Data = _whole };
        File.WriteAllText(Path.Combine(Directory.CreateDirectory(Path.GetDirectoryName(Target)!).FullName, "file.zip"), "the one before");
        await Assert.ThrowsAsync<InvalidDataException>(() => BringAsync(site, Sha([1, 2, 3])));
        Assert.Single(site.Asked);
        await Assert.ThrowsAsync<InvalidDataException>(() => BringAsync(site, size: 1000));  // it does not stop where it said
        await Assert.ThrowsAsync<InvalidDataException>(() => BringAsync(new Site { Data = [1, 2] }, Sha(_whole), _whole.Length));
        Assert.Equal("the one before", File.ReadAllText(Target));
        Assert.Empty(Left);
    }

    [Fact]
    public async Task APlaceThatIsOff_IsOnlyWaitedForWhenThereIsNoHurry()
    {
        var site = new Site { Fails = HttpStatusCode.BadGateway };
        await Assert.ThrowsAsync<HttpRequestException>(() => BringAsync(site, insist: false));
        Assert.Single(site.Asked);
        site.Asked.Clear();
        await Assert.ThrowsAsync<HttpRequestException>(() => BringAsync(site));
        Assert.Equal(5, site.Asked.Count);
        Assert.Empty(Left);
    }

    [Fact]
    public async Task TwoAtTheSameTime_DoNotBreakEachOther()
    {
        var site = new Site { Data = _whole };
        string other = Path.Combine(_dir, "other.zip");
        await Task.WhenAll(
            Task.Run(() => BringAsync(site, Sha(_whole))),
            Task.Run(() => SteadyDownload.ToFileAsync(site.Client, new ReleaseAsset("o", "https://e.org/file.zip", 0, Sha(_whole)), other, null, default, pause: TimeSpan.Zero, folder: Parts)));
        Assert.Equal(_whole, File.ReadAllBytes(Target));
        Assert.Equal(_whole, File.ReadAllBytes(other));
        Assert.Empty(Left);
    }

    /// <summary>Each one ends while the others begin, and that is when one could take the file that another was about to move.</summary>
    [Fact]
    public async Task ManyOfTheSame_EndAndBeginAtTheSameTime()
    {
        var site = new Site { Data = _whole };
        await Task.WhenAll(Enumerable.Range(0, 6).Select(i => Task.Run(async () =>
        {
            string mine = Path.Combine(_dir, $"{i}.zip");
            for (int round = 0; round < 40; round++)
            {
                await SteadyDownload.ToFileAsync(site.Client, new ReleaseAsset("o", "https://e.org/file.zip", 0, Sha(_whole)), mine, null, default, pause: TimeSpan.Zero, folder: Parts);
                Assert.Equal(_whole, File.ReadAllBytes(mine));
            }
        })));
        Assert.Empty(Left);
    }

    [Fact]
    public async Task WhatNobodyCameBackFor_IsForgotten()
    {
        string old = Path.Combine(Directory.CreateDirectory(Parts).FullName, "x.part"), recent = Path.Combine(Parts, "y.part");
        File.WriteAllText(old, "x");
        File.WriteAllText(recent, "y");
        File.SetLastWriteTimeUtc(old, DateTime.UtcNow.AddDays(-8));
        await BringAsync(new Site { Data = _whole });
        Assert.Equal([recent], Left);
    }
}
