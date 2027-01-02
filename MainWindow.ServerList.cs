using System.Collections.ObjectModel;
using System.IO;
using System.Net.Http;
using System.Text.Json;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Input;
using System.Windows.Media;
using System.Windows.Threading;
using ScarlettLauncher.Services;

namespace ScarlettLauncher;

/// <summary>The page of servers: one of them big, over its city (MainWindow.ServerStage.cs), and under it the postcards of all.</summary>
public partial class MainWindow
{
    private const double NarrowestCard = 290;
    private const int CardsAtOnce = 36;

    private readonly ObservableCollection<ServerCardView> _serverCards = [];
    private readonly DispatcherTimer _serverClock = new() { Interval = TimeSpan.FromMinutes(1) };
    private int _cardsAllowed = CardsAtOnce;
    private ServerCardView? _pressedCard;
    private bool _placingCards, _serversLooked, _serversFailed, _serversTicking;

    private void InitializeServerList()
    {
        ListServers.ItemsSource = _serverCards;
        _serverClock.Tick += async (_, _) => await TickServersAsync();
        _serverClock.Start();
    }

    /// <summary>The first answer of the hub is here, or it is known that there is not going to be one.</summary>
    private void ServersLooked(bool failed)
    {
        (_serversLooked, _serversFailed) = (true, failed);
        RenderServerCards();
    }

    private void RenderServerCards()
    {
        if (_config is null || ListServers is null) return;
        IReadOnlyList<ServerEndpoint> all = ServerPicks.OfThePage(AllServers);
        string tab = RadFilterFavs.IsChecked == true ? "favs" : RadFilterRecent.IsChecked == true ? "recent" : "all";
        List<ServerEndpoint> found = ServerPicks.RelaysLast(ServerBrowserTools.FilterAndSort(all, _config, _probeResults, tab,
            ComboTag(CmbServerSort, "favs"), ComboTag(CmbServerRegion, ""), ChkHideLockedServers.IsChecked == true, TxtServerSearch.Text));

        PlaceCards(found.Count > _cardsAllowed ? found[.._cardsAllowed] : found);
        BtnMoreServers.Visibility = found.Count > _cardsAllowed ? Visibility.Visible : Visibility.Collapsed;
        BtnMoreServers.Content = I18n.F("str.news.more_fmt", found.Count - _cardsAllowed);

        PanelNoMatch.Visibility = found.Count == 0 && all.Count > 0 ? Visibility.Visible : Visibility.Collapsed;
        bool plain = TxtServerSearch.Text.Trim().Length == 0 && ComboTag(CmbServerRegion, "").Length == 0 && ChkHideLockedServers.IsChecked != true;
        TxtNoMatch.Text = I18n.T(plain && tab == "favs" ? "str.servers.no_favorites" : plain && tab == "recent" ? "str.servers.no_recent" : "str.servers.no_match");

        (int servers, int people) = ServerPicks.Crowd(all, _probeResults);
        TxtServerCrowd.Text = servers == 0 ? "" : I18n.F(people == 1 ? "str.servers.crowd_one_fmt" : "str.servers.crowd_fmt", people, servers);
        RefreshStage(all);
    }

    private void PlaceCards(List<ServerEndpoint> found)
    {
        _placingCards = true;
        try
        {
            for (int i = 0; i < found.Count; i++)
            {
                ServerEndpoint server = found[i];
                FavoriteServerEntry? fav = FindFavorite(server, server.Address);
                ServerFace face = FaceOf(server, fav);
                int at = -1;
                for (int j = i; j < _serverCards.Count && at < 0; j++) if (ServerPicks.Same(_serverCards[j].Server, server)) at = j;
                if (at < 0) _serverCards.Insert(i, new ServerCardView(server, face, fav is not null));
                else
                {
                    if (at != i) _serverCards.Move(at, i);
                    _serverCards[i].Update(server, face, fav is not null);
                }
                if (!_serverCards[i].HasPicture && server.BannerUrl.Length > 0) _ = HangPictureAsync(_serverCards[i], server);
            }
            while (_serverCards.Count > found.Count) _serverCards.RemoveAt(_serverCards.Count - 1);
        }
        finally { _placingCards = false; }
    }

    private ServerFace FaceOf(ServerEndpoint server, FavoriteServerEntry? fav) => ServerFace.Of(server, _probeResults.GetValueOrDefault(server.Id),
        Services.InGame.QuickPlay.SameAddress(server.Address, _activeSessionAddress), fav is { RememberPassword: true });

    /// <summary>The picture that the host of the server chose goes in the place of the city.</summary>
    private static async Task HangPictureAsync(ServerCardView card, ServerEndpoint server)
    {
        if (await PictureOfAsync(server) is { } picture) card.SetPicture(picture);
    }

    private static async Task<ImageSource?> PictureOfAsync(ServerEndpoint server)
    {
        using var cts = new CancellationTokenSource(TimeSpan.FromSeconds(5));
        try { return await ServerBannerCache.LoadBannerAsync(server.BannerUrl, server.Address, cts.Token); }
        catch (OperationCanceledException) { return null; }  // too slow: its city stays
    }

    private void OnServerGridSize(object sender, SizeChangedEventArgs e)
    {
        int columns = Math.Max(1, (int)(ListServers.ActualWidth / NarrowestCard));
        if (ListServers.Tag is not int now || now != columns) ListServers.Tag = columns;
    }

    private void OnServerPicked(object sender, SelectionChangedEventArgs e)
    {
        if (!_placingCards && ListServers.SelectedItem is ServerCardView card) Look(card.Server);
    }

    /// <summary>A card is chosen when the button is let go on the same one where it was pressed. The list on its own chooses when it is pressed, and then any other that passes under the pointer.</summary>
    private void OnServerPressed(object sender, MouseButtonEventArgs e)
    {
        _pressedCard = CardUnder(e);
        e.Handled = _pressedCard is not null;
    }

    private void OnServerReleased(object sender, MouseButtonEventArgs e)
    {
        ServerCardView? pressed = _pressedCard;
        _pressedCard = null;
        if (pressed is null || !ReferenceEquals(CardUnder(e), pressed)) return;
        e.Handled = true;
        (ListServers.ItemContainerGenerator.ContainerFromItem(pressed) as ListBoxItem)?.Focus();
        PanelOnlineServers.ScrollToTop();
        if (ReferenceEquals(ListServers.SelectedItem, pressed)) Look(pressed.Server);
        else ListServers.SelectedItem = pressed;
    }

    private ServerCardView? CardUnder(MouseButtonEventArgs e) =>
        e.OriginalSource is DependencyObject at && ItemsControl.ContainerFromElement(ListServers, at) is ListBoxItem { DataContext: ServerCardView card } ? card : null;

    private async void Look(ServerEndpoint server)
    {
        if (_stageChosen && IsOnStage(server)) return;
        try { await ShowServerDetailsAsync(server, open: false); }
        catch (Exception ex) { AppendLog($"[scarlett] the server could not be shown: {ex}"); }
    }

    private async void OnServerKey(object sender, KeyEventArgs e)
    {
        if (e.Key != Key.Enter || e.OriginalSource is not ListBoxItem) return;
        e.Handled = true;
        await EnterStageAsync();
    }

    private void OnMoreServers(object sender, RoutedEventArgs e)
    {
        _cardsAllowed += CardsAtOnce;
        RenderServerCards();
    }

    private void OnClearServerFilters(object sender, RoutedEventArgs e)
    {
        TxtServerSearch.Clear();
        ChkHideLockedServers.IsChecked = false;
        CmbServerRegion.SelectedIndex = 0;
        RadFilterAll.IsChecked = true;
        RenderServerCards();
    }

    private void OnServerFilterChanged(object sender, RoutedEventArgs e) => RenderServerCards();

    private void OnServerSortOrRegionChanged(object sender, SelectionChangedEventArgs e) => RenderServerCards();

    /// <summary>While the page is looked at, the lights of the cities go on and off with the people. Only the hub is asked, and not the servers.</summary>
    private async Task TickServersAsync()
    {
        if (_serversTicking || !_serversLooked || !BtnProbeServers.IsEnabled || WindowState == WindowState.Minimized || !PanelOnlineServers.IsVisible) return;
        _serversTicking = true;
        try
        {
            using var cts = new CancellationTokenSource(TimeSpan.FromSeconds(8));
            string hub = await BackendDiscoveryService.ResolveEffectiveBackendUrlAsync(_config.MasterServerUrl, cts.Token);
            if (hub.Length == 0) return;
            IReadOnlyList<ServerEndpoint> now = await ScarlettServerClient.FetchMasterDirectoryAsync(hub, cts.Token);
            _masterServers = [.. _masterServers.Where(s => s.ProviderKind == "scarlett-lan"), .. now];
            ServersLooked(failed: false);
        }
        catch (Exception ex) when (ex is HttpRequestException or OperationCanceledException or JsonException or IOException)
        {
            AppendLog($"[scarlett] the list of servers stays as it was: {ex.Message}");
        }
        finally { _serversTicking = false; }
    }
}
