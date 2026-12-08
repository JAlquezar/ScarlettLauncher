using System.IO;
using System.Windows;
using System.Windows.Controls;
using ScarlettLauncher.Services;

namespace ScarlettLauncher;

public partial class MainWindow
{
    private ServerEndpoint? _detailServer;
    private RemoteServerMod[] _detailMods = Array.Empty<RemoteServerMod>();

    private async Task ShowServerDetailsAsync(ServerEndpoint srv)
    {
        _detailServer = srv;
        _detailMods = Array.Empty<RemoteServerMod>();
        PanelServerDetails.Visibility = Visibility.Visible;
        TxtDetailTitle.Text = srv.Name;
        TxtDetailMeta.Text = $"{srv.Address} · {srv.Region}";
        TxtDetailMotd.Text = !string.IsNullOrWhiteSpace(srv.Motd) ? srv.Motd : srv.Description;
        TxtDetailStats.Text = I18n.T("str.online.loading");
        ListDetailMods.Children.Clear();
        BtnInstallDetailMods.Visibility = Visibility.Collapsed;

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
                TxtDetailTitle.Text = info.Name;
                string transport = string.IsNullOrWhiteSpace(info.TransportMode) ? "native-udp" : info.TransportMode;
                TxtDetailMeta.Text = $"{srv.Address} · {info.PlayersOnline}/{info.MaxPlayers} · {transport}";
                if (!string.IsNullOrWhiteSpace(info.Motd)) TxtDetailMotd.Text = info.Motd;
                _detailMods = info.RequiredMods ?? Array.Empty<RemoteServerMod>();
            }

            if (profile is not null)
            {
                TxtDetailStats.Text = $"Nv.{profile.Stats.Level} · ${profile.Stats.Money:N0} | Banco: ${profile.Stats.Bank:N0} · Conexiones: {profile.ConnectionsCount}";
            }
            else
            {
                FavoriteServerEntry? fav = FindFavorite(srv, srv.Address);
                TxtDetailStats.Text = fav is { LastJoinedUtc: not null }
                    ? $"Caché: Nv.{fav.LastLevel} · ${fav.LastMoney:N0} | Banco: ${fav.LastBank:N0}"
                    : I18n.T("str.online.new_on_server");
            }

            RenderDetailMods();
        }
        catch (Exception ex)
        {
            TxtDetailStats.Text = ex.Message;
        }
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
            string stateText;
            string brushKey;
            if (match is { Enabled: true })
            {
                stateText = I18n.T("str.online.mod_ok");
                brushKey = "Ok";
            }
            else if (match is not null)
            {
                stateText = I18n.T("str.online.mod_disabled");
                brushKey = "Warn";
                if (mod.Required) needsAction = true;
            }
            else
            {
                stateText = I18n.T("str.online.mod_missing");
                brushKey = "Err";
                if (mod.Required) needsAction = true;
            }

            var row = new DockPanel { Margin = new Thickness(0, 0, 0, 6) };
            var badge = MakePill(stateText, FindBrush("Panel2"), FindBrush(brushKey));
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
        string tempDir = Path.Combine(Path.GetTempPath(), "ScarlettServerMods", Guid.NewGuid().ToString("N")[..8]);
        Directory.CreateDirectory(tempDir);

        try
        {
            using var cts = new CancellationTokenSource(TimeSpan.FromMinutes(3));
            IReadOnlyList<InstalledModRecord> localMods = ModManager.LoadAllMods(ActiveRunner, _config);

            foreach (RemoteServerMod mod in _detailMods.Where(m => m.Required))
            {
                InstalledModRecord? match = FindMatchingLocalMod(mod, localMods);
                if (match is { Enabled: true })
                    continue;

                if (match is not null)
                {
                    ModManager.SetModEnabled(match.Id, true, ActiveRunner, _config);
                    continue;
                }

                string fileName = string.IsNullOrWhiteSpace(mod.FileName) ? $"{mod.Id}.zip" : mod.FileName;
                string tempFile = Path.Combine(tempDir, Path.GetFileName(fileName));
                SetStatus(I18n.F("str.online.downloading_mod_fmt", mod.Name));
                await ScarlettServerClient.DownloadServerModAsync(_detailServer.Address, mod, tempFile, cts.Token);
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
            try { if (Directory.Exists(tempDir)) Directory.Delete(tempDir, recursive: true); } catch { /* ignore */ }
            BtnInstallDetailMods.IsEnabled = true;
        }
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
    }
}
