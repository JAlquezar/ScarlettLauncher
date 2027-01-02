using System.IO;
using System.Windows;
using Microsoft.Win32;
using ScarlettLauncher.Services;

namespace ScarlettLauncher;

public partial class MainWindow
{
    private bool _suppressUxProEvents;

    private void InitializeUxProFeatures()
    {
        _suppressUxProEvents = true;
        try
        {
            if (ChkStreamerPrivacyMode is not null)
                ChkStreamerPrivacyMode.IsChecked = _config.StreamerPrivacyMode;
            if (ChkProtectHomeNetwork is not null)
                ChkProtectHomeNetwork.IsChecked = _config.ProtectHomeNetwork;
            if (ChkPingServers is not null)
                ChkPingServers.IsChecked = _config.PingServers;
            if (ChkReturnAfterRestart is not null)
                ChkReturnAfterRestart.IsChecked = _config.ReturnAfterRestart;
            if (ChkFindInstalledPorts is not null)
                ChkFindInstalledPorts.IsChecked = _config.FindInstalledPorts;
            if (ChkChecksBeforePlaying is not null)
                ChkChecksBeforePlaying.IsChecked = _config.ChecksBeforePlaying;

            if (TxtDirectIp is not null && !string.IsNullOrWhiteSpace(_config.CoopRelayAddress) && _config.StreamerPrivacyMode)
                TxtDirectIp.Text = StreamerPrivacyService.MaskServerAddress(_config.CoopRelayAddress, true);
        }
        finally
        {
            _suppressUxProEvents = false;
        }
    }

    private void OnDisplayModeChanged(object sender, System.Windows.Controls.SelectionChangedEventArgs e)
    {
        if (!IsLoaded || _suppressProEvents || _config is null || CmbDisplayMode is null) return;
        string mode = ComboTag(CmbDisplayMode, "borderless");
        if (!string.Equals(_config.DisplayMode, mode, StringComparison.OrdinalIgnoreCase))
        {
            _config.DisplayMode = mode;
            ConfigStore.Save(_config);
            if (CmbMenuDisplay is not null)
            {
                _suppressProEvents = true;
                try { SelectCombo(CmbMenuDisplay, mode); }
                finally { _suppressProEvents = false; }
            }
            SetStatus(mode == "borderless"
                ? I18n.T("str.settings.display_borderless")
                : I18n.T("str.settings.display_windowed"));
        }
    }

    private void OnChecksBeforePlayingChanged(object sender, RoutedEventArgs e)
    {
        if (_suppressUxProEvents) return;
        _config.ChecksBeforePlaying = ChkChecksBeforePlaying?.IsChecked == true;
        ConfigStore.Save(_config);
    }

    private void OnReturnAfterRestartChanged(object sender, RoutedEventArgs e)
    {
        if (_suppressUxProEvents) return;
        _config.ReturnAfterRestart = ChkReturnAfterRestart?.IsChecked == true;
        ConfigStore.Save(_config);
        RefreshActiveSessionConfig();
    }

    private void OnPingServersChanged(object sender, RoutedEventArgs e)
    {
        if (_suppressUxProEvents) return;
        _config.PingServers = ChkPingServers?.IsChecked == true;
        ConfigStore.Save(_config);
    }

    private void OnProtectHomeNetworkChanged(object sender, RoutedEventArgs e)
    {
        if (_suppressUxProEvents) return;
        bool next = ChkProtectHomeNetwork?.IsChecked == true;
        if (_config.ProtectHomeNetwork == next) return;
        _config.ProtectHomeNetwork = next;
        ConfigStore.Save(_config);
        RefreshActiveSessionConfig();
        SetStatus(I18n.T(next ? "str.ux.home_network_on" : "str.ux.home_network_off"));
    }

    private void OnStreamerPrivacyChanged(object sender, RoutedEventArgs e)
    {
        if (_suppressUxProEvents) return;
        bool next = ChkStreamerPrivacyMode?.IsChecked == true;
        if (_config.StreamerPrivacyMode != next)
        {
            _config.StreamerPrivacyMode = next;
            ConfigStore.Save(_config);
            RefreshActiveSessionConfig();
            RefreshLastServerCard();
            SetStatus(I18n.T(_config.StreamerPrivacyMode ? "str.ux.streamer_mode_on" : "str.ux.streamer_mode_off"));
        }
    }

    private async void OnScanLanServers(object sender, RoutedEventArgs e)
    {
        BtnScanLan.IsEnabled = BtnScanHere.IsEnabled = false;
        try
        {
            using var cts = new CancellationTokenSource(TimeSpan.FromMilliseconds(1500));
            IReadOnlyList<ServerEndpoint> found = await LanDiscoveryClient.DiscoverAsync(ct: cts.Token);
            if (found.Count == 0)
            {
                SetStatus(I18n.T("str.ux.lan_none"));
                return;
            }
            List<ServerEndpoint> merged = _masterServers
                .Where(s => !string.Equals(s.ProviderKind, "scarlett-lan", StringComparison.OrdinalIgnoreCase))
                .ToList();
            merged.InsertRange(0, found);
            _masterServers = merged;
            RenderServerCards();
            SetStatus(I18n.F("str.ux.lan_found_fmt", found.Count));
            foreach ((string id, ServerProbeResult answer) in await ServerBrowserTools.ProbeAllConcurrentAsync(found, 4, CancellationToken.None)) _probeResults[id] = answer;
            RenderServerCards();
        }
        finally
        {
            BtnScanLan.IsEnabled = BtnScanHere.IsEnabled = true;
        }
    }

    private void OnExportCrashBundle(object sender, RoutedEventArgs e) => ExportCrashBundleOneClick();
    private async void OnExportSessionLogsZip(object sender, RoutedEventArgs e) => await ExportSessionLogsZipOneClickAsync();
    private void OnBackupIdentityKey(object sender, RoutedEventArgs e) => BackupIdentityKeyOneClick();
    private void OnRestoreIdentityKey(object sender, RoutedEventArgs e) => RestoreIdentityKeyOneClick();

    public async void HandleIncomingDeepLink(string? rawUri)
    {
        if (string.IsNullOrWhiteSpace(rawUri)) return;

        if (!DeepLinkService.TryParseConnectUri(rawUri, out DeepLinkConnectTarget? target) || target is null)
        {
            SetStatus(I18n.T("str.ux.deeplink_invalid"));
            return;
        }

        if (WindowState == WindowState.Minimized)
            WindowState = WindowState.Normal;
        Activate();

        string shownAddr = StreamerPrivacyService.MaskServerAddress(target.ServerAddress, _config.StreamerPrivacyMode);
        SetStatus(I18n.F("str.ux.deeplink_connecting_fmt", target.ServerName ?? shownAddr));

        await ConnectToScarlettServerAsync(
            target.ServerAddress,
            password: null,
            endpoint: new ServerEndpoint
            {
                Id = target.ServerAddress,
                Name = target.ServerName ?? shownAddr,
                Address = target.ServerAddress,
                ProviderKind = "scarlett-server",
            });
    }

    public void ToggleStreamerPrivacyMode()
    {
        _config.StreamerPrivacyMode = !_config.StreamerPrivacyMode;
        ConfigStore.Save(_config);
        RefreshLastServerCard();
        SetStatus(I18n.T(_config.StreamerPrivacyMode ? "str.ux.streamer_mode_on" : "str.ux.streamer_mode_off"));
    }

    public void ExportCrashBundleOneClick()
    {
        string defaultName = $"scarlett-crash-bundle-{DateTime.UtcNow:yyyyMMdd-HHmmss}.zip";
        var dlg = new SaveFileDialog
        {
            Title = "Scarlett Diagnostic Crash Bundle",
            Filter = "ZIP Archive (*.zip)|*.zip",
            FileName = defaultName,
            InitialDirectory = Environment.GetFolderPath(Environment.SpecialFolder.DesktopDirectory),
        };
        if (dlg.ShowDialog(this) != true) return;

        string? installRoot = LarpInstaller.IsInstalled(ActiveRunner, _config)
            ? LarpInstaller.RunnerRootDir(ActiveRunner, _config)
            : null;
        FlushLog();
        string launcherLog = _logFile.FilePath;
        CrashBundleResult result = CrashBundleService.ExportRedactedBundle(_config, installRoot, dlg.FileName, launcherLog, installRoot is null ? null : PortFolders.Mods(ActiveRunner, _config));
        if (result.Ok)
        {
            SetStatus(I18n.F("str.ux.crash_bundle_saved_fmt", result.IncludedFileCount, result.BundlePath));
            MessageBox.Show(this, I18n.F("str.ux.crash_bundle_saved_fmt", result.IncludedFileCount, result.BundlePath), "Scarlett Launcher", MessageBoxButton.OK, MessageBoxImage.Information);
        }
        else
        {
            SetStatus(I18n.F("str.ux.crash_bundle_failed_fmt", result.Message));
            MessageBox.Show(this, I18n.F("str.ux.crash_bundle_failed_fmt", result.Message), "Scarlett Launcher", MessageBoxButton.OK, MessageBoxImage.Warning);
        }
    }

    public async Task ExportSessionLogsZipOneClickAsync()
    {
        if (BtnHeaderExportLogs is not null)
            BtnHeaderExportLogs.IsEnabled = false;
        try
        {
            RunnerProfile runner = ActiveRunner;
            FlushLog();
            string uiLog = _log.ToString();
            SessionLogExportResult res = await Task.Run(() =>
                DiagnosticLogExporter.ExportSessionLogsZip(_config, runner, uiLog));

            if (res.Ok)
            {
                SetStatus(I18n.F("str.ux.logs_zip_saved_fmt", res.FileCount, Path.GetFileName(res.ZipPath)));
                try
                {
                    System.Diagnostics.Process.Start(new System.Diagnostics.ProcessStartInfo(
                        "explorer.exe", $"/select,\"{res.ZipPath}\"")
                    { UseShellExecute = true });
                }
                catch { }
            }
            else
            {
                string msg = I18n.F("str.ux.logs_zip_failed_fmt", res.Message);
                SetStatus(msg);
                MessageBox.Show(this, msg, "Scarlett Launcher", MessageBoxButton.OK, MessageBoxImage.Warning);
            }
        }
        finally
        {
            if (BtnHeaderExportLogs is not null)
                BtnHeaderExportLogs.IsEnabled = true;
        }
    }

    public void BackupIdentityKeyOneClick()
    {
        var dlg = new SaveFileDialog
        {
            Title = "Backup Scarlett Ed25519 Identity",
            Filter = "Scarlett Identity (*.scid.json)|*.scid.json|JSON (*.json)|*.json",
            FileName = $"scarlett-identity-{_config.Profile.Nickname}.scid.json",
        };
        if (dlg.ShowDialog(this) != true) return;

        bool ok = IdentityBackupService.ExportIdentityBackup(
            IdentityBackupService.DefaultKeyPath,
            dlg.FileName,
            _config.Profile.PlayerId,
            _config.Profile.Nickname);
        if (ok)
        {
            SetStatus(I18n.F("str.ux.identity_backup_saved_fmt", dlg.FileName));
            MessageBox.Show(this, I18n.F("str.ux.identity_backup_saved_fmt", dlg.FileName), "Scarlett Launcher", MessageBoxButton.OK, MessageBoxImage.Information);
        }
    }

    public void RestoreIdentityKeyOneClick()
    {
        var dlg = new OpenFileDialog
        {
            Title = "Restore Scarlett Ed25519 Identity",
            Filter = "Scarlett Identity (*.scid.json;*.json)|*.scid.json;*.json",
        };
        if (dlg.ShowDialog(this) != true) return;

        IdentityRestoreResult res = IdentityBackupService.RestoreIdentityBackup(dlg.FileName, IdentityBackupService.DefaultKeyPath);
        if (res.Ok)
        {
            if (!string.IsNullOrWhiteSpace(res.PlayerId)) _config.Profile.PlayerId = res.PlayerId;
            if (!string.IsNullOrWhiteSpace(res.Nickname)) _config.Profile.Nickname = res.Nickname;
            ConfigStore.Save(_config);
            SetStatus(I18n.F("str.ux.identity_restore_ok_fmt", res.Nickname));
            MessageBox.Show(this, I18n.F("str.ux.identity_restore_ok_fmt", res.Nickname), "Scarlett Launcher", MessageBoxButton.OK, MessageBoxImage.Information);
        }
        else
        {
            SetStatus(I18n.F("str.ux.identity_restore_failed_fmt", res.Message));
            MessageBox.Show(this, I18n.F("str.ux.identity_restore_failed_fmt", res.Message), "Scarlett Launcher", MessageBoxButton.OK, MessageBoxImage.Warning);
        }
    }

    private async Task OfferWhitelistRequestAsync(string address, string serverName, string serverMessage)
    {
        MessageBoxResult choice = MessageBox.Show(
            this,
            I18n.F("str.ux.whitelist_prompt_fmt", serverName, serverMessage),
            "Scarlett Launcher",
            MessageBoxButton.YesNo,
            MessageBoxImage.Question);

        if (choice != MessageBoxResult.Yes) return;

        using var cts = new CancellationTokenSource(TimeSpan.FromSeconds(6));
        WhitelistRequestStatusPayload? status = await ScarlettServerClient.SubmitWhitelistRequestAsync(
            address,
            _config.Profile.PlayerId,
            _config.Profile.Nickname,
            note: "Requested from Scarlett Launcher",
            ct: cts.Token);

        if (status?.Whitelisted == true)
        {
            MessageBox.Show(this, I18n.T("str.ux.whitelist_already_ok"), "Scarlett Launcher", MessageBoxButton.OK, MessageBoxImage.Information);
        }
        else if (status?.Ok == true)
        {
            MessageBox.Show(this, I18n.F("str.ux.whitelist_sent_fmt", status.Status, status.Request?.Id ?? "—"), "Scarlett Launcher", MessageBoxButton.OK, MessageBoxImage.Information);
        }
    }
}
