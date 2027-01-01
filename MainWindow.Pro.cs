using System.Diagnostics;
using System.IO;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Threading;
using ScarlettLauncher.Services;

namespace ScarlettLauncher;

public partial class MainWindow
{
    private readonly DispatcherTimer _telemetryTimer = new() { Interval = TimeSpan.FromMilliseconds(1500) };
    private readonly DiscordIpcClient _discordIpc = new();
    private GpuInfo? _detectedGpu;
    private IReadOnlyList<DxgiDisplayInfo> _dxgiDisplays = Array.Empty<DxgiDisplayInfo>();
    private bool _suppressProEvents;
    private bool _wasRunning;
    private bool _windowMovedThisSession;
    private DateTimeOffset _sessionStartUtc;

    private void InitializeProFeatures()
    {
        _telemetryTimer.Tick += (_, _) => UpdateLiveTelemetryTick();
        _telemetryTimer.Start();
        RefreshHardwareAndProViews();
        RefreshLastServerCard();
        UpdateIdleTelemetryLabel();
        _ = UpdateDiscordPresenceAsync("Scarlett Launcher", I18n.T("str.discord.idle"));
        InitializeUxProFeatures();
    }

    private void StopProTelemetry()
    {
        if (_wasRunning) CommitSessionPlayTime();
        _telemetryTimer.Stop();
        _discordIpc.Dispose();
    }

    private Task UpdateDiscordPresenceAsync(string details, string state) =>
        _discordIpc.UpdatePresenceAsync(_config.EnableDiscordRpc, _config.DiscordAppId, details, state);

    private void RefreshLastServerCard()
    {
        if (BorderLastServer is null || _config is null)
            return;

        RecentServerEntry? recent = _config.RecentServers.OrderByDescending(r => r.LastJoinedUtc).FirstOrDefault();
        if (recent is null)
        {
            BorderLastServer.Visibility = Visibility.Collapsed;
            return;
        }

        BorderLastServer.Visibility = Visibility.Visible;
        TxtLastServerName.Text = recent.Name;
        string displayAddress = StreamerPrivacyService.MaskServerAddress(recent.Address, _config.StreamerPrivacyMode);
        TxtLastServerMeta.Text = $"{displayAddress} · {recent.Region} · {recent.LastJoinedUtc.LocalDateTime:g}";
    }

    private async void OnReconnectLastServer(object sender, RoutedEventArgs e)
    {
        RecentServerEntry? recent = _config.RecentServers.OrderByDescending(r => r.LastJoinedUtc).FirstOrDefault();
        if (recent is null) return;
        await ConnectToScarlettServerAsync(recent.Address, null, new ServerEndpoint
        {
            Id = recent.ServerId,
            Name = recent.Name,
            Address = recent.Address,
            Region = recent.Region,
            ProviderKind = "scarlett-server",
        });
    }

    private void UpdateLiveTelemetryTick()
    {
        if (TxtLiveTelemetry is null || _config is null)
            return;

        bool running = _runner.IsRunning && !_runner.IsPreloadRun;
        if (running && !_wasRunning)
        {
            _wasRunning = true;
            _windowMovedThisSession = false;
            _sessionStartUtc = DateTimeOffset.UtcNow;
            if (_config.AutoBackupSavesOnLaunch)
            {
                SaveBackupEntry? autoBk = SaveBackupService.TryCreateAutoLaunchBackup(ActiveRunner, _config, TimeSpan.FromHours(6));
                if (autoBk is not null)
                {
                    AppendLog($"[scarlett] auto-backup de partidas: {autoBk.FileName}");
                    RenderSaveBackups();
                }
            }
        }
        else if (!running && _wasRunning)
        {
            CommitSessionPlayTime();
            _wasRunning = false;
            UpdateIdleTelemetryLabel();
            return;
        }

        if (!running)
        {
            UpdateIdleTelemetryLabel();
            return;
        }

        int elapsedSec = Math.Max(0, (int)(DateTimeOffset.UtcNow - _sessionStartUtc).TotalSeconds);
        string sessionStr = TimeSpan.FromSeconds(elapsedSec).ToString(@"mm\:ss");
        int? pid = _runner.ProcessId;

        if (pid.HasValue && !_windowMovedThisSession && !string.IsNullOrWhiteSpace(_config.TargetMonitorDevice))
        {
            DxgiDisplayInfo? target = _dxgiDisplays.FirstOrDefault(d =>
                d.DeviceName.Equals(_config.TargetMonitorDevice, StringComparison.OrdinalIgnoreCase));
            if (target is not null && HardwareAdvisor.MoveProcessWindowToDisplay(pid.Value, target, _config.DisplayMode))
                _windowMovedThisSession = true;
        }

        LiveTelemetrySnapshot snap = pid.HasValue
            ? WindowTelemetry.ReadForProcess(pid.Value)
            : new LiveTelemetrySnapshot(false, null, null, null, string.Empty);

        TxtLiveTelemetry.Foreground = FindBrush("Ok");
        TxtLiveTelemetry.Text = snap.Found
            ? I18n.F("str.telemetry.live_fmt",
                snap.Fps?.ToString("0") ?? "—",
                snap.FrameMs?.ToString("0.0") ?? "—",
                snap.Draws?.ToString() ?? "—",
                sessionStr)
            : I18n.F("str.telemetry.running_fmt", sessionStr);
    }

    private void CommitSessionPlayTime()
    {
        long delta = Math.Max(0, (long)(DateTimeOffset.UtcNow - _sessionStartUtc).TotalSeconds);
        if (delta > 0)
        {
            _config.TotalPlaySeconds += delta;
            ConfigStore.Save(_config);
        }
    }

    private void UpdateIdleTelemetryLabel()
    {
        if (TxtLiveTelemetry is null || _config is null) return;
        TxtLiveTelemetry.Foreground = FindBrush("Muted");
        TxtLiveTelemetry.Text = _config.TotalPlaySeconds > 0
            ? I18n.F("str.telemetry.total_fmt", WindowTelemetry.FormatPlayTime(_config.TotalPlaySeconds))
            : string.Empty;
    }

    private void RefreshHardwareAndProViews()
    {
        if (TxtDetectedGpu is null || _config is null)
            return;

        (_detectedGpu, _dxgiDisplays) = HardwareAdvisor.DetectHardware();
        HardwarePreset preset = HardwareAdvisor.RecommendPreset(_detectedGpu);

        TxtDetectedGpu.Text = _detectedGpu is not null
            ? $"GPU: {_detectedGpu.Name} ({_detectedGpu.VramGb} GB VRAM)"
            : I18n.T("str.settings.gpu_unknown");

        TxtHardwareRecommendation.Text = I18n.F("str.settings.hw_recommend_fmt",
            I18n.T(preset.NameKey),
            preset.ConsoleMode,
            preset.StreamBudget,
            preset.FrameRate);

        _suppressProEvents = true;
        CmbTargetMonitor.Items.Clear();
        CmbTargetMonitor.Items.Add(new ComboBoxItem { Content = I18n.T("str.settings.monitor_auto"), Tag = "" });
        foreach (DxgiDisplayInfo d in _dxgiDisplays)
            CmbTargetMonitor.Items.Add(new ComboBoxItem { Content = d.Label, Tag = d.DeviceName });

        SelectCombo(CmbTargetMonitor, _config.TargetMonitorDevice);
        if (ChkAutoBackupSaves is not null)
            ChkAutoBackupSaves.IsChecked = _config.AutoBackupSavesOnLaunch;
        _suppressProEvents = false;

        RenderSaveBackups();
        LoadMenuStyleIni();
    }

    private void OnApplyHardwarePreset(object sender, RoutedEventArgs e)
    {
        HardwarePreset preset = HardwareAdvisor.RecommendPreset(_detectedGpu);
        _config.ConsoleMode = preset.ConsoleMode;
        _config.StreamBudget = preset.StreamBudget;
        _config.FrameRate = preset.FrameRate;
        ConfigStore.Save(_config);
        FillSettings();
        WriteOptionsIni();
        RefreshStatus();
        SetStatus(I18n.F("str.settings.preset_applied_fmt", preset.ConsoleMode, preset.FrameRate));
    }

    private void OnTargetMonitorChanged(object sender, SelectionChangedEventArgs e)
    {
        if (_suppressProEvents || _config is null) return;
        _config.TargetMonitorDevice = ComboTag(CmbTargetMonitor, "");
        ConfigStore.Save(_config);
        SetStatus(I18n.T("str.settings.monitor_saved"));
    }

    private void OnApplyDetectedHdrNits(object sender, RoutedEventArgs e)
    {
        DxgiDisplayInfo? sel = _dxgiDisplays.FirstOrDefault(d =>
            d.DeviceName.Equals(_config.TargetMonitorDevice, StringComparison.OrdinalIgnoreCase))
            ?? _dxgiDisplays.FirstOrDefault(d => d.IsPrimary)
            ?? _dxgiDisplays.FirstOrDefault();

        if (sel is null || !sel.HdrSupported || sel.MaxLuminanceNits <= 0)
        {
            MessageBox.Show(this, I18n.T("str.settings.hdr_not_detected"), "Scarlett Launcher", MessageBoxButton.OK, MessageBoxImage.Information);
            return;
        }

        int maxNits = (int)Math.Round(sel.MaxLuminanceNits);
        _config.Hdr = true;
        _config.HdrMaxNits = maxNits;
        if (_config.HdrPaperWhite <= 0) _config.HdrPaperWhite = 200;
        ConfigStore.Save(_config);
        FillSettings();
        SetStatus(I18n.F("str.settings.hdr_applied_fmt", maxNits));
    }

    // ---------------------------------------------------------------- Save Backups

    private void RenderSaveBackups()
    {
        if (ListSaveBackups is null)
            return;

        if (CmbTransferSaveTarget is not null)
        {
            string? prevTag = CmbTransferSaveTarget.SelectedItem is ComboBoxItem { Tag: string t } ? t : null;
            CmbTransferSaveTarget.Items.Clear();
            foreach (RunnerProfile r in AllRunners.Where(r => !r.Id.Equals(ActiveRunner.Id, StringComparison.OrdinalIgnoreCase)))
            {
                string installedMark = LarpInstaller.IsInstalled(r, _config) ? "" : " (no inst.)";
                CmbTransferSaveTarget.Items.Add(new ComboBoxItem { Content = $"{r.Name}{installedMark}", Tag = r.Id });
            }
            if (!string.IsNullOrEmpty(prevTag))
                SelectCombo(CmbTransferSaveTarget, prevTag);
            if (CmbTransferSaveTarget.SelectedIndex < 0 && CmbTransferSaveTarget.Items.Count > 0)
                CmbTransferSaveTarget.SelectedIndex = 0;
        }

        ListSaveBackups.Children.Clear();
        IReadOnlyList<SaveBackupEntry> backups = SaveBackupService.ListBackups(ActiveRunner);
        if (backups.Count == 0)
        {
            ListSaveBackups.Children.Add(new TextBlock { Text = I18n.T("str.settings.backup_empty"), Style = (Style)FindResource("Small") });
            return;
        }

        foreach (SaveBackupEntry b in backups)
        {
            var left = new StackPanel { Margin = new Thickness(0, 0, 12, 0) };
            left.Children.Add(new TextBlock { Text = b.FileName, Style = (Style)FindResource("H2") });
            string notePart = string.IsNullOrWhiteSpace(b.Note) ? "" : $" · {b.Note}";
            left.Children.Add(new TextBlock
            {
                Text = $"{b.CreatedLocal:g} · {b.SizeBytes / 1024.0:0.#} KB{notePart}",
                Style = (Style)FindResource("Small"),
                Margin = new Thickness(0, 2, 0, 0),
            });

            var actions = new StackPanel { Orientation = Orientation.Horizontal, VerticalAlignment = VerticalAlignment.Center };
            actions.Children.Add(MakeButton(I18n.T("str.settings.backup_restore"), "BtnAccent", true, (_, _) =>
            {
                if (MessageBox.Show(this, I18n.F("str.settings.backup_restore_confirm_fmt", b.FileName),
                        "Scarlett Launcher", MessageBoxButton.YesNo, MessageBoxImage.Question) != MessageBoxResult.Yes)
                {
                    return;
                }
                try
                {
                    int restoredFiles = SaveBackupService.RestoreBackup(b.FilePath, ActiveRunner, _config);
                    RenderSaveBackups();
                    string statusMsg = I18n.F("str.settings.restored_files_fmt", I18n.F("str.settings.backup_restored_fmt", b.FileName), restoredFiles);
                    SetStatus(statusMsg);
                    AppendLog($"[scarlett] {statusMsg}");
                }
                catch (Exception ex) { MessageBox.Show(this, ex.Message, "Scarlett Launcher", MessageBoxButton.OK, MessageBoxImage.Error); }
            }));
            actions.Children.Add(MakeButton(I18n.T("str.common.delete"), "Btn", true, (_, _) =>
            {
                SaveBackupService.DeleteBackup(b.FilePath);
                RenderSaveBackups();
            }, 6));

            ListSaveBackups.Children.Add(BuildCardFrame(left, actions, FindBrush("Stroke")));
        }
    }

    private void OnCreateSaveBackup(object sender, RoutedEventArgs e)
    {
        try
        {
            SaveBackupEntry entry = SaveBackupService.CreateBackup(ActiveRunner, _config, TxtBackupNote.Text);
            TxtBackupNote.Clear();
            RenderSaveBackups();
            SetStatus(I18n.F("str.settings.backup_created_fmt", entry.FileName));
        }
        catch (Exception ex) { MessageBox.Show(this, ex.Message, "Scarlett Launcher", MessageBoxButton.OK, MessageBoxImage.Information); }
    }

    private void OnOpenBackupsDir(object sender, RoutedEventArgs e)
    {
        string dir = SaveBackupService.BackupsDir(ActiveRunner.Id);
        Directory.CreateDirectory(dir);
        Process.Start(new ProcessStartInfo("explorer.exe", $"\"{dir}\"") { UseShellExecute = true });
    }

    private void OnAutoBackupSavesChanged(object sender, RoutedEventArgs e)
    {
        if (_suppressProEvents || _config is null || ChkAutoBackupSaves is null) return;
        _config.AutoBackupSavesOnLaunch = ChkAutoBackupSaves.IsChecked == true;
        ConfigStore.Save(_config);
    }

    private void OnCopySaveToPort(object sender, RoutedEventArgs e)
    {
        string targetId = ComboTag(CmbTransferSaveTarget, "");
        RunnerProfile? target = AllRunners.FirstOrDefault(r => r.Id.Equals(targetId, StringComparison.OrdinalIgnoreCase));
        if (target is null) return;
        try
        {
            int files = SaveBackupService.TransferSavesBetweenPorts(ActiveRunner, target, _config, move: false);
            RenderSaveBackups();
            string msg = I18n.F("str.settings.backup_copied_fmt", ActiveRunner.Name, target.Name, files);
            SetStatus(msg);
            AppendLog($"[scarlett] {msg}");
        }
        catch (Exception ex) { MessageBox.Show(this, ex.Message, "Scarlett Launcher", MessageBoxButton.OK, MessageBoxImage.Warning); }
    }

    // ---------------------------------------------------------------- menu_style.ini

    private string MenuStyleIniPath() => Path.Combine(SaveBackupService.TitleDataDir(ActiveRunner, _config), "menu_style.ini");

    private void LoadMenuStyleIni()
    {
        if (TxtMenuStylePath is null)
            return;

        string path = MenuStyleIniPath();
        TxtMenuStylePath.Text = File.Exists(path) ? path : $"{path} ({I18n.T("str.settings.will_create")})";
        SectionedIni ini = SectionedIni.Load(path);

        _suppressProEvents = true;
        try
        {
            SelectCombo(CmbMenuConsole, ini.Get("", "console", "default"));
            SelectCombo(CmbMenuDisplay, ini.Get("", "display_mode", "default"));
            SelectCombo(CmbMenuFg, ini.Get("", "frame_generation", "default"));
            SelectCombo(CmbMenuPrompts, ini.Get("", "prompts", "auto"));
            TxtMenuStreamBudget.Text = ini.Get("", "stream_budget", "");
            TxtMenuCardBudget.Text = ini.Get("", "card_budget", "");
            ChkMenuDsTriggers.IsChecked = ini.Get("", "ds_triggers", "1") != "0";
        }
        finally { _suppressProEvents = false; }
    }

    private void OnSaveMenuStyleIni(object sender, RoutedEventArgs e)
    {
        string path = MenuStyleIniPath();
        SectionedIni ini = SectionedIni.Load(path);
        string menuDisp = ComboTag(CmbMenuDisplay, "default");
        ini.Set("", "console", ComboTag(CmbMenuConsole, "default"));
        ini.Set("", "display_mode", menuDisp);
        ini.Set("", "frame_generation", ComboTag(CmbMenuFg, "default"));
        ini.Set("", "prompts", ComboTag(CmbMenuPrompts, "auto"));
        if (!string.IsNullOrWhiteSpace(TxtMenuStreamBudget.Text))
            ini.Set("", "stream_budget", TxtMenuStreamBudget.Text.Trim());
        if (!string.IsNullOrWhiteSpace(TxtMenuCardBudget.Text))
            ini.Set("", "card_budget", TxtMenuCardBudget.Text.Trim());
        ini.Set("", "ds_triggers", ChkMenuDsTriggers.IsChecked == true ? "1" : "0");
        ini.Save(path);
        if (menuDisp is "fullscreen" or "borderless" or "windowed")
        {
            _config.DisplayMode = menuDisp == "windowed" ? "windowed" : "borderless";
            ConfigStore.Save(_config);
            _suppressProEvents = true;
            try { SelectCombo(CmbDisplayMode, _config.DisplayMode); }
            finally { _suppressProEvents = false; }
        }
        LoadMenuStyleIni();
        SetStatus(I18n.T("str.settings.menu_ini_saved"));
    }

    private void OnReloadMenuStyleIni(object sender, RoutedEventArgs e) => LoadMenuStyleIni();
}
