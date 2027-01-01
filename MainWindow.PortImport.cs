using System.Windows;
using System.Windows.Controls;
using Microsoft.Win32;
using ScarlettLauncher.Services;

namespace ScarlettLauncher;

public partial class MainWindow
{
    private CancellationTokenSource? _importCts;
    private PortImportInspection? _currentImportInspection;
    private bool _importBusy;

    private void RefreshExternalImportView()
    {
        if (ListDetectedExternalPorts is null || _config is null)
            return;

        ListDetectedExternalPorts.Children.Clear();
        AddFoundPortCards();
        // What is left are folders without a program: shaders and saves that can be brought.
        var detected = PortImportService.DiscoverKnownExternalPorts(_config)
            .Where(d => _foundPorts.All(f => !f.Place.Root.Equals(d.FolderPath, StringComparison.OrdinalIgnoreCase))).ToList();

        if (detected.Count + _foundPorts.Count == 0)
        {
            ListDetectedExternalPorts.Children.Add(new TextBlock
            {
                Text = I18n.T("str.ports.import_none_detected"),
                Style = (Style)FindResource("Small"),
            });
            return;
        }

        foreach (DetectedExternalSource src in detected)
        {
            var left = new StackPanel { Margin = new Thickness(0, 0, 12, 0) };
            left.Children.Add(new TextBlock { Text = src.Label, Style = (Style)FindResource("H2") });
            left.Children.Add(new TextBlock
            {
                Text = $"{src.FolderPath} · {src.Hint}",
                Style = (Style)FindResource("Small"),
                Margin = new Thickness(0, 2, 0, 0),
                TextWrapping = TextWrapping.Wrap,
            });

            var actions = new StackPanel { Orientation = Orientation.Horizontal, VerticalAlignment = VerticalAlignment.Center };
            actions.Children.Add(MakeButton(I18n.T("str.ports.import_analyze_btn"), "BtnAccent", !_importBusy, async (_, _) =>
            {
                if (TxtImportSourceDir is not null)
                    TxtImportSourceDir.Text = src.FolderPath;
                await InspectImportSourceAsync(src.FolderPath);
            }));

            ListDetectedExternalPorts.Children.Add(BuildCardFrame(left, actions, FindBrush("Stroke")));
        }
    }

    private async void OnRefreshImportDiscovery(object sender, RoutedEventArgs e) => await ShowFoundPortsAsync();

    private async void OnBrowseImportSource(object sender, RoutedEventArgs e)
    {
        var dialog = new OpenFolderDialog { Title = I18n.T("str.ports.import_browse_title") };
        if (dialog.ShowDialog(this) != true)
            return;

        if (TxtImportSourceDir is not null)
            TxtImportSourceDir.Text = dialog.FolderName;
        await InspectImportSourceAsync(dialog.FolderName);
    }

    private async void OnInspectImportSource(object sender, RoutedEventArgs e)
    {
        string path = TxtImportSourceDir?.Text.Trim().Trim('"') ?? "";
        if (string.IsNullOrWhiteSpace(path))
            return;
        await InspectImportSourceAsync(path);
    }

    private async Task InspectImportSourceAsync(string folder)
    {
        if (_importBusy || BorderImportPreview is null)
            return;

        if (BtnInspectImportSource is not null) BtnInspectImportSource.IsEnabled = false;
        SetStatus(I18n.T("str.ports.import_scanning"));

        try
        {
            PortImportInspection insp = await PortImportService.InspectSourceFolderAsync(folder, AllRunners, CancellationToken.None);
            _currentImportInspection = insp;
            ShowImportPreview(insp);
            SetStatus(I18n.T("str.ports.import_ready"));
        }
        catch (Exception ex)
        {
            BorderImportPreview.Visibility = Visibility.Collapsed;
            _currentImportInspection = null;
            AppendLog($"[import] inspect failed: {ex.Message}");
            MessageBox.Show(this, ex.Message, "Scarlett Launcher", MessageBoxButton.OK, MessageBoxImage.Warning);
        }
        finally
        {
            if (BtnInspectImportSource is not null) BtnInspectImportSource.IsEnabled = true;
        }
    }

    private void ShowImportPreview(PortImportInspection insp)
    {
        if (BorderImportPreview is null || TxtImportDetectedKind is null || TxtImportDetectedSummary is null || CmbImportTargetPort is null)
            return;

        BorderImportPreview.Visibility = Visibility.Visible;
        TxtImportDetectedKind.Text = insp.DetectedKindLabel;

        string binInfo = insp.CompanionBinDir is not null && !insp.CompanionBinDir.Equals(insp.SourceFolder, StringComparison.OrdinalIgnoreCase)
            ? $"Binarios: {insp.CompanionBinDir}\n"
            : "";
        double cacheGb = insp.CacheBytes / 1073741824.0;
        double cacheMb = insp.CacheBytes / 1048576.0;
        string cacheSizeStr = cacheGb >= 1.0 ? $"{cacheGb:F2} GB" : $"{cacheMb:F1} MB";

        TxtImportDetectedSummary.Text =
            $"{binInfo}Caché detectada: {insp.CacheFileCount:N0} archivos ({cacheSizeStr}) — " +
            $"{insp.ShaderFileCount:N0} shaders · {insp.PipelineFileCount:N0} blobs de pipeline\n" +
            $"Versión: {insp.DetectedVersionTag ?? "—"}  ·  Partidas: {(insp.HasSaves ? "Sí" : "No")}  ·  Mods: {insp.ModCount}";

        CmbImportTargetPort.Items.Clear();
        foreach (RunnerProfile r in VisibleRunners.Union(AllRunners.Where(r => r.Id == insp.SuggestedTargetPortId)))
            CmbImportTargetPort.Items.Add(new ComboBoxItem { Content = $"{r.Name} ({PortFolders.Own(r, _config)})", Tag = r.Id });
        SelectCombo(CmbImportTargetPort, insp.SuggestedTargetPortId);
        if (CmbImportTargetPort.SelectedIndex < 0 && CmbImportTargetPort.Items.Count > 0)
            CmbImportTargetPort.SelectedIndex = 0;

        if (ChkImportBinaries is not null) { ChkImportBinaries.IsEnabled = insp.HasBinaries; ChkImportBinaries.IsChecked = insp.HasBinaries; }
        if (ChkImportRuntimes is not null) { ChkImportRuntimes.IsEnabled = insp.HasRuntimes; ChkImportRuntimes.IsChecked = insp.HasRuntimes; }
        if (ChkImportCache is not null)
        {
            ChkImportCache.IsEnabled = insp.CacheFileCount > 0;
            ChkImportCache.IsChecked = insp.CacheFileCount > 0;
            ChkImportCache.Content = I18n.F("str.ports.import_cache_fmt", insp.CacheFileCount, cacheSizeStr);
        }
        if (ChkImportSaves is not null) { ChkImportSaves.IsEnabled = insp.HasSaves; ChkImportSaves.IsChecked = insp.HasSaves; }
        if (ChkImportMods is not null) { ChkImportMods.IsEnabled = insp.ModCount > 0; ChkImportMods.IsChecked = insp.ModCount > 0; }
    }

    private async void OnStartPortImport(object sender, RoutedEventArgs e)
    {
        if (_importBusy || _currentImportInspection is null || CmbImportTargetPort is null)
            return;

        string targetId = ComboTag(CmbImportTargetPort, ActiveRunner.Id);
        RunnerProfile target = AllRunners.FirstOrDefault(r => r.Id.Equals(targetId, StringComparison.OrdinalIgnoreCase)) ?? ActiveRunner;
        bool move = RadImportMove?.IsChecked == true;

        if (move && MessageBox.Show(this, I18n.T("str.ports.import_move_confirm"), "Scarlett Launcher",
                MessageBoxButton.YesNo, MessageBoxImage.Question) != MessageBoxResult.Yes)
        {
            return;
        }

        var options = new PortImportOptions(
            _currentImportInspection,
            target,
            ChkImportBinaries?.IsChecked == true,
            ChkImportRuntimes?.IsChecked == true,
            ChkImportCache?.IsChecked == true,
            ChkImportSaves?.IsChecked == true,
            ChkImportMods?.IsChecked == true,
            move);

        _importBusy = true;
        _importCts = new CancellationTokenSource();
        if (BtnStartImport is not null) BtnStartImport.IsEnabled = false;
        if (BtnCancelImport is not null) BtnCancelImport.Visibility = Visibility.Visible;
        if (BarImportProgress is not null) { BarImportProgress.Visibility = Visibility.Visible; BarImportProgress.Value = 0; }
        if (TxtImportProgress is not null) { TxtImportProgress.Visibility = Visibility.Visible; TxtImportProgress.Text = I18n.T("str.ports.import_preparing"); }
        SetStatus(I18n.F("str.ports.import_running_fmt", target.Name));

        var log = new Progress<string>(AppendLog);
        var prog = new Progress<PortImportProgress>(p =>
        {
            if (BarImportProgress is not null && p.TotalFiles > 0)
                BarImportProgress.Value = Math.Clamp((double)p.FilesProcessed / p.TotalFiles, 0, 1);
            if (TxtImportProgress is not null)
                TxtImportProgress.Text = $"{p.FilesProcessed:N0} / {p.TotalFiles:N0} archivos ({p.BytesProcessed / 1048576.0:F1} MB) · {p.CurrentStep}";
        });

        try
        {
            PortImportResult result = await PortImportService.ImportAsync(options, _config, prog, log, _importCts.Token);
            if (TxtImportProgress is not null)
                TxtImportProgress.Text = I18n.F("str.ports.import_done_fmt", result.FilesTransferred, result.BytesTransferred / 1048576.0, target.Name);

            SelectRunner(target.Id);
            RefreshExternalImportView();
            SetStatus(I18n.F("str.ports.import_done_fmt", result.FilesTransferred, result.BytesTransferred / 1048576.0, target.Name));
            MessageBox.Show(this,
                I18n.F("str.ports.import_done_fmt", result.FilesTransferred, result.BytesTransferred / 1048576.0, target.Name),
                "Scarlett Launcher", MessageBoxButton.OK, MessageBoxImage.Information);
        }
        catch (OperationCanceledException)
        {
            AppendLog("[import] importación cancelada por el usuario");
            SetStatus(I18n.T("str.ports.import_cancelled"));
        }
        catch (Exception ex)
        {
            AppendLog($"[import] error: {ex.Message}");
            MessageBox.Show(this, ex.Message, "Scarlett Launcher", MessageBoxButton.OK, MessageBoxImage.Error);
        }
        finally
        {
            _importBusy = false;
            _importCts?.Dispose();
            _importCts = null;
            if (BtnStartImport is not null) BtnStartImport.IsEnabled = true;
            if (BtnCancelImport is not null) BtnCancelImport.Visibility = Visibility.Collapsed;
            if (BarImportProgress is not null) BarImportProgress.Visibility = Visibility.Collapsed;
            RefreshStatus();
            RenderAllPortViews();
        }
    }

    private void OnCancelPortImport(object sender, RoutedEventArgs e) => _importCts?.Cancel();
}
