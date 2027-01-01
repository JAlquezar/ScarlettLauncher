using System.IO;
using System.Windows;
using ScarlettLauncher.Services;

namespace ScarlettLauncher;

public partial class MainWindow
{
    private readonly LiveSessionMonitor _sessionMonitor = new();
    private readonly JoinGate _joinGate = new();
    private string _activeSessionAddress = "";
    private ScarlettSessionFile? _activeSessionFile;
    private string? _activeSessionTemplateZip;
    private string? _activeSessionTemplateSha256;
    private string _activeSessionTemplateSource = "local";

    private void InitializeSessionMonitor()
    {
        _sessionMonitor.AnnouncementReceived += text => Dispatcher.BeginInvoke(() =>
        {
            TxtActiveSessionNotice.Text = $"📢 {text}";
            TxtActiveSessionNotice.Foreground = FindBrush("Ok");
            AppendLog($"[server-announce] {text}");
            SetStatus($"📢 {text}");
        });

        _sessionMonitor.AdminActionReceived += (type, payload) => Dispatcher.BeginInvoke(() =>
        {
            TxtActiveSessionNotice.Text = I18n.F("str.session.admin_action_fmt", type);
            AppendLog($"[scarlett-net] {type}: {payload}");
        });

        _sessionMonitor.Ended += end => Dispatcher.BeginInvoke(async () =>
        {
            (string address, string server) = (_activeSessionAddress, _sessionMonitor.ServerName);
            if (_joinGate.Busy || _sessionMonitor.IsActive)
            {
                // The player is joining again, and that is what ended the session of before.
                AppendLog($"[scarlett-net] session over ({end.Code}) while joining");
                return;
            }
            BorderActiveSession.Visibility = Visibility.Collapsed;
            _activeSessionAddress = "";
            _activeSessionTemplateZip = null;
            _activeSessionTemplateSha256 = null;
            _activeSessionTemplateSource = "local";
            ScarlettNetBridge.ClearSessionFile(ActiveRunner, _config);
            string msg = end.Describe(server);
            SetStatus(msg);
            AppendLog($"[scarlett-net] session over ({end.Code}): {msg}");
            if (end is { CanReturn: true, RestartWasSaid: true } && _config.ReturnAfterRestart && address.Length > 0)
            {
                if (await ReturnAsync(address, server)) return;
                msg = I18n.F("str.end.no_return_fmt", server);
            }
            if (!end.CanReturn || address.Length == 0) MessageBox.Show(this, msg, "Scarlett Launcher", MessageBoxButton.OK, MessageBoxImage.Warning);
            // The game that is open takes the new session by itself.
            else if (Ask($"{msg}\n\n{I18n.T("str.end.return_ask")}", MessageBoxImage.Question)) await ConnectToScarlettServerAsync(address, null, null);
        });

        _sessionMonitor.LeftFromGame += () => Dispatcher.BeginInvoke(() =>
        {
            AppendLog("[scarlett-net] left the server from the menu of the game");
            EndActiveSession();
        });

        _sessionMonitor.ConnectionLost += server => Dispatcher.BeginInvoke(() =>
        {
            TxtActiveSessionNotice.Text = I18n.F("str.session.reconnecting_fmt", server);
            TxtActiveSessionNotice.Foreground = FindBrush("Warn");
            SetStatus(TxtActiveSessionNotice.Text);
        });

        _sessionMonitor.StillLost += (server, minutes) => Dispatcher.BeginInvoke(() =>
        {
            TxtActiveSessionNotice.Text = I18n.F("str.end.silent_fmt", server, minutes);
            TxtActiveSessionNotice.Foreground = FindBrush("Warn");
            SetStatus(TxtActiveSessionNotice.Text);
        });

        _sessionMonitor.Reconnected += server => Dispatcher.BeginInvoke(() =>
        {
            TxtActiveSessionNotice.Text = I18n.F("str.session.reconnected_fmt", server);
            TxtActiveSessionNotice.Foreground = FindBrush("Ok");
            SetStatus(TxtActiveSessionNotice.Text);
        });
    }

    private async Task OnServerSessionJoinedAsync(string address, JoinServerResult res)
    {
        TakeGameChoices();
        string before = _activeSessionAddress;
        _activeSessionAddress = address;
        string pluginStatus = "ScarlettNet.asi (no runner)";
        string? backendUrl = null;
        try
        {
            using var syncCts = new CancellationTokenSource(TimeSpan.FromSeconds(10));
            backendUrl = await BackendDiscoveryService.ResolveEffectiveBackendUrlAsync(_config.MasterServerUrl, syncCts.Token);
            (bool hubUpdated, string hubNetMsg) = await OnlineAssetSyncService.SyncScarlettNetPluginFromBackendAsync(backendUrl, syncCts.Token);
            if (hubUpdated)
                AppendLog($"[scarlett-net] {hubNetMsg}");

            ResolvedSaveTemplate resolvedTpl = await OnlineAssetSyncService.ResolveOnlineSaveTemplateAsync(
                address,
                res.SaveTemplateSha256,
                res.SaveTemplateName,
                ActiveRunner,
                _config,
                backendUrl,
                syncCts.Token);
            _activeSessionTemplateZip = resolvedTpl.ZipPath;
            _activeSessionTemplateSha256 = resolvedTpl.Sha256;
            _activeSessionTemplateSource = resolvedTpl.SourceKind;
        }
        catch (Exception ex)
        {
            AppendLog($"[online-save] asset sync fallback: {ex.Message}");
            _activeSessionTemplateZip = OnlineSaveProfileService.FindDefaultTemplateZip(ActiveRunner, _config);
            _activeSessionTemplateSha256 = null;
            _activeSessionTemplateSource = "local";
        }

        string? sessionFile = null;
        if (LarpInstaller.IsInstalled(ActiveRunner, _config))
        {
            if (!TryDeployPlugin(out pluginStatus)) { _activeSessionAddress = before; return; }
            Services.Passage.Passages.Keep(address);
            (string baseUrl, _, bool away) = Services.Passage.Passages.ForTheGame(address, res.RelayAddress);
            string charModel = CharacterCatalog.NormalizeModelSelection(_config.Profile.CharacterModel);
            _activeSessionFile = new ScarlettSessionFile(
                baseUrl,
                res.ServerName,
                res.SessionToken ?? "",
                _config.Profile.PlayerId,
                _config.Profile.Nickname,
                res.RelayAddress,
                res.RoomCode,
                res.TransportMode ?? "native-udp",
                DateTimeOffset.UtcNow,
                AllowPause: false,
                Language: I18n.CurrentCode,
                CharacterModel: charModel == "auto" ? "" : charModel,
                KeyChat: _config.Keybinds.KeyChat,
                KeyScoreboard: _config.Keybinds.KeyScoreboard,
                KeyCharacter: _config.Keybinds.KeyCharacter,
                KeyShop: _config.Keybinds.KeyShop,
                PadChat: _config.Keybinds.PadChat,
                PadScoreboard: _config.Keybinds.PadScoreboard,
                PadCharacter: _config.Keybinds.PadCharacter,
                PadShop: _config.Keybinds.PadShop,
                PadVoice: _config.Keybinds.PadVoice,
                VoiceEnabled: _config.VoiceEnabled,
                VoicePushToTalk: _config.VoicePushToTalk,
                KeyVoicePtt: _config.Keybinds.KeyVoicePtt,
                KeyVoiceRadio: _config.Keybinds.KeyVoiceRadio,
                VoiceVolume: _config.VoiceVolume,
                VoiceRangeMeters: _config.VoiceRangeMeters,
                StreamerPrivacy: _config.StreamerPrivacyMode,
                HomeGuard: _config.ProtectHomeNetwork,
                ServerKeyHex: res.ServerKeyHex,
                ReturnsAlone: _config.ReturnAfterRestart,
                KeyMenu: _config.Keybinds.KeyMenu,
                ServerAway: away,
                TextSize: _config.TextSize);

            if (res.SessionKeySeed is { } sessionSeed)
                ScarlettNetBridge.WriteSessionKey(ActiveRunner, _config, sessionSeed);
            ScarlettNetBridge.WriteSessionFile(ActiveRunner, _config, _activeSessionFile);
            sessionFile = ScarlettNetBridge.SessionFilePath(ActiveRunner, _config);
            AppendLog($"[scarlett-net] session -> {sessionFile} ({pluginStatus}, lang={I18n.CurrentCode})");
        }

        if (!string.IsNullOrWhiteSpace(res.SessionToken))
            _sessionMonitor.Start(address, res.SessionToken, res.ServerName, sessionFile);

        BorderActiveSession.Visibility = Visibility.Visible;
        TxtActiveSessionTitle.Text = $"{I18n.F("str.session.active_fmt", res.ServerName)} · {pluginStatus}";
        TxtActiveSessionNotice.Text = string.IsNullOrWhiteSpace(res.Motd)
            ? I18n.T("str.session.listening")
            : res.Motd;
        TxtActiveSessionNotice.Foreground = FindBrush("Muted");

        if (_joinGate.LaunchAfter)
        {
            string? dataDirOverride = PrepareActiveSessionDataDirOverride();
            LaunchRunner(_config.ConsoleMode, preload: false, dataDirOverride: dataDirOverride);
        }
    }

    private string? PrepareActiveSessionDataDirOverride()
    {
        if (!_config.UseIsolatedOnlineSave || !ActiveRunner.IsLarpCompatible || string.IsNullOrWhiteSpace(_activeSessionAddress))
            return null;

        OnlineSavePrepResult prep = OnlineSaveProfileService.PrepareIsolatedDataDir(
            ActiveRunner,
            _config,
            _activeSessionAddress,
            forceReseed: false,
            explicitTemplateZip: _activeSessionTemplateZip,
            explicitTemplateSha256: _activeSessionTemplateSha256,
            templateSource: _activeSessionTemplateSource);

        if (prep.SeededFromTemplate)
            AppendLog($"[online-save] seeded isolated profile '{prep.DataDir}' from {prep.TemplateName} (source={prep.SourceKind})");
        else if (prep.MissingTemplateWarning)
            AppendLog("[online-save] WARNING: No 100% online save template found (server, Hub, or local). Story Mode is safe, but pick a 100% backup zip or configure it on the server/Hub.");
        else
            AppendLog($"[online-save] isolated profile active ({prep.SourceKind}) -> {prep.DataDir}");

        return prep.DataDir;
    }

    private void RefreshActiveSessionLanguage() => RefreshActiveSessionConfig();

    internal void RefreshActiveSessionConfig()
    {
        if (_activeSessionFile is null || !LarpInstaller.IsInstalled(ActiveRunner, _config))
            return;
        string charModel = CharacterCatalog.NormalizeModelSelection(_config.Profile.CharacterModel);
        _activeSessionFile = _activeSessionFile with
        {
            PlayerName = _config.Profile.Nickname,
            CharacterModel = charModel == "auto" ? "" : charModel,
            Language = I18n.CurrentCode,
            KeyChat = _config.Keybinds.KeyChat,
            KeyScoreboard = _config.Keybinds.KeyScoreboard,
            KeyCharacter = _config.Keybinds.KeyCharacter,
            KeyShop = _config.Keybinds.KeyShop,
            PadChat = _config.Keybinds.PadChat,
            PadScoreboard = _config.Keybinds.PadScoreboard,
            PadCharacter = _config.Keybinds.PadCharacter,
            PadShop = _config.Keybinds.PadShop,
            PadVoice = _config.Keybinds.PadVoice,
            VoiceEnabled = _config.VoiceEnabled,
            VoicePushToTalk = _config.VoicePushToTalk,
            KeyVoicePtt = _config.Keybinds.KeyVoicePtt,
            KeyVoiceRadio = _config.Keybinds.KeyVoiceRadio,
            VoiceVolume = _config.VoiceVolume,
            VoiceRangeMeters = _config.VoiceRangeMeters,
            HomeGuard = _config.ProtectHomeNetwork,
            ReturnsAlone = _config.ReturnAfterRestart,
            KeyMenu = _config.Keybinds.KeyMenu,
            StreamerPrivacy = _config.StreamerPrivacyMode,
            TextSize = _config.TextSize,
            WrittenUtc = DateTimeOffset.UtcNow,
        };
        try { ScarlettNetBridge.WriteSessionFile(ActiveRunner, _config, _activeSessionFile); }
        catch { /* non-fatal if runner just exited */ }
    }

    private async Task ConnectAndPlayServerAsync(ServerEndpoint srv)
    {
        if (BtnConnectAndPlay is not null)
            BtnConnectAndPlay.IsEnabled = false;

        try
        {
            string normalizedAddr = ScarlettServerClient.NormalizeBaseUrl(srv.Address);
            ModpackProfile? linkedPack = _config.Modpacks.FirstOrDefault(p =>
                !string.IsNullOrWhiteSpace(p.LinkedServerAddress)
                && (p.LinkedServerAddress.Equals(srv.Address, StringComparison.OrdinalIgnoreCase)
                    || ScarlettServerClient.NormalizeBaseUrl(p.LinkedServerAddress).Equals(normalizedAddr, StringComparison.OrdinalIgnoreCase)));

            if (linkedPack is not null && LarpInstaller.IsInstalled(ActiveRunner, _config))
            {
                ModpackService.ApplyModpack(linkedPack, ActiveRunner, _config);
                AppendLog($"[modpack] applied '{linkedPack.Name}' for {srv.Name}");
            }

            using var cts = new CancellationTokenSource(TimeSpan.FromMinutes(2));
            RemoteServerInfo? info = await ScarlettServerClient.GetServerInfoAsync(srv.Address, cts.Token);
            if (info?.RequiredMods is { Length: > 0 } && LarpInstaller.IsInstalled(ActiveRunner, _config))
                await EnsureServerModsReadyAsync(srv.Address, info.RequiredMods, cts.Token);

            string? pass = string.IsNullOrEmpty(PwdDirectPass.Password) ? null : PwdDirectPass.Password;
            await ConnectToScarlettServerAsync(
                srv.Address,
                pass,
                srv,
                ChkDirectRememberPass.IsChecked == true,
                launchGameAfter: true);
        }
        catch (Exception ex)
        {
            MessageBox.Show(this, ex.Message, "Scarlett Launcher", MessageBoxButton.OK, MessageBoxImage.Error);
        }
        finally
        {
            if (BtnConnectAndPlay is not null)
                BtnConnectAndPlay.IsEnabled = true;
        }
    }

    private async Task EnsureServerModsReadyAsync(string address, RemoteServerMod[] requiredMods, CancellationToken ct)
    {
        IReadOnlyList<InstalledModRecord> localMods = ModManager.LoadAllMods(ActiveRunner, _config);
        List<RemoteServerMod> pending = requiredMods.Where(m => m.Required).ToList();
        if (pending.Count == 0)
            return;

        string tempDir = Path.Combine(Path.GetTempPath(), "ScarlettPlayMods", Guid.NewGuid().ToString("N")[..8]);
        Directory.CreateDirectory(tempDir);
        BarDetailModProgress.Value = 0;
        BarDetailModProgress.Visibility = Visibility.Visible;

        try
        {
            foreach (RemoteServerMod mod in pending)
            {
                InstalledModRecord? match = FindMatchingLocalMod(mod, localMods);
                ModIntegrityState state = ServerBrowserTools.EvaluateModIntegrity(mod, match, ActiveRunner, _config);
                if (state == ModIntegrityState.ActiveValid) continue;

                if (state == ModIntegrityState.Disabled && match is not null)
                {
                    ModManager.SetModEnabled(match.Id, true, ActiveRunner, _config);
                    continue;
                }

                if (state == ModIntegrityState.ActiveOutdated && match is not null)
                    ModManager.UninstallMod(match.Id, ActiveRunner, _config);

                string fileName = string.IsNullOrWhiteSpace(mod.FileName) ? $"{mod.Id}.zip" : mod.FileName;
                string tempFile = Path.Combine(tempDir, Path.GetFileName(fileName));
                SetStatus(I18n.F("str.online.downloading_mod_fmt", mod.Name));
                var progress = new Progress<double>(p => Dispatcher.Invoke(() => BarDetailModProgress.Value = p));
                await ScarlettServerClient.DownloadServerModAsync(address, mod, tempFile, ct, progress);
                ModManager.ImportLocalMod(tempFile, ActiveRunner, _config, new Progress<string>(msg => AppendLog(msg)));
                localMods = ModManager.LoadAllMods(ActiveRunner, _config);
            }

            RenderModsViews();
            RefreshStatus();
        }
        finally
        {
            BarDetailModProgress.Visibility = Visibility.Collapsed;
            try { if (Directory.Exists(tempDir)) Directory.Delete(tempDir, recursive: true); } catch { /* ignore */ }
        }
    }

    private void OnDisconnectActiveSession(object sender, RoutedEventArgs e) => EndActiveSession();

    private void EndActiveSession()
    {
        _sessionMonitor.Stop();
        Services.Passage.Passages.Keep("");
        _activeSessionFile = null;
        _activeSessionPassword = null;
        ScarlettNetBridge.ClearSessionFile(ActiveRunner, _config);
        BorderActiveSession.Visibility = Visibility.Collapsed;
        _activeSessionAddress = "";
        _activeSessionTemplateZip = null;
        _activeSessionTemplateSha256 = null;
        _activeSessionTemplateSource = "local";
        SetStatus(I18n.T("str.session.disconnected"));
        _ = UpdateDiscordPresenceAsync("Scarlett Launcher", I18n.T("str.discord.idle"));
    }
}
