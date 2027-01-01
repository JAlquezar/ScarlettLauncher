using System.Windows;
using System.Windows.Controls;
using ScarlettLauncher.Services;

namespace ScarlettLauncher;

/// <summary>The ports that were already on the PC: they are used where they are, and importing them is only if the player wants.</summary>
public partial class MainWindow
{
    private IReadOnlyList<FoundPort> _foundPorts = [];

    private async Task FindInstalledPortsAsync(CancellationToken ct)
    {
        if (!_config.FindInstalledPorts) return;
        try
        {
            _foundPorts = await PortFinder.FindAsync(_config, AllRunners, ct);
            IReadOnlyList<FoundPort> taken = PortFinder.Adopt(_config, _foundPorts);
            if (taken.Count == 0) return;
            ConfigStore.Save(_config);
            foreach (FoundPort port in taken) AppendLog($"[ports] found {port.Port.Name} in {port.Place.Root}{(port.Place.LoadsMods ? "" : " (loads no mods)")}");
            RefreshStatus();
            RenderAllPortViews();
            SetStatus(I18n.F("str.ports.found_fmt", string.Join(", ", taken.Select(t => t.Port.Name))));
        }
        catch (OperationCanceledException)
        {
            // The launcher is closing, or the list is being asked for again.
        }
    }

    private async Task ShowFoundPortsAsync()
    {
        _foundPorts = await PortFinder.FindAsync(_config, AllRunners, CancellationToken.None);
        RefreshExternalImportView();
    }

    private void AddFoundPortCards()
    {
        foreach (FoundPort found in _foundPorts)
        {
            bool used = PortFolders.Place(found.Port, _config)?.Exe.Equals(found.Place.Exe, StringComparison.OrdinalIgnoreCase) == true;
            var left = new StackPanel { Margin = new Thickness(0, 0, 12, 0) };
            left.Children.Add(new TextBlock { Text = found.Port.Name, Style = (Style)FindResource("H2") });
            left.Children.Add(MakeText(found.Place.Exe + (found.Place.LoadsMods ? "" : $"\n{I18n.T("str.ports.no_mods")}"), "Small", new Thickness(0, 2, 0, 0)));

            var actions = new StackPanel { Orientation = Orientation.Horizontal, VerticalAlignment = VerticalAlignment.Center };
            actions.Children.Add(used
                ? MakeButton(I18n.T("str.ports.leave_place"), "Btn", !_importBusy, (_, _) => LeavePortPlace(found.Port))
                : MakeButton(I18n.T("str.ports.use_place"), "BtnAccent", !_importBusy, (_, _) => UsePortPlace(found)));
            actions.Children.Add(MakeButton(I18n.T("str.ports.import_analyze_btn"), "Btn", !_importBusy, async (_, _) =>
            {
                TxtImportSourceDir.Text = found.Place.Root;
                await InspectImportSourceAsync(found.Place.Root);
            }));
            ListDetectedExternalPorts.Children.Add(BuildCardFrame(left, actions, FindBrush(used ? "Ok" : "Stroke")));
        }
    }

    private void UsePortPlace(FoundPort found)
    {
        PortFinder.Use(_config, found);
        AppendLog($"[ports] using {found.Port.Name} in {found.Place.Root}");
        SelectRunner(found.Port.Id);
        RefreshExternalImportView();
    }

    private void LeavePortPlace(RunnerProfile port)
    {
        PortFinder.Leave(_config, port);
        ConfigStore.Save(_config);
        AppendLog($"[ports] {port.Name} is not used from its folder any more");
        RefreshStatus();
        RenderAllPortViews();
        RefreshExternalImportView();
    }

    /// <summary>The folder that the player wrote or picked.</summary>
    private async void OnUseFolderInPlace(object sender, RoutedEventArgs e)
    {
        string folder = TxtImportSourceDir.Text.Trim().Trim('"');
        if (!System.IO.Directory.Exists(folder)) return;
        BtnUseInPlace.IsEnabled = false;
        try
        {
            IReadOnlyList<RunnerProfile> catalog = AllRunners;
            FoundPort? found = await Task.Run(() => PortFinder.InFolder(folder, FinderPlaces.Of(_config), catalog));
            if (found is null) MessageBox.Show(this, I18n.F("str.ports.none_in_folder_fmt", folder), "Scarlett Launcher", MessageBoxButton.OK, MessageBoxImage.Information);
            else UsePortPlace(found);
        }
        finally { BtnUseInPlace.IsEnabled = true; }
    }

    private void OnFindInstalledPortsChanged(object sender, RoutedEventArgs e)
    {
        if (_suppressUxProEvents) return;
        _config.FindInstalledPorts = ChkFindInstalledPorts.IsChecked == true;
        ConfigStore.Save(_config);
    }

    /// <summary>Joining with a port that loads no mods opens the game alone. It is only what its program seems, so the player decides.</summary>
    private bool MayJoinWith(RunnerProfile active) =>
        PortFolders.Place(active, _config) is not { LoadsMods: false } || Ask(I18n.F("str.ports.no_mods_ask_fmt", active.Name), MessageBoxImage.Warning);
}
