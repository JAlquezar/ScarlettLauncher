using System.Buffers.Binary;
using System.Diagnostics;
using System.IO.Pipes;
using System.Text;
using System.Text.Json;

namespace ScarlettLauncher.Services;

/// <summary>
/// Zero-NuGet Discord Rich Presence client talking directly to local <c>discord-ipc-0..9</c>
/// named pipes. Silently no-ops if Discord is closed or disabled.
/// </summary>
public sealed class DiscordIpcClient : IDisposable
{
    private const string DefaultAppId = "1315700000000000000";
    private NamedPipeClientStream? _pipe;
    private string _connectedAppId = "";

    public async Task UpdatePresenceAsync(
        bool enabled,
        string? appId,
        string details,
        string state,
        CancellationToken ct = default)
    {
        if (!enabled)
        {
            Clear();
            return;
        }

        string clientId = string.IsNullOrWhiteSpace(appId) ? DefaultAppId : appId.Trim();
        try
        {
            if (_pipe is null || !_pipe.IsConnected || !string.Equals(_connectedAppId, clientId, StringComparison.Ordinal))
            {
                Clear();
                if (!await ConnectAsync(clientId, ct))
                    return;
            }

            if (_pipe is not { IsConnected: true })
                return;

            var payload = new
            {
                cmd = "SET_ACTIVITY",
                args = new
                {
                    pid = Environment.ProcessId,
                    activity = new
                    {
                        details,
                        state,
                        timestamps = new { start = DateTimeOffset.UtcNow.ToUnixTimeSeconds() },
                    },
                },
                nonce = Guid.NewGuid().ToString("N"),
            };

            await SendFrameAsync(_pipe, 1, JsonSerializer.Serialize(payload), ct);
        }
        catch (Exception ex) when (ex is not OperationCanceledException)
        {
            Debug.WriteLine($"[scarlett] Discord IPC skipped: {ex.Message}");
            Clear();
        }
    }

    public void Clear()
    {
        try { _pipe?.Dispose(); } catch { /* ignore */ }
        _pipe = null;
        _connectedAppId = "";
    }

    private async Task<bool> ConnectAsync(string clientId, CancellationToken ct)
    {
        for (int i = 0; i < 10; i++)
        {
            var pipe = new NamedPipeClientStream(".", $"discord-ipc-{i}", PipeDirection.InOut, PipeOptions.Asynchronous);
            try
            {
                await pipe.ConnectAsync(120, ct);
                string handshake = JsonSerializer.Serialize(new { v = 1, client_id = clientId });
                await SendFrameAsync(pipe, 0, handshake, ct);
                _pipe = pipe;
                _connectedAppId = clientId;
                return true;
            }
            catch
            {
                pipe.Dispose();
            }
        }
        return false;
    }

    private static async Task SendFrameAsync(NamedPipeClientStream pipe, int opCode, string json, CancellationToken ct)
    {
        byte[] body = Encoding.UTF8.GetBytes(json);
        byte[] frame = new byte[8 + body.Length];
        BinaryPrimitives.WriteInt32LittleEndian(frame.AsSpan(0, 4), opCode);
        BinaryPrimitives.WriteInt32LittleEndian(frame.AsSpan(4, 4), body.Length);
        Buffer.BlockCopy(body, 0, frame, 8, body.Length);
        await pipe.WriteAsync(frame, ct);
        await pipe.FlushAsync(ct);
    }

    public void Dispose() => Clear();
}
