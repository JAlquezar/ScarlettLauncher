using System.Diagnostics;
using System.IO;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Media;
using System.Windows.Media.Imaging;
using ScarlettLauncher.Services;

namespace ScarlettLauncher;

public partial class MainWindow
{
    private ServerEndpoint? _detailServer;
    private RemoteServerMod[] _detailMods = Array.Empty<RemoteServerMod>();
    private string _detailRules = "";
    private string _detailDiscordUrl = "";
    private string _detailWebsiteUrl = "";

    private async Task ShowServerDetailsAsync(ServerEndpoint srv)
    {
        _detailServer = srv;
        _detailMods = Array.Empty<RemoteServerMod>();
        _detailRules = srv.RulesText;
        _detailDiscordUrl = srv.DiscordUrl;
        _detailWebsiteUrl = srv.WebsiteUrl;

        PanelServerDetails.Visibility = Visibility.Visible;
        BorderDetailBanner.Visibility = Visibility.Visible;
        ImgDetailBanner.Source = ServerBannerCache.TryGetCached(srv.BannerUrl, srv.Address)
            ?? PortCoverService.LoadPortHero(_config, ActiveRunner.Id);
        BarDetailModProgress.Visibility = Visibility.Collapsed;
        TxtDetailTitle.Text = !string.IsNullOrWhiteSpace(srv.LiveHostName) ? srv.LiveHostName : srv.Name;
        TxtDetailMeta.Text = $"{srv.Address} · {srv.Region}";
        TxtDetailMotd.Text = !string.IsNullOrWhiteSpace(srv.Motd) ? srv.Motd : I18n.Or($"str.serverdesc.{srv.Id}", srv.Description);
        TxtDetailStats.Text = I18n.T("str.online.loading");
        ListDetailMods.Children.Clear();
        BtnInstallDetailMods.Visibility = Visibility.Collapsed;
        UpdateDetailStatusBadge(srv);
        RenderDetailTags(srv.Tags);
        UpdateDetailSocialLinks(srv.BannerUrl, srv);

        try
        {
            using var cts = new CancellationTokenSource(TimeSpan.FromSeconds(6));
            Task<RemoteServerInfo?> infoTask = ScarlettServerClient.GetServerInfoAsync(srv.Address, cts.Token);
            Task<RemotePlayerProfile?> profileTask = ScarlettServerClient.GetPlayerProfileAsync(srv.Address, _config.Profile.PlayerId, cts.Token);
            await Task.WhenAll(infoTask, profileTask);

            RemoteServerInfo? info = infoTask.Result;
            RemotePlayerProfile? profile = profileTask.Result;

            if (info is not null)
            {
                ServerBrowserTools.ApplyLiveInfo(srv, info);
                TxtDetailTitle.Text = info.Name;
                string transport = string.IsNullOrWhiteSpace(info.TransportMode) ? "native-udp" : info.TransportMode;
                string verLabel = string.IsNullOrWhiteSpace(info.ServerVersion)
                    ? (info.ProtocolVersion < ScarlettServerClient.RecommendedServerProtocolVersion ? I18n.T("str.online.outdated_badge") : "v1.17+")
                    : $"v{info.ServerVersion}";
                TxtDetailMeta.Text = $"{srv.Address} · {info.PlayersOnline}/{info.MaxPlayers} · {info.Region} · {transport} · {I18n.F("str.online.server_version_fmt", verLabel)}";
                if (!string.IsNullOrWhiteSpace(info.Motd)) TxtDetailMotd.Text = info.Motd;
                else if (!string.IsNullOrWhiteSpace(info.Description)) TxtDetailMotd.Text = info.Description;
                _detailMods = info.RequiredMods ?? Array.Empty<RemoteServerMod>();
                if (!string.IsNullOrWhiteSpace(info.RulesText)) _detailRules = info.RulesText;
                if (!string.IsNullOrWhiteSpace(info.DiscordUrl)) _detailDiscordUrl = info.DiscordUrl;
                if (!string.IsNullOrWhiteSpace(info.WebsiteUrl)) _detailWebsiteUrl = info.WebsiteUrl;
                RenderDetailTags(info.Tags);
                UpdateDetailStatusBadge(srv, info.PlayersOnline, info.MaxPlayers, true);
                UpdateDetailSocialLinks(info.BannerUrl, srv);
                RenderServerCards();
            }

            if (profile is not null)
            {
                int garageCount = profile.Stats.OwnedVehicles?.Length ?? 0;
                string garageStr = garageCount > 0 ? $" · {I18n.F("str.online.garage_count_fmt", garageCount)}" : "";
                TxtDetailStats.Text = I18n.F("str.online.my_numbers_fmt", profile.Stats.Level, profile.Stats.Money, profile.Stats.Bank, garageStr, profile.ConnectionsCount);
            }
            else
            {
                FavoriteServerEntry? fav = FindFavorite(srv, srv.Address);
                TxtDetailStats.Text = fav is { LastJoinedUtc: not null }
                    ? I18n.F("str.online.last_known_fmt", fav.LastLevel, fav.LastMoney, fav.LastBank)
                    : I18n.T("str.online.new_on_server");
            }

            RenderDetailMods();
        }
        catch (Exception ex) { TxtDetailStats.Text = ex.Message; }
    }

    private void UpdateDetailStatusBadge(ServerEndpoint srv, int? online = null, int? max = null, bool forceOnline = false)
    {
        if (TxtDetailStatus is null) return;
        _probeResults.TryGetValue(srv.Id, out ServerProbeResult? probe);
        bool reachable = forceOnline || (probe?.Reachable == true);
        int cur = online ?? srv.PlayersOnline;
        int cap = max ?? srv.MaxPlayers;
        string ping = probe?.LatencyMs is int ms ? $" · {ms} ms" : "";
        TxtDetailStatus.Text = reachable
            ? $"● Online{(cap > 0 ? $" · {cur}/{cap}" : "")}{ping}"
            : "● Offline";
        TxtDetailStatus.Foreground = FindBrush(reachable ? "Ok" : "Err");
    }

    private void RenderDetailTags(string[]? tags)
    {
        if (WrapDetailTags is null) return;
        WrapDetailTags.Children.Clear();
        if (tags is null || tags.Length == 0)
        {
            WrapDetailTags.Visibility = Visibility.Collapsed;
            return;
        }
        foreach (string t in tags.Where(x => !string.IsNullOrWhiteSpace(x)).Take(8))
            WrapDetailTags.Children.Add(MakePill($"#{t.Trim()}", FindBrush("Panel2"), FindBrush("Muted")));
        WrapDetailTags.Visibility = WrapDetailTags.Children.Count > 0 ? Visibility.Visible : Visibility.Collapsed;
    }

    private void UpdateDetailSocialLinks(string? bannerUrl, ServerEndpoint srv)
    {
        ImageSource? cached = ServerBannerCache.TryGetCached(bannerUrl, srv.Address);
        if (cached is not null)
        {
            ImgDetailBanner.Source = cached;
        }
        else if (!string.IsNullOrWhiteSpace(bannerUrl))
        {
            _ = LoadDetailBannerAsync(bannerUrl, srv);
        }

        BtnDetailRules.Visibility = !string.IsNullOrWhiteSpace(_detailRules) ? Visibility.Visible : Visibility.Collapsed;
        BtnDetailDiscord.Visibility = !string.IsNullOrWhiteSpace(_detailDiscordUrl) ? Visibility.Visible : Visibility.Collapsed;
        BtnDetailWeb.Visibility = !string.IsNullOrWhiteSpace(_detailWebsiteUrl) ? Visibility.Visible : Visibility.Collapsed;
        bool anyLink = BtnDetailRules.Visibility == Visibility.Visible
            || BtnDetailDiscord.Visibility == Visibility.Visible
            || BtnDetailWeb.Visibility == Visibility.Visible;
        PanelDetailLinks.Visibility = anyLink ? Visibility.Visible : Visibility.Collapsed;
    }

    private async Task LoadDetailBannerAsync(string bannerUrl, ServerEndpoint srv)
    {
        try
        {
            using var cts = new CancellationTokenSource(TimeSpan.FromSeconds(5));
            ImageSource? img = await ServerBannerCache.LoadBannerAsync(bannerUrl, srv.Address, cts.Token);
            if (img is not null && ReferenceEquals(_detailServer, srv))
                await Dispatcher.BeginInvoke(() => ImgDetailBanner.Source = img);
        }
        catch { /* keep hero fallback */ }
    }

    private void RenderDetailMods()
    {
        ListDetailMods.Children.Clear();
        if (_detailMods.Length == 0)
        {
            ListDetailMods.Children.Add(new TextBlock { Text = I18n.T("str.online.no_req_mods"), Style = (Style)FindResource("Small") });
            BtnInstallDetailMods.Visibility = Visibility.Collapsed;
            return;
        }

        IReadOnlyList<InstalledModRecord> localMods = ModManager.LoadAllMods(ActiveRunner, _config);
        bool needsAction = false;

        foreach (RemoteServerMod mod in _detailMods)
        {
            InstalledModRecord? match = FindMatchingLocalMod(mod, localMods);
            ModIntegrityState integrity = ServerBrowserTools.EvaluateModIntegrity(mod, match, ActiveRunner, _config);

            (string key, string brushKey, bool actionNeeded) = integrity switch
            {
                ModIntegrityState.ActiveValid => ("str.online.mod_ok", "Ok", false),
                ModIntegrityState.ActiveOutdated => ("str.online.mod_outdated", "Warn", mod.Required),
                ModIntegrityState.Disabled => ("str.online.mod_disabled", "Warn", mod.Required),
                _ => ("str.online.mod_missing", "Err", mod.Required),
            };
            if (actionNeeded) needsAction = true;

            var row = new DockPanel { Margin = new Thickness(0, 0, 0, 6) };
            var badge = MakePill(I18n.T(key), FindBrush("Panel2"), FindBrush(brushKey));
            DockPanel.SetDock(badge, Dock.Right);
            row.Children.Add(badge);
            row.Children.Add(new TextBlock
            {
                Text = mod.Required ? $"{mod.Name} *" : mod.Name,
                FontSize = 12,
                VerticalAlignment = VerticalAlignment.Center,
                TextTrimming = TextTrimming.CharacterEllipsis,
            });
            ListDetailMods.Children.Add(row);
        }

        BtnInstallDetailMods.Visibility = needsAction ? Visibility.Visible : Visibility.Collapsed;
    }

    private static InstalledModRecord? FindMatchingLocalMod(RemoteServerMod remote, IReadOnlyList<InstalledModRecord> local)
    {
        string baseFile = string.IsNullOrWhiteSpace(remote.FileName) ? "" : Path.GetFileNameWithoutExtension(remote.FileName);
        return local.FirstOrDefault(m =>
            m.Id.Equals(remote.Id, StringComparison.OrdinalIgnoreCase)
            || m.Name.Equals(remote.Name, StringComparison.OrdinalIgnoreCase)
            || (!string.IsNullOrWhiteSpace(remote.FileName) && m.Files.Any(f =>
                Path.GetFileName(f).Equals(remote.FileName, StringComparison.OrdinalIgnoreCase)
                || Path.GetFileNameWithoutExtension(f).Equals(baseFile, StringComparison.OrdinalIgnoreCase))));
    }

    private async void OnInstallDetailMods(object sender, RoutedEventArgs e)
    {
        if (_detailServer is null || _detailMods.Length == 0)
            return;

        BtnInstallDetailMods.IsEnabled = false;
        BarDetailModProgress.Value = 0;
        BarDetailModProgress.Visibility = Visibility.Visible;
        string tempDir = Path.Combine(Path.GetTempPath(), "ScarlettServerMods", Guid.NewGuid().ToString("N")[..8]);
        Directory.CreateDirectory(tempDir);

        try
        {
            using var cts = new CancellationTokenSource(TimeSpan.FromMinutes(3));
            IReadOnlyList<InstalledModRecord> localMods = ModManager.LoadAllMods(ActiveRunner, _config);

            foreach (RemoteServerMod mod in _detailMods.Where(m => m.Required))
            {
                InstalledModRecord? match = FindMatchingLocalMod(mod, localMods);
                ModIntegrityState state = ServerBrowserTools.EvaluateModIntegrity(mod, match, ActiveRunner, _config);
                if (state == ModIntegrityState.ActiveValid)
                    continue;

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
                await ScarlettServerClient.DownloadServerModAsync(_detailServer.Address, mod, tempFile, cts.Token, progress);
                ModManager.ImportLocalMod(tempFile, ActiveRunner, _config, new Progress<string>(msg => AppendLog(msg)));
                localMods = ModManager.LoadAllMods(ActiveRunner, _config);
            }

            RenderDetailMods();
            RenderModsViews();
            RefreshStatus();
            SetStatus(I18n.T("str.online.req_mods_ready"));
        }
        catch (Exception ex) { MessageBox.Show(this, ex.Message, "Scarlett Launcher", MessageBoxButton.OK, MessageBoxImage.Error); }
        finally
        {
            BarDetailModProgress.Visibility = Visibility.Collapsed;
            try { if (Directory.Exists(tempDir)) Directory.Delete(tempDir, recursive: true); } catch { /* ignore */ }
            BtnInstallDetailMods.IsEnabled = true;
        }
    }

    private void OnOpenDetailRules(object sender, RoutedEventArgs e)
    {
        if (!string.IsNullOrWhiteSpace(_detailRules))
            MessageBox.Show(this, _detailRules, TxtDetailTitle.Text, MessageBoxButton.OK, MessageBoxImage.Information);
    }

    private void OnOpenDetailDiscord(object sender, RoutedEventArgs e) => OpenSafeHttpUrl(_detailDiscordUrl);
    private void OnOpenDetailWebsite(object sender, RoutedEventArgs e) => OpenSafeHttpUrl(_detailWebsiteUrl);

    private static void OpenSafeHttpUrl(string? url)
    {
        if (Uri.TryCreate(url, UriKind.Absolute, out Uri? uri)
            && (uri.Scheme == Uri.UriSchemeHttp || uri.Scheme == Uri.UriSchemeHttps))
        {
            Process.Start(new ProcessStartInfo(uri.ToString()) { UseShellExecute = true });
        }
    }

    private async void OnConnectAndPlayDetail(object sender, RoutedEventArgs e)
    {
        if (_detailServer is null) return;
        await ConnectAndPlayServerAsync(_detailServer);
    }

    private async void OnConnectDetailServer(object sender, RoutedEventArgs e)
    {
        if (_detailServer is null) return;
        string? pass = string.IsNullOrEmpty(PwdDirectPass.Password) ? null : PwdDirectPass.Password;
        await ConnectToScarlettServerAsync(_detailServer.Address, pass, _detailServer, ChkDirectRememberPass.IsChecked == true);
    }

    private void OnCloseServerDetails(object sender, RoutedEventArgs e)
    {
        _detailServer = null;
        PanelServerDetails.Visibility = Visibility.Collapsed;
        RenderServerCards();
    }
}
