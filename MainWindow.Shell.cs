using System.Windows;
using System.Windows.Controls;
using System.Windows.Input;
using System.Windows.Media;
using ScarlettLauncher.Services;

namespace ScarlettLauncher;

public partial class MainWindow
{
    private void InitializeShellChrome()
    {
        StateChanged += OnWindowStateChanged;
        UpdateMaximizeStateUi();
    }

    private void OnWindowStateChanged(object? sender, EventArgs e) => UpdateMaximizeStateUi();

    private void UpdateMaximizeStateUi()
    {
        if (RootFrame is null || BtnWinMax is null)
            return;

        bool maximized = WindowState == WindowState.Maximized;
        RootFrame.Margin = maximized ? new Thickness(7) : new Thickness(0);
        if (BorderWindowFrame is not null)
            BorderWindowFrame.BorderThickness = maximized ? new Thickness(0) : new Thickness(1);
        BtnWinMax.Content = maximized ? "\uE923" : "\uE922";
    }

    private void OnWinMinimize(object sender, RoutedEventArgs e) =>
        WindowState = WindowState.Minimized;

    private void OnWinMaximize(object sender, RoutedEventArgs e) =>
        WindowState = WindowState == WindowState.Maximized ? WindowState.Normal : WindowState.Maximized;

    private void OnWinClose(object sender, RoutedEventArgs e) => Close();

    private void OnToggleQuickLanguage(object sender, RoutedEventArgs e)
    {
        string next = I18n.CurrentCode.StartsWith("es", StringComparison.OrdinalIgnoreCase) ? "en" : "es";
        _config.Language = next;
        ConfigStore.Save(_config);
        I18n.Apply(next);
        PopulateLanguageSelector();
        AppendLog($"[scarlett] UI language toggled via header: {next}");
    }

    private void OnOpenProjectGitHub(object sender, RoutedEventArgs e) =>
        OpenExternalUrl(LauncherUpdater.RepoUrl);

    private void RefreshShellHeader()
    {
        if (TxtHeaderPort is null || TxtHeaderGame is null || DotHeaderPort is null || TxtHeaderLang is null)
            return;

        RunnerProfile active = ActiveRunner;
        bool installed = LarpInstaller.IsInstalled(active, _config);
        _latestByRunnerId.TryGetValue(active.Id, out ReleaseInfo? latest);
        string? installedTag = installed ? LarpInstaller.InstalledTag(active, _config) : null;
        bool hasUpdate = installed && latest is not null && LarpInstaller.IsUpdateAvailable(installedTag, latest.Tag);

        string versionLabel = installed
            ? (installedTag is null ? LarpInstaller.InstalledVersion(active, _config) : LarpInstaller.ShortTag(active, installedTag))
            : I18n.T("str.home.runner_not_installed");

        TxtHeaderPort.Text = $"{active.Name} · {versionLabel}";
        DotHeaderPort.Fill = FindBrush(_runner.IsRunning || hasUpdate ? "Warn" : (installed ? "Ok" : "Muted"));

        bool gameOk = GameLocator.IsGameDir(_config.GameDir);
        TxtHeaderGame.Text = gameOk
            ? $"{I18n.T("str.home.game_detected")} · {GameSize(_config.GameDir)}"
            : I18n.T("str.home.game_missing");

        TxtHeaderLang.Text = I18n.CurrentCode.StartsWith("es", StringComparison.OrdinalIgnoreCase) ? "ES" : "EN";
    }

    private void RefreshHeroBanner()
    {
        if (BorderHeroBanner is null || BrushHeroArtwork is null)
            return;

        RunnerProfile active = ActiveRunner;
        BrushHeroArtwork.ImageSource = PortCoverService.LoadPortHero(_config, active.Id);
        BtnHeroResetCover.Visibility = PortCoverService.HasCustomPortCover(_config, active.Id)
            ? Visibility.Visible
            : Visibility.Collapsed;

        bool gameOk = GameLocator.IsGameDir(_config.GameDir);
        bool runnerOk = LarpInstaller.IsInstalled(active, _config);
        PreflightReport preflight = PreflightValidator.Validate(_config, active);

        TxtHeroEyebrow.Text = I18n.T(gameOk && runnerOk && preflight.IsReadyToLaunch
            ? "str.home.hero_eyebrow_ready"
            : "str.home.hero_eyebrow_setup").ToUpperInvariant();
        TxtHeroPortTitle.Text = active.Name;

        string repoPart = active.HasReleases ? active.RepoSlug : I18n.T("str.common.custom");
        string consoleLabel = string.Equals(_config.ConsoleMode, "series-s", StringComparison.OrdinalIgnoreCase)
            ? "Xbox Series S"
            : "Xbox Series X";
        TxtHeroPortMeta.Text = $"{repoPart}  ·  {active.GpuTag}  ·  {consoleLabel} @ {_config.FrameRate} FPS";

        DotHeroState.Fill = FindBrush(_runner.IsRunning ? "Warn" : (preflight.IsReadyToLaunch ? "Ok" : "Muted"));
        TxtHeroStatusLine.Text = TxtPlayStatus?.Text ?? "—";
    }

    private void RenderSidebarPorts()
    {
        if (ListSidebarPorts is null)
            return;

        ListSidebarPorts.Children.Clear();
        RunnerProfile active = ActiveRunner;

        // Only the ones on this PC and the one in use: the whole list has its own page.
        foreach (RunnerProfile runner in VisibleRunners.Where(r => r.Id == active.Id || LarpInstaller.IsInstalled(r, _config)))
        {
            bool isActive = string.Equals(runner.Id, active.Id, StringComparison.OrdinalIgnoreCase);
            bool installed = LarpInstaller.IsInstalled(runner, _config);
            string? installedTag = installed ? LarpInstaller.InstalledTag(runner, _config) : null;
            _latestByRunnerId.TryGetValue(runner.Id, out ReleaseInfo? latest);
            bool hasUpdate = installed && latest is not null && LarpInstaller.IsUpdateAvailable(installedTag, latest.Tag);

            var row = new Grid();
            row.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });
            row.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(1, GridUnitType.Star) });
            row.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });

            var thumb = new Border
            {
                Width = 28,
                Height = 28,
                CornerRadius = new CornerRadius(6),
                BorderBrush = isActive ? (Brush)FindResource("Scarlet") : FindBrush("Stroke"),
                BorderThickness = new Thickness(1),
                Background = new ImageBrush(PortThumb(runner.Id))
                {
                    Stretch = Stretch.UniformToFill
                },
                Margin = new Thickness(0, 0, 10, 0),
            };
            Grid.SetColumn(thumb, 0);
            row.Children.Add(thumb);

            var title = new TextBlock
            {
                Text = runner.Name,
                FontSize = 12.5,
                FontWeight = isActive ? FontWeights.SemiBold : FontWeights.Normal,
                Foreground = isActive ? Brushes.White : FindBrush("Muted"),
                VerticalAlignment = VerticalAlignment.Center,
                TextTrimming = TextTrimming.CharacterEllipsis,
            };
            Grid.SetColumn(title, 1);
            row.Children.Add(title);

            var dot = new System.Windows.Shapes.Ellipse
            {
                Width = 7,
                Height = 7,
                Fill = FindBrush(hasUpdate ? "Warn" : (installed ? "Ok" : "Muted")),
                VerticalAlignment = VerticalAlignment.Center,
                Margin = new Thickness(8, 0, 2, 0),
            };
            Grid.SetColumn(dot, 2);
            row.Children.Add(dot);

            var item = new Border
            {
                Background = isActive ? (Brush)FindResource("ScarletTint") : Brushes.Transparent,
                BorderBrush = isActive ? (Brush)FindResource("ScarletBorder") : Brushes.Transparent,
                BorderThickness = new Thickness(1),
                CornerRadius = new CornerRadius(8),
                Padding = new Thickness(8, 5, 8, 5),
                Margin = new Thickness(0, 2, 0, 2),
                Cursor = Cursors.Hand,
                Child = row,
            };
            item.MouseEnter += (_, _) =>
            {
                if (!isActive)
                    item.Background = new SolidColorBrush(Color.FromRgb(0x1A, 0x20, 0x29));
            };
            item.MouseLeave += (_, _) =>
            {
                if (!isActive)
                    item.Background = Brushes.Transparent;
            };
            item.MouseLeftButtonUp += (_, _) =>
            {
                SelectRunner(runner.Id);
                if (NavHome is not null && NavPorts?.IsChecked != true)
                    NavHome.IsChecked = true;
            };

            ListSidebarPorts.Children.Add(item);
        }
    }

    private void OnChangeActivePortCover(object sender, RoutedEventArgs e)
    {
        RunnerProfile active = ActiveRunner;
        string? file = PortCoverService.PickImageFile(this, I18n.T("str.ports.pick_cover_title"));
        if (file is null)
            return;

        PortCoverService.SavePortCover(_config, active.Id, file);
        RefreshHeroBanner();
        RenderAllPortViews();
        AppendLog($"[scarlett] updated cover for {active.Name}");
    }

    private void OnResetActivePortCover(object sender, RoutedEventArgs e)
    {
        RunnerProfile active = ActiveRunner;
        PortCoverService.ResetPortCover(_config, active.Id);
        RefreshHeroBanner();
        RenderAllPortViews();
        AppendLog($"[scarlett] reset cover for {active.Name}");
    }
}
