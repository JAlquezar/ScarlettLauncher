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
    private readonly Dictionary<string, ServerProbeResult> _probeResults = new(StringComparer.OrdinalIgnoreCase);
    private CancellationTokenSource? _onlineCts;

    private IReadOnlyList<ServerEndpoint> AllServers =>
        OnlineDirectory.Merge(_serverCatalog, _config.SavedServers);

    private async Task InitializeOnlineAsync()
    {
        _relayHost.Line += line => Dispatcher.BeginInvoke(() => AppendRelayLog(line));
        _relayHost.Exited += code => Dispatcher.BeginInvoke(() => OnRelayExited(code));

        TxtCoopNick.Text = _config.CoopNickname;
        TxtCoopRelayAddr.Text = string.IsNullOrWhiteSpace(_config.CoopRelayAddress) ? "127.0.0.1:27019" : _config.CoopRelayAddress;
        TxtCoopRelayPort.Text = (_config.CoopRelayPort > 0 ? _config.CoopRelayPort : 27019).ToString();

        RefreshOnlineView();

        _onlineCts?.Cancel();
        _onlineCts?.Dispose();
        _onlineCts = new CancellationTokenSource();

        try
        {
            _serverCatalog = await OnlineDirectory.FetchRemoteAsync(_onlineCts.Token);
            RenderServerCards();
        }
        catch (OperationCanceledException)
        {
            // Cancelled on close.
        }
        catch (Exception ex)
        {
            AppendLog($"[scarlett] server directory sync skipped: {ex.Message}");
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
        if (PanelOnlineCoop is null || PanelOnlineServers is null)
            return;

        bool coop = TabOnlineCoop.IsChecked == true;
        PanelOnlineCoop.Visibility = coop ? Visibility.Visible : Visibility.Collapsed;
        PanelOnlineServers.Visibility = coop ? Visibility.Collapsed : Visibility.Visible;
        if (!coop) RenderServerCards();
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

        SetStatus("Configuración Co-Op guardada");
    }

    private void OnStartRelay(object sender, RoutedEventArgs e)
    {
        string? relayExe = MenyooCoopHelper.FindRelayExe(ActiveRunner, _config);
        if (relayExe is null)
        {
            MessageBox.Show(this, "No se encontró menyoo-relay.exe en mods\\relay\\. Instala o reinstala Menyoo DX12.",
                "Scarlett Launcher", MessageBoxButton.OK, MessageBoxImage.Information);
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
            TxtRelayStatus.Text = $"Relay local escuchando en 0.0.0.0:{port} (UDP)";
            AppendRelayLog($"[scarlett] relay started on port {port}");
            SetStatus($"Relay Co-Op activo en puerto {port}");
            RefreshOnlineView();
        }
        catch (Exception ex)
        {
            MessageBox.Show(this, ex.Message, "Scarlett Launcher", MessageBoxButton.OK, MessageBoxImage.Error);
        }
    }

    private void OnStopRelay(object sender, RoutedEventArgs e)
    {
        _relayHost.Stop();
        TxtRelayStatus.Text = "Deteniendo relay…";
    }

    private void OnRelayExited(int? code)
    {
        TxtRelayStatus.Text = $"Relay detenido (código {code?.ToString() ?? "—"}).";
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
            Clipboard.SetText(addr);
            SetStatus($"Copiado: {addr}");
        }
    }

    // ---------------------------------------------------------------- Server Directory

    private async void OnProbeServers(object sender, RoutedEventArgs e)
    {
        _onlineCts?.Cancel();
        _onlineCts?.Dispose();
        _onlineCts = new CancellationTokenSource();
        CancellationToken ct = _onlineCts.Token;

        BtnProbeServers.IsEnabled = false;
        SetStatus("Comprobando servidores y relays…");

        try
        {
            _serverCatalog = await OnlineDirectory.FetchRemoteAsync(ct);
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
            SetStatus("Estado de servidores actualizado");
        }
        catch (OperationCanceledException) { /* cancelled */ }
        finally
        {
            BtnProbeServers.IsEnabled = true;
        }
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
        string kind = ComboTag(CmbServerKind, "menyoo-relay");
        if (string.IsNullOrWhiteSpace(name) || string.IsNullOrWhiteSpace(addr))
        {
            MessageBox.Show(this, "Indica nombre y dirección (ip:puerto).", "Scarlett Launcher", MessageBoxButton.OK, MessageBoxImage.Warning);
            return;
        }

        _config.SavedServers.Add(new ServerEndpoint
        {
            Id = $"custom-{Guid.NewGuid():N}"[..16],
            Name = name,
            Address = addr,
            ProviderKind = kind,
            Region = "Personalizado",
            Description = $"Endpoint {kind} añadido por el usuario.",
            IsCustom = true,
        });
        ConfigStore.Save(_config);
        BorderAddServer.Visibility = Visibility.Collapsed;
        TxtServerName.Clear();
        TxtServerAddr.Clear();
        RenderServerCards();
    }

    private void RenderServerCards()
    {
        if (ListServerCards is null)
            return;

        ListServerCards.Children.Clear();
        foreach (ServerEndpoint srv in AllServers)
        {
            _probeResults.TryGetValue(srv.Id, out ServerProbeResult? probe);
            IServerProvider provider = OnlineDirectory.GetProvider(srv.ProviderKind);

            var left = new StackPanel { Margin = new Thickness(0, 0, 14, 0) };
            var top = new WrapPanel();
            top.Children.Add(new TextBlock { Text = srv.Name, Style = (Style)FindResource("H2") });
            top.Children.Add(MakePill(provider.DisplayName, FindBrush("Panel2"), FindBrush("Muted")));
            if (probe is not null)
                top.Children.Add(MakePill(probe.StatusText, FindBrush("Panel2"), probe.Reachable ? FindBrush("Ok") : FindBrush("Err")));
            left.Children.Add(top);

            if (!string.IsNullOrWhiteSpace(srv.Description))
                left.Children.Add(new TextBlock { Text = srv.Description, Style = (Style)FindResource("Small"), Margin = new Thickness(0, 4, 0, 4) });

            left.Children.Add(new TextBlock { Text = $"{srv.Address}  ·  {srv.Region}", FontSize = 11, Foreground = FindBrush("Muted") });

            var actions = new StackPanel { Orientation = Orientation.Horizontal, VerticalAlignment = VerticalAlignment.Center };
            actions.Children.Add(MakeButton(I18n.T("str.online.use_connect"), "BtnAccent", true, (_, _) =>
            {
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
