using System.Windows;
using System.Windows.Controls;
using ScarlettLauncher.Services;

namespace ScarlettLauncher;

public partial class MainWindow
{
    private IReadOnlyList<RunnerProfile> _catalogRunners = RunnerCatalog.LoadLocalOrBuiltIn();
    private readonly Dictionary<string, ReleaseInfo> _latestByRunnerId = new(StringComparer.OrdinalIgnoreCase);
    private CancellationTokenSource? _portsCts;

    private IReadOnlyList<RunnerProfile> AllRunners =>
        RunnerCatalog.MergeWithCustom(_catalogRunners, _config.CustomRunners);

    /// <summary>The ones to choose from: a port no longer offered is only here while it is installed.</summary>
    private IReadOnlyList<RunnerProfile> VisibleRunners => RunnerCatalog.Visible(AllRunners, _config);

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

        await FindInstalledPortsAsync(ct);
        try
        {
            string backend = await BackendDiscoveryService.ResolveEffectiveBackendUrlAsync(_config.MasterServerUrl, ct);
            _catalogRunners = await RunnerCatalog.FetchRemoteCatalogAsync(ct, backend);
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

        await CheckAllInstalledPortsOnStartupAsync(ct);
    }

    private void OnPortsSubTab(object sender, RoutedEventArgs e)
    {
        if (PanelPortsCatalog is null || PanelPortsOptions is null || PanelPortsVersions is null || PanelPortsImport is null)
            return;

        static Visibility Shown(RadioButton? tab) => tab?.IsChecked == true ? Visibility.Visible : Visibility.Collapsed;
        PanelPortsCatalog.Visibility = Shown(TabPortsCatalog);
        PanelPortsOptions.Visibility = Shown(TabPortsOptions);
        PanelPortsVersions.Visibility = Shown(TabPortsVersions);
        PanelPortsImport.Visibility = Shown(TabPortsImport);

        if (TabPortsOptions.IsChecked == true)
            _ = ShowPortOptionsAsync(_optionsPortId ?? _selectedPortId ?? ActiveRunner.Id);
        if (TabPortsVersions.IsChecked == true)
        {
            PopulateVersionsPortSelector();
            _ = RefreshPortVersionsAsync();
        }
        if (TabPortsImport.IsChecked == true)
        {
            RefreshExternalImportView();
            _ = ShowFoundPortsAsync();
        }
    }

    private async void OnRefreshCatalog(object sender, RoutedEventArgs e)
    {
        _portsCts?.Cancel();
        _portsCts?.Dispose();
        _portsCts = new CancellationTokenSource();
        CancellationToken ct = _portsCts.Token;

        BtnRefreshCatalog.IsEnabled = false;
        SetStatus(I18n.T("str.ports.status_refreshing"));

        try
        {
            Task live = RefreshLabAsync();
            string backend = await BackendDiscoveryService.ResolveEffectiveBackendUrlAsync(_config.MasterServerUrl, ct);
            _catalogRunners = await RunnerCatalog.FetchRemoteCatalogAsync(ct, backend);
            await live;

            // Only the ones on this PC and the one being looked at: GitHub answers 60 questions an hour.
            string? looked = _selectedPortId;
            await Task.WhenAll(VisibleRunners
                .Where(r => r.HasReleases && (r.Id == looked || r.Id == ActiveRunner.Id || LarpInstaller.IsInstalled(r, _config)))
                .Select(r => CheckLatestAsync(r, force: true, ct)));

            RenderCatalogCards();
            RefreshStatus();
            SetStatus(I18n.T("str.ports.status_refreshed"));
        }
        catch (OperationCanceledException)
        {
            // Cancelled on close or superseding refresh.
        }
        catch (Exception ex)
        {
            AppendLog($"[scarlett] catalog refresh failed: {ex.Message}");
            SetStatus(I18n.T("str.ports.status_refresh_failed"));
        }
        finally
        {
            BtnRefreshCatalog.IsEnabled = true;
        }
    }

    /// <summary>Asks for the last version of a port and keeps it. What went wrong is kept too, to tell it in its card.</summary>
    private async Task CheckLatestAsync(RunnerProfile runner, bool force, CancellationToken ct)
    {
        try
        {
            ReleaseInfo? release = await LarpInstaller.CheckLatestReleaseAsync(runner, ct, force);
            _releaseProblems.Remove(runner.Id);
            if (release is not null) _latestByRunnerId[runner.Id] = release;
            else _releaseProblems[runner.Id] = I18n.T("str.ports.problem_empty");
        }
        catch (RepoUnavailableException ex)
        {
            _releaseProblems[runner.Id] = I18n.F($"str.ports.problem_{ex.Problem.ToString().ToLowerInvariant()}", ex.Repo.SiteLabel);
            AppendLog($"[scarlett] check {runner.Name} failed: {ex.Message}");
        }
    }

    private void OnToggleAddCustom(object sender, RoutedEventArgs e)
    {
        bool show = BorderAddCustomPort.Visibility != Visibility.Visible || TabPortsCatalog.IsChecked != true;
        if (show) TabPortsCatalog.IsChecked = true;
        BorderAddCustomPort.Visibility = show ? Visibility.Visible : Visibility.Collapsed;
        TxtCustomPortError.Visibility = Visibility.Collapsed;
        TxtCustomPortName.Clear();
        TxtCustomPortRepo.Clear();
        if (show) TxtCustomPortRepo.Focus();
    }

    private void OnSaveCustomPort(object sender, RoutedEventArgs e)
    {
        string? error = RepoSource.Parse(TxtCustomPortRepo.Text) is not { } source ? I18n.T("str.ports.repo_invalid")
            : AllRunners.FirstOrDefault(r => !r.Retired && r.Repo?.Key == source.Key) is { } known ? I18n.F("str.ports.repo_known_fmt", known.Name)
            : null;
        if (error is not null)
        {
            TxtCustomPortError.Text = error;
            TxtCustomPortError.Visibility = Visibility.Visible;
            return;
        }

        RunnerProfile custom = RunnerCatalog.CreateCustom(TxtCustomPortName.Text, RepoSource.Parse(TxtCustomPortRepo.Text)!);
        AddCustomPort(custom);
        OnToggleAddCustom(sender, e);
        FilterPortsAll.IsChecked = true;
        SelectBoardPort(custom.Id);
    }

    private void AddCustomPort(RunnerProfile custom)
    {
        if (AllRunners.Any(r => r.Id.Equals(custom.Id, StringComparison.OrdinalIgnoreCase))) return;
        _config.CustomRunners.Add(custom);
        ConfigStore.Save(_config);
        AppendLog($"[scarlett] added custom port: {custom.Name} ({custom.Repo})");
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
        RenderAllPortViews();
        RenderModsViews();
        SetStatus(I18n.F("str.ports.status_active_fmt", ActiveRunner.Name));
        _ = CheckRunnerUpdateAsync(silent: true);
    }

    private void RemoveCustomPort(string id)
    {
        if (AllRunners.FirstOrDefault(r => r.Id == id) is { } port) PortFinder.Leave(_config, port);
        _config.CustomRunners.RemoveAll(r => r.Id.Equals(id, StringComparison.OrdinalIgnoreCase));
        if (_config.ActiveRunnerId.Equals(id, StringComparison.OrdinalIgnoreCase))
            _config.ActiveRunnerId = RunnerCatalog.DefaultRunnerId;

        ConfigStore.Save(_config);
        RefreshStatus();
        RenderCatalogCards();
    }
}
