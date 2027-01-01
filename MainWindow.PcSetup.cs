using System.Windows;
using System.Windows.Controls;
using System.Windows.Media;
using ScarlettLauncher.Services;

namespace ScarlettLauncher;

public partial class MainWindow
{
    private CancellationTokenSource? _pcSetupCts;
    private bool _suppressCpuSync;
    private bool _pcFixBusy;

    private void SyncPrecompileCpuSelectors()
    {
        _suppressCpuSync = true;
        try
        {
            string norm = ConfigStore.NormalizeCpuProfile(_config.PrecompileCpuProfile);
            if (CmbPrecompileCpu is not null) SelectCombo(CmbPrecompileCpu, norm);
            if (CmbPlayPrecompileCpu is not null) SelectCombo(CmbPlayPrecompileCpu, norm);
        }
        finally
        {
            _suppressCpuSync = false;
        }
    }

    private void OnPrecompileCpuChanged(object sender, SelectionChangedEventArgs e)
    {
        if (_suppressCpuSync || _config is null || sender is not ComboBox box)
            return;

        string chosen = ComboTag(box, "max");
        _config.PrecompileCpuProfile = ConfigStore.NormalizeCpuProfile(chosen);
        ConfigStore.Save(_config);
        SyncPrecompileCpuSelectors();
        AppendLog($"[scarlett] precompile CPU profile set to: {_config.PrecompileCpuProfile}");
    }

    private async void OnRescanSystem(object sender, RoutedEventArgs e) => await RefreshPcSetupAsync();

    private async Task RefreshPcSetupAsync()
    {
        if (ListSystemChecks is null || ListRuntimeComponents is null || _config is null)
            return;

        _pcSetupCts?.Cancel();
        _pcSetupCts?.Dispose();
        _pcSetupCts = new CancellationTokenSource();
        CancellationToken ct = _pcSetupCts.Token;

        RenderRuntimeComponents();
        if (BtnRescanSystem is not null) BtnRescanSystem.IsEnabled = false;
        if (TxtSystemSummaryPill is not null) TxtSystemSummaryPill.Text = I18n.T("str.system.scanning");

        try
        {
            ReadinessReport report = await SystemReadinessService.ScanAsync(_config, ActiveRunner, ct);
            if (ct.IsCancellationRequested)
                return;
            RenderSystemChecks(report);
        }
        catch (OperationCanceledException)
        {
            // Cancelled when switching tabs or rescanning.
        }
        catch (Exception ex)
        {
            AppendLog($"[scarlett] PC scan failed: {ex.Message}");
            if (TxtSystemSummaryPill is not null) TxtSystemSummaryPill.Text = ex.Message;
        }
        finally
        {
            if (BtnRescanSystem is not null) BtnRescanSystem.IsEnabled = true;
        }
    }

    private void RenderSystemChecks(ReadinessReport report)
    {
        if (ListSystemChecks is null)
            return;

        ListSystemChecks.Children.Clear();
        if (TxtSystemSummaryPill is not null)
            TxtSystemSummaryPill.Text = $"{report.SummaryLine} · {report.ScannedAtLocal:HH:mm:ss}";

        foreach (ReadinessCheck chk in report.Checks)
        {
            (string badge, Brush fg) = chk.Status switch
            {
                ReadinessStatus.Ok => ("OK", FindBrush("Ok")),
                ReadinessStatus.Warn => (I18n.T("str.system.badge_warn"), FindBrush("Warn")),
                ReadinessStatus.Bad => (I18n.T("str.system.badge_bad"), FindBrush("Err")),
                _ => ("INFO", FindBrush("Muted")),
            };

            var left = new StackPanel { Margin = new Thickness(0, 0, 12, 0) };
            var head = new WrapPanel();
            head.Children.Add(new TextBlock { Text = chk.Title, Style = (Style)FindResource("H2") });
            head.Children.Add(MakePill(badge, FindBrush("Panel2"), fg));
            if (chk.RequiresAdmin && !string.IsNullOrEmpty(chk.FixActionLabel))
                head.Children.Add(MakePill("UAC", FindBrush("Panel2"), FindBrush("Muted")));
            if (chk.NeedsReboot && !string.IsNullOrEmpty(chk.FixActionLabel))
                head.Children.Add(MakePill(I18n.T("str.system.reboot_badge"), FindBrush("Panel2"), FindBrush("Warn")));
            left.Children.Add(head);

            left.Children.Add(new TextBlock
            {
                Text = chk.Detail,
                Style = (Style)FindResource("Small"),
                Margin = new Thickness(0, 4, 0, 0),
                TextWrapping = TextWrapping.Wrap,
            });

            var actions = new StackPanel { Orientation = Orientation.Horizontal, VerticalAlignment = VerticalAlignment.Center };
            if (!string.IsNullOrEmpty(chk.FixActionLabel))
            {
                actions.Children.Add(MakeButton(chk.FixActionLabel, "BtnAccent", !_pcFixBusy, async (_, _) =>
                {
                    await ApplyReadinessFixAsync(chk);
                }));
            }

            ListSystemChecks.Children.Add(BuildCardFrame(left, actions, chk.Status == ReadinessStatus.Bad ? FindBrush("Err") : FindBrush("Stroke")));
        }
    }

    private async Task ApplyReadinessFixAsync(ReadinessCheck check)
    {
        if (_pcFixBusy)
            return;

        _pcFixBusy = true;
        SetStatus(I18n.F("str.ready.applying_fmt", check.FixActionLabel));
        try
        {
            string msg = await SystemReadinessService.ApplyFixAsync(check.Id, _config, ActiveRunner, CancellationToken.None);
            AppendLog($"[pcsetup] {msg}");
            SetStatus(msg);
            if (check.Id == "vram_preset")
            {
                FillSettings();
                WriteOptionsIni();
                RefreshStatus();
            }
            if (check.NeedsReboot)
                MessageBox.Show(this, msg, "Scarlett Launcher", MessageBoxButton.OK, MessageBoxImage.Information);
        }
        catch (Exception ex)
        {
            AppendLog($"[pcsetup] fix failed ({check.Id}): {ex.Message}");
            MessageBox.Show(this, ex.Message, "Scarlett Launcher", MessageBoxButton.OK, MessageBoxImage.Warning);
        }
        finally
        {
            _pcFixBusy = false;
            await RefreshPcSetupAsync();
        }
    }

    private void RenderRuntimeComponents()
    {
        if (ListRuntimeComponents is null || _config is null)
            return;

        RunnerProfile active = ActiveRunner;
        string baseDir = RuntimeComponentsService.ResolveRuntimeBaseDir(active, _config);
        if (TxtComponentsTargetDir is not null)
            TxtComponentsTargetDir.Text = $"{active.Name}  ·  {baseDir}";

        IReadOnlyList<RuntimeComponentStatus> comps = RuntimeComponentsService.InspectComponents(active, _config);
        if (BtnInstallMissingComponents is not null)
            BtnInstallMissingComponents.IsEnabled = !_pcFixBusy && comps.Any(c => !c.IsInstalled);

        ListRuntimeComponents.Children.Clear();
        foreach (RuntimeComponentStatus comp in comps)
        {
            var left = new StackPanel { Margin = new Thickness(0, 0, 12, 0) };
            var head = new WrapPanel();
            head.Children.Add(new TextBlock { Text = comp.Title, Style = (Style)FindResource("H2") });
            string badge = comp.IsInstalled
                ? $"{I18n.T("str.system.comp_installed")} · {comp.InstalledBytes / 1048576.0:F1} MB"
                : I18n.T("str.system.comp_missing");
            Brush badgeFg = comp.IsInstalled ? FindBrush("Ok") : comp.IsRequired ? FindBrush("Err") : FindBrush("Warn");
            head.Children.Add(MakePill(badge, FindBrush("Panel2"), badgeFg));
            left.Children.Add(head);

            left.Children.Add(new TextBlock
            {
                Text = $"{comp.Description} ({comp.RelativePath})",
                Style = (Style)FindResource("Small"),
                Margin = new Thickness(0, 3, 0, 0),
                TextWrapping = TextWrapping.Wrap,
            });

            var actions = new StackPanel { Orientation = Orientation.Horizontal, VerticalAlignment = VerticalAlignment.Center };
            actions.Children.Add(MakeButton(
                comp.IsInstalled ? I18n.T("str.ports.reinstall") : I18n.T("str.ports.install"),
                comp.IsInstalled ? "Btn" : "BtnAccent",
                !_pcFixBusy,
                async (_, _) => await InstallComponentUiAsync(comp.Id)));

            ListRuntimeComponents.Children.Add(BuildCardFrame(left, actions, FindBrush("Stroke")));
        }
    }

    private async void OnInstallMissingComponents(object sender, RoutedEventArgs e) => await InstallComponentUiAsync(null);

    private async Task InstallComponentUiAsync(string? componentId)
    {
        if (_pcFixBusy)
            return;

        _pcFixBusy = true;
        if (BtnInstallMissingComponents is not null) BtnInstallMissingComponents.IsEnabled = false;
        if (BarComponentsInstall is not null)
        {
            BarComponentsInstall.Visibility = Visibility.Visible;
            BarComponentsInstall.Value = 0;
        }
        if (TxtComponentsProgress is not null)
        {
            TxtComponentsProgress.Visibility = Visibility.Visible;
            TxtComponentsProgress.Text = componentId is null ? I18n.T("str.system.installing_missing") : I18n.F("str.mods.installing_fmt", componentId);
        }

        var log = new Progress<string>(line =>
        {
            AppendLog(line);
            if (TxtComponentsProgress is not null) TxtComponentsProgress.Text = line;
        });
        var bar = new Progress<double>(v =>
        {
            if (BarComponentsInstall is not null) BarComponentsInstall.Value = Math.Clamp(v, 0, 1);
        });

        try
        {
            if (componentId is null)
                await RuntimeComponentsService.InstallAllMissingAsync(ActiveRunner, _config, log, bar, CancellationToken.None);
            else
                await RuntimeComponentsService.InstallComponentAsync(componentId, ActiveRunner, _config, log, bar, CancellationToken.None);

            RefreshStatus();
            await RefreshPcSetupAsync();
            SetStatus(I18n.T("str.system.components_done"));
        }
        catch (Exception ex)
        {
            AppendLog($"[components] error: {ex.Message}");
            MessageBox.Show(this, ex.Message, "Scarlett Launcher", MessageBoxButton.OK, MessageBoxImage.Error);
        }
        finally
        {
            _pcFixBusy = false;
            if (BarComponentsInstall is not null) BarComponentsInstall.Visibility = Visibility.Collapsed;
            if (TxtComponentsProgress is not null) TxtComponentsProgress.Visibility = Visibility.Collapsed;
            RenderRuntimeComponents();
        }
    }
}
