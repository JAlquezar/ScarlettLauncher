using System.Diagnostics;
using System.IO;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Media;
using Microsoft.Win32;
using ScarlettLauncher.Services;

namespace ScarlettLauncher;

public partial class MainWindow
{
    private IReadOnlyList<ModCatalogEntry> _modCatalog = ModCatalog.LoadLocalOrBuiltIn();
    private readonly Dictionary<string, ReleaseInfo> _latestByModId = new(StringComparer.OrdinalIgnoreCase);
    private CancellationTokenSource? _modsCts;
    private bool _updatingSafeModeCheck;

    private async Task InitializeModsAsync()
    {
        RenderModsViews();

        _modsCts?.Cancel();
        _modsCts?.Dispose();
        _modsCts = new CancellationTokenSource();

        try
        {
            string backend = await BackendDiscoveryService.ResolveEffectiveBackendUrlAsync(_config.MasterServerUrl, _modsCts.Token);
            _modCatalog = await ModCatalog.FetchRemoteCatalogAsync(_modsCts.Token, backend);
            RenderModsViews();
        }
        catch (OperationCanceledException)
        {
            // Cancelled on close or refresh.
        }
        catch (Exception ex)
        {
            AppendLog($"[scarlett] mod catalog sync skipped: {ex.Message}");
        }
    }

    private void OnModsSubTab(object sender, RoutedEventArgs e)
    {
        if (PanelModsInstalled is null || PanelModsCatalog is null || PanelModsPacks is null)
            return;

        PanelModsInstalled.Visibility = TabModsInstalled.IsChecked == true ? Visibility.Visible : Visibility.Collapsed;
        PanelModsCatalog.Visibility = TabModsCatalog.IsChecked == true ? Visibility.Visible : Visibility.Collapsed;
        PanelModsPacks.Visibility = TabModsPacks.IsChecked == true ? Visibility.Visible : Visibility.Collapsed;
        if (TabModsPacks.IsChecked == true) RenderModpacks();
    }

    private void RenderModsViews()
    {
        if (ListInstalledModCards is null || ListCatalogModCards is null)
            return;

        RunnerProfile active = ActiveRunner;
        string root = LarpInstaller.RunnerRootDir(active, _config);
        TxtModsTargetRunner.Text = I18n.F("str.mods.target_fmt", active.Name, root);

        _updatingSafeModeCheck = true;
        ChkSafeModeNoMods.IsChecked = _config.DisableModsOnLaunch;
        ChkSafeModeNoMods.Visibility = active.IsLarpCompatible ? Visibility.Visible : Visibility.Collapsed;
        _updatingSafeModeCheck = false;

        IReadOnlyList<InstalledModRecord> installed = ModManager.LoadAllMods(active, _config);
        ListInstalledModCards.Children.Clear();
        TxtNoModsHint.Visibility = installed.Count == 0 ? Visibility.Visible : Visibility.Collapsed;

        foreach (InstalledModRecord mod in installed)
            ListInstalledModCards.Children.Add(BuildInstalledModCard(mod, active));

        ListCatalogModCards.Children.Clear();
        var installedById = installed.ToDictionary(m => m.Id, StringComparer.OrdinalIgnoreCase);
        foreach (ModCatalogEntry entry in _modCatalog)
        {
            installedById.TryGetValue(entry.Id, out InstalledModRecord? existing);
            ListCatalogModCards.Children.Add(BuildCatalogModCard(entry, existing));
        }
        RenderModpacks();
    }

    private Border BuildInstalledModCard(InstalledModRecord mod, RunnerProfile active)
    {
        _latestByModId.TryGetValue(mod.Id, out ReleaseInfo? latest);
        bool hasUpdate = latest is not null && mod.Source == "catalog" && LarpInstaller.IsUpdateAvailable(mod.Version, latest.Tag);

        var left = new StackPanel { Margin = new Thickness(0, 0, 14, 0) };
        var top = new WrapPanel();
        top.Children.Add(new TextBlock { Text = mod.Name, Style = (Style)FindResource("H2") });
        top.Children.Add(MakePill(I18n.T(mod.Enabled ? "str.mods.enabled" : "str.mods.disabled"),
            FindBrush("Panel2"), mod.Enabled ? FindBrush("Ok") : FindBrush("Muted")));
        top.Children.Add(MakePill(mod.Category, FindBrush("Panel2"), FindBrush("Muted")));
        if (hasUpdate)
            top.Children.Add(MakePill($"Update {latest!.Tag}", FindBrush("Panel2"), FindBrush("Warn")));
        left.Children.Add(top);

        string hotkey = string.IsNullOrWhiteSpace(mod.HotkeyHint) ? "" : I18n.F("str.mods.hotkey_fmt", I18n.Or($"str.modkey.{mod.Id}", mod.HotkeyHint));
        left.Children.Add(new TextBlock
        {
            Text = I18n.F("str.mods.row_fmt", mod.Version, mod.Files.Count, hotkey),
            Style = (Style)FindResource("Small"),
            Margin = new Thickness(0, 4, 0, 0),
        });

        var actions = new StackPanel { Orientation = Orientation.Horizontal, VerticalAlignment = VerticalAlignment.Center };
        actions.Children.Add(MakeButton(I18n.T(mod.Enabled ? "str.mods.disable" : "str.mods.enable"), "Btn", !_busy && !_runner.IsRunning, (_, _) =>
        {
            ToggleMod(mod, active);
        }));

        if (hasUpdate)
        {
            ModCatalogEntry? catalogEntry = _modCatalog.FirstOrDefault(c => c.Id.Equals(mod.Id, StringComparison.OrdinalIgnoreCase));
            if (catalogEntry is not null)
            {
                actions.Children.Add(MakeButton(I18n.F("str.ports.update_btn_fmt", latest!.Tag), "BtnAccent", !_busy && !_runner.IsRunning,
                    async (_, _) => await InstallCatalogModAsync(catalogEntry), 8));
            }
        }

        actions.Children.Add(MakeButton(I18n.T("str.mods.uninstall"), "Btn", !_busy && !_runner.IsRunning, (_, _) =>
        {
            ConfirmUninstallMod(mod, active);
        }, 8));

        return BuildCardFrame(left, actions, mod.Enabled ? FindBrush("Stroke") : FindBrush("Panel2"));
    }

    private Border BuildCatalogModCard(ModCatalogEntry entry, InstalledModRecord? installed)
    {
        _latestByModId.TryGetValue(entry.Id, out ReleaseInfo? latest);
        bool hasUpdate = installed is not null && latest is not null && LarpInstaller.IsUpdateAvailable(installed.Version, latest.Tag);

        var left = new StackPanel { Margin = new Thickness(0, 0, 14, 0) };
        var top = new WrapPanel();
        top.Children.Add(new TextBlock { Text = entry.Name, Style = (Style)FindResource("H2") });
        top.Children.Add(MakePill(entry.Category, FindBrush("Panel2"), FindBrush("Muted")));
        if (installed is not null)
            top.Children.Add(MakePill(I18n.F("str.mods.installed_tag_fmt", installed.Version), FindBrush("Panel2"), hasUpdate ? FindBrush("Warn") : FindBrush("Ok")));
        else if (latest is not null)
            top.Children.Add(MakePill($"Release {latest.Tag}", FindBrush("Panel2"), FindBrush("Muted")));
        left.Children.Add(top);

        left.Children.Add(new TextBlock
        {
            Text = I18n.Or($"str.moddesc.{entry.Id}", entry.Description),
            Style = (Style)FindResource("Small"),
            Margin = new Thickness(0, 4, 0, 4),
        });

        string hotkey = string.IsNullOrWhiteSpace(entry.HotkeyHint) ? "" : I18n.F("str.mods.key_fmt", I18n.Or($"str.modkey.{entry.Id}", entry.HotkeyHint));
        left.Children.Add(new TextBlock
        {
            Text = I18n.F("str.mods.goes_to_fmt", entry.RepoSlug, entry.InstallTarget, hotkey),
            FontSize = 11,
            Foreground = FindBrush("Muted"),
        });

        var actions = new StackPanel { Orientation = Orientation.Horizontal, VerticalAlignment = VerticalAlignment.Center };
        string btnText = installed is null
            ? I18n.T("str.ports.install")
            : (hasUpdate ? I18n.F("str.ports.update_btn_fmt", latest!.Tag) : I18n.T("str.ports.reinstall"));
        actions.Children.Add(MakeButton(btnText, installed is null || hasUpdate ? "BtnAccent" : "Btn",
            !_busy && !_runner.IsRunning, async (_, _) => await InstallCatalogModAsync(entry)));

        if (entry.HasGitHubRepo)
            actions.Children.Add(MakeButton("GitHub", "Btn", true, (_, _) => OpenExternalUrl(entry.RepoUrl), 8));

        return BuildCardFrame(left, actions, FindBrush("Stroke"));
    }

    private async void OnRefreshMods(object sender, RoutedEventArgs e)
    {
        _modsCts?.Cancel();
        _modsCts?.Dispose();
        _modsCts = new CancellationTokenSource();
        CancellationToken ct = _modsCts.Token;

        BtnRefreshMods.IsEnabled = false;
        SetStatus(I18n.T("str.mods.checking"));

        try
        {
            string backend = await BackendDiscoveryService.ResolveEffectiveBackendUrlAsync(_config.MasterServerUrl, ct);
            _modCatalog = await ModCatalog.FetchRemoteCatalogAsync(ct, backend);
            foreach (ModCatalogEntry entry in _modCatalog)
            {
                try
                {
                    ReleaseInfo? rel = await ModManager.CheckLatestReleaseAsync(entry, ct);
                    if (rel is not null)
                        _latestByModId[entry.Id] = rel;
                }
                catch (OperationCanceledException)
                {
                    throw;
                }
                catch (Exception ex)
                {
                    AppendLog($"[scarlett] mod check {entry.RepoSlug} failed: {ex.Message}");
                }
            }

            RenderModsViews();
            SetStatus(I18n.T("str.mods.catalog_ready"));
        }
        catch (OperationCanceledException)
        {
            // Cancelled on close or refresh.
        }
        catch (Exception ex)
        {
            AppendLog($"[scarlett] mod refresh failed: {ex.Message}");
            SetStatus(I18n.T("str.mods.check_failed"));
        }
        finally
        {
            BtnRefreshMods.IsEnabled = true;
        }
    }

    private async Task InstallCatalogModAsync(ModCatalogEntry entry)
    {
        if (_busy || _runner.IsRunning)
            return;

        RunnerProfile active = ActiveRunner;
        if (!LarpInstaller.IsInstalled(active, _config))
        {
            MessageBox.Show(this, I18n.F("str.mods.need_runner_add_fmt", active.Name),
                "Scarlett Launcher", MessageBoxButton.OK, MessageBoxImage.Information);
            return;
        }

        _busy = true;
        RefreshStatus();
        BarModInstall.Visibility = Visibility.Visible;
        BarModInstall.Value = 0;
        SetStatus(I18n.F("str.mods.installing_fmt", entry.Name));

        _modsCts?.Cancel();
        _modsCts?.Dispose();
        _modsCts = new CancellationTokenSource();

        var log = new Progress<string>(AppendLog);
        var progress = new Progress<double>(v => BarModInstall.Value = Math.Clamp(v, 0, 1));

        try
        {
            ReleaseInfo rel = await ModManager.InstallFromCatalogAsync(entry, active, _config, log, progress, _modsCts.Token);
            _latestByModId[entry.Id] = rel;
            TabModsInstalled.IsChecked = true;
            SetStatus(I18n.F("str.mods.installed_fmt", entry.Name, rel.Tag));
        }
        catch (OperationCanceledException)
        {
            SetStatus(I18n.T("str.mods.install_cancelled"));
        }
        catch (Exception ex)
        {
            AppendLog($"[scarlett] mod install failed: {ex.Message}");
            SetStatus(I18n.T("str.mods.install_failed"));
            MessageBox.Show(this, ex.Message, "Scarlett Launcher", MessageBoxButton.OK, MessageBoxImage.Error);
        }
        finally
        {
            _busy = false;
            BarModInstall.Visibility = Visibility.Collapsed;
            RefreshStatus();
            RenderModsViews();
        }
    }

    private void OnImportMod(object sender, RoutedEventArgs e)
    {
        if (_busy || _runner.IsRunning)
            return;

        RunnerProfile active = ActiveRunner;
        if (!LarpInstaller.IsInstalled(active, _config))
        {
            MessageBox.Show(this, I18n.F("str.mods.need_runner_import_fmt", active.Name),
                "Scarlett Launcher", MessageBoxButton.OK, MessageBoxImage.Information);
            return;
        }

        var dialog = new OpenFileDialog
        {
            Title = I18n.T("str.mods.import_title"),
            Filter = I18n.T("str.mods.file_filter"),
        };
        if (dialog.ShowDialog(this) != true)
            return;

        try
        {
            var log = new Progress<string>(AppendLog);
            InstalledModRecord record = ModManager.ImportLocalMod(dialog.FileName, active, _config, log);
            TabModsInstalled.IsChecked = true;
            RenderModsViews();
            SetStatus(I18n.F("str.mods.imported_fmt", record.Name));
        }
        catch (Exception ex)
        {
            AppendLog($"[scarlett] import mod failed: {ex.Message}");
            MessageBox.Show(this, ex.Message, "Scarlett Launcher", MessageBoxButton.OK, MessageBoxImage.Error);
        }
    }

    private void ToggleMod(InstalledModRecord mod, RunnerProfile active)
    {
        try
        {
            bool next = !mod.Enabled;
            ModManager.SetModEnabled(mod.Id, next, active, _config);
            AppendLog($"[scarlett] mod {mod.Name}: {(next ? "activado" : "desactivado")}");
            SetStatus($"{mod.Name} {(next ? "activado" : "desactivado")}");
            RenderModsViews();
        }
        catch (Exception ex)
        {
            AppendLog($"[scarlett] toggle mod failed: {ex.Message}");
            MessageBox.Show(this, ex.Message, "Scarlett Launcher", MessageBoxButton.OK, MessageBoxImage.Error);
        }
    }

    private void ConfirmUninstallMod(InstalledModRecord mod, RunnerProfile active)
    {
        var confirm = MessageBox.Show(
            this,
            I18n.F("str.mods.uninstall_ask_fmt", mod.Name, mod.Files.Count),
            I18n.T("str.mods.uninstall_title"),
            MessageBoxButton.YesNo,
            MessageBoxImage.Warning);

        if (confirm != MessageBoxResult.Yes)
            return;

        try
        {
            ModManager.UninstallMod(mod.Id, active, _config);
            AppendLog($"[scarlett] mod uninstalled: {mod.Name}");
            SetStatus(I18n.F("str.mods.uninstalled_fmt", mod.Name));
            RenderModsViews();
        }
        catch (Exception ex)
        {
            AppendLog($"[scarlett] uninstall mod failed: {ex.Message}");
            MessageBox.Show(this, ex.Message, "Scarlett Launcher", MessageBoxButton.OK, MessageBoxImage.Error);
        }
    }

    private void OnOpenModsFolder(object sender, RoutedEventArgs e)
    {
        try
        {
            string modsDir = PortFolders.Mods(ActiveRunner, _config);
            Directory.CreateDirectory(modsDir);
            Process.Start(new ProcessStartInfo("explorer.exe", $"\"{modsDir}\"") { UseShellExecute = true });
        }
        catch (Exception ex)
        {
            AppendLog($"[scarlett] open mods folder failed: {ex.Message}");
        }
    }

    private void OnSafeModeToggled(object sender, RoutedEventArgs e)
    {
        if (_updatingSafeModeCheck)
            return;

        _config.DisableModsOnLaunch = ChkSafeModeNoMods.IsChecked == true;
        ConfigStore.Save(_config);
        AppendLog($"[scarlett] safe mode (LARP_NO_MODS): {(_config.DisableModsOnLaunch ? "ON" : "OFF")}");
        SetStatus(_config.DisableModsOnLaunch ? I18n.T("str.mods.safe_on") : I18n.T("str.mods.safe_off"));
    }
}
