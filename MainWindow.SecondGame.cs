using System.Diagnostics;
using System.IO;
using System.Windows;
using ScarlettLauncher.Services;

namespace ScarlettLauncher;

/// <summary>Two games in one PC: the button that opens the second launcher, and what that one does when it opens.</summary>
public partial class MainWindow
{
    private void OnOpenSecondGame(object sender, RoutedEventArgs e)
    {
        string free = (SystemReadinessService.ReadFreeMemoryBytes() / (double)(1L << 30)).ToString("0");
        if (!Ask(I18n.F("str.second.ask_fmt", ActiveRunner.Name, free), MessageBoxImage.Question)) return;
        if (Environment.ProcessPath is not { } exe) return;
        ConfigStore.Save(_config);
        Process.Start(new ProcessStartInfo(exe) { ArgumentList = { "--profile", LauncherProfile.Second }, UseShellExecute = false })?.Dispose();
    }

    private void InitializeSecondGame()
    {
        if (LauncherProfile.IsMain) return;
        Title = I18n.T("str.second.title");
        TxtSidebarVersion.Text = Title;
        BtnSecondGame.Visibility = Visibility.Collapsed;
        BtnCheckLauncherUpdate.Visibility = Visibility.Collapsed;  // the program is the same: the first one updates it
        _ = PrepareSecondGameAsync();
    }

    private async Task PrepareSecondGameAsync()
    {
        AppConfig first = ConfigStore.LoadFrom(Path.Combine(LauncherProfile.MainDir, "config.json"));
        string no = SecondGame.Follow(_config, first, ConfigStore.Dir);
        _busy = true;
        RefreshStatus();
        try
        {
            if (no.Length > 0) throw new InvalidOperationException(no);
            var told = new Progress<int>(percent => SetStatus(I18n.F("str.second.copying_fmt", percent)));
            int last = -1;
            long copied = await Task.Run(() => SecondGame.CopyPort(_config, first, (done, total) =>
            {
                int percent = (int)(done * 100 / Math.Max(1, total));
                if (percent != last) ((IProgress<int>)told).Report(last = percent);
            }));
            ConfigStore.Save(_config);
            AppendLog($"[second] {copied >> 20} MB copied to {SecondGame.Port(_config).Name} in {_config.PortPlaces[_config.ActiveRunnerId].Root}");
            SetStatus(I18n.F("str.second.ready_fmt", _config.Profile.Nickname));
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or InvalidOperationException)
        {
            AppendLog($"[second] {ex.Message}");
            MessageBox.Show(this, I18n.F("str.second.failed_fmt", ex.Message), Title, MessageBoxButton.OK, MessageBoxImage.Warning);
        }
        finally
        {
            _busy = false;
            FillSettings();
            RefreshStatus();
            RenderAllPortViews();
        }
    }
}
