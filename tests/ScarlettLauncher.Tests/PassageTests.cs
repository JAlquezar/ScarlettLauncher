using System.Net;
using System.Net.Http;
using System.Net.Sockets;
using ScarlettLauncher.Services;
using ScarlettLauncher.Services.Joining;
using ScarlettLauncher.Services.Meet;
using ScarlettLauncher.Services.Passage;
using Xunit;

namespace ScarlettLauncher.Tests;

/// <summary>Reaching a server by its port of the game alone, and with a code when it has none open.</summary>
[Collection("I18n")]
public sealed class PassageTests : IDisposable
{
    private readonly WayTools _before = Passages.Tools;
    public PassageTests() => I18n.Apply("en");
    public void Dispose() { Passages.CloseAll(); Passages.Tools = _before; }

    private static void HubOf(PassageServer server) => Passages.Tools = new(new HttpClient { Timeout = TimeSpan.FromSeconds(5) }, _ => Task.FromResult(server.HubUrl), []) { Inside = () => [IPAddress.Parse("192.168.7.7")] };

    /// <summary>The same example is in the tests of the hub and of the server.</summary>
    [Fact]
    public void TheCode_ComesFromTheKey_AndAMistakeIsNoticed()
    {
        string Key = new('7', 64);
        string code = InviteCode.Of(Key);
        Assert.Equal("K2YB-RHVP-ECR9", code);
        Assert.Equal(code, InviteCode.Clean(" k2yb rhvp ecr9 "));
        Assert.Equal(code, InviteCode.Clean("K2YBRHVPECR9"));
        Assert.Equal("", InviteCode.Clean("K2YB-RHVP-ECR8"));
        Assert.Equal("", InviteCode.Clean("K2BY-RHVP-ECR9"));
        Assert.Equal("", InviteCode.Of("7777"));
        Assert.Equal(InviteCode.Of(new string('a', 64)), InviteCode.Clean(InviteCode.Of(new string('a', 64)).Replace('0', 'o').Replace('1', 'l')));
        Assert.True(Passages.IsMistaken("K2YB-RHVP-ECR8"));
        Assert.False(Passages.IsMistaken("K2YB-RHVP-ECR9"));
        Assert.False(Passages.IsMistaken("my-old-server"));
        Assert.False(Passages.IsMistaken("192.168.1.4:27020"));
    }

    /// <summary>The same bytes are in PassageLinkTests.cs of the server.</summary>
    [Fact]
    public void AnExample_TheSameInTheServer()
    {
        byte[] key = [.. Enumerable.Range(0, 32).Select(i => (byte)i)], iv = [.. Enumerable.Range(50, 12).Select(i => (byte)i)];
        byte[]? sent = null;
        using var link = new PassageLink(0x01020304, new PassageKeys(key, iv, new byte[32], new byte[12]), false, d => sent = d.ToArray(), new(4, PassageStream.FirstWindow), () => 0);
        _ = link.Begin().WriteAsync("hola"u8.ToArray()).AsTask();
        Assert.Equal("f5535404040302010000000000000000c45aefc0c53c81e36d07ea865be9ff9009df7abc4b1c61348eba384bfbad8ed9675697", Convert.ToHexString(sent!).ToLowerInvariant());
    }

    [Fact]
    public async Task WithOnlyThePortOfTheGameOpen_TheServerIsReached()
    {
        using var server = new PassageServer();
        string address = $"127.0.0.1:{server.WrittenPort}";
        Assert.Null(await ScarlettServerClient.GetServerInfoAsync(address, default));

        PassageWay? way = await Passages.OpenAsync(address, null, default);
        Assert.NotNull(way);
        Assert.Equal(server.KeyHex, way.ServerKeyHex);
        Assert.Equal("Casa", (await ScarlettServerClient.GetServerInfoAsync(address, default))?.Name);
        // The game goes straight, and what it downloads goes by the launcher because the web port is closed.
        Assert.Equal(($"http://localhost:{way.Door.WebPort}", $"127.0.0.1:{server.Port}", false), Passages.ForTheGame(address, $"localhost:{server.Port}"));
        Assert.Equal(("127.0.0.1", server.Port), Passages.GameOf(address, server.Port));

        // Another server of this PC that also has that port beside it is not this one.
        Assert.Null(await Passages.OpenAsync($"localhost:{server.WrittenPort + 1}", null, default));
    }

    [Fact]
    public async Task WithACode_TheServerIsReached_AndTheGameGoesByTheSameDoor()
    {
        using var server = new PassageServer { Closed = true };
        HubOf(server);
        Assert.Null(await Passages.OpenAsync($"127.0.0.1:{server.WrittenPort}", null, default));

        Assert.Equal("Casa", (await ScarlettServerClient.GetServerInfoAsync(server.Code.ToLowerInvariant(), default))?.Name);
        PassageWay way = Passages.Of(server.Code)!;
        Assert.True(way is { IsGuided: true, IsOpen: true });
        (string url, string relay, bool away) = Passages.ForTheGame(server.Code, $"localhost:{server.Port}");
        Assert.Equal(($"http://localhost:{way.Door.WebPort}", $"127.0.0.1:{way.Door.GamePort}", true), (url, relay, away));

        using var game = new UdpClient(new IPEndPoint(IPAddress.Loopback, 0));
        game.Connect(IPEndPoint.Parse(relay));
        using var asking = new UdpClient(new IPEndPoint(IPAddress.Loopback, 0));
        asking.Connect(IPEndPoint.Parse(relay));
        using var patience = new CancellationTokenSource(5000);
        for (byte i = 0; i < 5; i++)
        {
            await game.SendAsync(new byte[] { 0x53, 0x32, 7, i });
            await asking.SendAsync(new byte[] { 0x53, 0x32, 1, i });
            // Each one hears its own, although the launcher asks by the same door while the game plays.
            Assert.Equal(new byte[] { 0x53, 0x32, 9, 0x53, 0x32, 7, i }, (await game.ReceiveAsync(patience.Token)).Buffer);
            Assert.Equal(new byte[] { 0x53, 0x32, 2, 0x53, 0x32, 1, i }, (await asking.ReceiveAsync(patience.Token)).Buffer);
        }
        Passages.Keep(server.Code);
        Assert.True(Passages.CarriesTheGame);
        Passages.Keep("");
        Assert.False(Passages.CarriesTheGame);
    }

    /// <summary>The plugin only speaks IPv4, so by IPv6 the launcher carries the game too. With a code it is found out alone, and an address is also good.</summary>
    [Fact]
    public async Task ByIpv6_TheGameIsCarried_WithACodeAndWithItsAddress()
    {
        if (!Socket.OSSupportsIPv6) return;
        using var server = new PassageServer(six: true) { Closed = true };
        HubOf(server);
        Passages.Tools = Passages.Tools with { Six = () => IPAddress.Parse("2a01:db8:1:2::4") };
        Assert.Equal("Casa", (await ScarlettServerClient.GetServerInfoAsync(server.Code, default))?.Name);
        PassageWay way = Passages.Of(server.Code)!;
        Assert.Equal(new IPEndPoint(IPAddress.IPv6Loopback, server.Port), way.Remote);
        Assert.Contains(server.Asked, a => a.StartsWith("/api/v1/meet/knock", StringComparison.Ordinal) && a.Contains("[2a01:db8:1:2::4]:", StringComparison.Ordinal));
        await PlayAsync(Passages.ForTheGame(server.Code, "").Relay);

        server.Closed = false;
        string address = $"[::1]:{server.WrittenPort}";
        Assert.NotNull(await Passages.OpenAsync(address, null, default));
        (string url, string relay, bool away) = Passages.ForTheGame(address, $"localhost:{server.Port}");
        Assert.True(away);
        Assert.StartsWith("http://localhost:", url);
        Assert.Equal("127.0.0.1", Passages.GameOf(address, server.Port).Host);
        await PlayAsync(relay);
        Passages.Keep(address);
        Assert.True(Passages.CarriesTheGame);
    }

    private static async Task PlayAsync(string relay)
    {
        using var game = new UdpClient(new IPEndPoint(IPAddress.Loopback, 0));
        game.Connect(IPEndPoint.Parse(relay));
        await game.SendAsync(new byte[] { 0x53, 0x32, 7, 42 });
        using var patience = new CancellationTokenSource(5000);
        Assert.Equal(new byte[] { 0x53, 0x32, 9, 0x53, 0x32, 7, 42 }, (await game.ReceiveAsync(patience.Token)).Buffer);
    }

    [Theory]
    [InlineData("[2a01:db8::5]:30000", "http://[2a01:db8::5]:30000")]
    [InlineData("[2a01:db8::5]", "http://[2a01:db8::5]:27020")]
    [InlineData("2a01:db8::5", "http://[2a01:db8::5]:27020")]
    [InlineData("203.0.113.5:30000", "http://203.0.113.5:30000")]
    [InlineData("play.example.com", "http://play.example.com:27020")]
    public void AnAddressOfIpv6_IsUnderstood(string written, string url) => Assert.Equal(url, ScarlettServerClient.NormalizeBaseUrl(written));

    /// <summary>The plugin keeps the address that it was told, so the door of this PC has to be the same one when the server comes back.</summary>
    [Fact]
    public async Task WhenTheServerComesBack_TheGameIsCarriedAgain_WithoutAskingForIt()
    {
        var server = new PassageServer { Closed = true };
        PassageServer now = server;
        HubOf(server);
        Passages.Tools = Passages.Tools with { Hub = _ => Task.FromResult(now.HubUrl) };
        PassageWay? way = await Passages.OpenAsync(server.Code, null, default);
        Assert.NotNull(way);
        Passages.Keep(server.Code);
        using var game = new UdpClient(new IPEndPoint(IPAddress.Loopback, 0));
        game.Connect(IPAddress.Loopback, way.Door.GamePort);
        server.Dispose();
        for (int i = 0; i < 300 && way.IsOpen; i++) await Task.Delay(10);
        Assert.False(way.IsOpen);

        using var again = new PassageServer(server.Seed) { Closed = true }; // and its router gave it another port
        now = again;
        // Nobody asks the launcher for anything: only the game goes on speaking to the same door.
        bool heard = false;
        for (int i = 0; i < 60 && !heard; i++)
        {
            await game.SendAsync(new byte[] { 0x53, 0x32, 7, 1 });
            using var patience = new CancellationTokenSource(250);
            try { heard = (await game.ReceiveAsync(patience.Token)).Buffer.Length > 0; } catch (OperationCanceledException) { }
        }
        Assert.True(heard);
        Assert.Same(way, Passages.Of(server.Code));
    }

    [Fact]
    public async Task WhatStopsACode_IsSaidInWords()
    {
        using var server = new PassageServer { Closed = true, HubSays = (404, """{"ok":false,"error":"not_waiting"}""") };
        HubOf(server);
        Assert.Null(await Passages.OpenAsync(server.Code, null, default));
        Assert.Equal(I18n.T("str.invite.not_waiting"), Passages.Explain(server.Code));
        Assert.Null(await ScarlettServerClient.GetServerInfoAsync(server.Code, default));

        Passages.Tools = Passages.Tools with { Hub = _ => Task.FromResult("") };
        Passages.Close(server.Code);
        Assert.Null(await Passages.OpenAsync(server.Code, null, default));
        Assert.Equal(I18n.T("str.invite.no_hub"), Passages.Explain(server.Code));
    }

    /// <summary>A hub that puts another server in the place of the one that was asked for gets nobody into it.</summary>
    [Fact]
    public async Task TheHub_CannotSendAPlayerToAnotherServer()
    {
        using var server = new PassageServer();
        string wanted = new('a', 64);
        HubOf(server);
        Assert.Null(await Passages.OpenAsync(InviteCode.Of(wanted), null, default));
        Assert.Equal(0, server.Links);

        server.HubSays = (200, $$"""{"ok":true,"serverKeyHex":"{{wanted}}","name":"Casa","addresses":["127.0.0.1:{{server.Port}}"]}""");
        Passages.Close(InviteCode.Of(wanted));
        using var patience = new CancellationTokenSource(2500);
        await Assert.ThrowsAnyAsync<OperationCanceledException>(() => Passages.OpenAsync(InviteCode.Of(wanted), null, patience.Token));
        Assert.False(Passages.Of(InviteCode.Of(wanted))!.IsOpen);
    }

    [Theory]
    [InlineData("scarlett://join/K2YB-RHVP-ECR9")]
    [InlineData("scarlett://join?server=K2YB-RHVP-ECR9")]
    public void ALink_MayCarryACode(string link)
    {
        Assert.True(DeepLinkService.TryParseConnectUri(link, out DeepLinkConnectTarget? target));
        Assert.Equal("K2YB-RHVP-ECR9", target!.ServerAddress);
    }
}
