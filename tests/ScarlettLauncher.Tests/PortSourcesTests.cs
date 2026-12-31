using System.IO;
using System.IO.Compression;
using System.Net;
using System.Net.Http;
using System.Net.Http.Headers;
using System.Text;
using ScarlettLauncher.Services;
using Xunit;

namespace ScarlettLauncher.Tests;

/// <summary>Where ports are published, what those sites answer, and how a package becomes an installed port.</summary>
public sealed class PortSourcesTests : IDisposable
{
    private readonly string _dir = Directory.CreateTempSubdirectory("scarlett-ports-").FullName;
    private const string Rid = "z3ULDktgDAGeQZNxJa1e6gfoNzFzt";

    public void Dispose() => Directory.Delete(_dir, recursive: true);

    [Theory]
    [InlineData("DKSus17/Suspect", RepoHostKind.GitHub, "github.com", "", "DKSus17/Suspect")]
    [InlineData("https://github.com/DKSus17/Suspect/releases/tag/v1", RepoHostKind.GitHub, "github.com", "", "DKSus17/Suspect")]
    [InlineData("git.gtahub.st/ClemEsBot1/vodka-continued", RepoHostKind.Forgejo, "git.gtahub.st", "", "ClemEsBot1/vodka-continued")]
    [InlineData("https://victorybogdy.xyz/git/victory-bogdy/victory-bogdy", RepoHostKind.Forgejo, "victorybogdy.xyz", "/git", "victory-bogdy/victory-bogdy")]
    [InlineData("gitlab.com/voidopcode0x/vilocity", RepoHostKind.GitLab, "gitlab.com", "", "voidopcode0x/vilocity")]
    [InlineData("https://codeberg.org/a/b.git", RepoHostKind.Forgejo, "codeberg.org", "", "a/b")]
    [InlineData("rad:" + Rid + "@oak.radicle.garden", RepoHostKind.Radicle, "oak.radicle.garden", "", "rad:" + Rid)]
    [InlineData("https://radicle.network/nodes/iris.radicle.network/rad:" + Rid, RepoHostKind.Radicle, "iris.radicle.network", "", "rad:" + Rid)]
    public void AnAddressIsUnderstoodInEveryFormPeopleWriteIt(string text, RepoHostKind kind, string host, string basePath, string slug)
    {
        RepoSource source = Assert.IsType<RepoSource>(RepoSource.Parse(text));
        Assert.Equal((kind, host, basePath, slug), (source.Kind, source.Host, source.BasePath, source.Slug));
        Assert.Equal(source.Key, RepoSource.Parse(source.ToString())!.Key);
    }

    [Theory]
    [InlineData("")]
    [InlineData("suspect")]
    [InlineData("http://git.example.org/a/b")]
    [InlineData("localhost/a/b")]
    [InlineData("127.0.0.1/a/b")]
    [InlineData("192.168.1.10/a/b")]
    [InlineData("[::1]/a/b")]
    [InlineData("router.lan/a/b")]
    [InlineData("git.example.org:8080/a/b")]
    [InlineData("user@git.example.org/a/b")]
    [InlineData("git.example.org/../b")]
    [InlineData("rad:nope@iris.radicle.network")]
    public void AnAddressThatIsNotAPublicRepositoryIsRefused(string text) => Assert.Null(RepoSource.Parse(text));

    [Fact]
    public void TheThreeKindsOfAnswerGiveTheSameReleases()
    {
        ReleaseInfo github = Assert.Single(ReleaseParser.Parse(RepoHostKind.Forgejo, """
            [{"tag_name":"v2","draft":true,"assets":[]},
             {"tag_name":"v1","name":"One","published_at":"2026-12-30T10:00:00Z","prerelease":true,
              "assets":[{"name":"a.zip","size":5,"browser_download_url":"https://x.org/a.zip","digest":"sha256:ab"},
                        {"name":"b.zip","size":5,"browser_download_url":"http://x.org/b.zip"}]}]
            """));
        Assert.True(github.Prerelease);
        Assert.Equal(("a.zip", "ab"), (Assert.Single(github.Assets).Name, github.Assets[0].Sha256));

        ReleaseInfo gitlab = Assert.Single(ReleaseParser.Parse(RepoHostKind.GitLab, """
            [{"tag_name":"v3","released_at":"2026-12-30T10:00:00Z","assets":{"links":[{"name":"c.zip","url":"https://gitlab.com/c.zip"}]}}]
            """));
        Assert.Equal("https://gitlab.com/c.zip", Assert.Single(gitlab.Assets).Url);
    }

    [Fact]
    public void InRadicleOnlyWhatTheOwnersPublishCounts()
    {
        static string Release(string tag, string who, string extra = "") => $$"""
            {"tagName":"{{tag}}","createdAt":1798700000,"creator":{"id":"{{who}}"},"artifacts":[
              {"name":"port.zip","author":{"id":"{{who}}"},"redactions":[{{extra}}],"metadata":{"sizeBytes":9},
               "locations":[{"user":{"id":"other"},"url":"https://evil.example/port.zip"},{"user":{"id":"{{who}}"},"url":"https://dl.example.org/port.zip"}]}]}
            """;
        string json = $$"""{"delegates":[{"id":"owner"}],"releases":[{{Release("v1", "owner")}},{{Release("v2", "stranger")}},{{Release("v3", "owner", "{}")}}]}""";

        IReadOnlyList<ReleaseInfo> list = ReleaseParser.Parse(RepoHostKind.Radicle, json);

        Assert.Equal(["v1", "v3"], list.Select(r => r.Tag).Order());
        Assert.Equal("https://dl.example.org/port.zip", Assert.Single(list.Single(r => r.Tag == "v1").Assets).Url);
        Assert.Empty(list.Single(r => r.Tag == "v3").Assets);
    }

    [Fact]
    public async Task ReleasesAreKeptSoASiteThatStopsAnsweringDoesNotEmptyTheList()
    {
        var source = RepoSource.Parse("a/b")!;
        var site = new FakeSite(_ => Json("""[{"tag_name":"v1","published_at":"2026-12-30T10:00:00Z","assets":[]}]"""));
        Assert.Equal("v1", Assert.Single(await new RepoReleases(site.Client, _dir).GetAsync(source, force: false, default)).Tag);
        Assert.Contains("api.github.com/repos/a/b/releases", Assert.Single(site.Asked));

        // Another start of the launcher, with the answer already old.
        foreach (string file in Directory.GetFiles(_dir))
            File.WriteAllText(file, File.ReadAllText(file).Replace($"\"At\":\"{DateTimeOffset.UtcNow.Year}", "\"At\":\"2020"));
        var limited = new FakeSite(_ => new HttpResponseMessage(HttpStatusCode.Forbidden));
        Assert.Equal("v1", Assert.Single(await new RepoReleases(limited.Client, _dir).GetAsync(source, force: true, default)).Tag);
        Assert.Single(limited.Asked);
    }

    [Theory]
    [InlineData(HttpStatusCode.NotFound, RepoProblem.Gone)]
    [InlineData(HttpStatusCode.UnavailableForLegalReasons, RepoProblem.TakenDown)]
    [InlineData(HttpStatusCode.TooManyRequests, RepoProblem.RateLimited)]
    [InlineData(HttpStatusCode.BadGateway, RepoProblem.Unreachable)]
    public async Task WhatWentWrongIsToldApart(HttpStatusCode code, RepoProblem problem)
    {
        var releases = new RepoReleases(new FakeSite(_ => new HttpResponseMessage(code)).Client, _dir);
        var error = await Assert.ThrowsAsync<RepoUnavailableException>(() => releases.GetAsync(RepoSource.Parse("a/b")!, false, default));
        Assert.Equal(problem, error.Problem);
    }

    [Fact]
    public async Task ARadicleSeedThatFailsIsReplacedByAnother()
    {
        var site = new FakeSite(ask => ask.RequestUri!.Host == "oak.radicle.garden" ? new HttpResponseMessage(HttpStatusCode.ServiceUnavailable)
            : Json(ask.RequestUri.AbsolutePath.EndsWith("/releases") ? "[]" : """{"delegates":[]}"""));
        Assert.Empty(await new RepoReleases(site.Client, _dir).GetAsync(RepoSource.Parse($"rad:{Rid}@oak.radicle.garden")!, false, default));
        Assert.Contains(site.Asked, u => u.Contains("iris.radicle.network"));
    }

    [Fact]
    public async Task ThePlaceThatAnswersIsUsedAndOnlyWhatCanBeInstalledIsListed()
    {
        var port = new RunnerProfile { Id = "x", Name = "X", Source = "git.example.org/a/x", Mirrors = ["a/x"], AssetRegex = @"^x-win64\.zip$" };
        var site = new FakeSite(ask => ask.RequestUri!.Host != "api.github.com" ? new HttpResponseMessage(HttpStatusCode.BadGateway) : Json("""
            [{"tag_name":"v3-linux","published_at":"2026-12-31T00:00:00Z","assets":[{"name":"x-linux.tar.gz","size":1,"browser_download_url":"https://e.org/l"}]},
             {"tag_name":"v2-beta","prerelease":true,"published_at":"2026-12-30T00:00:00Z","assets":[{"name":"x-win64.zip","size":1,"browser_download_url":"https://e.org/2"}]},
             {"tag_name":"v1","published_at":"2026-12-29T00:00:00Z","assets":[{"name":"x-win64.zip","size":1,"browser_download_url":"https://e.org/1"}]}]
            """));
        IReadOnlyList<ReleaseInfo> list = await LarpInstaller.ListRecentReleasesAsync(port, 5, default, releases: new RepoReleases(site.Client, _dir));
        Assert.Equal("v1", Assert.Single(list).Tag);
    }

    [Fact]
    public async Task ADownloadThatFallsGoesOnFromWhereItWas()
    {
        byte[] whole = [.. Enumerable.Range(0, 5000).Select(i => (byte)i)];
        var site = new FakeSite(ask =>
        {
            long from = ask.Headers.Range?.Ranges.First().From ?? 0;
            int until = from == 0 ? 2000 : whole.Length;
            var answer = new HttpResponseMessage(from == 0 ? HttpStatusCode.OK : HttpStatusCode.PartialContent) { Content = new ByteArrayContent(whole[(int)from..until]) };
            if (from > 0) answer.Content.Headers.ContentRange = new ContentRangeHeaderValue(from, whole.Length - 1, whole.Length);
            return answer;
        });
        string file = Path.Combine(_dir, "port.zip");
        await PortDownloader.DownloadAsync(new ReleaseAsset("port.zip", "https://e.org/port.zip", whole.Length, null), file, null, default, site.Client, TimeSpan.Zero);
        Assert.Equal(whole, File.ReadAllBytes(file));
        Assert.Equal(2, site.Asked.Count);
    }

    [Fact]
    public async Task ADownloadTheSiteRefusesIsNotRepeated()
    {
        var site = new FakeSite(_ => new HttpResponseMessage(HttpStatusCode.NotFound));
        await Assert.ThrowsAsync<HttpRequestException>(() => PortDownloader.DownloadAsync(
            new ReleaseAsset("p", "https://e.org/p", 5, null), Path.Combine(_dir, "p"), null, default, site.Client, TimeSpan.Zero));
        Assert.Single(site.Asked);
    }

    [Fact]
    public void AFileCutInPiecesIsPutTogetherInOrder()
    {
        ReleaseAsset[] all = [.. new[] { "p.zip.002", "p.zip.001", "p.zip.010", "q.zip.001", "p.zip.001.sha256" }.Select(n => new ReleaseAsset(n, "https://e.org", 1, null))];
        Assert.Equal(["p.zip.001", "p.zip.002", "p.zip.010"], PortPackage.PartsOf(all[1], all).Select(a => a.Name));
        Assert.Single(PortPackage.PartsOf(new ReleaseAsset("p.zip", "https://e.org", 1, null), all));
    }

    [Fact]
    public void APackageMadeWithBackslashesKeepsItsFoldersAndTheThingsOfThePlayer()
    {
        string zip = Path.Combine(_dir, "vcrr.zip"), root = Path.Combine(_dir, "Vcrr");
        Zip(zip, (@"VCRR\bin\vcrr.exe", "new"), (@"VCRR\mods\mine.asi", "theirs"), (@"VCRR\vcrr-launcher.exe", "launcher"));
        Directory.CreateDirectory(Path.Combine(root, "mods"));
        File.WriteAllText(Path.Combine(root, "mods", "mine.asi"), "mine");

        RunnerArchive.ExtractForProfile(PortDefinitions.Current().First(p => p.Id == "vcrr"), _dir, root, zip, new Progress<string>());

        Assert.Equal("new", File.ReadAllText(Path.Combine(root, "bin", "vcrr.exe")));
        Assert.True(File.Exists(Path.Combine(root, "vcrr-launcher.exe")));
        Assert.Equal("mine", File.ReadAllText(Path.Combine(root, "mods", "mine.asi")));
    }

    [Theory]
    [InlineData("../out.exe")]
    [InlineData(@"..\out.exe")]
    [InlineData("a/../../PortX/out.exe")]
    public void APackageCannotWriteOutsideItsFolder(string entry)
    {
        string zip = Path.Combine(_dir, "bad.zip");
        Zip(zip, ("ok.txt", "ok"), (entry, "bad"));
        Assert.Throws<InvalidDataException>(() => RunnerArchive.ExtractForProfile(
            new RunnerProfile { Id = "p", Subfolder = "Port" }, _dir, Path.Combine(_dir, "Port"), zip, new Progress<string>()));
    }

    [Fact]
    public void APortThatIsOneProgramTakesItsPlaceAndAPageDoesNot()
    {
        RunnerProfile darner = PortDefinitions.Current().First(p => p.Id == "darner");
        string temp = Path.Combine(_dir, "t"), root = Path.Combine(_dir, "Darner");
        File.WriteAllText(temp, "<html>");
        Assert.Throws<InvalidDataException>(() => PortPackage.PlaceProgram(darner, root, temp, "darner.exe", new Progress<string>()));
        File.WriteAllText(temp, "MZ program");
        PortPackage.PlaceProgram(darner, root, temp, "darner.exe", new Progress<string>());
        Assert.True(File.Exists(Path.Combine(root, "darner.exe")));
    }

    [Fact]
    public async Task APortNobodyDescribedIsStartedByWhatItsProgramSays()
    {
        string root = Path.Combine(_dir, "New");
        Directory.CreateDirectory(Path.Combine(root, "bin"));
        string names = string.Join('\0', new[] { "GAME_DIR", "CACHE_DIR", "UPSCALER", "HDR", "LOG", "DATA_DIR", "MODS", "TRAINER", "FRAME_RATE", "RESOLUTION", "CONTROLS", "PROMPTS", "REFLEX" }
            .Select(n => $"NEWVI_{n}"));
        byte[] program = new byte[5 * 1024 * 1024];
        Encoding.ASCII.GetBytes($"MZ\0run \0--execute\0{names}\0").CopyTo(program, 0);
        File.WriteAllBytes(Path.Combine(root, "bin", "engine.exe"), program);
        File.WriteAllText(Path.Combine(root, "New Launcher.exe"), "MZ");
        RunnerProfile port = RunnerCatalog.CreateCustom("New", RepoSource.Parse("a/new")!);

        await PortPackage.DescribeAsync(port, root, new Progress<string>(), default);

        Assert.Equal((@"bin\engine.exe", "New Launcher.exe", "NEWVI", true), (port.ExeRelativePath, port.LauncherRelativePath, port.EnvPrefix, port.IsLarpCompatible));
    }

    [Theory]
    [InlineData("wingvin", "WingVIn.exe", @"engine\core.dll")]
    [InlineData("merlin", @"runner\bin\merlin.exe", @"runner\bin\D3D12\D3D12Core.dll")]
    [InlineData("palmline", "palmline.exe", @"Palmline-Launcher\Palmline-Launcher.exe")]
    public async Task AFolderBroughtByHandIsRecognisedAndComesWhole(string id, string program, string other)
    {
        string from = Path.Combine(_dir, "from"), to = Path.Combine(_dir, "ports");
        foreach (string name in new[] { program, other, @"mods\mine.asi" })
        {
            Directory.CreateDirectory(Path.GetDirectoryName(Path.Combine(from, name))!);
            File.WriteAllText(Path.Combine(from, name), "MZ");
        }
        IReadOnlyList<RunnerProfile> catalog = RunnerCatalog.BuiltInRunners();
        PortImportInspection found = await PortImportService.InspectSourceFolderAsync(from, catalog, default);
        Assert.Equal(id, found.SuggestedTargetPortId);

        RunnerProfile port = catalog.First(p => p.Id == id);
        var config = new AppConfig { RunnerDir = to, GameDir = _dir };
        await PortImportService.ImportAsync(new PortImportOptions(found, port, true, true, false, false, false, false), config,
            new Progress<PortImportProgress>(), new Progress<string>(), default);

        string root = LarpInstaller.RunnerRootDir(port, config);
        Assert.True(File.Exists(Path.Combine(root, program)));
        Assert.True(File.Exists(Path.Combine(root, other)));
        Assert.False(Directory.Exists(Path.Combine(root, "mods")));
        Assert.True(LarpInstaller.IsInstalled(port, config));
    }

    private static void Zip(string path, params (string Name, string Text)[] entries)
    {
        using ZipArchive archive = ZipFile.Open(path, ZipArchiveMode.Create);
        foreach ((string name, string text) in entries)
        {
            using var writer = new StreamWriter(archive.CreateEntry(name).Open());
            writer.Write(text);
        }
    }

    private static HttpResponseMessage Json(string text) => new(HttpStatusCode.OK) { Content = new StringContent(text) };
}

/// <summary>A site that answers what the test says and remembers what it was asked.</summary>
internal sealed class FakeSite : HttpMessageHandler
{
    private readonly Func<HttpRequestMessage, HttpResponseMessage> _answer;
    public List<string> Asked { get; } = [];
    public HttpClient Client { get; }

    public FakeSite(Func<HttpRequestMessage, HttpResponseMessage> answer)
    {
        _answer = answer;
        Client = new HttpClient(this);
    }

    protected override Task<HttpResponseMessage> SendAsync(HttpRequestMessage request, CancellationToken cancellationToken)
    {
        lock (Asked) Asked.Add(request.RequestUri!.ToString());
        return Task.FromResult(_answer(request));
    }
}
