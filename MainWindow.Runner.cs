using System.IO;
using System.Windows;
using System.Windows.Media;
using ScarlettLauncher.Services;

namespace ScarlettLauncher;

public partial class MainWindow
{
    private void RefreshStatus()
    {
        RunnerProfile active = ActiveRunner;
        TxtRunnerCardHeader.Text = $"RUNNER · {active.Name.ToUpperInvariant()}";

        bool gameOk = GameLocator.IsGameDir(_config.GameDir);
        TxtGameStatus.Text = I18n.T(gameOk ? "str.home.game_detected" : "str.home.game_missing");
        TxtGameDetail.Text = gameOk
            ? $"{_config.GameDir}  ·  {GameSize(_config.GameDir)}"
            : I18n.T("str.home.game_hint");

        bool runnerOk = LarpInstaller.IsInstalled(active, _config);
        string installedVer = LarpInstaller.InstalledVersion(active, _config);
        TxtRunnerStatus.Text = I18n.T(runnerOk ? "str.home.runner_installed" : "str.home.runner_not_installed");
        TxtRunnerDetail.Text = runnerOk
            ? $"{installedVer}  ·  {LarpInstaller.RunnerRootDir(active, _config)}"
            : I18n.F("str.home.runner_hint_fmt", active.Name);
        BtnInstall.Content = I18n.F(runnerOk ? "str.home.runner_update_fmt" : "str.home.runner_install_fmt", active.Name);
        TxtRunnerBadge.Text = runnerOk ? $"runner: {installedVer}" : I18n.F("str.home.badge_not_installed_fmt", active.Name);

        int activeMods = ModManager.LoadAllMods(active, _config).Count(m => m.Enabled);
        PillHomeGame.Text = gameOk
            ? $"{I18n.T("str.home.game_section")}: {I18n.T("str.home.game_detected")}"
            : $"{I18n.T("str.home.game_section")}: {I18n.T("str.home.game_missing")}";
        PillHomeRunner.Text = $"{active.Name}: {(runnerOk ? installedVer : I18n.T("str.home.runner_not_installed"))}";
        PillHomeMods.Text = $"Mods: {activeMods}";
        DotRunnerState.Fill = FindBrush(_runner.IsRunning ? "Warn" : (runnerOk ? "Ok" : "Muted"));

        PreflightReport preflight = PreflightValidator.Validate(_config, active);
        PipelineCacheInfo cacheInfo = PipelinePreloader.InspectCache(_config, active);
        TxtCacheStatus.Text = cacheInfo.Summary;

        BtnPreload.Visibility = active.IsLarpCompatible ? Visibility.Visible : Visibility.Collapsed;
        BtnPreload2.Visibility = active.IsLarpCompatible ? Visibility.Visible : Visibility.Collapsed;
        BtnRepair.Visibility = runnerOk && active.IsLarpCompatible && preflight.HasRunnerErrors
            ? Visibility.Visible
            : Visibility.Collapsed;

        if (!preflight.IsReadyToLaunch || preflight.HasWarnings)
        {
            BorderPreflightWarn.Visibility = Visibility.Visible;
            TxtPreflightDetail.Text = preflight.SummaryText;
        }
        else
        {
            BorderPreflightWarn.Visibility = Visibility.Collapsed;
        }

        bool running = _runner.IsRunning;
        bool canPlay = preflight.IsReadyToLaunch && !running && !_busy;
        BtnPlayX.IsEnabled = canPlay;
        BtnPlayS.IsEnabled = canPlay;
        BtnPlayX2.IsEnabled = canPlay;
        BtnPlayS2.IsEnabled = canPlay;
        BtnPreload.IsEnabled = canPlay && active.IsLarpCompatible;
        BtnPreload2.IsEnabled = canPlay && active.IsLarpCompatible;
        BtnStop.IsEnabled = running;
        BtnStop2.IsEnabled = running;
        BtnInstall.IsEnabled = !_busy && !running && active.HasGitHubRepo;
        BtnCheckUpdate.IsEnabled = !_busy && !running && active.HasGitHubRepo;
        BtnRepair.IsEnabled = !_busy && !running && active.HasGitHubRepo;

        if (!gameOk && !runnerOk)
            TxtPlayStatus.Text = I18n.T("str.home.play_missing_both");
        else if (!gameOk)
            TxtPlayStatus.Text = I18n.T("str.home.play_missing_game");
        else if (!runnerOk)
            TxtPlayStatus.Text = I18n.F("str.home.play_missing_runner_fmt", active.Name);
        else if (!preflight.IsReadyToLaunch)
            TxtPlayStatus.Text = I18n.T("str.home.play_missing_critical");
        else if (running)
            TxtPlayStatus.Text = I18n.T(_runner.IsPreloadRun ? "str.home.play_preloading" : "str.home.play_running");
        else if (_runner.LastExit is { } exit)
            TxtPlayStatus.Text = exit.StoppedByUser
                ? I18n.T("str.home.play_stopped")
                : exit.ExitCode == 0
                    ? I18n.T("str.home.play_exited_ok")
                    : I18n.F("str.home.play_exited_code_fmt", exit.ExitCode);
        else
            TxtPlayStatus.Text = I18n.T("str.home.play_ready");

        UpdateRunnerBadgeText();
        RefreshShellHeader();
        RefreshHeroBanner();
        RenderSidebarPorts();
    }

    private void UpdateRunnerBadgeText()
    {
        RunnerProfile active = ActiveRunner;
        if (_latestByRunnerId.TryGetValue(active.Id, out ReleaseInfo? cached))
            _latestRelease = cached;
        else
            _latestRelease = null;

        if (_latestRelease is null)
        {
            TxtRunnerUpdate.Visibility = Visibility.Collapsed;
            return;
        }

        if (!LarpInstaller.IsInstalled(active, _config))
        {
            TxtRunnerUpdate.Text = I18n.F("str.home.latest_avail_fmt", _latestRelease.Tag);
            TxtRunnerUpdate.Foreground = FindBrush("Muted");
            TxtRunnerUpdate.Visibility = Visibility.Visible;
            return;
        }

        string? installedTag = LarpInstaller.InstalledTag(active, _config);
        if (LarpInstaller.IsUpdateAvailable(installedTag, _latestRelease.Tag))
        {
            TxtRunnerUpdate.Text = I18n.F("str.home.update_avail_fmt", _latestRelease.Tag, installedTag ?? "?");
            TxtRunnerUpdate.Foreground = FindBrush("Warn");
            TxtRunnerUpdate.Visibility = Visibility.Visible;
        }
        else
        {
            TxtRunnerUpdate.Text = I18n.F("str.home.up_to_date_fmt", installedTag ?? _latestRelease.Tag);
            TxtRunnerUpdate.Foreground = FindBrush("Ok");
            TxtRunnerUpdate.Visibility = Visibility.Visible;
        }
    }

    private Brush FindBrush(string key) => (Brush)FindResource(key);

    // ---------------------------------------------------------------- update check

    private async void OnCheckUpdate(object sender, RoutedEventArgs e)
    {
        await CheckRunnerUpdateAsync(silent: false);
    }

    private async Task CheckRunnerUpdateAsync(bool silent)
    {
        _updateCheckCts?.Cancel();
        _updateCheckCts?.Dispose();
        _updateCheckCts = new CancellationTokenSource();
        CancellationToken ct = _updateCheckCts.Token;

        RunnerProfile active = ActiveRunner;
        if (!active.HasGitHubRepo)
            return;

        if (!silent)
        {
            BtnCheckUpdate.IsEnabled = false;
            SetStatus($"Comprobando actualizaciones de {active.Name}…");
        }

        try
        {
            ReleaseInfo? release = await LarpInstaller.CheckLatestReleaseAsync(active, ct);
            if (release is not null)
            {
                _latestByRunnerId[active.Id] = release;
                _latestRelease = release;
                UpdateRunnerBadgeText();
                RenderCatalogCards();
                AppendLog($"[scarlett] latest release ({active.Name}): {release.Tag}");
                if (!silent)
                    SetStatus($"Última release de {active.Name}: {release.Tag}");
            }
            else if (!silent)
            {
                TxtRunnerUpdate.Text = "Sin releases publicadas todavía";
                TxtRunnerUpdate.Foreground = FindBrush("Muted");
                TxtRunnerUpdate.Visibility = Visibility.Visible;
                SetStatus($"{active.Name} aún no tiene releases");
            }
        }
        catch (OperationCanceledException)
        {
            // Superseded by a newer check or window closing.
        }
        catch (Exception ex)
        {
            AppendLog($"[scarlett] update check failed: {ex.Message}");
            if (!silent)
            {
                TxtRunnerUpdate.Text = "Sin conexión al comprobar actualizaciones";
                TxtRunnerUpdate.Foreground = FindBrush("Muted");
                TxtRunnerUpdate.Visibility = Visibility.Visible;
                SetStatus("No se pudo comprobar actualizaciones");
            }
        }
        finally
        {
            if (!silent)
                BtnCheckUpdate.IsEnabled = !_busy && !_runner.IsRunning && active.HasGitHubRepo;
        }
    }

    // ---------------------------------------------------------------- install / repair

    private async void OnInstall(object sender, RoutedEventArgs e) => await InstallSpecificRunnerAsync(ActiveRunner, forceFull: false);

    private async void OnRepair(object sender, RoutedEventArgs e) => await InstallSpecificRunnerAsync(ActiveRunner, forceFull: true);

    private async Task InstallSpecificRunnerAsync(RunnerProfile profile, bool forceFull)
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
        SetStatus(forceFull ? $"Reparando {profile.Name} (FULL)…" : $"Instalando {profile.Name}…");
        NavPlay.IsChecked = true;

        var logProgress = new Progress<string>(AppendLog);
        var barProgress = new Progress<double>(value => BarInstall.Value = Math.Clamp(value, 0, 1));

        try
        {
            ReleaseInfo release = await LarpInstaller.InstallAsync(
                profile, _config, logProgress, barProgress, _installCts.Token, forceFull);
            _latestByRunnerId[profile.Id] = release;
            if (string.Equals(profile.Id, ActiveRunner.Id, StringComparison.OrdinalIgnoreCase))
            {
                _latestRelease = release;
                WriteOptionsIni();
            }

            AppendLog($"[scarlett] installed {profile.Name} {release.Tag}");
            SetStatus($"{profile.Name} {release.Tag} instalado");
        }
        catch (OperationCanceledException)
        {
            AppendLog("[scarlett] install cancelled");
            SetStatus("Instalación cancelada");
        }
        catch (Exception ex)
        {
            AppendLog($"[scarlett] install failed: {ex.Message}");
            SetStatus("Error instalando");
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

    private void OnCancel(object sender, RoutedEventArgs e)
    {
        _installCts?.Cancel();
        SetStatus("Cancelando…");
    }

    // ---------------------------------------------------------------- play & preload

    private void OnPlayX(object sender, RoutedEventArgs e) => LaunchRunner("series-x", preload: false);

    private void OnPlayS(object sender, RoutedEventArgs e) => LaunchRunner("series-s", preload: false);

    private void OnPreload(object sender, RoutedEventArgs e) => LaunchRunner(_config.ConsoleMode, preload: true);

    private void LaunchRunner(string console, bool preload, string? dataDirOverride = null)
    {
        if (_runner.IsRunning || _busy) return;
        RunnerProfile active = ActiveRunner;
        if (!active.IsLarpCompatible) preload = false;
        if (!preload && dataDirOverride is null) dataDirOverride = PrepareActiveSessionDataDirOverride();
        PreflightReport preflight = PreflightValidator.Validate(_config, active);
        if (!preflight.IsReadyToLaunch)
        {
            RefreshStatus();
            MessageBox.Show(this, preflight.SummaryText, "Comprobación previa fallida",
                MessageBoxButton.OK, MessageBoxImage.Warning);
            return;
        }
        _config.ConsoleMode = console;
        ConfigStore.Save(_config);
        WriteOptionsIni();
        SelectCombo(CmbConsole, console);
        ClearLog();
        HideDiagnostics();

        _pipelineTracker.Reset();
        BarPreload.IsIndeterminate = preload;
        BarPreload.Value = 0;
        bool headlessPrecompile = preload && LarpRunner.UsesHeadlessPrecompile(active, LarpInstaller.ExePath(active, _config));
        string cpuLabel = ConfigStore.NormalizeCpuProfile(_config.PrecompileCpuProfile).ToUpperInvariant();
        TxtPreloadStatus.Text = preload
            ? (headlessPrecompile
                ? $"Precompilando shaders/pipelines en segundo plano (sin ventana · CPU: {cpuLabel})…"
                : $"Iniciando precompilado de pipelines (LARP_PRELOAD=1 · CPU: {cpuLabel})…")
            : "Arrancando runner…";
        PanelPreload.Visibility = preload ? Visibility.Visible : Visibility.Collapsed;

        NavPlay.IsChecked = true;
        AppendLog($"[scarlett] starting {active.Name} {(preload ? "PRELOAD " : "")}{console} · frame_rate {_config.FrameRate}");

        try
        {
            PrepareRunnerFolder(active, preload);
            _runner.Start(_config, active, Path.Combine(_config.GameDir, GameLocator.ExeName), preload, dataDirOverride);
            SetStatus(preload ? "Precompilando pipelines…" : $"Jugando ({active.Name})");
        }
        catch (Exception ex)
        {
            PanelPreload.Visibility = Visibility.Collapsed;
            AppendLog($"[scarlett] {ex.Message}");
            SetStatus("No se pudo arrancar");
            MessageBox.Show(this, ex.Message, "Scarlett Launcher", MessageBoxButton.OK, MessageBoxImage.Error);
        }

        RefreshStatus();
    }

    private void OnRunnerLine(string line)
    {
        string clean = PipelineProgressTracker.StripAnsi(line);
        AppendLog(clean);
        if (_pipelineTracker.TryParseLine(clean, out PipelineProgressSnapshot snapshot))
        {
            PanelPreload.Visibility = Visibility.Visible;
            BarPreload.IsIndeterminate = snapshot.IsIndeterminate;
            BarPreload.Value = snapshot.Fraction;
            TxtPreloadStatus.Text = snapshot.Label;
        }
    }

    private void OnRunnerExited(RunnerExitInfo exit)
    {
        DiagnosticResult diag = ErrorDiagnostics.Diagnose(
            exit, _recentLines, LarpInstaller.RunnerRootDir(ActiveRunner, _config));

        if (!exit.WasPreload && exit.ExitCode == 0 && !_pipelineTracker.IsDone)
            PanelPreload.Visibility = Visibility.Collapsed;

        ShowDiagnostic(diag);
        RefreshStatus();
        SetStatus(diag.Title);
    }

    private void HideDiagnostics() { BorderDiagnostic.Visibility = Visibility.Collapsed; BorderHomeDiagnostic.Visibility = Visibility.Collapsed; }

    private void ShowDiagnostic(DiagnosticResult diag)
    {
        if (diag.Severity == DiagnosticSeverity.Success && !(_runner.LastExit?.WasPreload ?? false))
        {
            HideDiagnostics();
            return;
        }

        Brush titleBrush = diag.Severity switch
        {
            DiagnosticSeverity.Success => FindBrush("Ok"),
            DiagnosticSeverity.Warning => FindBrush("Warn"),
            DiagnosticSeverity.Info => FindBrush("Muted"),
            _ => FindBrush("Err")
        };

        TxtDiagTitle.Text = diag.Title;
        TxtDiagTitle.Foreground = titleBrush;
        TxtDiagBody.Text = diag.Explanation;
        TxtDiagAction.Text = diag.ActionSteps;
        TxtDiagAction.Visibility = string.IsNullOrWhiteSpace(diag.ActionSteps) ? Visibility.Collapsed : Visibility.Visible;
        BorderDiagnostic.Visibility = Visibility.Visible;

        TxtHomeDiagTitle.Text = diag.Title;
        TxtHomeDiagTitle.Foreground = titleBrush;
        TxtHomeDiagAction.Text = string.IsNullOrWhiteSpace(diag.ActionSteps) ? diag.Explanation : diag.ActionSteps;
        BorderHomeDiagnostic.Visibility = Visibility.Visible;
    }

    private void OnStop(object sender, RoutedEventArgs e)
    {
        _runner.Stop();
        SetStatus("Deteniendo…");
    }
}
