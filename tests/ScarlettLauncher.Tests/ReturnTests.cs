using System.Threading.Channels;
using ScarlettLauncher.Services;
using ScarlettLauncher.Services.Joining;
using Xunit;

namespace ScarlettLauncher.Tests;

/// <summary>A server that says that it restarts: the player goes back in without being asked.</summary>
public sealed class ReturnTests
{
    [Fact]
    public void EachTime_ItWaitsALittleMore_AndNotForEver()
    {
        double[] waits = [.. ReturnPlan.Waits().Select(w => w.TotalSeconds)];
        Assert.Equal([1, 2, 4, 8, 16, 30, 30], waits[..7]);
        Assert.InRange(waits.Sum(), ReturnPlan.Patience.TotalSeconds, ReturnPlan.Patience.TotalSeconds + 60);
    }

    [Theory]
    [InlineData(null, ReturnAnswer.NotYet)]
    [InlineData("server_full", ReturnAnswer.NotYet)]
    [InlineData("challenge_expired", ReturnAnswer.NotYet)]
    [InlineData("wrong_password", ReturnAnswer.No)]
    [InlineData("banned", ReturnAnswer.No)]
    [InlineData("other_key", ReturnAnswer.No)]
    [InlineData("gave_up", ReturnAnswer.No)]
    public void WhatTimeSolves_IsToldFromWhatThePlayerHasToDo(string? code, ReturnAnswer answer) =>
        Assert.Equal(answer, ReturnPlan.Judge(new JoinServerResult(false, "", "", "", "", "", Code: code)));

    [Theory]
    [InlineData("""[{"type":"restart","payload":{"seconds":"60"}}]""", "unknown", true, true)]
    [InlineData("""[{"type":"restart","payload":{"seconds":"0"}}]""", "unknown", true, true)]
    [InlineData("""[{"type":"restart","payload":{"seconds":"60"}},{"type":"restart","payload":{"seconds":"-1"}}]""", "unknown", true, false)]
    [InlineData("[]", "unknown", true, false)]
    [InlineData("""[{"type":"restart","payload":{"seconds":"60"}}]""", "kicked", false, true)]  // it was said, and somebody took the player out before
    public async Task TheLauncher_KnowsWhetherTheRestartWasSaid(string commands, string code, bool canReturn, bool said)
    {
        int asked = 0;
        await using var srv = new FakeServer(_ => Interlocked.Increment(ref asked) == 1
            ? (200, $$"""{"ok":true,"commands":{{commands}}}""") : (401, $$"""{"ok":false,"code":"{{code}}"}"""), []);
        using var monitor = new LiveSessionMonitor { PollInterval = TimeSpan.FromMilliseconds(20) };
        var ended = Channel.CreateUnbounded<SessionEnd>();
        var actions = new List<string>();
        monitor.Ended += end => ended.Writer.TryWrite(end);
        monitor.AdminActionReceived += (type, _) => actions.Add(type);
        monitor.Start(srv.Address, "token", "Vice");
        SessionEnd end = await ended.Reader.ReadAsync().AsTask().WaitAsync(TimeSpan.FromSeconds(10));
        Assert.Equal((canReturn, said), (end.CanReturn, end.RestartWasSaid));
        Assert.Empty(actions);  // it is not an order of the administrators
    }
}
