using System.IO;
using System.Net.Http;
using System.Text.Json;
using System.Windows;
using System.Windows.Media;
using System.Windows.Media.Animation;
using ScarlettLauncher.Services;
using ScarlettLauncher.Views;

namespace ScarlettLauncher;

/// <summary>The server that is shown big. Its city has a light for each person in it.</summary>
public partial class MainWindow
{
    private ServerEndpoint? _detailServer;
    private bool _stageChosen;
    private CancellationTokenSource? _stageCts;

    private void RefreshStage(IReadOnlyList<ServerEndpoint> all)
    {
        ServerEndpoint? next = ServerPicks.Stay(_detailServer, _stageChosen, all, _config, _probeResults, _activeSessionAddress);
        if (next is null || _detailServer is null || !ServerPicks.Same(next, _detailServer)) _stageChosen = false;
        PutOnStage(next);
    }

    private void PutOnStage(ServerEndpoint? server)
    {
        bool another = server is null || _detailServer is null || !ServerPicks.Same(server, _detailServer);
        _detailServer = server;
        PanelStageServer.Visibility = server is null ? Visibility.Collapsed : Visibility.Visible;
        PanelStageEmpty.Visibility = server is null ? Visibility.Visible : Visibility.Collapsed;
        if (server is null) { ShowEmptyStage(); return; }

        FavoriteServerEntry? fav = FindFavorite(server, server.Address);
        ServerFace face = FaceOf(server, fav);
        ServerProbeResult? probe = _probeResults.GetValueOrDefault(server.Id);

        TxtDetailTitle.Text = face.Name;
        TxtDetailTitle.FontSize = face.Name.Length switch { <= 18 => 46, <= 30 => 36, _ => 27 };
        TxtDetailTitle.LineHeight = TxtDetailTitle.FontSize * 1.1;
        TxtDetailTitle.MaxHeight = TxtDetailTitle.LineHeight * 2 + 1;
        TxtDetailMotd.Text = face.About;
        TxtDetailMotd.Visibility = face.About.Length > 0 ? Visibility.Visible : Visibility.Collapsed;

        TxtDetailStatus.Text = face.Note.Length > 0 ? face.Note : I18n.T(probe is { Reachable: true } ? "str.servers.answers" : "str.servers.listed");
        TxtDetailStatus.Foreground = ServerCardView.BrushOf(face.Note.Length > 0 ? face.Tone : ServerTone.Good);
        TxtStagePing.Text = face.Ping;
        TxtStagePing.Visibility = face.Ping.Length > 0 ? Visibility.Visible : Visibility.Collapsed;
        TxtStageRegion.Text = face.Place;
        TxtStagePeople.Text = face.Dark || server.MaxPlayers <= 0 ? "" : server.PlayersOnline > 0 ? I18n.F("str.servers.people_fmt", server.PlayersOnline, server.MaxPlayers) : I18n.T("str.servers.nobody");

        bool joins = ServerPicks.CanJoin(server);
        TxtStagePlay.Text = I18n.T(joins ? "str.servers.play" : "str.servers.how_to");
        BtnStageMore.Visibility = joins ? Visibility.Visible : Visibility.Collapsed;
        OpenSheet(joins && PanelStageSheet.Visibility == Visibility.Visible);
        BtnStageFavorite.Content = fav is null ? "\uE734" : "\uE735";
        BtnStageFavorite.Foreground = FindBrush(fav is null ? "Text" : "Warn");
        string turn = I18n.T(fav is null ? "str.servers.favorite_add" : "str.servers.favorite_remove");
        BtnStageFavorite.ToolTip = turn;
        System.Windows.Automation.AutomationProperties.SetName(BtnStageFavorite, turn);
        BtnStageRemove.Visibility = _config.SavedServers.Any(s => s.Id == server.Id) ? Visibility.Visible : Visibility.Collapsed;

        (StageCity.Seed, StageCity.Capacity, StageCity.Players, StageCity.IsDark) = (server.Id, server.MaxPlayers, server.PlayersOnline, face.Dark);
        HangStagePicture(server);
        if (another)
        {
            if (!_stageChosen) { ForgetDetails(server); OpenSheet(false); }
            LightUp();
        }
        ShowStageAddress(server);

        _placingCards = true;
        ListServers.SelectedItem = _serverCards.FirstOrDefault(c => ServerPicks.Same(c.Server, server));
        _placingCards = false;
    }

    private void LightUp()
    {
        StageCity.BeginAnimation(CityView.GlowProperty, SystemParameters.ClientAreaAnimation
            ? new DoubleAnimation(0, 1, TimeSpan.FromMilliseconds(900)) { EasingFunction = new CubicEase { EasingMode = EasingMode.EaseOut } }
            : null);
    }

    private void HangStagePicture(ServerEndpoint server)
    {
        ImageSource? picture = ServerBannerCache.TryGetCached(server.BannerUrl, server.Address);
        StagePicture.Background = picture is null ? null : new ImageBrush(picture) { Stretch = Stretch.UniformToFill };
        StagePicture.Visibility = picture is null ? Visibility.Collapsed : Visibility.Visible;
        TxtStageLegend.Visibility = picture is null && ServerPicks.CanJoin(server) && server.MaxPlayers > 0 && !StageCity.IsDark ? Visibility.Visible : Visibility.Collapsed;
        if (picture is null && server.BannerUrl.Length > 0) _ = HangWhenLoadedAsync(server);
    }

    private async Task HangWhenLoadedAsync(ServerEndpoint server)
    {
        if (await PictureOfAsync(server) is not null && ReferenceEquals(_detailServer, server)) HangStagePicture(server);
    }

    /// <summary>There is no server to show: it is being looked for, the hub does not answer, or there is none.</summary>
    private void ShowEmptyStage()
    {
        OpenSheet(false);
        StagePicture.Visibility = TxtStageLegend.Visibility = Visibility.Collapsed;
        (StageCity.Seed, StageCity.Capacity, StageCity.Players, StageCity.IsDark) = ("scarlett", 64, 0, _serversLooked);
        TxtStageEmpty.Text = I18n.T(!_serversLooked ? "str.servers.looking" : _serversFailed ? "str.servers.hub_failed" : "str.servers.none");
        TxtStageEmptyHelp.Text = !_serversLooked ? "" : I18n.T(_serversFailed ? "str.servers.hub_failed_help" : "str.servers.none_help");
        PanelStageEmptyActions.Visibility = _serversLooked ? Visibility.Visible : Visibility.Collapsed;
    }

    /// <summary>The player looks at a server, and then it is asked what it is like today.</summary>
    /// <param name="open">Also shows what the player has in it, its mods and its links.</param>
    private async Task ShowServerDetailsAsync(ServerEndpoint srv, bool open = true)
    {
        _stageCts?.Cancel();
        using var cts = new CancellationTokenSource(TimeSpan.FromSeconds(8));
        _stageCts = cts;
        _stageChosen = true;
        PutOnStage(srv);
        ForgetDetails(srv);
        if (!ServerPicks.CanJoin(srv)) return;
        if (open) OpenSheet(true);
        TxtDetailStats.Text = I18n.T("str.online.loading");
        RemoteServerInfo? info = null;
        try
        {
            Task<RemoteServerInfo?> infoTask = ScarlettServerClient.GetServerInfoAsync(srv.Address, cts.Token);
            Task<RemotePlayerProfile?> profileTask = ScarlettServerClient.GetPlayerProfileAsync(srv.Address, _config.Profile.PlayerId, cts.Token);
            Task<ServerProbeResult> probeTask = OnlineDirectory.ProbeAsync(srv, cts.Token);
            info = await infoTask;
            if (info is not null) ShowAnswer(srv, info, await profileTask);

            ServerProbeResult probe = await probeTask;
            _probeResults[srv.Id] = probe;
            RenderServerCards();
            if (info is not null || !IsOnStage(srv)) return;
            // By its web port it says nothing, but it may be there by the port of the game.
            info = probe.Reachable ? await ScarlettServerClient.GetServerInfoAsync(srv.Address, cts.Token) : null;
            if (info is not null) ShowAnswer(srv, info, await ScarlettServerClient.GetPlayerProfileAsync(srv.Address, _config.Profile.PlayerId, cts.Token));
            else ShowMyNumbers(srv, null);
        }
        catch (Exception ex) when (ex is OperationCanceledException or HttpRequestException or IOException or JsonException)
        {
            if (info is not null || !IsOnStage(srv)) return;  // it did answer, or the player already looks at another one
            _probeResults.TryAdd(srv.Id, new ServerProbeResult(srv.Id, false, null, ""));
            ShowMyNumbers(srv, null);
            RenderServerCards();
        }
        finally { if (ReferenceEquals(_stageCts, cts)) _stageCts = null; }
    }

    private void ShowAnswer(ServerEndpoint srv, RemoteServerInfo info, RemotePlayerProfile? profile)
    {
        ServerBrowserTools.ApplyLiveInfo(srv, info);
        if (!IsOnStage(srv)) return;
        KeepDetails(info);
        ShowMyNumbers(srv, profile);
        RenderDetailMods();
        RenderServerCards();
    }

    private bool IsOnStage(ServerEndpoint server) => _detailServer is not null && ServerPicks.Same(_detailServer, server);

    private async Task EnterStageAsync()
    {
        if (_detailServer is not { } server) return;
        if (ServerPicks.CanJoin(server)) { await ConnectAndPlayServerAsync(server); return; }
        if (server.ProviderKind == "menyoo-relay")
        {
            TxtCoopRelayAddr.Text = server.Address;
            TabOnlineCoop.IsChecked = true;
            OnSaveCoopSettings(this, new RoutedEventArgs());
        }
        MessageBox.Show(this, OnlineDirectory.GetProvider(server.ProviderKind).BuildConnectGuide(server), server.Name, MessageBoxButton.OK, MessageBoxImage.Information);
    }

    private async void OnConnectAndPlayDetail(object sender, RoutedEventArgs e) => await EnterStageAsync();

    private void OnStageFavorite(object sender, RoutedEventArgs e)
    {
        if (_detailServer is not null) ToggleFavorite(_detailServer);
    }

    private void OnStageRemove(object sender, RoutedEventArgs e)
    {
        if (_detailServer is not { } server || !Ask(I18n.F("str.servers.remove_ask_fmt", server.Name), MessageBoxImage.Question)) return;
        _config.SavedServers.RemoveAll(s => s.Id == server.Id);
        ConfigStore.Save(_config);
        RenderServerCards();
    }

    private async void OnStageMore(object sender, RoutedEventArgs e)
    {
        bool open = PanelStageSheet.Visibility != Visibility.Visible;
        OpenSheet(open);
        if (open && !_stageChosen && _detailServer is not null) await ShowServerDetailsAsync(_detailServer);
    }

    private void OpenSheet(bool open)
    {
        PanelStageSheet.Visibility = open ? Visibility.Visible : Visibility.Collapsed;
        BtnStageMore.Content = I18n.T(open ? "str.servers.less" : "str.servers.more");
    }
}
