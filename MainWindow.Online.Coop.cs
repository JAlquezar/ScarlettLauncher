using System.IO;
using System.Text;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Media;
using ScarlettLauncher.Services;

namespace ScarlettLauncher;

public partial class MainWindow
{
    private readonly LocalRelayHost _relayHost = new();
    private readonly StringBuilder _relayLog = new();
    private IReadOnlyList<ServerEndpoint> _serverCatalog = OnlineDirectory.LoadLocalOrBuiltIn();
    private IReadOnlyList<ServerEndpoint> _masterServers = Array.Empty<ServerEndpoint>();
    /// <summary>The ones that the player wrote, and with the setting on the ones of the hub too.</summary>
    private IEnumerable<ServerEndpoint> ServersToAsk => _config.PingServers ? AllServers : AllServers.Where(s => s.IsCustom);

    private readonly Dictionary<string, ServerProbeResult> _probeResults = new(StringComparer.OrdinalIgnoreCase);
    private CancellationTokenSource? _onlineCts;
    private bool _suppressOnlineUi;

    private IReadOnlyList<ServerEndpoint> AllServers
    {
        get
        {
            var merged = OnlineDirectory.Merge(_masterServers, _serverCatalog, ofThePlayer: false);
            return _config is null ? merged : OnlineDirectory.Merge(merged, _config.SavedServers);
        }
    }

    private async Task InitializeOnlineAsync()
    {
        _relayHost.Line += line => Dispatcher.BeginInvoke(() => AppendRelayLog(line));
        _relayHost.Exited += code => Dispatcher.BeginInvoke(() => OnRelayExited(code));

        TxtCoopNick.Text = _config.CoopNickname;
        TxtCoopRelayAddr.Text = string.IsNullOrWhiteSpace(_config.CoopRelayAddress) ? "127.0.0.1:27019" : _config.CoopRelayAddress;
        TxtCoopRelayPort.Text = (_config.CoopRelayPort > 0 ? _config.CoopRelayPort : 27019).ToString();
        TxtMasterUrl.Text = _config.MasterServerUrl;

        TxtProfileNick.Text = _config.Profile.Nickname;
        TxtProfileBio.Text = _config.Profile.Bio;
        TxtProfileId.Text = $"ID: {_config.Profile.PlayerId[..Math.Min(8, _config.Profile.PlayerId.Length)]}";
        SelectCombo(CmbAvatarColor, _config.Profile.AvatarColor);
        UpdateAvatarPreview();
        PopulateCharacterAndOnlineSaveUi();
        InitializeOnlineKeybindsUi();

        InitializeServerList();
        RefreshOnlineView();

        _onlineCts?.Cancel();
        _onlineCts?.Dispose();
        _onlineCts = new CancellationTokenSource();
        CancellationToken ct = _onlineCts.Token;

        try
        {
            _serverCatalog = await OnlineDirectory.FetchRemoteAsync(ct);
            string effectiveMaster = await BackendDiscoveryService.ResolveEffectiveBackendUrlAsync(_config.MasterServerUrl, ct);
            if (!string.IsNullOrWhiteSpace(effectiveMaster))
            {
                _masterServers = await ScarlettServerClient.FetchMasterDirectoryAsync(effectiveMaster, ct);
                ServersLooked(failed: false);
                await RefreshNewsAsync(effectiveMaster, ct);
                BackendStatusInfo? st = await BackendDiscoveryService.FetchBackendStatusAsync(effectiveMaster, ct);
                if (!string.IsNullOrWhiteSpace(st?.GlobalNotice))
                    SetStatus(st!.GlobalNotice);
                (bool netSynced, string netSyncMsg) = await OnlineAssetSyncService.SyncScarlettNetPluginFromBackendAsync(effectiveMaster, ct);
                if (netSynced)
                    AppendLog($"[scarlett-net] {netSyncMsg}");
            }
            ServersLooked(failed: false);

            Dictionary<string, ServerProbeResult> probed = await ServerBrowserTools.ProbeAllConcurrentAsync(ServersToAsk, 6, ct);
            foreach (var kv in probed)
                _probeResults[kv.Key] = kv.Value;
            RenderServerCards();
        }
        catch (OperationCanceledException) { /* cancelled on close */ }
        catch (Exception ex)
        {
            AppendLog($"[scarlett] server directory sync skipped: {ex.Message}");
            ServersLooked(failed: _masterServers.Count == 0);
        }
    }

    private void RefreshOnlineView()
    {
        if (TxtCoopMenyooStatus is null)
            return;

        RunnerProfile active = ActiveRunner;
        bool menyooInstalled = MenyooCoopHelper.IsMenyooInstalled(active, _config);
        string? relayExe = MenyooCoopHelper.FindRelayExe(active, _config);

        TxtCoopMenyooStatus.Text = I18n.T(menyooInstalled
            ? (relayExe is not null ? "str.online.coop_ready" : "str.online.coop_no_relay")
            : "str.online.coop_missing");
        BtnQuickInstallMenyoo.Visibility = menyooInstalled ? Visibility.Collapsed : Visibility.Visible;

        bool running = _relayHost.IsRunning;
        BtnStartRelay.IsEnabled = !running && relayExe is not null;
        BtnStopRelay.IsEnabled = running;
        RenderServerCards();
    }

    private void OnOnlineSubTab(object sender, RoutedEventArgs e)
    {
        if (PanelOnlineCoop is null || PanelOnlineServers is null || PanelOnlineProfile is null)
            return;

        static Visibility If(bool? shown) => shown == true ? Visibility.Visible : Visibility.Collapsed;
        PanelOnlineCoop.Visibility = If(TabOnlineCoop.IsChecked);
        PanelOnlineProfile.Visibility = If(TabOnlineProfile.IsChecked);
        PanelOnlineServers.Visibility = PanelServerTools.Visibility = If(TabOnlineServers.IsChecked);
        if (TabOnlineServers.IsChecked == true) RenderServerCards();
    }

    private void OnAvatarColorChanged(object sender, SelectionChangedEventArgs e) => UpdateAvatarPreview();

    private void UpdateAvatarPreview()
    {
        if (_config is null || BorderAvatarPreview is null || TxtAvatarInitials is null)
            return;

        string hex = ComboTag(CmbAvatarColor, _config.Profile.AvatarColor);
        try { BorderAvatarPreview.Background = new SolidColorBrush((Color)ColorConverter.ConvertFromString(hex)); }
        catch { BorderAvatarPreview.Background = FindBrush("Scarlet"); }

        string nick = (TxtProfileNick?.Text ?? _config.Profile.Nickname).Trim();
        TxtAvatarInitials.Text = nick.Length >= 2 ? nick[..2].ToUpperInvariant() : (nick.Length == 1 ? nick.ToUpperInvariant() : "PL");
    }

    private void OnSaveProfile(object sender, RoutedEventArgs e)
    {
        string nick = TxtProfileNick.Text.Trim();
        _config.Profile.Nickname = string.IsNullOrWhiteSpace(nick) ? "Player" : nick;
        _config.Profile.Bio = TxtProfileBio.Text.Trim();
        _config.Profile.AvatarColor = ComboTag(CmbAvatarColor, "#E23B4E");
        _config.Profile.CharacterModel = ComboTag(CmbCharacterModel, "auto");
        _config.CoopNickname = _config.Profile.Nickname;
        TxtCoopNick.Text = _config.CoopNickname;
        ConfigStore.Save(_config);
        UpdateAvatarPreview();
        if (_activeSessionFile is not null)
        {
            string charModel = CharacterCatalog.NormalizeModelSelection(_config.Profile.CharacterModel);
            _activeSessionFile = _activeSessionFile with
            {
                PlayerName = _config.Profile.Nickname,
                CharacterModel = charModel == "auto" ? "" : charModel,
                Language = I18n.CurrentCode,
                WrittenUtc = DateTimeOffset.UtcNow,
            };
            try { ScarlettNetBridge.WriteSessionFile(ActiveRunner, _config, _activeSessionFile); } catch { /* ignore */ }
        }
        SetStatus(I18n.T("str.online.profile_saved"));
    }

    private void PopulateCharacterAndOnlineSaveUi()
    {
        if (CmbCharacterModel is null || ChkIsolatedOnlineSave is null || TxtOnlineSaveStatus is null)
            return;

        _suppressOnlineUi = true;
        CmbCharacterModel.Items.Clear();
        foreach (CharacterPreset preset in CharacterCatalog.BuiltInPresets)
        {
            CmbCharacterModel.Items.Add(new ComboBoxItem
            {
                Content = CharacterCatalog.ResolveLabel(preset, I18n.CurrentCode),
                Tag = preset.ModelHash,
            });
        }
        string saved = CharacterCatalog.NormalizeModelSelection(_config.Profile.CharacterModel);
        SelectCombo(CmbCharacterModel, saved);
        if (CmbCharacterModel.SelectedIndex < 0 && CmbCharacterModel.Items.Count > 0)
            CmbCharacterModel.SelectedIndex = 0;

        ChkIsolatedOnlineSave.IsChecked = _config.UseIsolatedOnlineSave;
        if (ChkAlwaysFreshOnlineSave is not null)
            ChkAlwaysFreshOnlineSave.IsChecked = _config.AlwaysFreshOnlineSave;
        string? detectedZip = OnlineSaveProfileService.FindDefaultTemplateZip(ActiveRunner, _config);
        TxtOnlineSaveStatus.Text = detectedZip is not null
            ? I18n.F("str.online.save_template_fmt", Path.GetFileName(detectedZip))
            : I18n.T("str.online.save_template_none");
        _suppressOnlineUi = false;
    }

    private void OnToggleAlwaysFreshOnlineSave(object sender, RoutedEventArgs e)
    {
        if (_suppressOnlineUi || !IsLoaded || ChkAlwaysFreshOnlineSave is null)
            return;
        _config.AlwaysFreshOnlineSave = ChkAlwaysFreshOnlineSave.IsChecked == true;
        ConfigStore.Save(_config);
    }

    private void OnResetOnlineSave(object sender, RoutedEventArgs e)
    {
        if (string.IsNullOrWhiteSpace(_activeSessionAddress))
        {
            SetStatus(I18n.T("str.online.reset_save_no_session"));
            return;
        }
        OnlineSaveProfileService.ResetIsolatedOnlineSave(ActiveRunner, _config, _activeSessionAddress);
        SetStatus(I18n.T("str.online.reset_save_done"));
        AppendLog($"[online-save] reset isolated online saves for {_activeSessionAddress}");
    }

    private void OnCharacterModelChanged(object sender, SelectionChangedEventArgs e)
    {
        if (_suppressOnlineUi || !IsLoaded)
            return;
        _config.Profile.CharacterModel = ComboTag(CmbCharacterModel, "auto");
        ConfigStore.Save(_config);
    }

    private void OnToggleIsolatedOnlineSave(object sender, RoutedEventArgs e)
    {
        if (_suppressOnlineUi || !IsLoaded)
            return;
        _config.UseIsolatedOnlineSave = ChkIsolatedOnlineSave.IsChecked == true;
        ConfigStore.Save(_config);
    }

    private void OnPickOnlineSaveTemplate(object sender, RoutedEventArgs e)
    {
        var dlg = new Microsoft.Win32.OpenFileDialog
        {
            Title = I18n.T("str.online.pick_save_title"),
            Filter = "Save backup (*.zip)|*.zip",
        };
        if (dlg.ShowDialog(this) != true)
            return;

        _config.OnlineSaveTemplateZip = dlg.FileName;
        ConfigStore.Save(_config);
        PopulateCharacterAndOnlineSaveUi();
    }

    private FavoriteServerEntry? FindFavorite(ServerEndpoint? srv, string address) =>
        _config.FavoriteServers.FirstOrDefault(f =>
            (srv is not null && !string.IsNullOrWhiteSpace(srv.Id) && f.ServerId.Equals(srv.Id, StringComparison.OrdinalIgnoreCase))
            || f.Address.Equals(address, StringComparison.OrdinalIgnoreCase));

    private string[] InstalledModTokens()
    {
        var tokens = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        foreach (InstalledModRecord m in ModManager.LoadAllMods(ActiveRunner, _config).Where(x => x.Enabled))
        {
            if (!string.IsNullOrWhiteSpace(m.Id)) tokens.Add(m.Id);
            if (!string.IsNullOrWhiteSpace(m.Name)) tokens.Add(m.Name);
            foreach (string rel in m.Files)
            {
                string fname = Path.GetFileName(rel);
                if (!string.IsNullOrWhiteSpace(fname))
                {
                    tokens.Add(fname);
                    tokens.Add(Path.GetFileNameWithoutExtension(fname));
                }
            }
        }
        return tokens.ToArray();
    }

    private async void OnQuickInstallMenyoo(object sender, RoutedEventArgs e)
    {
        ModCatalogEntry? menyoo = _modCatalog.FirstOrDefault(m => m.Id.Equals("menyoo-dx12", StringComparison.OrdinalIgnoreCase))
            ?? ModCatalog.BuiltInMods().FirstOrDefault(m => m.Id == "menyoo-dx12");

        if (menyoo is not null)
        {
            await InstallCatalogModAsync(menyoo);
            RefreshOnlineView();
        }
    }

    private void OnSaveCoopSettings(object sender, RoutedEventArgs e)
    {
        _config.CoopNickname = TxtCoopNick.Text.Trim();
        _config.CoopRelayAddress = TxtCoopRelayAddr.Text.Trim();
        if (int.TryParse(TxtCoopRelayPort.Text.Trim(), out int port) && port is >= 1024 and <= 65535)
            _config.CoopRelayPort = port;
        ConfigStore.Save(_config);

        RunnerProfile active = ActiveRunner;
        if (MenyooCoopHelper.IsMenyooInstalled(active, _config))
        {
            string iniPath = MenyooCoopHelper.MenyooConfigPath(active, _config);
            MenyooCoopHelper.SaveRelaySettings(iniPath, _config.CoopNickname, _config.CoopRelayAddress);
            AppendLog($"[scarlett] menyooConfig.ini actualizado: relay={_config.CoopRelayAddress}");
        }

        SetStatus(I18n.T("str.online.coop_saved"));
    }

    private void OnStartRelay(object sender, RoutedEventArgs e)
    {
        string? relayExe = MenyooCoopHelper.FindRelayExe(ActiveRunner, _config);
        if (relayExe is null)
        {
            MessageBox.Show(this, I18n.T("str.online.relay_not_found"), "Scarlett Launcher", MessageBoxButton.OK, MessageBoxImage.Information);
            return;
        }

        if (!int.TryParse(TxtCoopRelayPort.Text.Trim(), out int port) || port < 1024 || port > 65535)
            port = 27019;

        _config.CoopRelayPort = port;
        ConfigStore.Save(_config);

        try
        {
            _relayLog.Clear();
            RelayLogBox.Clear();
            _relayHost.Start(relayExe, port);
            TxtRelayStatus.Text = I18n.F("str.online.relay_listening_fmt", port);
            AppendRelayLog($"[scarlett] relay started on port {port}");
            SetStatus(I18n.F("str.online.relay_on_fmt", port));
            RefreshOnlineView();
        }
        catch (Exception ex) { MessageBox.Show(this, ex.Message, "Scarlett Launcher", MessageBoxButton.OK, MessageBoxImage.Error); }
    }

    private void OnStopRelay(object sender, RoutedEventArgs e)
    {
        _relayHost.Stop();
        TxtRelayStatus.Text = I18n.T("str.online.relay_stopping");
    }

    private void OnRelayExited(int? code)
    {
        TxtRelayStatus.Text = I18n.F("str.online.relay_stopped_fmt", code?.ToString() ?? "—");
        AppendRelayLog($"[scarlett] relay exited ({code})");
        RefreshOnlineView();
    }

    private void AppendRelayLog(string line)
    {
        _relayLog.AppendLine(line);
        if (_relayLog.Length > 40_000)
        {
            string s = _relayLog.ToString();
            _relayLog.Clear();
            _relayLog.Append(s[^20_000..]);
        }
        RelayLogBox.Text = _relayLog.ToString();
        RelayLogBox.ScrollToEnd();
    }

    private void OnCopyRelayAddress(object sender, RoutedEventArgs e)
    {
        string addr = TxtCoopRelayAddr.Text.Trim();
        if (!string.IsNullOrEmpty(addr))
        {
            TrySetClipboardText(addr);
            SetStatus(I18n.F("str.online.copied_fmt", addr));
        }
    }
}
