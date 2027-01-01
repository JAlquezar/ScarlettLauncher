using System.IO;
using System.Security.Cryptography;
using System.Text;
using System.Text.Json;
using System.Windows.Threading;
using ScarlettLauncher.Services;
using ScarlettLauncher.Services.InGame;
using ScarlettLauncher.Services.Joining;
using ScarlettLauncher.Services.Passage;
using ScarlettLauncher.Services.Security;

namespace ScarlettLauncher;

/// <summary>What the page inside the game asks for. The identity of the player is only here, so here is where a server is entered.</summary>
public partial class MainWindow
{
    private static readonly TimeSpan GameListIsOld = TimeSpan.FromSeconds(60);

    private readonly GameLine _gameLine = new();
    private readonly Dictionary<string, ServerEndpoint> _gameExtras = new(StringComparer.OrdinalIgnoreCase);
    private readonly HashSet<string> _rulesAccepted = new(StringComparer.Ordinal);
    private InGameEntry? _gameEntryOrNull;
    private InGameEntry GameEntry => _gameEntryOrNull ??= new InGameEntry(new EntrySteps(this));
    private bool _gameLooking;
    private DateTime _gameLookedAt = DateTime.MinValue;
    private int _gameListNumber;
    private string _gameList = "";

    internal void StartGameLine()
    {
        TakeGameChoices();
        _gameLine.Start(line => Dispatcher.InvokeAsync(() => AnswerGame(line), DispatcherPriority.Normal).Task, LauncherProfile.Own(GameLine.PipeName));
        Closed += (_, _) => _gameLine.Dispose();
    }

    private string AnswerGame(string line)
    {
        try { return GameOrder.Parse(line) is { } order ? AnswerGame(order) : "{}"; }
        catch (Exception ex)
        {
            AppendLog($"[in-game] {ex.GetType().Name}: {ex.Message}");
            return "{}";
        }
    }

    private string AnswerGame(GameOrder order)
    {
        List<string>? took = null;
        switch (order.Do)
        {
            case "refresh": _ = LookForGameAsync(); break;
            case "favorite": TurnGameFavorite(order.Address); break;
            case "enter" when order.Address.Length > 0: _ = EnterFromGameAsync(order, [(AddressOf(order.Address), order.Name.Length > 0 ? order.Name : AddressOf(order.Address))]); break;
            case "quick": _ = QuickFromGameAsync(order); break;
            case "answer": GameEntry.Answer(order.Number, new EntryAnswer(order.Yes, order.Always, order.Text, order.Remember)); break;
            case "cancel": if (GameEntry.Busy) GameEntry.Cancel(); else GameEntry.Forget(); break;
            case "set": took = TakeGameSettings(order.Values); break;
        }
        if (order.Seen >= 0 && !_gameLooking && DateTime.UtcNow - _gameLookedAt > GameListIsOld) _ = LookForGameAsync();
        JsonElement? fresh = ListForGame(order.Seen);
        return JsonSerializer.Serialize(new
        {
            number = _gameListNumber,
            list = fresh?.GetProperty("list"),
            news = fresh?.GetProperty("news"),
            looking = _gameLooking,
            entry = GameEntry.State,
            here = _activeSessionAddress,
            took,
            settings = GameSettings.Of(_config, I18n.CurrentCode),
        }, ServerRows.Options);
    }

    private List<ServerEndpoint> GameServers() => ServerRows.All(AllServers, _config, _gameExtras);

    /// <summary>The servers and the news. Null when the game already has them.</summary>
    private JsonElement? ListForGame(int seen)
    {
        if (seen < 0) return null;
        string now = JsonSerializer.Serialize(new { list = ServerRows.Of(GameServers(), _config, _probeResults), news = HubNews.In(_news, I18n.CurrentCode) }, ServerRows.Options);
        if (now != _gameList) { _gameList = now; ++_gameListNumber; }
        if (seen == _gameListNumber) return null;
        using JsonDocument doc = JsonDocument.Parse(now);
        return doc.RootElement.Clone();
    }

    private async Task LookForGameAsync()
    {
        if (_gameLooking) return;
        _gameLooking = true;
        try
        {
            using var cts = new CancellationTokenSource(TimeSpan.FromSeconds(30));
            await RefreshServersAsync(_config.PingServers ? GameServers : () => GameServers().Where(s => s.IsCustom), cts.Token);
        }
        catch (Exception ex) when (ex is System.Net.Http.HttpRequestException or OperationCanceledException or JsonException or IOException)
        {
            AppendLog($"[in-game] the list of servers: {ex.Message}");
        }
        finally
        {
            (_gameLooking, _gameLookedAt) = (false, DateTime.UtcNow);
            RenderServerCards();
        }
    }

    private void TurnGameFavorite(string address)
    {
        if (GameServers().FirstOrDefault(s => QuickPlay.SameAddress(s.Address, address)) is { } server) ToggleFavorite(server);
    }

    private async Task QuickFromGameAsync(GameOrder order)
    {
        if (GameEntry.Busy) return;
        if (_probeResults.Count == 0) await LookForGameAsync();
        List<ServerEndpoint> picks = QuickPlay.Pick(GameServers(), _probeResults, _activeSessionAddress);
        if (picks.Count == 0) { GameEntry.Fail(I18n.T("str.game.quick_none")); return; }
        await EnterFromGameAsync(order, [.. picks.Select(s => (s.Address, s.Name))]);
    }

    private async Task EnterFromGameAsync(GameOrder order, IReadOnlyList<(string Address, string Server)> servers)
    {
        if (GameEntry.Busy) return;
        if (OtherPortOf(order.Mods) is { } port) { GameEntry.Fail(I18n.F("str.game.other_port_fmt", port, ActiveRunner.Name)); return; }
        if (!_joinGate.TryEnter(servers[0].Address, launchAfter: false)) { GameEntry.Fail(I18n.T("str.online.already_connecting")); return; }
        try
        {
            EntryEnd end = await GameEntry.RunAsync(servers);
            AppendLog($"[in-game] {servers[0].Server}{(servers.Count > 1 ? $" and {servers.Count - 1} more" : "")}: {end}{(end == EntryEnd.Failed ? $" ({GameEntry.State.Text.Split('\n')[0]})" : "")}");
        }
        finally { _joinGate.Leave(); }
    }

    /// <summary>The port whose game is asking, when it is not the chosen one: the session would go to a folder that nobody is reading.</summary>
    private string? OtherPortOf(string mods)
    {
        if (mods.Length == 0 || Same(ActiveRunner)) return null;
        return AllRunners.FirstOrDefault(Same)?.Name;
        bool Same(RunnerProfile r) => Path.TrimEndingDirectorySeparator(Path.GetFullPath(ScarlettNetBridge.ModsDirectory(r, _config))).Equals(Path.TrimEndingDirectorySeparator(Path.GetFullPath(mods)), StringComparison.OrdinalIgnoreCase);
    }

    private List<string> TakeGameSettings(Dictionary<string, string> values)
    {
        List<string> took = GameSettings.Apply(_config, values);
        if (took.Count > 0) ShowGameSettings();
        return took;
    }

    /// <summary>What was changed inside the game while this was closed.</summary>
    private void TakeGameChoices()
    {
        if (GameSettings.TakeFile(_config, ScarlettNetBridge.ModsDirectory(ActiveRunner, _config))) ShowGameSettings();
    }

    private void ShowGameSettings()
    {
        ConfigStore.Save(_config);
        if (I18n.BuiltInCodes.Contains(_config.Language) && _config.Language != I18n.CurrentCode)
        {
            I18n.Apply(_config.Language);
            PopulateLanguageSelector();
        }
        RefreshActiveSessionConfig();
        InitializeOnlineKeybindsUi();
        InitializeUxProFeatures();
    }

    private static string RulesMark(string address, string rules) => ScarlettServerClient.NormalizeBaseUrl(address) + "|" + Convert.ToHexString(SHA256.HashData(Encoding.UTF8.GetBytes(rules)));

    /// <summary>In the thread of the window, like everything that reads the settings.</summary>
    private sealed class EntrySteps(MainWindow w) : IEntrySteps
    {
        private static readonly TimeSpan Patience = TimeSpan.FromSeconds(8);

        public async Task<RemoteServerInfo?> InfoAsync(string address, CancellationToken ct)
        {
            await w.OpenWayAsync(address, ct);
            return await ScarlettServerClient.GetServerInfoAsync(address, ct);
        }
        public string WhyNot(string address) => Passages.IsMistaken(address) ? I18n.T("str.invite.mistake") : Passages.Explain(address);
        public async Task<JoinObstacle> ObstacleAsync(string address, RemoteServerInfo info, CancellationToken ct) => JoinCheck.Of(info, await JoinCheck.AskAsync(address, info, ct));
        public ExpectedKey KnownKey(string address, RemoteServerInfo info) => w.ExpectedKeyOf(address, info);
        public string? SavedPassword(string address) =>
            w.FindFavorite(null, address) is { RememberPassword: true, EncryptedPassword.Length: > 0 } fav ? CredentialVault.Unprotect(fav.EncryptedPassword) : null;
        public bool AcceptedRules(string address, string rules) => w._rulesAccepted.Contains(RulesMark(address, rules));
        public void AcceptRules(string address, string rules) => w._rulesAccepted.Add(RulesMark(address, rules));
        public Task SendRulesAsync(string address, string version, CancellationToken ct) => ScarlettServerClient.AcceptRulesAsync(address, w._config.Profile.PlayerId, version, ct);

        public async Task<ServerFiles?> ToDownloadAsync(string address, RemoteServerInfo info, CancellationToken ct)
        {
            if (!w._config.AskBeforeDownloading || w._config.AlwaysDownloadFrom.Contains(ScarlettServerClient.NormalizeBaseUrl(address), StringComparer.OrdinalIgnoreCase)) return null;
            string cache = Path.Combine(ScarlettNetBridge.ModsDirectory(w.ActiveRunner, w._config), ServerFiles.CacheFolder);
            string? manifest = await ScarlettServerClient.GetResourceManifestAsync(address, ct);
            ServerFiles? files = manifest is null ? null : await Task.Run(() => ServerFiles.MissingIn(cache, manifest), ct);
            return files is { Count: 0 } ? null : files ?? new ServerFiles(0, -1);
        }
        public void AlwaysDownload(string address)
        {
            w._config.AlwaysDownloadFrom.Add(ScarlettServerClient.NormalizeBaseUrl(address));
            ConfigStore.Save(w._config);
        }

        public async Task<JoinServerResult> JoinAsync(JoinAttempt a, Action<string> waiting, CancellationToken ct)
        {
            using var time = CancellationTokenSource.CreateLinkedTokenSource(ct);
            time.CancelAfter(Patience);
            return await w.JoinWithDoorAsync(a.Address, a.Server, a.Password, time.Token, a.Expected, a.RulesVersion, quiet: true,
                told: wait => waiting(wait.CardId != 0 ? I18n.T("str.game.door_card") : wait.Message.Length > 0 ? wait.Message : I18n.T("str.online.door_waiting")), leave: ct);
        }

        public async Task<string?> EnteredAsync(JoinAttempt a, JoinServerResult res, bool remember)
        {
            w.KeepEntered(a.Address, null, a.Info, res, a.Password, remember);
            await w.OnServerSessionJoinedAsync(a.Address, res);
            if (w._activeSessionAddress != a.Address) return I18n.T("str.session.plugin_in_use");
            return LarpInstaller.IsInstalled(w.ActiveRunner, w._config) ? null : I18n.T("str.game.no_game");
        }
    }
}
