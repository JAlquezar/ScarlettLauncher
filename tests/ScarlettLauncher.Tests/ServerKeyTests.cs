using System.IO;
using System.Text;
using System.Text.Json;
using ScarlettLauncher.Services;
using ScarlettLauncher.Services.Security;
using Xunit;

namespace ScarlettLauncher.Tests;

/// <summary>Which server the player joins: what is signed, what is known from before and what the game is told.</summary>
[Collection("I18n")]
public sealed class ServerKeyTests : IDisposable
{
    private static readonly string A = new('a', 64), B = new('b', 64);
    private readonly string _dir = Directory.CreateTempSubdirectory("scarlett-key-").FullName;
    private static readonly UserProfile Player = new() { PlayerId = "p-1", Nickname = "Tester" };

    public ServerKeyTests() => I18n.Apply("en");
    public void Dispose() => Directory.Delete(_dir, recursive: true);

    private static FakeServer Server(string? key, List<string> bodies) => new(path => path == "/api/join/challenge"
        ? (200, key is null ? """{"ok":true,"challenge":"abc","protocolVersion":8}""" : $$"""{"ok":true,"challenge":"abc","protocolVersion":8,"serverKeyHex":"{{key}}"}""")
        : (200, """{"ok":true,"message":"OK","relayAddress":"127.0.0.1:1","roomCode":"","motd":"","serverName":"T","sessionToken":"t"}"""), bodies);

    private Task<JoinServerResult> JoinAsync(FakeServer srv, ExpectedKey? expected = null) =>
        ScarlettServerClient.JoinServerAsync(srv.Address, Player, "pass", [], default, identityKeyPath: Path.Combine(_dir, "identity.json"), expected: expected);

    /// <summary>A server v2.20.0 says no key, and waits for the text of then. The words are the same as in ServerKeyTests of the server.</summary>
    [Theory]
    [InlineData(true)]
    [InlineData(false)]
    public async Task TheJoin_NamesTheServer_AndWithOneFromBeforeItIsAsBefore(bool saysItsKey)
    {
        var bodies = new List<string>();
        await using FakeServer srv = Server(saysItsKey ? A.ToUpperInvariant() : null, bodies);
        JoinServerResult res = await JoinAsync(srv, new ExpectedKey("", ""));
        Assert.True(res.Ok);
        Assert.Equal(saysItsKey ? A : "", res.ServerKeyHex);

        using JsonDocument doc = JsonDocument.Parse(Assert.Single(bodies));
        string Get(string name) => doc.RootElement.GetProperty(name).GetString()!;
        string who = $"p-1\n{Get("publicKeyHex")}\n{Get("sessionPublicKeyHex")}\nabc";
        Assert.Equal(res.ServerKeyHex, Get("serverKeyHex"));
        byte[] text = Encoding.UTF8.GetBytes(saysItsKey ? $"scarlett-join-v2\n{who}\n{A}" : $"scarlett-join-v1\n{who}");
        Assert.True(ScarlettEd25519.Verify(Convert.FromHexString(Get("publicKeyHex")), text, Convert.FromHexString(Get("identitySignatureHex"))));
    }

    [Theory]
    [InlineData("", "", "A", true)]      // nobody knew it
    [InlineData("", "", "", true)]
    [InlineData("A", "", "A", true)]
    [InlineData("A", "B", "A", true)]    // the player already said yes to this one
    [InlineData("A", "", "B", false)]
    [InlineData("A", "", "", false)]     // it said it before
    [InlineData("", "A", "A", true)]
    [InlineData("", "A", "B", false)]
    [InlineData("", "A", "", true)]      // the game knows a server v2.20.0 that never said it here
    public void WhatIsKnown_Decides(string known, string pinned, string said, bool fits) => Assert.Equal(fits, new ExpectedKey(known, pinned).Fits(said));

    [Theory]
    [InlineData(true, "str.join.key_changed")]
    [InlineData(false, "str.join.key_missing")]
    public async Task AnotherServerInItsPlace_ReceivesNothing_UntilThePlayerSaysYes(bool saysItsKey, string text)
    {
        var bodies = new List<string>();
        await using FakeServer srv = Server(saysItsKey ? B : null, bodies);
        JoinServerResult res = await JoinAsync(srv, new ExpectedKey(A, ""));
        Assert.Equal((false, ScarlettServerClient.OtherKey, I18n.T(text)), (res.Ok, res.Code, res.Message));
        Assert.Empty(bodies);
        Assert.True((await JoinAsync(srv, new ExpectedKey(res.ServerKeyHex, ""))).Ok);
    }

    [Fact]
    public void TheKey_IsRememberedByAddress_AndTheListsOfTheDirectoryAndTheGameCountToo()
    {
        var cfg = new AppConfig();
        ExpectedKey Of(string address, string? directory = null) => ServerKeys.Expected(cfg, address, directory, _dir, "1.2.3.4:27019");
        Assert.Equal(new ExpectedKey("", ""), Of("1.2.3.4:27020"));
        File.WriteAllText(Path.Combine(_dir, "scarlett_known_servers.json"), $$"""{ "1.2.3.4:27019": "{{B}}" }""");
        Assert.Equal(new ExpectedKey(A, B), Of("1.2.3.4:27020", A));

        ServerKeys.Remember(cfg, "1.2.3.4", B);
        ServerKeys.Remember(cfg, "1.2.3.4", "");  // a server from before does not erase it
        Assert.Equal(B, Of("HTTP://1.2.3.4:27020/", A).Known);
        Assert.Equal("", Of("1.2.3.4:27030").Known);
        File.WriteAllText(Path.Combine(_dir, "scarlett_known_servers.json"), "{ torn");
        Assert.Equal("", Of("1.2.3.4:27020").Pinned);
    }

    [Fact]
    public async Task TheDirectoryGivesIt_AndTheGameIsTold()
    {
        await using var hub = new FakeServer(_ => (200, $$"""{"servers":[{"id":"a","name":"A","host":"1.2.3.4","infoPort":27020,"gameKeyHex":"{{A}}"},{"id":"b","name":"B","host":"1.2.3.5","infoPort":27020}]}"""), []);
        IReadOnlyList<ServerEndpoint> list = await ScarlettServerClient.FetchMasterDirectoryAsync(hub.Address, default);
        Assert.Equal([A, ""], list.Select(s => s.ServerKeyHex));

        var profile = new RunnerProfile { Id = "larp-test", Subfolder = "Larp", LaunchKind = "larp" };
        string path = ScarlettNetBridge.WriteSessionFile(profile, new AppConfig { RunnerDir = _dir },
            new ScarlettSessionFile("http://x", "S", "t", "p", "N", "1.2.3.4:27019", "", "native-udp", DateTimeOffset.UtcNow, ServerKeyHex: A));
        using JsonDocument doc = JsonDocument.Parse(File.ReadAllText(path));
        Assert.Equal(A, doc.RootElement.GetProperty("serverKeyHex").GetString());  // the same name as in ScarlettNet.cpp
    }
}
