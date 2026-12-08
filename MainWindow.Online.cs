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
        catch (Exception ex)
        {
            SetStatus($"{I18n.T("str.online.master_sync_error")}: {ex.Message}");
        }
        finally
        {
            BtnRefreshMaster.IsEnabled = true;
        }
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

            foreach (ServerEndpoint srv in AllServers)
            {
                try
                {
                    _probeResults[srv.Id] = await OnlineDirectory.ProbeAsync(srv, ct);
                }
                catch (OperationCanceledException) { throw; }
                catch (Exception ex)
                {
                    _probeResults[srv.Id] = new ServerProbeResult(srv.Id, false, null, ex.Message);
                }
            }
            RenderServerCards();
            SetStatus(I18n.T("str.online.probed_ok"));
        }
        catch (OperationCanceledException) { /* cancelled */ }
        finally
        {
            BtnProbeServers.IsEnabled = true;
        }
    }

    private void OnServerFilterChanged(object sender, RoutedEventArgs e) => RenderServerCards();

    private async void OnDirectConnect(object sender, RoutedEventArgs e)
    {
        string addr = TxtDirectIp.Text.Trim();
        if (string.IsNullOrWhiteSpace(addr))
        {
            MessageBox.Show(this, I18n.T("str.online.direct_ip_missing"), "Scarlett Launcher", MessageBoxButton.OK, MessageBoxImage.Warning);
            return;
        }

        string? pass = string.IsNullOrEmpty(PwdDirectPass.Password) ? null : PwdDirectPass.Password;
        await ConnectToScarlettServerAsync(addr, pass, null);
    }

    private void OnToggleAddServer(object sender, RoutedEventArgs e)
    {
        bool show = BorderAddServer.Visibility != Visibility.Visible;
        BorderAddServer.Visibility = show ? Visibility.Visible : Visibility.Collapsed;
        if (!show)
        {
            TxtServerName.Clear();
            TxtServerAddr.Clear();
        }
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

    private async Task ConnectToScarlettServerAsync(string address, string? password, ServerEndpoint? endpoint)
    {
        BtnDirectConnect.IsEnabled = false;
        SetStatus(I18n.F("str.online.connecting_fmt", address));
        try
        {
            using var cts = new CancellationTokenSource(TimeSpan.FromSeconds(8));
            RemoteServerInfo? info = await ScarlettServerClient.GetServerInfoAsync(address, cts.Token);
            bool requiresPass = info?.HasPassword ?? endpoint?.HasPassword ?? false;
            if (requiresPass && string.IsNullOrEmpty(password))
            {
                password = PromptPassword(info?.Name ?? endpoint?.Name ?? address);
                if (password is null)
                {
                    SetStatus(I18n.T("str.online.connect_cancelled"));
                    return;
                }
            }

            string nick = string.IsNullOrWhiteSpace(_config.CoopNickname) ? "Player" : _config.CoopNickname;
            JoinServerResult res = await ScarlettServerClient.JoinServerAsync(address, nick, password, cts.Token);
            if (!res.Ok)
            {
                MessageBox.Show(this, res.Message, "Scarlett Launcher", MessageBoxButton.OK, MessageBoxImage.Warning);
                SetStatus(res.Message);
                return;
            }

            TxtCoopRelayAddr.Text = res.RelayAddress;
            _config.CoopRelayAddress = res.RelayAddress;
            ConfigStore.Save(_config);

            if (MenyooCoopHelper.IsMenyooInstalled(ActiveRunner, _config))
            {
                string iniPath = MenyooCoopHelper.MenyooConfigPath(ActiveRunner, _config);
                MenyooCoopHelper.SaveRelaySettings(iniPath, nick, res.RelayAddress);
            }

            if (!string.IsNullOrWhiteSpace(res.RoomCode))
                Clipboard.SetText(res.RoomCode);

            string summary = I18n.F("str.online.connected_body_fmt",
                res.ServerName,
                res.RelayAddress,
                string.IsNullOrWhiteSpace(res.RoomCode) ? "—" : res.RoomCode,
                string.IsNullOrWhiteSpace(res.Motd) ? "—" : res.Motd);
            SetStatus(I18n.F("str.online.connected_status_fmt", res.ServerName));
            MessageBox.Show(this, summary, res.ServerName, MessageBoxButton.OK, MessageBoxImage.Information);
        }
        catch (Exception ex)
        {
            MessageBox.Show(this, ex.Message, "Scarlett Launcher", MessageBoxButton.OK, MessageBoxImage.Error);
        }
        finally
        {
            BtnDirectConnect.IsEnabled = true;
        }
    }

    private string? PromptPassword(string serverName)
    {
        var box = new PasswordBox { Width = 280, Margin = new Thickness(0, 8, 0, 14) };
        var okBtn = new Button { Content = I18n.T("str.online.direct_connect"), Style = (Style)FindResource("BtnAccent"), IsDefault = true };
        var cancelBtn = new Button { Content = I18n.T("str.common.cancel"), Style = (Style)FindResource("Btn"), IsCancel = true, Margin = new Thickness(0, 0, 8, 0) };

        var btnRow = new StackPanel { Orientation = Orientation.Horizontal, HorizontalAlignment = HorizontalAlignment.Right };
        btnRow.Children.Add(cancelBtn);
        btnRow.Children.Add(okBtn);

        var root = new StackPanel { Margin = new Thickness(18) };
        root.Children.Add(new TextBlock { Text = I18n.F("str.online.password_prompt_fmt", serverName), Style = (Style)FindResource("H2") });
        root.Children.Add(box);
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
        return dlg.ShowDialog() == true ? box.Password : null;
    }

    private void RenderServerCards()
    {
        if (ListServerCards is null)
            return;

        string query = (TxtServerSearch?.Text ?? string.Empty).Trim();
        bool hideLocked = ChkHideLockedServers?.IsChecked == true;
        IReadOnlyList<ServerEndpoint> all = AllServers;
        var filtered = all.Where(s =>
            (!hideLocked || !s.HasPassword)
            && (string.IsNullOrEmpty(query)
                || s.Name.Contains(query, StringComparison.OrdinalIgnoreCase)
                || s.Address.Contains(query, StringComparison.OrdinalIgnoreCase)
                || s.Region.Contains(query, StringComparison.OrdinalIgnoreCase)
                || s.Description.Contains(query, StringComparison.OrdinalIgnoreCase))).ToList();

        if (TxtServerBrowserMeta is not null)
        {
            int onlineCount = _probeResults.Values.Count(p => p.Reachable);
            TxtServerBrowserMeta.Text = I18n.F("str.online.browser_meta_fmt", filtered.Count, all.Count, onlineCount);
        }

        ListServerCards.Children.Clear();
        foreach (ServerEndpoint srv in filtered)
        {
            _probeResults.TryGetValue(srv.Id, out ServerProbeResult? probe);
            IServerProvider provider = OnlineDirectory.GetProvider(srv.ProviderKind);

            var left = new StackPanel { Margin = new Thickness(0, 0, 14, 0) };
            var top = new WrapPanel();
            top.Children.Add(new TextBlock { Text = srv.Name, Style = (Style)FindResource("H2") });
            top.Children.Add(MakePill(provider.DisplayName, FindBrush("Panel2"), FindBrush("Muted")));
            if (srv.HasPassword)
                top.Children.Add(MakePill("🔒", FindBrush("Panel2"), FindBrush("Warn")));
            if (srv.MaxPlayers > 0)
                top.Children.Add(MakePill($"{srv.PlayersOnline}/{srv.MaxPlayers}", FindBrush("Panel2"), FindBrush("Ok")));
            if (probe is not null)
                top.Children.Add(MakePill(probe.StatusText, FindBrush("Panel2"), probe.Reachable ? FindBrush("Ok") : FindBrush("Err")));
            left.Children.Add(top);

            string subText = !string.IsNullOrWhiteSpace(srv.Motd) ? srv.Motd : srv.Description;
            if (!string.IsNullOrWhiteSpace(subText))
                left.Children.Add(new TextBlock { Text = subText, Style = (Style)FindResource("Small"), Margin = new Thickness(0, 4, 0, 4) });

            left.Children.Add(new TextBlock { Text = $"{srv.Address}  ·  {srv.Region}", FontSize = 11, Foreground = FindBrush("Muted") });

            var actions = new StackPanel { Orientation = Orientation.Horizontal, VerticalAlignment = VerticalAlignment.Center };
            actions.Children.Add(MakeButton(I18n.T("str.online.use_connect"), "BtnAccent", true, async (_, _) =>
            {
                if (srv.ProviderKind.Equals("scarlett-server", StringComparison.OrdinalIgnoreCase))
                {
                    string? pass = string.IsNullOrEmpty(PwdDirectPass.Password) ? null : PwdDirectPass.Password;
                    await ConnectToScarlettServerAsync(srv.Address, pass, srv);
                    return;
                }
                if (srv.ProviderKind == "menyoo-relay")
                {
                    TxtCoopRelayAddr.Text = srv.Address;
                    TabOnlineCoop.IsChecked = true;
                    OnSaveCoopSettings(this, new RoutedEventArgs());
                }
                MessageBox.Show(this, provider.BuildConnectGuide(srv), srv.Name, MessageBoxButton.OK, MessageBoxImage.Information);
            }));

            if (srv.IsCustom)
            {
                actions.Children.Add(MakeButton(I18n.T("str.common.delete"), "Btn", true, (_, _) =>
                {
                    _config.SavedServers.RemoveAll(s => s.Id == srv.Id);
                    ConfigStore.Save(_config);
                    RenderServerCards();
                }, 8));
            }

            ListServerCards.Children.Add(BuildCardFrame(left, actions, FindBrush("Stroke")));
        }
    }
}
