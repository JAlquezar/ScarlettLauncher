using System.IO;
using System.Windows;
using System.Windows.Controls;
using Microsoft.Win32;
using ScarlettLauncher.Services;

namespace ScarlettLauncher;

public partial class MainWindow
{
    private bool _suppressThemeEvents;

    private void InitializeThemeControls()
    {
        if (CmbAccentColor is null || SldBackdropOpacity is null)
            return;

        _suppressThemeEvents = true;
        try
        {
            CmbAccentColor.Items.Clear();
            foreach (AccentPreset preset in ThemeService.Presets)
                CmbAccentColor.Items.Add(new ComboBoxItem { Content = preset.Label, Tag = preset.Hex });

            SelectCombo(CmbAccentColor, _config.AccentHex);
            SldBackdropOpacity.Value = Math.Clamp(_config.BackdropOpacity, 0.15, 1.0);
            TxtBackdropOpacityPct.Text = $"{(int)Math.Round(SldBackdropOpacity.Value * 100)}%";
            TxtCustomBackdrop.Text = _config.CustomBackdropPath;
        }
        finally
        {
            _suppressThemeEvents = false;
        }

        ApplyVisualTheme();
    }

    private void ApplyVisualTheme()
    {
        ThemeService.ApplyAccent(_config.AccentHex);
        if (ImgBackdrop is not null)
        {
            ImgBackdrop.Opacity = Math.Clamp(_config.BackdropOpacity, 0.15, 1.0);
            ImgBackdrop.Source = ThemeService.LoadBackdropImage(_config.CustomBackdropPath);
        }
        RefreshHeroBanner();
        RenderAllPortViews();
    }

    private void OnAccentColorChanged(object sender, SelectionChangedEventArgs e)
    {
        if (_config is null || _suppressThemeEvents || CmbAccentColor?.SelectedItem is not ComboBoxItem { Tag: string hex })
            return;

        _config.AccentHex = hex;
        ConfigStore.Save(_config);
        ApplyVisualTheme();
        AppendLog($"[theme] accent={hex}");
    }

    private void OnBackdropOpacityChanged(object sender, RoutedPropertyChangedEventArgs<double> e)
    {
        if (_config is null || _suppressThemeEvents || ImgBackdrop is null)
            return;

        double val = Math.Round(Math.Clamp(e.NewValue, 0.15, 1.0), 2);
        _config.BackdropOpacity = val;
        if (TxtBackdropOpacityPct is not null)
            TxtBackdropOpacityPct.Text = $"{(int)Math.Round(val * 100)}%";
        ImgBackdrop.Opacity = val;
        ConfigStore.Save(_config);
    }

    private void OnBrowseBackdrop(object sender, RoutedEventArgs e)
    {
        var dlg = new OpenFileDialog
        {
            Title = I18n.T("str.settings.theme_pick_title"),
            Filter = "Images|*.png;*.jpg;*.jpeg;*.webp;*.bmp",
        };
        if (dlg.ShowDialog(this) != true || !File.Exists(dlg.FileName))
            return;

        _config.CustomBackdropPath = dlg.FileName;
        TxtCustomBackdrop.Text = dlg.FileName;
        ConfigStore.Save(_config);
        ApplyVisualTheme();
    }

    private void OnResetBackdrop(object sender, RoutedEventArgs e)
    {
        _config.CustomBackdropPath = "";
        _config.BackdropOpacity = 0.78;
        _config.AccentHex = "#E23B4E";
        ConfigStore.Save(_config);
        InitializeThemeControls();
    }
}
