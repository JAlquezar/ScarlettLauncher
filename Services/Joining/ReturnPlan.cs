namespace ScarlettLauncher.Services.Joining;

public enum ReturnAnswer { Inside, NotYet, No }

/// <summary>Going back into a server that said that it was going to restart.</summary>
public static class ReturnPlan
{
    /// <summary>A server that takes longer than this to open is not restarting.</summary>
    public static readonly TimeSpan Patience = TimeSpan.FromMinutes(10);

    /// <summary>Each time a little later: everybody comes back at the same moment, and it has just opened.</summary>
    public static IEnumerable<TimeSpan> Waits()
    {
        int seconds = 1;
        for (TimeSpan all = TimeSpan.Zero; all < Patience; all += TimeSpan.FromSeconds(seconds), seconds = Math.Min(seconds * 2, 30))
            yield return TimeSpan.FromSeconds(seconds);
    }

    /// <summary>What passes by waiting, told from what only the player can solve.</summary>
    public static ReturnAnswer Judge(JoinServerResult res) =>
        res.Ok ? ReturnAnswer.Inside
        : res.Code is null or "" or "server_full" or "challenge_expired" or "identity_invalid" or "wait_over" ? ReturnAnswer.NotYet : ReturnAnswer.No;
}
