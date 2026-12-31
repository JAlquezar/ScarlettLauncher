using System.Diagnostics;
using System.IO;
using System.Net;
using System.Net.Http;
using System.Text;
using System.Text.RegularExpressions;
using ScarlettLauncher.Services;
using Xunit;

namespace ScarlettLauncher.Tests;

/// <summary>The list of ports, the ranking of PortWatch, and what each port is started with.</summary>
public sealed class PortBoardTests : IDisposable
{
    private readonly string _dir = Directory.CreateTempSubdirectory("scarlett-board-").FullName;

    public void Dispose() => Directory.Delete(_dir, recursive: true);

    private static RunnerProfile Port(string id) => RunnerCatalog.BuiltInRunners().First(p => p.Id == id);

    // ---------------------------------------------------------------- catalog

    [Fact]
    public void EveryPortOfTheListCanBeInstalledOrSaysWhyNot()
    {
        IReadOnlyList<RunnerProfile> ports = PortDefinitions.Current();
        var all = RunnerCatalog.BuiltInRunners();
        Assert.Equal(all.Count, all.Select(p => p.Id).Distinct(StringComparer.OrdinalIgnoreCase).Count());
        Assert.Equal(all.Count, all.Select(p => p.Subfolder).Distinct(StringComparer.OrdinalIgnoreCase).Count());
        foreach (RunnerProfile port in ports)
        {
            Assert.NotNull(port.Repo);
            Assert.All(port.Mirrors, m => Assert.NotNull(RepoSource.Parse(m)));
            Assert.All(port.Runtimes, r => Assert.Contains(r, new[] { "agility", "sdl3", "dlss", "dlss-rr", "streamline", "fsr", "xess" }));
            Assert.Equal(port.ManualReason.Length == 0, port.HasReleases);
            if (port.HasReleases) _ = new Regex(port.AssetRegex.Length > 0 ? port.AssetRegex : throw new InvalidDataException(port.Id));
            Assert.True(port.IsLarpCompatible ? port.ExeRelativePath.Length > 0 && port.EnvPrefix.Length > 0
                : port.LauncherRelativePath.Length > 0 || port.ManualReason.Length > 0, port.Id);
            Assert.Contains(port.LaunchKind, new[] { "larp", "launcher" });
        }
        Assert.Contains(ports, p => p.Id == RunnerCatalog.DefaultRunnerId);
    }

    [Theory]
    [InlineData("vodka-continued", "vodka-continued-win64.zip", "vodka-continued-linux-x86_64.tar.gz")]
    [InlineData("suspect", "Suspect-Classic-3.2.1.zip", "Suspect-Native-3.3.0.exe")]
    [InlineData("darner", "darner.exe", "darner-linux")]
    [InlineData("mandy", "mandy-win64.zip", "SHA256SUMS.txt")]
    [InlineData("clancy", "Clancy-2.1.0.zip", "Clancy-2.1.0.zip.sha256")]
    [InlineData("victory-bogdy", "VIctory-Bogdy-Launcher.exe", "victory-linux.AppImage")]
    [InlineData("coroq", "Coroq-windows-x64.zip", "SHA256SUMS.txt")]
    [InlineData("vcrr", "vcrr-0.7.6-windows-nvidia-FULL.zip", "vcrr-0.7.6-windows-nvidia-UPDATE.zip")]
    [InlineData("revive", "ReVIve-AMD-dev-812.zip", "ReVIve-linux.tar.gz")]
    public void TheRightFileOfEachReleaseIsChosen(string id, string right, string other)
    {
        ReleaseAsset[] files = [.. new[] { other, right }.Select(n => new ReleaseAsset(n, "https://e.org/" + n, 1, null))];
        var release = new ReleaseInfo("v1", "v1", DateTimeOffset.UtcNow, false, files);
        Assert.Equal(right, LarpInstaller.SelectAsset(Port(id), release, isUpdate: false)?.Name);
        Assert.Null(LarpInstaller.SelectAsset(Port(id), release with { Assets = [files[0]] }, isUpdate: false));
    }

    [Fact]
    public void ThePublishedCatalogSaysTheSameAsTheProgram()
    {
        string published = File.ReadAllText(Path.Combine(FindRepoRoot(), "catalog", "ports.json")).Replace("\r\n", "\n");
        Assert.Equal(RunnerCatalog.ToJson(PortDefinitions.Current()), published);
        Assert.Equal(RunnerCatalog.ToJson(PortDefinitions.Current()), RunnerCatalog.ToJson(RunnerCatalog.ParseCatalogJson(published)));
    }

    [Fact]
    public void ACatalogFromOutsideCannotPointOutOfTheFolderOfThePorts()
    {
        IReadOnlyList<RunnerProfile> read = RunnerCatalog.ParseCatalogJson("""
            {"runners":[{"Id":"ok","Subfolder":"Ok"},{"Id":"up","Subfolder":"..\\x"},{"Id":"abs","ExeRelativePath":"C:\\Windows\\cmd.exe"},{"Id":"mid","LauncherRelativePath":"a/../../b.exe"}]}
            """);
        Assert.Equal("ok", Assert.Single(read).Id);
    }

    [Fact]
    public void ARetiredPortIsOnlyShownToWhoHasIt()
    {
        var config = new AppConfig { RunnerDir = _dir, ActiveRunnerId = "vodka-nvidia" };
        IReadOnlyList<RunnerProfile> all = RunnerCatalog.BuiltInRunners();
        Assert.DoesNotContain(RunnerCatalog.Visible(all, config), p => p.Retired);
        Assert.Equal(RunnerCatalog.DefaultRunnerId, RunnerCatalog.ResolveActive(config, all).Id);

        Install(Port("vodka-nvidia"));
        Assert.Contains(RunnerCatalog.Visible(all, config), p => p.Id == "vodka-nvidia");
        Assert.Equal("vodka-nvidia", RunnerCatalog.ResolveActive(config, all).Id);
        Assert.False(Port("vodka-nvidia").HasReleases);
    }

    // ---------------------------------------------------------------- ranking

    private const string Builds = """
        {"builds":[
         {"id":"vodka-continued","name":"vodka-continued","repo":"codefloe.com/ClemEsBot1/vodka-continued","status":"testing",
          "about":{"devs":[{"name":"ClemEsBot1"}],"body":"# T\n\nIt **goes** on from [VODKA](https://x.org), with fewer freezes.","iconUrl":"https://i.org/a.png","platforms":["Windows"],"gpus":["AMD","NVIDIA"]}},
         {"id":"pengvin","name":"PengVIn","repo":"rad:z2K8fticzSEZb5PF9YDFk2GHY3V3b@iris.radicle.network","status":"testing"},
         {"id":"suspect","name":"Suspect","repo":"DKSus17/Suspect","status":"testing"},
         {"id":"polka","name":"Polka","repo":"polka-port/polka","status":"testing","about":{"gpus":["NVIDIA"],"platforms":["Windows"]}},
         {"id":"same","name":"Suspect again","repo":"https://github.com/dksus17/suspect","status":"testing"},
         {"id":"larpcity","name":"LarpCity","repo":"rad:z2nvNqdyYH5xcH1zYiBKDdUS7C2cn@iris.radicle.network","status":"testing"},
         {"id":"boxon","name":"Boxon","repo":"a/boxon","status":"testing","about":{"platforms":["Linux"]}},
         {"id":"old","name":"Old","repo":"a/old","status":"retired"},
         {"id":"nowhere","name":"Nowhere","repo":null,"status":"testing"}]}
        """;

    private const string Measures = """
        {"updated":"2026-12-31T20:52:31Z","builds":{
         "vodka-continued":{"lab":{"score":96.9},"gta":{"fps":30,"vramGb":11,"ramGb":12},"fpsMedian":30,"testers":210,"worksShare":0.99,"crashesPerHour":0.05,
           "filters":{"AMD":{"lab":{"score":96.9},"fpsMedian":35,"testers":43},"NVIDIA":{"fpsMedian":29,"testers":167},"NVIDIA+Windows":{"fpsMedian":31,"testers":150}}},
         "pengvin":{"lab":{"score":98.6},"testers":300},"suspect":{"lab":{"score":97.2},"testers":90},"polka":{"lab":{"score":30},"testers":4},
         "same":{"lab":{"score":20}},"larpcity":{"lab":{"score":99}},"boxon":{"lab":{"score":99}},"old":{"lab":{"score":99}},"nowhere":{"lab":{"score":99}}}}
        """;

    private static LabSnapshot Lab() => PortWatchLab.Parse(Builds, Measures, DateTimeOffset.UtcNow);

    [Fact]
    public void ThePortWatchAnswersAreReadWithTheNumbersOfThisMaker()
    {
        LabPort vodka = Lab().Find("vodka-continued")!;
        Assert.Equal("It goes on from VODKA, with fewer freezes.", vodka.About);
        Assert.Equal(("ClemEsBot1", 96.9, 11d), (vodka.Developer, vodka.Everyone.Score, vodka.Everyone.VramGb));
        Assert.Equal((31d, true), (vodka.For("NVIDIA").Numbers.Fps, vodka.For("NVIDIA").OfThisMaker));
        Assert.Equal(35d, vodka.For("AMD").Numbers.Fps);
        Assert.Equal((30d, false), (vodka.For("Intel").Numbers.Fps, vodka.For("Intel").OfThisMaker));
    }

    [Fact]
    public void TheRankingJoinsWhatIsKnownWithWhatIsNew()
    {
        IReadOnlyList<PortRow> rows = PortBoard.Build(RunnerCatalog.BuiltInRunners(), Lab(), "NVIDIA", p => p.Id == "suspect");
        Assert.Equal(["pengvin", "suspect", "vodka-continued", "custom-polka-port-polka"], rows.Take(4).Select(r => r.Port.Id));
        Assert.Equal([1, 2, 3, 4], rows.Take(4).Select(r => r.Place!.Value));
        Assert.False(rows[3].InCatalog);
        Assert.Equal("NVIDIA", rows[3].Port.GpuTag);
        Assert.All(rows.Skip(4), r => Assert.Null(r.Place));
        Assert.DoesNotContain(rows, r => r.Port.Name is "LarpCity" or "Boxon" or "Old" or "Nowhere" or "Suspect again" || r.Port.Retired);

        Assert.DoesNotContain(PortBoard.Select(rows, PortFilter.MyGpu, PortOrder.Score, ""), r => r.Port.Id is "pengvin" or "wingvin");
        Assert.Equal("suspect", Assert.Single(PortBoard.Select(rows, PortFilter.Installed, PortOrder.Score, "")).Port.Id);
        Assert.Equal("vodka-continued", Assert.Single(PortBoard.Select(rows, PortFilter.All, PortOrder.Name, "clemes"), r => r.Lab is not null).Port.Id);
        Assert.Equal("vodka-continued", PortBoard.Select(rows, PortFilter.All, PortOrder.Fps, "")[0].Port.Id);
    }

    [Fact]
    public void ANewAddressIsToldAndNotFollowed()
    {
        IReadOnlyList<PortRow> rows = PortBoard.Build(RunnerCatalog.BuiltInRunners(), Lab(), null, _ => false);
        Assert.Equal("codefloe.com/ClemEsBot1/vodka-continued", PortBoard.NewAddress(rows.First(r => r.Port.Id == "vodka-continued"))?.ToString());
        Assert.Equal("git.gtahub.st", Port("vodka-continued").Repo!.Host);
        Assert.Null(PortBoard.NewAddress(rows.First(r => r.Port.Id == "suspect")));
    }

    [Fact]
    public async Task TheRankingIsKeptAndOnlyChangesWhenTheSiteDoes()
    {
        string measures = Measures;
        var site = new FakeSite(ask =>
        {
            if (ask.RequestUri!.ToString() == PortWatchLab.PortsUrl) return new HttpResponseMessage(HttpStatusCode.OK) { Content = new StringContent(Builds) };
            string tag = $"\"{measures.Length}\"";
            if (ask.Headers.IfNoneMatch.Any(t => t.Tag == tag)) return new HttpResponseMessage(HttpStatusCode.NotModified);
            var answer = new HttpResponseMessage(HttpStatusCode.OK) { Content = new StringContent(measures) };
            answer.Headers.ETag = new(tag);
            return answer;
        });
        var lab = new PortWatchLab(site.Client, _dir);
        Assert.Null(lab.LoadKept());
        Assert.True(await lab.RefreshAsync(default));
        Assert.False(await lab.RefreshAsync(default));
        measures = Measures.Replace("97.2", "99.25");
        Assert.True(await lab.RefreshAsync(default));
        Assert.Equal(99.25, lab.Last!.Find("suspect")!.Everyone.Score);
        Assert.Equal(99.25, new PortWatchLab(site.Client, _dir).LoadKept()!.Find("suspect")!.Everyone.Score);
    }

    // ---------------------------------------------------------------- settings and start

    [Fact]
    public void EachPortIsToldThingsInItsOwnWords()
    {
        var config = new AppConfig { RunnerDir = _dir, GameDir = _dir, FrameRate = 60, ConsoleMode = "series-s", ExtraArgs = "-one" };
        config.PortSettings["clancy"] = new PortSettings
        {
            Options = { ["UPSCALER"] = "DLSS", ["FRAME_RATE"] = "40", ["SHARPENING"] = "0,35", ["REFLEX"] = "nonsense" },
            StreamBudget = "6000", CardBudget = "9000", ExtraArgs = "-two \"with space\"", Variables = "CLANCY_LOG=debug\n# note\nbroken line\nSCARLETT_KEY=x",
        };
        ProcessStartInfo info = Start("clancy", config);

        Assert.Equal(["run", Path.Combine(_dir, "game.exe"), "--execute", "--console", "series-s", "--stream-budget", "6000", "--card-budget", "9000", "--"],
            info.ArgumentList.TakeWhile(a => a != "-skipToIIS" && a != "-one"));
        Assert.Equal(["-one", "-two", "with space"], info.ArgumentList.SkipWhile(a => a != "-one"));
        Assert.Equal(("dlss", "40", "0.35", "debug"), (info.Environment["CLANCY_UPSCALER"], info.Environment["CLANCY_FRAME_RATE"], info.Environment["CLANCY_SHARPENING"], info.Environment["CLANCY_LOG"]));
        Assert.False(info.Environment.ContainsKey("CLANCY_REFLEX"));
        Assert.False(info.Environment.ContainsKey("SCARLETT_KEY"));
        Assert.DoesNotContain(info.Environment.Keys, k => k.StartsWith("LARP_", StringComparison.OrdinalIgnoreCase));
        Assert.Equal(Path.Combine(_dir, "Clancy", "data"), info.Environment["CLANCY_DATA_DIR"]);
        Assert.False(Directory.Exists(Path.Combine(_dir, "Clancy", "cache")));

        ProcessStartInfo other = Start("suspect", config);
        Assert.Equal("60", other.Environment["SUSPECT_FRAME_RATE"]);
        Assert.False(other.Environment.ContainsKey("SUSPECT_UPSCALER"));
    }

    [Theory]
    [InlineData("mandy", "first-start")]
    [InlineData("revive", "prepare-pipelines")]
    [InlineData("vodka-continued", "prepare-shaders")]
    public void PreparingUsesTheCommandOfEachPort(string id, string command)
    {
        ProcessStartInfo info = Start(id, new AppConfig { RunnerDir = _dir, GameDir = _dir }, preload: true);
        Assert.Equal(command, info.ArgumentList[0]);
        Assert.DoesNotContain("--execute", info.ArgumentList);
        Assert.False(Port("darner").CanPrepare);
    }

    [Fact]
    public void APortWithItsOwnLauncherOpensThat()
    {
        var config = new AppConfig { RunnerDir = _dir, GameDir = _dir };
        Assert.EndsWith("Coroq.exe", Start("coroq", config).FileName);
        Assert.Empty(Start("coroq", config).ArgumentList);

        Assert.EndsWith("leonida.exe", Start("mandy", config).FileName);
        config.PortSettings["mandy"] = new PortSettings { PreferOwnLauncher = true };
        Assert.EndsWith("leonida.exe", Start("mandy", config).FileName);
        File.WriteAllText(Path.Combine(_dir, "Mandy", "mandy-launcher.exe"), "MZ");
        Assert.EndsWith("mandy-launcher.exe", Start("mandy", config).FileName);
        Assert.Equal("prepare", Start("mandy", config, preload: true).ArgumentList[0] == "first-start" ? "prepare" : "");
    }

    [Fact]
    public void TheProgramSaysWhichSettingsItHas()
    {
        // In these programs the names are glued to one another, without anything between them.
        byte[] text = Encoding.ASCII.GetBytes("..--execute..VCRR_GAME_DIRVCRR_CACHE_DIRVCRR_HDRVCRR_UPSCALER_SCALEVCRR_FRAME_RATE\0VCRR_LOG\0VCRR_REFLEX_MARKERS\0VCRR_MODS"
            + "\0VCRR_A\0VCRR_B\0VCRR_C\0VCRR_D\0VCRR_E\0VCRR_F");
        PortCapabilities found = PortProbe.Read(text, "");
        Assert.Equal("VCRR", found.Prefix);
        Assert.True(found.RunsTitles);
        Assert.Equal(["FRAME_RATE", "HDR", "UPSCALER_SCALE"], found.Options.Order());

        // The end of a name can look like a name: it is the whole one that starts the most of them.
        string clancy = string.Join('\0', "GAME_DIR CACHE_DIR HDR LOG MODS A B C D E F G".Split(' ').Select(n => "CLANCY_" + n)) + "\0NCY_1\0NCY_2\0NCY_3\0NCY_4";
        Assert.Equal("CLANCY", PortProbe.Read(Encoding.ASCII.GetBytes(clancy), "").Prefix);

        IReadOnlyList<PortOption> offered = PortOptions.For(Port("vcrr"), found);
        Assert.Equal(["FRAME_RATE", "HDR", "UPSCALER_SCALE"], offered.Select(o => o.Key).Order());
        Assert.DoesNotContain("xess", PortOptions.For(Port("vcrr"), null).First(o => o.Key == "UPSCALER").Values);
        Assert.Contains("xess", PortOptions.For(Port("mandy"), null).First(o => o.Key == "UPSCALER").Values);
        Assert.Empty(PortOptions.For(Port("coroq"), null));
        Assert.Equal(PortCapabilities.Unknown, PortProbe.Read("MZ nothing here"u8, ""));
    }

    [Theory]
    [InlineData("HDR_MAX_NITS", "1000", "1000")]
    [InlineData("HDR_MAX_NITS", "20", null)]
    [InlineData("MOUSE_SENS", "1,25", "1.25")]
    [InlineData("SHARPENING", "abc", null)]
    [InlineData("DISPLAY_MODE", "Borderless", "borderless")]
    [InlineData("DISPLAY_MODE", "exclusive", null)]
    public void OnlyValuesThePortUnderstandsAreGiven(string key, string written, string? given) =>
        Assert.Equal(given, PortOptions.Clean(PortOptions.All.First(o => o.Key == key), written));

    [Fact]
    public void EverySettingHasItsNameInBothLanguages()
    {
        string locales = Path.Combine(FindRepoRoot(), "locales");
        foreach (string code in new[] { "es", "en" })
        {
            using var doc = System.Text.Json.JsonDocument.Parse(File.ReadAllText(Path.Combine(locales, code + ".json")));
            var names = doc.RootElement.GetProperty("strings").EnumerateObject().Select(p => p.Name).ToHashSet();
            Assert.All(PortOptions.All.Select(o => o.LabelKey), k => Assert.Contains(k, names));
            Assert.All(PortOptions.Groups.Select(g => $"str.ports.group_{g}"), k => Assert.Contains(k, names));
            Assert.All(PortDefinitions.Current().Select(p => $"str.portdesc.{p.Id}"), k => Assert.Contains(k, names));
            Assert.All(PortDefinitions.Current().Where(p => p.ManualReason.Length > 0).Select(p => p.ManualReason), k => Assert.Contains(k, names));
            Assert.All(Enum.GetNames<RepoProblem>().Select(p => $"str.ports.problem_{p.ToLowerInvariant()}"), k => Assert.Contains(k, names));
            Assert.All(Enum.GetNames<PortOrder>().Select(p => $"str.ports.order_{p.ToLowerInvariant()}"), k => Assert.Contains(k, names));
        }
    }

    [Fact]
    public void EachPortIsOnlyAskedForWhatItNeedsToStart()
    {
        var config = new AppConfig { RunnerDir = _dir, GameDir = _dir };
        Install(Port("suspect"));
        Assert.False(PreflightValidator.Validate(config, Port("suspect")).HasRunnerErrors);
        Install(Port("clancy"));
        Assert.True(PreflightValidator.Validate(config, Port("clancy")).HasRunnerErrors);
        Directory.CreateDirectory(Path.Combine(_dir, "Clancy", "bin", "D3D12"));
        File.WriteAllText(Path.Combine(_dir, "Clancy", "bin", "D3D12", "D3D12Core.dll"), "MZ");
        Assert.False(PreflightValidator.Validate(config, Port("clancy")).HasRunnerErrors);
        Install(Port("coroq"));
        Assert.False(PreflightValidator.Validate(config, Port("coroq")).HasRunnerErrors);
    }

    private ProcessStartInfo Start(string id, AppConfig config, bool preload = false)
    {
        Install(Port(id));
        string game = Path.Combine(_dir, "game.exe");
        File.WriteAllText(game, "MZ");
        return LarpRunner.BuildStartInfo(config, Port(id), game, preload);
    }

    private void Install(RunnerProfile port)
    {
        string exe = Path.Combine(_dir, port.Subfolder, port.ExeRelativePath.Length > 0 ? port.ExeRelativePath : port.LauncherRelativePath);
        Directory.CreateDirectory(Path.GetDirectoryName(exe)!);
        File.WriteAllText(exe, "MZ");
    }

    private static string FindRepoRoot()
    {
        for (DirectoryInfo? dir = new(AppContext.BaseDirectory); dir is not null; dir = dir.Parent)
            if (File.Exists(Path.Combine(dir.FullName, "ScarlettLauncher.csproj"))) return dir.FullName;
        throw new DirectoryNotFoundException("ScarlettLauncher.csproj");
    }
}
