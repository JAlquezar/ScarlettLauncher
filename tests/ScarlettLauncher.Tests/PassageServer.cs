using System.Collections.Concurrent;
using System.Net;
using System.Net.Sockets;
using System.Security.Cryptography;
using System.Text;
using ScarlettLauncher.Services.Meet;
using ScarlettLauncher.Services.Passage;
using ScarlettLauncher.Services.Security;

namespace ScarlettLauncher.Tests;

/// <summary>
/// The port of the game of a server, with its passages and a game that answers the same that it hears, and behind it a web that only this PC reaches.
/// With its router closed only who it has written to gets in, and it writes to who the hub says: this is the hub too.
/// </summary>
internal sealed class PassageServer : IDisposable
{
    private readonly Socket _port;
    private readonly IPAddress _here;
    private readonly HttpListener _web = new();
    private readonly byte[] _secret = RandomNumberGenerator.GetBytes(32), _seed;
    private readonly int _webPort;
    private readonly CancellationTokenSource _stop = new();
    private readonly ConcurrentDictionary<uint, (PassageLink Link, IPEndPoint From)> _links = new();
    private readonly ConcurrentDictionary<string, bool> _let = new();
    private uint _next = 1;

    public readonly string KeyHex;
    public readonly ConcurrentQueue<string> Asked = new();
    public volatile bool Closed;
    /// <summary>What the hub answers to who brings the code, or null when it introduces them.</summary>
    public (int Status, string Json)? HubSays;
    /// <summary>The port that the players write, in which nobody listens: the one of the game is the one before.</summary>
    public int WrittenPort => Port + 1;
    public int Port => ((IPEndPoint)_port.LocalEndPoint!).Port;
    public string HubUrl => $"http://localhost:{_webPort}";
    public int Links => _links.Count;

    public PassageServer(byte[]? seed = null, int port = 0, bool six = false)
    {
        _here = six ? IPAddress.IPv6Loopback : IPAddress.Loopback;
        _port = new(_here.AddressFamily, SocketType.Dgram, ProtocolType.Udp);
        _seed = seed ?? RandomNumberGenerator.GetBytes(32);
        KeyHex = Convert.ToHexString(ScarlettEd25519.PublicKeyFromSeed(_seed)).ToLowerInvariant();
        if (OperatingSystem.IsWindows()) _port.IOControl((IOControlCode)(-1744830452), new byte[4], null);
        _port.Bind(new IPEndPoint(_here, port));
        var probe = new TcpListener(IPAddress.Loopback, 0);
        probe.Start();
        _webPort = ((IPEndPoint)probe.LocalEndpoint).Port;
        probe.Stop();
        _web.Prefixes.Add($"http://localhost:{_webPort}/");
        _web.Start();
        _ = Task.Run(WebAsync);
        _ = Task.Run(ListenAsync);
        _ = Task.Run(async () =>
        {
            while (!_stop.IsCancellationRequested)
            {
                foreach ((PassageLink link, _) in _links.Values) try { link.Tick(); } catch (ObjectDisposedException) { }
                await Task.Delay(10);
            }
        });
    }

    private async Task WebAsync()
    {
        while (true)
        {
            HttpListenerContext ctx;
            try { ctx = await _web.GetContextAsync(); } catch (Exception ex) when (ex is HttpListenerException or ObjectDisposedException) { return; }
            string path = ctx.Request.Url!.AbsolutePath, body = await new System.IO.StreamReader(ctx.Request.InputStream).ReadToEndAsync();
            Asked.Enqueue($"{path} {body}".Trim());
            int status = 200;
            string json = path switch
            {
                "/api/info" => $$"""{"ok":true,"name":"Casa","infoPort":{{WrittenPort}},"relayPort":{{Port}},"host":"localhost","protocolVersion":9,"transportMode":"native-udp"}""",
                "/api/v1/meet/knock" => Knock(body, ref status),
                _ => "{}",
            };
            ctx.Response.StatusCode = status;
            await ctx.Response.OutputStream.WriteAsync(Encoding.UTF8.GetBytes(json));
            ctx.Response.Close();
        }
    }

    private string Knock(string body, ref int status)
    {
        if (HubSays is { } said) { status = said.Status; return said.Json; }
        foreach (var a in System.Text.Json.JsonDocument.Parse(body).RootElement.GetProperty("addresses").EnumerateArray())
        {
            IPEndPoint his = IPEndPoint.Parse(a.GetString()!);
            if (his.AddressFamily != _here.AddressFamily) continue;
            var here = new IPEndPoint(_here, his.Port); // the player of the test is in this PC
            _let[here.ToString()] = true;
            _port.SendTo(PassageWire.Opener, here);
        }
        return $$"""{"ok":true,"serverKeyHex":"{{KeyHex}}","name":"Casa","addresses":["192.0.2.9:{{Port}}","{{new IPEndPoint(_here, Port)}}"]}""";
    }

    private async Task ListenAsync()
    {
        var b = new byte[4096];
        while (!_stop.IsCancellationRequested)
        {
            SocketReceiveFromResult r;
            try { r = await _port.ReceiveFromAsync(b.AsMemory(), SocketFlags.None, new IPEndPoint(_here, 0), _stop.Token); } catch (Exception) { return; }
            var from = (IPEndPoint)r.RemoteEndPoint;
            byte[] d = b[..r.ReceivedBytes];
            if (Closed && !_let.ContainsKey(from.ToString())) continue;
            if (!PassageWire.IsPassage(d)) { _port.SendTo([.. "S2"u8, (byte)(d[2] == 1 ? 2 : 9), .. d], from); continue; }
            if (PassageWire.IsRightHello(d)) { Greet(from, d); continue; }
            if (d.Length > PassageWire.HeaderBytes && _links.TryGetValue(PassageWire.IdOf(d), out var l)) l.Link.Receive(d);
        }
    }

    private void Greet(IPEndPoint from, byte[] hello)
    {
        if (PassageWire.CookieFor(hello, from, _secret, Environment.TickCount64) is { } ask) { _port.SendTo(ask, from); return; }
        using var mine = ECDiffieHellman.Create(ECCurve.NamedCurves.nistP256);
        uint id = _next++;
        if (PassageWire.Accept(hello, id, mine, Convert.FromHexString(KeyHex), m => ScarlettEd25519.Sign(_seed, m)) is not { } opened) return;
        var link = new PassageLink(id, opened.Keys, isServer: true, d => { try { _port.SendTo(d.Span, from); } catch (Exception e) when (e is SocketException or ObjectDisposedException) { } }, new(24, 128 * 1024), () => Environment.TickCount64);
        link.Began += s => _ = Task.Run(async () =>
        {
            using var web = new Socket(AddressFamily.InterNetwork, SocketType.Stream, ProtocolType.Tcp);
            await web.ConnectAsync(IPAddress.Loopback, _webPort);
            await PassageBridge.RunAsync(web, s);
        });
        _links[id] = (link, from);
        _port.SendTo(opened.Welcome, from);
    }

    public byte[] Seed => _seed;
    public string Code => InviteCode.Of(KeyHex);

    public void Dispose()
    {
        foreach ((PassageLink link, _) in _links.Values) link.Close(tell: true);
        _stop.Cancel();
        _port.Dispose();
        _web.Close();
    }
}
