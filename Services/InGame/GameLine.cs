using System.IO;
using System.IO.Pipes;
using System.Text;

namespace ScarlettLauncher.Services.InGame;

/// <summary>
/// The game that is open asks here: one line of JSON, and one line back. It is not the pipe of the links, which any web page can use.
/// </summary>
public sealed class GameLine : IDisposable
{
    public const string PipeName = "ScarlettLauncher.Game.v1";
    public const int MaxAsked = 64 << 10;
    private static readonly TimeSpan Patience = TimeSpan.FromSeconds(5);

    private readonly CancellationTokenSource _over = new();

    public void Start(Func<string, Task<string>> answer, string name = PipeName) => _ = Task.Run(() => ListenAsync(answer, name, _over.Token));

    private static async Task ListenAsync(Func<string, Task<string>> answer, string name, CancellationToken over)
    {
        while (!over.IsCancellationRequested)
        {
            try
            {
                // Only the programs of this user get in.
                await using var pipe = new NamedPipeServerStream(name, PipeDirection.InOut, 1, PipeTransmissionMode.Byte, PipeOptions.Asynchronous | PipeOptions.CurrentUserOnly);
                await pipe.WaitForConnectionAsync(over);
                using var time = CancellationTokenSource.CreateLinkedTokenSource(over);
                time.CancelAfter(Patience);
                if (await ReadLineAsync(pipe, time.Token) is not { } asked) continue;
                byte[] said = Encoding.UTF8.GetBytes((await answer(asked)).Replace('\n', ' ') + "\n");
                time.CancelAfter(Patience);
                await pipe.WriteAsync(said, time.Token);
                // Closing before the game has read it would lose what is left.
                while (await pipe.ReadAsync(new byte[16], time.Token) > 0) { }
            }
            catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or OperationCanceledException)
            {
                if (over.IsCancellationRequested) return;
                await Task.Delay(50, CancellationToken.None);
            }
        }
    }

    private static async Task<string?> ReadLineAsync(Stream from, CancellationToken ct)
    {
        using var all = new MemoryStream();
        byte[] some = new byte[4096];
        while (all.Length <= MaxAsked)
        {
            int n = await from.ReadAsync(some, ct);
            if (n == 0) return null;
            int end = Array.IndexOf(some, (byte)'\n', 0, n);
            all.Write(some, 0, end < 0 ? n : end);
            if (end >= 0) return Encoding.UTF8.GetString(all.GetBuffer(), 0, (int)all.Length);
        }
        return null;
    }

    public void Dispose() => _over.Cancel();
}
