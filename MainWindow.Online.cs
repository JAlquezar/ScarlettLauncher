using System.Windows;
using System.Windows.Controls;
using ScarlettLauncher.Services;
using ScarlettLauncher.Services.Passage;
using ScarlettLauncher.Services.Security;

namespace ScarlettLauncher;

public partial class MainWindow
{
    private async void OnRefreshMasterDirectory(object sender, RoutedEventArgs e)
    {
        string masterUrl = TxtMasterUrl.Text.Trim();
        _config.MasterServerUrl = masterUrl;
        ConfigStore.Save(_config);

        if (string.IsNullOrWhiteSpace(masterUrl))
        {
            using var fallbackCts = new CancellationTokenSource(TimeSpan.FromSeconds(5));
            string discovered = await BackendDiscoveryService.ResolveEffectiveBackendUrlAsync(null, fallbackCts.Token);
            if (string.IsNullOrWhiteSpace(discovered))
            {
                _masterServers = Array.Empty<ServerEndpoint>();
                RenderServerCards();
                SetStatus(I18n.T("str.online.master_cleared"));
                return;
            }
            masterUrl = discovered;
        }

        BtnRefreshMaster.IsEnabled = false;
        SetStatus(I18n.T("str.online.master_syncing"));
        try
        {
            using var cts = new CancellationTokenSource(TimeSpan.FromSeconds(8));
            _masterServers = await ScarlettServerClient.FetchMasterDirectoryAsync(masterUrl, cts.Token);
            _newsAt = DateTime.MinValue;
            await RefreshNewsAsync(masterUrl, cts.Token);
            _catalogRunners = await RunnerCatalog.FetchRemoteCatalogAsync(cts.Token, masterUrl);
            _modCatalog = await ModCatalog.FetchRemoteCatalogAsync(cts.Token, masterUrl);
            BackendStatusInfo? st = await BackendDiscoveryService.FetchBackendStatusAsync(masterUrl, cts.Token);
            RenderServerCards();
            RenderCatalogCards();
            RenderModsViews();
            SetStatus(!string.IsNullOrWhiteSpace(st?.GlobalNotice)
                ? $"{I18n.F("str.online.master_synced_fmt", _masterServers.Count)} · {st!.GlobalNotice}"
                : I18n.F("str.online.master_synced_fmt", _masterServers.Count));
        }
        catch (Exception ex) { SetStatus($"{I18n.T("str.online.master_sync_error")}: {ex.Message}"); }
        finally { BtnRefreshMaster.IsEnabled = true; }
    }

    private async void OnProbeServers(object sender, RoutedEventArgs e)
    {
        _onlineCts?.Cancel();
        _onlineCts?.Dispose();
        _onlineCts = new CancellationTokenSource();
        CancellationToken ct = _onlineCts.Token;

        BtnProbeServers.IsEnabled = false;
        SetStatus(I18n.T("str.online.probing"));

        try
        {
            await RefreshServersAsync(() => ServersToAsk, ct);
            RenderServerCards();
            SetStatus(I18n.T("str.online.probed_ok"));
        }
        catch (OperationCanceledException) when (ct.IsCancellationRequested) { /* cancelled */ }
        catch (Exception ex)
        {
            RenderServerCards();
            SetStatus($"{I18n.T("str.online.master_sync_error")}: {ex.Message}");
        }
        finally { BtnProbeServers.IsEnabled = true; }
    }

    /// <param name="toAsk">Looked at when the new list is already here.</param>
    private async Task RefreshServersAsync(Func<IEnumerable<ServerEndpoint>> toAsk, CancellationToken ct)
    {
        _serverCatalog = await OnlineDirectory.FetchRemoteAsync(ct);
        try
        {
            string effectiveMaster = await BackendDiscoveryService.ResolveEffectiveBackendUrlAsync(_config.MasterServerUrl, ct);
            if (!string.IsNullOrWhiteSpace(effectiveMaster))
            {
                _masterServers = await ScarlettServerClient.FetchMasterDirectoryAsync(effectiveMaster, ct);
                await RefreshNewsAsync(effectiveMaster, ct);
            }
        }
        catch (OperationCanceledException) when (ct.IsCancellationRequested) { throw; }
        catch (Exception ex) { AppendLog($"[scarlett] the hub did not give its list, so the one of before stays: {ex.Message}"); }

        foreach ((string id, ServerProbeResult answer) in await ServerBrowserTools.ProbeAllConcurrentAsync(toAsk(), 8, ct))
            _probeResults[id] = answer;
    }

    private void OnServerFilterChanged(object sender, RoutedEventArgs e)
    {
        if (_config is null) return;
        RenderServerCards();
    }

    private void OnServerSortOrRegionChanged(object sender, SelectionChangedEventArgs e)
    {
        if (_config is null || ListServerCards is null) return;
        RenderServerCards();
    }

    private async void OnDirectConnect(object sender, RoutedEventArgs e)
    {
        string addr = TxtDirectIp.Text.Trim();
        if (string.IsNullOrWhiteSpace(addr))
        {
            MessageBox.Show(this, I18n.T("str.online.direct_ip_missing"), "Scarlett Launcher", MessageBoxButton.OK, MessageBoxImage.Warning);
            return;
        }

        string? pass = string.IsNullOrEmpty(PwdDirectPass.Password) ? null : PwdDirectPass.Password;
        await ConnectToScarlettServerAsync(addr, pass, null, ChkDirectRememberPass.IsChecked == true);
    }

    private void OnToggleAddServer(object sender, RoutedEventArgs e)
    {
        bool show = BorderAddServer.Visibility != Visibility.Visible;
        BorderAddServer.Visibility = show ? Visibility.Visible : Visibility.Collapsed;
        if (!show) { TxtServerName.Clear(); TxtServerAddr.Clear(); }
    }

    private void OnSaveCustomServer(object sender, RoutedEventArgs e)
    {
        string name = TxtServerName.Text.Trim();
        string addr = TxtServerAddr.Text.Trim();
        string kind = ComboTag(CmbServerKind, "scarlett-server");
        if (string.IsNullOrWhiteSpace(name) || string.IsNullOrWhiteSpace(addr))
        {
            MessageBox.Show(this, I18n.T("str.online.add_server_invalid"), "Scarlett Launcher", MessageBoxButton.OK, MessageBoxImage.Warning);
            return;
        }

        _config.SavedServers.Add(new ServerEndpoint
        {
            Id = $"custom-{Guid.NewGuid():N}"[..16],
            Name = name,
            Address = addr,
            ProviderKind = kind,
            Region = "Private / Custom",
            Description = $"Endpoint {kind}.",
            IsCustom = true,
        });
        ConfigStore.Save(_config);
        BorderAddServer.Visibility = Visibility.Collapsed;
        TxtServerName.Clear();
        TxtServerAddr.Clear();
        RenderServerCards();
    }

    private void ToggleFavorite(ServerEndpoint srv)
    {
        FavoriteServerEntry? existing = FindFavorite(srv, srv.Address);
        if (existing is not null)
        {
            _config.FavoriteServers.Remove(existing);
            SetStatus(I18n.F("str.online.fav_removed_fmt", srv.Name));
        }
        else
        {
            _config.FavoriteServers.Add(new FavoriteServerEntry { ServerId = srv.Id, Address = srv.Address, Name = srv.Name });
            SetStatus(I18n.F("str.online.fav_added_fmt", srv.Name));
        }
        ConfigStore.Save(_config);
        RenderServerCards();
    }

    private async Task ConnectToScarlettServerAsync(
        string address,
        string? password,
        ServerEndpoint? endpoint,
        bool rememberPassOverride = false,
        bool launchGameAfter = false)
    {
        if (!MayJoinWith(ActiveRunner)) return;
        address = AddressOf(address);
        if (!_joinGate.TryEnter(address, launchGameAfter)) { SetStatus(I18n.T("str.online.already_connecting")); return; }
        bool left = false;
        BtnDirectConnect.IsEnabled = false;
        SetStatus(I18n.F("str.online.connecting_fmt", StreamerPrivacyService.MaskServerAddress(address, _config.StreamerPrivacyMode)));
        try
        {
            FavoriteServerEntry? fav = FindFavorite(endpoint, address);
            bool remember = rememberPassOverride;
            if (string.IsNullOrEmpty(password) && fav is { RememberPassword: true } && !string.IsNullOrWhiteSpace(fav.EncryptedPassword))
                password = CredentialVault.Unprotect(fav.EncryptedPassword);

            if (Passages.IsMistaken(address) && StopsAtTheCode(address)) return;
            using (var opening = new CancellationTokenSource(TimeSpan.FromSeconds(20))) await OpenWayAsync(address, opening.Token);
            if (StopsAtTheCode(address)) return;
            using var cts = new CancellationTokenSource(TimeSpan.FromSeconds(8));
            RemoteServerInfo? info = await ScarlettServerClient.GetServerInfoAsync(address, cts.Token);

            if (info is not null && !await MayEnterAsync(address, info, cts.Token)) return;

            string? rules = !string.IsNullOrWhiteSpace(info?.RulesText) ? info.RulesText : endpoint?.RulesText;
            if (!string.IsNullOrWhiteSpace(rules))
            {
                if (MessageBox.Show(this, $"{rules}\n\n{I18n.T("str.online.rules_accept_prompt")}",
                        info?.Name ?? endpoint?.Name ?? address, MessageBoxButton.YesNo, MessageBoxImage.Information) != MessageBoxResult.Yes)
                {
                    SetStatus(I18n.T("str.online.connect_cancelled"));
                    return;
                }
            }

            bool requiresPass = info?.HasPassword ?? endpoint?.HasPassword ?? false;
            if (requiresPass && string.IsNullOrEmpty(password))
            {
                (string? entered, bool rem) = PromptPassword(info?.Name ?? endpoint?.Name ?? address);
                if (entered is null) { SetStatus(I18n.T("str.online.connect_cancelled")); return; }
                password = entered;
                remember = rem;
            }

            await OfferWebView2Async();

            // Reading the rules or writing the password does not use up the time of the connection.
            using var joinCts = new CancellationTokenSource(TimeSpan.FromSeconds(8));
            ExpectedKey expected = ExpectedKeyOf(address, info);
            string shown = info?.Name ?? endpoint?.Name ?? address;
            JoinServerResult res = await JoinWithDoorAsync(address, shown, password, joinCts.Token, expected);
            if (res.Code == ScarlettServerClient.OtherKey)
            {
                if (!AcceptsOtherKey(shown, res)) { SetStatus(I18n.T("str.online.connect_cancelled")); return; }
                expected = new ExpectedKey(res.ServerKeyHex, "");
                using var keyCts = new CancellationTokenSource(TimeSpan.FromSeconds(8));
                res = await JoinWithDoorAsync(address, shown, password, keyCts.Token, expected);
            }
            if (!res.Ok && res.RulesRequired && !string.IsNullOrWhiteSpace(res.RulesVersion))
            {
                string? promptRules = string.IsNullOrWhiteSpace(res.RulesText) ? rules : res.RulesText;
                if (MessageBox.Show(this, $"{promptRules}\n\n{I18n.T("str.online.rules_accept_prompt")}",
                        info?.Name ?? endpoint?.Name ?? address, MessageBoxButton.YesNo, MessageBoxImage.Information) == MessageBoxResult.Yes)
                {
                    using var rulesCts = new CancellationTokenSource(TimeSpan.FromSeconds(8));
                    await ScarlettServerClient.AcceptRulesAsync(address, _config.Profile.PlayerId, res.RulesVersion, rulesCts.Token);
                    res = await JoinWithDoorAsync(address, shown, password, rulesCts.Token, expected, res.RulesVersion);
                }
                else
                {
                    SetStatus(I18n.T("str.online.connect_cancelled"));
                    return;
                }
            }
            if (res.Code == "gave_up") { SetStatus(res.Message); return; }
            if (!res.Ok)
            {
                if (res.MissingMods is { Length: > 0 })
                {
                    await ShowServerDetailsAsync(endpoint ?? new ServerEndpoint
                    {
                        Id = info?.Id ?? address,
                        Name = info?.Name ?? address,
                        Address = address,
                        ProviderKind = "scarlett-server",
                    });
                }
                if (res.Code == "launcher_update_required") { SetStatus(res.Message); await OfferLauncherUpdateAsync(res.Message); return; }
                if (res.Code == "not_whitelisted" || res.Message.Contains("whitelist", StringComparison.OrdinalIgnoreCase))
                {
                    await OfferWhitelistRequestAsync(address, info?.Name ?? address, res.Message);
                    SetStatus(res.Message);
                    return;
                }
                MessageBox.Show(this, res.Message, "Scarlett Launcher", MessageBoxButton.OK, MessageBoxImage.Warning);
                SetStatus(res.Message);
                return;
            }

            KeepEntered(address, endpoint, info, res, password, remember);
            if (!string.Equals(res.TransportMode, "native-udp", StringComparison.OrdinalIgnoreCase)
                && MenyooCoopHelper.IsMenyooInstalled(ActiveRunner, _config))
            {
                MenyooCoopHelper.SaveRelaySettings(MenyooCoopHelper.MenyooConfigPath(ActiveRunner, _config), _config.Profile.Nickname, res.RelayAddress);
            }

            if (!string.IsNullOrWhiteSpace(res.RoomCode)) TrySetClipboardText(res.RoomCode);
            string shownRelay = StreamerPrivacyService.MaskServerAddress(res.RelayAddress, _config.StreamerPrivacyMode);
            string shownRoom = string.IsNullOrWhiteSpace(res.RoomCode) ? "—" : StreamerPrivacyService.MaskRoomCode(res.RoomCode, _config.StreamerPrivacyMode);
            string statsLine = res.Stats is not null ? I18n.F("str.online.my_short_fmt", res.Stats.Level, res.Stats.Money, res.Stats.Bank) : "—";
            string summary = I18n.F("str.online.connected_body_fmt", res.ServerName, res.TransportMode ?? "native-udp",
                shownRelay, shownRoom,
                statsLine, string.IsNullOrWhiteSpace(res.Motd) ? "—" : res.Motd);
            SetStatus(I18n.F("str.online.connected_status_fmt", res.ServerName));
            RenderServerCards();
            await OnServerSessionJoinedAsync(address, res);
            bool launched = _joinGate.LaunchAfter;
            Leave();  // it is inside: while the message waits for an answer, another server can be asked for
            if (!launched)
                MessageBox.Show(this, summary, res.ServerName, MessageBoxButton.OK, MessageBoxImage.Information);
        }
        catch (Exception ex) { MessageBox.Show(this, ex.Message, "Scarlett Launcher", MessageBoxButton.OK, MessageBoxImage.Error); }
        finally { Leave(); }

        void Leave()
        {
            if (left) return;
            left = true;
            _joinGate.Leave();
            BtnDirectConnect.IsEnabled = true;
        }
    }

    /// <summary>What stays of a server that let the player in: its key, its password if it was asked for, and its place among the last ones.</summary>
    private void KeepEntered(string address, ServerEndpoint? endpoint, RemoteServerInfo? info, JoinServerResult res, string? password, bool remember)
    {
        FavoriteServerEntry? fav = FindFavorite(endpoint, address);
        if (remember || fav is not null)
        {
            if (fav is null)
            {
                fav = new FavoriteServerEntry { ServerId = info?.Id ?? endpoint?.Id ?? address, Address = address, Name = res.ServerName };
                _config.FavoriteServers.Add(fav);
            }
            if (remember && !string.IsNullOrEmpty(password))
            {
                fav.EncryptedPassword = CredentialVault.Protect(password);
                fav.RememberPassword = true;
            }
            fav.LastJoinedUtc = DateTimeOffset.UtcNow;
            if (res.Stats is not null) { fav.LastMoney = res.Stats.Money; fav.LastBank = res.Stats.Bank; fav.LastLevel = res.Stats.Level; }
        }

        if (res.ServerKeyHex.Length > 0) ServerKeys.Remember(_config, address, res.ServerKeyHex);
        else AppendLog($"[scarlett-net] {res.ServerName} is of a version from before (v{info?.ServerVersion}) and does not say its key: the join is signed in the way of then");
        RecordRecentServer(info?.Id ?? endpoint?.Id ?? address, address, res.ServerName, info?.Region ?? endpoint?.Region ?? "—");
        _config.CoopRelayAddress = res.RelayAddress;
        TxtCoopRelayAddr.Text = res.RelayAddress;
        ConfigStore.Save(_config);
        RefreshLastServerCard();
        _activeSessionPassword = password;
        _ = UpdateDiscordPresenceAsync($"Server: {res.ServerName}", res.TransportMode ?? "native-udp");
    }

    private void RecordRecentServer(string serverId, string address, string name, string region)
    {
        _config.RecentServers.RemoveAll(r =>
            r.Address.Equals(address, StringComparison.OrdinalIgnoreCase)
            || (!string.IsNullOrWhiteSpace(serverId) && r.ServerId.Equals(serverId, StringComparison.OrdinalIgnoreCase)));

        _config.RecentServers.Insert(0, new RecentServerEntry
        {
            ServerId = serverId,
            Address = address,
            Name = name,
            Region = region,
            LastJoinedUtc = DateTimeOffset.UtcNow,
        });

        if (_config.RecentServers.Count > 12)
            _config.RecentServers.RemoveRange(12, _config.RecentServers.Count - 12);
    }

    private (string? Password, bool Remember) PromptPassword(string serverName)
    {
        var box = new PasswordBox { Width = 280, Margin = new Thickness(0, 8, 0, 8) };
        var chkRem = new CheckBox { Content = I18n.T("str.online.remember_pass"), IsChecked = true, Margin = new Thickness(0, 0, 0, 12) };
        var okBtn = new Button { Content = I18n.T("str.online.direct_connect"), Style = (Style)FindResource("BtnAccent"), IsDefault = true };
        var cancelBtn = new Button { Content = I18n.T("str.common.cancel"), Style = (Style)FindResource("Btn"), IsCancel = true, Margin = new Thickness(0, 0, 8, 0) };

        var btnRow = new StackPanel { Orientation = Orientation.Horizontal, HorizontalAlignment = HorizontalAlignment.Right };
        btnRow.Children.Add(cancelBtn);
        btnRow.Children.Add(okBtn);

        var root = new StackPanel { Margin = new Thickness(18) };
        root.Children.Add(new TextBlock { Text = I18n.F("str.online.password_prompt_fmt", serverName), Style = (Style)FindResource("H2") });
        root.Children.Add(box);
        root.Children.Add(chkRem);
        root.Children.Add(btnRow);

        var dlg = new Window
        {
            Owner = this,
            Title = "Scarlett Launcher",
            Content = root,
            SizeToContent = SizeToContent.WidthAndHeight,
            WindowStartupLocation = WindowStartupLocation.CenterOwner,
            WindowStyle = WindowStyle.ToolWindow,
            ResizeMode = ResizeMode.NoResize,
            Background = FindBrush("Bg"),
        };
        okBtn.Click += (_, _) => dlg.DialogResult = true;
        box.Focus();
        return dlg.ShowDialog() == true ? (box.Password, chkRem.IsChecked == true) : (null, false);
    }
}
