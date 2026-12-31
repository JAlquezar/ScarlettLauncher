using System.Windows;
using System.Windows.Controls;
using ScarlettLauncher.Services;

namespace ScarlettLauncher;

public partial class MainWindow
{
    private readonly Dictionary<string, IReadOnlyList<ReleaseInfo>> _recentReleasesByRunnerId = new(StringComparer.OrdinalIgnoreCase);
    private CancellationTokenSource? _versionsCts;
    private string? _selectedVersionsRunnerId;
    private bool _suppressVersionsEvents;

    private async Task CheckAllInstalledPortsOnStartupAsync(CancellationToken ct)
    {
        PopulateVersionsPortSelector();

        var targets = AllRunners
            .Where(r => r.HasReleases && (LarpInstaller.IsInstalled(r, _config)
                || r.Id.Equals(ActiveRunner.Id, StringComparison.OrdinalIgnoreCase)))
            .ToList();

        var pendingUpdates = new List<(RunnerProfile Runner, ReleaseInfo Release)>();
        foreach (RunnerProfile runner in targets)
        {
            try
            {
                ReleaseInfo? rel = await LarpInstaller.CheckLatestReleaseAsync(runner, ct);
                if (rel is null)
                    continue;

                _latestByRunnerId[runner.Id] = rel;
                if (runner.Id.Equals(ActiveRunner.Id, StringComparison.OrdinalIgnoreCase))
                {
                    _latestRelease = rel;
                    UpdateRunnerBadgeText();
                }

                if (LarpInstaller.IsInstalled(runner, _config)
                    && LarpInstaller.IsUpdateAvailable(LarpInstaller.InstalledTag(runner, _config), rel.Tag))
                {
                    pendingUpdates.Add((runner, rel));
                }
            }
            catch (OperationCanceledException)
            {
                return;
            }
            catch (Exception ex)
            {
                AppendLog($"[scarlett] check {runner.Name} failed: {ex.Message}");
            }
        }

        RenderCatalogCards();
        RefreshStatus();

        if (pendingUpdates.Count == 0)
            return;

        if (!_config.AutoUpdateInstalledPorts)
        {
            AppendLog($"[scarlett] actualizaciones disponibles en {pendingUpdates.Count} port(s) instalado(s)");
            return;
        }

        foreach ((RunnerProfile runner, ReleaseInfo release) in pendingUpdates)
        {
            if (_busy || _runner.IsRunning)
                break;

            AppendLog($"[scarlett] auto-actualizando {runner.Name} -> {release.Tag} (con snapshot previo)…");
            await InstallSpecificReleaseAsync(runner, release, forceFull: false, switchToPlay: false);
        }
    }

    private void OpenPortVersionsTab(string runnerId)
    {
        _selectedVersionsRunnerId = runnerId;
        if (NavPorts is not null)
            NavPorts.IsChecked = true;
        if (TabPortsVersions is not null)
            TabPortsVersions.IsChecked = true;
        PopulateVersionsPortSelector();
        _ = RefreshPortVersionsAsync();
    }

    private RunnerProfile SelectedVersionsRunner()
    {
        string targetId = _selectedVersionsRunnerId ?? ActiveRunner.Id;
        return AllRunners.FirstOrDefault(r => r.Id.Equals(targetId, StringComparison.OrdinalIgnoreCase)) ?? ActiveRunner;
    }

    private void PopulateVersionsPortSelector()
    {
        if (CmbVersionsPort is null || _config is null)
            return;

        _suppressVersionsEvents = true;
        CmbVersionsPort.Items.Clear();
        foreach (RunnerProfile r in VisibleRunners.Where(r => r.HasReleases || LarpInstaller.IsInstalled(r, _config)))
        {
            string installedTag = LarpInstaller.IsInstalled(r, _config) ? $" ({LarpInstaller.ShortTag(r, LarpInstaller.InstalledTag(r, _config) ?? "local")})" : "";
            CmbVersionsPort.Items.Add(new ComboBoxItem { Content = $"{r.Name}{installedTag}", Tag = r.Id });
        }

        SelectCombo(CmbVersionsPort, SelectedVersionsRunner().Id);
        if (ChkAutoUpdatePorts is not null)
            ChkAutoUpdatePorts.IsChecked = _config.AutoUpdateInstalledPorts;
        _suppressVersionsEvents = false;
    }

    private void OnVersionsPortChanged(object sender, SelectionChangedEventArgs e)
    {
        if (_suppressVersionsEvents || CmbVersionsPort is null)
            return;

        _selectedVersionsRunnerId = ComboTag(CmbVersionsPort, ActiveRunner.Id);
        _ = RefreshPortVersionsAsync();
    }

    private void OnAutoUpdatePortsChanged(object sender, RoutedEventArgs e)
    {
        if (_suppressVersionsEvents || _config is null || ChkAutoUpdatePorts is null)
            return;

        _config.AutoUpdateInstalledPorts = ChkAutoUpdatePorts.IsChecked == true;
        ConfigStore.Save(_config);
    }

    private async void OnRefreshVersions(object sender, RoutedEventArgs e) => await RefreshPortVersionsAsync();

    private void OnCreatePortSnapshot(object sender, RoutedEventArgs e)
    {
        RunnerProfile runner = SelectedVersionsRunner();
        try
        {
            PortVersionSnapshot? snap = RunnerVersionService.CreateSnapshotBackup(runner, _config, "Manual snapshot");
            if (snap is null)
            {
                MessageBox.Show(this, I18n.T("str.ports.snapshot_not_installed"), "Scarlett Launcher", MessageBoxButton.OK, MessageBoxImage.Information);
                return;
            }
            RenderPortSnapshots(runner);
            SetStatus(I18n.F("str.ports.snapshot_created_fmt", runner.Name, snap.Tag));
            AppendLog($"[scarlett] created rollback snapshot {snap.FileName}");
        }
        catch (Exception ex)
        {
            MessageBox.Show(this, ex.Message, "Scarlett Launcher", MessageBoxButton.OK, MessageBoxImage.Error);
        }
    }

    private async Task RefreshPortVersionsAsync()
    {
        if (PanelPortsVersions is null || ListPortSnapshots is null || ListPortReleases is null)
            return;

        RunnerProfile runner = SelectedVersionsRunner();
        _versionsCts?.Cancel();
        _versionsCts?.Dispose();
        _versionsCts = new CancellationTokenSource();
        CancellationToken ct = _versionsCts.Token;

        RenderPortSnapshots(runner);
        string installedTag = LarpInstaller.IsInstalled(runner, _config) ? LarpInstaller.ShortTag(runner, LarpInstaller.InstalledTag(runner, _config) ?? "local") : "—";
        TxtVersionsMeta.Text = I18n.F("str.ports.versions_loading_fmt", runner.Name, installedTag);

        if (!runner.HasReleases)
        {
            ListPortReleases.Children.Clear();
            ListPortReleases.Children.Add(new TextBlock { Text = I18n.T("str.ports.releases_none"), Style = (Style)FindResource("Small") });
            TxtVersionsMeta.Text = $"{runner.Name} · {installedTag}";
            return;
        }

        try
        {
            IReadOnlyList<ReleaseInfo> releases = await LarpInstaller.ListRecentReleasesAsync(runner, 12, ct);
            _recentReleasesByRunnerId[runner.Id] = releases;
            if (releases.Count > 0)
                _latestByRunnerId[runner.Id] = releases[0];
            TxtVersionsMeta.Text = $"{runner.Name} · {I18n.T("str.ports.installed_ver")}: {installedTag}";
            RenderPortReleases(runner, releases);
        }
        catch (OperationCanceledException)
        {
            // Cancelled cleanly.
        }
        catch (Exception ex)
        {
            AppendLog($"[scarlett] release history failed ({runner.Name}): {ex.Message}");
            TxtVersionsMeta.Text = $"{runner.Name} · {installedTag}";
            if (_recentReleasesByRunnerId.TryGetValue(runner.Id, out IReadOnlyList<ReleaseInfo>? cached))
                RenderPortReleases(runner, cached);
        }
    }

    private void RenderPortSnapshots(RunnerProfile runner)
    {
        ListPortSnapshots.Children.Clear();
        IReadOnlyList<PortVersionSnapshot> snapshots = RunnerVersionService.ListSnapshots(runner);
        if (snapshots.Count == 0)
        {
            ListPortSnapshots.Children.Add(new TextBlock { Text = I18n.T("str.ports.snapshots_empty"), Style = (Style)FindResource("Small") });
            return;
        }

        foreach (PortVersionSnapshot snap in snapshots)
        {
            var left = new StackPanel { Margin = new Thickness(0, 0, 12, 0) };
            left.Children.Add(new TextBlock { Text = $"{snap.Tag}  ·  {snap.FileName}", Style = (Style)FindResource("H2") });
            string note = string.IsNullOrWhiteSpace(snap.Note) ? "" : $" · {snap.Note}";
            left.Children.Add(new TextBlock
            {
                Text = $"{snap.CreatedLocal:g} · {snap.SizeBytes / 1048576.0:F1} MB{note}",
                Style = (Style)FindResource("Small"),
                Margin = new Thickness(0, 2, 0, 0),
            });

            var actions = new StackPanel { Orientation = Orientation.Horizontal, VerticalAlignment = VerticalAlignment.Center };
            actions.Children.Add(MakeButton(I18n.T("str.ports.rollback_btn"), "BtnAccent", !_busy && !_runner.IsRunning, (_, _) =>
            {
                if (MessageBox.Show(this, I18n.F("str.ports.rollback_confirm_fmt", runner.Name, snap.Tag),
                        "Scarlett Launcher", MessageBoxButton.YesNo, MessageBoxImage.Question) != MessageBoxResult.Yes)
                {
                    return;
                }

                try
                {
                    string restoredTag = RunnerVersionService.RollbackSnapshot(snap.FilePath, runner, _config, new Progress<string>(AppendLog));
                    RenderPortSnapshots(runner);
                    PopulateVersionsPortSelector();
                    RefreshStatus();
                    RenderCatalogCards();
                    SetStatus(I18n.F("str.ports.rollback_done_fmt", runner.Name, restoredTag));
                }
                catch (Exception ex) { MessageBox.Show(this, ex.Message, "Scarlett Launcher", MessageBoxButton.OK, MessageBoxImage.Error); }
            }));
            actions.Children.Add(MakeButton(I18n.T("str.common.delete"), "Btn", true, (_, _) =>
            {
                RunnerVersionService.DeleteSnapshot(snap.FilePath);
                RenderPortSnapshots(runner);
            }, 6));

            ListPortSnapshots.Children.Add(BuildCardFrame(left, actions, FindBrush("Stroke")));
        }
    }

    private void RenderPortReleases(RunnerProfile runner, IReadOnlyList<ReleaseInfo> releases)
    {
        ListPortReleases.Children.Clear();
        if (releases.Count == 0)
        {
            ListPortReleases.Children.Add(new TextBlock { Text = I18n.T("str.ports.releases_none"), Style = (Style)FindResource("Small") });
            return;
        }

        string? installedTag = LarpInstaller.IsInstalled(runner, _config) ? LarpInstaller.InstalledTag(runner, _config) : null;
        foreach (ReleaseInfo rel in releases)
        {
            bool isInstalled = !string.IsNullOrWhiteSpace(installedTag) && installedTag.Equals(rel.Tag, StringComparison.OrdinalIgnoreCase);
            var left = new StackPanel { Margin = new Thickness(0, 0, 12, 0) };
            var head = new WrapPanel();
            head.Children.Add(new TextBlock { Text = LarpInstaller.ShortTag(runner, rel.Tag), Style = (Style)FindResource("H2") });
            if (isInstalled)
                head.Children.Add(MakePill(I18n.T("str.ports.current_badge"), FindBrush("Panel2"), FindBrush("Ok")));
            if (rel.Prerelease)
                head.Children.Add(MakePill("RC / Pre", FindBrush("Panel2"), FindBrush("Warn")));
            left.Children.Add(head);
            left.Children.Add(new TextBlock
            {
                Text = $"{rel.Published:yyyy-MM-dd} · {rel.Title}",
                Style = (Style)FindResource("Small"),
                Margin = new Thickness(0, 2, 0, 0),
                TextTrimming = TextTrimming.CharacterEllipsis,
            });

            var actions = new StackPanel { Orientation = Orientation.Horizontal, VerticalAlignment = VerticalAlignment.Center };
            actions.Children.Add(MakeButton(
                isInstalled ? I18n.T("str.ports.reinstall") : I18n.T("str.ports.install_version_btn"),
                "Btn",
                !_busy && !_runner.IsRunning,
                async (_, _) => await InstallSpecificReleaseAsync(runner, rel, forceFull: !LarpInstaller.IsInstalled(runner, _config), switchToPlay: true)));

            ListPortReleases.Children.Add(BuildCardFrame(left, actions, isInstalled ? FindBrush("Ok") : FindBrush("Stroke")));
        }
    }

    private async Task InstallSpecificReleaseAsync(RunnerProfile profile, ReleaseInfo release, bool forceFull, bool switchToPlay)
    {
        if (_busy || _runner.IsRunning)
            return;

        _config.GameDir = TxtGameDir.Text.Trim().Trim('"');
        _config.RunnerDir = TxtRunnerDir.Text.Trim().Trim('"');
        ConfigStore.Save(_config);

        _busy = true;
        RefreshStatus();
        RenderCatalogCards();
        BtnCancel.Visibility = Visibility.Visible;
        BarInstall.Visibility = Visibility.Visible;
        BarInstall.Value = 0;
        _installCts = new CancellationTokenSource();
        SetStatus(I18n.F("str.ports.status_installing_fmt", $"{profile.Name} {LarpInstaller.ShortTag(profile, release.Tag)}"));
        if (switchToPlay && NavPlay is not null)
            NavPlay.IsChecked = true;

        var logProgress = new Progress<string>(OnInstallLine);
        var barProgress = new Progress<double>(OnInstallProgress);

        try
        {
            ReleaseInfo installed = await LarpInstaller.InstallReleaseAsync(
                profile, release, _config, logProgress, barProgress, _installCts.Token, forceFull, createBackup: true);

            if (string.Equals(profile.Id, ActiveRunner.Id, StringComparison.OrdinalIgnoreCase))
            {
                _latestRelease = installed;
                WriteOptionsIni();
            }

            if (profile.IsCustom) ConfigStore.Save(_config);
            AppendLog($"[scarlett] installed {profile.Name} {installed.Tag}");
            SetStatus(I18n.F("str.ports.status_installed_fmt", profile.Name, LarpInstaller.ShortTag(profile, installed.Tag)));
            PopulateVersionsPortSelector();
            RenderPortSnapshots(profile);
            if (_recentReleasesByRunnerId.TryGetValue(profile.Id, out IReadOnlyList<ReleaseInfo>? cached))
                RenderPortReleases(profile, cached);
        }
        catch (OperationCanceledException)
        {
            AppendLog("[scarlett] install cancelled");
            SetStatus(I18n.T("str.ports.status_cancelled"));
        }
        catch (Exception ex)
        {
            AppendLog($"[scarlett] install failed ({profile.Name}): {ex.Message}");
            SetStatus(I18n.F("str.ports.status_failed_fmt", profile.Name));
            if (switchToPlay)
                MessageBox.Show(this, ex.Message, "Scarlett Launcher", MessageBoxButton.OK, MessageBoxImage.Error);
        }
        finally
        {
            _busy = false;
            _installCts?.Dispose();
            _installCts = null;
            BtnCancel.Visibility = Visibility.Collapsed;
            BarInstall.Visibility = Visibility.Collapsed;
            RefreshStatus();
            RenderCatalogCards();
        }
    }
}
