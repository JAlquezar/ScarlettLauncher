using System.IO;
using System.Windows.Media;
using System.Windows.Media.Imaging;
using ScarlettLauncher.Services;
using ScarlettLauncher.Services.Joining;
using Xunit;

namespace ScarlettLauncher.Tests;

/// <summary>The page of servers: which one is shown big, what is said of each one, and the photograph that stands for it.</summary>
public sealed class ServerPageTests
{
    private static ServerEndpoint Server(string id, int people = 0, int room = 32, string kind = "scarlett-server", bool password = false, bool list = false) => new()
    {
        Id = id, Name = $"Server {id}", ProviderKind = kind, Address = $"{id}.example.net:27020", PlayersOnline = people, MaxPlayers = room, HasPassword = password, WhitelistEnabled = list,
    };

    private static Dictionary<string, ServerProbeResult> Answers(params (string Id, bool Up)[] all) =>
        all.ToDictionary(a => a.Id, a => new ServerProbeResult(a.Id, a.Up, a.Up ? 20 : null, ""), StringComparer.OrdinalIgnoreCase);

    private static ServerFace Face(ServerEndpoint server, ServerProbeResult? probe = null, bool here = false, bool knows = false) => ServerFace.Of(server, probe, here, knows);

    // ---- the photograph behind it

    [Fact]
    public void ServersThatAreSeenTogether_HaveDifferentPhotographs_WhileThereAreEnough()
    {
        string[] ids = ["883a9f5ee032", "9e5f42b140ef", "a1", "b2", "c3", "d4", "e5", "f6"];
        var places = new ServerPlaces(8);
        places.Settle(ids);
        Assert.Equal(8, ids.Select(places.Of).Distinct().Count());
        Assert.All(ids, id => Assert.InRange(places.Of(id), 0, 7));
        Assert.InRange(places.Of("one more"), 0, 7);

        var otherDay = new ServerPlaces(8);
        otherDay.Settle(ids.Reverse());  // the hub gives them in another order
        Assert.Equal(ids.Select(places.Of), ids.Select(otherDay.Of));
        Assert.Equal(places.Of("A1"), places.Of("a1"));
    }

    [Fact]
    public void EveryPhotograph_IsInTheProgram_AndIsNamedInTheNotices()
    {
        string root = LauncherCoreTests.LocateRepoRoot(), notices = File.ReadAllText(Path.Combine(root, "NOTICE.md"));
        string[] files = [.. Directory.GetFiles(Path.Combine(root, "assets", "places")).Select(f => Path.GetFileNameWithoutExtension(f)).Order()];
        Assert.Equal(files, ScarlettLauncher.Views.PlacePhotos.Names.Order());
        Assert.All(files, f => Assert.Contains($"places/{f}.jpg", notices));
    }

    [Theory, InlineData(1200, 600, true), InlineData(4000, 1000, true), InlineData(468, 60, false), InlineData(1920, 200, false)]
    public void ThePictureOfAServer_FillsThePage_OnlyIfItIsBigEnough(int width, int height, bool fills)
    {
        var encoder = new PngBitmapEncoder();
        encoder.Frames.Add(BitmapFrame.Create(BitmapSource.Create(width, height, 96, 96, PixelFormats.Gray8, null, new byte[width * height], width)));
        using var file = new MemoryStream();
        encoder.Save(file);

        ServerPicture picture = ServerPicture.Of(file.ToArray());
        Assert.Equal(fills, picture.FillsThePage);
        Assert.Equal(240, ((BitmapSource)picture.Small).PixelWidth);
        Assert.Equal(Math.Min(width, 1920), ((BitmapSource)picture.Whole()).PixelWidth);
        Assert.True(picture.Small.IsFrozen && picture.Whole().IsFrozen);
    }

    [Theory]
    [InlineData("Costa Rol", 560, 72)]
    [InlineData("Costa Rol", 330, 72)]
    [InlineData("Scarlett Server Official", 400, 42)]
    [InlineData("Free Host https://scarlett-panel.jalquezar.com/", 820, 36)]
    [InlineData("Free Host https://scarlett-panel.jalquezar.com/", 330, 24)]
    [InlineData("", 330, 72)]
    public void TheName_IsAsBigAsFitsInTwoLines(string name, double width, double size) => Assert.Equal(size, ServerFace.TitleSize(name, width));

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
