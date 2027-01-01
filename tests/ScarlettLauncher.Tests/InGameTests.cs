using System.IO;
using System.IO.Pipes;
using System.Text;
using System.Text.Json;
using ScarlettLauncher.Services;
using ScarlettLauncher.Services.InGame;
using ScarlettLauncher.Services.Joining;
using ScarlettLauncher.Services.Security;
using Xunit;

namespace ScarlettLauncher.Tests;

/// <summary>What the game that is open asks the launcher: the list, entering a server, and the settings.</summary>
public sealed class InGameTests
{
    private static RemoteServerInfo Info(bool password = false, string? rules = null) =>
        new("id", "Vice", "", "", "EU", [], "127.0.0.1", 27021, 27020, 3, 32, password, "public", "", 1, RulesText: rules);

    /// <summary>A launcher that says what each test wants.</summary>
    private sealed class Steps : IEntrySteps
    {
        public RemoteServerInfo? Server = Info();
        public JoinObstacle Obstacle;
        public string? Saved;
        public ServerFiles? Files;
        public Queue<JoinServerResult> Answers = new();
        public Func<CancellationToken, Task>? Door;
        public List<string> Did = [];
        public List<JoinAttempt> Attempts = [];
        private readonly HashSet<string> _rules = [];

        public Task<RemoteServerInfo?> InfoAsync(string address, CancellationToken ct) => Task.FromResult(address == "off" ? null : Server);
        public Task<JoinObstacle> ObstacleAsync(string address, RemoteServerInfo info, CancellationToken ct) => Task.FromResult(Obstacle);
        public ExpectedKey KnownKey(string address, RemoteServerInfo info) => new("known", "");
        public string? SavedPassword(string address) => Saved;
        public bool AcceptedRules(string address, string rules) => _rules.Contains(rules);
        public void AcceptRules(string address, string rules) => _rules.Add(rules);
        public Task SendRulesAsync(string address, string version, CancellationToken ct) { Did.Add($"rules {version}"); return Task.CompletedTask; }
        public Task<ServerFiles?> ToDownloadAsync(string address, RemoteServerInfo info, CancellationToken ct) => Task.FromResult(Files);
        public void AlwaysDownload(string address) => Did.Add("always");
        public async Task<JoinServerResult> JoinAsync(JoinAttempt attempt, Action<string> waiting, CancellationToken ct)
        {
            Attempts.Add(attempt);
            if (Door is not null) { waiting("You are number 4"); await Door(ct); }
            return Answers.Count > 0 ? Answers.Dequeue() : Ok;
        }
        public Task<string?> EnteredAsync(JoinAttempt attempt, JoinServerResult res, bool remember) { Did.Add($"in {attempt.Address}{(remember ? " remember" : "")}"); return Task.FromResult<string?>(null); }

        public static JoinServerResult Ok => new(true, "", "r", "", "", "Vice City");
        public static JoinServerResult No(string code, string message = "no") => new(false, message, "", "", "", "", Code: code);
    }

    private static async Task<EntryState> AskedAsync(InGameEntry entry, EntryAsk ask)
    {
        for (int i = 0; i < 500 && entry.State.Ask != ask; ++i) await Task.Delay(10);
        Assert.Equal(("ask", ask), (entry.State.Phase, entry.State.Ask));
        return entry.State;
    }

    [Fact]
    public async Task WithNothingToAsk_ItGoesStraightIn()
    {
        var steps = new Steps();
        var entry = new InGameEntry(steps);
        Assert.Equal(EntryEnd.Inside, await entry.RunAsync("a:1", "A"));
        Assert.Equal(("inside", "Vice City"), (entry.State.Phase, entry.State.Server));
        Assert.Equal(["in a:1"], steps.Did);
        Assert.False(entry.Busy);
        entry.Forget();
        Assert.Equal("", entry.State.Phase);
    }

    [Fact]
    public async Task EachQuestion_ComesAlone_AndInOrder()
    {
        var steps = new Steps { Server = Info(password: true, rules: "Be nice"), Obstacle = JoinObstacle.GamePortSilent, Files = new ServerFiles(7, 5_000_000) };
        var entry = new InGameEntry(steps);
        Task<EntryEnd> run = entry.RunAsync("a:1", "A");
        EntryState silent = await AskedAsync(entry, EntryAsk.Silent);
        entry.Answer(silent.Number, new EntryAnswer(true));
        EntryState rules = await AskedAsync(entry, EntryAsk.Rules);
        Assert.Equal("Be nice", rules.Text);
        entry.Answer(silent.Number, new EntryAnswer(false));  // late, and for another question
        entry.Answer(rules.Number, new EntryAnswer(true));
        EntryState password = await AskedAsync(entry, EntryAsk.Password);
        Assert.Empty(steps.Attempts);
        entry.Answer(password.Number, new EntryAnswer(true, Text: "open", Remember: true));
        EntryState files = await AskedAsync(entry, EntryAsk.Download);
        Assert.Equal((7, 5_000_000L), (files.Files, files.Bytes));
        entry.Answer(files.Number, new EntryAnswer(true, Always: true));
        Assert.Equal(EntryEnd.Inside, await run);
        Assert.Equal(["always", "in a:1 remember"], steps.Did);
        Assert.Equal("open", Assert.Single(steps.Attempts).Password);
    }

    [Fact]
    public async Task SayingNo_StopsIt_AndNothingIsSent()
    {
        var steps = new Steps { Files = new ServerFiles(1, 10) };
        var entry = new InGameEntry(steps);
        Task<EntryEnd> run = entry.RunAsync([("a:1", "A"), ("b:1", "B")]);
        entry.Answer((await AskedAsync(entry, EntryAsk.Download)).Number, new EntryAnswer(false));
        Assert.Equal(EntryEnd.Left, await run);
        Assert.Equal("", entry.State.Phase);
        Assert.Empty(steps.Attempts);
    }

    [Fact]
    public async Task AWrongPassword_IsAskedAgain_AndTheSavedOneIsTriedFirst()
    {
        var steps = new Steps { Server = Info(password: true), Saved = "old" };
        steps.Answers.Enqueue(Steps.No("wrong_password", "That is not it"));
        var entry = new InGameEntry(steps);
        Task<EntryEnd> run = entry.RunAsync("a:1", "A");
        EntryState asked = await AskedAsync(entry, EntryAsk.Password);
        Assert.Equal("That is not it", asked.Text);
        entry.Answer(asked.Number, new EntryAnswer(true, Text: "new"));
        Assert.Equal(EntryEnd.Inside, await run);
        Assert.Equal(["old", "new"], steps.Attempts.Select(a => a.Password));
    }

    [Fact]
    public async Task AnotherKey_OnlyGoesOn_WhenThePlayerSaysSo()
    {
        var steps = new Steps();
        steps.Answers.Enqueue(Steps.No(ScarlettServerClient.OtherKey, "Another key") with { ServerKeyHex = "new" });
        var entry = new InGameEntry(steps);
        Task<EntryEnd> run = entry.RunAsync("a:1", "A");
        entry.Answer((await AskedAsync(entry, EntryAsk.OtherKey)).Number, new EntryAnswer(true));
        Assert.Equal(EntryEnd.Inside, await run);
        Assert.Equal(["known", "new"], steps.Attempts.Select(a => a.Expected.Known));
    }

    [Fact]
    public async Task RulesThatTheServerAsksFor_AreReadOnce()
    {
        var steps = new Steps { Server = Info(rules: "Be nice") };
        steps.Answers.Enqueue(Steps.No("rules_required") with { RulesRequired = true, RulesVersion = "3", RulesText = "Be nice" });
        var entry = new InGameEntry(steps);
        Task<EntryEnd> run = entry.RunAsync("a:1", "A");
        entry.Answer((await AskedAsync(entry, EntryAsk.Rules)).Number, new EntryAnswer(true));
        Assert.Equal(EntryEnd.Inside, await run);
        Assert.Equal(["rules 3", "in a:1"], steps.Did);
        Assert.Equal([null, "3"], steps.Attempts.Select(a => a.RulesVersion));
    }

    [Fact]
    public async Task OfSeveral_TheFirstThatLetsIn()
    {
        var steps = new Steps();
        steps.Answers.Enqueue(Steps.No("server_full", "Full"));
        var entry = new InGameEntry(steps);
        Assert.Equal(EntryEnd.Inside, await entry.RunAsync([("off", "Off"), ("a:1", "A"), ("b:1", "B"), ("c:1", "C")]));
        Assert.Equal(["a:1", "b:1"], steps.Attempts.Select(a => a.Address));

        steps.Answers.Enqueue(Steps.No("banned", "You are banned"));
        Assert.Equal(EntryEnd.Failed, await entry.RunAsync("a:1", "A"));
        Assert.Equal(("failed", "You are banned"), (entry.State.Phase, entry.State.Text));
    }

    [Fact]
    public async Task InAQueue_ItSaysIt_AndThePlayerCanLeave()
    {
        var steps = new Steps { Door = ct => Task.Delay(Timeout.Infinite, ct) };
        var entry = new InGameEntry(steps);
        Task<EntryEnd> run = entry.RunAsync("a:1", "A");
        for (int i = 0; i < 500 && entry.State.Phase != "waiting"; ++i) await Task.Delay(10);
        Assert.Equal("You are number 4", entry.State.Text);
        Assert.Equal(EntryEnd.Failed, await entry.RunAsync("b:1", "B"));  // one at a time
        entry.Cancel();
        Assert.Equal(EntryEnd.Left, await run.WaitAsync(TimeSpan.FromSeconds(5)));
        Assert.Equal("", entry.State.Phase);
        Assert.Empty(steps.Did);
    }

    [Fact]
    public void QuickPlay_PrefersNearAndWithPeople_AndNeverWhatAsksForSomething()
    {
        ServerEndpoint S(string id, int players, int max = 32, bool password = false, bool list = false, int mods = 0) =>
            new() { Id = id, Address = $"{id}:27020", PlayersOnline = players, MaxPlayers = max, HasPassword = password, WhitelistEnabled = list, RequiredModsCount = mods };
        ServerEndpoint[] all = [S("far", 30), S("empty", 0), S("near", 4), S("busy", 20), S("full", 32), S("locked", 9, password: true), S("listed", 9, list: true), S("modded", 9, mods: 2), S("old", 9), S("here", 25), S("unasked", 9)];
        var probes = all.Where(s => s.Id != "unasked").ToDictionary(s => s.Id, s => new ServerProbeResult(s.Id, true, s.Id == "far" ? 240 : s.Id == "busy" ? 60 : 20, "", s.Id == "old" ? JoinObstacle.ServerTooOld : JoinObstacle.None));
        Assert.Equal(["busy", "near", "empty"], QuickPlay.Pick(all, probes, "http://here:27020").Select(s => s.Id));
    }

    [Fact]
    public void TheList_HasTheOnesThatWereWrittenByHand_AndHidesAddressesWhenAsked()
    {
        var config = new AppConfig { StreamerPrivacyMode = true };
        config.FavoriteServers.Add(new FavoriteServerEntry { ServerId = "a", Address = "1.2.3.4:27020", Name = "A" });
        config.RecentServers.Add(new RecentServerEntry { ServerId = "z", Address = "http://9.9.9.9:27020", Name = "Z", LastJoinedUtc = DateTimeOffset.FromUnixTimeSeconds(500) });
        ServerEndpoint[] known = [new() { Id = "a", Name = "A", Address = "1.2.3.4", ProviderKind = "scarlett-server" }, new() { Id = "m", Name = "M", Address = "relay", ProviderKind = "menyoo-relay" }];
        var extras = new Dictionary<string, ServerEndpoint>();
        List<ServerEndpoint> all = ServerRows.All(known, config, extras);
        Assert.Equal(["a", "z"], all.Select(s => s.Id));
        Assert.Same(all[1], ServerRows.All(known, config, extras)[1]);  // what the server answered stays in it
        ServerRow[] rows = [.. ServerRows.Of(all, config, new Dictionary<string, ServerProbeResult> { ["a"] = new("a", true, 12, "") })];
        Assert.Equal((true, 12, true, 0L), (rows[0].Up, rows[0].Ping, rows[0].Favorite, rows[0].Last));
        Assert.Equal((null, null, false, 500L), (rows[1].Up, rows[1].Ping, rows[1].Favorite, rows[1].Last));
        Assert.All(rows, r => Assert.DoesNotContain("9.9.9.9", r.Shown));
    }

    [Fact]
    public void WhatIsAlreadyHere_IsNotDownloadedAgain()
    {
        string cache = Path.Combine(Path.GetTempPath(), "scarlett-test-" + Guid.NewGuid().ToString("N"));
        string have = new('a', 64), want = new('b', 64), stream = new('c', 64);
        try
        {
            Directory.CreateDirectory(Path.Combine(cache, "aa"));
            File.WriteAllText(Path.Combine(cache, "aa", have), "x");
            string File_(string sha, int size, string kind = "client") => $$"""{"path":"p","kind":"{{kind}}","sha256":"{{sha}}","sizeBytes":{{size}}}""";
            string manifest = $$"""{"ok":true,"resources":[{"id":"r","assets":[{{File_(have, 10)}},{{File_(want.ToUpperInvariant(), 20)}}]},{"id":"s","assets":[{{File_(want, 20)}},{{File_(stream, 900, "stream")}},{{File_("..\\\\x", 5)}}]}]}""";
            Assert.Equal(new ServerFiles(1, 20), ServerFiles.MissingIn(cache, manifest));
            Assert.Equal(new ServerFiles(0, 0), ServerFiles.MissingIn(cache, """{"resources":[]}"""));
            Assert.Null(ServerFiles.MissingIn(cache, """{"resources":[{"id":"r"}]}"""));
            Assert.Null(ServerFiles.MissingIn(cache, "<html>"));
        }
        finally { Directory.Delete(cache, recursive: true); }
    }

    [Fact]
    public void Settings_AreTakenByTheirName_AndNothingStrangeGoesIn()
    {
        var config = new AppConfig();
        List<string> took = GameSettings.Apply(config, new Dictionary<string, string>
        {
            ["keyMenu"] = "F10", ["keyChat"] = "rm -rf", ["padChat"] = "l3_r3", ["padVoice"] = "touchpad", ["voiceVolume"] = "900", ["voiceRangeMeters"] = "x", ["voicePushToTalk"] = "false", ["fromAnotherVersion"] = "1", ["language"] = "xx", ["textSize"] = "400",
        });
        Assert.Equal(10, took.Count);  // the plugin does not have to send any of them again
        Assert.Equal(("F10", "Y", "l3_r3", 150, 35, false, "auto"), (config.Keybinds.KeyMenu, config.Keybinds.KeyChat, config.Keybinds.PadChat, config.VoiceVolume, config.VoiceRangeMeters, config.VoicePushToTalk, config.Language));

        Assert.Equal("touchpad", config.Keybinds.PadVoice);
        Assert.Equal(130, config.TextSize);

        var other = new AppConfig();
        GameSettings.Apply(other, GameSettings.Of(config, "es"));
        Assert.Equal(GameSettings.Of(config, "es"), GameSettings.Of(other, "es"));
        Assert.Equal("es", other.Language);
    }

    [Theory]
    [InlineData("A", true), InlineData("7", true), InlineData("F1", true), InlineData("F12", true), InlineData("NONE", true), InlineData("TILDE", true)]
    [InlineData("F13", false), InlineData("F0", false), InlineData("F01", false), InlineData("a", false), InlineData("", false), InlineData("Ñ", false)]
    public void Keys_AreTheOnesThatTheGameKnows(string name, bool known) => Assert.Equal(known, GameSettings.IsKey(name));

    [Fact]
    public void WhatWasChangedWithTheLauncherClosed_IsTakenOnce()
    {
        string mods = Directory.CreateTempSubdirectory("scarlett-test-").FullName;
        try
        {
            File.WriteAllText(Path.Combine(mods, GameSettings.FileName), "voiceVolume=40\nkeyShop=NONE\nbroken\n");
            var config = new AppConfig();
            Assert.True(GameSettings.TakeFile(config, mods));
            Assert.Equal((40, "NONE"), (config.VoiceVolume, config.Keybinds.KeyShop));
            Assert.False(GameSettings.TakeFile(config, mods));
        }
        finally { Directory.Delete(mods, recursive: true); }
    }

    [Theory]
    [InlineData("""{"do":"enter","address":" a:1 ","number":4,"values":null}""", "enter", "a:1")]
    [InlineData("""{"do":"state","seen":3}""", "state", "")]
    [InlineData("""{"do":""}""", null, "")]
    [InlineData("[1]", null, "")]
    [InlineData("hello", null, "")]
    public void AnOrder_IsReadOrLeft(string line, string? what, string address)
    {
        GameOrder? order = GameOrder.Parse(line);
        Assert.Equal(what, order?.Do);
        if (order is not null) { Assert.Equal(address, order.Address); Assert.NotNull(order.Values); }
    }

    [Fact]
    public async Task TheLine_AnswersEachOne_AndOutlivesWhoLeavesHalfway()
    {
        string name = "scarlett-test-" + Guid.NewGuid().ToString("N");
        using var line = new GameLine();
        line.Start(asked => Task.FromResult(asked == "boom" ? throw new IOException("x") : asked + "\nñ"), name);
        await using (var rude = new NamedPipeClientStream(".", name, PipeDirection.InOut, PipeOptions.Asynchronous))
        {
            await rude.ConnectAsync(5000);
            await rude.WriteAsync("half"u8.ToArray());
        }
        Assert.Equal("one ñ", await AskAsync(name, "one"));
        Assert.Equal("", await AskAsync(name, "boom"));
        string big = new('x', 200_000);
        Assert.Equal("", await AskAsync(name, big));
        Assert.Equal("two ñ", await AskAsync(name, "two"));
    }

    private static async Task<string> AskAsync(string name, string what)
    {
        await using var pipe = new NamedPipeClientStream(".", name, PipeDirection.InOut, PipeOptions.Asynchronous);
        await pipe.ConnectAsync(5000);
        try
        {
            await pipe.WriteAsync(Encoding.UTF8.GetBytes(what + "\n"));
            using var reader = new StreamReader(pipe, Encoding.UTF8);
            return await reader.ReadLineAsync().WaitAsync(TimeSpan.FromSeconds(8)) ?? "";
        }
        catch (IOException) { return ""; }
    }

    [Fact]
    public void WhatTheGameReads_IsWrittenInTheNamesThatThePageKnows()
    {
        string json = JsonSerializer.Serialize(new EntryState("ask", Ask: EntryAsk.OtherKey, Text: "¿Sí?"), ServerRows.Options);
        Assert.Contains("\"ask\":\"otherKey\"", json);
        Assert.Contains("¿Sí?", json);
    }
}
