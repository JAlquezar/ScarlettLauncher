using System.Windows;
using System.Windows.Controls;
using ScarlettLauncher.Services;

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
            _masterServers = Array.Empty<ServerEndpoint>();
            RenderServerCards();
            SetStatus(I18n.T("str.online.master_cleared"));
            return;
        }

        BtnRefreshMaster.IsEnabled = false;
        SetStatus(I18n.T("str.online.master_syncing"));
        try
        {
            using var cts = new CancellationTokenSource(TimeSpan.FromSeconds(8));
            _masterServers = await ScarlettServerClient.FetchMasterDirectoryAsync(masterUrl, cts.Token);
            RenderServerCards();
            SetStatus(I18n.F("str.online.master_synced_fmt", _masterServers.Count));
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
            _serverCatalog = await OnlineDirectory.FetchRemoteAsync(ct);
            if (!string.IsNullOrWhiteSpace(_config.MasterServerUrl))
                _masterServers = await ScarlettServerClient.FetchMasterDirectoryAsync(_config.MasterServerUrl, ct);

            Dictionary<string, ServerProbeResult> probed = await ServerBrowserTools.ProbeAllConcurrentAsync(AllServers, 8, ct);
            foreach (var kv in probed)
                _probeResults[kv.Key] = kv.Value;

            RenderServerCards();
            SetStatus(I18n.T("str.online.probed_ok"));
        }
        catch (OperationCanceledException) { /* cancelled */ }
        finally { BtnProbeServers.IsEnabled = true; }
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
        BtnDirectConnect.IsEnabled = false;
        SetStatus(I18n.F("str.online.connecting_fmt", address));
        try
        {
            FavoriteServerEntry? fav = FindFavorite(endpoint, address);
            bool remember = rememberPassOverride;
            if (string.IsNullOrEmpty(password) && fav is { RememberPassword: true } && !string.IsNullOrWhiteSpace(fav.EncryptedPassword))
                password = CredentialVault.Unprotect(fav.EncryptedPassword);

            using var cts = new CancellationTokenSource(TimeSpan.FromSeconds(8));
            RemoteServerInfo? info = await ScarlettServerClient.GetServerInfoAsync(address, cts.Token);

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

            JoinServerResult res = await ScarlettServerClient.JoinServerAsync(address, _config.Profile, password, InstalledModTokens(), cts.Token);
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
                MessageBox.Show(this, res.Message, "Scarlett Launcher", MessageBoxButton.OK, MessageBoxImage.Warning);
                SetStatus(res.Message);
                return;
            }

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

            RecordRecentServer(info?.Id ?? endpoint?.Id ?? address, address, res.ServerName, info?.Region ?? endpoint?.Region ?? "—");
            _config.CoopRelayAddress = res.RelayAddress;
            TxtCoopRelayAddr.Text = res.RelayAddress;
            ConfigStore.Save(_config);
            RefreshLastServerCard();
            _ = UpdateDiscordPresenceAsync($"Server: {res.ServerName}", res.TransportMode ?? "native-udp");

            if (!string.Equals(res.TransportMode, "native-udp", StringComparison.OrdinalIgnoreCase)
                && MenyooCoopHelper.IsMenyooInstalled(ActiveRunner, _config))
            {
                MenyooCoopHelper.SaveRelaySettings(MenyooCoopHelper.MenyooConfigPath(ActiveRunner, _config), _config.Profile.Nickname, res.RelayAddress);
            }

            if (!string.IsNullOrWhiteSpace(res.RoomCode)) TrySetClipboardText(res.RoomCode);
            string statsLine = res.Stats is not null ? $"Nv.{res.Stats.Level} · ${res.Stats.Money:N0} (Banco ${res.Stats.Bank:N0})" : "—";
            string summary = I18n.F("str.online.connected_body_fmt", res.ServerName, res.TransportMode ?? "native-udp",
                res.RelayAddress, string.IsNullOrWhiteSpace(res.RoomCode) ? "—" : res.RoomCode,
                statsLine, string.IsNullOrWhiteSpace(res.Motd) ? "—" : res.Motd);
            SetStatus(I18n.F("str.online.connected_status_fmt", res.ServerName));
            RenderServerCards();
            OnServerSessionJoined(address, res, launchGameAfter);
            if (!launchGameAfter)
                MessageBox.Show(this, summary, res.ServerName, MessageBoxButton.OK, MessageBoxImage.Information);
        }
        catch (Exception ex) { MessageBox.Show(this, ex.Message, "Scarlett Launcher", MessageBoxButton.OK, MessageBoxImage.Error); }
        finally { BtnDirectConnect.IsEnabled = true; }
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

    private void RenderServerCards()
    {
        if (_config is null || ListServerCards is null) return;

        string tabFilter = RadFilterFavs?.IsChecked == true ? "favs" : (RadFilterRecent?.IsChecked == true ? "recent" : "all");
        string sortMode = ComboTag(CmbServerSort, "favs");
        string region = ComboTag(CmbServerRegion, "");
        IReadOnlyList<ServerEndpoint> all = AllServers;
        List<ServerEndpoint> filtered = ServerBrowserTools.FilterAndSort(
            all, _config, _probeResults, tabFilter, sortMode, region,
            ChkHideLockedServers?.IsChecked == true, TxtServerSearch?.Text ?? "");

        if (TxtServerBrowserMeta is not null)
            TxtServerBrowserMeta.Text = I18n.F("str.online.browser_meta_fmt", filtered.Count, all.Count, _probeResults.Values.Count(p => p.Reachable));

        ListServerCards.Children.Clear();
        foreach (ServerEndpoint srv in filtered)
        {
            _probeResults.TryGetValue(srv.Id, out ServerProbeResult? probe);
            IServerProvider provider = OnlineDirectory.GetProvider(srv.ProviderKind);
            FavoriteServerEntry? fav = FindFavorite(srv, srv.Address);

            var left = new StackPanel { Margin = new Thickness(0, 0, 14, 0) };
            var top = new WrapPanel();
            top.Children.Add(new TextBlock { Text = srv.Name, Style = (Style)FindResource("H2") });
            top.Children.Add(MakePill(provider.DisplayName, FindBrush("Panel2"), FindBrush("Muted")));
            if (fav is { RememberPassword: true }) top.Children.Add(MakePill("🔑", FindBrush("Panel2"), FindBrush("Ok")));
            else if (srv.HasPassword) top.Children.Add(MakePill("🔒", FindBrush("Panel2"), FindBrush("Warn")));
            if (srv.MaxPlayers > 0) top.Children.Add(MakePill($"{srv.PlayersOnline}/{srv.MaxPlayers}", FindBrush("Panel2"), FindBrush("Ok")));
            if (probe is not null) top.Children.Add(MakePill(probe.StatusText, FindBrush("Panel2"), probe.Reachable ? FindBrush("Ok") : FindBrush("Err")));
            left.Children.Add(top);

            string subText = !string.IsNullOrWhiteSpace(srv.Motd) ? srv.Motd : srv.Description;
            if (!string.IsNullOrWhiteSpace(subText))
                left.Children.Add(new TextBlock { Text = subText, Style = (Style)FindResource("Small"), Margin = new Thickness(0, 4, 0, 4) });
            left.Children.Add(new TextBlock { Text = $"{srv.Address}  ·  {srv.Region}", FontSize = 11, Foreground = FindBrush("Muted") });

            var actions = new StackPanel { Orientation = Orientation.Horizontal, VerticalAlignment = VerticalAlignment.Center };
            actions.Children.Add(MakeButton(fav is not null ? "★" : "☆", "Btn", true, (_, _) => ToggleFavorite(srv)));
            if (srv.ProviderKind.Equals("scarlett-server", StringComparison.OrdinalIgnoreCase))
                actions.Children.Add(MakeButton(I18n.T("str.online.details_btn"), "Btn", true, async (_, _) => await ShowServerDetailsAsync(srv), 6));

            actions.Children.Add(MakeButton(I18n.T("str.online.use_connect"), "BtnAccent", true, async (_, _) =>
            {
                if (srv.ProviderKind.Equals("scarlett-server", StringComparison.OrdinalIgnoreCase))
                {
                    string? pass = string.IsNullOrEmpty(PwdDirectPass.Password) ? null : PwdDirectPass.Password;
                    await ConnectToScarlettServerAsync(srv.Address, pass, srv, ChkDirectRememberPass.IsChecked == true);
                    return;
                }
                if (srv.ProviderKind == "menyoo-relay")
                {
                    TxtCoopRelayAddr.Text = srv.Address;
                    TabOnlineCoop.IsChecked = true;
                    OnSaveCoopSettings(this, new RoutedEventArgs());
                }
                MessageBox.Show(this, provider.BuildConnectGuide(srv), srv.Name, MessageBoxButton.OK, MessageBoxImage.Information);
            }, 6));

            if (srv.IsCustom)
            {
                actions.Children.Add(MakeButton(I18n.T("str.common.delete"), "Btn", true, (_, _) =>
                {
                    _config.SavedServers.RemoveAll(s => s.Id == srv.Id);
                    ConfigStore.Save(_config);
                    RenderServerCards();
                }, 6));
            }

            ListServerCards.Children.Add(BuildCardFrame(left, actions, FindBrush("Stroke")));
        }
    }
}
