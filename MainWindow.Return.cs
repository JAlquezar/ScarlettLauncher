using ScarlettLauncher.Services;
using ScarlettLauncher.Services.Joining;

namespace ScarlettLauncher;

/// <summary>Going back in by itself after a restart that was announced. The player may be looking at the game, so nothing is asked here.</summary>
public partial class MainWindow
{
    /// <summary>The one of the session that is open, in case it was not kept. Only in memory.</summary>
    private string? _activeSessionPassword;

    /// <returns>False when it is the player who has to do something.</returns>
    private async Task<bool> ReturnAsync(string address, string server)
    {
        SetStatus(I18n.F("str.end.returning_fmt", server));
        foreach (TimeSpan wait in ReturnPlan.Waits())
        {
            await Task.Delay(wait);
            if (_joinGate.Busy || _sessionMonitor.IsActive) return true;  // the player went somewhere else meanwhile
            (ReturnAnswer answer, string why) = await TryReturnAsync(address, server);
            AppendLog($"[scarlett-net] back to {server}: {answer}{(why.Length > 0 ? $" ({why})" : "")}");
            if (answer == ReturnAnswer.Inside) SetStatus(I18n.F("str.end.returned_fmt", server));
            if (answer != ReturnAnswer.NotYet) return answer == ReturnAnswer.Inside;
        }
        return false;
    }

    private async Task<(ReturnAnswer, string)> TryReturnAsync(string address, string server)
    {
        if (!_joinGate.TryEnter(address, launchAfter: false)) return (ReturnAnswer.NotYet, "");
        try
        {
            using var cts = new CancellationTokenSource(TimeSpan.FromSeconds(16));
            await OpenWayAsync(address, cts.Token);
            if (await ScarlettServerClient.GetServerInfoAsync(address, cts.Token) is not { } info) return (ReturnAnswer.NotYet, "");
            JoinObstacle obstacle = JoinCheck.Of(info, await JoinCheck.AskAsync(address, info, cts.Token));
            if (obstacle != JoinObstacle.None) return (obstacle == JoinObstacle.GamePortSilent ? ReturnAnswer.NotYet : ReturnAnswer.No, obstacle.ToString());

            using var joining = new CancellationTokenSource(TimeSpan.FromSeconds(8));
            JoinServerResult res = await JoinWithDoorAsync(address, server, _activeSessionPassword, joining.Token, ExpectedKeyOf(address, info), quiet: true);
            ReturnAnswer answer = ReturnPlan.Judge(res);
            if (answer == ReturnAnswer.Inside) await OnServerSessionJoinedAsync(address, res);
            return (answer, res.Ok ? "" : res.Code ?? res.Message);
        }
        catch (Exception ex) when (ex is System.Net.Http.HttpRequestException or OperationCanceledException or System.Text.Json.JsonException)
        {
            return (ReturnAnswer.NotYet, ex.Message);
        }
        finally { _joinGate.Leave(); }
    }
}
