using System.Diagnostics;
using System.IO;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Media;
using ScarlettLauncher.Services;

namespace ScarlettLauncher;

/// <summary>The card of the chosen port: what it is, how it runs for others, and what can be done with it.</summary>
public partial class MainWindow
{
    private readonly Dictionary<string, string> _releaseProblems = new(StringComparer.OrdinalIgnoreCase);

    private void RenderPortDetail()
    {
        if (PanelPortDetail is null) return;
        PanelPortDetail.Children.Clear();
        PanelPortActions.Children.Clear();
        if (_board.FirstOrDefault(r => r.Port.Id == _selectedPortId) is not { } row) return;

        RunnerProfile port = row.Port;
        PanelPortDetail.Children.Add(BuildPortHead(row));
        string about = I18n.T($"str.portdesc.{port.Id}") is { } text && !text.StartsWith("str.", StringComparison.Ordinal) ? text : port.Description;
        if (about.Length > 0)
            PanelPortDetail.Children.Add(new TextBlock { Text = about, TextWrapping = TextWrapping.Wrap, LineHeight = 19, Margin = new Thickness(0, 14, 0, 0) });
        foreach ((string notice, string brush) in PortNotices(row)) PanelPortDetail.Children.Add(BuildPortNotice(notice, brush));
        if (row.Lab is not null) PanelPortDetail.Children.Add(BuildPortMeasures(row));
        PanelPortDetail.Children.Add(BuildPortFacts(row));
        if (PortBoard.NewAddress(row) is { } moved)
            PanelPortDetail.Children.Add(MakeText(I18n.F("str.ports.notice_moved_fmt", moved), "Small", new Thickness(0, 4, 0, 0)));
        BuildPortActions(row);
        ShowInstallProgress();
    }

    private Grid BuildPortHead(PortRow row)
    {
        var head = new Grid();
        head.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });
        head.ColumnDefinitions.Add(new ColumnDefinition());
        head.Children.Add(new Border
        {
            Width = 56, Height = 56, CornerRadius = new CornerRadius(12), Margin = new Thickness(0, 0, 14, 0),
            Background = new ImageBrush(PortThumb(row.Port.Id))
            {
                Stretch = Stretch.UniformToFill,
            },
        });
        var names = new StackPanel { VerticalAlignment = VerticalAlignment.Center };
        Grid.SetColumn(names, 1);
        names.Children.Add(new TextBlock { Text = row.Port.Name, FontSize = 20, FontWeight = FontWeights.SemiBold, TextWrapping = TextWrapping.Wrap });
        string developer = row.Lab?.Developer is { Length: > 0 } known ? known : row.Port.Repo?.Owner ?? "";
        if (developer.Length > 0) names.Children.Add(MakeText(I18n.F("str.ports.by_fmt", developer), "Small", new Thickness(0, 2, 0, 0)));
        head.Children.Add(names);
        return head;
    }

    private IEnumerable<(string Text, string Brush)> PortNotices(PortRow row)
    {
        RunnerProfile port = row.Port;
        PortPlace? place = PortFolders.Place(port, _config);
        if (place is not null) yield return (I18n.F("str.ports.notice_place_fmt", place.Root, PortFolders.Mods(port, _config)), "Muted");
        if (place is { LoadsMods: false }) yield return (I18n.T("str.ports.no_mods"), "Warn");
        if (port.Retired && !port.FoundOnly) yield return (I18n.T(port.OriginGone ? "str.ports.notice_gone" : "str.ports.notice_retired"), "Warn");
        if (port.ManualReason.Length > 0) yield return (I18n.T(port.ManualReason), "Warn");
        if (!row.InCatalog || (port.IsCustom && place is null)) yield return (I18n.T("str.ports.notice_unreviewed"), "Warn");
        if (!row.FitsGpu) yield return (I18n.F("str.ports.notice_gpu_fmt", port.GpuTag), "Warn");
        if (row.Installed && _config.PortSettings.TryGetValue(port.Id, out PortSettings? own) && !own.IsEmpty)
            yield return (I18n.T("str.ports.notice_own_settings"), "Muted");
        if (_releaseProblems.TryGetValue(port.Id, out string? problem)) yield return (problem, "Warn");
    }

    private Border BuildPortNotice(string text, string brush) => new()
    {
        BorderBrush = FindBrush(brush), BorderThickness = new Thickness(2, 0, 0, 0), Padding = new Thickness(10, 1, 0, 1), Margin = new Thickness(0, 12, 0, 0),
        Child = new TextBlock { Text = text, TextWrapping = TextWrapping.Wrap, FontSize = 12.5, Foreground = FindBrush(brush == "Muted" ? "Muted" : "Text") },
    };

    private StackPanel BuildPortMeasures(PortRow row)
    {
        LabNumbers numbers = row.Numbers;
        var box = new StackPanel { Margin = new Thickness(0, 18, 0, 0) };
        var grid = new System.Windows.Controls.Primitives.UniformGrid { Columns = 3 };
        void Add(string key, string? value)
        {
            var cell = new StackPanel { Margin = new Thickness(0, 0, 8, 12) };
            cell.Children.Add(new TextBlock { Text = value ?? "–", Style = (Style)FindResource("PortNumber"), FontSize = 22, TextAlignment = TextAlignment.Left });
            cell.Children.Add(MakeText(I18n.T(key), "Small", new Thickness(0, 1, 0, 0)));
            grid.Children.Add(cell);
        }
        Add("str.ports.m_score", row.Score?.ToString("0.0"));
        Add("str.ports.m_fps", numbers.Fps?.ToString("0"));
        Add("str.ports.m_works", numbers.WorksShare is { } share ? $"{share * 100:0} %" : null);
        Add("str.ports.m_vram", numbers.VramGb is { } vram ? I18n.F("str.ports.gb_fmt", vram.ToString("0.#")) : null);
        Add("str.ports.m_ram", numbers.RamGb is { } ram ? I18n.F("str.ports.gb_fmt", ram.ToString("0.#")) : null);
        Add("str.ports.m_crashes", numbers.CrashesPerHour?.ToString("0.##"));
        box.Children.Add(grid);
        string? vendor = DetectPreferredGpuVendor();
        box.Children.Add(MakeText(numbers.Testers == 0 ? I18n.T("str.ports.measured_none")
            : row.NumbersOfThisMaker ? I18n.F("str.ports.measured_vendor_fmt", numbers.Testers, vendor)
            : I18n.F("str.ports.measured_fmt", numbers.Testers), "Small"));
        if (numbers.VramGb is { } needs && _detectedGpu is { VramGb: > 0 } gpu && needs > gpu.VramGb)
            box.Children.Add(BuildPortNotice(I18n.F("str.ports.notice_vram_fmt", needs.ToString("0.#"), gpu.VramGb), "Warn"));
        return box;
    }

    private StackPanel BuildPortFacts(PortRow row)
    {
        RunnerProfile port = row.Port;
        var box = new StackPanel { Margin = new Thickness(0, 16, 0, 0) };
        void Fact(string key, string value)
        {
            var line = new Grid { Margin = new Thickness(0, 0, 0, 7) };
            line.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(96) });
            line.ColumnDefinitions.Add(new ColumnDefinition());
            line.Children.Add(MakeText(I18n.T(key), "Small"));
            var text = new TextBlock { Text = value, FontSize = 12.5, TextWrapping = TextWrapping.Wrap };
            Grid.SetColumn(text, 1);
            line.Children.Add(text);
            box.Children.Add(line);
        }
        if (row.Installed) Fact("str.ports.f_installed", LarpInstaller.ShortTag(port, LarpInstaller.InstalledTag(port, _config) ?? "local"));
        if (_latestByRunnerId.TryGetValue(port.Id, out ReleaseInfo? latest))
        {
            ReleaseAsset? file = LarpInstaller.SelectAsset(port, latest, isUpdate: false);
            string size = file is { Size: > 0 } ? $", {file.Size / 1048576.0:0} MB" : "";
            Fact("str.ports.f_latest", $"{LarpInstaller.ShortTag(port, latest.Tag)}, {AgeText(latest.Published)}{size}");
        }
        else if (port.HasReleases && !_releaseProblems.ContainsKey(port.Id))
        {
            Fact("str.ports.f_latest", I18n.T("str.ports.f_latest_asking"));
        }
        if (port.Repo is { } repo) Fact("str.ports.f_source", repo.Kind == RepoHostKind.Radicle ? "Radicle" : $"{repo.SiteLabel}, {repo.Slug}");
        Fact("str.ports.f_gpu", port.GpuTag);
        if (port.ManualReason == "str.ports.manual_linux") return box;
        Fact("str.ports.f_start", I18n.T(port.UsesOwnLauncher ? "str.ports.start_own" : "str.ports.start_scarlett"));
        Fact("str.ports.f_online", I18n.T(port.OnlineVerified ? "str.ports.online_yes" : port.UsesOwnLauncher ? "str.ports.online_launcher" : "str.ports.online_untested"));
        return box;
    }

    private void BuildPortActions(PortRow row)
    {
        RunnerProfile port = row.Port;
        bool free = !_busy && !_runner.IsRunning;
        bool active = port.Id.Equals(ActiveRunner.Id, StringComparison.OrdinalIgnoreCase);
        bool ours = PortFolders.Place(port, _config) is null;
        bool update = row.Installed && ours && _latestByRunnerId.TryGetValue(port.Id, out ReleaseInfo? latest)
            && LarpInstaller.IsUpdateAvailable(LarpInstaller.InstalledTag(port, _config), latest.Tag);

        void Main(string text, string style, bool enabled, RoutedEventHandler click)
        {
            Button button = MakeButton(text, style, enabled, click);
            button.Padding = new Thickness(14, 10, 14, 10);
            button.Margin = new Thickness(0, 0, 0, 8);
            button.HorizontalAlignment = HorizontalAlignment.Stretch;
            PanelPortActions.Children.Add(button);
        }

        if (_busy)
            Main(I18n.T("str.common.cancel"), "Btn", true, OnCancel);
        else if (!row.Installed && port.HasReleases)
            Main(I18n.T("str.ports.install"), "BtnAccent", free, async (_, _) => await InstallFromBoardAsync(row));
        else if (!row.Installed && port.ManualReason == "str.ports.manual_wingvin")
            Main(I18n.T("str.ports.import_folder"), "BtnAccent", true, (_, _) => TabPortsImport.IsChecked = true);
        if (update && !_busy)
            Main(I18n.F("str.ports.update_btn_fmt", LarpInstaller.ShortTag(port, _latestByRunnerId[port.Id].Tag)), "BtnAccent", free, async (_, _) => await InstallFromBoardAsync(row));
        if (row.Installed && !active)
            Main(I18n.T("str.ports.use"), update ? "Btn" : "BtnAccent", free, (_, _) => SelectRunner(port.Id));
        else if (row.Installed && !_busy)
            Main(I18n.T(PortLaunch.OpensOwnLauncher(port, _config) ? "str.ports.open_own" : "str.ports.play"), update ? "Btn" : "BtnAccent", free,
                (_, _) => LaunchRunner(_config.ConsoleMode, preload: false));

        var more = new WrapPanel();
        void More(string key, bool enabled, RoutedEventHandler click)
        {
            Button button = MakeButton(I18n.T(key), "Btn", enabled, click);
            button.Margin = new Thickness(0, 0, 6, 6);
            more.Children.Add(button);
        }
        if (row.InCatalog && !port.Retired && port.ManualReason != "str.ports.manual_linux" || row.Installed) More("str.ports.options_btn", true, (_, _) => OpenPortOptions(port.Id));
        if (port.HasReleases && row.InCatalog && ours) More("str.ports.versions_menu", true, (_, _) => OpenPortVersionsTab(port.Id));
        if (row.Installed) More("str.ports.open_folder", true, (_, _) => OpenPortFolder(port));
        if (!ours) More("str.ports.leave_place", free, (_, _) => LeavePortPlace(port));
        if (port.Repo is { } repo && !port.OriginGone) More("str.ports.open_web", true, (_, _) => OpenExternalUrl(repo.WebUrl));
        if (row.Lab is not null) More("str.ports.open_portwatch", true, (_, _) => OpenExternalUrl(PortWatchLab.SiteUrl));
        if (row.InCatalog) More(PortCoverService.HasCustomPortCover(_config, port.Id) ? "str.ports.reset_cover" : "str.ports.change_cover", true, (_, _) => ChangePortCover(port));
        if (port.IsCustom && row.InCatalog && ours) More("str.ports.remove_custom", free, (_, _) => RemoveCustomPort(port.Id));
        PanelPortActions.Children.Add(more);
    }

    /// <summary>A port nobody here has looked at is a program from the internet: it is said before it is downloaded.</summary>
    private async Task InstallFromBoardAsync(PortRow row)
    {
        RunnerProfile port = row.Port;
        if ((!row.InCatalog || port.IsCustom) && !row.Installed
            && MessageBox.Show(this, I18n.F("str.ports.confirm_unreviewed_fmt", port.Name, port.Repo), "Scarlett Launcher",
                MessageBoxButton.YesNo, MessageBoxImage.Warning) != MessageBoxResult.Yes) return;
        if (!row.InCatalog) AddCustomPort(port);
        await InstallSpecificRunnerAsync(port, forceFull: !row.Installed);
    }

    private void ShowInstallProgress()
    {
        BarPortInstall.Visibility = _busy ? Visibility.Visible : Visibility.Collapsed;
        TxtPortInstall.Visibility = BarPortInstall.Visibility;
    }

    private void OpenPortFolder(RunnerProfile port)
    {
        string folder = LarpInstaller.RunnerRootDir(port, _config);
        if (!Directory.Exists(folder)) return;
        Process.Start(new ProcessStartInfo("explorer.exe") { ArgumentList = { folder }, UseShellExecute = false })?.Dispose();
    }

    private void ChangePortCover(RunnerProfile port)
    {
        if (PortCoverService.HasCustomPortCover(_config, port.Id)) PortCoverService.ResetPortCover(_config, port.Id);
        else if (PortCoverService.PickImageFile(this, I18n.T("str.ports.pick_cover_title")) is { } file) PortCoverService.SavePortCover(_config, port.Id, file);
        else return;
        RenderAllPortViews();
        RefreshHeroBanner();
    }
}
