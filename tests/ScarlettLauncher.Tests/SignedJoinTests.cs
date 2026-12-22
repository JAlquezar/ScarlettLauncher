using System.IO;
using System.IO.Compression;
using System.Net;
using System.Net.Sockets;
using System.Text;
using System.Text.Json;
using ScarlettLauncher.Services;
using ScarlettLauncher.Services.Security;
using Xunit;

namespace ScarlettLauncher.Tests;

[Collection("I18n")] // the active language is global
public sealed class SignedJoinTests : IDisposable
{
    private readonly string _dir = Path.Combine(Path.GetTempPath(), $"scarlett-join-{Guid.NewGuid():N}");
    private string KeyFile => Path.Combine(_dir, "identity.json");
    private static readonly UserProfile Player = new() { PlayerId = "p-1", Nickname = "Tester" };

    public SignedJoinTests()
    {
        Directory.CreateDirectory(_dir);
        I18n.Apply("es");
    }

    public void Dispose() => Directory.Delete(_dir, recursive: true);

    [Fact]
    public async Task Join_SignsTheChallenge_AndUsesANewSessionKeyEachTime()
    {
        var bodies = new List<string>();
        await using var srv = new FakeServer(path => path == "/api/join/challenge"
            ? (200, """{"ok":true,"challenge":"abc","protocolVersion":8}""")
            : (200, """{"ok":true,"message":"OK","relayAddress":"127.0.0.1:1","roomCode":"","motd":"","serverName":"T","sessionToken":"secret-token"}"""), bodies);

        JoinServerResult first = await ScarlettServerClient.JoinServerAsync(srv.Address, Player, null, [], default, identityKeyPath: KeyFile);
        JoinServerResult second = await ScarlettServerClient.JoinServerAsync(srv.Address, Player, null, [], default, identityKeyPath: KeyFile);
        Assert.True(first.Ok && second.Ok);
        Assert.NotEqual(first.SessionKeySeed, second.SessionKeySeed);
        Assert.DoesNotContain("secret-token", first.ToString());

        using JsonDocument doc = JsonDocument.Parse(bodies[0]);
        string Get(string name) => doc.RootElement.GetProperty(name).GetString()!;
        Assert.Equal(Get("sessionPublicKeyHex"), Hex(ScarlettEd25519.PublicKeyFromSeed(first.SessionKeySeed!)));
        byte[] message = Encoding.UTF8.GetBytes($"scarlett-join-v1\np-1\n{Get("publicKeyHex")}\n{Get("sessionPublicKeyHex")}\nabc");
        Assert.True(ScarlettEd25519.Verify(Convert.FromHexString(Get("publicKeyHex")), message, Convert.FromHexString(Get("identitySignatureHex"))));
        Assert.DoesNotContain(Hex(first.SessionKeySeed!), bodies[0]);
        using JsonDocument again = JsonDocument.Parse(bodies[1]);
        Assert.Equal(Get("publicKeyHex"), again.RootElement.GetProperty("publicKeyHex").GetString());
    }

    [Fact]
    public async Task Join_OldServer_IsRefusedWithoutSendingThePassword()
    {
        var bodies = new List<string>();
        await using var srv = new FakeServer(_ => (404, """{"ok":false}"""), bodies);
        JoinServerResult res = await ScarlettServerClient.JoinServerAsync(srv.Address, Player, "pass", [], default, identityKeyPath: KeyFile);
        Assert.False(res.Ok);
        Assert.Equal("server_update_required", res.Code);
        Assert.Equal(I18n.T("str.online.join_server_update_required"), res.Message);
        Assert.Empty(bodies);
    }

    [Theory]
    [InlineData("identity_mismatch", "str.online.join_identity_mismatch")]
    [InlineData("identity_invalid", "str.online.join_identity_invalid")]
    [InlineData("challenge_expired", "str.online.join_identity_invalid")]
    [InlineData("launcher_update_required", "str.online.join_launcher_update_required")]
    public async Task Join_ExplainsServerCodes(string code, string key)
    {
        await using var srv = new FakeServer(path => path == "/api/join/challenge"
            ? (200, """{"challenge":"abc"}""")
            : (403, $$"""{"ok":false,"code":"{{code}}","message":"raw"}"""), []);
        JoinServerResult res = await ScarlettServerClient.JoinServerAsync(srv.Address, Player, null, [], default, identityKeyPath: KeyFile);
        Assert.False(res.Ok);
        Assert.Null(res.SessionKeySeed);
        Assert.Equal(I18n.T(key), res.Message);
        Assert.NotEqual(key, res.Message);
    }

    [Fact]
    public void SessionKey_IsWrittenForThePlugin_LeftOutOfDiagnostics_AndRemovedWithTheSession()
    {
        var profile = new RunnerProfile { Id = "larp-test", Subfolder = "Larp", LaunchKind = "larp" };
        var cfg = new AppConfig { RunnerDir = _dir };
        byte[] seed = Enumerable.Repeat((byte)0xAB, 32).ToArray();
        ScarlettNetBridge.WriteSessionKey(profile, cfg, seed);
        string path = ScarlettNetBridge.SessionKeyPath(profile, cfg);
        Assert.Equal("scarlett_session.key", Path.GetFileName(path));
        Assert.Equal(Hex(seed), File.ReadAllText(path));

        SessionLogExportResult export = DiagnosticLogExporter.ExportSessionLogsZip(
            cfg, profile, outputDir: Path.Combine(_dir, "out"), runnerRootOverride: Path.GetDirectoryName(Path.GetDirectoryName(path)));
        Assert.True(export.Ok);
        using (ZipArchive zip = ZipFile.OpenRead(export.ZipPath!))
            foreach (ZipArchiveEntry e in zip.Entries)
            {
                using var r = new StreamReader(e.Open());
                Assert.DoesNotContain(Hex(seed), r.ReadToEnd(), StringComparison.OrdinalIgnoreCase);
            }

        ScarlettNetBridge.ClearSessionFile(profile, cfg);
        Assert.False(File.Exists(path));
    }

    private static string Hex(byte[] b) => Convert.ToHexString(b).ToLowerInvariant();

    private sealed class FakeServer : IAsyncDisposable
    {
        private readonly HttpListener _listener = new();
        private readonly Task _loop;

        public FakeServer(Func<string, (int Status, string Json)> reply, List<string> posts)
        {
            var probe = new TcpListener(IPAddress.Loopback, 0);
            probe.Start();
            Address = $"127.0.0.1:{((IPEndPoint)probe.LocalEndpoint).Port}";
            probe.Stop();
            _listener.Prefixes.Add($"http://{Address}/");
            _listener.Start();
            _loop = Task.Run(async () =>
            {
                while (true)
                {
                    HttpListenerContext ctx;
                    try { ctx = await _listener.GetContextAsync(); }
                    catch (Exception ex) when (ex is HttpListenerException or ObjectDisposedException) { return; }
                    if (ctx.Request.HttpMethod == "POST")
                    {
                        using var reader = new StreamReader(ctx.Request.InputStream);
                        posts.Add(await reader.ReadToEndAsync());
                    }
                    (int status, string json) = reply(ctx.Request.Url!.AbsolutePath);
                    ctx.Response.StatusCode = status;
                    await ctx.Response.OutputStream.WriteAsync(Encoding.UTF8.GetBytes(json));
                    ctx.Response.Close();
                }
            });
        }

        public string Address { get; }

        public async ValueTask DisposeAsync()
        {
            _listener.Close();
            await _loop;
        }
    }
}
