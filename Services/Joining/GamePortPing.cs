using System.Buffers.Binary;
using System.Diagnostics;
using System.Net;
using System.Net.Sockets;
using System.Security.Cryptography;

namespace ScarlettLauncher.Services.Joining;

/// <param name="Fits">Whether it speaks a version of the network that our plugin speaks too.</param>
public sealed record GamePortAnswer(int Ms, int Protocol, bool Fits);

/// <summary>
/// Asks at the UDP port of the game, which is the road that the game takes: how long it takes, whether it arrives, and which version
/// is there. It is the first step of entering (<c>ClientHello</c>, docs in Snet2Protocol.h), which every server with SNET2 answers to
/// anybody and keeps nothing of.
/// </summary>
public static class GamePortPing
{
    /// <summary>The ones of the plugin: <c>kMinProtocol</c> and <c>kCurrentProtocol</c> in Snet2Protocol.h.</summary>
    public const int OldestProtocol = 3, NewestProtocol = 3;

    private const int AnswerLength = 54, Questions = 3;
    private static readonly TimeSpan Patience = TimeSpan.FromMilliseconds(900);

    /// <returns>Null when nothing comes back.</returns>
    public static async Task<GamePortAnswer?> AskAsync(string host, int port, CancellationToken ct)
    {
        if (string.IsNullOrWhiteSpace(host) || port is < 1 or > 65535) return null;
        try
        {
            IPAddress[] found = await Dns.GetHostAddressesAsync(host, ct);
            if ((found.FirstOrDefault(a => a.AddressFamily == AddressFamily.InterNetwork) ?? found.FirstOrDefault()) is not { } address) return null;
            using var udp = new UdpClient(address.AddressFamily);
            udp.Connect(address, port);

            int best = int.MaxValue, protocol = 0;
            for (int i = 0, lost = 0; i < Questions && lost < 2; i++)
            {
                // With every version, so that one that does not fit answers too and says which one it is.
                if (await OnceAsync(udp, 1, ushort.MaxValue, ct) is not { } answer) { lost++; continue; }
                (best, protocol) = (Math.Min(best, answer.Ms), answer.Protocol);
            }
            if (protocol == 0) return null;
            bool fits = protocol is >= OldestProtocol and <= NewestProtocol
                || (protocol > NewestProtocol && await OnceAsync(udp, OldestProtocol, NewestProtocol, ct) is not null);
            return new(best, protocol, fits);
        }
        catch (SocketException) { return null; }  // no such name, no road, or a port where nobody is
    }

    private static async Task<(int Ms, int Protocol)?> OnceAsync(UdpClient udp, int oldest, int newest, CancellationToken ct)
    {
        byte[] nonce = RandomNumberGenerator.GetBytes(16);
        using var patience = CancellationTokenSource.CreateLinkedTokenSource(ct);
        patience.CancelAfter(Patience);
        long asked = Stopwatch.GetTimestamp();
        try
        {
            await udp.SendAsync(Question(oldest, newest, nonce), patience.Token);
            while (true)
            {
                byte[] d = (await udp.ReceiveAsync(patience.Token)).Buffer;
                if (d.Length != AnswerLength || d[0] != 0x53 || d[1] != 0x32 || d[2] != 2 || !d.AsSpan(6, 16).SequenceEqual(nonce)) continue;
                return (Math.Max(1, (int)Math.Round(Stopwatch.GetElapsedTime(asked).TotalMilliseconds)), BinaryPrimitives.ReadUInt16LittleEndian(d.AsSpan(4)));
            }
        }
        catch (OperationCanceledException) when (!ct.IsCancellationRequested) { return null; }
    }

    public static byte[] Question(int oldest, int newest, ReadOnlySpan<byte> nonce16)
    {
        ReadOnlySpan<byte> tag = "ping"u8;
        var d = new byte[25 + tag.Length];
        (d[0], d[1], d[2], d[3]) = (0x53, 0x32, 1, NewestProtocol);
        BinaryPrimitives.WriteUInt16LittleEndian(d.AsSpan(4), (ushort)oldest);
        BinaryPrimitives.WriteUInt16LittleEndian(d.AsSpan(6), (ushort)newest);
        nonce16[..16].CopyTo(d.AsSpan(8));
        d[24] = (byte)tag.Length;
        tag.CopyTo(d.AsSpan(25));
        return d;
    }
}
