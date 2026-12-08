using System.Windows;
using System.Windows.Controls;
using System.Windows.Media;
using ScarlettLauncher.Services;

namespace ScarlettLauncher;

public partial class MainWindow
{
    private IReadOnlyList<RunnerProfile> _catalogRunners = RunnerCatalog.LoadLocalOrBuiltIn();
    private readonly Dictionary<string, ReleaseInfo> _latestByRunnerId = new(StringComparer.OrdinalIgnoreCase);
    private PortWatchSnapshot? _portWatchSnapshot;
    private CancellationTokenSource? _portsCts;

    private IReadOnlyList<RunnerProfile> AllRunners =>
        RunnerCatalog.MergeWithCustom(_catalogRunners, _config.CustomRunners);

    private RunnerProfile ActiveRunner =>
        RunnerCatalog.ResolveActive(_config, AllRunners);

    private async Task InitializeCatalogAsync()
    {
        RenderCatalogCards();
        RefreshStatus();

        _portsCts?.Cancel();
        _portsCts?.Dispose();
        _portsCts = new CancellationTokenSource();
        CancellationToken ct = _portsCts.Token;

        try
        {
            _catalogRunners = await RunnerCatalog.FetchRemoteCatalogAsync(ct);
            RenderCatalogCards();
            RefreshStatus();
        }
        catch (OperationCanceledException)
        {
            return;
        }
        catch (Exception ex)
        {
            AppendLog($"[scarlett] catalog sync skipped: {ex.Message}");
        }

        await CheckRunnerUpdateAsync(silent: true);
    }

    private void OnPortsSubTab(object sender, RoutedEventArgs e)
    {
        if (PanelPortsCatalog is null || PanelPortsRadar is null)
            return;

        bool isCatalog = TabPortsCatalog.IsChecked == true;
        PanelPortsCatalog.Visibility = isCatalog ? Visibility.Visible : Visibility.Collapsed;
        PanelPortsRadar.Visibility = isCatalog ? Visibility.Collapsed : Visibility.Visible;

        if (!isCatalog && _portWatchSnapshot is null)
            _ = RefreshPortWatchAsync();
    }

    private async void OnRefreshCatalog(object sender, RoutedEventArgs e)
    {
        _portsCts?.Cancel();
        _portsCts?.Dispose();
        _portsCts = new CancellationTokenSource();
        CancellationToken ct = _portsCts.Token;

        BtnRefreshCatalog.IsEnabled = false;
        SetStatus("Actualizando catálogo de ports y versiones…");

        try
        {
            _catalogRunners = await RunnerCatalog.FetchRemoteCatalogAsync(ct);
            foreach (RunnerProfile runner in AllRunners)
            {
                if (!runner.HasGitHubRepo)
                    continue;

                try
                {
                    ReleaseInfo? rel = await LarpInstaller.CheckLatestReleaseAsync(runner, ct);
                    if (rel is not null)
                        _latestByRunnerId[runner.Id] = rel;
                }
                catch (OperationCanceledException)
                {
                    throw;
                }
                catch (Exception ex)
                {
                    AppendLog($"[scarlett] check {runner.RepoSlug} failed: {ex.Message}");
                }
            }

            RenderCatalogCards();
            RefreshStatus();
            SetStatus("Catálogo de ports actualizado");
        }
        catch (OperationCanceledException)
        {
            // Cancelled on close or superseding refresh.
        }
        catch (Exception ex)
        {
            AppendLog($"[scarlett] catalog refresh failed: {ex.Message}");
            SetStatus("Error actualizando catálogo");
        }
        finally
        {
            BtnRefreshCatalog.IsEnabled = true;
        }
    }

    private void OnToggleAddCustom(object sender, RoutedEventArgs e)
    {
        bool show = BorderAddCustomPort.Visibility != Visibility.Visible;
        BorderAddCustomPort.Visibility = show ? Visibility.Visible : Visibility.Collapsed;
        if (!show)
        {
            TxtCustomPortName.Clear();
            TxtCustomPortRepo.Clear();
        }
    }

    private void OnSaveCustomPort(object sender, RoutedEventArgs e)
    {
        string rawRepo = TxtCustomPortRepo.Text.Trim();
        if (rawRepo.StartsWith("https://github.com/", StringComparison.OrdinalIgnoreCase))
            rawRepo = rawRepo["https://github.com/".Length..].Trim('/');

        string[] parts = rawRepo.Split('/', StringSplitOptions.RemoveEmptyEntries);
        if (parts.Length != 2)
        {
            MessageBox.Show(this, "Indica el repositorio en formato owner/repo (por ejemplo jadeowaowa/scarlett-layer).",
                "Scarlett Launcher", MessageBoxButton.OK, MessageBoxImage.Warning);
            return;
        }

        AddOrActivateCustomPort(RunnerCatalog.CreateCustomFromGitHub(TxtCustomPortName.Text, parts[0], parts[1]), activate: false);
        BorderAddCustomPort.Visibility = Visibility.Collapsed;
        TxtCustomPortName.Clear();
        TxtCustomPortRepo.Clear();
    }

    private void AddOrActivateCustomPort(RunnerProfile custom, bool activate)
    {
        if (!AllRunners.Any(r => r.Id.Equals(custom.Id, StringComparison.OrdinalIgnoreCase)))
        {
            _config.CustomRunners.Add(custom);
            ConfigStore.Save(_config);
            AppendLog($"[scarlett] added custom port: {custom.Name} ({custom.RepoSlug})");
        }

        if (activate)
            SelectRunner(custom.Id);
        else
            RenderCatalogCards();
    }

    private void SelectRunner(string runnerId)
    {
        _config.ActiveRunnerId = runnerId;
        if (runnerId == "larpcity-amd") _config.Channel = "amd";
        else if (runnerId == "larpcity-nvidia") _config.Channel = "nvidia";

        ConfigStore.Save(_config);
        SelectCombo(CmbChannel, _config.Channel);
        RefreshStatus();
        RenderCatalogCards();
        RenderModsViews();
        SetStatus($"Port activo: {ActiveRunner.Name}");
        _ = CheckRunnerUpdateAsync(silent: true);
    }

    private void RenderCatalogCards()
    {
        if (ListRunnerCards is null)
            return;

        ListRunnerCards.Children.Clear();
        RunnerProfile active = ActiveRunner;
        foreach (RunnerProfile runner in AllRunners)
            ListRunnerCards.Children.Add(BuildCatalogCard(runner, active));
    }

    private Border BuildCatalogCard(RunnerProfile runner, RunnerProfile active)
    {
        bool isActive = string.Equals(runner.Id, active.Id, StringComparison.OrdinalIgnoreCase);
        bool installed = LarpInstaller.IsInstalled(runner, _config);
        string? installedTag = installed ? LarpInstaller.InstalledTag(runner, _config) : null;
        _latestByRunnerId.TryGetValue(runner.Id, out ReleaseInfo? latest);
        bool hasUpdate = installed && latest is not null && LarpInstaller.IsUpdateAvailable(installedTag, latest.Tag);

        var left = new StackPanel { Margin = new Thickness(0, 0, 14, 0) };
        var titleLine = new WrapPanel();
        titleLine.Children.Add(new TextBlock { Text = runner.Name, Style = (Style)FindResource("H2") });
        titleLine.Children.Add(MakePill(runner.GpuTag, FindBrush("Panel2"), FindBrush("Muted")));
        if (isActive) titleLine.Children.Add(MakePill(I18n.T("str.common.active"), FindBrush("ScarletDark"), Brushes.White));
        if (runner.IsCustom) titleLine.Children.Add(MakePill(I18n.T("str.common.custom"), FindBrush("Panel2"), FindBrush("Warn")));
        left.Children.Add(titleLine);

        if (!string.IsNullOrWhiteSpace(runner.Description))
            left.Children.Add(new TextBlock { Text = runner.Description, Style = (Style)FindResource("Small"), Margin = new Thickness(0, 4, 0, 4) });

        string statusText = installed
            ? (hasUpdate ? $"Instalado ({installedTag ?? "local"}) · Actualización disponible: {latest!.Tag}"
                         : $"Instalado ({installedTag ?? LarpInstaller.InstalledVersion(runner, _config)})")
            : (latest is not null ? $"No instalado · Última release: {latest.Tag}" : "No instalado");

        Brush statusBrush = hasUpdate ? FindBrush("Warn") : installed ? FindBrush("Ok") : FindBrush("Muted");
        left.Children.Add(new TextBlock
        {
            Text = $"{(runner.HasGitHubRepo ? runner.RepoSlug + "  ·  " : "")}{statusText}",
            FontSize = 12,
            Foreground = statusBrush,
            TextWrapping = TextWrapping.Wrap,
        });

        var actions = new StackPanel { Orientation = Orientation.Horizontal, VerticalAlignment = VerticalAlignment.Center };
        actions.Children.Add(MakeButton(I18n.T(isActive ? "str.ports.in_use" : "str.ports.use"), isActive ? "Btn" : "BtnAccent",
            !isActive && !_busy && !_runner.IsRunning, (_, _) => SelectRunner(runner.Id)));

        if (runner.HasGitHubRepo)
        {
            string installLabel = installed
                ? (hasUpdate ? I18n.F("str.ports.update_btn_fmt", latest!.Tag) : I18n.T("str.ports.reinstall"))
                : I18n.T("str.ports.install");
            actions.Children.Add(MakeButton(installLabel, "Btn", !_busy && !_runner.IsRunning,
                async (_, _) => await InstallSpecificRunnerAsync(runner, forceFull: !installed), 8));
            actions.Children.Add(MakeButton("GitHub", "Btn", true, (_, _) => OpenExternalUrl(runner.RepoUrl), 8));
        }

        if (runner.IsCustom)
            actions.Children.Add(MakeButton(I18n.T("str.common.delete"), "Btn", true, (_, _) => RemoveCustomPort(runner.Id), 8));

        return BuildCardFrame(left, actions, isActive ? FindBrush("Scarlet") : FindBrush("Stroke"));
    }

    private void RemoveCustomPort(string id)
    {
        _config.CustomRunners.RemoveAll(r => r.Id.Equals(id, StringComparison.OrdinalIgnoreCase));
        if (_config.ActiveRunnerId.Equals(id, StringComparison.OrdinalIgnoreCase))
            _config.ActiveRunnerId = "larpcity-nvidia";

        ConfigStore.Save(_config);
        RefreshStatus();
        RenderCatalogCards();
    }

    // ---------------------------------------------------------------- PortWatch VI Radar

    private async void OnRefreshPortWatch(object sender, RoutedEventArgs e) => await RefreshPortWatchAsync();

    private void OnPortWatchFilterChanged(object sender, EventArgs e) => RenderPortWatchCards();

    private async Task RefreshPortWatchAsync()
    {
        _portsCts?.Cancel();
        _portsCts?.Dispose();
        _portsCts = new CancellationTokenSource();

        BtnRefreshPortWatch.IsEnabled = false;
        TxtPortWatchMeta.Text = "Cargando PortWatch VI…";
        SetStatus("Consultando PortWatch VI…");

        try
        {
            _portWatchSnapshot = await PortWatchClient.FetchAsync(_portsCts.Token);
            RenderPortWatchCards();
            SetStatus("PortWatch VI actualizado");
        }
        catch (OperationCanceledException)
        {
            // Cancelled.
        }
        catch (Exception ex)
        {
            TxtPortWatchMeta.Text = $"Error al cargar: {ex.Message}";
            AppendLog($"[scarlett] PortWatch fetch failed: {ex.Message}");
            SetStatus("No se pudo conectar con PortWatch VI");
        }
        finally
        {
            BtnRefreshPortWatch.IsEnabled = true;
        }
    }

    private void RenderPortWatchCards()
    {
        if (ListPortWatchCards is null || _portWatchSnapshot is null)
            return;

        ListPortWatchCards.Children.Clear();
        bool hideDmca = ChkHideDmca.IsChecked == true;
        string query = TxtPortWatchSearch.Text.Trim();

        var filtered = _portWatchSnapshot.Efforts
            .Where(e => !hideDmca || (!e.IsMissing && string.IsNullOrWhiteSpace(e.DmcaDate)))
            .Where(e => string.IsNullOrEmpty(query)
                || e.Name.Contains(query, StringComparison.OrdinalIgnoreCase)
                || e.Repo.Contains(query, StringComparison.OrdinalIgnoreCase)
                || e.Approach.Contains(query, StringComparison.OrdinalIgnoreCase))
            .ToList();

        string updatedText = _portWatchSnapshot.UpdatedAt is { } dt ? dt.ToLocalTime().ToString("yyyy-MM-dd HH:mm") : "—";
        TxtPortWatchMeta.Text = $"{filtered.Count} / {_portWatchSnapshot.Efforts.Count} proyectos · act. {updatedText}";

        foreach (PortWatchEffort effort in filtered)
            ListPortWatchCards.Children.Add(BuildPortWatchCard(effort));
    }

    private Border BuildPortWatchCard(PortWatchEffort effort)
    {
        var left = new StackPanel { Margin = new Thickness(0, 0, 14, 0) };
        var top = new WrapPanel();
        top.Children.Add(new TextBlock { Text = effort.Name, Style = (Style)FindResource("H2") });

        Brush badgeFg = !string.IsNullOrWhiteSpace(effort.DmcaDate) || effort.IsMissing
            ? FindBrush("Err")
            : effort.PlayableScore >= 0.5 ? FindBrush("Ok") : FindBrush("Warn");
        top.Children.Add(MakePill(effort.StatusLabel, FindBrush("Panel2"), badgeFg));
        top.Children.Add(MakePill(effort.Approach, FindBrush("Panel2"), FindBrush("Muted")));
        if (effort.Stars > 0) top.Children.Add(MakePill($"★ {effort.Stars}", FindBrush("Panel2"), FindBrush("Muted")));
        left.Children.Add(top);

        if (!string.IsNullOrWhiteSpace(effort.Summary))
            left.Children.Add(new TextBlock { Text = effort.Summary, Style = (Style)FindResource("Small"), Margin = new Thickness(0, 5, 0, 4) });

        left.Children.Add(new TextBlock
        {
            Text = $"GPU: {effort.GpuSummary}" + (string.IsNullOrWhiteSpace(effort.Repo) ? "" : $"  ·  {effort.Repo}"),
            FontSize = 11,
            Foreground = FindBrush("Muted"),
        });

        var actions = new StackPanel { Orientation = Orientation.Horizontal, VerticalAlignment = VerticalAlignment.Center };
        if (!string.IsNullOrEmpty(effort.RepoUrl))
            actions.Children.Add(MakeButton("Repo", "Btn", true, (_, _) => OpenExternalUrl(effort.RepoUrl)));

        if (effort.HasActiveGitHubRepo)
        {
            actions.Children.Add(MakeButton(I18n.T("str.ports.add_to_catalog"), "BtnAccent", true, (_, _) =>
            {
                AddOrActivateCustomPort(RunnerCatalog.CreateCustomFromGitHub(effort.Name, effort.RepoOwner, effort.RepoName), activate: false);
                TabPortsCatalog.IsChecked = true;
            }, 8));
        }

        return BuildCardFrame(left, actions, FindBrush("Stroke"));
    }

    private Border BuildCardFrame(UIElement left, UIElement actions, Brush borderBrush)
    {
        var row = new Grid();
        row.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(1, GridUnitType.Star) });
        row.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });
        Grid.SetColumn(left, 0);
        Grid.SetColumn(actions, 1);
        row.Children.Add(left);
        row.Children.Add(actions);
        return new Border
        {
            Style = (Style)FindResource("Card"),
            Margin = new Thickness(0, 0, 0, 10),
            BorderBrush = borderBrush,
            Child = row,
        };
    }

    private Button MakeButton(string text, string styleKey, bool enabled, RoutedEventHandler onClick, double leftMargin = 0)
    {
        var btn = new Button
        {
            Content = text,
            Style = (Style)FindResource(styleKey),
            IsEnabled = enabled,
            Margin = new Thickness(leftMargin, 0, 0, 0),
        };
        btn.Click += onClick;
        return btn;
    }

    private static Border MakePill(string text, Brush bg, Brush fg) => new()
    {
        Background = bg,
        CornerRadius = new CornerRadius(4),
        Padding = new Thickness(7, 2, 7, 2),
        Margin = new Thickness(8, 0, 0, 0),
        VerticalAlignment = VerticalAlignment.Center,
        Child = new TextBlock { Text = text, FontSize = 11, Foreground = fg, FontWeight = FontWeights.SemiBold },
    };
}
