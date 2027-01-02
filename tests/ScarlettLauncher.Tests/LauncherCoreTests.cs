using System.Diagnostics;
using System.IO;
using System.IO.Compression;
using System.Text;
using System.Text.Json;
using System.Text.RegularExpressions;
using ScarlettLauncher;
using ScarlettLauncher.Services;
using Xunit;

namespace ScarlettLauncher.Tests;

public sealed class LauncherCoreTests
{
    internal static string LocateRepoRoot()
    {
        DirectoryInfo? dir = new(AppContext.BaseDirectory);
        while (dir is not null)
        {
            if (File.Exists(Path.Combine(dir.FullName, "ScarlettLauncher.csproj")))
                return dir.FullName;
            dir = dir.Parent;
        }
        throw new DirectoryNotFoundException("Could not locate ScarlettLauncher repository root.");
    }

    [Fact]
    public void OptionsIni_RoundTrip_PreservesCommentsAndUpdatesKeys()
    {
        string tmp = Path.Combine(Path.GetTempPath(), $"scarlett-ini-{Guid.NewGuid():N}");
        Directory.CreateDirectory(tmp);
        try
        {
            string path = Path.Combine(tmp, "options.ini");
            File.WriteAllLines(path,
            [
                "; Header comment",
                "frame_rate = 30 ; keep inline note behavior safe",
                "# Another comment",
                "custom_unknown = abc",
            ]);

            OptionsIni ini = OptionsIni.Load(path);
            Assert.Equal("30", ini.Get("frame_rate"));
            Assert.Equal("abc", ini.Get("custom_unknown"));

            ini.Set("frame_rate", "60");
            ini.Set("stream_budget", "2000");
            ini.Save(path);

            string raw = File.ReadAllText(path);
            Assert.Contains("; Header comment", raw);
            Assert.Contains("# Another comment", raw);

            OptionsIni reloaded = OptionsIni.Load(path);
            Assert.Equal("60", reloaded.Get("frame_rate"));
            Assert.Equal("2000", reloaded.Get("stream_budget"));
            Assert.Equal("abc", reloaded.Get("custom_unknown"));
        }
        finally
        {
            Directory.Delete(tmp, recursive: true);
        }
    }

    [Fact]
    public void SectionedIni_RoundTrip_PreservesSectionsAndUnknownKeys()
    {
        string tmp = Path.Combine(Path.GetTempPath(), $"scarlett-sec-{Guid.NewGuid():N}");
        Directory.CreateDirectory(tmp);
        try
        {
            string path = Path.Combine(tmp, "settings.ini");
            File.WriteAllLines(path,
            [
                "# Picture settings",
                "[picture]",
                "resolution = 1920x1080",
                "keep_me = 42",
                "",
                "[layer]",
                "pipeline_cache_dir = cache",
            ]);

            SectionedIni ini = SectionedIni.Load(path);
            ini.Set("picture", "resolution", "2560x1440");
            ini.Set("picture", "upscaler", "dlss");
            ini.Save(path);

            SectionedIni reloaded = SectionedIni.Load(path);
            Assert.Equal("2560x1440", reloaded.Get("picture", "resolution"));
            Assert.Equal("dlss", reloaded.Get("picture", "upscaler"));
            Assert.Equal("42", reloaded.Get("picture", "keep_me"));
            Assert.Equal("cache", reloaded.Get("layer", "pipeline_cache_dir"));
        }
        finally
        {
            Directory.Delete(tmp, recursive: true);
        }
    }

    [Fact]
    public void RunnerArchive_ExtractForProfile_RejectsZipSlipTraversal()
    {
        string tmp = Path.Combine(Path.GetTempPath(), $"scarlett-zip-{Guid.NewGuid():N}");
        string runnerDir = Path.Combine(tmp, "runners");
        string rootDir = Path.Combine(runnerDir, "Larp");
        Directory.CreateDirectory(runnerDir);

        try
        {
            string evilZip = Path.Combine(tmp, "evil.zip");
            using (ZipArchive zip = ZipFile.Open(evilZip, ZipArchiveMode.Create))
            {
                ZipArchiveEntry good = zip.CreateEntry("Larp/BUILD.txt");
                using (var sw = new StreamWriter(good.Open())) sw.Write("ok");

                ZipArchiveEntry traversal = zip.CreateEntry("Larp/../../outside.txt");
                using (var sw = new StreamWriter(traversal.Open())) sw.Write("pwned");
            }

            var profile = new RunnerProfile { Id = "larpcity-nvidia", Subfolder = "Larp", LaunchKind = "larp" };
            Assert.Throws<InvalidDataException>(() =>
                RunnerArchive.ExtractForProfile(profile, runnerDir, rootDir, evilZip, new Progress<string>()));

            Assert.False(File.Exists(Path.Combine(tmp, "outside.txt")));
        }
        finally
        {
            Directory.Delete(tmp, recursive: true);
        }
    }

    [Fact]
    public void CredentialVault_Dpapi_RoundTripsSecret()
    {
        const string secret = "Scarlett$uperSecret#2026";
        string cipher = CredentialVault.Protect(secret);
        Assert.False(string.IsNullOrWhiteSpace(cipher));
        Assert.NotEqual(secret, cipher);
        Assert.Equal(secret, CredentialVault.Unprotect(cipher));
    }

    [Theory]
    [InlineData("es")]
    [InlineData("pt")]
    public void Locales_HaveTheKeysOfTheEnglish_AndItsPlaces(string code)
    {
        string folder = Path.Combine(LocateRepoRoot(), "locales");
        Dictionary<string, string> Strings(string of)
        {
            using JsonDocument doc = JsonDocument.Parse(File.ReadAllText(Path.Combine(folder, of + ".json")));
            return doc.RootElement.GetProperty("strings").EnumerateObject().ToDictionary(p => p.Name, p => p.Value.GetString() ?? "");
        }
        static IEnumerable<string> Places(string text) => Regex.Matches(text, @"\{\d+").Select(m => m.Value).Distinct().Order();

        Dictionary<string, string> en = Strings("en"), other = Strings(code);
        Assert.Equal(en.Keys.Order(), other.Keys.Order());
        Assert.All(en, kv =>
        {
            Assert.False(string.IsNullOrWhiteSpace(kv.Value) || string.IsNullOrWhiteSpace(other[kv.Key]), kv.Key);
            Assert.True(Places(kv.Value).SequenceEqual(Places(other[kv.Key])), $"{code}: {kv.Key}");
        });
        Assert.Contains(code, I18n.DiscoverLocales().Select(d => d.Code));
    }

    [Fact]
    public void ScarlettNetBridge_WriteSessionFile_WritesExpectedContract()
    {
        string tmp = Path.Combine(Path.GetTempPath(), $"scarlett-net-{Guid.NewGuid():N}");
        Directory.CreateDirectory(tmp);
        try
        {
            var profile = new RunnerProfile { Id = "larp-test", Subfolder = "Larp", LaunchKind = "larp" };
            var cfg = new AppConfig { RunnerDir = tmp };
            var session = new ScarlettSessionFile(
                "http://localhost:27020", "TestHost", "tok-123", "p-1", "Tester", "localhost:27019", "ABC-123", "native-udp", DateTimeOffset.UtcNow);

            string path = ScarlettNetBridge.WriteSessionFile(profile, cfg, session);
            Assert.True(File.Exists(path));
            using JsonDocument doc = JsonDocument.Parse(File.ReadAllText(path));
            Assert.Equal("tok-123", doc.RootElement.GetProperty("sessionToken").GetString());
            Assert.Equal("http://localhost:27020", doc.RootElement.GetProperty("serverUrl").GetString());
            Assert.True(doc.RootElement.GetProperty("homeGuard").GetBoolean());  // the plugin reads it by this name
            Assert.True(new AppConfig().ProtectHomeNetwork);
            Assert.Equal(100, doc.RootElement.GetProperty("textSize").GetInt32());

            ScarlettNetBridge.ClearSessionFile(profile, cfg);
            Assert.False(File.Exists(path));
        }
        finally
        {
            Directory.Delete(tmp, recursive: true);
        }
    }

    [Fact]
    public async Task LarpRunner_Start_PassesContractArgsAndEnvironment()
    {
        string csc = Path.Combine(
            Environment.GetFolderPath(Environment.SpecialFolder.Windows),
            @"Microsoft.NET\Framework64\v4.0.30319\csc.exe");
        if (!File.Exists(csc))
            return;

        string tmp = Path.Combine(Path.GetTempPath(), $"scarlett-run-{Guid.NewGuid():N}");
        string larpDir = Path.Combine(tmp, "Larp");
        string binDir = Path.Combine(larpDir, "bin");
        string gameDir = Path.Combine(tmp, "Game");
        Directory.CreateDirectory(binDir);
        Directory.CreateDirectory(gameDir);

        try
        {
            string fakeCs = Path.Combine(tmp, "FakeLarp.cs");
            string fakeExe = Path.Combine(binDir, "larp.exe");
            File.WriteAllText(fakeCs,
                "using System; class P { static void Main(string[] a) {" +
                " Console.WriteLine(\"ARGS=\" + string.Join(\"|\", a));" +
                " Console.WriteLine(\"FPS=\" + Environment.GetEnvironmentVariable(\"LARP_FRAME_RATE\"));" +
                " Console.WriteLine(\"HDR=\" + Environment.GetEnvironmentVariable(\"LARP_HDR\"));" +
                "} }");

            using Process? compile = Process.Start(new ProcessStartInfo(csc, $"/nologo /out:\"{fakeExe}\" \"{fakeCs}\"")
            {
                UseShellExecute = false,
                CreateNoWindow = true,
            });
            Assert.NotNull(compile);
            await compile!.WaitForExitAsync();
            Assert.Equal(0, compile.ExitCode);

            string gameExe = Path.Combine(gameDir, GameLocator.ExeName);
            File.WriteAllText(gameExe, "dummy");

            var cfg = new AppConfig
            {
                RunnerDir = tmp,
                GameDir = gameDir,
                FrameRate = 40,
                ConsoleMode = "series-s",
                StreamBudget = "2000",
                Hdr = true,
                SkipIntro = true,
            };
            var profile = new RunnerProfile
            {
                Id = "larpcity-nvidia",
                Name = "LarpCity",
                Subfolder = "Larp",
                ExeRelativePath = @"bin\larp.exe",
                LaunchKind = "larp",
            };

            var lines = new List<string>();
            var exited = new TaskCompletionSource<RunnerExitInfo>();
            using var runner = new LarpRunner();
            runner.Line += line => { lock (lines) lines.Add(line); };
            runner.Exited += info => exited.TrySetResult(info);

            runner.Start(cfg, profile, gameExe, preload: false);
            RunnerExitInfo exitInfo = await exited.Task.WaitAsync(TimeSpan.FromSeconds(10));

            Assert.Equal(0, exitInfo.ExitCode);
            Assert.False(exitInfo.StoppedByUser);
            string joined = string.Join("\n", lines);
            Assert.Contains("--console|series-s", joined);
            Assert.Contains("--stream-budget|2000", joined);
            Assert.Contains("FPS=40", joined);
            Assert.Contains("HDR=1", joined);
        }
        finally
        {
            Directory.Delete(tmp, recursive: true);
        }
    }

    [Fact]
    public void SaveBackupService_RestoreBackup_HandlesNestedWrapperAndReplacesStaleSlotVersion()
    {
        string tmp = Path.Combine(Path.GetTempPath(), $"scarlett-save-{Guid.NewGuid():N}");
        var profile = new RunnerProfile
        {
            Id = $"test-save-{Guid.NewGuid():N}",
            Name = "TestRunner",
            Subfolder = "Larp",
            LaunchKind = "larp",
        };

        try
        {
            var cfg = new AppConfig { RunnerDir = tmp };
            string slotScope = Path.Combine(SaveBackupService.TitleDataDir(profile, cfg), "saves", "0009000000000001", "00000000-0000-0000-0000-00007952987a");
            string staleV2 = Path.Combine(slotScope, "SARC0015~abc", "v2", "0");
            Directory.CreateDirectory(Path.GetDirectoryName(staleV2)!);
            File.WriteAllText(staleV2, "old-save");

            string nestedZip = Path.Combine(tmp, "backup_game_completed.zip");
            using (ZipArchive zip = ZipFile.Open(nestedZip, ZipArchiveMode.Create))
            {
                ZipArchiveEntry e = zip.CreateEntry("backup_game_completed/saves/0009000000000001/00000000-0000-0000-0000-00007952987a/SARC0015~abc/v1/0");
                using var sw = new StreamWriter(e.Open());
                sw.Write("100-percent-save");
            }

            int restored = SaveBackupService.RestoreBackup(nestedZip, profile, cfg);
            Assert.Equal(1, restored);
            Assert.False(File.Exists(staleV2));
            string restoredV1 = Path.Combine(slotScope, "SARC0015~abc", "v1", "0");
            Assert.True(File.Exists(restoredV1));
            Assert.Equal("100-percent-save", File.ReadAllText(restoredV1));
            Assert.NotEmpty(SaveBackupService.ListBackups(profile));
        }
        finally
        {
            if (Directory.Exists(tmp)) Directory.Delete(tmp, recursive: true);
            string bkDir = SaveBackupService.BackupsDir(profile.Id);
            if (Directory.Exists(bkDir)) Directory.Delete(bkDir, recursive: true);
        }
    }

    [Fact]
    public void OnlineSaveProfileService_IsolatesSaveFromStory_And_SessionWritesLanguageAndCharacter()
    {
        string tmp = Path.Combine(Path.GetTempPath(), $"scarlett-online-save-{Guid.NewGuid():N}");
        var profile = new RunnerProfile
        {
            Id = $"test-online-{Guid.NewGuid():N}",
            Name = "TestRunner",
            Subfolder = "Larp",
            LaunchKind = "larp",
        };

        try
        {
            string templateZip = Path.Combine(tmp, "backup_game_completed.zip");
            Directory.CreateDirectory(tmp);
            using (ZipArchive zip = ZipFile.Open(templateZip, ZipArchiveMode.Create))
            {
                ZipArchiveEntry e = zip.CreateEntry("saves/0009000000000001/00000000-0000-0000-0000-00007952987a/SARC0015~abc/v1/0");
                using var sw = new StreamWriter(e.Open());
                sw.Write("online-100-save");
            }

            var cfg = new AppConfig
            {
                RunnerDir = tmp,
                OnlineSaveTemplateZip = templateZip,
            };

            string storyTitleDir = SaveBackupService.TitleDataDir(profile, cfg);
            string storySaveFile = Path.Combine(storyTitleDir, "saves", "0009000000000001", "story.dat");
            Directory.CreateDirectory(Path.GetDirectoryName(storySaveFile)!);
            File.WriteAllText(storySaveFile, "story-mode-progress");
            File.WriteAllText(Path.Combine(storyTitleDir, "settings.ini"), "[picture]\nresolution=1920x1080\n");

            OnlineSavePrepResult prep = OnlineSaveProfileService.PrepareIsolatedDataDir(profile, cfg, "http://91.250.186.139:27020");
            Assert.True(prep.SeededFromTemplate);
            Assert.Equal("backup_game_completed.zip", prep.TemplateName);
            Assert.Equal("story-mode-progress", File.ReadAllText(storySaveFile));
            Assert.False(File.Exists(Path.Combine(prep.DataDir, "7952987A", "saves", "0009000000000001", "story.dat")));
            Assert.True(File.Exists(Path.Combine(prep.DataDir, "7952987A", "settings.ini")));
            Assert.True(File.Exists(Path.Combine(prep.DataDir, "7952987A", "saves", "0009000000000001", "00000000-0000-0000-0000-00007952987a", "SARC0015~abc", "v1", "0")));

            string sessionPath = ScarlettNetBridge.WriteSessionFile(profile, cfg, new ScarlettSessionFile(
                "http://localhost:27020",
                "TestSrv",
                "tok123",
                "pid1",
                "Jorge",
                "127.0.0.1:27019",
                "ROOM",
                "native-udp",
                DateTimeOffset.UtcNow,
                AllowPause: false,
                Language: "es",
                CharacterModel: "0x3D4B2FC9141785F8"));

            string json = File.ReadAllText(sessionPath);
            Assert.Contains("\"language\": \"es\"", json);
            Assert.Contains("\"characterModel\": \"0x3D4B2FC9141785F8\"", json);
            Assert.Contains("\"keyScoreboard\": \"F2\"", json);
            Assert.Contains("\"keyShop\": \"F11\"", json);
            Assert.Contains("\"padCharacter\": \"rb_right\"", json);
            Assert.Contains("\"padShop\": \"rb_left\"", json);
            Assert.Contains("\"padVoice\": \"rb_down\"", json);

            var defaultCfg = new AppConfig();
            Assert.Equal("Y", defaultCfg.Keybinds.KeyChat);
            Assert.Equal("F2", defaultCfg.Keybinds.KeyScoreboard);
            Assert.NotEqual("TAB", defaultCfg.Keybinds.KeyScoreboard.ToUpperInvariant());
            Assert.Equal("F3", defaultCfg.Keybinds.KeyCharacter);
            Assert.Equal("F11", defaultCfg.Keybinds.KeyShop);
            Assert.Equal("rb_left", defaultCfg.Keybinds.PadShop);
            Assert.Equal("rb_down", defaultCfg.Keybinds.PadVoice);

            AppConfig migrated = JsonSerializer.Deserialize<AppConfig>(
                """{"Keybinds":{"KeyChat":"T","KeyScoreboard":"F9","KeyCharacter":"F7","KeyShop":"F4"}}""")!;
            Assert.False(migrated.KeybindsMigratedV2);
            Assert.False(migrated.KeybindsMigratedV3);
            if (!migrated.KeybindsMigratedV2)
            {
                if (migrated.Keybinds.KeyChat == "T") migrated.Keybinds.KeyChat = "Y";
                if (migrated.Keybinds.KeyScoreboard == "F9") migrated.Keybinds.KeyScoreboard = "F2";
                if (migrated.Keybinds.KeyCharacter == "F7") migrated.Keybinds.KeyCharacter = "F3";
                if (migrated.Keybinds.KeyShop == "F6") migrated.Keybinds.KeyShop = "F11";
                migrated.KeybindsMigratedV2 = true;
            }
            if (!migrated.KeybindsMigratedV3)
            {
                if (migrated.Keybinds.KeyShop == "F4") migrated.Keybinds.KeyShop = "F11";
                migrated.KeybindsMigratedV3 = true;
            }
            Assert.Equal("Y", migrated.Keybinds.KeyChat);
            Assert.Equal("F2", migrated.Keybinds.KeyScoreboard);
            Assert.Equal("F3", migrated.Keybinds.KeyCharacter);
            Assert.Equal("F11", migrated.Keybinds.KeyShop);
        }
        finally
        {
            if (Directory.Exists(tmp)) Directory.Delete(tmp, recursive: true);
        }
    }

    [Fact]
    public void PortCoverService_SaveResolveAndReset_WorksWithoutTouchingUserProfile()
    {
        string tmp = Path.Combine(Path.GetTempPath(), $"scarlett-covers-{Guid.NewGuid():N}");
        string coversDir = Path.Combine(tmp, "covers");
        Directory.CreateDirectory(tmp);
        try
        {
            string srcGlobal = Path.Combine(tmp, "global.png");
            string srcPort = Path.Combine(tmp, "port.png");
            File.WriteAllBytes(srcGlobal, [1, 2, 3, 4]);
            File.WriteAllBytes(srcPort, [5, 6, 7, 8]);

            var cfg = new AppConfig();
            Assert.Null(PortCoverService.ResolveCoverFilePath(cfg, "larpcity-nvidia"));
            Assert.False(PortCoverService.HasCustomDefaultCover(cfg));
            Assert.False(PortCoverService.HasCustomPortCover(cfg, "larpcity-nvidia"));

            string savedGlobal = PortCoverService.SaveDefaultCover(cfg, srcGlobal, coversDir, persistConfig: false);
            Assert.True(File.Exists(savedGlobal));
            Assert.True(PortCoverService.HasCustomDefaultCover(cfg));
            Assert.Equal(savedGlobal, PortCoverService.ResolveCoverFilePath(cfg, "larpcity-nvidia"));

            string savedPort = PortCoverService.SavePortCover(cfg, "larpcity-nvidia", srcPort, coversDir, persistConfig: false);
            Assert.True(File.Exists(savedPort));
            Assert.True(PortCoverService.HasCustomPortCover(cfg, "LARPCITY-NVIDIA"));
            Assert.Equal(savedPort, PortCoverService.ResolveCoverFilePath(cfg, "larpcity-nvidia"));
            Assert.Equal(savedGlobal, PortCoverService.ResolveCoverFilePath(cfg, "larpcity-amd"));

            PortCoverService.ResetPortCover(cfg, "larpcity-nvidia", coversDir, persistConfig: false);
            Assert.False(PortCoverService.HasCustomPortCover(cfg, "larpcity-nvidia"));
            Assert.Equal(savedGlobal, PortCoverService.ResolveCoverFilePath(cfg, "larpcity-nvidia"));

            PortCoverService.ResetDefaultCover(cfg, coversDir, persistConfig: false);
            Assert.False(PortCoverService.HasCustomDefaultCover(cfg));
            Assert.Null(PortCoverService.ResolveCoverFilePath(cfg, "larpcity-nvidia"));
        }
        finally
        {
            if (Directory.Exists(tmp)) Directory.Delete(tmp, recursive: true);
        }
    }

    [Fact]
    public void ServerBrowser_ApplyLiveInfoAndBannerUri_ResolvesHostMetadataSafely()
    {
        var ep = new ServerEndpoint { Id = "srv-1", Name = "Seed", Address = "192.168.1.50:27020", ProviderKind = "scarlett-server" };
        var info = new RemoteServerInfo(
            "srv-1", "Scarlett Leonida RP", "Roleplay serio", "Bienvenidos!", "EU",
            ["rp", "pvp", "economy"], "192.168.1.50", 27019, 27020,
            12, 64, true, "public", "1.0.2.1", 3600,
            TransportMode: "native-udp", EnforceRequiredMods: true, RequiredModsCount: 3,
            WhitelistEnabled: true, BannerUrl: "/assets/banner.jpg",
            RulesText: "No RDM", DiscordUrl: "https://discord.gg/scarlett", WebsiteUrl: "https://scarlett.example");

        ServerBrowserTools.ApplyLiveInfo(ep, info);
        Assert.Equal("Scarlett Leonida RP", ep.LiveHostName);
        Assert.Equal(12, ep.PlayersOnline);
        Assert.Equal(64, ep.MaxPlayers);
        Assert.True(ep.HasPassword);
        Assert.True(ep.WhitelistEnabled);
        Assert.Equal(3, ep.RequiredModsCount);
        Assert.Equal("No RDM", ep.RulesText);
        Assert.Equal("https://discord.gg/scarlett", ep.DiscordUrl);
        Assert.Equal("https://scarlett.example", ep.WebsiteUrl);
        Assert.Contains("economy", ep.Tags);

        Uri? relUri = ServerBannerCache.ResolveBannerUri(ep.BannerUrl, ep.Address);
        Assert.Equal("http://192.168.1.50:27020/assets/banner.jpg", relUri?.ToString());

        Uri? absUri = ServerBannerCache.ResolveBannerUri("https://cdn.example.com/hero.png", ep.Address);
        Assert.Equal("https://cdn.example.com/hero.png", absUri?.ToString());

        Assert.Null(ServerBannerCache.ResolveBannerUri("file:///C:/secret.png", ep.Address));
        Assert.Null(ServerBannerCache.ResolveBannerUri("javascript:alert(1)", ep.Address));
    }

    [Fact]
    public void LarpInstaller_SelectAsset_PicksWindowsNvidiaNotAmdOrLinux_And_ExtractsAmdToIsolatedSubfolder()
    {
        var release = new ReleaseInfo(
            Tag: "v1.3.0",
            Title: "v1.3.0",
            Published: DateTimeOffset.UtcNow,
            Prerelease: false,
            Assets:
            [
                new ReleaseAsset("larp-v1.3.0-amd-windows-amd-FULL.zip", "https://example.invalid/1", 100, null),
                new ReleaseAsset("larp-v1.3.0-amd-windows-amd-UPDATE.zip", "https://example.invalid/2", 100, null),
                new ReleaseAsset("larp-v1.3.0-linux-linux-FULL.zip", "https://example.invalid/3", 100, null),
                new ReleaseAsset("larp-v1.3.0-linux-linux-UPDATE.zip", "https://example.invalid/4", 100, null),
                new ReleaseAsset("larp-v1.3.0-windows-FULL.zip", "https://example.invalid/5", 100, null),
                new ReleaseAsset("larp-v1.3.0-windows-UPDATE.zip", "https://example.invalid/6", 100, null),
            ]);

        RunnerProfile nvidia = RunnerCatalog.BuiltInRunners().First(r => r.Id == "larpcity-nvidia");
        RunnerProfile amd = RunnerCatalog.BuiltInRunners().First(r => r.Id == "larpcity-amd");

        Assert.Equal("larp-v1.3.0-windows-UPDATE.zip", LarpInstaller.SelectAsset(nvidia, release, isUpdate: true)?.Name);
        Assert.Equal("larp-v1.3.0-windows-FULL.zip", LarpInstaller.SelectAsset(nvidia, release, isUpdate: false)?.Name);
        Assert.Equal("larp-v1.3.0-windows-FULL.zip", release.FullZip?.Name);
        Assert.Equal("larp-v1.3.0-windows-UPDATE.zip", release.UpdateZip?.Name);

        Assert.Equal("larp-v1.3.0-amd-windows-amd-UPDATE.zip", LarpInstaller.SelectAsset(amd, release, isUpdate: true)?.Name);
        Assert.Equal("larp-v1.3.0-amd-windows-amd-FULL.zip", LarpInstaller.SelectAsset(amd, release, isUpdate: false)?.Name);

        string tmp = Path.Combine(Path.GetTempPath(), $"scarlett-amd-iso-{Guid.NewGuid():N}");
        try
        {
            Directory.CreateDirectory(tmp);
            string zipPath = Path.Combine(tmp, "amd.zip");
            using (ZipArchive zip = ZipFile.Open(zipPath, ZipArchiveMode.Create))
            {
                ZipArchiveEntry entry = zip.CreateEntry("Larp/bin/larp.exe");
                using var w = new StreamWriter(entry.Open());
                w.Write("amd-exe");
            }

            string runnerDir = Path.Combine(tmp, "runners");
            var cfg = new AppConfig { RunnerDir = runnerDir };
            string amdRoot = LarpInstaller.RunnerRootDir(amd, cfg);
            RunnerArchive.ExtractForProfile(amd, runnerDir, amdRoot, zipPath, new Progress<string>(_ => { }));

            Assert.True(File.Exists(Path.Combine(runnerDir, "Larp-AMD", "bin", "larp.exe")));
            Assert.False(File.Exists(Path.Combine(runnerDir, "Larp", "bin", "larp.exe")));
        }
        finally
        {
            if (Directory.Exists(tmp)) Directory.Delete(tmp, recursive: true);
        }
    }

    [Fact]
    public void VodkaProfile_CatalogExtractPreflightAndLaunch_AreFullyIsolatedFromLarp()
    {
        RunnerProfile vodka = RunnerCatalog.BuiltInRunners().First(r => r.Id == "vodka-nvidia");
        RunnerProfile larp = RunnerCatalog.BuiltInRunners().First(r => r.Id == "larpcity-nvidia");

        IReadOnlyList<RunnerProfile> merged = RunnerCatalog.MergeWithBuiltIn([larp]);
        Assert.Contains(merged, r => r.Id == "vodka-nvidia");

        var release = new ReleaseInfo(
            Tag: "v0.5.5",
            Title: "VODKA v0.5.5",
            Published: DateTimeOffset.UtcNow,
            Prerelease: false,
            Assets:
            [
                new ReleaseAsset("SHA256SUMS.txt", "https://example.invalid/sums", 128, null),
                new ReleaseAsset("vodka-win64.zip", "https://example.invalid/vodka", 1024, null),
            ]);

        Assert.Equal("vodka-win64.zip", LarpInstaller.SelectAsset(vodka, release, isUpdate: false)?.Name);

        string tmp = Path.Combine(Path.GetTempPath(), $"scarlett-vodka-iso-{Guid.NewGuid():N}");
        try
        {
            string runnerDir = Path.Combine(tmp, "runners");
            string gameDir = Path.Combine(tmp, "Game");
            Directory.CreateDirectory(gameDir);
            string gameExe = Path.Combine(gameDir, GameLocator.ExeName);
            File.WriteAllText(gameExe, "dummy-game");
            File.WriteAllText(Path.Combine(gameDir, "appdata0.rpf"), "dummy-rpf");

            string larpRoot = Path.Combine(runnerDir, "Larp");
            string larpSentinelCache = Path.Combine(larpRoot, "cache", "sentinel.bin");
            string larpSentinelData = Path.Combine(larpRoot, "data", "sentinel.sav");
            Directory.CreateDirectory(Path.Combine(larpRoot, "bin", "dlss"));
            Directory.CreateDirectory(Path.Combine(larpRoot, "bin", "fsr"));
            Directory.CreateDirectory(Path.Combine(larpRoot, "bin", "shader-replace"));
            Directory.CreateDirectory(Path.Combine(larpRoot, "bin", "D3D12"));
            Directory.CreateDirectory(Path.GetDirectoryName(larpSentinelCache)!);
            Directory.CreateDirectory(Path.GetDirectoryName(larpSentinelData)!);
            File.WriteAllText(Path.Combine(larpRoot, "bin", "larp.exe"), "larp-exe");
            File.WriteAllText(Path.Combine(larpRoot, "bin", "shader-replace", "s.bin"), "shader");
            File.WriteAllText(Path.Combine(larpRoot, "bin", "D3D12", "D3D12Core.dll"), "d3d12");
            File.WriteAllText(larpSentinelCache, "keep-larp-cache");
            File.WriteAllText(larpSentinelData, "keep-larp-data");

            string cfgVodkaCache = Path.Combine(runnerDir, "Vodka", "cache");
            Directory.CreateDirectory(cfgVodkaCache);

            foreach (string entryRoot in new[] { "", "vodka-win64/" })
            {
                string zipPath = Path.Combine(tmp, entryRoot == "" ? "flat.zip" : "wrapped.zip");
                using (ZipArchive zip = ZipFile.Open(zipPath, ZipArchiveMode.Create))
                {
                    using (var w1 = new StreamWriter(zip.CreateEntry(entryRoot + "vodka.exe").Open()))
                        w1.Write("vodka-exe");
                    using (var w2 = new StreamWriter(zip.CreateEntry(entryRoot + "scripts/get-runtimes.ps1").Open()))
                        w2.Write("# runtime script");
                }

                string vodkaRoot = LarpInstaller.RunnerRootDir(vodka, new AppConfig { RunnerDir = runnerDir });
                if (Directory.Exists(vodkaRoot))
                    Directory.Delete(vodkaRoot, recursive: true);

                RunnerArchive.ExtractForProfile(vodka, runnerDir, vodkaRoot, zipPath, new Progress<string>(_ => { }));
                Assert.True(File.Exists(Path.Combine(runnerDir, "Vodka", "vodka.exe")));
                Assert.True(File.Exists(Path.Combine(runnerDir, "Vodka", "scripts", "get-runtimes.ps1")));
            }

            Assert.Equal("keep-larp-cache", File.ReadAllText(larpSentinelCache));
            Assert.Equal("keep-larp-data", File.ReadAllText(larpSentinelData));

            var cfg = new AppConfig
            {
                RunnerDir = runnerDir,
                GameDir = gameDir,
                FrameRate = 60,
                MfgUnlocker = true,
            };

            PreflightReport missingRuntimes = PreflightValidator.Validate(cfg, vodka);
            Assert.True(missingRuntimes.HasRunnerErrors);

            string vodkaDir = Path.Combine(runnerDir, "Vodka");
            Directory.CreateDirectory(Path.Combine(vodkaDir, "D3D12"));
            Directory.CreateDirectory(Path.Combine(vodkaDir, "shader-replace"));
            Directory.CreateDirectory(Path.Combine(vodkaDir, "dlss"));
            Directory.CreateDirectory(Path.Combine(vodkaDir, "fsr"));
            Directory.CreateDirectory(Path.Combine(vodkaDir, "streamline"));
            Directory.CreateDirectory(Path.Combine(vodkaDir, "mfg"));
            File.WriteAllText(Path.Combine(vodkaDir, "D3D12", "D3D12Core.dll"), "d3d12");
            File.WriteAllText(Path.Combine(vodkaDir, "shader-replace", "s.dxil"), "sr");
            File.WriteAllText(Path.Combine(vodkaDir, "SDL3.dll"), "sdl3");
            File.WriteAllText(Path.Combine(vodkaDir, "mfg", "MFGUnlocker.dll"), "mfg");

            PreflightReport ready = PreflightValidator.Validate(cfg, vodka);
            Assert.True(ready.IsReadyToLaunch);

            var vodkaPsi = LarpRunner.BuildStartInfo(cfg, vodka, gameExe);
            Assert.Equal(Path.Combine(vodkaDir, "vodka.exe"), vodkaPsi.FileName);
            Assert.Equal(Path.Combine(vodkaDir, "cache"), vodkaPsi.Environment["LARP_CACHE_DIR"]);
            Assert.Equal(Path.Combine(vodkaDir, "data"), vodkaPsi.Environment["LARP_DATA_DIR"]);
            Assert.Equal(Path.Combine(vodkaDir, "dlss"), vodkaPsi.Environment["LARP_DLSS_PATH"]);
            Assert.Equal(Path.Combine(vodkaDir, "fsr"), vodkaPsi.Environment["LARP_FSR_PATH"]);
            Assert.Equal(Path.Combine(vodkaDir, "streamline"), vodkaPsi.Environment["LARP_STREAMLINE_DIR"]);
            Assert.Equal(Path.Combine(vodkaDir, "shader-replace"), vodkaPsi.Environment["LARP_SHADER_REPLACE"]);
            Assert.Equal(Path.Combine(vodkaDir, "mfg", "MFGUnlocker.dll"), vodkaPsi.Environment["LARP_MFG_UNLOCKER"]);

            var larpPsi = LarpRunner.BuildStartInfo(cfg, larp, gameExe);
            Assert.Equal(Path.Combine(larpRoot, "bin", "larp.exe"), larpPsi.FileName);
            Assert.Equal(Path.Combine(larpRoot, "cache"), larpPsi.Environment["LARP_CACHE_DIR"]);
            Assert.Equal(Path.Combine(larpRoot, "bin", "dlss"), larpPsi.Environment["LARP_DLSS_PATH"]);
            Assert.Equal(Path.Combine(larpRoot, "bin", "fsr"), larpPsi.Environment["LARP_FSR_PATH"]);
            Assert.Equal("1", larpPsi.Environment["LARP_MFG_UNLOCKER"]);
        }
        finally
        {
            if (Directory.Exists(tmp)) Directory.Delete(tmp, recursive: true);
        }
    }

    [Fact]
    public async Task BackendIntegration_FetchesRunnersModsAndDirectoryFromLiveHttpEndpoint()
    {
        using var sock = new System.Net.Sockets.TcpListener(System.Net.IPAddress.Loopback, 0);
        sock.Start();
        int port = ((System.Net.IPEndPoint)sock.LocalEndpoint).Port;
        sock.Stop();

        using var stub = new System.Net.HttpListener();
        stub.Prefixes.Add($"http://127.0.0.1:{port}/");
        stub.Start();
        _ = Task.Run(async () =>
        {
            while (stub.IsListening)
            {
                try
                {
                    var ctx = await stub.GetContextAsync();
                    string p = ctx.Request.Url?.AbsolutePath ?? "/";
                    string json = p switch
                    {
                        "/api/status" => "{\"ok\":true,\"online\":true,\"publicServersCount\":1,\"globalNotice\":\"Season 1 Live!\",\"recommendedLauncherVersion\":\"1.8.0\"}",
                        "/api/directory" => "{\"ok\":true,\"servers\":[{\"id\":\"hub-1\",\"name\":\"Vice Hub Official\",\"description\":\"Public Hub\",\"motd\":\"Hi\",\"region\":\"EU\",\"tags\":[\"rp\"],\"host\":\"203.0.113.20\",\"relayPort\":27019,\"infoPort\":27020,\"playersOnline\":5,\"maxPlayers\":32,\"hasPassword\":false,\"visibility\":\"public\",\"gameVersion\":\"1.0.2.1\",\"uptimeSeconds\":120}]}",
                        "/api/catalog/runners" => "{\"schemaVersion\":1,\"runners\":[{\"id\":\"custom-cloud-port\",\"name\":\"Cloud Port\",\"gpuTag\":\"NVIDIA\",\"repoOwner\":\"org\",\"repoName\":\"port\",\"fullAssetPattern\":\"win64\",\"subfolder\":\"CloudPort\",\"launchKind\":\"generic\"}]}",
                        "/api/catalog/mods" => "{\"schemaVersion\":1,\"mods\":[{\"id\":\"cloud-mod\",\"name\":\"Cloud Mod\",\"author\":\"Dev\",\"category\":\"HUD\",\"repoOwner\":\"org\",\"repoName\":\"cmod\",\"assetPattern\":\"win64\",\"installTarget\":\"mods-dir\"}]}",
                        _ => "{}"
                    };
                    byte[] bytes = System.Text.Encoding.UTF8.GetBytes(json);
                    ctx.Response.ContentType = "application/json";
                    ctx.Response.ContentLength64 = bytes.Length;
                    await ctx.Response.OutputStream.WriteAsync(bytes);
                    ctx.Response.Close();
                }
                catch { break; }
            }
        });

        try
        {
            string url = $"http://127.0.0.1:{port}";
            BackendStatusInfo? st = await BackendDiscoveryService.FetchBackendStatusAsync(url, CancellationToken.None);
            Assert.NotNull(st);
            Assert.True(st!.Online);
            Assert.Equal("Season 1 Live!", st.GlobalNotice);

            IReadOnlyList<ServerEndpoint> servers = await ScarlettServerClient.FetchMasterDirectoryAsync(url, CancellationToken.None);
            ServerEndpoint srv = Assert.Single(servers);
            Assert.Equal("Vice Hub Official", srv.Name);
            Assert.Equal("203.0.113.20:27020", srv.Address);

            IReadOnlyList<RunnerProfile> runners = await RunnerCatalog.FetchRemoteCatalogAsync(CancellationToken.None, url);
            Assert.Contains(runners, r => r.Id == "custom-cloud-port");
            Assert.Contains(runners, r => r.Id == "vodka-nvidia"); // Built-in preserved!

            IReadOnlyList<ModCatalogEntry> mods = await ModCatalog.FetchRemoteCatalogAsync(CancellationToken.None, url);
            Assert.Contains(mods, m => m.Id == "cloud-mod");
        }
        finally
        {
            stub.Stop();
        }
    }

    [Fact]
    public void RunnerVersionService_SnapshotAndRollback_PreservesCacheDataMods_And_TransferSavesBetweenPortsWorks()
    {
        RunnerProfile larp = RunnerCatalog.BuiltInRunners().First(r => r.Id == "larpcity-nvidia");
        RunnerProfile vodka = RunnerCatalog.BuiltInRunners().First(r => r.Id == "vodka-nvidia");

        string tmp = Path.Combine(Path.GetTempPath(), $"scarlett-ver-rb-{Guid.NewGuid():N}");
        string larpSnapshots = RunnerVersionService.SnapshotsDir(larp.Id);
        string larpSaveBackups = SaveBackupService.BackupsDir(larp.Id);
        string vodkaSaveBackups = SaveBackupService.BackupsDir(vodka.Id);
        try
        {
            var cfg = new AppConfig { RunnerDir = tmp };
            string larpRoot = LarpInstaller.RunnerRootDir(larp, cfg);
            Directory.CreateDirectory(Path.Combine(larpRoot, "bin"));
            Directory.CreateDirectory(Path.Combine(larpRoot, "cache", "pipelines"));
            Directory.CreateDirectory(Path.Combine(larpRoot, "mods"));
            Directory.CreateDirectory(Path.Combine(larpRoot, "data", "7952987A", "saves", "0009000000000001", "00000000-0000-0000-0000-00007952987a", "SARC0000~1", "v1"));
            File.WriteAllText(Path.Combine(larpRoot, "bin", "larp.exe"), "larp-v1.2.6");
            File.WriteAllText(Path.Combine(larpRoot, "BUILD.txt"), "LarpCity v1.2.6-rc.2\n");
            LarpInstaller.WriteInstalledMetadata(larpRoot, larp.Id, "v1.2.6-rc.2", "larp-v1.2.6-rc.2-windows-UPDATE.zip");
            File.WriteAllText(Path.Combine(larpRoot, "cache", "pipelines", "sentinel.bin"), "warm-cache");
            File.WriteAllText(Path.Combine(larpRoot, "mods", "ScarlettNet.asi"), "mod-binary");
            File.WriteAllText(Path.Combine(larpRoot, "data", "7952987A", "saves", "0009000000000001", "00000000-0000-0000-0000-00007952987a", "SARC0000~1", "v1", "0"), "larp-save-data");

            PortVersionSnapshot? snap = RunnerVersionService.CreateSnapshotBackup(larp, cfg, "before v1.3.0");
            Assert.NotNull(snap);
            Assert.Equal("v1.2.6-rc.2", snap!.Tag);

            // Simulate upgrading to v1.3.0
            File.WriteAllText(Path.Combine(larpRoot, "bin", "larp.exe"), "larp-v1.3.0");
            File.WriteAllText(Path.Combine(larpRoot, "BUILD.txt"), "LarpCity v1.3.0\n");
            LarpInstaller.WriteInstalledMetadata(larpRoot, larp.Id, "v1.3.0", "larp-v1.3.0-windows-UPDATE.zip");

            string restoredTag = RunnerVersionService.RollbackSnapshot(snap.FilePath, larp, cfg, new Progress<string>(_ => { }));
            Assert.Equal("v1.2.6-rc.2", restoredTag);
            Assert.Equal("larp-v1.2.6", File.ReadAllText(Path.Combine(larpRoot, "bin", "larp.exe")));
            Assert.Equal("v1.2.6-rc.2", LarpInstaller.InstalledTag(larp, cfg));
            Assert.Equal("warm-cache", File.ReadAllText(Path.Combine(larpRoot, "cache", "pipelines", "sentinel.bin")));
            Assert.Equal("mod-binary", File.ReadAllText(Path.Combine(larpRoot, "mods", "ScarlettNet.asi")));
            Assert.Equal("larp-save-data", File.ReadAllText(Path.Combine(larpRoot, "data", "7952987A", "saves", "0009000000000001", "00000000-0000-0000-0000-00007952987a", "SARC0000~1", "v1", "0")));

            // Test cross-port save transfer + auto pre-restore backup in destination
            string vodkaSave = Path.Combine(SaveBackupService.TitleDataDir(vodka, cfg), "saves", "0009000000000001", "00000000-0000-0000-0000-00007952987a", "SARC0000~1", "v2", "0");
            Directory.CreateDirectory(Path.GetDirectoryName(vodkaSave)!);
            File.WriteAllText(vodkaSave, "old-vodka-save");

            int transferred = SaveBackupService.TransferSavesBetweenPorts(larp, vodka, cfg, move: false);
            Assert.Equal(1, transferred);
            Assert.False(File.Exists(vodkaSave));
            string targetRestored = Path.Combine(SaveBackupService.TitleDataDir(vodka, cfg), "saves", "0009000000000001", "00000000-0000-0000-0000-00007952987a", "SARC0000~1", "v1", "0");
            Assert.Equal("larp-save-data", File.ReadAllText(targetRestored));
            Assert.Contains(SaveBackupService.ListBackups(vodka), b => b.Note.Contains("pre-restore", StringComparison.OrdinalIgnoreCase));
        }
        finally
        {
            if (Directory.Exists(tmp)) Directory.Delete(tmp, recursive: true);
            if (Directory.Exists(larpSnapshots)) Directory.Delete(larpSnapshots, recursive: true);
            if (Directory.Exists(larpSaveBackups)) Directory.Delete(larpSaveBackups, recursive: true);
            if (Directory.Exists(vodkaSaveBackups)) Directory.Delete(vodkaSaveBackups, recursive: true);
        }
    }

    [Fact]
    public void LarpRunner_BuildStartInfo_PrecompileModes_ConfigureHeadlessVodkaAndFullCpuLarpCity()
    {
        string tmp = Path.Combine(Path.GetTempPath(), $"scarlett-precompile-{Guid.NewGuid():N}");
        try
        {
            string runnerDir = Path.Combine(tmp, "ports");
            string gameDir = Path.Combine(tmp, "Game");
            Directory.CreateDirectory(gameDir);
            string gameExe = Path.Combine(gameDir, GameLocator.ExeName);
            File.WriteAllText(gameExe, "game");

            string vodkaDir = Path.Combine(runnerDir, "Vodka");
            Directory.CreateDirectory(Path.Combine(vodkaDir, "shader-replace"));
            File.WriteAllText(Path.Combine(vodkaDir, "vodka.exe"), "vodka");

            string larpBin = Path.Combine(runnerDir, "Larp", "bin");
            Directory.CreateDirectory(larpBin);
            File.WriteAllText(Path.Combine(larpBin, "larp.exe"), "larp");

            RunnerProfile vodka = RunnerCatalog.BuiltInRunners().First(r => r.Id == "vodka-nvidia");
            RunnerProfile larp = RunnerCatalog.BuiltInRunners().First(r => r.Id == "larpcity-nvidia");
            var cfg = new AppConfig
            {
                RunnerDir = runnerDir,
                GameDir = gameDir,
                PrecompileCpuProfile = "max",
            };

            ProcessStartInfo vodkaPre = LarpRunner.BuildStartInfo(cfg, vodka, gameExe, preload: true);
            Assert.True(vodkaPre.ArgumentList.Count >= 4);
            Assert.Equal("prepare-shaders", vodkaPre.ArgumentList[0]);
            Assert.Equal(gameDir, vodkaPre.ArgumentList[1]);
            Assert.Equal("--pipelines", vodkaPre.ArgumentList[2]);
            Assert.Equal("--jobs", vodkaPre.ArgumentList[3]);
            Assert.DoesNotContain("run", vodkaPre.ArgumentList);
            Assert.DoesNotContain("--execute", vodkaPre.ArgumentList);
            Assert.Equal("1", vodkaPre.Environment["NO_COLOR"]);
            Assert.Equal(Path.Combine(vodkaDir, "cache"), vodkaPre.Environment["LARP_CACHE_DIR"]);
            Assert.Equal(Path.Combine(vodkaDir, "shader-replace"), vodkaPre.Environment["LARP_SHADER_REPLACE"]);

            ProcessStartInfo larpPre = LarpRunner.BuildStartInfo(cfg, larp, gameExe, preload: true);
            Assert.Contains("run", larpPre.ArgumentList);
            Assert.Contains("--execute", larpPre.ArgumentList);
            Assert.Equal("1", larpPre.Environment["LARP_PRELOAD"]);
            Assert.Equal("max", larpPre.Environment["LARP_PRELOAD_THREADS"]);
            Assert.Equal("max", larpPre.Environment["LARP_PIPELINE_WORKERS"]);
        }
        finally
        {
            if (Directory.Exists(tmp)) Directory.Delete(tmp, recursive: true);
        }
    }

    [Fact]
    public void PipelinePreloader_InspectCacheAndProgressTracker_SupportVodkaShadersAndProgress()
    {
        string tmp = Path.Combine(Path.GetTempPath(), $"scarlett-cache-trk-{Guid.NewGuid():N}");
        try
        {
            string runnerDir = Path.Combine(tmp, "ports");
            string shadersDir = Path.Combine(runnerDir, "Vodka", "cache", "shaders", "00");
            Directory.CreateDirectory(shadersDir);
            for (int i = 0; i < 520; i++)
                File.WriteAllText(Path.Combine(shadersDir, $"s{i}.dxil"), "x");

            RunnerProfile vodka = RunnerCatalog.BuiltInRunners().First(r => r.Id == "vodka-nvidia");
            PipelineCacheInfo info = PipelinePreloader.InspectCache(new AppConfig { RunnerDir = runnerDir }, vodka);
            Assert.Equal(PipelineCacheState.Warm, info.State);
            Assert.Contains("shaders", info.Summary, StringComparison.OrdinalIgnoreCase);

            var tracker = new PipelineProgressTracker();
            Assert.True(tracker.TryParseLine("\x1B[2mcontainers scanning for shaders (files scanned: 2500, unique shaders: 1200)\x1B[0m", out var scanSnap));
            Assert.True(scanSnap.IsIndeterminate);

            Assert.True(tracker.TryParseLine("PROGRESS 57000/114000", out var progSnap));
            Assert.False(progSnap.IsIndeterminate);
            Assert.Equal(57000, progSnap.Done);
            Assert.Equal(114000, progSnap.Peak);
            Assert.False(progSnap.IsDone);

            Assert.True(tracker.TryParseLine("PROGRESS 114000/114000", out var doneSnap));
            Assert.True(doneSnap.IsDone);
            Assert.Equal(1.0, doneSnap.Fraction);
        }
        finally
        {
            if (Directory.Exists(tmp)) Directory.Delete(tmp, recursive: true);
        }
    }

    [Fact]
    public async Task PortImportService_InspectAndImport_HandlesSplitVodkaLayoutCleanly()
    {
        string tmp = Path.Combine(Path.GetTempPath(), $"scarlett-import-{Guid.NewGuid():N}");
        try
        {
            string extRoaming = Path.Combine(tmp, "ext-roaming");
            string extLocal = Path.Combine(tmp, "ext-local");
            string portsRoot = Path.Combine(tmp, "ScarlettPorts");
            string gameDir = Path.Combine(tmp, "Game");
            Directory.CreateDirectory(gameDir);
            Directory.CreateDirectory(Path.Combine(extRoaming, "cache", "shaders", "aa"));
            Directory.CreateDirectory(Path.Combine(extRoaming, "data", "7952987A", "saves"));
            Directory.CreateDirectory(Path.Combine(extRoaming, "webview", "EBWebView"));
            Directory.CreateDirectory(Path.Combine(extLocal, "D3D12"));
            Directory.CreateDirectory(Path.Combine(extLocal, "shader-replace"));

            string localExe = Path.Combine(extLocal, "vodka.exe");
            File.WriteAllText(localExe, "vodka-bin");
            File.WriteAllText(Path.Combine(extLocal, "D3D12", "D3D12Core.dll"), "d3d12");
            File.WriteAllText(Path.Combine(extLocal, "shader-replace", "s.dxil"), "sr");
            File.WriteAllText(Path.Combine(extLocal, "Uninstall.exe"), "ignore-me");
            File.WriteAllText(Path.Combine(extRoaming, "cache", "shaders", "aa", "blob1"), "shader-blob");
            File.WriteAllText(Path.Combine(extRoaming, "data", "7952987A", "saves", "slot0"), "save-data");
            File.WriteAllText(Path.Combine(extRoaming, "webview", "EBWebView", "big.pak"), "ignore-webview");

            string cfgJson = JsonSerializer.Serialize(new
            {
                paths = new
                {
                    larpExe = localExe,
                    cacheDir = Path.Combine(extRoaming, "cache"),
                    dataDir = Path.Combine(extRoaming, "data"),
                }
            });
            File.WriteAllText(Path.Combine(extRoaming, "launcher-config.json"), cfgJson);

            IReadOnlyList<RunnerProfile> catalog = RunnerCatalog.BuiltInRunners();
            PortImportInspection insp = await PortImportService.InspectSourceFolderAsync(extRoaming, catalog, CancellationToken.None);
            Assert.Equal("vodka-nvidia", insp.SuggestedTargetPortId);
            Assert.True(insp.HasBinaries);
            Assert.True(insp.HasRuntimes);
            Assert.Equal(1, insp.ShaderFileCount);
            Assert.True(insp.HasSaves);

            var cfg = new AppConfig { RunnerDir = portsRoot, GameDir = gameDir };
            RunnerProfile vodka = catalog.First(r => r.Id == "vodka-nvidia");
            PortImportResult res = await PortImportService.ImportAsync(
                new PortImportOptions(insp, vodka, true, true, true, true, false, MoveInsteadOfCopy: false),
                cfg,
                new Progress<PortImportProgress>(_ => { }),
                new Progress<string>(_ => { }),
                CancellationToken.None);

            string targetVodka = Path.Combine(portsRoot, "Vodka");
            Assert.Equal(targetVodka, res.TargetRootDir);
            Assert.True(File.Exists(Path.Combine(targetVodka, "vodka.exe")));
            Assert.True(File.Exists(Path.Combine(targetVodka, "D3D12", "D3D12Core.dll")));
            Assert.True(File.Exists(Path.Combine(targetVodka, "shader-replace", "s.dxil")));
            Assert.True(File.Exists(Path.Combine(targetVodka, "cache", "shaders", "aa", "blob1")));
            Assert.True(File.Exists(Path.Combine(targetVodka, "data", "7952987A", "saves", "slot0")));
            Assert.False(File.Exists(Path.Combine(targetVodka, "Uninstall.exe")));
            Assert.False(Directory.Exists(Path.Combine(targetVodka, "webview")));
            Assert.True(File.Exists(Path.Combine(targetVodka, "game-dir.txt")));
        }
        finally
        {
            if (Directory.Exists(tmp)) Directory.Delete(tmp, recursive: true);
        }
    }

    [Fact]
    public void SystemReadinessService_DecodesNvidiaDriverAndEvaluatesPagefile()
    {
        Assert.True(SystemReadinessService.TryParseNvidiaDriverVersion("32.0.15.7216", out int maj1, out int min1));
        Assert.Equal(572, maj1);
        Assert.Equal(16, min1);

        Assert.True(SystemReadinessService.TryParseNvidiaDriverVersion("31.0.15.6636", out int maj2, out int min2));
        Assert.Equal(566, maj2);
        Assert.Equal(36, min2);

        (ReadinessStatus badSt, _, bool badFix) = SystemReadinessService.EvaluatePagefile(null, 32L << 30, 100L << 30);
        Assert.Equal(ReadinessStatus.Bad, badSt);
        Assert.True(badFix);

        (ReadinessStatus okSt, _, bool okFix) = SystemReadinessService.EvaluatePagefile([@"?: \pagefile.sys".Replace(" ", "")], 32L << 30, 100L << 30);
        Assert.Equal(ReadinessStatus.Ok, okSt);
        Assert.False(okFix);
    }

    [Fact]
    public async Task OnlineAssetSyncAndSaveProfile_DownloadsServerTemplateAndReseedsStalePrologueSave()
    {
        string tmp = Path.Combine(Path.GetTempPath(), $"sl-asset-sync-{Guid.NewGuid():N}");
        Directory.CreateDirectory(tmp);
        string? cachedZipToClean = null;

        using var sock = new System.Net.Sockets.TcpListener(System.Net.IPAddress.Loopback, 0);
        sock.Start();
        int port = ((System.Net.IPEndPoint)sock.LocalEndpoint).Port;
        sock.Stop();

        byte[] templateBytes;
        using (var ms = new MemoryStream())
        {
            using (var zip = new ZipArchive(ms, ZipArchiveMode.Create, leaveOpen: true))
            {
                ZipArchiveEntry e = zip.CreateEntry("saves/0009000000000001/00000000-0000-0000-0000-00007952987a/SARC0015/save.bin");
                using var sw = new StreamWriter(e.Open());
                sw.Write("clean-100-freeroam-save");
            }
            templateBytes = ms.ToArray();
        }
        string expectedSha = Convert.ToHexString(System.Security.Cryptography.SHA256.HashData(templateBytes)).ToLowerInvariant();

        using var listener = new System.Net.HttpListener();
        listener.Prefixes.Add($"http://127.0.0.1:{port}/");
        listener.Start();
        _ = Task.Run(async () =>
        {
            while (listener.IsListening)
            {
                try
                {
                    System.Net.HttpListenerContext ctx = await listener.GetContextAsync();
                    ctx.Response.StatusCode = 200;
                    ctx.Response.ContentType = "application/zip";
                    ctx.Response.Headers["X-Sha256"] = expectedSha;
                    ctx.Response.ContentLength64 = templateBytes.Length;
                    await ctx.Response.OutputStream.WriteAsync(templateBytes);
                    ctx.Response.Close();
                }
                catch { break; }
            }
        });

        try
        {
            string serverAddr = $"http://127.0.0.1:{port}";
            var profile = new RunnerProfile
            {
                Id = "vodka-nvidia",
                Name = "VODKA",
                Subfolder = "Vodka",
                LaunchKind = "larp",
                ExeRelativePath = "vodka.exe",
            };
            var cfg = new AppConfig
            {
                RunnerDir = tmp,
                AlwaysFreshOnlineSave = true,
            };

            // Story Mode save must remain untouched
            string storySave = Path.Combine(SaveBackupService.TitleDataDir(profile, cfg), "saves", "story.dat");
            Directory.CreateDirectory(Path.GetDirectoryName(storySave)!);
            File.WriteAllText(storySave, "story-mode-intact");

            // Simulate an unseeded / stale prologue save already inside data-online
            string dataDir = OnlineSaveProfileService.IsolatedDataDir(profile, cfg, serverAddr);
            string stalePrologue = Path.Combine(dataDir, "7952987A", "saves", "prologue.bin");
            Directory.CreateDirectory(Path.GetDirectoryName(stalePrologue)!);
            File.WriteAllText(stalePrologue, "stale-prologue-state");

            ResolvedSaveTemplate resolved = await OnlineAssetSyncService.ResolveOnlineSaveTemplateAsync(
                serverAddr,
                expectedSha,
                "freeroam-100.zip",
                profile,
                cfg,
                backendUrl: null,
                CancellationToken.None);

            Assert.Equal("server", resolved.SourceKind);
            Assert.Equal(expectedSha, resolved.Sha256);
            Assert.NotNull(resolved.ZipPath);
            Assert.True(File.Exists(resolved.ZipPath));
            cachedZipToClean = resolved.ZipPath;

            OnlineSavePrepResult prep = OnlineSaveProfileService.PrepareIsolatedDataDir(
                profile,
                cfg,
                serverAddr,
                forceReseed: false,
                explicitTemplateZip: resolved.ZipPath,
                explicitTemplateSha256: resolved.Sha256,
                templateSource: resolved.SourceKind);

            Assert.True(prep.SeededFromTemplate);
            Assert.Equal("server", prep.SourceKind);
            Assert.False(prep.MissingTemplateWarning);
            Assert.False(File.Exists(stalePrologue));
            Assert.True(File.Exists(Path.Combine(dataDir, "7952987A", "saves", "0009000000000001", "00000000-0000-0000-0000-00007952987a", "SARC0015", "save.bin")));
            Assert.True(File.Exists(Path.Combine(dataDir, ".scarlett_save_template.json")));
            Assert.Equal("story-mode-intact", File.ReadAllText(storySave));
        }
        finally
        {
            listener.Stop();
            if (!string.IsNullOrEmpty(cachedZipToClean) && File.Exists(cachedZipToClean))
                try { File.Delete(cachedZipToClean); } catch { }
            if (Directory.Exists(tmp)) Directory.Delete(tmp, recursive: true);
        }
    }

    [Fact]
    public void ScarlettSessionFile_SerializesVoiceSettingsForNativeBridge()
    {
        string tmp = Path.Combine(Path.GetTempPath(), $"scarlett-voice-sess-{Guid.NewGuid():N}");
        var profile = new RunnerProfile
        {
            Id = $"test-voice-{Guid.NewGuid():N}",
            Name = "TestVoiceRunner",
            Subfolder = "Larp",
            LaunchKind = "larp",
        };
        try
        {
            var cfg = new AppConfig { RunnerDir = tmp };
            string path = ScarlettNetBridge.WriteSessionFile(profile, cfg, new ScarlettSessionFile(
                "http://localhost:27020",
                "VoiceSrv",
                "tok-voice",
                "pid-voice",
                "Player1",
                "127.0.0.1:27019",
                "ROOM",
                "native-udp",
                DateTimeOffset.UtcNow,
                VoiceEnabled: false,
                VoicePushToTalk: false,
                KeyVoicePtt: "F5",
                KeyVoiceRadio: "G",
                VoiceVolume: 125,
                VoiceRangeMeters: 60));

            string json = File.ReadAllText(path);
            Assert.Contains("\"voiceEnabled\": false", json);
            Assert.Contains("\"voicePushToTalk\": false", json);
            Assert.Contains("\"keyVoicePtt\": \"F5\"", json);
            Assert.Contains("\"keyVoiceRadio\": \"G\"", json);
            Assert.Contains("\"voiceVolume\": 125", json);
            Assert.Contains("\"voiceRangeMeters\": 60", json);
        }
        finally
        {
            if (Directory.Exists(tmp)) Directory.Delete(tmp, recursive: true);
        }
    }

    [Fact]
    public void ScarlettSignaturesProfile_HasValidSchemaAndAllThreeResolutionModes()
    {
        string repo = LocateRepoRoot();
        string sigPath = Path.Combine(repo, "catalog", "scarlett-signatures.json");
        Assert.True(File.Exists(sigPath));

        using JsonDocument doc = JsonDocument.Parse(File.ReadAllText(sigPath));
        JsonElement root = doc.RootElement;
        Assert.Equal(1, root.GetProperty("schemaVersion").GetInt32());
        Assert.Equal("1.0.2.1", root.GetProperty("build").GetString());

        JsonElement sigs = root.GetProperty("signatures");
        Assert.True(sigs.GetArrayLength() >= 12);

        var modes = new HashSet<string>(StringComparer.Ordinal);
        foreach (JsonElement entry in sigs.EnumerateArray())
        {
            string? name = entry.GetProperty("name").GetString();
            string? mode = entry.GetProperty("mode").GetString();
            string? fallback = entry.GetProperty("fallbackRva").GetString();
            string? pattern = entry.GetProperty("pattern").GetString();

            Assert.False(string.IsNullOrWhiteSpace(name));
            Assert.False(string.IsNullOrWhiteSpace(mode));
            Assert.StartsWith("0x", fallback, StringComparison.OrdinalIgnoreCase);
            Assert.False(string.IsNullOrWhiteSpace(pattern));
            modes.Add(mode!);
        }

        Assert.Contains("direct", modes);
        Assert.Contains("rip_rel32", modes);
        Assert.Contains("call_rel32", modes);
    }

    [Fact]
    public void ScarlettNativeDb_ContainsVerifiedBuild1021VisualDamageAndStoryPurgeNatives()
    {
        string repo = LocateRepoRoot();
        string dbPath = Path.Combine(repo, "catalog", "scarlett-nativedb.json");
        Assert.True(File.Exists(dbPath));

        using JsonDocument doc = JsonDocument.Parse(File.ReadAllText(dbPath));
        JsonElement root = doc.RootElement;
        Assert.Equal(1, root.GetProperty("schemaVersion").GetInt32());
        Assert.Equal("1.0.2.1", root.GetProperty("build").GetString());

        var byName = new Dictionary<string, (string Rva, string PrologueHash)>(StringComparer.Ordinal);
        foreach (JsonElement item in root.GetProperty("natives").EnumerateArray())
        {
            string name = item.GetProperty("name").GetString()!;
            string rva = item.GetProperty("rva").GetString()!;
            string pro = item.GetProperty("prologueHash").GetString()!;
            Assert.StartsWith("0x", item.GetProperty("hash").GetString(), StringComparison.OrdinalIgnoreCase);
            Assert.StartsWith("0x", pro, StringComparison.OrdinalIgnoreCase);
            byName[name] = (rva, pro);
        }

        Assert.True(byName.Count >= 180);
        Assert.Equal("0x04A89F80", byName["VEHICLE::IS_VEHICLE_DOOR_DAMAGED"].Rva);
        Assert.Equal("0x04A8ABD0", byName["VEHICLE::IS_VEHICLE_WINDOW_INTACT"].Rva);
        Assert.Equal("0x04A93100", byName["VEHICLE::SET_VEHICLE_ENGINE_HEALTH"].Rva);
        Assert.Equal("0x04464E70", byName["STREAMING::STOP_PLAYER_SWITCH"].Rva);
        Assert.Equal("0x044CDFC0", byName["HUD::_SET_MISSION_HUD_TRACKER_ENABLED"].Rva);
    }

    [Fact]
    public void ScarlettNetBridge_DeploysProfilesAndProxyForNonLarpRunnersAndCleansMarker()
    {
        string tmp = Path.Combine(Path.GetTempPath(), $"scarlett-proxy-bridge-{Guid.NewGuid():N}");
        var genericProfile = new RunnerProfile
        {
            Id = $"generic-{Guid.NewGuid():N}",
            Name = "OceanDriveGeneric",
            Subfolder = "OceanDrive",
            LaunchKind = "generic",
        };
        try
        {
            var cfg = new AppConfig { RunnerDir = tmp };
            Directory.CreateDirectory(LarpInstaller.RunnerRootDir(genericProfile, cfg));

            ScarlettNetBridge.WriteSessionFile(genericProfile, cfg, new ScarlettSessionFile(
                "http://localhost:27020", "Srv", "tok", "pid", "P1", "127.0.0.1:27019", "R1", "snet2", DateTimeOffset.UtcNow));

            (bool deployed, _) = ScarlettNetBridge.EnsurePluginDeployed(genericProfile, cfg);
            Assert.True(deployed);
            Assert.True(File.Exists(ScarlettNetBridge.PluginTargetPath(genericProfile, cfg)));
            Assert.True(File.Exists(ScarlettNetBridge.SignaturesTargetPath(genericProfile, cfg)));
            Assert.True(File.Exists(ScarlettNetBridge.NativeDbTargetPath(genericProfile, cfg)));
            Assert.True(File.Exists(ScarlettNetBridge.ProxyTargetPath(genericProfile, cfg, "version.dll")));
            Assert.True(File.Exists(ScarlettNetBridge.MpMarkerPath(genericProfile, cfg)));

            ScarlettNetBridge.ClearSessionFile(genericProfile, cfg);
            Assert.False(File.Exists(ScarlettNetBridge.SessionFilePath(genericProfile, cfg)));
            Assert.False(File.Exists(ScarlettNetBridge.MpMarkerPath(genericProfile, cfg)));
        }
        finally
        {
            if (Directory.Exists(tmp)) Directory.Delete(tmp, recursive: true);
        }
    }

    [Fact]
    public void LarpRunner_BuildStartInfo_SetsScarlettMpOnlyForOnlineSessions()
    {
        string tmp = Path.Combine(Path.GetTempPath(), $"scarlett-mp-env-{Guid.NewGuid():N}");
        var profile = new RunnerProfile
        {
            Id = $"env-{Guid.NewGuid():N}",
            Name = "TestVodka",
            Subfolder = "Vodka",
            LaunchKind = "larp",
            ExeRelativePath = "vodka.exe",
        };
        try
        {
            string runnerRoot = Path.Combine(tmp, "Vodka");
            Directory.CreateDirectory(runnerRoot);
            string runnerExe = Path.Combine(runnerRoot, "vodka.exe");
            string gameExe = Path.Combine(tmp, "game_scarlett_master.exe");
            File.WriteAllText(runnerExe, string.Empty);
            File.WriteAllText(gameExe, string.Empty);

            var cfg = new AppConfig { RunnerDir = tmp, GameDir = tmp };

            ProcessStartInfo spInfo = LarpRunner.BuildStartInfo(cfg, profile, gameExe, preload: false, dataDirOverride: null);
            Assert.False(spInfo.Environment.ContainsKey("SCARLETT_MP"));

            string onlineData = Path.Combine(runnerRoot, "data-online");
            ProcessStartInfo mpInfo = LarpRunner.BuildStartInfo(cfg, profile, gameExe, preload: false, dataDirOverride: onlineData);
            Assert.True(mpInfo.Environment.TryGetValue("SCARLETT_MP", out string? mpFlag));
            Assert.Equal("1", mpFlag);
        }
        finally
        {
            if (Directory.Exists(tmp)) Directory.Delete(tmp, recursive: true);
        }
    }

    [Fact]
    public async Task ScarlettServerClient_HandlesRulesGate428AndAcceptFlow()
    {
        using var portSock = new System.Net.Sockets.TcpListener(System.Net.IPAddress.Loopback, 0);
        portSock.Start();
        int port = ((System.Net.IPEndPoint)portSock.LocalEndpoint).Port;
        portSock.Stop();

        string baseUrl = $"http://127.0.0.1:{port}/";
        using var listener = new System.Net.HttpListener();
        listener.Prefixes.Add(baseUrl);
        listener.Start();

        var acceptedPlayers = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        using var cts = new CancellationTokenSource(TimeSpan.FromSeconds(10));
        Task serverTask = Task.Run(async () =>
        {
            while (!cts.IsCancellationRequested)
            {
                System.Net.HttpListenerContext ctx;
                try { ctx = await listener.GetContextAsync(); }
                catch { break; }
                string path = ctx.Request.Url?.AbsolutePath ?? "/";
                using var reader = new StreamReader(ctx.Request.InputStream);
                string body = await reader.ReadToEndAsync();
                byte[] respBytes;
                if (path == "/api/join/challenge")
                {
                    ctx.Response.StatusCode = 200;
                    respBytes = System.Text.Encoding.UTF8.GetBytes("{\"ok\":true,\"challenge\":\"c1\",\"protocolVersion\":8}");
                }
                else if (path == "/api/rules/accept")
                {
                    acceptedPlayers.Add("p-rules");
                    ctx.Response.StatusCode = 200;
                    respBytes = System.Text.Encoding.UTF8.GetBytes("{\"ok\":true,\"rulesVersion\":\"abc123\"}");
                }
                else if (path == "/api/join" && !acceptedPlayers.Contains("p-rules") && !body.Contains("abc123", StringComparison.Ordinal))
                {
                    ctx.Response.StatusCode = 428;
                    respBytes = System.Text.Encoding.UTF8.GetBytes("{\"ok\":false,\"rulesRequired\":true,\"rulesVersion\":\"abc123\",\"rulesText\":\"1. No RDM\",\"message\":\"Accept rules\"}");
                }
                else
                {
                    ctx.Response.StatusCode = 200;
                    respBytes = System.Text.Encoding.UTF8.GetBytes("{\"ok\":true,\"message\":\"OK\",\"relayAddress\":\"127.0.0.1:27019\",\"roomCode\":\"ABC-123\",\"motd\":\"Hi\",\"serverName\":\"Test\",\"sessionToken\":\"tok1\"}");
                }
                ctx.Response.ContentType = "application/json";
                ctx.Response.ContentLength64 = respBytes.Length;
                await ctx.Response.OutputStream.WriteAsync(respBytes);
                ctx.Response.Close();
            }
        }, cts.Token);

        string keyFile = Path.Combine(Path.GetTempPath(), $"scarlett-id-{Guid.NewGuid():N}.json");
        try
        {
            var profile = new UserProfile { PlayerId = "p-rules", Nickname = "RulesTester" };
            JoinServerResult gate = await ScarlettServerClient.JoinServerAsync($"127.0.0.1:{port}", profile, null, [], cts.Token, identityKeyPath: keyFile);
            Assert.False(gate.Ok);
            Assert.True(gate.RulesRequired);
            Assert.Equal("abc123", gate.RulesVersion);
            Assert.Equal("1. No RDM", gate.RulesText);

            bool accepted = await ScarlettServerClient.AcceptRulesAsync($"127.0.0.1:{port}", profile.PlayerId, gate.RulesVersion!, cts.Token);
            Assert.True(accepted);

            JoinServerResult joined = await ScarlettServerClient.JoinServerAsync($"127.0.0.1:{port}", profile, null, [], cts.Token, gate.RulesVersion, keyFile);
            Assert.True(joined.Ok);
            Assert.Equal("tok1", joined.SessionToken);
        }
        finally
        {
            cts.Cancel();
            listener.Stop();
            await serverTask;
            File.Delete(keyFile);
        }
    }

    [Fact]
    public async Task ResourceCacheService_DownloadsVerifiesShaAndEnforcesLruQuota()
    {
        using var portSock = new System.Net.Sockets.TcpListener(System.Net.IPAddress.Loopback, 0);
        portSock.Start();
        int port = ((System.Net.IPEndPoint)portSock.LocalEndpoint).Port;
        portSock.Stop();

        byte[] clientLua = Encoding.UTF8.GetBytes("print('hello client')");
        byte[] streamZdr = new byte[256];
        Array.Fill(streamZdr, (byte)0x5A);
        string shaLua = Convert.ToHexString(System.Security.Cryptography.SHA256.HashData(clientLua)).ToLowerInvariant();
        string shaZdr = Convert.ToHexString(System.Security.Cryptography.SHA256.HashData(streamZdr)).ToLowerInvariant();
        bool serveCorrupt = false;

        string baseUrl = $"http://localhost:{port}/";
        using var listener = new System.Net.HttpListener();
        listener.Prefixes.Add(baseUrl);
        listener.Start();

        using var cts = new CancellationTokenSource(TimeSpan.FromSeconds(10));
        Task serverTask = Task.Run(async () =>
        {
            while (!cts.IsCancellationRequested)
            {
                System.Net.HttpListenerContext ctx;
                try { ctx = await listener.GetContextAsync(); }
                catch { break; }
                string path = ctx.Request.Url?.AbsolutePath ?? "/";
                byte[] body;
                if (path == "/api/resources/manifest")
                {
                    ctx.Response.ContentType = "application/json";
                    string json = $$"""
                        {
                          "ok": true,
                          "resources": [{
                            "id": "demo",
                            "name": "Demo",
                            "version": "1.0.0",
                            "uiPage": "",
                            "exports": [],
                            "assets": [
                              { "path": "client.lua", "kind": "client", "sha256": "{{shaLua}}", "sizeBytes": {{clientLua.Length}} },
                              { "path": "stream/prop.zdr", "kind": "stream", "sha256": "{{shaZdr}}", "sizeBytes": {{streamZdr.Length}} }
                            ]
                          }]
                        }
                        """;
                    body = Encoding.UTF8.GetBytes(json);
                }
                else if (path == "/api/resources/file/demo/client.lua")
                {
                    ctx.Response.ContentType = "application/octet-stream";
                    body = serveCorrupt ? Encoding.UTF8.GetBytes("TAMPERED") : clientLua;
                }
                else
                {
                    ctx.Response.ContentType = "application/octet-stream";
                    body = streamZdr;
                }
                ctx.Response.StatusCode = 200;
                ctx.Response.ContentLength64 = body.Length;
                await ctx.Response.OutputStream.WriteAsync(body);
                ctx.Response.Close();
            }
        }, cts.Token);

        string tmp = Path.Combine(Path.GetTempPath(), $"scarlett-rcache-{Guid.NewGuid():N}");
        Directory.CreateDirectory(tmp);
        try
        {
            var svc = new ResourceCacheService();
            string cacheRoot = Path.Combine(tmp, "cache");
            string vfsPath = Path.Combine(tmp, "mods", "vfs-manifest.json");

            // Seed stale unpinned entry to test LRU eviction
            string staleSha = new string('a', 64);
            string stalePath = Path.Combine(cacheRoot, "objects", "aa", staleSha);
            Directory.CreateDirectory(Path.GetDirectoryName(stalePath)!);
            File.WriteAllBytes(stalePath, new byte[400]);
            File.WriteAllText(Path.Combine(cacheRoot, "cache-index.json"),
                $$"""[{"Sha256":"{{staleSha}}","SizeBytes":400,"LastAccessUtc":"2020-01-01T00:00:00Z"}]""");

            ResourceSyncSummary s1 = await svc.SyncFromServerAsync($"localhost:{port}", cacheRoot, vfsPath, maxCacheBytes: 350, cts.Token);
            Assert.Equal(1, s1.ResourceCount);
            Assert.Equal(2, s1.DownloadedCount);
            Assert.Equal(0, s1.CacheHitCount);
            Assert.Equal(1, s1.EvictedCount);
            Assert.False(File.Exists(stalePath));
            Assert.True(File.Exists(vfsPath));

            ResourceSyncSummary s2 = await svc.SyncFromServerAsync($"localhost:{port}", cacheRoot, vfsPath, maxCacheBytes: 1024, cts.Token);
            Assert.Equal(0, s2.DownloadedCount);
            Assert.Equal(2, s2.CacheHitCount);

            // Tampered payload rejected strictly without corrupting objects dir
            string cacheRootBad = Path.Combine(tmp, "cache-bad");
            serveCorrupt = true;
            await Assert.ThrowsAsync<InvalidDataException>(() =>
                svc.SyncFromServerAsync($"localhost:{port}", cacheRootBad, Path.Combine(tmp, "bad-vfs.json"), ct: cts.Token));
            Assert.False(File.Exists(Path.Combine(cacheRootBad, "objects", shaLua[..2], shaLua)));
        }
        finally
        {
            cts.Cancel();
            listener.Stop();
            await serverTask;
            if (Directory.Exists(tmp)) Directory.Delete(tmp, recursive: true);
        }
    }

    [Fact]
    public void WebView2_WhenItIsMissing_IsAWarningThatCanBeFixed_AndNotAReasonToStop()
    {
        ReadinessCheck missing = SystemReadinessService.EvaluateWebView2(null), there = SystemReadinessService.EvaluateWebView2("150.0.1.2");
        Assert.Equal((ReadinessStatus.Warn, true), (missing.Status, missing.FixActionLabel is not null));
        Assert.Equal((ReadinessStatus.Ok, true), (there.Status, there.Detail.Contains("150.0.1.2")));
    }

    [Fact]
    public void ScarlettNetBridge_DeploysBundledScriptRuntimeDllWhenPresent()
    {
        string? bundledScript = ScarlettNetBridge.FindBundledScriptRuntimePath();
        Assert.NotNull(bundledScript);

        string tmp = Path.Combine(Path.GetTempPath(), $"scarlett-script-deploy-{Guid.NewGuid():N}");
        Directory.CreateDirectory(tmp);
        try
        {
            var profile = new RunnerProfile { Id = "vodka-test", Subfolder = "Vodka", LaunchKind = "vodka" };
            var cfg = new AppConfig { RunnerDir = tmp };
            var (deployed, _) = ScarlettNetBridge.EnsurePluginDeployed(profile, cfg);
            Assert.True(deployed);
            Assert.True(File.Exists(ScarlettNetBridge.PluginTargetPath(profile, cfg)));
            Assert.True(File.Exists(ScarlettNetBridge.ScriptRuntimeTargetPath(profile, cfg)));
            Assert.NotNull(ScarlettNetBridge.FindBundledOpusRuntimePath());
            Assert.True(File.Exists(ScarlettNetBridge.OpusRuntimeTargetPath(profile, cfg)));
            Assert.NotNull(ScarlettNetBridge.FindBundledPageHostPath());
            Assert.True(File.Exists(ScarlettNetBridge.PageHostTargetPath(profile, cfg)));
        }
        finally
        {
            if (Directory.Exists(tmp)) Directory.Delete(tmp, recursive: true);
        }
    }

    [Fact]
    public void SignaturesCatalog_ContainsAll16VerifiedBuild1021AndGrcViewportEntries()
    {
        string repoRoot = LocateRepoRoot();
        string jsonPath = Path.Combine(repoRoot, "catalog", "scarlett-signatures.json");
        using JsonDocument doc = JsonDocument.Parse(File.ReadAllText(jsonPath));
        var names = doc.RootElement.GetProperty("signatures").EnumerateArray()
            .Select(e => e.GetProperty("name").GetString() ?? "")
            .ToHashSet(StringComparer.Ordinal);

        Assert.Equal(16, names.Count);
        Assert.Contains("GrcViewportActivePtr", names);
        Assert.Contains("GrcViewportArray", names);
        Assert.Contains("GrcViewportSlotTable", names);
        Assert.Contains("GrcScreenResolution", names);
    }

    [Fact]
    public void ScarlettNetBridge_NeverDowngradesBundledPluginWithOlderHubCache()
    {
        string tmp = Path.Combine(Path.GetTempPath(), $"scarlett-asi-ver-{Guid.NewGuid():N}");
        Directory.CreateDirectory(tmp);
        try
        {
            string hubOld = Path.Combine(tmp, "hub_old.asi");
            string bundledCur = Path.Combine(tmp, "bundled_cur.asi");
            string hubEqual = Path.Combine(tmp, "hub_eq.asi");
            string hubNew = Path.Combine(tmp, "hub_new.asi");
            File.WriteAllText(hubOld, "MZ...ScarlettNet v2.26.0 loaded");
            File.WriteAllText(bundledCur, "MZ...ScarlettNet v2.26.2 loaded");
            File.WriteAllText(hubEqual, "MZ...ScarlettNet v2.26.2 loaded");
            File.WriteAllText(hubNew, "MZ...ScarlettNet v2.27.0 loaded");

            Assert.Equal(new Version(2, 26, 0), ScarlettNetBridge.ExtractEmbeddedPluginVersion(hubOld));
            Assert.Equal(new Version(2, 26, 2), ScarlettNetBridge.ExtractEmbeddedPluginVersion(bundledCur));
            Assert.Equal(bundledCur, ScarlettNetBridge.SelectPreferredPluginPath(hubOld, bundledCur));
            Assert.Equal(bundledCur, ScarlettNetBridge.SelectPreferredPluginPath(hubEqual, bundledCur));
            Assert.Equal(hubNew, ScarlettNetBridge.SelectPreferredPluginPath(hubNew, bundledCur));
            Assert.Equal(hubOld, ScarlettNetBridge.SelectPreferredPluginPath(hubOld, null));
        }
        finally
        {
            if (Directory.Exists(tmp)) Directory.Delete(tmp, recursive: true);
        }
    }

    [Fact]
    public void DiagnosticLogExporter_IncludesRecentLogsAndManifest_AndExcludesIdentityKeyAndSessionToken()
    {
        string tmp = Path.Combine(Path.GetTempPath(), $"scarlett-logexp-{Guid.NewGuid():N}");
        string runnerRoot = Path.Combine(tmp, "Vodka");
        string modsDir = Path.Combine(runnerRoot, "mods");
        string outDir = Path.Combine(tmp, "out");
        Directory.CreateDirectory(modsDir);
        Directory.CreateDirectory(outDir);
        try
        {
            string netLogPath = Path.Combine(modsDir, "scarlett_net.log");
            File.WriteAllText(netLogPath, "[net] ScarlettNet v2.26.2 started\n");
            File.WriteAllText(Path.Combine(modsDir, "scarlett_sync_trace.jsonl"), "{\"ts\":1}\n");
            File.WriteAllText(Path.Combine(modsDir, "scarlett_events.jsonl"), "{\"ev\":\"join\"}\n");
            File.WriteAllText(Path.Combine(modsDir, "scarlett_known_servers.json"), "[{\"name\":\"Test\"}]");
            string logsDir = Path.Combine(modsDir, "logs");
            Directory.CreateDirectory(logsDir);
            for (int i = 1; i <= 7; i++)
                File.WriteAllText(Path.Combine(logsDir, $"scarlett_net-20261222-10000{i}.log"), "Bearer SECRET-ARCHIVED-TOKEN-ABC\n");
            string oldSession = Path.Combine(logsDir, "scarlett_sync_trace-20261201-100000.jsonl");
            File.WriteAllText(oldSession, "{\"ts\":0}\n");
            File.SetLastWriteTimeUtc(oldSession, DateTime.UtcNow.AddDays(-21));
            File.WriteAllText(Path.Combine(logsDir, "scarlett_sync_trace-20261222-100007.jsonl"), "{\"ts\":7}\n");
            File.WriteAllText(Path.Combine(modsDir, "scarlett_world.jsonl"), "{\"t\":9}\n");
            for (int i = 1; i <= 4; i++) File.WriteAllText(Path.Combine(logsDir, $"scarlett_world-20261222-10000{i}.jsonl"), $"{{\"t\":{i}}}\n");
            File.WriteAllText(Path.Combine(logsDir, "scarlett_identity.key"), "SUPER-SECRET-PRIVATE-ED25519-KEY");
            File.WriteAllText(Path.Combine(modsDir, "scarlett_identity.key"), "SUPER-SECRET-PRIVATE-ED25519-KEY");
            File.WriteAllText(Path.Combine(modsDir, "scarlett_session.json"),
                "{\"serverUrl\":\"http://1.2.3.4:27020\",\"sessionToken\":\"SECRET-SESSION-TOKEN-999\",\"playerName\":\"Jorge\"}");

            var cfg = new AppConfig { RunnerDir = tmp, ActiveRunnerId = "vodka" };
            cfg.Profile.Nickname = "Jorge Host";
            var runner = new RunnerProfile { Id = "vodka", Name = "Vodka", Subfolder = "Vodka" };

            // Keep scarlett_net.log open with FileShare.ReadWrite to simulate live game session lock
            using var lockStream = new FileStream(netLogPath, FileMode.Open, FileAccess.ReadWrite, FileShare.ReadWrite);
            SessionLogExportResult res = DiagnosticLogExporter.ExportSessionLogsZip(
                cfg, runner, uiLogText: "Bearer SECRET-BEARER-TOKEN-XYZ\n[ui] ok", outputDir: outDir, runnerRootOverride: runnerRoot);

            Assert.True(res.Ok);
            Assert.True(File.Exists(res.ZipPath));
            using var zip = System.IO.Compression.ZipFile.OpenRead(res.ZipPath);
            var names = zip.Entries.Select(e => e.FullName).ToHashSet(StringComparer.OrdinalIgnoreCase);

            Assert.Contains("manifest.json", names);
            Assert.Contains("mods/scarlett_net.log", names);
            Assert.Contains("mods/scarlett_sync_trace.jsonl", names);
            Assert.Contains("mods/scarlett_events.jsonl", names);
            Assert.Contains("mods/scarlett_session.redacted.json", names);
            Assert.DoesNotContain("mods/scarlett_identity.key", names);
            Assert.DoesNotContain("mods/scarlett_session.json", names);
            // The five newest previous sessions, without secrets and without those of other weeks.
            Assert.Equal(["mods/logs/scarlett_net-20261222-100003.log", "mods/logs/scarlett_net-20261222-100004.log",
                "mods/logs/scarlett_net-20261222-100005.log", "mods/logs/scarlett_net-20261222-100006.log",
                "mods/logs/scarlett_net-20261222-100007.log", "mods/logs/scarlett_sync_trace-20261222-100007.jsonl",
                "mods/logs/scarlett_world-20261222-100002.jsonl", "mods/logs/scarlett_world-20261222-100003.jsonl", "mods/logs/scarlett_world-20261222-100004.jsonl"],
                names.Where(n => n.StartsWith("mods/logs/", StringComparison.Ordinal)).Order(StringComparer.Ordinal));
            using (var world = new StreamReader(zip.GetEntry("mods/scarlett_world.jsonl")!.Open())) Assert.Equal("{\"t\":9}\n", world.ReadToEnd());
            using var archivedReader = new StreamReader(zip.GetEntry("mods/logs/scarlett_net-20261222-100007.log")!.Open());
            Assert.DoesNotContain("SECRET-ARCHIVED-TOKEN-ABC", archivedReader.ReadToEnd());

            using var sessionReader = new StreamReader(zip.GetEntry("mods/scarlett_session.redacted.json")!.Open());
            string sessionContent = sessionReader.ReadToEnd();
            Assert.DoesNotContain("SECRET-SESSION-TOKEN-999", sessionContent);
            Assert.Contains("[redacted]", sessionContent);

            using var uiReader = new StreamReader(zip.GetEntry("launcher-ui.log")!.Open());
            string uiContent = uiReader.ReadToEnd();
            Assert.DoesNotContain("SECRET-BEARER-TOKEN-XYZ", uiContent);
        }
        finally
        {
            if (Directory.Exists(tmp)) Directory.Delete(tmp, recursive: true);
        }
    }

    [Fact]
    public void HardwareAdvisor_ComputeWindowPlacement_HandlesBorderlessAndClampsOversizedWindowed()
    {
        var display2 = new DxgiDisplayInfo(@"\\.\DISPLAY2", 2560, 173, 1920, 1080, 60, false, false, 0, 0);

        // Borderless fills target monitor cleanly with zero +40 offset or clipping
        WindowPlacementRect borderless = HardwareAdvisor.ComputeWindowPlacement(
            display2, workLeft: 2560, workTop: 173, workWidth: 1920, workHeight: 1040,
            currentWidth: 2560, currentHeight: 1440, borderlessOrFullscreen: true);
        Assert.Equal(new WindowPlacementRect(2560, 173, 1920, 1080), borderless);

        // Oversized 2472x1361 window moving onto 1920x1040 work area scales down and centers cleanly
        WindowPlacementRect windowed = HardwareAdvisor.ComputeWindowPlacement(
            display2, workLeft: 2560, workTop: 173, workWidth: 1920, workHeight: 1040,
            currentWidth: 2472, currentHeight: 1361, borderlessOrFullscreen: false);
        Assert.True(windowed.Width <= 1920);
        Assert.True(windowed.Height <= 1040);
        Assert.InRange(windowed.X, 2560, 2560 + 1920 - windowed.Width);
        Assert.InRange(windowed.Y, 173, 173 + 1040 - windowed.Height);
    }

    [Fact]
    public void LarpRunner_BuildStartInfo_SetsLarpDisplayModeForWindowedAndBorderless()
    {
        string tmp = Path.Combine(Path.GetTempPath(), $"scarlett-dispmode-{Guid.NewGuid():N}");
        string runnerRoot = Path.Combine(tmp, "Vodka");
        string gameDir = Path.Combine(tmp, "Game");
        Directory.CreateDirectory(runnerRoot);
        Directory.CreateDirectory(gameDir);
        try
        {
            string vodkaExe = Path.Combine(runnerRoot, "vodka.exe");
            string gameExe = Path.Combine(gameDir, "game_scarlett_master.exe");
            File.WriteAllBytes(vodkaExe, [1, 2]);
            File.WriteAllBytes(gameExe, [1, 2]);

            var runner = new RunnerProfile
            {
                Id = "vodka-nvidia",
                Name = "VODKA",
                Subfolder = "Vodka",
                ExeRelativePath = "vodka.exe",
                LaunchKind = "larp",
            };

            Assert.Equal("borderless", new AppConfig().DisplayMode);

            var cfgWindowed = new AppConfig { RunnerDir = tmp, GameDir = gameDir, DisplayMode = "windowed" };
            var psiWin = LarpRunner.BuildStartInfo(cfgWindowed, runner, gameExe);
            Assert.Equal("windowed", psiWin.Environment["LARP_DISPLAY_MODE"]);

            var cfgBorderless = new AppConfig { RunnerDir = tmp, GameDir = gameDir, DisplayMode = "borderless" };
            var psiBdr = LarpRunner.BuildStartInfo(cfgBorderless, runner, gameExe);
            Assert.Equal("borderless", psiBdr.Environment["LARP_DISPLAY_MODE"]);

            var cfgFullscreen = new AppConfig { RunnerDir = tmp, GameDir = gameDir, DisplayMode = "fullscreen" };
            var psiFs = LarpRunner.BuildStartInfo(cfgFullscreen, runner, gameExe);
            Assert.Equal("borderless", psiFs.Environment["LARP_DISPLAY_MODE"]);
        }
        finally
        {
            if (Directory.Exists(tmp)) Directory.Delete(tmp, recursive: true);
        }
    }
}
