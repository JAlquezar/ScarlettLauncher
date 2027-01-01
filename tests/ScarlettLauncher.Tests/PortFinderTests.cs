using System.Diagnostics;
using System.IO;
using System.Text;
using System.Text.Json;
using ScarlettLauncher.Services;
using Xunit;

namespace ScarlettLauncher.Tests;

/// <summary>The ports that are already on the PC, in made-up folders. Looking for them must not leave a trace.</summary>
public sealed class PortFinderTests : IDisposable
{
    private readonly string _dir = Directory.CreateTempSubdirectory("scarlett-finder-").FullName;
    private readonly Dictionary<string, string> _variables = new(StringComparer.OrdinalIgnoreCase);
    private readonly List<string> _programs = [];
    private static readonly IReadOnlyList<RunnerProfile> Catalog = RunnerCatalog.BuiltInRunners();

    public void Dispose() => Directory.Delete(_dir, recursive: true);

    private string At(params string[] parts) => Path.Combine([_dir, .. parts]);

    private AppConfig Config() => new() { RunnerDir = At("ours"), GameDir = At("games", "gta"), ActiveRunnerId = RunnerCatalog.DefaultRunnerId };

    private IReadOnlyList<FoundPort> Find(AppConfig? config = null) => PortFinder.Find(
        new FinderPlaces(At("local"), At("roaming"), (config ?? Config()).GameDir, At("ours"), [At("downloads")], () => _programs, n => _variables.GetValueOrDefault(n)),
        Catalog, CancellationToken.None);

    /// <summary>A program with the names that it reads, as they are in the real ones.</summary>
    private string Program(string path, string prefix = "", params string[] also)
    {
        Directory.CreateDirectory(Path.GetDirectoryName(path)!);
        var text = new StringBuilder("MZ").Append('\0', 70_000);
        if (prefix.Length > 0)
            foreach (string name in new[] { "GAME_DIR", "CACHE_DIR", "DATA_DIR", "LOG", "HDR", "A", "B", "C", "D", "E", "F", "G" }) text.Append(prefix).Append('_').Append(name).Append('\0');
        text.Append("--execute\0").AppendJoin('\0', also);
        File.WriteAllText(path, text.ToString(), Encoding.ASCII);
        return path;
    }

    private string Folder(params string[] parts) => Directory.CreateDirectory(At(parts)).FullName;

    private string Vodka()
    {
        string exe = Program(At("local", "VODKA", "vodka.exe"), "LARP", "LARP_NO_MODS");
        Folder("roaming", "app.skuza.vodka", "data");
        Folder("roaming", "app.skuza.vodka", "cache");
        File.WriteAllText(At("roaming", "app.skuza.vodka", "launcher-config.json"), JsonSerializer.Serialize(new
        {
            paths = new { larpExe = exe, dataDir = At("roaming", "app.skuza.vodka", "data"), cacheDir = At("roaming", "app.skuza.vodka", "cache"), shaderReplace = "", bindings = "" },
            launch = new { skipIntro = true },
        }));
        return exe;
    }

    private ProcessStartInfo Start(AppConfig config, string? online = null)
    {
        string game = At("games", "gta", "game.exe");
        Directory.CreateDirectory(Path.GetDirectoryName(game)!);
        File.WriteAllText(game, "MZ");
        return LarpRunner.BuildStartInfo(config, RunnerCatalog.ResolveActive(config, RunnerCatalog.MergeWithCustom(Catalog, config.CustomRunners)), game, dataDirOverride: online);
    }

    [Fact]
    public void AnInstalledPort_IsUsedWhereItIs_WithItsFolders_AndNothingIsTouched()
    {
        string exe = Vodka();
        string[] before = Everything();
        AppConfig config = Config();

        FoundPort found = Assert.Single(PortFinder.Adopt(config, Find()));
        Assert.Equal(("vodka-nvidia", exe), (found.Port.Id, found.Place.Exe));
        Assert.Equal("vodka-nvidia", config.ActiveRunnerId);
        Assert.True(LarpInstaller.IsInstalled(found.Port, config));
        Assert.Contains(found.Port, RunnerCatalog.Visible(Catalog, config));
        Assert.Equal(At("local", "VODKA"), LarpInstaller.RunnerRootDir(found.Port, config));
        Assert.Equal(At("local", "VODKA", "mods"), ScarlettNetBridge.ModsDirectory(found.Port, config));
        Assert.Equal(At("roaming", "app.skuza.vodka", "data", "7952987A"), SaveBackupService.TitleDataDir(found.Port, config));
        Assert.Equal(before, Everything());

        ProcessStartInfo info = Start(config);
        Assert.Equal((exe, At("local", "VODKA")), (info.FileName, info.WorkingDirectory));
        Assert.Equal(At("roaming", "app.skuza.vodka", "data"), info.Environment["LARP_DATA_DIR"]);
        Assert.Equal(At("roaming", "app.skuza.vodka", "cache"), info.Environment["LARP_CACHE_DIR"]);
        Assert.False(info.Environment.ContainsKey("LARP_MODS_DIR"));

        // What is played online is of Scarlett, and goes in its own folder.
        Assert.StartsWith(At("ours"), OnlineSaveProfileService.IsolatedDataDir(found.Port, config, "1.2.3.4:27020"));
        PortLaunch.PrepareFolders(found.Port, config, null);
        Assert.False(Directory.Exists(At("local", "VODKA", "cache")));

        // It is remembered, and it stops being installed when it is taken away.
        AppConfig saved = JsonSerializer.Deserialize<AppConfig>(JsonSerializer.Serialize(config))!;
        Assert.True(LarpInstaller.IsInstalled(found.Port, saved));
        File.Delete(exe);
        Assert.False(LarpInstaller.IsInstalled(found.Port, saved));
    }

    private string[] Everything() =>
        [.. Directory.EnumerateFileSystemEntries(_dir, "*", SearchOption.AllDirectories).Select(p => $"{p}|{File.GetLastWriteTimeUtc(p).Ticks}").Order()];

    [Fact]
    public void WhatScarlettInstalled_AndWhatThePlayerRefused_StayAsTheyAre()
    {
        Vodka();
        AppConfig config = Config();
        Program(At("ours", "Vodka", "vodka.exe"), "LARP");
        Assert.Single(Find());  // ours is not one that was found
        Assert.Empty(PortFinder.Adopt(config, Find()));
        Assert.Equal(At("ours", "Vodka"), LarpInstaller.RunnerRootDir(Catalog.First(p => p.Id == "vodka-nvidia"), config));
        Directory.Delete(At("ours"), recursive: true);

        FoundPort found = Assert.Single(PortFinder.Adopt(config, Find()));
        PortFinder.Leave(config, found.Port);
        Assert.False(LarpInstaller.IsInstalled(found.Port, config));
        Assert.Empty(PortFinder.Adopt(config, Find()));
        PortFinder.Use(config, found);  // and then they ask for it
        Assert.True(LarpInstaller.IsInstalled(found.Port, config));
        Assert.Empty(config.RefusedPortPlaces);
    }

    [Fact]
    public async Task NothingIsInstalledOverAPortOfAnother()
    {
        Vodka();
        AppConfig config = Config();
        RunnerProfile port = PortFinder.Adopt(config, Find())[0].Port;
        string[] before = Everything();
        var log = new Progress<string>();
        await Assert.ThrowsAsync<InvalidOperationException>(() => LarpInstaller.InstallReleaseAsync(port, new ReleaseInfo("v9", "", DateTimeOffset.UtcNow, false, []), config, log, new Progress<double>(), default));
        await Assert.ThrowsAsync<InvalidOperationException>(() => RuntimeComponentsService.InstallComponentAsync("agility", port, config, log, new Progress<double>(), default));
        string zip = At("copy.zip");
        File.WriteAllText(zip, "");
        Assert.Throws<InvalidOperationException>(() => RunnerVersionService.RollbackSnapshot(zip, port, config, log));
        File.Delete(zip);
        Assert.Equal(before, Everything());
    }

    [Theory]
    [InlineData("larp.exe", "LarpCity-FULL/bin", "larpcity-nvidia", "LARP")]
    [InlineData("larp.exe", "LarpCity-amd/bin", "larpcity-amd", "LARP")]
    [InlineData("clancy.exe", "Clancy-1.2/bin", "clancy", "CLANCY")]
    [InlineData("merlin.exe", "merlin/runner/bin", "merlin", "MERLIN")]
    [InlineData("vodka-continued.exe", "vc", "vodka-continued", "LARP")]
    [InlineData("leonida.exe", "mandy-win64", "mandy", "LEONIDA")]
    [InlineData("MiniXS.exe", "minixs", "minixs", "LARP")]
    [InlineData("tequila-launcher.exe", "tequila", "tequila", "")]
    public void EachFamily_IsKnownByItsProgram_InTheUsualFolders(string program, string folder, string id, string prefix)
    {
        string exe = Program(At(["downloads", .. folder.Split('/'), program]), prefix, prefix + "_NO_MODS");
        FoundPort found = Assert.Single(Find());
        Assert.Equal((id, exe), (found.Port.Id, found.Place.Exe));
        Assert.Equal(At("downloads", folder.Split('/')[0]), found.Place.Root);
        Assert.True(found.Place.LoadsMods);
    }

    [Fact]
    public void ThePlacesThatWindowsAndOtherLaunchersRemember_AreLookedAt()
    {
        string darner = Program(At("games", "other", "Darner", "darner.exe"), "DARNER"), jaxe = Program(At("far", "away", "jaxe.exe"), "JAXE", "JAXE_NO_MODS");
        Folder("far", "away", "mods");
        _programs.Add(At("games", "other", "Darner"));
        _programs.Add("   ");
        _programs.Add(At("does", "not", "exist"));
        Folder("local", "AmericasLauncher");
        File.WriteAllText(At("local", "AmericasLauncher", "config.json"), JsonSerializer.Serialize(new { runners = new[] { new { name = "x", path = jaxe } }, other = 3, folder = At("nowhere") }));
        File.WriteAllText(At("local", "AmericasLauncher", "broken.json"), "{");
        _variables["DARNER_DATA_DIR"] = Folder("my", "saves");

        IReadOnlyList<FoundPort> found = Find();
        Assert.Equal(["darner", "jaxe"], found.Select(f => f.Port.Id).Order());
        PortPlace place = found.First(f => f.Port.Id == "darner").Place;
        Assert.Equal((darner, At("my", "saves")), (place.Exe, place.DataDir));
        Assert.Equal(jaxe, found.First(f => f.Port.Id == "jaxe").Place.Exe);
    }

    [Fact]
    public void TheVictoryFamily_LoadsModsFromItsOwnFolder_AndOneOfThemMustBeTold()
    {
        Program(At("downloads", "OceanDrive", "victory.exe"), "VICTORY", "VICTORY_NO_MODS");
        Folder("local", "victory", "data");
        AppConfig config = Config();
        FoundPort found = Assert.Single(PortFinder.Adopt(config, Find()));
        Assert.Equal("victory", found.Port.Id);
        Assert.Equal(At("local", "victory", "mods"), ScarlettNetBridge.ModsDirectory(found.Port, config));
        ProcessStartInfo info = Start(config);
        Assert.Equal(At("local", "victory", "data"), info.Environment["VICTORY_DATA_DIR"]);
        Assert.False(info.Environment.ContainsKey("VICTORY_CACHE_DIR"));  // nobody knows it, so it uses its own
        Assert.False(info.Environment.ContainsKey("VICTORY_MODS"));

        Program(At("downloads", "OceanDrive", "victory.exe"), "VICTORY", "VICTORY_MODS", "revictory");
        config = Config();
        found = Assert.Single(PortFinder.Adopt(config, Find()));
        Assert.Equal("revictory", found.Port.Id);
        Assert.Equal(At("local", "revictory", "mods"), ScarlettNetBridge.ModsDirectory(found.Port, config));
        Assert.Equal("1", Start(config).Environment["VICTORY_MODS"]);
        config.DisableModsOnLaunch = true;
        Assert.False(Start(config).Environment.ContainsKey("VICTORY_MODS"));
    }

    [Fact]
    public void AFolderOfModsThatItsLauncherPasses_IsPassedToo()
    {
        string exe = Program(At("local", "VODKA", "vodka.exe"), "LARP", "LARP_NO_MODS", "LARP_MODS_DIR");
        string mods = Folder("my", "mods");
        // A portable one keeps its settings beside it.
        File.WriteAllText(At("local", "VODKA", "launcher-config.json"), JsonSerializer.Serialize(new { paths = new { larpExe = exe, modsDir = mods } }));
        AppConfig config = Config();
        FoundPort found = PortFinder.Adopt(config, Find())[0];
        Assert.Equal(mods, ScarlettNetBridge.ModsDirectory(found.Port, config));
        Assert.Equal(mods, Start(config).Environment["LARP_MODS_DIR"]);
    }

    [Fact]
    public void WhatCannotLoadMods_IsSaid_AndMiniXsIsStartedWithItsOwnWord()
    {
        string exe = Program(At("local", "CNF-Larp", "bin", "larp.exe"), "LARP");
        Assert.False(Assert.Single(Find()).Place.LoadsMods);
        File.WriteAllText(Path.Combine(Folder("local", "CNF-Larp", "mods"), "some.asi"), "");  // somebody uses it, so it does
        Assert.True(Assert.Single(Find()).Place.LoadsMods);
        File.Delete(exe);

        // One that only looks in the folder that a variable names.
        Program(exe, "LARP", "LARP_MODS");
        AppConfig config = Config();
        PortFinder.Adopt(config, Find());
        Assert.Equal(At("local", "CNF-Larp", "mods"), Start(config).Environment["LARP_MODS"]);
        File.Delete(exe);

        Program(At("downloads", "minixs", "MiniXS.exe"), "LARP", "LARP_NO_MODS");
        config = Config();
        PortFinder.Adopt(config, Find());
        Assert.Equal("play", Start(config).ArgumentList[0]);
    }

    [Fact]
    public void AnEngineThatNobodyKnows_IsKnownByWhatItReads()
    {
        string exe = Program(At("downloads", "NewFork", "bin", "sunset.exe"), "SUNSET", "SUNSET_NO_MODS");
        Program(At("downloads", "Editor", "editor.exe"), "LARP");  // nothing of a port beside it: it is not even opened
        Assert.Empty(Find());
        Folder("downloads", "NewFork", "shader-replace");
        AppConfig config = Config();
        FoundPort found = Assert.Single(PortFinder.Adopt(config, Find()));
        Assert.Equal((true, "SUNSET", "larp", exe), (found.Port.IsCustom, found.Port.EnvPrefix, found.Port.LaunchKind, found.Place.Exe));
        Assert.Equal(At("downloads", "NewFork"), found.Place.Root);
        Assert.Equal(config.GameDir, Start(config).Environment["SUNSET_GAME_DIR"]);

        // The folder that the player picks is looked at in full.
        Assert.Equal("LARP", PortFinder.InFolder(At("downloads", "Editor"), FinderPlaces.Of(config), Catalog)!.Port.EnvPrefix);
        Assert.Null(PortFinder.InFolder(Folder("empty"), FinderPlaces.Of(config), Catalog));
    }

    [Fact]
    public void LarpMoreBetter_IsToldFromLarp()
    {
        Program(At("downloads", "lmb", "larp.exe"), "LARP");
        Program(At("downloads", "lmb", "larp-launcher.exe"));
        Assert.Equal("larpcity-nvidia", Assert.Single(Find()).Port.Id);
        File.WriteAllText(At("downloads", "lmb", "larp-manifest.json"), "{}");
        FoundPort found = Assert.Single(Find());
        Assert.Equal(("larp-more-better", "larp-launcher.exe"), (found.Port.Id, Path.GetFileName(found.Place.Exe)));
    }

    [Fact]
    public void AnotherPort_CanBeWithoutPlace_AndTheListOfOthersIsNotOffered()
    {
        Assert.Contains(Catalog, p => p.Id == "victory" && p.FoundOnly);
        Assert.DoesNotContain(RunnerCatalog.Visible(Catalog, Config()), p => p.FoundOnly);
        Assert.DoesNotContain(PortBoard.Build(Catalog, null, null, _ => false), r => r.Port.FoundOnly);
        Assert.All(Catalog.Where(p => p.FoundOnly), p => Assert.True(p.Retired && !p.HasReleases));  // the launchers from before hide them by that
    }
}
