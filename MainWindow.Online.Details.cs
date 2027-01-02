using System.Diagnostics;
using System.IO;
using System.Windows;
using System.Windows.Controls;
using ScarlettLauncher.Services;

namespace ScarlettLauncher;

/// <summary>The sheet under the server that is shown big: what the player has in it, its mods and its links.</summary>
public partial class MainWindow
{
    private RemoteServerMod[] _detailMods = Array.Empty<RemoteServerMod>();
    private string _detailRules = "";
    private string _detailDiscordUrl = "";
    private string _detailWebsiteUrl = "";

    private void ForgetDetails(ServerEndpoint server)
    {
        _detailMods = [];
        (_detailRules, _detailDiscordUrl, _detailWebsiteUrl) = (server.RulesText, server.DiscordUrl, server.WebsiteUrl);
        ListDetailMods.Children.Clear();
        BtnInstallDetailMods.Visibility = BarDetailModProgress.Visibility = Visibility.Collapsed;
        ShowMyNumbers(server, null);
        ShowDetailLinks(server.Tags);
    }

    private void KeepDetails(RemoteServerInfo info)
    {
        _detailMods = info.RequiredMods ?? [];
        if (!string.IsNullOrWhiteSpace(info.RulesText)) _detailRules = info.RulesText;
        if (!string.IsNullOrWhiteSpace(info.DiscordUrl)) _detailDiscordUrl = info.DiscordUrl;
        if (!string.IsNullOrWhiteSpace(info.WebsiteUrl)) _detailWebsiteUrl = info.WebsiteUrl;
        ShowDetailLinks(info.Tags);
    }

    /// <summary>What the player has in that server: what it says now, or what it said the last time.</summary>
    private void ShowMyNumbers(ServerEndpoint server, RemotePlayerProfile? profile)
    {
        if (profile is not null)
        {
            int cars = profile.Stats.OwnedVehicles?.Length ?? 0;
            TxtDetailStats.Text = I18n.F("str.servers.my_numbers_fmt", profile.Stats.Level, profile.Stats.Money, profile.Stats.Bank, cars, profile.ConnectionsCount);
            return;
        }
        TxtDetailStats.Text = FindFavorite(server, server.Address) is { LastJoinedUtc: not null } fav
            ? I18n.F("str.servers.last_numbers_fmt", fav.LastLevel, fav.LastMoney, fav.LastBank)
            : I18n.T("str.online.new_on_server");
    }

    private void ShowStageAddress(ServerEndpoint server)
    {
        string address = StreamerPrivacyService.MaskServerAddress(server.Address, _config.StreamerPrivacyMode);
        TxtDetailMeta.Text = server.ServerVersion.Length > 0 ? $"{address}\n{I18n.F("str.online.server_version_fmt", $"v{server.ServerVersion}")}" : address;
    }

    private void ShowDetailLinks(string[]? tags)
    {
        WrapDetailTags.Children.Clear();
        foreach (string tag in (tags ?? []).Where(t => !string.IsNullOrWhiteSpace(t)).Take(8))
            WrapDetailTags.Children.Add(MakePill(tag.Trim(), FindBrush("Panel2"), FindBrush("Muted")));
        static Visibility If(string text) => text.Trim().Length > 0 ? Visibility.Visible : Visibility.Collapsed;
        (BtnDetailRules.Visibility, BtnDetailDiscord.Visibility, BtnDetailWeb.Visibility) = (If(_detailRules), If(_detailDiscordUrl), If(_detailWebsiteUrl));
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
        if (needsAction) OpenSheet(true);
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

    private async void OnConnectDetailServer(object sender, RoutedEventArgs e)
    {
        if (_detailServer is null) return;
        await ConnectToScarlettServerAsync(_detailServer.Address, null, _detailServer);
    }
}
