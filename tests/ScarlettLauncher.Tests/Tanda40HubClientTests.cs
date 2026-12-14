using System.IO;
using System.Net;
using System.Net.Http;
using System.Net.Sockets;
using System.Text;
using System.Text.Json;
using ScarlettLauncher.Services;
using ScarlettLauncher.Services.Security;
using Xunit;

namespace ScarlettLauncher.Tests;

public sealed class Tanda40HubClientTests
{
    private sealed class CapturingHttpHandler(Func<HttpRequestMessage, HttpResponseMessage> responder) : HttpMessageHandler
    {
        public List<HttpRequestMessage> Requests { get; } = new();

        protected override Task<HttpResponseMessage> SendAsync(HttpRequestMessage request, CancellationToken cancellationToken)
        {
            Requests.Add(request);
            return Task.FromResult(responder(request));
        }
    }

    [Fact]
    public async Task LanDiscoveryClient_FindsLoopbackServerResponder()
    {
        using var serverUdp = new UdpClient(new IPEndPoint(IPAddress.Loopback, 0));
        int port = ((IPEndPoint)serverUdp.Client.LocalEndPoint!).Port;

        using var cts = new CancellationTokenSource();
        Task responderTask = Task.Run(async () =>
        {
            while (!cts.IsCancellationRequested)
            {
                try
                {
                    UdpReceiveResult rx = await serverUdp.ReceiveAsync(cts.Token);
                    if (Encoding.UTF8.GetString(rx.Buffer) == LanDiscoveryClient.ProbeToken)
                    {
                        byte[] reply = Encoding.UTF8.GetBytes(
                            LanDiscoveryClient.ReplyPrefix
                            + "{\"id\":\"lan-demo\",\"name\":\"Vice LAN\",\"host\":\"192.168.10.25\",\"infoPort\":27020,\"playersOnline\":4,\"maxPlayers\":32,\"region\":\"LAN\"}");
                        await serverUdp.SendAsync(reply, reply.Length, rx.RemoteEndPoint);
                    }
                }
                catch { break; }
            }
        });

        IReadOnlyList<ServerEndpoint> found = await LanDiscoveryClient.DiscoverAsync(port, timeoutMs: 400, targetAddress: IPAddress.Loopback);
        cts.Cancel();
        await responderTask;

        Assert.Single(found);
        Assert.Equal("lan-demo", found[0].Id);
        Assert.Equal("Vice LAN", found[0].Name);
        Assert.Equal("scarlett-lan", found[0].ProviderKind);
        Assert.Equal("http://192.168.10.25:27020", found[0].Address);
    }

    [Fact]
    public async Task HubIdentityClient_SignsRegistrationAndParsesAttestation()
    {
        string tmp = Path.Combine(Path.GetTempPath(), $"sl-t40-id-{Guid.NewGuid():N}");
        Directory.CreateDirectory(tmp);
        try
        {
            string keyPath = Path.Combine(tmp, "identity.key");
            var handler = new CapturingHttpHandler(req =>
            {
                string bodyText = req.Content!.ReadAsStringAsync().GetAwaiter().GetResult();
                using JsonDocument doc = JsonDocument.Parse(bodyText);
                string pid = doc.RootElement.GetProperty("playerId").GetString()!;
                string nick = doc.RootElement.GetProperty("nickname").GetString()!;
                string pubHex = doc.RootElement.GetProperty("publicKeyHex").GetString()!;
                long ts = doc.RootElement.GetProperty("timestampUtc").GetInt64();
                string sigHex = doc.RootElement.GetProperty("playerSignatureHex").GetString()!;

                byte[] expectedMsg = HubIdentityClient.BuildProfileRegistrationMessage(pid, nick, ts);
                Assert.True(ScarlettEd25519.Verify(Convert.FromHexString(pubHex), expectedMsg, Convert.FromHexString(sigHex)));

                string respJson = JsonSerializer.Serialize(new
                {
                    ok = true,
                    message = "Registered global profile.",
                    hubPublicKeyHex = "aabbcc",
                    profile = new
                    {
                        playerId = pid,
                        nickname = nick,
                        publicKeyHex = pubHex,
                        issuedUtc = ts,
                        attestationSignatureHex = "112233",
                    },
                });
                return new HttpResponseMessage(HttpStatusCode.OK)
                {
                    Content = new StringContent(respJson, Encoding.UTF8, "application/json"),
                };
            });

            using var http = new HttpClient(handler);
            HubGlobalProfileResult res = await HubIdentityClient.RegisterGlobalProfileAsync(
                "http://localhost:27050", keyPath, "player-40", "LuciaGlobal", http);
            Assert.True(res.Ok, res.Message);
            Assert.Equal("player-40", res.PlayerId);
            Assert.Equal("aabbcc", res.HubPublicKeyHex);
            Assert.Equal("112233", res.AttestationSignatureHex);
        }
        finally
        {
            try { Directory.Delete(tmp, recursive: true); } catch { }
        }
    }

    [Fact]
    public async Task HubTelemetryClient_RespectsOptInGuardAndParsesRecommendations()
    {
        var handler = new CapturingHttpHandler(req =>
        {
            if (req.RequestUri!.AbsolutePath.EndsWith("/report"))
            {
                return new HttpResponseMessage(HttpStatusCode.OK)
                {
                    Content = new StringContent("{\"ok\":true}", Encoding.UTF8, "application/json"),
                };
            }

            string recJson = JsonSerializer.Serialize(new
            {
                ok = true,
                recommendations = new[]
                {
                    new { runnerId = "larpcity-nvidia", gpuVendor = "NVIDIA", gpuModel = "RTX 4070 Ti", samplesCount = 14, avgFps = 95.5, crashRate = 0.0, stabilityScore = 93.88 },
                },
            });
            return new HttpResponseMessage(HttpStatusCode.OK)
            {
                Content = new StringContent(recJson, Encoding.UTF8, "application/json"),
            };
        });

        using var http = new HttpClient(handler);

        // Strictly zero HTTP calls when opt-in is false
        bool sentDisabled = await HubTelemetryClient.ReportSessionAsync(
            "http://localhost:27050", optInEnabled: false, "larpcity-nvidia", "NVIDIA", "RTX 4070 Ti", 90.0, 300, false, http);
        Assert.False(sentDisabled);
        Assert.Empty(handler.Requests);

        // Sends anonymous aggregate when opt-in is true
        bool sentEnabled = await HubTelemetryClient.ReportSessionAsync(
            "http://localhost:27050", optInEnabled: true, "larpcity-nvidia", "NVIDIA", "RTX 4070 Ti", 90.0, 300, false, http);
        Assert.True(sentEnabled);
        Assert.Single(handler.Requests);

        PortGpuRecommendation? top = await HubTelemetryClient.FetchRecommendedPortAsync("http://localhost:27050", "4070", http);
        Assert.NotNull(top);
        Assert.Equal("larpcity-nvidia", top!.RunnerId);
        Assert.Equal(95.5, top.AvgFps);
    }

    [Fact]
    public async Task ProbeAllConcurrentAsync_ReturnsOfflineWhenServerUnreachableInsteadOfCancelling()
    {
        // TEST-NET-2 non-routable IP or unused closed localhost port should return Reachable=false, never throw OperationCanceledException
        var servers = new[]
        {
            new ServerEndpoint
            {
                Id = "offline-test",
                Name = "Offline Server",
                ProviderKind = "scarlett-server",
                Address = "127.0.0.1:59999",
            },
        };

        using var cts = new CancellationTokenSource(TimeSpan.FromSeconds(10));
        Dictionary<string, ServerProbeResult> results = await ServerBrowserTools.ProbeAllConcurrentAsync(servers, 4, cts.Token);
        Assert.True(results.ContainsKey("offline-test"));
        Assert.False(results["offline-test"].Reachable);
    }
}
