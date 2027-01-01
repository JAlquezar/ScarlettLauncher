using System.Buffers.Binary;
using System.IO;
using System.Net;
using System.Net.Sockets;
using System.Text.RegularExpressions;
using ScarlettLauncher.Services;
using ScarlettLauncher.Services.Joining;
using Xunit;

namespace ScarlettLauncher.Tests;

/// <summary>What the player is told before entering a server, in the list, and when they are out of it.</summary>
[Collection("I18n")]
public sealed class JoinCheckTests
{
    public JoinCheckTests() => I18n.Apply("en");

    /// <summary>The first step of SNET2, as Snet2ServerTransport.Handshake.cs does it: silence for whoever shares no version.</summary>
    private sealed class FakeGamePort : IAsyncDisposable
    {
        private readonly UdpClient _udp = new(new IPEndPoint(IPAddress.Loopback, 0));
        private readonly Task _loop;
        public int Asked;
        public int Port => ((IPEndPoint)_udp.Client.LocalEndPoint!).Port;

        public FakeGamePort(int oldest, int newest, int lose = 0) => _loop = Task.Run(async () =>
        {
            while (true)
            {
                UdpReceiveResult r;
                try { r = await _udp.ReceiveAsync(); }
                catch (Exception ex) when (ex is ObjectDisposedException or SocketException) { return; }
                byte[] d = r.Buffer;
                if (Interlocked.Increment(ref Asked) <= lose || d.Length < 25 || d[0] != 'S' || d[1] != '2' || d[2] != 1 || d.Length < 25 + d[24]) continue;
                int from = BinaryPrimitives.ReadUInt16LittleEndian(d.AsSpan(4)), to = BinaryPrimitives.ReadUInt16LittleEndian(d.AsSpan(6));
                if (to < oldest || from > newest) continue;
                byte[] a = new byte[54];
                (a[0], a[1], a[2]) = ((byte)'S', (byte)'2', 2);
                BinaryPrimitives.WriteUInt16LittleEndian(a.AsSpan(4), (ushort)Math.Min(to, newest));
                d.AsSpan(8, 16).CopyTo(a.AsSpan(6));
                await _udp.SendAsync(a, r.RemoteEndPoint);
            }
        });

        public async ValueTask DisposeAsync() { _udp.Dispose(); await _loop; }
    }

    private static RemoteServerInfo Info(int port, int protocol = 8, string transport = "native-udp", string version = "2.20.0") => new(
        "id", "Vice", "", "", "EU", [], "127.0.0.1", port, 27020, 1, 32, false, "public", "1.0.2.1", 10, transport, ServerVersion: version, ProtocolVersion: protocol);

    [Fact]
    public async Task ThePing_IsOfTheGamePort_AndSaysItsVersion()
    {
        await using var port = new FakeGamePort(3, 3);
        GamePortAnswer? a = await GamePortPing.AskAsync("127.0.0.1", port.Port, default);
        Assert.NotNull(a);
        Assert.True(a.Fits);
        Assert.Equal(3, a.Protocol);
        Assert.InRange(a.Ms, 1, 500);
        Assert.Equal(3, port.Asked);
    }

    [Fact]
    public async Task ALostQuestion_IsNotAClosedPort()
    {
        await using var port = new FakeGamePort(3, 3, lose: 1);
        Assert.NotNull(await GamePortPing.AskAsync("127.0.0.1", port.Port, default));
    }

    [Theory]
    [InlineData(1, 2, JoinObstacle.ServerTooOld)]
    [InlineData(3, 9, JoinObstacle.None)]   // a newer one that still speaks ours
    [InlineData(5, 9, JoinObstacle.LauncherTooOld)]
    public async Task AnotherVersion_IsSaid_AndNotASilence(int oldest, int newest, JoinObstacle expected)
    {
        await using var port = new FakeGamePort(oldest, newest);
        RemoteServerInfo info = Info(port.Port);
        Assert.Equal(expected, JoinCheck.Of(info, await JoinCheck.AskAsync("127.0.0.1:27020", info, default)));
    }

    [Fact]
    public async Task NobodyInTheGamePort_IsSaid_ExceptWhenItIsOfAnotherProgram()
    {
        int closed;
        await using (var port = new FakeGamePort(3, 3)) closed = port.Port;
        Assert.Null(await GamePortPing.AskAsync("127.0.0.1", closed, default));
        Assert.Equal(JoinObstacle.GamePortSilent, JoinCheck.Of(Info(closed), null));
        Assert.Equal(JoinObstacle.None, JoinCheck.Of(Info(closed, transport: "external-relay"), null));
        Assert.Equal(JoinObstacle.ServerTooOld, JoinCheck.Of(Info(closed, protocol: 7), null));
        Assert.Contains("v2.20.0", JoinCheck.Explain(JoinObstacle.ServerTooOld, Info(closed)));
        Assert.Contains($"{closed}", JoinCheck.Explain(JoinObstacle.GamePortSilent, Info(closed)));
    }

    [Fact]
    public void TheVersions_AreTheOnesOfThePlugin()
    {
        string root = AppContext.BaseDirectory;
        while (!File.Exists(Path.Combine(root, "ScarlettLauncher.csproj"))) root = Path.GetDirectoryName(root)!;
        string header = File.ReadAllText(Path.Combine(root, "native", "ScarlettNet", "Snet2Protocol.h"));
        int Of(string name) => int.Parse(Regex.Match(header, $@"constexpr uint16_t {name} = (\d+);").Groups[1].Value);
        Assert.Equal((Of("kMinProtocol"), Of("kCurrentProtocol")), (GamePortPing.OldestProtocol, GamePortPing.NewestProtocol));
    }

    [Fact]
    public async Task TheDirectory_SaysWhatItKnows_AndAnOldServerInItIsNotCalledOld()
    {
        await using var hub = new FakeServer(_ => (200, """
            {"servers":[{"id":"a","name":"New","host":"1.2.3.4","infoPort":27020,"relayPort":27019,"serverVersion":"2.21.0","protocolVersion":8,"udpReachable":false},
                        {"id":"b","name":"From before","host":"1.2.3.5","infoPort":27020,"relayPort":27019}]}
            """), []);
        IReadOnlyList<ServerEndpoint> list = await ScarlettServerClient.FetchMasterDirectoryAsync(hub.Address, default);
        Assert.Equal((8, "2.21.0"), (list[0].ProtocolVersion, list[0].ServerVersion));
        Assert.Equal(-1, list[1].ProtocolVersion);  // the hub does not know: it is asked when the player looks at it
    }

    [Theory]
    [InlineData("""{"kicked":true,"code":"kicked","reason":"Expulsado por administración.","said":""}""", false, "kicked", "", false)]
    [InlineData("""{"kicked":true,"code":"banned","reason":"x","said":"Cheats"}""", false, "banned", "Cheats", false)]
    [InlineData("""{"kicked":false,"code":"elsewhere"}""", true, "elsewhere", "", false)]
    [InlineData("""{"kicked":false,"code":"unknown"}""", true, "restarted", "", true)]
    [InlineData("""{"kicked":true,"reason":"Spam"}""", false, "kicked", "Spam", false)]   // v2.20.0 and before
    [InlineData("""{"kicked":false,"message":"Sesión expirada."}""", true, "restarted", "", true)]
    [InlineData("""{"kicked":false,"message":"Sesión expirada."}""", false, "unknown", "", true)]
    [InlineData("<html>", false, "unknown", "", true)]
    public void TheEndOfASession_IsSaidInPlainWords(string body, bool wasLost, string code, string said, bool canReturn)
    {
        SessionEnd end = SessionEnd.Read(body, wasLost);
        Assert.Equal((code, said, canReturn), (end.Code, end.Said, end.CanReturn));
        string text = end.Describe("Vice");
        Assert.Contains("Vice", text);
        Assert.Contains(said, text);
        Assert.DoesNotContain("str.end", text);
        Assert.DoesNotContain("administración", text);
    }

    [Fact]
    public async Task TheLauncher_NoticesThatTheSessionIsOver()
    {
        await using var srv = new FakeServer(_ => (401, """{"ok":false,"kicked":false,"code":"elsewhere"}"""), []);
        using var monitor = new LiveSessionMonitor { PollInterval = TimeSpan.FromMilliseconds(20) };
        Task<SessionEnd> ended = EndOf(monitor);
        monitor.Start(srv.Address, "token", "Vice");
        Assert.Equal("elsewhere", (await ended.WaitAsync(TimeSpan.FromSeconds(10))).Code);
        Assert.False(monitor.IsActive);
    }

    [Fact]
    public async Task AServerThatRestarted_IsToldFromOneThatTookThePlayerOut()
    {
        var before = new FakeServer(_ => (200, """{"commands":[]}"""), []);
        using var monitor = new LiveSessionMonitor { PollInterval = TimeSpan.FromMilliseconds(20) };
        Task<SessionEnd> ended = EndOf(monitor);
        var lost = new TaskCompletionSource();
        monitor.ConnectionLost += _ => lost.TrySetResult();
        monitor.Start(before.Address, "token", "Vice");
        await before.DisposeAsync();
        await lost.Task.WaitAsync(TimeSpan.FromSeconds(30));
        // The same address again, that remembers nobody.
        await using var after = new FakeServer(path => path == "/api/info" ? (200, """{"id":"id","name":"Vice"}""") : (401, """{"ok":false,"kicked":false,"code":"unknown"}"""), [], new Uri($"http://{before.Address}").Port);
        Assert.Equal("restarted", (await ended.WaitAsync(TimeSpan.FromSeconds(30))).Code);
    }

    private static Task<SessionEnd> EndOf(LiveSessionMonitor monitor)
    {
        var ended = new TaskCompletionSource<SessionEnd>(TaskCreationOptions.RunContinuationsAsynchronously);
        monitor.Ended += end => ended.TrySetResult(end);
        return ended.Task;
    }

    [Theory]
    [InlineData("wrong_password", "str.join.wrong_password")]
    [InlineData("server_full", "str.join.server_full")]
    [InlineData("not_whitelisted", "str.join.not_whitelisted")]
    public async Task WhyOneDoesNotEnter_IsSaidInTheLanguageOfThePlayer(string code, string key)
    {
        await using var srv = new FakeServer(path => path == "/api/join/challenge" ? (200, """{"challenge":"abc"}""") : (403, $$"""{"ok":false,"code":"{{code}}","message":"en español"}"""), []);
        string file = Path.Combine(Path.GetTempPath(), $"scarlett-id-{Guid.NewGuid():N}.json");
        try
        {
            JoinServerResult res = await ScarlettServerClient.JoinServerAsync(srv.Address, new UserProfile { PlayerId = "p" }, null, [], default, identityKeyPath: file);
            Assert.Equal(I18n.T(key), res.Message);
            Assert.NotEqual(key, res.Message);
        }
        finally { File.Delete(file); }
    }
}
