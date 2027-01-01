using System.Net;
using System.Net.Http;
using System.Net.Http.Json;
using System.Net.NetworkInformation;
using System.Net.Sockets;
using ScarlettLauncher.Services.Meet;
using ScarlettLauncher.Services.Security;

namespace ScarlettLauncher.Services.Passage;

public enum WayProblem
{
    None,
    /// <summary>The hub, which introduces both sides, does not answer.</summary>
    NoHub,
    /// <summary>No server with that code is running.</summary>
    NotWaiting,
    /// <summary>The hub asks to wait: somebody tried many codes from here in the last minute.</summary>
    TooOften,
    /// <summary>Both know where the other one is, and nothing arrives: one of the routers does not let it.</summary>
    Closed,
}

/// <summary>What a way needs from outside. The tests put their own.</summary>
public sealed record WayTools(HttpClient Http, Func<CancellationToken, Task<string>> Hub, IReadOnlyList<string> Stun)
{
    public Func<IReadOnlyList<IPAddress>> Inside { get; init; } = OfThisComputer;
    public Func<IPAddress?> Six { get; init; } = Ipv6.OfThisComputer;

    private static IReadOnlyList<IPAddress> OfThisComputer() =>
        [.. NetworkInterface.GetAllNetworkInterfaces()
            .Where(c => c.OperationalStatus == OperationalStatus.Up && c.NetworkInterfaceType is not (NetworkInterfaceType.Loopback or NetworkInterfaceType.Tunnel))
            .Select(c => c.GetIPProperties()).Where(p => p.GatewayAddresses.Count > 0)
            .SelectMany(p => p.UnicastAddresses).Select(u => u.Address).Where(a => a.AddressFamily == AddressFamily.InterNetwork).Take(4)];
}

/// <summary>
/// How one server is reached by its port of the game. Straight, when the port is open. Or guided, with its code: the hub tells each side where the other one
/// is, both write at the same time, and so the two routers let them in. A guided way carries the game too, because only this port is let in.
/// </summary>
public sealed class PassageWay : IDisposable
{
    private sealed record Host(bool Ok, string? ServerKeyHex, string? Name, string[]? Addresses);

    private readonly PassagePort _port = new((key, message, signature) => ScarlettEd25519.Verify(key, message, signature));
    private readonly SemaphoreSlim _one = new(1, 1);
    private readonly CancellationTokenSource _stop = new();
    private readonly Stun _stun;
    private readonly WayTools _tools;
    private readonly IPEndPoint? _straight;
    private readonly string _code;
    private Task<bool> _web = Task.FromResult(false);
    private long _failedAt = -60_000;

    private PassageWay(WayTools tools, IPEndPoint? straight, string code)
    {
        (_tools, _straight, _code) = (tools, straight, code);
        _stun = new Stun(_port.Send);
        _port.Other += (_, d) => { if (Stun.IsAnswer(d.Span)) _stun.Take(d.Span); };
        Door = new LocalDoor(_port, EnsureAsync);
    }

    /// <param name="web">Its web port. If it is open too, the game does not need this launcher for what it downloads.</param>
    public static PassageWay Straight(WayTools tools, IPEndPoint server, int web)
    {
        var way = new PassageWay(tools, server, "");
        way._web = AnswersAsync(tools.Http, $"http://{new IPEndPoint(server.Address, web)}/api/info");
        return way;
    }

    /// <summary>To be let in is not enough: Windows takes the connection of other PCs also when the server may only answer to its own.</summary>
    private static async Task<bool> AnswersAsync(HttpClient http, string url)
    {
        using var patience = new CancellationTokenSource(TimeSpan.FromSeconds(3));
        try { using HttpResponseMessage r = await http.GetAsync(url, patience.Token); return r.IsSuccessStatusCode; }
        catch (Exception ex) when (ex is HttpRequestException or OperationCanceledException) { return false; }
    }

    public static PassageWay Guided(WayTools tools, string code)
    {
        var way = new PassageWay(tools, null, code);
        _ = Task.Run(way.WatchAsync);
        return way;
    }

    public LocalDoor Door { get; }
    public bool IsGuided => _straight is null;
    /// <summary>Whether the game goes by here too: nothing else is let in, or the address is of IPv6 and the plugin only speaks IPv4.</summary>
    public bool CarriesTheGame => _straight is not { AddressFamily: AddressFamily.InterNetwork };
    public bool IsOpen => _port.Link is not null;
    public string ServerKeyHex => _port.ServerKeyHex;
    public bool WebIsOpen => _web is { IsCompletedSuccessfully: true, Result: true };
    public IPEndPoint? Remote => _port.Remote;
    public double RoundTripMs => _port.Link?.RoundTripMs ?? 0;
    public WayProblem Problem { get; private set; }
    /// <summary>While it is used nobody takes it away. See <see cref="Passages"/>.</summary>
    public bool Kept { get; set; }

    public async Task<PassageLink?> EnsureAsync(CancellationToken ct) => await OpenAsync(TimeSpan.FromSeconds(IsGuided ? 9 : 3), ct) ? _port.Link : null;

    /// <summary>Opens it, if it is not open already. Several that ask at the same time wait for the same one.</summary>
    public async Task<bool> OpenAsync(TimeSpan patience, CancellationToken ct)
    {
        if (IsOpen) return true;
        using var both = CancellationTokenSource.CreateLinkedTokenSource(ct, _stop.Token);
        await _one.WaitAsync(both.Token);
        try
        {
            if (IsOpen) return true;
            // The ones that were waiting behind one that failed do not call again one after another.
            if (Environment.TickCount64 - _failedAt < 1500) return false;
            Problem = await CallAsync(patience, both.Token);
            if (Problem != WayProblem.None) _failedAt = Environment.TickCount64;
            return Problem == WayProblem.None;
        }
        finally { _one.Release(); }
    }

    private async Task<WayProblem> CallAsync(TimeSpan patience, CancellationToken ct)
    {
        string known = _port.ServerKeyHex;  // once it was opened, the same server is expected
        if (_straight is { } at) return await _port.OpenAsync(() => [at], k => known.Length == 0 || k == known, patience, ct) ? WayProblem.None : WayProblem.Closed;

        IPEndPoint? outside = await SeenFromOutsideAsync(ct);
        IPEndPoint? six = _port.SixPort != 0 && _tools.Six() is { } own ? new(own, _port.SixPort) : null;
        string[] mine = [.. _tools.Inside().Select(a => new IPEndPoint(a, _port.LocalPort)).Prepend(six).Prepend(outside).OfType<IPEndPoint>().Distinct().Select(a => a.ToString())];
        Host? host;
        try
        {
            string hub = await _tools.Hub(ct);
            if (hub.Length == 0) return WayProblem.NoHub;
            using HttpResponseMessage r = await _tools.Http.PostAsJsonAsync($"{hub.TrimEnd('/')}/api/v1/meet/knock", new { code = _code, addresses = mine }, ct);
            if (r.StatusCode == HttpStatusCode.NotFound) return await r.Content.ReadAsStringAsync(ct) is var why && why.Contains("not_waiting", StringComparison.Ordinal) ? WayProblem.NotWaiting : WayProblem.NoHub;
            if (r.StatusCode == HttpStatusCode.TooManyRequests) return WayProblem.TooOften;
            r.EnsureSuccessStatusCode();
            host = await r.Content.ReadFromJsonAsync<Host>(ct);
        }
        catch (Exception ex) when (ex is HttpRequestException or System.Text.Json.JsonException || (ex is OperationCanceledException && !ct.IsCancellationRequested)) { return WayProblem.NoHub; }

        // The code says which key it is: not even the hub can put another server in its place.
        if (InviteCode.Of(host?.ServerKeyHex) != _code) return WayProblem.NoHub;
        IPEndPoint[] his = [.. (host!.Addresses ?? []).Take(6).Select(a => IPEndPoint.TryParse(a, out IPEndPoint? e) ? e : null).OfType<IPEndPoint>()
            .Where(e => e.Port >= 1024 && (e.AddressFamily == AddressFamily.InterNetwork || Ipv6.IsPublic(e.Address) || e.Address.Equals(IPAddress.IPv6Loopback)))];
        if (his.Length == 0) return WayProblem.Closed;
        return await _port.OpenAsync(() => his, k => k == host.ServerKeyHex!.ToLowerInvariant(), patience, ct) ? WayProblem.None : WayProblem.Closed;
    }

    private async Task<IPEndPoint?> SeenFromOutsideAsync(CancellationToken ct)
    {
        var asking = _tools.Stun.Select(async s => await Stun.FindAsync(s, ct) is { } at ? await _stun.AskAsync(at, TimeSpan.FromSeconds(1.5), ct) : null).ToList();
        while (asking.Count > 0)
        {
            Task<IPEndPoint?> first = await Task.WhenAny(asking);
            if (await first is { } seen) return seen;
            asking.Remove(first);
        }
        return null;
    }

    /// <summary>The game goes by here too, and it does not ask for it to be opened: when the server comes back after a restart, this does.</summary>
    private async Task WatchAsync()
    {
        int missed = 0;
        while (!_stop.IsCancellationRequested)
        {
            try
            {
                await Task.Delay(TimeSpan.FromSeconds(Math.Min(20, 2 + 3 * missed)), _stop.Token);
                if (!Kept || IsOpen) { missed = 0; continue; }
                missed = await OpenAsync(TimeSpan.FromSeconds(9), _stop.Token) ? 0 : missed + 1;
            }
            catch (OperationCanceledException) { return; }
        }
    }

    public void Dispose()
    {
        if (_stop.IsCancellationRequested) return;
        _stop.Cancel();
        Door.Dispose();
        _port.Dispose();
    }
}
