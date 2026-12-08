using System.IO;
using System.Windows;
using System.Windows.Media;
using ScarlettLauncher.Services;

namespace ScarlettLauncher;

public partial class MainWindow
{
    private void RefreshStatus()
    {
        bool gameOk = GameLocator.IsGameDir(_config.GameDir);
        TxtGameStatus.Text = gameOk ? "Detectado" : "Sin carpeta de juego";
        TxtGameDetail.Text = gameOk
            ? $"{_config.GameDir}  ·  {GameSize(_config.GameDir)}"
            : "Elige la carpeta que contiene game_scarlett_master.exe";

        bool runnerOk = LarpInstaller.IsInstalled(_config);
        TxtRunnerStatus.Text = runnerOk ? "Instalado" : "No instalado";
        TxtRunnerDetail.Text = runnerOk
            ? $"{LarpInstaller.InstalledVersion(_config)}  ·  {_config.RunnerDir}"
            : "Pulsa Instalar LarpCity para descargar el paquete oficial";
        BtnInstall.Content = runnerOk ? "Actualizar runner" : "Instalar LarpCity";
        TxtRunnerBadge.Text = runnerOk ? $"runner: {LarpInstaller.InstalledVersion(_config)}" : "runner: no instalado";

        PreflightReport preflight = PreflightValidator.Validate(_config);
        PipelineCacheInfo cacheInfo = PipelinePreloader.InspectCache(_config);
        TxtCacheStatus.Text = cacheInfo.Summary;

        BtnRepair.Visibility = runnerOk && preflight.HasRunnerErrors ? Visibility.Visible : Visibility.Collapsed;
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
        BtnPreload.IsEnabled = canPlay;
        BtnPreload2.IsEnabled = canPlay;
        BtnStop.IsEnabled = running;
        BtnStop2.IsEnabled = running;
        BtnInstall.IsEnabled = !_busy && !running;
        BtnCheckUpdate.IsEnabled = !_busy && !running;
        BtnRepair.IsEnabled = !_busy && !running;

        if (!gameOk && !runnerOk)
            TxtPlayStatus.Text = "Faltan el juego y el runner";
        else if (!gameOk)
            TxtPlayStatus.Text = "Falta la carpeta del juego";
        else if (!runnerOk)
            TxtPlayStatus.Text = "Falta instalar el runner";
        else if (!preflight.IsReadyToLaunch)
            TxtPlayStatus.Text = "Faltan archivos críticos antes de arrancar";
        else if (running)
            TxtPlayStatus.Text = _runner.IsPreloadRun ? "Precompilando pipelines…" : "En ejecución";
        else if (_runner.LastExit is { } exit)
            TxtPlayStatus.Text = exit.StoppedByUser
                ? "Detenido por el usuario"
                : exit.ExitCode == 0
                    ? "Última sesión finalizada correctamente"
                    : $"Última sesión terminó con código {exit.ExitCode}";
        else
            TxtPlayStatus.Text = "Listo para jugar";

        UpdateRunnerBadgeText();
    }

    private void UpdateRunnerBadgeText()
    {
        if (_latestRelease is null)
        {
            TxtRunnerUpdate.Visibility = Visibility.Collapsed;
            return;
        }

        if (!LarpInstaller.IsInstalled(_config))
        {
            TxtRunnerUpdate.Text = $"Última release disponible: {_latestRelease.Tag}";
            TxtRunnerUpdate.Foreground = FindBrush("Muted");
            TxtRunnerUpdate.Visibility = Visibility.Visible;
            return;
        }

        string? installedTag = LarpInstaller.InstalledTag(_config);
        if (LarpInstaller.IsUpdateAvailable(installedTag, _latestRelease.Tag))
        {
            TxtRunnerUpdate.Text = $"Actualización disponible: {_latestRelease.Tag} (instalada: {installedTag ?? "desconocida"})";
            TxtRunnerUpdate.Foreground = FindBrush("Warn");
            TxtRunnerUpdate.Visibility = Visibility.Visible;
        }
        else
        {
            TxtRunnerUpdate.Text = $"Al día ({installedTag ?? _latestRelease.Tag})";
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

        if (!silent)
        {
            BtnCheckUpdate.IsEnabled = false;
            SetStatus("Comprobando actualizaciones del runner…");
        }

        try
        {
            _latestRelease = await GitHubReleases.GetLatestAsync(_config.Channel, ct);
            UpdateRunnerBadgeText();
            AppendLog($"[scarlett] latest runner release ({_config.Channel}): {_latestRelease.Tag}");
            if (!silent)
                SetStatus($"Última release: {_latestRelease.Tag}");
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
                BtnCheckUpdate.IsEnabled = !_busy && !_runner.IsRunning;
        }
    }

    // ---------------------------------------------------------------- install / repair

    private async void OnInstall(object sender, RoutedEventArgs e) => await RunInstallAsync(forceFull: false);

    private async void OnRepair(object sender, RoutedEventArgs e) => await RunInstallAsync(forceFull: true);

    private async Task RunInstallAsync(bool forceFull)
    {
        if (_busy || _runner.IsRunning)
            return;

        _config.GameDir = TxtGameDir.Text.Trim().Trim('"');
        _config.RunnerDir = TxtRunnerDir.Text.Trim().Trim('"');
        ConfigStore.Save(_config);

        _busy = true;
        RefreshStatus();
        BtnCancel.Visibility = Visibility.Visible;
        BarInstall.Visibility = Visibility.Visible;
        BarInstall.Value = 0;
        _installCts = new CancellationTokenSource();
        SetStatus(forceFull ? "Reparando runner (FULL)…" : "Instalando runner…");
        NavPlay.IsChecked = true;

        var logProgress = new Progress<string>(AppendLog);
        var barProgress = new Progress<double>(value => BarInstall.Value = Math.Clamp(value, 0, 1));

        try
        {
            ReleaseInfo release = await LarpInstaller.InstallAsync(
                _config, logProgress, barProgress, _installCts.Token, forceFull);
            _latestRelease = release;
            WriteOptionsIni();
            AppendLog($"[scarlett] installed {release.Tag}");
            SetStatus($"Runner {release.Tag} instalado");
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

    private void LaunchRunner(string console, bool preload)
    {
        if (_runner.IsRunning || _busy)
            return;

        PreflightReport preflight = PreflightValidator.Validate(_config);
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
        TxtPreloadStatus.Text = preload
            ? "Iniciando precompilado de pipelines (LARP_PRELOAD=1)…"
            : "Arrancando runner…";
        PanelPreload.Visibility = preload ? Visibility.Visible : Visibility.Collapsed;

        NavPlay.IsChecked = true;
        AppendLog($"[scarlett] starting {(preload ? "PRELOAD " : "")}{console} · frame_rate {_config.FrameRate} · stream budget {_config.StreamBudget}");

        try
        {
            _runner.Start(_config, Path.Combine(_config.GameDir, GameLocator.ExeName), preload);
            SetStatus(preload ? "Precompilando pipelines…" : "Jugando");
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
        AppendLog(line);
        if (_pipelineTracker.TryParseLine(line, out PipelineProgressSnapshot snapshot))
        {
            PanelPreload.Visibility = Visibility.Visible;
            BarPreload.IsIndeterminate = snapshot.IsIndeterminate;
            BarPreload.Value = snapshot.Fraction;
            TxtPreloadStatus.Text = snapshot.Label;
        }
    }

    private void OnRunnerExited(RunnerExitInfo exit)
    {
        DiagnosticResult diag = ErrorDiagnostics.Diagnose(exit, _recentLines, LarpInstaller.LarpDir(_config));

        if (!exit.WasPreload && exit.ExitCode == 0 && !_pipelineTracker.IsDone)
            PanelPreload.Visibility = Visibility.Collapsed;

        ShowDiagnostic(diag);
        RefreshStatus();
        SetStatus(diag.Title);
    }

    private void HideDiagnostics()
    {
        BorderDiagnostic.Visibility = Visibility.Collapsed;
        BorderHomeDiagnostic.Visibility = Visibility.Collapsed;
    }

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
