using System.Windows;
using System.Windows.Controls;
using System.Windows.Input;
using ScarlettLauncher.Services;

namespace ScarlettLauncher;

public partial class MainWindow
{
    private string? _capturingBindSlot;

    private static IReadOnlyList<(string Id, string LabelEn, string LabelEs, string LabelPt)> PadBindChoices { get; } =
    [
        ("none", "None (Disabled)", "Ninguno (Desactivado)", "Nenhum (desativado)"),
        ("lb_up", "LB / L1 + D-Pad Up", "LB / L1 + Cruceta Arriba", "LB / L1 + Direcional para cima"),
        ("lb_down", "LB / L1 + D-Pad Down", "LB / L1 + Cruceta Abajo", "LB / L1 + Direcional para baixo"),
        ("lb_left", "LB / L1 + D-Pad Left", "LB / L1 + Cruceta Izq.", "LB / L1 + Direcional para a esquerda"),
        ("lb_right", "LB / L1 + D-Pad Right", "LB / L1 + Cruceta Der.", "LB / L1 + Direcional para a direita"),
        ("rb_up", "RB / R1 + D-Pad Up", "RB / R1 + Cruceta Arriba", "RB / R1 + Direcional para cima"),
        ("rb_down", "RB / R1 + D-Pad Down", "RB / R1 + Cruceta Abajo", "RB / R1 + Direcional para baixo"),
        ("rb_left", "RB / R1 + D-Pad Left", "RB / R1 + Cruceta Izq.", "RB / R1 + Direcional para a esquerda"),
        ("rb_right", "RB / R1 + D-Pad Right", "RB / R1 + Cruceta Der.", "RB / R1 + Direcional para a direita"),
        ("back", "View / Share", "View / Share", "View / Share"),
        ("touchpad", "Touchpad (PS4 / PS5)", "Touchpad (PS4 / PS5)", "Touchpad (PS4 / PS5)"),
        ("l3_r3", "L3 + R3 (Click Sticks)", "L3 + R3 (Pulsar Sticks)", "L3 + R3 (apertar os analógicos)"),
    ];

    private void InitializeOnlineKeybindsUi()
    {
        if (CmbPadChat is null || CmbPadScoreboard is null || CmbPadCharacter is null || CmbPadShop is null || CmbPadVoice is null)
            return;

        _suppressOnlineUi = true;
        PopulatePadCombo(CmbPadChat, _config.Keybinds.PadChat);
        PopulatePadCombo(CmbPadScoreboard, _config.Keybinds.PadScoreboard);
        PopulatePadCombo(CmbPadCharacter, _config.Keybinds.PadCharacter);
        PopulatePadCombo(CmbPadShop, _config.Keybinds.PadShop);
        PopulatePadCombo(CmbPadVoice, _config.Keybinds.PadVoice);
        if (ChkVoiceEnabled is not null) ChkVoiceEnabled.IsChecked = _config.VoiceEnabled;
        if (ChkVoicePtt is not null) ChkVoicePtt.IsChecked = _config.VoicePushToTalk;
        if (SldVoiceVolume is not null) SldVoiceVolume.Value = Math.Clamp(_config.VoiceVolume, 0, 150);
        if (SldVoiceRange is not null) SldVoiceRange.Value = Math.Clamp(_config.VoiceRangeMeters, 10, 120);
        UpdateVoiceLabelsText();
        UpdateKeybindButtonsText();
        _suppressOnlineUi = false;
    }

    private static void PopulatePadCombo(ComboBox combo, string selectedTag)
    {
        combo.Items.Clear();
        foreach ((string id, string labelEn, string labelEs, string labelPt) in PadBindChoices)
        {
            combo.Items.Add(new ComboBoxItem { Content = I18n.BuiltInCode switch { "es" => labelEs, "pt" => labelPt, _ => labelEn }, Tag = id });
        }
        SelectCombo(combo, selectedTag);
        if (combo.SelectedIndex < 0 && combo.Items.Count > 0)
            combo.SelectedIndex = 0;
    }

    private void UpdateKeybindButtonsText()
    {
        if (BtnKeyChat is null || BtnKeyScoreboard is null || BtnKeyCharacter is null || BtnKeyShop is null)
            return;
        string pressPrompt = I18n.T("str.online.kb_press_key");
        BtnKeyChat.Content = _capturingBindSlot == "chat" ? pressPrompt : _config.Keybinds.KeyChat;
        BtnKeyScoreboard.Content = _capturingBindSlot == "scoreboard" ? pressPrompt : _config.Keybinds.KeyScoreboard;
        BtnKeyCharacter.Content = _capturingBindSlot == "character" ? pressPrompt : _config.Keybinds.KeyCharacter;
        BtnKeyShop.Content = _capturingBindSlot == "shop" ? pressPrompt : _config.Keybinds.KeyShop;
        if (BtnKeyVoicePtt is not null)
            BtnKeyVoicePtt.Content = _capturingBindSlot == "voice_ptt" ? pressPrompt : _config.Keybinds.KeyVoicePtt;
        if (BtnKeyVoiceRadio is not null)
            BtnKeyVoiceRadio.Content = _capturingBindSlot == "voice_radio" ? pressPrompt : _config.Keybinds.KeyVoiceRadio;
        if (BtnKeyMenu is not null)
            BtnKeyMenu.Content = _capturingBindSlot == "menu" ? pressPrompt : _config.Keybinds.KeyMenu;
    }

    private void UpdateVoiceLabelsText()
    {
        if (TxtVoiceVolumeVal is not null && SldVoiceVolume is not null)
            TxtVoiceVolumeVal.Text = $"{(int)Math.Round(SldVoiceVolume.Value)}%";
        if (TxtVoiceRangeVal is not null && SldVoiceRange is not null)
            TxtVoiceRangeVal.Text = $"{(int)Math.Round(SldVoiceRange.Value)} m";
    }

    private void OnCaptureKeybindClick(object sender, RoutedEventArgs e)
    {
        if (sender is not Button btn || btn.Tag is not string slot)
            return;
        _capturingBindSlot = (_capturingBindSlot == slot) ? null : slot;
        UpdateKeybindButtonsText();
        if (_capturingBindSlot is not null)
            btn.Focus();
    }

    private void OnKeybindButtonPreviewKeyDown(object sender, KeyEventArgs e)
    {
        if (_capturingBindSlot is null)
            return;

        e.Handled = true;
        Key raw = (e.Key == Key.System) ? e.SystemKey : e.Key;
        if (raw is Key.Escape)
        {
            _capturingBindSlot = null;
            UpdateKeybindButtonsText();
            return;
        }

        string? token = MapWpfKeyToToken(raw);
        if (token is null)
            return;

        switch (_capturingBindSlot)
        {
            case "chat": _config.Keybinds.KeyChat = token; break;
            case "scoreboard": _config.Keybinds.KeyScoreboard = token; break;
            case "character": _config.Keybinds.KeyCharacter = token; break;
            case "shop": _config.Keybinds.KeyShop = token; break;
            case "voice_ptt": _config.Keybinds.KeyVoicePtt = token; break;
            case "voice_radio": _config.Keybinds.KeyVoiceRadio = token; break;
            case "menu": _config.Keybinds.KeyMenu = token; break;
        }
        _capturingBindSlot = null;
        ConfigStore.Save(_config);
        RefreshActiveSessionConfig();
        UpdateKeybindButtonsText();
        SetStatus(I18n.T("str.online.kb_saved"));
    }

    private void OnPadBindChanged(object sender, SelectionChangedEventArgs e)
    {
        if (_suppressOnlineUi || !IsLoaded)
            return;
        _config.Keybinds.PadChat = ComboTag(CmbPadChat, "lb_up");
        _config.Keybinds.PadScoreboard = ComboTag(CmbPadScoreboard, "lb_down");
        _config.Keybinds.PadCharacter = ComboTag(CmbPadCharacter, "rb_right");
        _config.Keybinds.PadShop = ComboTag(CmbPadShop, "rb_left");
        _config.Keybinds.PadVoice = ComboTag(CmbPadVoice, "rb_down");
        ConfigStore.Save(_config);
        RefreshActiveSessionConfig();
        SetStatus(I18n.T("str.online.kb_saved"));
    }

    private void OnVoiceSettingChanged(object sender, RoutedEventArgs e)
    {
        if (_suppressOnlineUi || !IsLoaded)
            return;
        _config.VoiceEnabled = ChkVoiceEnabled?.IsChecked == true;
        _config.VoicePushToTalk = ChkVoicePtt?.IsChecked == true;
        ConfigStore.Save(_config);
        RefreshActiveSessionConfig();
        SetStatus(I18n.T("str.online.kb_saved"));
    }

    private void OnVoiceSliderChanged(object sender, RoutedPropertyChangedEventArgs<double> e)
    {
        UpdateVoiceLabelsText();
        if (_suppressOnlineUi || !IsLoaded)
            return;
        _config.VoiceVolume = Math.Clamp((int)Math.Round(SldVoiceVolume.Value), 0, 150);
        _config.VoiceRangeMeters = Math.Clamp((int)Math.Round(SldVoiceRange.Value), 10, 120);
        ConfigStore.Save(_config);
        RefreshActiveSessionConfig();
    }

    private void OnResetOnlineKeybinds(object sender, RoutedEventArgs e)
    {
        _capturingBindSlot = null;
        _config.Keybinds = new OnlineKeybinds();
        _config.VoiceEnabled = true;
        _config.VoicePushToTalk = true;
        _config.VoiceVolume = 100;
        _config.VoiceRangeMeters = 35;
        ConfigStore.Save(_config);
        RefreshActiveSessionConfig();
        InitializeOnlineKeybindsUi();
        SetStatus(I18n.T("str.online.kb_saved"));
    }

    private static string? MapWpfKeyToToken(Key key)
    {
        if (key == Key.Back || key == Key.Delete) return "NONE";
        if (key == Key.Tab) return "TAB";
        if (key == Key.Insert) return "INSERT";
        if (key == Key.Home) return "HOME";
        if (key == Key.End) return "END";
        if (key == Key.PageUp) return "PAGEUP";
        if (key == Key.PageDown) return "PAGEDOWN";
        if (key == Key.Oem3) return "TILDE";
        if (key is >= Key.F1 and <= Key.F12) return key.ToString().ToUpperInvariant();
        if (key is >= Key.A and <= Key.Z) return key.ToString().ToUpperInvariant();
        if (key is >= Key.D0 and <= Key.D9) return ((char)('0' + (key - Key.D0))).ToString();
        return null;
    }
}
