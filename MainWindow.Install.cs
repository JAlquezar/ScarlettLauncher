using System.Windows;
using ScarlettLauncher.Services;

namespace ScarlettLauncher;

/// <summary>Installing, updating and repairing the ports.</summary>
public partial class MainWindow
{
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
        SetStatus(I18n.F(forceFull && LarpInstaller.IsInstalled(profile, _config) ? "str.ports.status_repairing_fmt" : "str.ports.status_installing_fmt", profile.Name));
        if (NavPorts.IsChecked != true) NavPlay.IsChecked = true;

        var logProgress = new Progress<string>(OnInstallLine);
        var barProgress = new Progress<double>(OnInstallProgress);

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

            // A port added by hand learns how it starts when it is installed.
            if (profile.IsCustom) ConfigStore.Save(_config);
            AppendLog($"[scarlett] installed {profile.Name} {release.Tag}");
            SetStatus(I18n.F("str.ports.status_installed_fmt", profile.Name, LarpInstaller.ShortTag(profile, release.Tag)));
        }
        catch (OperationCanceledException)
        {
            AppendLog("[scarlett] install cancelled");
            SetStatus(I18n.T("str.ports.status_cancelled"));
        }
        catch (Exception ex)
        {
            AppendLog($"[scarlett] install failed: {ex.Message}");
            SetStatus(I18n.F("str.ports.status_failed_fmt", profile.Name));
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

    private void OnInstallLine(string line)
    {
        AppendLog(line);
        TxtPortInstall.Text = line[(line.IndexOf(']') + 1)..].Trim();
    }

    private void OnInstallProgress(double value)
    {
        BarInstall.Value = Math.Clamp(value, 0, 1);
        BarPortInstall.Value = BarInstall.Value;
    }

    private void OnCancel(object sender, RoutedEventArgs e)
    {
        _installCts?.Cancel();
        SetStatus(I18n.T("str.ports.status_cancelling"));
    }
}
