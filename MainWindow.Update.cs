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
            TxtLauncherUpdateStatus.Text = I18n.T("str.update.asking");
            SetStatus(I18n.T("str.update.checking"));
        }

        try
        {
            LauncherUpdateCheck found = await LauncherUpdater.CheckAsync(ct);
            switch (found.State)
            {
                case LauncherCheckState.Available:
                    ShowLauncherUpdate(found.Update!, silent);
                    break;
                case LauncherCheckState.Unreachable:  // a notice that is already on screen stays
                    string text = I18n.F("str.home.update_unreachable_fmt", found.Reason);
                    AppendLog($"[scarlett] launcher update check failed: {found.Reason}");
                    ShowLauncherUpdateStatus(text, "Warn");
                    if (!silent) SetStatus(text);
                    break;
                default:
                    _pendingLauncherUpdate = null;
                    BorderLauncherUpdate.Visibility = Visibility.Collapsed;
                    BtnSidebarUpdate.Visibility = Visibility.Collapsed;
                    BtnHeaderUpdate.Visibility = Visibility.Collapsed;
                    ShowLauncherUpdateStatus(I18n.F("str.update.is_last_fmt", LauncherUpdater.CurrentTag), "Ok");
                    if (!silent) SetStatus(I18n.T("str.update.up_to_date"));
                    break;
            }
        }
        catch (OperationCanceledException)
        {
            // Cancelled by a newer check or closing window.
        }
        finally
        {
            if (!silent)
                BtnCheckLauncherUpdate.IsEnabled = !_busy;
        }
    }

    private void ShowLauncherUpdate(LauncherUpdateInfo update, bool silent)
    {
        _pendingLauncherUpdate = update;
        TxtLauncherUpdateBanner.Text = I18n.F("str.home.update_banner_fmt", update.LatestTag, update.CurrentTag);
        BorderLauncherUpdate.Visibility = Visibility.Visible;
        BtnSidebarUpdate.Content = I18n.F("str.home.update_sidebar_fmt", update.LatestTag);
        BtnSidebarUpdate.Visibility = Visibility.Visible;
        BtnHeaderUpdate.Content = I18n.F("str.home.update_sidebar_fmt", update.LatestTag);
        BtnHeaderUpdate.Visibility = Visibility.Visible;
        ShowLauncherUpdateStatus(I18n.F("str.home.latest_avail_fmt", update.LatestTag), "Warn");

        AppendLog($"[scarlett] launcher update available: {update.LatestTag}");
        if (!silent)
            SetStatus(I18n.F("str.update.found_fmt", update.LatestTag));
    }

    private void ShowLauncherUpdateStatus(string text, string brush)
    {
        TxtLauncherUpdateStatus.Text = text;
        TxtLauncherUpdateStatus.Foreground = FindBrush(brush);
        TxtLauncherUpdateStatus.Visibility = Visibility.Visible;
    }

    private async void OnApplyLauncherUpdate(object sender, RoutedEventArgs e)
    {
        if (_pendingLauncherUpdate is null || _busy)
            return;

        if (_runner.IsRunning)
        {
            MessageBox.Show(this, I18n.T("str.update.close_game"),
                "Scarlett Launcher", MessageBoxButton.OK, MessageBoxImage.Information);
            return;
        }

        LauncherUpdateInfo update = _pendingLauncherUpdate;
        var confirm = MessageBox.Show(
            this,
            I18n.F("str.update.ask_fmt", update.LatestTag),
            I18n.T("str.update.ask_title"),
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

        SetStatus(I18n.F("str.update.downloading_fmt", update.LatestTag));
        var logProgress = new Progress<string>(AppendLog);
        var barProgress = new Progress<double>(v => BarLauncherUpdate.Value = Math.Clamp(v, 0, 1));

        try
        {
            string updatedExe = await LauncherUpdater.DownloadAndApplyAsync(
                update, logProgress, barProgress, _launcherUpdateCts.Token);

            SetStatus(I18n.F("str.update.restarting_fmt", update.LatestTag));
            LauncherUpdater.LaunchUpdatedProcess(updatedExe, Environment.ProcessId);
            Application.Current.Shutdown();
        }
        catch (OperationCanceledException)
        {
            AppendLog("[scarlett] launcher self-update cancelled");
            SetStatus(I18n.T("str.update.cancelled"));
        }
        catch (Exception ex)
        {
            AppendLog($"[scarlett] launcher self-update failed: {ex.Message}");
            SetStatus(I18n.T("str.update.failed"));
            MessageBox.Show(this, I18n.F("str.update.failed_fmt", ex.Message),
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
