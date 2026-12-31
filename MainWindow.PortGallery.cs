using System.Windows;
using System.Windows.Controls;
using System.Windows.Input;
using System.Windows.Media;
using System.Windows.Media.Effects;
using ScarlettLauncher.Services;

namespace ScarlettLauncher;

public partial class MainWindow
{
    private string _homePortFilter = "all";

    private void OnHomePortFilterChanged(object sender, RoutedEventArgs e)
    {
        _homePortFilter = ResolveFilterKey(FilterHomeNvidia, FilterHomeAmd, FilterHomeInstalled);
        RenderHomePortCards();
    }

    private static string ResolveFilterKey(RadioButton? nvidia, RadioButton? amd, RadioButton? installed)
    {
        if (nvidia?.IsChecked == true) return "nvidia";
        if (amd?.IsChecked == true) return "amd";
        if (installed?.IsChecked == true) return "installed";
        return "all";
    }

    private void RenderCatalogCards() => RenderAllPortViews();

    private void RenderAllPortViews()
    {
        RenderHomePortCards();
        RenderPortBoard();
        RenderSidebarPorts();
    }

    private void RenderHomePortCards()
    {
        if (WrapHomePortCards is null)
            return;

        WrapHomePortCards.Children.Clear();
        RunnerProfile active = ActiveRunner;
        foreach (RunnerProfile runner in FilterRunners(_homePortFilter))
            WrapHomePortCards.Children.Add(BuildPortPosterCard(runner, active));
    }

    private IEnumerable<RunnerProfile> FilterRunners(string filter)
    {
        IEnumerable<RunnerProfile> baseList = filter switch
        {
            "nvidia" => VisibleRunners.Where(r => r.GpuTag.Contains("NVIDIA", StringComparison.OrdinalIgnoreCase)),
            "amd" => VisibleRunners.Where(r => r.GpuTag.Contains("AMD", StringComparison.OrdinalIgnoreCase)),
            "installed" => VisibleRunners.Where(r => LarpInstaller.IsInstalled(r, _config)),
            _ => VisibleRunners,
        };

        // First what is on this PC, then what suits its card, best rated first. The whole list is in its own page.
        string vendor = DetectPreferredGpuVendor() ?? "";
        LabSnapshot? lab = PortWatchLab.Shared.Last;
        return baseList
            .OrderByDescending(r => LarpInstaller.IsInstalled(r, _config))
            .ThenByDescending(r => r.GpuTag.Contains(vendor, StringComparison.OrdinalIgnoreCase) && r.ManualReason.Length == 0)
            .ThenByDescending(r => lab?.Find(r.PortWatchId)?.Everyone.Score ?? 0)
            .Take(filter == "all" ? 10 : 30);
    }

    private string? DetectPreferredGpuVendor()
    {
        _detectedGpu ??= HardwareAdvisor.DetectHardware().PrimaryGpu;
        string gpuName = _detectedGpu?.Name ?? "";
        if (gpuName.Contains("NVIDIA", StringComparison.OrdinalIgnoreCase)
            || gpuName.Contains("RTX", StringComparison.OrdinalIgnoreCase)
            || gpuName.Contains("GTX", StringComparison.OrdinalIgnoreCase))
            return "NVIDIA";
        if (gpuName.Contains("AMD", StringComparison.OrdinalIgnoreCase)
            || gpuName.Contains("Radeon", StringComparison.OrdinalIgnoreCase))
            return "AMD";
        if (gpuName.Contains("Intel", StringComparison.OrdinalIgnoreCase))
            return "Intel";
        return null;
    }

    private StackPanel BuildPortPosterCard(RunnerProfile runner, RunnerProfile active)
    {
        bool isActive = string.Equals(runner.Id, active.Id, StringComparison.OrdinalIgnoreCase);
        bool installed = LarpInstaller.IsInstalled(runner, _config);
        string? installedTag = installed ? LarpInstaller.InstalledTag(runner, _config) : null;
        _latestByRunnerId.TryGetValue(runner.Id, out ReleaseInfo? latest);
        bool hasUpdate = installed && latest is not null && LarpInstaller.IsUpdateAvailable(installedTag, latest.Tag);

        var root = new StackPanel { Width = 178, Margin = new Thickness(0, 0, 14, 16) };

        var posterGrid = new Grid();

        // Bottom readable vignette over cover artwork
        var vignette = new Border
        {
            CornerRadius = new CornerRadius(12),
            IsHitTestVisible = false,
            Background = new LinearGradientBrush(
                new GradientStopCollection
                {
                    new(Color.FromArgb(0x24, 0x0A, 0x0C, 0x12), 0.0),
                    new(Color.FromArgb(0x10, 0x0A, 0x0C, 0x12), 0.45),
                    new(Color.FromArgb(0xEB, 0x0A, 0x0C, 0x12), 1.0),
                },
                new Point(0, 0),
                new Point(0, 1)),
        };
        posterGrid.Children.Add(vignette);

        // Top badges (GPU pill + status dot)
        var topBar = new DockPanel { VerticalAlignment = VerticalAlignment.Top, Margin = new Thickness(10, 10, 10, 0) };
        var dot = new System.Windows.Shapes.Ellipse
        {
            Width = 9,
            Height = 9,
            Fill = FindBrush(hasUpdate ? "Warn" : (installed ? "Ok" : "Muted")),
            VerticalAlignment = VerticalAlignment.Center,
            HorizontalAlignment = HorizontalAlignment.Right,
        };
        DockPanel.SetDock(dot, Dock.Right);
        topBar.Children.Add(dot);

        string badgeText = runner.IsCustom ? $"{runner.GpuTag} · {I18n.T("str.common.custom")}" : runner.GpuTag;
        var gpuPill = new Border
        {
            Background = new SolidColorBrush(Color.FromArgb(0xBA, 0x0E, 0x11, 0x18)),
            BorderBrush = new SolidColorBrush(Color.FromArgb(0x45, 0xFF, 0xFF, 0xFF)),
            BorderThickness = new Thickness(1),
            CornerRadius = new CornerRadius(7),
            Padding = new Thickness(7, 2, 7, 2),
            HorizontalAlignment = HorizontalAlignment.Left,
            Child = new TextBlock
            {
                Text = badgeText,
                FontSize = 10,
                FontWeight = FontWeights.SemiBold,
                Foreground = Brushes.White,
            },
        };
        topBar.Children.Add(gpuPill);
        posterGrid.Children.Add(topBar);

        // Bottom port name & repo overlay
        var titleOverlay = new StackPanel
        {
            VerticalAlignment = VerticalAlignment.Bottom,
            Margin = new Thickness(12, 0, 12, 11),
        };
        if (isActive)
        {
            titleOverlay.Children.Add(new Border
            {
                Background = (Brush)FindResource("Scarlet"),
                CornerRadius = new CornerRadius(5),
                Padding = new Thickness(6, 1, 6, 1),
                Margin = new Thickness(0, 0, 0, 5),
                HorizontalAlignment = HorizontalAlignment.Left,
                Child = new TextBlock
                {
                    Text = I18n.T("str.common.active"),
                    FontSize = 9.5,
                    FontWeight = FontWeights.Bold,
                    Foreground = Brushes.White,
                },
            });
        }
        // Without a cover of its own every card has the same picture: the icon tells them apart.
        if (!PortCoverService.HasCustomPortCover(_config, runner.Id))
        {
            titleOverlay.Children.Add(new Border
            {
                Width = 44, Height = 44, CornerRadius = new CornerRadius(10), Margin = new Thickness(0, 0, 0, 8), HorizontalAlignment = HorizontalAlignment.Left,
                Background = new ImageBrush(PortThumb(runner.Id)) { Stretch = Stretch.UniformToFill },
            });
        }
        titleOverlay.Children.Add(new TextBlock
        {
            Text = runner.Name,
            FontSize = 15,
            FontWeight = FontWeights.Bold,
            Foreground = Brushes.White,
            TextTrimming = TextTrimming.CharacterEllipsis,
        });
        if (runner.HasReleases)
        {
            titleOverlay.Children.Add(new TextBlock
            {
                Text = runner.RepoSlug,
                FontSize = 10.5,
                Foreground = new SolidColorBrush(Color.FromRgb(0xC6, 0xCE, 0xDD)),
                TextTrimming = TextTrimming.CharacterEllipsis,
                Margin = new Thickness(0, 1, 0, 0),
            });
        }
        posterGrid.Children.Add(titleOverlay);

        var posterFrame = new Border
        {
            Width = 178,
            Height = 242,
            CornerRadius = new CornerRadius(13),
            BorderBrush = isActive ? (Brush)FindResource("Scarlet") : FindBrush("Stroke"),
            BorderThickness = new Thickness(isActive ? 2 : 1),
            Cursor = Cursors.Hand,
            Background = new ImageBrush(PortCoverService.LoadPortPoster(_config, runner.Id))
            {
                Stretch = Stretch.UniformToFill,
            },
            Child = posterGrid,
        };
        if (isActive)
        {
            posterFrame.Effect = new DropShadowEffect
            {
                Color = Colors.Black,
                BlurRadius = 18,
                ShadowDepth = 3,
                Opacity = 0.55,
            };
        }
        posterFrame.MouseEnter += (_, _) =>
        {
            if (!isActive)
                posterFrame.BorderBrush = FindBrush("StrokeBright");
        };
        posterFrame.MouseLeave += (_, _) =>
        {
            if (!isActive)
                posterFrame.BorderBrush = FindBrush("Stroke");
        };
        posterFrame.MouseLeftButtonUp += (_, _) => SelectRunner(runner.Id);

        var menu = BuildPosterContextMenu(runner, isActive, installed, hasUpdate, latest);
        posterFrame.ContextMenu = menu;
        root.Children.Add(posterFrame);

        // Compact action footer below poster
        var footer = new DockPanel { Margin = new Thickness(2, 7, 2, 0) };
        var menuBtn = new Button
        {
            Content = "⋯",
            Style = (Style)FindResource("HeaderPillBtn"),
            Padding = new Thickness(7, 2, 7, 2),
            FontWeight = FontWeights.Bold,
        };
        menuBtn.Click += (_, _) =>
        {
            menu.PlacementTarget = menuBtn;
            menu.IsOpen = true;
        };
        DockPanel.SetDock(menuBtn, Dock.Right);
        footer.Children.Add(menuBtn);

        string statusLabel = installed
            ? (hasUpdate ? I18n.F("str.ports.update_btn_fmt", LarpInstaller.ShortTag(runner, latest!.Tag))
                : I18n.F("str.ports.state_installed_fmt", LarpInstaller.ShortTag(runner, installedTag ?? "local")))
            : (latest is not null ? $"{I18n.T("str.ports.install")} {LarpInstaller.ShortTag(runner, latest.Tag)}" : I18n.T("str.ports.install"));
        Brush statusColor = hasUpdate ? FindBrush("Warn") : installed ? FindBrush("Ok") : FindBrush("Muted");

        var statusBtn = new TextBlock
        {
            Text = statusLabel,
            FontSize = 11.5,
            FontWeight = hasUpdate || !installed ? FontWeights.SemiBold : FontWeights.Normal,
            Foreground = statusColor,
            VerticalAlignment = VerticalAlignment.Center,
            TextTrimming = TextTrimming.CharacterEllipsis,
            Cursor = runner.HasReleases && !installed ? Cursors.Hand : Cursors.Arrow,
        };
        if (runner.HasReleases && (!installed || hasUpdate))
        {
            statusBtn.MouseLeftButtonUp += async (_, _) =>
            {
                if (!_busy && !_runner.IsRunning)
                    await InstallSpecificRunnerAsync(runner, forceFull: !installed);
            };
        }
        footer.Children.Add(statusBtn);
        root.Children.Add(footer);

        return root;
    }

    private ContextMenu BuildPosterContextMenu(
        RunnerProfile runner,
        bool isActive,
        bool installed,
        bool hasUpdate,
        ReleaseInfo? latest)
    {
        var menu = new ContextMenu();

        var useItem = new MenuItem
        {
            Header = I18n.T(isActive ? "str.ports.in_use" : "str.ports.use"),
            IsEnabled = !isActive && !_busy && !_runner.IsRunning,
        };
        useItem.Click += (_, _) => SelectRunner(runner.Id);
        menu.Items.Add(useItem);

        if (runner.HasReleases)
        {
            string installText = installed
                ? (hasUpdate ? I18n.F("str.ports.update_btn_fmt", latest!.Tag) : I18n.T("str.ports.reinstall"))
                : I18n.T("str.ports.install");
            var installItem = new MenuItem
            {
                Header = installText,
                IsEnabled = !_busy && !_runner.IsRunning,
            };
            installItem.Click += async (_, _) => await InstallSpecificRunnerAsync(runner, forceFull: !installed);
            menu.Items.Add(installItem);

            var versionsItem = new MenuItem { Header = I18n.T("str.ports.versions_menu") };
            versionsItem.Click += (_, _) => OpenPortVersionsTab(runner.Id);
            menu.Items.Add(versionsItem);
        }

        menu.Items.Add(new Separator { Background = FindBrush("Stroke"), Margin = new Thickness(6, 4, 6, 4) });

        var coverItem = new MenuItem { Header = I18n.T("str.ports.change_cover") };
        coverItem.Click += (_, _) =>
        {
            string? file = PortCoverService.PickImageFile(this, I18n.T("str.ports.pick_cover_title"));
            if (file is null)
                return;
            PortCoverService.SavePortCover(_config, runner.Id, file);
            RenderAllPortViews();
            RefreshHeroBanner();
            AppendLog($"[scarlett] updated cover for {runner.Name}");
        };
        menu.Items.Add(coverItem);

        if (PortCoverService.HasCustomPortCover(_config, runner.Id))
        {
            var resetCoverItem = new MenuItem { Header = I18n.T("str.ports.reset_cover") };
            resetCoverItem.Click += (_, _) =>
            {
                PortCoverService.ResetPortCover(_config, runner.Id);
                RenderAllPortViews();
                RefreshHeroBanner();
            };
            menu.Items.Add(resetCoverItem);
        }

        var everyItem = new MenuItem
        {
            Header = I18n.T(PortCoverService.HasCustomDefaultCover(_config) ? "str.ports.reset_default_cover" : "str.ports.default_cover"),
        };
        everyItem.Click += (_, _) => ToggleDefaultPortCover();
        menu.Items.Add(everyItem);

        if (runner.HasReleases)
        {
            var ghItem = new MenuItem { Header = I18n.T("str.ports.open_web") };
            ghItem.Click += (_, _) => OpenExternalUrl(runner.RepoUrl);
            menu.Items.Add(ghItem);
        }

        if (runner.IsCustom)
        {
            var delItem = new MenuItem
            {
                Header = I18n.T("str.common.delete"),
                Foreground = FindBrush("Err"),
            };
            delItem.Click += (_, _) => RemoveCustomPort(runner.Id);
            menu.Items.Add(delItem);
        }

        return menu;
    }

    /// <summary>The image of every port without its own: chosen if there is none, and taken away if there is.</summary>
    private void ToggleDefaultPortCover()
    {
        if (PortCoverService.HasCustomDefaultCover(_config)) PortCoverService.ResetDefaultCover(_config);
        else if (PortCoverService.PickImageFile(this, I18n.T("str.ports.pick_default_cover_title")) is { } file) PortCoverService.SaveDefaultCover(_config, file);
        else return;
        RenderAllPortViews();
        RefreshHeroBanner();
    }
}
