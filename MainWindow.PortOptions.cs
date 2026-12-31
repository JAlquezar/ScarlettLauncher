using System.Diagnostics;
using System.IO;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Threading;
using ScarlettLauncher.Services;

namespace ScarlettLauncher;

/// <summary>The settings of one port: only what its program reads, with what will be run shown beside.</summary>
public partial class MainWindow
{
    /// <summary>Settings that this launcher already gives to every port, from its own page.</summary>
    private static readonly HashSet<string> SharedOptions = new(StringComparer.OrdinalIgnoreCase)
        { "FRAME_RATE", "DISPLAY_MODE", "RESOLUTION", "HDR", "HDR_MAX_NITS", "HDR_PAPER_WHITE", "MFG_UNLOCKER" };

    private string? _optionsPortId;
    private bool _optionsFilling;
    private DispatcherTimer? _optionsSave;

    private void OpenPortOptions(string id)
    {
        _optionsPortId = id;
        if (TabPortsOptions.IsChecked == true) _ = ShowPortOptionsAsync(id);
        else TabPortsOptions.IsChecked = true;
    }

    private void OnOptionsPortChanged(object sender, SelectionChangedEventArgs e)
    {
        if (_optionsFilling || CmbOptionsPort.SelectedItem is not ComboBoxItem { Tag: string id }) return;
        _ = ShowPortOptionsAsync(id);
    }

    private RunnerProfile? OptionsPort => AllRunners.FirstOrDefault(r => r.Id.Equals(_optionsPortId, StringComparison.OrdinalIgnoreCase));

    private async Task ShowPortOptionsAsync(string id)
    {
        SavePortOptionsNow();
        _optionsPortId = AllRunners.Any(r => r.Id.Equals(id, StringComparison.OrdinalIgnoreCase)) ? id : ActiveRunner.Id;
        _optionsFilling = true;
        CmbOptionsPort.Items.Clear();
        foreach (RunnerProfile port in VisibleRunners.Where(r => r.ManualReason.Length == 0 || LarpInstaller.IsInstalled(r, _config))
            .OrderByDescending(r => LarpInstaller.IsInstalled(r, _config)))
        {
            string name = LarpInstaller.IsInstalled(port, _config) ? I18n.F("str.ports.options_installed_fmt", port.Name) : port.Name;
            CmbOptionsPort.Items.Add(new ComboBoxItem { Content = name, Tag = port.Id });
        }
        SelectCombo(CmbOptionsPort, _optionsPortId);
        _optionsFilling = false;
        if (OptionsPort is not { } chosen) return;

        PortCapabilities? capabilities = null;
        bool installed = LarpInstaller.IsInstalled(chosen, _config);
        if (chosen.IsLarpCompatible && installed)
        {
            string exe = LarpInstaller.ExePath(chosen, _config);
            capabilities = PortProbe.Cached(exe);
            if (capabilities is null)
            {
                TxtOptionsSource.Text = I18n.T("str.ports.options_reading");
                capabilities = await PortProbe.InspectAsync(exe, chosen.VariablePrefix, _labCts.Token);
                if (_optionsPortId != chosen.Id) return;
            }
        }
        RenderPortOptions(chosen, capabilities, installed);
    }

    private void RenderPortOptions(RunnerProfile port, PortCapabilities? capabilities, bool installed)
    {
        ListPortOptions.Children.Clear();
        PortSettings settings = PortLaunch.SettingsOf(_config, port);
        IReadOnlyList<PortOption> options = PortOptions.For(port, capabilities);
        TxtOptionsSource.Text = port.UsesOwnLauncher ? ""
            : I18n.F(installed && capabilities is { Options.Count: > 0 } ? "str.ports.options_from_exe_fmt" : "str.ports.options_from_docs_fmt", options.Count);

        if (port.UsesOwnLauncher)
        {
            var own = new StackPanel();
            own.Children.Add(MakeText(I18n.T("str.ports.options_own_title"), "H2"));
            own.Children.Add(MakeText(I18n.F("str.ports.options_own_fmt", port.Name), "Small", new Thickness(0, 4, 0, 12)));
            Button open = MakeButton(I18n.T("str.ports.open_own"), "BtnAccent", installed && !_runner.IsRunning, (_, _) => OpenOwnLauncher(port));
            open.HorizontalAlignment = HorizontalAlignment.Left;
            own.Children.Add(open);
            ListPortOptions.Children.Add(new Border { Style = (Style)FindResource("Card"), Margin = new Thickness(0, 0, 0, 14), Child = own });
        }

        foreach (string group in PortOptions.Groups)
        {
            PortOption[] inGroup = [.. options.Where(o => o.Group == group)];
            if (inGroup.Length == 0) continue;
            StackPanel box = AddOptionGroup(I18n.T($"str.ports.group_{group}"));
            foreach (PortOption option in inGroup) box.Children.Add(BuildOptionLine(option, settings));
        }

        StackPanel start = AddOptionGroup(I18n.T("str.ports.group_start"));
        if (port.IsLarpCompatible)
        {
            AddTextLine(start, "stream_budget", settings.StreamBudget, (s, v) => s.StreamBudget = v);
            AddTextLine(start, "card_budget", settings.CardBudget, (s, v) => s.CardBudget = v);
        }
        AddTextLine(start, "extra_args", settings.ExtraArgs, (s, v) => s.ExtraArgs = v);
        if (port.IsLarpCompatible) AddTextLine(start, "variables", settings.Variables, (s, v) => s.Variables = v, lines: true);
        if (port.IsLarpCompatible && port.LauncherRelativePath.Length > 0)
        {
            var prefer = new CheckBox { Content = I18n.T("str.portopt.prefer_launcher"), IsChecked = settings.PreferOwnLauncher, Margin = new Thickness(0, 8, 0, 0) };
            prefer.Click += (_, _) => ChangePortSettings(s => s.PreferOwnLauncher = prefer.IsChecked == true);
            start.Children.Add(prefer);
            start.Children.Add(MakeText(I18n.T("str.portopt.prefer_launcher.tip"), "Small", new Thickness(26, 3, 0, 0)));
        }
        RenderPortPreview();
    }

    private StackPanel AddOptionGroup(string title)
    {
        var box = new StackPanel();
        box.Children.Add(MakeText(title, "H2", new Thickness(0, 0, 0, 4)));
        ListPortOptions.Children.Add(new Border { Style = (Style)FindResource("Card"), Margin = new Thickness(0, 0, 0, 12), Child = box });
        return box;
    }

    private Grid BuildOptionLine(PortOption option, PortSettings settings)
    {
        settings.Options.TryGetValue(option.Key, out string? value);
        string untouched = I18n.T(SharedOptions.Contains(option.Key) ? "str.ports.value_shared" : "str.ports.value_port");
        FrameworkElement control;
        if (option.Kind == PortOptionKind.Number)
        {
            var box = new TextBox { Style = (Style)FindResource("FieldHint"), Text = value ?? "", Tag = $"{option.Min:0.#} – {option.Max:0.#}" };
            box.TextChanged += (_, _) =>
            {
                string? clean = PortOptions.Clean(option, box.Text);
                box.ToolTip = clean is null && box.Text.Trim().Length > 0 ? I18n.F("str.ports.value_range_fmt", option.Min, option.Max) : null;
                box.Foreground = FindBrush(box.ToolTip is null ? "Text" : "Warn");
                SetPortOption(option.Key, clean);
            };
            control = box;
        }
        else
        {
            var box = new ComboBox();
            box.Items.Add(new ComboBoxItem { Content = untouched, Tag = "" });
            foreach (string v in option.Values) box.Items.Add(new ComboBoxItem { Content = OptionValueText(option, v), Tag = v });
            SelectCombo(box, PortOptions.Clean(option, value) ?? "");
            box.SelectionChanged += (_, _) => SetPortOption(option.Key, ComboTag(box, ""));
            control = box;
        }
        return BuildSettingLine(I18n.T(option.LabelKey), I18n.T(option.TipKey), control);
    }

    private static string OptionValueText(PortOption option, string value)
    {
        string key = option.Kind == PortOptionKind.Toggle ? value == "1" ? "str.portval.on" : "str.portval.off"
            : $"str.portval.{option.Key.ToLowerInvariant()}.{value.ToLowerInvariant().Replace(' ', '_')}";
        string text = I18n.T(key);
        if (text != key) return text;
        text = I18n.T($"str.portval.{value.ToLowerInvariant().Replace(' ', '_')}");
        return text.StartsWith("str.", StringComparison.Ordinal) ? value.Replace("x", option.Key == "RESOLUTION" ? " x " : "x") : text;
    }

    private Grid BuildSettingLine(string label, string tip, FrameworkElement control)
    {
        var line = new Grid { Margin = new Thickness(0, 9, 0, 0) };
        line.ColumnDefinitions.Add(new ColumnDefinition());
        line.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(230) });
        var words = new StackPanel { Margin = new Thickness(0, 0, 18, 0), VerticalAlignment = VerticalAlignment.Center };
        words.Children.Add(new TextBlock { Text = label, TextWrapping = TextWrapping.Wrap });
        if (!tip.StartsWith("str.", StringComparison.Ordinal)) words.Children.Add(MakeText(tip, "Small", new Thickness(0, 1, 0, 0)));
        line.Children.Add(words);
        control.VerticalAlignment = VerticalAlignment.Center;
        System.Windows.Automation.AutomationProperties.SetName(control, label);
        Grid.SetColumn(control, 1);
        line.Children.Add(control);
        return line;
    }

    private void AddTextLine(StackPanel box, string key, string value, Action<PortSettings, string> set, bool lines = false)
    {
        var field = new TextBox { Style = (Style)FindResource("FieldHint"), Text = value, Tag = I18n.T($"str.portopt.{key}.hint") };
        if (lines)
        {
            (field.AcceptsReturn, field.Height, field.TextWrapping, field.VerticalContentAlignment) = (true, 96, TextWrapping.NoWrap, VerticalAlignment.Top);
            field.Padding = new Thickness(0, 6, 0, 6);
        }
        field.TextChanged += (_, _) =>
        {
            ChangePortSettings(s => set(s, field.Text.Trim()));
            List<string> wrong = lines ? PortOptions.ReadVariables(field.Text).Wrong : [];
            field.Foreground = FindBrush(wrong.Count == 0 ? "Text" : "Warn");
            field.ToolTip = wrong.Count == 0 ? null : I18n.F("str.ports.variable_wrong_fmt", wrong[0]);
        };
        box.Children.Add(BuildSettingLine(I18n.T($"str.portopt.{key}"), I18n.T($"str.portopt.{key}.tip"), field));
    }

    private void SetPortOption(string key, string? value) => ChangePortSettings(s =>
    {
        if (string.IsNullOrEmpty(value)) s.Options.Remove(key);
        else s.Options[key] = value;
    });

    private void ChangePortSettings(Action<PortSettings> change)
    {
        if (OptionsPort is not { } port) return;
        PortSettings settings = PortLaunch.SettingsOf(_config, port);
        change(settings);
        if (settings.IsEmpty) _config.PortSettings.Remove(port.Id);
        else _config.PortSettings[port.Id] = settings;
        RenderPortPreview();
        if (_optionsSave is null)
        {
            _optionsSave = new DispatcherTimer { Interval = TimeSpan.FromMilliseconds(500) };
            _optionsSave.Tick += (_, _) => SavePortOptionsNow();
        }
        _optionsSave.Stop();
        _optionsSave.Start();
    }

    private void SavePortOptionsNow()
    {
        if (_optionsSave is not { IsEnabled: true }) return;
        _optionsSave.Stop();
        ConfigStore.Save(_config);
    }

    private void RenderPortPreview()
    {
        if (OptionsPort is not { } port) return;
        BtnResetPortOptions.IsEnabled = _config.PortSettings.ContainsKey(port.Id);
        try
        {
            ProcessStartInfo info = LarpRunner.BuildStartInfo(_config, port, Path.Combine(_config.GameDir, GameLocator.ExeName), preload: false);
            TxtPortPreview.Text = PortLaunch.Describe(info, port);
        }
        catch (Exception ex) when (ex is IOException or ArgumentException or UnauthorizedAccessException)
        {
            // Without the port or the game there is no order to show yet, and the message says which one is missing.
            TxtPortPreview.Text = ex.Message;
        }
    }

    private void OnCopyPortPreview(object sender, RoutedEventArgs e)
    {
        try
        {
            Clipboard.SetText(TxtPortPreview.Text);
            SetStatus(I18n.T("str.ports.preview_copied"));
        }
        catch (System.Runtime.InteropServices.COMException ex)
        {
            SetStatus(ex.Message);
        }
    }

    private void OnResetPortOptions(object sender, RoutedEventArgs e)
    {
        if (OptionsPort is not { } port) return;
        _config.PortSettings.Remove(port.Id);
        ConfigStore.Save(_config);
        _ = ShowPortOptionsAsync(port.Id);
    }

    private void OpenOwnLauncher(RunnerProfile port)
    {
        if (!port.Id.Equals(ActiveRunner.Id, StringComparison.OrdinalIgnoreCase)) SelectRunner(port.Id);
        LaunchRunner(_config.ConsoleMode, preload: false);
    }
}
