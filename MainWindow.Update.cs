using System.Diagnostics;
using System.Windows;
using ScarlettLauncher.Services;

namespace ScarlettLauncher;

public partial class MainWindow
{
    private LauncherUpdateInfo? _pendingLauncherUpdate;
    private CancellationTokenSource? _launcherUpdateCts;

    private async void OnCheckLauncherUpdate(object sender, RoutedEventArgs e)
    {
        await CheckLauncherUpdateAsync(silent: false);
    }

    private async Task CheckLauncherUpdateAsync(bool silent)
    {
        _launcherUpdateCts?.Cancel();
        _launcherUpdateCts?.Dispose();
        _launcherUpdateCts = new CancellationTokenSource();
        CancellationToken ct = _launcherUpdateCts.Token;

        if (!silent)
        {
            BtnCheckLauncherUpdate.IsEnabled = false;
            TxtLauncherUpdateStatus.Visibility = Visibility.Visible;
            TxtLauncherUpdateStatus.Foreground = FindBrush("Muted");
            TxtLauncherUpdateStatus.Text = "Comprobando releases en GitHub…";
            SetStatus("Comprobando actualizaciones del launcher…");
        }

        try
        {
            LauncherUpdateInfo? update = await LauncherUpdater.CheckForUpdateAsync(ct);
            _pendingLauncherUpdate = update;

            if (update is not null)
            {
                TxtLauncherUpdateBanner.Text =
                    I18n.F("str.home.update_banner_fmt", update.LatestTag, update.CurrentTag);
                BorderLauncherUpdate.Visibility = Visibility.Visible;
                BtnSidebarUpdate.Content = I18n.F("str.home.update_sidebar_fmt", update.LatestTag);
                BtnSidebarUpdate.Visibility = Visibility.Visible;
                BtnHeaderUpdate.Content = I18n.F("str.home.update_sidebar_fmt", update.LatestTag);
                BtnHeaderUpdate.Visibility = Visibility.Visible;

                TxtLauncherUpdateStatus.Text = I18n.F("str.home.latest_avail_fmt", update.LatestTag);
                TxtLauncherUpdateStatus.Foreground = FindBrush("Warn");
                TxtLauncherUpdateStatus.Visibility = Visibility.Visible;

                AppendLog($"[scarlett] launcher update available: {update.LatestTag}");
                if (!silent)
                    SetStatus($"Nueva versión disponible: {update.LatestTag}");
            }
            else
            {
                BorderLauncherUpdate.Visibility = Visibility.Collapsed;
                BtnSidebarUpdate.Visibility = Visibility.Collapsed;
                BtnHeaderUpdate.Visibility = Visibility.Collapsed;

                if (!silent)
                {
                    TxtLauncherUpdateStatus.Text = $"Estás en la última versión ({LauncherUpdater.CurrentTag}).";
                    TxtLauncherUpdateStatus.Foreground = FindBrush("Ok");
                    TxtLauncherUpdateStatus.Visibility = Visibility.Visible;
                    SetStatus("Scarlett Launcher está actualizado");
                }
            }
        }
        catch (OperationCanceledException)
        {
            // Cancelled by a newer check or closing window.
        }
        catch (Exception ex)
        {
            AppendLog($"[scarlett] launcher update check failed: {ex.Message}");
            if (!silent)
            {
                TxtLauncherUpdateStatus.Text = $"No se pudo comprobar: {ex.Message}";
                TxtLauncherUpdateStatus.Foreground = FindBrush("Muted");
                TxtLauncherUpdateStatus.Visibility = Visibility.Visible;
                SetStatus("Error al comprobar actualización del launcher");
            }
        }
        finally
        {
            if (!silent)
                BtnCheckLauncherUpdate.IsEnabled = !_busy;
        }
    }

    private async void OnApplyLauncherUpdate(object sender, RoutedEventArgs e)
    {
        if (_pendingLauncherUpdate is null || _busy)
            return;

        if (_runner.IsRunning)
        {
            MessageBox.Show(this, "Detén el juego/runner antes de actualizar Scarlett Launcher.",
                "Scarlett Launcher", MessageBoxButton.OK, MessageBoxImage.Information);
            return;
        }

        LauncherUpdateInfo update = _pendingLauncherUpdate;
        var confirm = MessageBox.Show(
            this,
            $"Se descargará y aplicará Scarlett Launcher {update.LatestTag} (SHA-256 verificado) y la aplicación se reiniciará.\n\n¿Continuar?",
            "Actualizar Scarlett Launcher",
            MessageBoxButton.YesNo,
            MessageBoxImage.Question);

        if (confirm != MessageBoxResult.Yes)
            return;

        _busy = true;
        RefreshStatus();
        BtnUpdateNow.IsEnabled = false;
        BtnSidebarUpdate.IsEnabled = false;
        BtnHeaderUpdate.IsEnabled = false;
        BtnCheckLauncherUpdate.IsEnabled = false;
        BarLauncherUpdate.Visibility = Visibility.Visible;
        BarLauncherUpdate.Value = 0;

        _launcherUpdateCts?.Cancel();
        _launcherUpdateCts?.Dispose();
        _launcherUpdateCts = new CancellationTokenSource();

        SetStatus($"Descargando actualización {update.LatestTag}…");
        var logProgress = new Progress<string>(AppendLog);
        var barProgress = new Progress<double>(v => BarLauncherUpdate.Value = Math.Clamp(v, 0, 1));

        try
        {
            string updatedExe = await LauncherUpdater.DownloadAndApplyAsync(
                update, logProgress, barProgress, _launcherUpdateCts.Token);

            SetStatus($"Reiniciando a {update.LatestTag}…");
            LauncherUpdater.LaunchUpdatedProcess(updatedExe, Environment.ProcessId);
            Application.Current.Shutdown();
        }
        catch (OperationCanceledException)
        {
            AppendLog("[scarlett] launcher self-update cancelled");
            SetStatus("Actualización cancelada");
        }
        catch (Exception ex)
        {
            AppendLog($"[scarlett] launcher self-update failed: {ex.Message}");
            SetStatus("Error al actualizar el launcher");
            MessageBox.Show(this, $"No se pudo aplicar la actualización:\n\n{ex.Message}",
                "Scarlett Launcher", MessageBoxButton.OK, MessageBoxImage.Error);
        }
        finally
        {
            _busy = false;
            BarLauncherUpdate.Visibility = Visibility.Collapsed;
            BtnUpdateNow.IsEnabled = true;
            BtnSidebarUpdate.IsEnabled = true;
            BtnHeaderUpdate.IsEnabled = true;
            BtnCheckLauncherUpdate.IsEnabled = true;
            RefreshStatus();
        }
    }

    private void OnOpenReleaseNotes(object sender, RoutedEventArgs e)
    {
        string url = _pendingLauncherUpdate?.ReleaseUrl ?? $"{LauncherUpdater.RepoUrl}/releases";
        OpenExternalUrl(url);
    }

    private void OnOpenRepo(object sender, RoutedEventArgs e) => OpenExternalUrl(LauncherUpdater.RepoUrl);

    private void OpenExternalUrl(string url)
    {
        try
        {
            Process.Start(new ProcessStartInfo(url) { UseShellExecute = true });
        }
        catch (Exception ex)
        {
            AppendLog($"[scarlett] open url failed: {ex.Message}");
        }
    }
}
