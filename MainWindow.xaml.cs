using System.Diagnostics;
using System.IO;
using System.Text;
using System.Windows;
using System.Windows.Controls;
using Microsoft.Win32;
using ScarlettLauncher.Services;

namespace ScarlettLauncher;

public partial class MainWindow : Window
{
    private const int MaxRecentLines = 200;

    private readonly AppConfig _config;
    private readonly LarpRunner _runner = new();
    private readonly PipelineProgressTracker _pipelineTracker = new();
    private readonly StringBuilder _log = new();
    private readonly List<string> _recentLines = new(MaxRecentLines);
    private CancellationTokenSource? _installCts;
    private CancellationTokenSource? _updateCheckCts;
    private ReleaseInfo? _latestRelease;
    private bool _busy;

    public MainWindow()
    {
        _config = ConfigStore.Load();
        InitializeComponent();
        InitializeShellChrome();
        DarkTitleBar.Apply(this);
        _runner.Line += line => Dispatcher.BeginInvoke(() => OnRunnerLine(line));
        _runner.Exited += info => Dispatcher.BeginInvoke(() => OnRunnerExited(info));
        I18n.LanguageChanged += OnLanguageChanged;
        Loaded += (_, _) => Bootstrap();
        SizeChanged += OnLauncherSizeChanged;
        Closing += OnClosing;
    }

    // ---------------------------------------------------------------- start-up

    private void Bootstrap()
    {
        TxtSidebarVersion.Text = $"v{typeof(MainWindow).Assembly.GetName().Version?.ToString(3) ?? "0.6.0"}";

        if (string.IsNullOrWhiteSpace(_config.RunnerDir))
            _config.RunnerDir = Path.Combine(
                Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "ScarlettLauncher", "ports");

        if (string.IsNullOrWhiteSpace(_config.GameDir))
        {
            string? found = GameLocator.Candidates(_config).FirstOrDefault();
            if (found is not null)
            {
                _config.GameDir = found;
                AppendLog($"[scarlett] game folder found: {found}");
            }
        }

        FillSettings();
        PopulateLanguageSelector();
        PopulateDisplayInfo();
        RefreshStatus();
        InitializeThemeControls();
        InitializeProFeatures();
        InitializeSessionMonitor();
        AppendLog("[scarlett] ready");
        SetStatus(I18n.T("str.status.ready"));
        _ = InitializeCatalogAsync();
        _ = InitializeModsAsync();
        _ = InitializeOnlineAsync();
        if (_config.AutoCheckLauncherUpdates)
            _ = CheckLauncherUpdateAsync(silent: true);

        if (App.ForceTourRequested || !_config.OnboardingTourCompleted || _config.OnboardingTourVersion < LauncherTourVersion)
        {
            Dispatcher.BeginInvoke(async () =>
            {
                await Task.Delay(380);
                if (IsLoaded)
                    StartLauncherTour();
            }, System.Windows.Threading.DispatcherPriority.ApplicationIdle);
        }
    }

    private void OnLanguageChanged()
    {
        if (!Dispatcher.CheckAccess())
        {
            Dispatcher.BeginInvoke(OnLanguageChanged);
            return;
        }

        RefreshStatus();
        RenderAllPortViews();
        RenderModsViews();
        RefreshOnlineView();
        PopulateDisplayInfo();
        RefreshHardwareAndProViews();
        RefreshLastServerCard();
        RefreshActiveSessionLanguage();
        PopulateCharacterAndOnlineSaveUi();
        InitializeOnlineKeybindsUi();
        RefreshLauncherTourLocalization();
        SetStatus(I18n.T("str.status.ready"));
    }

    private void FillSettings()
    {
        TxtGameDir.Text = _config.GameDir;
        TxtRunnerDir.Text = _config.RunnerDir;
        TxtStreamBudget.Text = _config.StreamBudget == "default" ? "" : _config.StreamBudget;
        TxtExtraArgs.Text = _config.ExtraArgs;
        ChkHdr.IsChecked = _config.Hdr;
        TxtHdrMaxNits.Text = _config.HdrMaxNits > 0 ? _config.HdrMaxNits.ToString() : "";
        TxtHdrPaperWhite.Text = _config.HdrPaperWhite > 0 ? _config.HdrPaperWhite.ToString() : "";
        ChkMfg.IsChecked = _config.MfgUnlocker;
        ChkSkipIntro.IsChecked = _config.SkipIntro;
        if (ChkAsyncCompute is not null) ChkAsyncCompute.IsChecked = _config.AsyncCompute;
        if (ChkAllowTearing is not null) ChkAllowTearing.IsChecked = _config.AllowTearing;
        if (ChkLazyPipelines is not null) ChkLazyPipelines.IsChecked = _config.LazyPipelines;
        SyncPrecompileCpuSelectors();
        ChkAutoUpdateLauncher.IsChecked = _config.AutoCheckLauncherUpdates;
        ChkDiscordRpc.IsChecked = _config.EnableDiscordRpc;
        TxtDiscordAppId.Text = _config.DiscordAppId;
        TxtLauncherVersionInfo.Text =
            $"Versión instalada: {LauncherUpdater.CurrentTag}  ·  github.com/{LauncherUpdater.RepoOwner}/{LauncherUpdater.RepoName}";
        SelectCombo(CmbChannel, _config.Channel);
        SelectCombo(CmbConsole, _config.ConsoleMode);
        SelectCombo(CmbFrameRate, _config.FrameRate.ToString());
        SelectCombo(CmbDisplayMode, _config.DisplayMode);
        SelectCombo(CmbResolution, _config.ResolutionOverride);
    }

    private static void SelectCombo(ComboBox box, string tag)
    {
        foreach (var item in box.Items.OfType<ComboBoxItem>())
        {
            if (string.Equals(item.Tag as string, tag, StringComparison.OrdinalIgnoreCase))
            {
                box.SelectedItem = item;
                return;
            }
        }
    }

    private static string ComboTag(ComboBox box, string fallback) =>
        box.SelectedItem is ComboBoxItem { Tag: string tag } ? tag : fallback;

    private static string GameSize(string dir)
    {
        try
        {
            long bytes = new DirectoryInfo(dir).EnumerateFiles("*", SearchOption.TopDirectoryOnly)
                .Where(f => f.Extension.Equals(".rpf", StringComparison.OrdinalIgnoreCase))
                .Sum(f => f.Length);
            return bytes > 0 ? $"{bytes / 1073741824.0:F1} GB en .rpf" : "sin .rpf";
        }
        catch (Exception ex)
        {
            Debug.WriteLine($"[scarlett] GameSize failed: {ex.Message}");
            return "tamaño no disponible";
        }
    }

    private void SetStatus(string text) => TxtStatus.Text = text;

    private static bool TrySetClipboardText(string text)
    {
        for (int attempt = 0; attempt < 3; attempt++)
        {
            try
            {
                Clipboard.SetDataObject(text, false);
                return true;
            }
            catch (System.Runtime.InteropServices.ExternalException)
            {
                Thread.Sleep(30);
            }
        }
        return false;
    }

    private void AppendLog(string line)
    {
        _recentLines.Add(line);
        if (_recentLines.Count > MaxRecentLines)
            _recentLines.RemoveAt(0);

        _log.AppendLine(line);
        if (_log.Length > 600_000)
        {
            string text = _log.ToString();
            _log.Clear();
            _log.Append(text[^300_000..]);
        }

        LogBox.Text = _log.ToString();
        LogBox.ScrollToEnd();
    }

    // ---------------------------------------------------------------- navigation

    private void OnNav(object sender, RoutedEventArgs e)
    {
        if (PageHome is null)
            return;

        PageHome.Visibility = NavHome.IsChecked == true ? Visibility.Visible : Visibility.Collapsed;
        PagePorts.Visibility = NavPorts.IsChecked == true ? Visibility.Visible : Visibility.Collapsed;
        PageMods.Visibility = NavMods.IsChecked == true ? Visibility.Visible : Visibility.Collapsed;
        PageOnline.Visibility = NavOnline.IsChecked == true ? Visibility.Visible : Visibility.Collapsed;
        PagePlay.Visibility = NavPlay.IsChecked == true ? Visibility.Visible : Visibility.Collapsed;
        PageSettings.Visibility = NavSettings.IsChecked == true ? Visibility.Visible : Visibility.Collapsed;

        if (NavMods.IsChecked == true)
            RenderModsViews();
        if (NavOnline.IsChecked == true)
            RefreshOnlineView();
        if (NavSettings.IsChecked == true)
        {
            LoadGraphicsIni();
            LoadControlsIni();
            RefreshHardwareAndProViews();
        }
    }

    private void OnExploreServers(object sender, RoutedEventArgs e)
    {
        NavOnline.IsChecked = true;
        if (TabOnlineServers is not null)
            TabOnlineServers.IsChecked = true;
    }

    // ---------------------------------------------------------------- folders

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
        if (!active.IsLarpCompatible || !LarpInstaller.IsInstalled(active, _config))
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

    private void OnClearLog(object sender, RoutedEventArgs e) => ClearLog();

    private void ClearLog()
    {
        _log.Clear();
        _recentLines.Clear();
        LogBox.Clear();
    }

    private void OnClosing(object? sender, System.ComponentModel.CancelEventArgs e)
    {
        I18n.LanguageChanged -= OnLanguageChanged;
        StopProTelemetry();
        _installCts?.Cancel();
        _updateCheckCts?.Cancel();
        _launcherUpdateCts?.Cancel();
        _portsCts?.Cancel();
        _modsCts?.Cancel();
        _onlineCts?.Cancel();
        _pcSetupCts?.Cancel();
        _importCts?.Cancel();
        _config.GameDir = TxtGameDir.Text.Trim().Trim('"');
        _config.RunnerDir = TxtRunnerDir.Text.Trim().Trim('"');
        try
        {
            ConfigStore.Save(_config);
        }
        catch (Exception ex)
        {
            AppendLog($"[scarlett] config save on close failed: {ex.Message}");
        }

        _sessionMonitor.Dispose();
        _relayHost.Dispose();
        _runner.Dispose();
    }
}
