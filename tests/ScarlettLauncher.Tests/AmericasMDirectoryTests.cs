using System.Net;
using System.Net.Http;
using System.Text;
using ScarlettLauncher.Services;
using Xunit;

namespace ScarlettLauncher.Tests;

public sealed class AmericasMDirectoryTests
{
    private static string Id(int n) => $"cta:{n:x32}";
    private static IReadOnlyList<ServerEndpoint>? Parse(string json) => AmericasMDirectory.Parse(Encoding.UTF8.GetBytes(json));

    private sealed class FakeHandler(Func<HttpRequestMessage, HttpResponseMessage> responder) : HttpMessageHandler
    {
        public List<string> Urls { get; } = new();

        protected override Task<HttpResponseMessage> SendAsync(HttpRequestMessage request, CancellationToken cancellationToken)
        {
            Urls.Add(request.RequestUri!.ToString());
            return Task.FromResult(responder(request));
        }
    }

    [Fact]
    public void List_IsReadWithTheFullestFirst()
    {
        IReadOnlyList<ServerEndpoint> servers = Parse($$"""
            [
              { "server_id": "{{Id(1)}}", "name": "Empty", "players": 0, "max_players": 64, "tags": ["rp"] },
              { "server_id": "{{Id(2)}}", "name": "Busy", "description": "Serious RP", "players": 6, "max_players": 128, "tags": ["rp", 7, "", "eu"], "whitelisted": true }
            ]
            """)!;

        Assert.Equal(["Busy", "Empty"], servers.Select(s => s.Name));
        Assert.Equal(Id(2), servers[0].Id);
        Assert.Equal("Serious RP", servers[0].Description);
        Assert.Equal((6, 128, true), (servers[0].PlayersOnline, servers[0].MaxPlayers, servers[0].WhitelistEnabled));
        Assert.Equal(["rp", "eu"], servers[0].Tags);
        Assert.Empty(servers[0].Address);
    }

    [Fact]
    public void List_SkipsBrokenEntriesAndRejectsWhatIsNotAList()
    {
        IReadOnlyList<ServerEndpoint> servers = Parse($$"""
            [
              null, "text", {}, { "server_id": "cta:../../x", "name": "Path" }, { "server_id": "{{Id(1)}}" },
              { "server_id": "{{Id(2)}}", "name": " \u202e\n" },
              { "server_id": "{{Id(3)}}", "name": "Kept", "players": -4, "max_players": "64", "tags": "rp", "description": 7, "whitelisted": "yes" },
              { "server_id": "{{Id(3)}}", "name": "Again" }, { "server_id": "{{Id(4)}}", "name": "\ud800" }
            ]
            """)!;

        ServerEndpoint kept = Assert.Single(servers);
        Assert.Equal("Kept", kept.Name);
        Assert.Equal((0, 0, false, ""), (kept.PlayersOnline, kept.MaxPlayers, kept.WhitelistEnabled, kept.Description));
        Assert.Empty(kept.Tags);
        foreach (string answer in new[] { "", "{\"error\":1}", "<html>" })
            Assert.Null(Parse(answer));
    }

    [Theory]
    [InlineData("a\0b\r\n\t c\u202ed\u200b ", 80, "a b cd")]
    [InlineData("🌴🌴🌴🌴", 3, "🌴🌴🌴…")]
    [InlineData("🌴🌴🌴", 3, "🌴🌴🌴")]
    [InlineData("ab cd", 3, "ab…")]
    public void Texts_AreOneShortPlainLine(string text, int most, string expected) =>
        Assert.Equal(expected, AmericasMDirectory.CleanText(text, most));

    [Fact]
    public void Link_TakesOnlyAWholeId()
    {
        Assert.Equal($"americasm://connect/{Id(10)}", AmericasMDirectory.BuildLink(Id(10)));
        foreach (string? bad in new[] { null, "", "cta:1", Id(10).ToUpperInvariant(), Id(1) + " ", Id(1) + "\n", Id(1) + "&x=1", Id(1) + "\" --x" })
            Assert.Null(AmericasMDirectory.BuildLink(bad));
    }

    [Theory]
    [InlineData("\"C:\\A b\\AmericasM.exe\" --connect-uri \"%1\"", "C:\\A b\\AmericasM.exe")]
    [InlineData("C:\\AmericasM.exe %1", "C:\\AmericasM.exe")]
    [InlineData("\"\" %1", null)]
    [InlineData("  ", null)]
    [InlineData(null, null)]
    public void Program_IsTakenFromTheCommandOfWindows(string? command, string? expected) =>
        Assert.Equal(expected, AmericasMDirectory.ProgramOf(command));

    [Fact]
    public async Task Fetch_TellsAnUnreachableListFromABadAnswer()
    {
        async Task<AmericasMList> Get(Func<HttpRequestMessage, HttpResponseMessage> responder)
        {
            using var http = new HttpClient(new FakeHandler(responder)) { MaxResponseContentBufferSize = 1024 };
            return await AmericasMDirectory.FetchAsync(CancellationToken.None, http);
        }
        HttpResponseMessage Answer(string body, HttpStatusCode code = HttpStatusCode.OK) => new(code) { Content = new StringContent(body) };

        Assert.Equal(AmericasMListState.Offline, (await Get(_ => throw new HttpRequestException("no network"))).State);
        Assert.Equal(AmericasMListState.Offline, (await Get(_ => throw new TaskCanceledException("timeout"))).State);
        Assert.Equal(AmericasMListState.BadAnswer, (await Get(_ => Answer("[]", HttpStatusCode.Found))).State);
        Assert.Equal(AmericasMListState.BadAnswer, (await Get(_ => Answer("<html>"))).State);
        Assert.Equal(AmericasMListState.BadAnswer, (await Get(_ => Answer(new string(' ', 2000) + "[]"))).State);
        Assert.Equal(AmericasMListState.Ok, (await Get(_ => Answer("[]"))).State);
    }

    [Fact]
    public async Task Provider_IsItsOwnAndNeverProbes()
    {
        IServerProvider provider = OnlineDirectory.GetProvider(AmericasMProvider.KindName);
        Assert.IsType<AmericasMProvider>(provider);

        // An address that would fail loudly if anything tried to reach it with another protocol.
        var server = new ServerEndpoint { Id = Id(1), ProviderKind = AmericasMProvider.KindName, Address = "not an address" };
        ServerProbeResult probe = await OnlineDirectory.ProbeAsync(server, CancellationToken.None);
        Assert.False(probe.Reachable);
        Assert.Null(probe.LatencyMs);
        Assert.DoesNotContain(OnlineDirectory.LoadLocalOrBuiltIn(), s => s.ProviderKind == AmericasMProvider.KindName);
    }
}
