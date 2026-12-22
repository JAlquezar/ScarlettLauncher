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
