using ScarlettLauncher.Services;
using ScarlettLauncher.Services.Joining;
using Xunit;

namespace ScarlettLauncher.Tests;

/// <summary>The page of servers: which one is shown big, what is said of each one, and the city that stands for it.</summary>
public sealed class ServerPageTests
{
    private static ServerEndpoint Server(string id, int people = 0, int room = 32, string kind = "scarlett-server", bool password = false, bool list = false) => new()
    {
        Id = id, Name = $"Server {id}", ProviderKind = kind, Address = $"{id}.example.net:27020", PlayersOnline = people, MaxPlayers = room, HasPassword = password, WhitelistEnabled = list,
    };

    private static Dictionary<string, ServerProbeResult> Answers(params (string Id, bool Up)[] all) =>
        all.ToDictionary(a => a.Id, a => new ServerProbeResult(a.Id, a.Up, a.Up ? 20 : null, ""), StringComparer.OrdinalIgnoreCase);

    private static ServerFace Face(ServerEndpoint server, ServerProbeResult? probe = null, bool here = false, bool knows = false) => ServerFace.Of(server, probe, here, knows);

    // ---- the city

    [Fact]
    public void TheCityOfAServer_IsAlwaysTheSame()
    {
        CityPlan one = CityPlan.Of("883a9f5ee032", 1010, 306, 64, stage: true), again = CityPlan.Of("883a9f5ee032", 1010, 306, 64, stage: true);
        Assert.Equal(one.Near, again.Near);
        Assert.Equal(one.Windows, again.Windows);
        Assert.NotEqual(one.Near, CityPlan.Of("9e5f42b140ef", 1010, 306, 64, stage: true).Near);
    }

    [Theory, InlineData(8), InlineData(64), InlineData(128), InlineData(200), InlineData(256)]
    public void InTheBigCity_EachPersonIsOneLight(int room)
    {
        foreach (string id in new[] { "a1", "b2", "c3", "883a9f5ee032", "9e5f42b140ef", "scarlett" })
        foreach (double width in new[] { 764.0, 1010, 1500 })
        {
            CityPlan plan = CityPlan.Of(id, width, 306, room, stage: true);
            Assert.True(plan.OneEach, $"{id} at {width}: {plan.Windows.Count} windows for {room}");
            Assert.Equal([0, 1, room / 2, room, room], new[] { 0, 1, room / 2, room, room + 5 }.Select(plan.Lit).Select(l => Math.Min(l, room)));
        }
    }

    [Fact]
    public void ASmallCity_OfABigServer_SaysHowFullItIs()
    {
        CityPlan plan = CityPlan.Of("a1", 310, 104, 5000, stage: false);
        Assert.False(plan.OneEach);
        Assert.Equal(0, plan.Lit(0));
        Assert.Equal(1, plan.Lit(1));
        Assert.InRange(plan.Lit(2500), plan.Windows.Count * 0.45, plan.Windows.Count * 0.55);
        Assert.Equal(plan.Windows.Count, plan.Lit(9000));
    }

    [Theory, InlineData(310, 104, false), InlineData(1010, 306, true), InlineData(1, 1, true), InlineData(4000, 306, true)]
    public void EveryLight_IsInsideTheDrawing_AndOverTheWater(double width, double height, bool stage)
    {
        foreach (int room in new[] { 0, 1, 32, 2000 })
        {
            CityPlan plan = CityPlan.Of("x", width, height, room, stage);
            Assert.InRange(plan.Sky, 0, CityPlan.Skies - 1);
            Assert.All(plan.Windows, w => Assert.True(w.X >= 0 && w.Y >= 0 && w.Y + w.Height < plan.Horizon));
            Assert.InRange(plan.Lit(3), 0, plan.Windows.Count);
        }
    }

    // ---- which one is big

    [Fact]
    public void TheBigOne_IsWhereThePlayerIs_OrWherePlayedLast_OrWhereThereArePeople()
    {
        ServerEndpoint relay = Server("relay", kind: "menyoo-relay"), quiet = Server("quiet"), busy = Server("busy", 20), locked = Server("locked", 30, password: true);
        ServerEndpoint[] all = [relay, quiet, busy, locked];
        var config = new AppConfig();
        var none = Answers();
        Assert.Same(busy, ServerPicks.First(all, config, none, ""));
        Assert.Null(ServerPicks.First([relay], config, none, ""));
        Assert.Same(quiet, ServerPicks.First(all, config, Answers(("busy", false)), ""));

        config.RecentServers.Add(new RecentServerEntry { ServerId = "quiet", Address = quiet.Address, LastJoinedUtc = DateTimeOffset.UtcNow.AddHours(-1) });
        config.RecentServers.Add(new RecentServerEntry { ServerId = "locked", Address = locked.Address, LastJoinedUtc = DateTimeOffset.UtcNow });
        Assert.Same(locked, ServerPicks.First(all, config, none, ""));
        Assert.Same(quiet, ServerPicks.First(all, config, Answers(("locked", false)), ""));
        Assert.Same(busy, ServerPicks.First(all, config, none, busy.Address));
    }

    [Fact]
    public void TheBigOne_DoesNotChangeByItself_UnderTheHandOfThePlayer()
    {
        var config = new AppConfig();
        ServerEndpoint mine = Server("mine", 1), now = Server("mine", 2), full = Server("full", 31);
        Assert.Same(now, ServerPicks.Stay(mine, chosen: false, [full, now], config, Answers(), ""));  // the list came again, with more people in another one
        Assert.Same(now, ServerPicks.Stay(mine, chosen: true, [full, now], config, Answers(("mine", false)), ""));
        Assert.Same(full, ServerPicks.Stay(mine, chosen: false, [full, now], config, Answers(("mine", false)), ""));
        Assert.Same(full, ServerPicks.Stay(mine, chosen: true, [full], config, Answers(), ""));
        Assert.Null(ServerPicks.Stay(mine, chosen: true, [], config, Answers(), ""));
    }

    [Fact]
    public void RelaysGoAfterTheServers_AndAreNotCounted()
    {
        ServerEndpoint relay = Server("relay", 9, kind: "menyoo-relay"), a = Server("a", 3), b = Server("b", 4), lan = Server("lan", 1, kind: "scarlett-lan");
        Assert.Equal([a, lan, b, relay], ServerPicks.RelaysLast([relay, a, lan, b]));
        Assert.Equal((2, 4), ServerPicks.Crowd([relay, a, b, lan], Answers(("b", false))));
    }

    [Fact]
    public void TheRelayOfMenyoo_IsNotAServerOfThePage_UnlessThePlayerSavedIt()
    {
        ServerEndpoint saved = Server("mine", kind: "menyoo-relay"), a = Server("a");
        IReadOnlyList<ServerEndpoint> all = OnlineDirectory.Merge(OnlineDirectory.Merge([a], OnlineDirectory.BuiltInServers(), ofThePlayer: false), [saved]);
        Assert.Equal(3, all.Count);
        Assert.Equal([a, saved], ServerPicks.OfThePage(all));
    }

    [Fact]
    public async Task AskingAgain_LeavesTheQuestionBefore_AlsoWhenItEndedLongAgo()
    {
        var ask = new LastOnly();
        CancellationToken first = ask.Next(TimeSpan.FromMinutes(1)), second = ask.Next(TimeSpan.FromMilliseconds(1));
        Assert.True(first.IsCancellationRequested);
        await Assert.ThrowsAnyAsync<OperationCanceledException>(() => Task.Delay(TimeSpan.FromSeconds(30), second));
        CancellationToken third = ask.Next(TimeSpan.FromMinutes(1));  // a card that is not asked anything, and then another one
        Assert.False(third.IsCancellationRequested);
        Assert.False(ask.Next(TimeSpan.FromMinutes(1)).IsCancellationRequested);
        Assert.True(third.IsCancellationRequested);
    }

    [Fact]
    public void AServerOfTheHouse_IsAskedAsAnyOtherOfScarlett() => Assert.Equal("scarlett-server", OnlineDirectory.GetProvider("scarlett-lan").Kind);

    // ---- what is said of each one

    [Fact]
    public void TheNote_IsTheOneThingThatMatters()
    {
        var up = new ServerProbeResult("a", true, 42, "");
        ServerEndpoint locked = Server("a", 32, password: true, list: true);
        Assert.Equal(I18n.T("str.servers.here"), Face(locked, up, here: true).Note);
        Assert.Equal(I18n.T("str.servers.silent"), Face(locked, new ServerProbeResult("a", false, null, "")).Note);
        Assert.Equal(JoinCheck.Short(JoinObstacle.GamePortSilent), Face(locked, up with { Obstacle = JoinObstacle.GamePortSilent }).Note);
        Assert.Equal(I18n.T("str.servers.full"), Face(locked, up).Note);
        locked.PlayersOnline = 4;
        Assert.Equal(I18n.T("str.servers.password"), Face(locked, up).Note);
        Assert.Equal(I18n.T("str.servers.password_known"), Face(locked, up, knows: true).Note);
        Assert.Equal(I18n.T("str.servers.by_list"), Face(Server("a", list: true), up).Note);
        Assert.Equal("", Face(Server("a"), up).Note);
        ServerEndpoint old = Server("a");
        old.ProtocolVersion = 0;
        Assert.Equal(I18n.T("str.online.outdated_badge"), Face(old, up).Note);
    }

    [Fact]
    public void AServerThatDoesNotAnswer_IsDark_AndSaysNoPeople()
    {
        ServerFace dark = Face(Server("a", 12), new ServerProbeResult("a", false, null, ""));
        Assert.True(dark.Dark);
        Assert.Equal(("", ""), (dark.People, dark.Ping));
        ServerFace up = Face(Server("a", 12), new ServerProbeResult("a", true, 42, ""));
        Assert.Equal(("12/32", "42 ms", false), (up.People, up.Ping, up.Dark));
        Assert.False(Face(Server("a", 12)).Dark);  // nobody has asked it
    }

    [Fact]
    public void TheWords_AreInOneLine_AndThePlaceIsNotACode()
    {
        ServerEndpoint server = Server("a");
        (server.Motd, server.LiveHostName, server.Region) = ("  Hello\r\n\r\n  there ", "Its name today", "EU");
        ServerFace face = Face(server);
        Assert.Equal(("Hello there", "Its name today", I18n.T("str.servers.region_eu")), (face.About, face.Name, face.Place));
        server.Region = "Private / Custom";
        Assert.Equal("", Face(server).Place);
        server.Region = "Brazil";
        Assert.Equal("Brazil", Face(server).Place);
    }
}
