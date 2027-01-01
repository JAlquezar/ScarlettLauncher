using System.Windows;
using System.Windows.Controls;
using System.Windows.Input;
using System.Windows.Media;
using System.Windows.Media.Effects;
using ScarlettLauncher.Services;
using ScarlettLauncher.Services.Joining;

namespace ScarlettLauncher;

public partial class MainWindow
{
    private void RenderServerCards()
    {
        if (_config is null || ListServerCards is null)
            return;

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
        if (filtered.Count == 0)
        {
            ListServerCards.Children.Add(new Border
            {
                Style = (Style)FindResource("Card"),
                Padding = new Thickness(24, 20, 24, 20),
                Margin = new Thickness(0, 4, 0, 12),
                MinWidth = 420,
                Child = new TextBlock
                {
                    Text = I18n.T("str.online.empty_servers"),
                    Style = (Style)FindResource("Small"),
                    Foreground = FindBrush("Muted"),
                    TextWrapping = TextWrapping.Wrap,
                },
            });
            return;
        }

        foreach (ServerEndpoint srv in filtered)
            ListServerCards.Children.Add(BuildModernServerCard(srv));
    }

    private Border BuildModernServerCard(ServerEndpoint srv)
    {
        _probeResults.TryGetValue(srv.Id, out ServerProbeResult? probe);
        IServerProvider provider = OnlineDirectory.GetProvider(srv.ProviderKind);
        FavoriteServerEntry? fav = FindFavorite(srv, srv.Address);
        bool isSelected = _detailServer is not null && _detailServer.Address.Equals(srv.Address, StringComparison.OrdinalIgnoreCase);

        var cardStack = new StackPanel();
        cardStack.Children.Add(BuildServerBannerHeader(srv, probe, fav));
        cardStack.Children.Add(BuildServerCardBody(srv, provider, fav));

        var card = new Border
        {
            Width = 320,
            Margin = new Thickness(0, 0, 16, 16),
            CornerRadius = new CornerRadius(14),
            Background = FindBrush("Panel"),
            BorderBrush = isSelected ? (Brush)FindResource("Scarlet") : FindBrush("Stroke"),
            BorderThickness = new Thickness(isSelected ? 2 : 1),
            ClipToBounds = true,
            Child = cardStack,
        };
        if (isSelected)
        {
            card.Effect = new DropShadowEffect
            {
                Color = Colors.Black,
                BlurRadius = 18,
                ShadowDepth = 3,
                Opacity = 0.55,
            };
        }
        card.MouseEnter += (_, _) =>
        {
            if (!isSelected) card.BorderBrush = FindBrush("StrokeBright");
        };
        card.MouseLeave += (_, _) =>
        {
            if (!isSelected) card.BorderBrush = FindBrush("Stroke");
        };
        return card;
    }

    private Border BuildServerBannerHeader(ServerEndpoint srv, ServerProbeResult? probe, FavoriteServerEntry? fav)
    {
        ImageSource initialImg = ServerBannerCache.TryGetCached(srv.BannerUrl, srv.Address)
            ?? PortCoverService.LoadPortHero(_config, ActiveRunner.Id);
        var bannerBrush = new ImageBrush(initialImg) { Stretch = Stretch.UniformToFill };
        if (!string.IsNullOrWhiteSpace(srv.BannerUrl) && ServerBannerCache.TryGetCached(srv.BannerUrl, srv.Address) is null)
            _ = PopulateCardBannerAsync(srv.BannerUrl, srv.Address, bannerBrush);

        var grid = new Grid();
        grid.Children.Add(new Border
        {
            CornerRadius = new CornerRadius(13, 13, 0, 0),
            IsHitTestVisible = false,
            Background = new LinearGradientBrush(
                new GradientStopCollection
                {
                    new(Color.FromArgb(0x28, 0x09, 0x0B, 0x10), 0.0),
                    new(Color.FromArgb(0x22, 0x09, 0x0B, 0x10), 0.45),
                    new(Color.FromArgb(0xF0, 0x09, 0x0B, 0x10), 1.0),
                },
                new Point(0, 0),
                new Point(0, 1)),
        });

        var topBar = new DockPanel { VerticalAlignment = VerticalAlignment.Top, Margin = new Thickness(10, 10, 10, 0) };
        var rightTop = new StackPanel { Orientation = Orientation.Horizontal, HorizontalAlignment = HorizontalAlignment.Right };
        DockPanel.SetDock(rightTop, Dock.Right);

        if (srv.MaxPlayers > 0)
        {
            rightTop.Children.Add(MakeGlassBadge($"{srv.PlayersOnline}/{srv.MaxPlayers}", FindBrush("Ok")));
        }

        var favBtn = new Button
        {
            Content = fav is not null ? "★" : "☆",
            Style = (Style)FindResource("HeaderPillBtn"),
            Padding = new Thickness(7, 2, 7, 2),
            Margin = new Thickness(6, 0, 0, 0),
            Foreground = fav is not null ? FindBrush("Warn") : Brushes.White,
        };
        favBtn.Click += (_, e) => { e.Handled = true; ToggleFavorite(srv); };
        rightTop.Children.Add(favBtn);
        topBar.Children.Add(rightTop);

        var leftTop = new WrapPanel { VerticalAlignment = VerticalAlignment.Center };
        if (probe is not null)
        {
            string dotText = probe.Reachable
                ? (probe.LatencyMs.HasValue ? $"● {probe.LatencyMs.Value} ms" : "● Online")
                : "● Offline";
            leftTop.Children.Add(MakeGlassBadge(dotText, FindBrush(probe.Reachable ? "Ok" : "Err")));
        }
        if (fav is { RememberPassword: true })
            leftTop.Children.Add(MakeGlassBadge("🔑", FindBrush("Ok"), 4));
        else if (srv.HasPassword)
            leftTop.Children.Add(MakeGlassBadge("🔒", FindBrush("Warn"), 4));
        if (srv.WhitelistEnabled)
            leftTop.Children.Add(MakeGlassBadge(I18n.T("str.online.whitelist_badge"), FindBrush("Muted"), 4));
        if (srv.ProviderKind.Equals("scarlett-server", StringComparison.OrdinalIgnoreCase)
            && srv.ProtocolVersion >= 0
            && srv.ProtocolVersion < ScarlettServerClient.RecommendedServerProtocolVersion)
        {
            leftTop.Children.Add(MakeGlassBadge(I18n.T("str.online.outdated_badge"), FindBrush("Warn"), 4));
        }
        else if (probe is { Obstacle: not JoinObstacle.None })
        {
            leftTop.Children.Add(MakeGlassBadge(JoinCheck.Short(probe.Obstacle), FindBrush("Warn"), 4));
        }
        topBar.Children.Add(leftTop);
        grid.Children.Add(topBar);

        string title = !string.IsNullOrWhiteSpace(srv.LiveHostName) ? srv.LiveHostName : srv.Name;
        string transport = string.IsNullOrWhiteSpace(srv.TransportMode) ? OnlineDirectory.GetProvider(srv.ProviderKind).DisplayName : srv.TransportMode;
        var bottomOverlay = new StackPanel { VerticalAlignment = VerticalAlignment.Bottom, Margin = new Thickness(14, 0, 14, 10) };
        bottomOverlay.Children.Add(new TextBlock
        {
            Text = title,
            FontSize = 15.5,
            FontWeight = FontWeights.Bold,
            Foreground = Brushes.White,
            TextTrimming = TextTrimming.CharacterEllipsis,
        });
        bottomOverlay.Children.Add(new TextBlock
        {
            Text = $"{srv.Region}  ·  {transport}",
            FontSize = 11,
            Foreground = new SolidColorBrush(Color.FromRgb(0xC6, 0xCE, 0xDD)),
            TextTrimming = TextTrimming.CharacterEllipsis,
            Margin = new Thickness(0, 2, 0, 0),
        });
        grid.Children.Add(bottomOverlay);

        var header = new Border
        {
            Height = 136,
            CornerRadius = new CornerRadius(13, 13, 0, 0),
            Background = bannerBrush,
            Cursor = Cursors.Hand,
            Child = grid,
        };
        header.MouseLeftButtonUp += async (_, _) => await OpenServerCardAsync(srv);
        return header;
    }

    private StackPanel BuildServerCardBody(ServerEndpoint srv, IServerProvider provider, FavoriteServerEntry? fav)
    {
        var body = new StackPanel { Margin = new Thickness(14, 12, 14, 14) };

        string summary = !string.IsNullOrWhiteSpace(srv.Motd) ? srv.Motd : I18n.Or($"str.serverdesc.{srv.Id}", srv.Description);
        body.Children.Add(new TextBlock
        {
            Text = string.IsNullOrWhiteSpace(summary) ? provider.DisplayName : summary,
            Style = (Style)FindResource("Small"),
            Foreground = FindBrush("Text"),
            TextWrapping = TextWrapping.Wrap,
            Height = 36,
            TextTrimming = TextTrimming.CharacterEllipsis,
            Cursor = Cursors.Hand,
        });

        var chips = new WrapPanel { Margin = new Thickness(0, 8, 0, 8), MinHeight = 22 };
        if (srv.Gained > 0)
            chips.Children.Add(MakePill(I18n.F("str.online.gained_fmt", srv.Gained), FindBrush("Panel2"), FindBrush("Ok")));
        if (srv.RequiredModsCount > 0)
            chips.Children.Add(MakePill(I18n.F("str.online.mods_count_fmt", srv.RequiredModsCount), FindBrush("Panel2"), FindBrush("Warn")));
        foreach (string tag in (srv.Tags ?? []).Where(t => !string.IsNullOrWhiteSpace(t)).Take(4))
            chips.Children.Add(MakePill($"#{tag.Trim()}", FindBrush("Panel2"), FindBrush("Muted")));
        if (!string.IsNullOrWhiteSpace(srv.RulesText))
            chips.Children.Add(MakePill(I18n.T("str.online.rules_btn"), FindBrush("Panel2"), FindBrush("Muted")));
        if (!string.IsNullOrWhiteSpace(srv.DiscordUrl))
            chips.Children.Add(MakePill("Discord", FindBrush("Panel2"), FindBrush("Muted")));
        if (!string.IsNullOrWhiteSpace(srv.WebsiteUrl))
            chips.Children.Add(MakePill("Web", FindBrush("Panel2"), FindBrush("Muted")));
        if (chips.Children.Count == 0)
            chips.Children.Add(MakePill(provider.DisplayName, FindBrush("Panel2"), FindBrush("Muted")));
        body.Children.Add(chips);

        body.Children.Add(new TextBlock
        {
            Text = srv.Address,
            FontFamily = new FontFamily("Consolas"),
            FontSize = 11,
            Foreground = FindBrush("Muted"),
            TextTrimming = TextTrimming.CharacterEllipsis,
            Margin = new Thickness(0, 0, 0, 10),
        });

        var actions = new DockPanel();
        if (srv.IsCustom)
        {
            Button delBtn = MakeButton("✕", "Btn", true, (_, _) =>
            {
                _config.SavedServers.RemoveAll(s => s.Id == srv.Id);
                ConfigStore.Save(_config);
                RenderServerCards();
            }, 6);
            delBtn.Padding = new Thickness(9, 6, 9, 6);
            DockPanel.SetDock(delBtn, Dock.Right);
            actions.Children.Add(delBtn);
        }

        if (srv.ProviderKind.Equals("scarlett-server", StringComparison.OrdinalIgnoreCase))
        {
            Button detBtn = MakeButton(I18n.T("str.online.details_btn"), "Btn", true, async (_, _) => await ShowServerDetailsAsync(srv), 6);
            detBtn.Padding = new Thickness(10, 6, 10, 6);
            DockPanel.SetDock(detBtn, Dock.Right);
            actions.Children.Add(detBtn);
        }

        string primaryLabel = srv.ProviderKind.Equals("scarlett-server", StringComparison.OrdinalIgnoreCase)
            ? I18n.T("str.online.play_now")
            : I18n.T("str.online.use_connect");
        Button playBtn = MakeButton(primaryLabel, "BtnAccent", true, async (_, _) =>
        {
            if (srv.ProviderKind.Equals("scarlett-server", StringComparison.OrdinalIgnoreCase))
            {
                await ConnectAndPlayServerAsync(srv);
                return;
            }
            if (srv.ProviderKind == "menyoo-relay")
            {
                TxtCoopRelayAddr.Text = srv.Address;
                TabOnlineCoop.IsChecked = true;
                OnSaveCoopSettings(this, new RoutedEventArgs());
            }
            MessageBox.Show(this, provider.BuildConnectGuide(srv), srv.Name, MessageBoxButton.OK, MessageBoxImage.Information);
        });
        playBtn.Padding = new Thickness(12, 6, 12, 6);
        actions.Children.Add(playBtn);
        body.Children.Add(actions);

        _ = fav;
        return body;
    }

    private static Border MakeGlassBadge(string text, Brush fg, double leftMargin = 0) => new()
    {
        Background = new SolidColorBrush(Color.FromArgb(0xBA, 0x0E, 0x11, 0x18)),
        BorderBrush = new SolidColorBrush(Color.FromArgb(0x45, 0xFF, 0xFF, 0xFF)),
        BorderThickness = new Thickness(1),
        CornerRadius = new CornerRadius(7),
        Padding = new Thickness(7, 2, 7, 2),
        Margin = new Thickness(leftMargin, 0, 0, 0),
        Child = new TextBlock { Text = text, FontSize = 10.5, FontWeight = FontWeights.SemiBold, Foreground = fg },
    };

    private async Task OpenServerCardAsync(ServerEndpoint srv)
    {
        if (srv.ProviderKind.Equals("scarlett-server", StringComparison.OrdinalIgnoreCase))
        {
            await ShowServerDetailsAsync(srv);
            return;
        }
        IServerProvider provider = OnlineDirectory.GetProvider(srv.ProviderKind);
        MessageBox.Show(this, provider.BuildConnectGuide(srv), srv.Name, MessageBoxButton.OK, MessageBoxImage.Information);
    }

    private async Task PopulateCardBannerAsync(string bannerUrl, string address, ImageBrush brush)
    {
        try
        {
            using var cts = new CancellationTokenSource(TimeSpan.FromSeconds(5));
            ImageSource? img = await ServerBannerCache.LoadBannerAsync(bannerUrl, address, cts.Token);
            if (img is not null)
                await Dispatcher.BeginInvoke(() => brush.ImageSource = img);
        }
        catch { /* keep fallback cover */ }
    }
}
