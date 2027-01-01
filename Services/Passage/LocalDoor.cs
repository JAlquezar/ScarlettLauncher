using System.IO;
using System.Net;
using System.Net.Sockets;

namespace ScarlettLauncher.Services.Passage;

/// <summary>
/// The server as if it were in this PC: a web port and a port of the game that only this PC reaches, and what arrives to them goes by the passage.
/// So the launcher, the plugin of the game and the scripts ask as always, and none of them needs to know how the server is reached.
/// </summary>
public sealed class LocalDoor : IDisposable
{
    private readonly PassagePort _port;
    private readonly Func<CancellationToken, Task<PassageLink?>> _link;
    private readonly Socket _game = new(AddressFamily.InterNetwork, SocketType.Dgram, ProtocolType.Udp) { ReceiveBufferSize = 1 << 20, SendBufferSize = 1 << 20 };
    private readonly List<Socket> _web = [];
    private readonly CancellationTokenSource _stop = new();
    private volatile IPEndPoint? _player, _asking;
    private int _open;

    /// <param name="link">The passage, opened again if it was cut. Null when the server is not there.</param>
    public LocalDoor(PassagePort port, Func<CancellationToken, Task<PassageLink?>> link)
    {
        (_port, _link) = (port, link);
        if (OperatingSystem.IsWindows()) _game.IOControl((IOControlCode)(-1744830452), new byte[4], null);
        _game.Bind(new IPEndPoint(IPAddress.Loopback, 0));
        Listen(new IPEndPoint(IPAddress.Loopback, 0));
        // "localhost" is the other one first. Without it everything works, a moment later.
        try { Listen(new IPEndPoint(IPAddress.IPv6Loopback, WebPort)); } catch (SocketException) { }
        port.Other += FromServer;
        _ = Task.Run(FromGameAsync);
    }

    public int WebPort => ((IPEndPoint)_web[0].LocalEndPoint!).Port;
    public int GamePort => ((IPEndPoint)_game.LocalEndPoint!).Port;
    /// <summary>The connections that are open now.</summary>
    public int Open => Volatile.Read(ref _open);
    public long UsedAtMs { get; private set; } = Environment.TickCount64;

    private void Listen(IPEndPoint at)
    {
        var s = new Socket(at.AddressFamily, SocketType.Stream, ProtocolType.Tcp);
        try
        {
            s.Bind(at);
            s.Listen(64);
        }
        catch (SocketException) { s.Dispose(); throw; }
        _web.Add(s);
        _ = Task.Run(async () =>
        {
            while (!_stop.IsCancellationRequested)
            {
                try { _ = CarryAsync(await s.AcceptAsync(_stop.Token)); }
                catch (Exception ex) when (ex is OperationCanceledException or ObjectDisposedException) { return; }
                catch (SocketException) { /* whoever was coming left */ }
            }
        });
    }

    private async Task CarryAsync(Socket here)
    {
        Interlocked.Increment(ref _open);
        UsedAtMs = Environment.TickCount64;
        try
        {
            if (await _link(_stop.Token) is { } link) await PassageBridge.RunAsync(here, link.Begin());
        }
        catch (Exception ex) when (ex is IOException or OperationCanceledException or ObjectDisposedException or SocketException) { /* whoever asked sees the connection closed */ }
        finally
        {
            here.Dispose();
            Interlocked.Decrement(ref _open);
            UsedAtMs = Environment.TickCount64;
        }
    }

    /// <summary>The first step of SNET2 is also how the launcher asks whether the game arrives, while the game may be playing by here.</summary>
    private static bool IsStep(ReadOnlySpan<byte> d, byte step) => d.Length > 3 && d[0] == 0x53 && d[1] == 0x32 && d[2] == step;

    private async Task FromGameAsync()
    {
        var buffer = new byte[65536];
        var any = new IPEndPoint(IPAddress.Any, 0);
        while (!_stop.IsCancellationRequested)
        {
            try
            {
                SocketReceiveFromResult got = await _game.ReceiveFromAsync(buffer.AsMemory(), SocketFlags.None, any, _stop.Token);
                var from = (IPEndPoint)got.RemoteEndPoint;
                if (IsStep(buffer, 1)) _asking = from; else _player = from;
                if (_port.Remote is { } server) _port.Send(server, buffer.AsMemory(0, got.ReceivedBytes));
            }
            catch (Exception ex) when (ex is OperationCanceledException or ObjectDisposedException) { return; }
            catch (SocketException) { /* the game closed its port */ }
        }
    }

    private void FromServer(IPEndPoint from, ReadOnlyMemory<byte> datagram)
    {
        if (!from.Equals(_port.Remote) || (IsStep(datagram.Span, 2) ? _asking : _player) is not { } to) return;
        try { _game.SendTo(datagram.Span, SocketFlags.None, to); }
        catch (Exception ex) when (ex is SocketException or ObjectDisposedException) { /* the game closed its port */ }
    }

    public void Dispose()
    {
        if (_stop.IsCancellationRequested) return;
        _stop.Cancel();
        _port.Other -= FromServer;
        _web.ForEach(s => s.Dispose());
        _game.Dispose();
    }
}
