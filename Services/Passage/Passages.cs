using System.Net;
using System.Net.Http;
using System.Net.Sockets;
using ScarlettLauncher.Services.Meet;

namespace ScarlettLauncher.Services.Passage;

/// <summary>
/// The ways that are open, by the address of each server as the rest of the launcher writes it. Everything that asks a server by the web goes by
/// <see cref="Handler"/>, which sends it by its way when there is one. So a code is used wherever an address is.
/// </summary>
public static class Passages
{
    public const int WebPort = 27020, GamePort = 27019;
    private static readonly TimeSpan Unused = TimeSpan.FromMinutes(2), Straight = TimeSpan.FromMilliseconds(1200), ByCode = TimeSpan.FromSeconds(9);

    private static readonly object Gate = new();
    private static readonly Dictionary<string, PassageWay> Ways = new(StringComparer.OrdinalIgnoreCase);

    /// <summary>The window says which hub there is. Without it there are no codes.</summary>
    public static WayTools Tools { get; set; } = new(new HttpClient(Ipv6.Handler()) { Timeout = TimeSpan.FromSeconds(10) }, _ => Task.FromResult(""), Stun.Usual);

    public static HttpMessageHandler Handler() => new Route();

    private static string NameOf(string address) => Uri.TryCreate(ScarlettServerClient.NormalizeBaseUrl(address), UriKind.Absolute, out Uri? url) ? $"{url.IdnHost}:{url.Port}" : "";

    public static PassageWay? Of(string address)
    {
        lock (Gate) return Ways.GetValueOrDefault(NameOf(address));
    }

    /// <summary>Opens the way to a server, when it has one. Without it the launcher goes on as before, by the web port.</summary>
    /// <param name="keyOfTheList">What the public list says of it: if its port is closed, it is enough to go guided.</param>
    public static async Task<PassageWay?> OpenAsync(string address, string? keyOfTheList, CancellationToken ct)
    {
        string name = NameOf(address);
        if (name.Length == 0) return null;
        if (Of(address) is { } known && (known.IsOpen || known.IsGuided || known.Kept)) return await known.OpenAsync(known.IsGuided ? ByCode : Straight, ct) ? known : null;
        if (InviteCode.Clean(address) is { Length: > 0 } code) return await OpenAsync(name, () => PassageWay.Guided(Tools, code), ByCode, ct);

        if (await OpenStraightAsync(name, ct) is { } straight) return straight;
        string fromList = InviteCode.Of(keyOfTheList);
        return fromList.Length > 0 ? await OpenAsync(name, () => PassageWay.Guided(Tools, fromList), ByCode, ct) : null;
    }

    private static async Task<PassageWay?> OpenStraightAsync(string name, CancellationToken ct)
    {
        int colon = name.LastIndexOf(':'), web = int.Parse(name[(colon + 1)..]);
        IPAddress[] found;
        try { found = await Dns.GetHostAddressesAsync(name[..colon].Trim('[', ']'), ct); }
        catch (SocketException) { return null; }
        if ((found.FirstOrDefault(a => a.AddressFamily == AddressFamily.InterNetwork) ?? found.FirstOrDefault()) is not { } address) return null;
        // With other ports, they are usually one beside the other, as the usual ones.
        var at = new IPEndPoint(address, web == WebPort ? GamePort : Math.Max(1, web - 1));
        if (await OpenAsync(name, () => PassageWay.Straight(Tools, at, web), Straight, ct) is not { } way) return null;
        // In the same PC there may be two servers, and the address says which one it is.
        if (await ScarlettServerClient.GetServerInfoAsync(name, ct) is { } info && info.InfoPort == web) return way;
        Close(name);
        return null;
    }

    private static async Task<PassageWay?> OpenAsync(string name, Func<PassageWay> create, TimeSpan patience, CancellationToken ct)
    {
        PassageWay way = create();
        PassageWay? before;
        lock (Gate)
        {
            Ways.Remove(name, out before);
            Ways[name] = way;
        }
        before?.Dispose();
        Forget();
        bool open = false;
        try { open = await way.OpenAsync(patience, ct); }
        finally
        {
            // The one of a code stays: it knows why it could not, and the next one that asks uses it.
            if (!open && !way.IsGuided) Close(name, only: way);
        }
        return open ? way : null;
    }

    /// <summary>In words, why a code did not lead to its server. Empty when it did.</summary>
    public static string Explain(string address) => Of(address) is not { IsOpen: false } way ? "" : way.Problem switch
    {
        WayProblem.NoHub => I18n.T("str.invite.no_hub"),
        WayProblem.NotWaiting => I18n.T("str.invite.not_waiting"),
        WayProblem.TooOften => I18n.T("str.invite.too_often"),
        WayProblem.Closed => I18n.T("str.invite.closed"),
        _ => "",
    };

    /// <summary>It has the shape of a code and is not one: a letter was written wrong.</summary>
    public static bool IsMistaken(string address) => InviteCode.Clean(address).Length == 0
        && address.Trim().Split('-', ' ') is { Length: 3 } groups && groups.All(g => g.Length == 4 && g.All(char.IsAsciiLetterOrDigit));

    /// <summary>The one of the server where the player is stays open, and the others are forgotten when nobody uses them.</summary>
    public static void Keep(string address)
    {
        string name = NameOf(address);
        lock (Gate)
        {
            foreach ((string of, PassageWay way) in Ways) way.Kept = of.Equals(name, StringComparison.OrdinalIgnoreCase);
        }
    }

    /// <summary>Whether the game goes by the launcher now: closing it would take the player out of the server.</summary>
    public static bool CarriesTheGame { get { lock (Gate) return Ways.Values.Any(w => w is { Kept: true, CarriesTheGame: true }); } }

    /// <summary>Where the game and the launcher find the port of the game of that server.</summary>
    public static (string Host, int Port) GameOf(string address, int relayPort) =>
        Of(address) is { CarriesTheGame: true } way ? (IPAddress.Loopback.ToString(), way.Door.GamePort)
        : (Uri.TryCreate(ScarlettServerClient.NormalizeBaseUrl(address), UriKind.Absolute, out Uri? url) ? url.IdnHost : "", relayPort);

    /// <summary>What the game is told: the web of the server, its port of the game, and whether both are really this launcher.</summary>
    public static (string Url, string Relay, bool Away) ForTheGame(string address, string relayAddress)
    {
        string url = ScarlettServerClient.NormalizeBaseUrl(address);
        if (Of(address) is not { } way) return (url, relayAddress, false);
        string local = $"http://localhost:{way.Door.WebPort}";
        if (way.CarriesTheGame) return (local, $"{IPAddress.Loopback}:{way.Door.GamePort}", true);
        // The server says the name with which it was called, and by the passage that is the one of this PC.
        (string host, int port) = OnlineDirectory.ParseHostPort(relayAddress, GamePort);
        if (host is "localhost" or "127.0.0.1" && Uri.TryCreate(url, UriKind.Absolute, out Uri? real)) host = real.IdnHost;
        return (way.WebIsOpen ? url : local, $"{host}:{port}", false);
    }

    public static void Close(string address) => Close(NameOf(address), only: null);

    public static void CloseAll()
    {
        List<PassageWay> all;
        lock (Gate) { all = [.. Ways.Values]; Ways.Clear(); }
        all.ForEach(w => w.Dispose());
    }

    private static void Close(string name, PassageWay? only)
    {
        PassageWay? way;
        lock (Gate)
        {
            if (!Ways.TryGetValue(name, out way) || (only is not null && way != only)) return;
            Ways.Remove(name);
        }
        way.Dispose();
    }

    private static void Forget()
    {
        List<PassageWay> old = [];
        lock (Gate)
        {
            foreach ((string name, PassageWay w) in Ways.ToList())
                if (!w.Kept && w.Door.Open == 0 && Environment.TickCount64 - w.Door.UsedAtMs > Unused.TotalMilliseconds) { Ways.Remove(name); old.Add(w); }
        }
        old.ForEach(w => w.Dispose());
    }

    private sealed class Route : DelegatingHandler
    {
        public Route() : base(new SocketsHttpHandler { PooledConnectionIdleTimeout = TimeSpan.FromSeconds(20) }) { }

        protected override async Task<HttpResponseMessage> SendAsync(HttpRequestMessage request, CancellationToken ct)
        {
            if (request.RequestUri is { Scheme: "http" } url)
            {
                string name = $"{url.IdnHost}:{url.Port}";
                PassageWay? way;
                lock (Gate) way = Ways.GetValueOrDefault(name);
                string code = InviteCode.Clean(url.IdnHost);
                // A server that is saved by its code is asked about in the list as the others.
                if (way is null && code.Length > 0) way = await OpenAsync(name, () => PassageWay.Guided(Tools, code), ByCode, ct);
                else if (way is not null && !await way.OpenAsync(way.IsGuided ? ByCode : Straight, ct)) way = null;
                if (way is not null) request.RequestUri = new UriBuilder(url) { Host = "localhost", Port = way.Door.WebPort }.Uri;
                else if (code.Length > 0) throw new HttpRequestException(Explain(name) is { Length: > 0 } why ? why : I18n.T("str.invite.closed"));
                // And to the others, by the web port, as always.
            }
            return await base.SendAsync(request, ct);
        }
    }
}
