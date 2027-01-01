using ScarlettLauncher.Services.Joining;
using ScarlettLauncher.Services.Security;

namespace ScarlettLauncher.Services.InGame;

public enum EntryAsk { None, Silent, Rules, Password, Download, OtherKey }
public enum EntryEnd { Inside, Failed, Left }

/// <summary>Where an entry asked from the game is. The page draws it as it comes.</summary>
/// <param name="Phase">"" without any, looking, ask, joining, waiting, inside or failed.</param>
/// <param name="Number">Of the question, so that an answer that comes late does not answer the next one.</param>
public sealed record EntryState(string Phase = "", string Address = "", string Server = "", string Text = "", EntryAsk Ask = EntryAsk.None, int Number = 0, int Files = 0, long Bytes = 0);

public sealed record EntryAnswer(bool Yes, bool Always = false, string Text = "", bool Remember = false);

public sealed record JoinAttempt(string Address, string Server, RemoteServerInfo Info, string? Password, ExpectedKey Expected, string? RulesVersion);

/// <summary>What an entry needs from the launcher. The checks use an invented one.</summary>
public interface IEntrySteps
{
    Task<RemoteServerInfo?> InfoAsync(string address, CancellationToken ct);
    /// <summary>Why a server that does not answer cannot be reached, when it is known. Empty when it is not.</summary>
    string WhyNot(string address) => "";
    Task<JoinObstacle> ObstacleAsync(string address, RemoteServerInfo info, CancellationToken ct);
    ExpectedKey KnownKey(string address, RemoteServerInfo info);
    string? SavedPassword(string address);
    bool AcceptedRules(string address, string rules);
    void AcceptRules(string address, string rules);
    Task SendRulesAsync(string address, string version, CancellationToken ct);
    /// <summary>Null when nothing has to be asked: there is nothing new, or the player said that from this server they take everything.</summary>
    Task<ServerFiles?> ToDownloadAsync(string address, RemoteServerInfo info, CancellationToken ct);
    void AlwaysDownload(string address);
    Task<JoinServerResult> JoinAsync(JoinAttempt attempt, Action<string> waiting, CancellationToken ct);
    /// <returns>Why the game could not be given the session, or null when it has it.</returns>
    Task<string?> EnteredAsync(JoinAttempt attempt, JoinServerResult res, bool remember);
}
