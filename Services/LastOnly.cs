namespace ScarlettLauncher.Services;

/// <summary>Only the last question matters: a new one leaves the one before it without an answer, also when that one ended long ago.</summary>
public sealed class LastOnly
{
    private CancellationTokenSource? _now;

    /// <summary>The token of the new question. The one before it is cancelled.</summary>
    public CancellationToken Next(TimeSpan within)
    {
        CancellationTokenSource? before = _now;
        _now = new CancellationTokenSource(within);
        if (before is not null)
        {
            before.Cancel();
            before.Dispose();
        }
        return _now.Token;
    }
}
