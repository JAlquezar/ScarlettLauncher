using System.Text.Json.Nodes;

namespace ScarlettLauncher.Services.Joining;

/// <param name="CardId">0 without a form.</param>
public sealed record JoinWait(string Ticket, int Version, string Message, int CardId, string Card);

/// <summary>
/// The wait at the door of a server: its resources are deciding. Whoever draws it looks at <see cref="Changed"/>, and leaves here
/// what the player answered; the connection takes it from its own loop.
/// </summary>
public sealed class JoinDoor
{
    /// <summary>What the server takes from a form, with some room for the rest of the request.</summary>
    public const int MaxAnswerBytes = 16 << 10;

    private readonly object _gate = new();
    private readonly CancellationTokenSource _wake = new();
    private (int Card, JsonObject Data)? _answer;

    /// <summary>In the thread of the connection.</summary>
    public event Action<JoinWait>? Changed;
    public bool GaveUp { get; private set; }

    public void Answer(int cardId, JsonObject data) { lock (_gate) _answer = (cardId, data); }
    public void GiveUp() { GaveUp = true; _wake.Cancel(); }

    internal CancellationToken Leaving => _wake.Token;
    internal void Show(JoinWait wait) => Changed?.Invoke(wait);
    internal (int Card, JsonObject Data)? TakeAnswer()
    {
        lock (_gate) { var a = _answer; _answer = null; return a; }
    }
}
