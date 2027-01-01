using System.Diagnostics;
using System.IO;
using System.Windows;
using System.Windows.Controls;
using ScarlettLauncher.Services;

namespace ScarlettLauncher;

public partial class MainWindow
{
    private bool _updatingLangCombo;

    private void PopulateLanguageSelector()
    {
        if (CmbUiLanguage is null)
            return;

        _updatingLangCombo = true;
        try
        {
            CmbUiLanguage.Items.Clear();
            CmbUiLanguage.Items.Add(new ComboBoxItem
            {
                Content = $"Auto ({I18n.ResolveCode("auto")})",
                Tag = "auto",
            });

            foreach (LocaleDescriptor loc in I18n.DiscoverLocales())
            {
                CmbUiLanguage.Items.Add(new ComboBoxItem
                {
                    Content = loc.DisplayLabel,
                    Tag = loc.Code,
                });
            }

            SelectCombo(CmbUiLanguage, _config.Language);
        }
        finally
        {
            _updatingLangCombo = false;
        }
    }

    private void OnUiLanguageChanged(object sender, SelectionChangedEventArgs e)
    {
        if (_updatingLangCombo || CmbUiLanguage.SelectedItem is not ComboBoxItem { Tag: string code })
            return;

        _config.Language = code;
        ConfigStore.Save(_config);
        I18n.Apply(code);
        AppendLog($"[scarlett] UI language set to: {code} (resolved: {I18n.CurrentCode})");
    }

    private void OnOpenLocalesDir(object sender, RoutedEventArgs e)
    {
        try
        {
            Directory.CreateDirectory(I18n.UserLocalesDir);
            Process.Start(new ProcessStartInfo("explorer.exe", $"\"{I18n.UserLocalesDir}\"") { UseShellExecute = true });
        }
        catch (Exception ex)
        {
            AppendLog($"[scarlett] open locales folder failed: {ex.Message}");
        }
    }

    private void OnExportLocaleTemplate(object sender, RoutedEventArgs e)
    {
        try
        {
            string path = I18n.ExportEnglishTemplate();
            AppendLog($"[scarlett] locale template exported: {path}");
            Process.Start(new ProcessStartInfo("explorer.exe", $"/select,\"{path}\"") { UseShellExecute = true });
        }
        catch (Exception ex)
        {
            MessageBox.Show(this, ex.Message, "Scarlett Launcher", MessageBoxButton.OK, MessageBoxImage.Error);
        }
    }

    private void OnReloadLocales(object sender, RoutedEventArgs e)
    {
        I18n.Apply(_config.Language);
        PopulateLanguageSelector();
        AppendLog("[scarlett] locales reloaded");
    }

    private void PopulateDisplayInfo()
    {
        if (TxtDetectedMonitors is null)
            return;

        IReadOnlyList<DisplayInfo> displays = DisplayDetector.EnumerateDisplays();
        TxtDetectedMonitors.Text = displays.Count > 0
            ? I18n.F("str.settings.monitors_fmt", string.Join(" | ", displays.Select(d => d.Label)))
            : I18n.T("str.settings.no_monitors");
    }

    private void OnSettingsSubTab(object sender, RoutedEventArgs e)
    {
        if (PanelSettingsGeneral is null || PanelSettingsGraphics is null || PanelSettingsControls is null
            || PanelSettingsPro is null || PanelSettingsSystem is null)
            return;

        bool gen = TabSettingsGeneral.IsChecked == true;
        bool gfx = TabSettingsGraphics.IsChecked == true;
        bool ctrl = TabSettingsControls.IsChecked == true;
        bool pro = TabSettingsPro.IsChecked == true;
        bool sys = TabSettingsSystem?.IsChecked == true;

        PanelSettingsGeneral.Visibility = gen ? Visibility.Visible : Visibility.Collapsed;
        PanelSettingsGraphics.Visibility = gfx ? Visibility.Visible : Visibility.Collapsed;
        PanelSettingsControls.Visibility = ctrl ? Visibility.Visible : Visibility.Collapsed;
        PanelSettingsPro.Visibility = pro ? Visibility.Visible : Visibility.Collapsed;
        PanelSettingsSystem.Visibility = sys ? Visibility.Visible : Visibility.Collapsed;

        if (gfx) LoadGraphicsIni();
        if (ctrl) LoadControlsIni();
        if (pro) RefreshHardwareAndProViews();
        if (sys) _ = RefreshPcSetupAsync();
    }

    // ---------------------------------------------------------------- settings.ini

    private string SettingsIniPath() =>
        Path.Combine(SaveBackupService.TitleDataDir(ActiveRunner, _config), "settings.ini");

    private void OnReloadGraphicsIni(object sender, RoutedEventArgs e) => LoadGraphicsIni();

    private void LoadGraphicsIni()
    {
        if (TxtGraphicsIniPath is null)
            return;

        string path = SettingsIniPath();
        TxtGraphicsIniPath.Text = File.Exists(path)
            ? path
            : I18n.F("str.settings.will_create_fmt", path);

        var ini = SectionedIni.Load(path);
        SelectCombo(CmbIniRes, ini.Get("picture", "resolution", "default"));
        SelectCombo(CmbIniUpscaler, ini.Get("picture", "upscaler", "default"));
        SelectCombo(CmbIniUpscalerMode, ini.Get("picture", "upscaler_mode", "default"));
        SelectCombo(CmbIniFg, ini.Get("picture", "frame_generation", "default"));
        SelectCombo(CmbIniFgProvider, ini.Get("picture", "frame_generator", "default"));
        SelectCombo(CmbIniReflex, ini.Get("picture", "reflex", "default"));
        SelectCombo(CmbIniTexDetail, ini.Get("picture", "texture_detail", "default"));
        SelectCombo(CmbIniHudPlace, ini.Get("picture", "hud_placement", "default"));
        SelectCombo(CmbIniHudScale, ini.Get("picture", "hud_scale", "default"));
        SelectCombo(CmbIniTaa, ini.Get("picture", "taa", "default"));
        SelectCombo(CmbIniMotionBlur, ini.Get("picture", "motion_blur", "default"));
        SelectCombo(CmbIniFirstPerson, ini.Get("picture", "first_person", "default"));
        SelectCombo(CmbIniLang, ini.Get("picture", "language", "default"));
    }

    private void OnSaveGraphicsIni(object sender, RoutedEventArgs e)
    {
        try
        {
            string path = SettingsIniPath();
            var ini = SectionedIni.Load(path);
            ini.Set("picture", "resolution", ComboTag(CmbIniRes, "default"));
            ini.Set("picture", "upscaler", ComboTag(CmbIniUpscaler, "default"));
            ini.Set("picture", "upscaler_mode", ComboTag(CmbIniUpscalerMode, "default"));
            ini.Set("picture", "frame_generation", ComboTag(CmbIniFg, "default"));
            ini.Set("picture", "frame_generator", ComboTag(CmbIniFgProvider, "default"));
            ini.Set("picture", "reflex", ComboTag(CmbIniReflex, "default"));
            ini.Set("picture", "texture_detail", ComboTag(CmbIniTexDetail, "default"));
            ini.Set("picture", "hud_placement", ComboTag(CmbIniHudPlace, "default"));
            ini.Set("picture", "hud_scale", ComboTag(CmbIniHudScale, "default"));
            ini.Set("picture", "taa", ComboTag(CmbIniTaa, "default"));
            ini.Set("picture", "motion_blur", ComboTag(CmbIniMotionBlur, "default"));
            ini.Set("picture", "first_person", ComboTag(CmbIniFirstPerson, "default"));
            ini.Set("picture", "language", ComboTag(CmbIniLang, "default"));
            ini.Save(path);
            AppendLog("[scarlett] settings.ini saved");
            SetStatus(I18n.T("str.settings.saved_settings_ini"));
        }
        catch (Exception ex)
        {
            MessageBox.Show(this, ex.Message, "Scarlett Launcher", MessageBoxButton.OK, MessageBoxImage.Error);
        }
    }

    private void OnResetGraphicsIni(object sender, RoutedEventArgs e)
    {
        SelectCombo(CmbIniRes, "default");
        SelectCombo(CmbIniUpscaler, "default");
        SelectCombo(CmbIniUpscalerMode, "default");
        SelectCombo(CmbIniFg, "default");
        SelectCombo(CmbIniFgProvider, "default");
        SelectCombo(CmbIniReflex, "default");
        SelectCombo(CmbIniTexDetail, "default");
        SelectCombo(CmbIniHudPlace, "default");
        SelectCombo(CmbIniHudScale, "default");
        SelectCombo(CmbIniTaa, "default");
        SelectCombo(CmbIniMotionBlur, "default");
        SelectCombo(CmbIniFirstPerson, "default");
        SelectCombo(CmbIniLang, "default");
        OnSaveGraphicsIni(sender, e);
    }

    // ---------------------------------------------------------------- controls.ini & Diagnostics

    private string ControlsIniPath() =>
        Path.Combine(LarpInstaller.RunnerRootDir(ActiveRunner, _config), "controls.ini");

    private void LoadControlsIni()
    {
        if (CmbControlsProfile is null)
            return;

        string path = ControlsIniPath();
        if (!File.Exists(path))
        {
            string example = Path.Combine(LarpInstaller.RunnerRootDir(ActiveRunner, _config), "controls.example.ini");
            if (File.Exists(example)) path = example;
        }

        var ini = SectionedIni.Load(path);
        SelectCombo(CmbControlsProfile, ini.Get("", "profile", "classic"));
        TxtControlsSensitivity.Text = ini.Get("", "sensitivity", "1.0");
        ChkControlsInvertY.IsChecked = ini.Get("", "invert_y", "0") == "1";
        ChkControlsAutoCenter.IsChecked = ini.Get("", "vehicle_auto_center", "1") == "1";
        ChkControlsKbDriving.IsChecked = ini.Get("", "keyboard_driving", "1") == "1";
    }

    private void OnSaveControlsIni(object sender, RoutedEventArgs e)
    {
        try
        {
            string path = ControlsIniPath();
            if (!File.Exists(path))
            {
                string example = Path.Combine(LarpInstaller.RunnerRootDir(ActiveRunner, _config), "controls.example.ini");
                if (File.Exists(example))
                    File.Copy(example, path);
            }

            var ini = SectionedIni.Load(path);
            ini.Set("", "profile", ComboTag(CmbControlsProfile, "classic"));
            string sens = TxtControlsSensitivity.Text.Trim();
            if (!string.IsNullOrWhiteSpace(sens))
                ini.Set("", "sensitivity", sens);
            ini.Set("", "invert_y", ChkControlsInvertY.IsChecked == true ? "1" : "0");
            ini.Set("", "vehicle_auto_center", ChkControlsAutoCenter.IsChecked == true ? "1" : "0");
            ini.Set("", "keyboard_driving", ChkControlsKbDriving.IsChecked == true ? "1" : "0");
            ini.Save(path);
            AppendLog("[scarlett] controls.ini saved");
            SetStatus(I18n.T("str.settings.saved_controls_ini"));
        }
        catch (Exception ex)
        {
            MessageBox.Show(this, ex.Message, "Scarlett Launcher", MessageBoxButton.OK, MessageBoxImage.Error);
        }
    }

    private void OnOpenControlsIni(object sender, RoutedEventArgs e)
    {
        try
        {
            string path = ControlsIniPath();
            if (!File.Exists(path))
            {
                string example = Path.Combine(LarpInstaller.RunnerRootDir(ActiveRunner, _config), "controls.example.ini");
                if (File.Exists(example)) File.Copy(example, path);
                else File.WriteAllText(path, "profile = classic\n");
            }
            Process.Start(new ProcessStartInfo("notepad.exe", $"\"{path}\"") { UseShellExecute = true });
        }
        catch (Exception ex)
        {
            AppendLog($"[scarlett] open controls.ini failed: {ex.Message}");
        }
    }

    private async void OnZipLogs(object sender, RoutedEventArgs e)
    {
        BtnZipLogs.IsEnabled = false;
        SetStatus(I18n.T("str.settings.logs_zipping"));
        try
        {
            string? zip = await DiagnosticsTools.GenerateLarpLogsZipAsync(
                ActiveRunner, _config, new Progress<string>(AppendLog), CancellationToken.None);
            TxtDiagResult.Visibility = Visibility.Visible;
            if (zip is not null)
            {
                TxtDiagResult.Text = I18n.F("str.settings.logs_zipped_fmt", zip);
                Process.Start(new ProcessStartInfo("explorer.exe", $"/select,\"{zip}\"") { UseShellExecute = true });
                SetStatus(I18n.T("str.settings.logs_ready"));
            }
            else
            {
                TxtDiagResult.Text = I18n.T("str.settings.logs_look");
            }
        }
        catch (Exception ex)
        {
            TxtDiagResult.Visibility = Visibility.Visible;
            TxtDiagResult.Text = ex.Message;
            SetStatus(I18n.T("str.settings.logs_failed"));
        }
        finally
        {
            BtnZipLogs.IsEnabled = true;
        }
    }

    private void OnCopySystemSummary(object sender, RoutedEventArgs e)
    {
        int modCount = ModManager.LoadAllMods(ActiveRunner, _config).Count;
        string summary = DiagnosticsTools.BuildSystemSummary(_config, ActiveRunner, modCount, _runner.LastExit);
        TrySetClipboardText(summary);
        TxtDiagResult.Visibility = Visibility.Visible;
        TxtDiagResult.Text = I18n.T("str.settings.summary_copied_long");
        SetStatus(I18n.T("str.settings.summary_copied"));
    }
}
