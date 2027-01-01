using System.Diagnostics;
using System.IO;
using System.Text;
using System.Windows;
using System.Windows.Controls;
using Microsoft.Win32;
using ScarlettLauncher.Services;

namespace ScarlettLauncher;

public partial class MainWindow
{
    private void OnDetect(object sender, RoutedEventArgs e)
    {
        SetStatus("Buscando game_scarlett_master.exe…");
        string? found = GameLocator.Candidates(_config).FirstOrDefault();
        if (found is null)
        {
            SetStatus("No encontrado");
            AppendLog("[scarlett] no game folder found; pick it by hand");
            MessageBox.Show(this, "No se encontró ninguna carpeta con game_scarlett_master.exe.\n\nElige la carpeta a mano.",
                "Scarlett Launcher", MessageBoxButton.OK, MessageBoxImage.Information);
            return;
        }

        _config.GameDir = found;
        ConfigStore.Save(_config);
        FillSettings();
        RefreshStatus();
        AppendLog($"[scarlett] game folder: {found}");
        SetStatus("Carpeta del juego detectada");
    }

    private void OnBrowseGame(object sender, RoutedEventArgs e)
    {
        var dialog = new OpenFolderDialog { Title = "Carpeta del juego (game_scarlett_master.exe)" };
        if (dialog.ShowDialog(this) != true)
            return;

        if (!GameLocator.IsGameDir(dialog.FolderName))
        {
            MessageBox.Show(this, "Esa carpeta no contiene game_scarlett_master.exe.", "Scarlett Launcher",
                MessageBoxButton.OK, MessageBoxImage.Warning);
            return;
        }

        _config.GameDir = dialog.FolderName;
        ConfigStore.Save(_config);
        FillSettings();
        RefreshStatus();
    }

    private void OnBrowseRunner(object sender, RoutedEventArgs e)
    {
        var dialog = new OpenFolderDialog { Title = "Carpeta donde se instala el runner" };
        if (dialog.ShowDialog(this) != true)
            return;

        _config.RunnerDir = dialog.FolderName;
        ConfigStore.Save(_config);
        FillSettings();
        RefreshStatus();
        _ = CheckRunnerUpdateAsync(silent: true);
    }

    private void OnOpenRunner(object sender, RoutedEventArgs e)
    {
        try
        {
            Directory.CreateDirectory(_config.RunnerDir);
            Process.Start(new ProcessStartInfo("explorer.exe", $"\"{_config.RunnerDir}\"") { UseShellExecute = true });
        }
        catch (Exception ex)
        {
            AppendLog($"[scarlett] {ex.Message}");
        }
    }

    // ---------------------------------------------------------------- settings

    private void OnSaveSettings(object sender, RoutedEventArgs e)
    {
        string previousChannel = _config.Channel;
        _config.GameDir = TxtGameDir.Text.Trim().Trim('"');
        _config.RunnerDir = TxtRunnerDir.Text.Trim().Trim('"');
        _config.Channel = ComboTag(CmbChannel, "nvidia");
        if (ActiveRunner.Id is "larpcity-nvidia" or "larpcity-amd")
            _config.ActiveRunnerId = string.Equals(_config.Channel, "amd", StringComparison.OrdinalIgnoreCase)
                ? "larpcity-amd"
                : "larpcity-nvidia";

        _config.ConsoleMode = ComboTag(CmbConsole, "series-x");
        _config.FrameRate = int.TryParse(ComboTag(CmbFrameRate, "60"), out int rate) ? rate : 60;
        string budget = TxtStreamBudget.Text.Trim();
        _config.StreamBudget = budget.Length == 0 ? "default" : budget;
        _config.DisplayMode = ComboTag(CmbDisplayMode, "windowed");
        _config.ResolutionOverride = ComboTag(CmbResolution, "");
        _config.Hdr = ChkHdr.IsChecked == true;
        _config.HdrMaxNits = int.TryParse(TxtHdrMaxNits.Text.Trim(), out int maxNits) ? maxNits : 0;
        _config.HdrPaperWhite = int.TryParse(TxtHdrPaperWhite.Text.Trim(), out int paperWhite) ? paperWhite : 0;
        _config.MfgUnlocker = ChkMfg.IsChecked == true;
        _config.SkipIntro = ChkSkipIntro.IsChecked == true;
        if (ChkAsyncCompute is not null) _config.AsyncCompute = ChkAsyncCompute.IsChecked == true;
        if (ChkAllowTearing is not null) _config.AllowTearing = ChkAllowTearing.IsChecked == true;
        if (ChkLazyPipelines is not null) _config.LazyPipelines = ChkLazyPipelines.IsChecked == true;
        _config.AutoCheckLauncherUpdates = ChkAutoUpdateLauncher.IsChecked == true;
        _config.EnableDiscordRpc = ChkDiscordRpc.IsChecked == true;
        _config.DiscordAppId = TxtDiscordAppId.Text.Trim();
        _config.ExtraArgs = TxtExtraArgs.Text.Trim();

        if (budget.Length > 0 && (!int.TryParse(budget, out int mb) || mb < 1 || mb > 1_048_576))
        {
            MessageBox.Show(this, "El presupuesto de streaming es un número de MB (por ejemplo 2000) o se deja vacío.",
                "Scarlett Launcher", MessageBoxButton.OK, MessageBoxImage.Warning);
            return;
        }

        ConfigStore.Save(_config);
        WriteOptionsIni();
        RefreshStatus();
        AppendLog("[scarlett] settings saved");
        SetStatus("Ajustes guardados");

        if (!string.Equals(previousChannel, _config.Channel, StringComparison.OrdinalIgnoreCase))
        {
            RenderCatalogCards();
            _ = CheckRunnerUpdateAsync(silent: true);
        }
    }

    private void WriteOptionsIni()
    {
        RunnerProfile active = ActiveRunner;
        // Of one that somebody else installed, its settings are theirs: it is told the same when it starts.
        if (!active.IsLarpCompatible || !LarpInstaller.IsInstalled(active, _config) || PortFolders.Place(active, _config) is not null)
            return;

        try
        {
            string path = Path.Combine(LarpInstaller.RunnerRootDir(active, _config), "options.ini");
            var ini = OptionsIni.Load(path);
            ini.Set("frame_rate", _config.FrameRate.ToString());
            ini.Set("stream_budget", _config.StreamBudget);
            ini.Save(path);
            AppendLog($"[scarlett] options.ini: frame_rate={_config.FrameRate}, stream_budget={_config.StreamBudget}");
        }
        catch (Exception ex)
        {
            AppendLog($"[scarlett] options.ini not written: {ex.Message}");
        }
    }
}
