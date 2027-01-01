using ScarlettLauncher.Services.Joining;
using ScarlettLauncher.Services.Security;

namespace ScarlettLauncher.Services.InGame;

/// <summary>
/// Entering a server from inside the game. It asks the same as the launcher, but one question at a time and without windows: the page of
/// the game shows each one and sends back what the player says.
/// </summary>
public sealed class InGameEntry(IEntrySteps steps)
{
    /// <summary>Times that a server can send the player back with another question.</summary>
    private const int Turns = 6;

    private readonly object _gate = new();
    private TaskCompletionSource<EntryAnswer>? _asked;
    private CancellationTokenSource? _leave;
    private int _number;

    public EntryState State { get; private set; } = new();
    public bool Busy { get { lock (_gate) return _leave is not null; } }

    /// <summary>The player saw how it ended.</summary>
    public void Forget() { if (!Busy) State = new(); }
    public void Fail(string text) { if (!Busy) State = new("failed", Text: text); }

    public void Answer(int number, EntryAnswer answer)
    {
        lock (_gate) { if (number == _number) _asked?.TrySetResult(answer); }
    }
    public void Cancel()
    {
        lock (_gate) { _leave?.Cancel(); _asked?.TrySetCanceled(); }
    }

    public Task<EntryEnd> RunAsync(string address, string server) => RunAsync([(address, server)]);

    /// <summary>The first one that lets the player in. Saying no to one of its questions is not wanting to go to another.</summary>
    public async Task<EntryEnd> RunAsync(IReadOnlyList<(string Address, string Server)> servers)
    {
        var leave = new CancellationTokenSource();
        lock (_gate)
        {
            if (_leave is not null) return EntryEnd.Failed;
            _leave = leave;
        }
        EntryEnd end = EntryEnd.Failed;
        EntryState last = new();
        try
        {
            foreach ((string address, string server) in servers)
            {
                State = new("looking", address, server);
                try { end = await EnterAsync(address, server, leave.Token); }
                catch (OperationCanceledException) when (leave.IsCancellationRequested) { end = EntryEnd.Left; }
                catch (OperationCanceledException) { end = Failed(I18n.F("str.game.no_answer_fmt", State.Server)); }
                catch (Exception ex) { end = Failed(ex.Message); }  // whatever it was, the player reads it in the game
                last = State;
                if (end != EntryEnd.Failed) break;
            }
            return end;
        }
        finally
        {
            State = end == EntryEnd.Left ? new() : last;
            lock (_gate) { _leave = null; _asked = null; }
            leave.Dispose();
        }
    }

    private async Task<EntryEnd> EnterAsync(string address, string server, CancellationToken ct)
    {
        if (await steps.InfoAsync(address, ct) is not { } info) return Failed(steps.WhyNot(address) is { Length: > 0 } known ? known : I18n.F("str.game.no_answer_fmt", server));
        if (!string.IsNullOrWhiteSpace(info.Name)) State = State with { Server = info.Name };

        JoinObstacle why = await steps.ObstacleAsync(address, info, ct);
        if (why == JoinObstacle.GamePortSilent) { if (!(await AskAsync(EntryAsk.Silent, JoinCheck.Explain(why, info), ct)).Yes) return EntryEnd.Left; }
        else if (why != JoinObstacle.None) return Failed(JoinCheck.Explain(why, info));

        string accepted = "";
        if (!string.IsNullOrWhiteSpace(info.RulesText) && !steps.AcceptedRules(address, info.RulesText) && !await AcceptsAsync(info.RulesText)) return EntryEnd.Left;

        string? password = steps.SavedPassword(address);
        bool remember = false;
        if (info.HasPassword && string.IsNullOrEmpty(password) && !await GivesPasswordAsync("")) return EntryEnd.Left;

        if (await steps.ToDownloadAsync(address, info, ct) is { } files)
        {
            EntryAnswer said = await AskAsync(EntryAsk.Download, "", ct, files);
            if (!said.Yes) return EntryEnd.Left;
            if (said.Always) steps.AlwaysDownload(address);
        }

        ExpectedKey expected = steps.KnownKey(address, info);
        string? version = null;
        for (int turn = 0; turn < Turns; ++turn)
        {
            State = State with { Phase = "joining", Ask = EntryAsk.None, Text = "" };
            var attempt = new JoinAttempt(address, State.Server, info, password, expected, version);
            JoinServerResult res = await steps.JoinAsync(attempt, text => State = State with { Phase = "waiting", Text = text }, ct);
            ct.ThrowIfCancellationRequested();
            if (res.Ok)
            {
                if (await steps.EnteredAsync(attempt, res, remember) is { } wrong) return Failed(wrong);
                State = State with { Phase = "inside", Ask = EntryAsk.None, Text = "", Server = res.ServerName };
                return EntryEnd.Inside;
            }
            if (res.Code == ScarlettServerClient.OtherKey)
            {
                if (!(await AskAsync(EntryAsk.OtherKey, res.Message, ct)).Yes) return EntryEnd.Left;
                expected = new ExpectedKey(res.ServerKeyHex, "");
            }
            else if (res is { RulesRequired: true, RulesVersion.Length: > 0 } && version is null)
            {
                string rules = string.IsNullOrWhiteSpace(res.RulesText) ? info.RulesText ?? "" : res.RulesText;
                if (rules != accepted && !await AcceptsAsync(rules)) return EntryEnd.Left;
                await steps.SendRulesAsync(address, res.RulesVersion, ct);
                version = res.RulesVersion;
            }
            else if (res.Code == "wrong_password") { if (!await GivesPasswordAsync(res.Message)) return EntryEnd.Left; }
            else if (res.Code == "gave_up") return EntryEnd.Left;
            else return Failed(res.MissingMods is { Length: > 0 } mods ? I18n.F("str.game.mods_missing_fmt", string.Join(", ", mods.Take(6).Select(m => m.Name))) : res.Message);
        }
        return Failed(I18n.F("str.game.no_answer_fmt", State.Server));

        async Task<bool> AcceptsAsync(string rules)
        {
            if (!(await AskAsync(EntryAsk.Rules, rules, ct)).Yes) return false;
            steps.AcceptRules(address, rules);
            accepted = rules;
            return true;
        }
        async Task<bool> GivesPasswordAsync(string wrong)
        {
            EntryAnswer said = await AskAsync(EntryAsk.Password, wrong, ct);
            (password, remember) = (said.Text, said.Remember);
            return said.Yes;
        }
    }

    private async Task<EntryAnswer> AskAsync(EntryAsk ask, string text, CancellationToken ct, ServerFiles? files = null)
    {
        var asked = new TaskCompletionSource<EntryAnswer>(TaskCreationOptions.RunContinuationsAsynchronously);
        lock (_gate)
        {
            ct.ThrowIfCancellationRequested();
            _asked = asked;
            ++_number;
        }
        State = State with { Phase = "ask", Ask = ask, Text = text, Number = _number, Files = files?.Count ?? 0, Bytes = files?.Bytes ?? 0 };
        EntryAnswer said = await asked.Task;
        State = State with { Phase = "joining", Ask = EntryAsk.None, Text = "", Files = 0, Bytes = 0 };
        return said;
    }

    private EntryEnd Failed(string text)
    {
        State = State with { Phase = "failed", Ask = EntryAsk.None, Text = text };
        return EntryEnd.Failed;
    }
}
