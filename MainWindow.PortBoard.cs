using System.Collections.ObjectModel;
using System.Net.Http;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Input;
using System.Windows.Media;
using System.Windows.Threading;
using ScarlettLauncher.Services;

namespace ScarlettLauncher;

/// <summary>The ranking of ports: what PortWatch measures, joined with what is installed here, kept up to date.</summary>
public partial class MainWindow
{
    private readonly ObservableCollection<PortRowView> _boardRows = [];
    private readonly DispatcherTimer _boardClock = new() { Interval = TimeSpan.FromSeconds(5) };
    private readonly CancellationTokenSource _labCts = new();
    private IReadOnlyList<PortRow> _board = [];
    private readonly Dictionary<string, ImageSource> _portIcons = new(StringComparer.OrdinalIgnoreCase);
    private readonly Dictionary<string, ImageSource> _portLetters = new(StringComparer.OrdinalIgnoreCase);
    private readonly HashSet<string> _iconsAsked = new(StringComparer.Ordinal);
    private string? _selectedPortId;
    private bool _labBusy, _labFailed, _boardFilling;
    private DateTimeOffset _labAsked = DateTimeOffset.MinValue;

    private void InitializePortBoard()
    {
        _boardFilling = true;
        ListPortBoard.ItemsSource = _boardRows;
        FillPortOrder();
        _boardFilling = false;
        _boardClock.Tick += (_, _) => OnBoardClock();
        _boardClock.Start();
        PagePorts.IsVisibleChanged += (_, _) => OnBoardClock();
        PortWatchLab.Shared.LoadKept();
        RenderPortBoard();
        _ = RefreshLabAsync();
    }

    private void FillPortOrder()
    {
        string chosen = ComboTag(CmbPortOrder, nameof(PortOrder.Score));
        bool filling = _boardFilling;
        _boardFilling = true;
        CmbPortOrder.Items.Clear();
        foreach (PortOrder order in Enum.GetValues<PortOrder>())
            CmbPortOrder.Items.Add(new ComboBoxItem { Content = I18n.T($"str.ports.order_{order.ToString().ToLowerInvariant()}"), Tag = order.ToString() });
        SelectCombo(CmbPortOrder, chosen);
        _boardFilling = filling;
    }

    // ---------------------------------------------------------------- live data

    /// <summary>Only while someone is looking: the site is asked once a minute, which is how often it changes.</summary>
    private void OnBoardClock()
    {
        if (!PagePorts.IsVisible || WindowState == WindowState.Minimized) return;
        if (DateTimeOffset.UtcNow - _labAsked >= PortWatchLab.Every) _ = RefreshLabAsync();
        ShowLabAge();
    }

    private async Task RefreshLabAsync()
    {
        if (_labBusy) return;
        _labBusy = true;
        _labAsked = DateTimeOffset.UtcNow;
        try
        {
            bool changed = await PortWatchLab.Shared.RefreshAsync(_labCts.Token);
            _labFailed = false;
            if (changed)
            {
                RenderPortBoard(animate: true);
                RenderHomePortCards();
            }
        }
        catch (OperationCanceledException) when (_labCts.IsCancellationRequested)
        {
            return;
        }
        catch (Exception ex) when (ex is HttpRequestException or OperationCanceledException or System.Text.Json.JsonException)
        {
            if (!_labFailed) AppendLog($"[scarlett] PortWatch: {ex.Message}");
            _labFailed = true;
        }
        finally
        {
            _labBusy = false;
        }
        ShowLabAge();
    }

    private void ShowLabAge()
    {
        LabSnapshot? lab = PortWatchLab.Shared.Last;
        DotPortsLive.Fill = FindBrush(lab is null ? "Muted" : _labFailed ? "Warn" : "Ok");
        string age = lab is null ? "" : AgeText(lab.AskedAt);
        TxtPortsLive.Text = lab is null ? I18n.T(_labFailed ? "str.ports.live_none" : "str.ports.live_loading")
            : I18n.F(_labFailed ? "str.ports.live_kept_fmt" : "str.ports.live_fmt", age);
        TxtPortsLive.ToolTip = lab is null ? null : I18n.F("str.ports.live_tip_fmt", lab.MeasuredAt.ToLocalTime().ToString("g"));
    }

    private static string AgeText(DateTimeOffset since)
    {
        TimeSpan age = DateTimeOffset.UtcNow - since;
        return age.TotalSeconds < 10 ? I18n.T("str.ports.age_now")
            : age.TotalMinutes < 1 ? I18n.F("str.ports.age_seconds_fmt", (int)age.TotalSeconds / 5 * 5)
            : age.TotalHours < 1 ? I18n.F("str.ports.age_minutes_fmt", (int)age.TotalMinutes)
            : age.TotalDays < 1 ? I18n.F("str.ports.age_hours_fmt", (int)age.TotalHours)
            : I18n.F("str.ports.age_days_fmt", (int)age.TotalDays);
    }

    // ---------------------------------------------------------------- list

    private PortFilter BoardFilter =>
        FilterPortsInstalled.IsChecked == true ? PortFilter.Installed
        : FilterPortsAll.IsChecked == true ? PortFilter.All
        : PortFilter.MyGpu;

    private void OnPortBoardFilter(object sender, EventArgs e)
    {
        if (_boardFilling || ListPortBoard?.ItemsSource is null) return;
        RenderPortBoard();
    }

    private void RenderPortBoard(bool animate = false)
    {
        if (ListPortBoard?.ItemsSource is null || _config is null) return;

        string? vendor = DetectPreferredGpuVendor();
        _board = PortBoard.Build(AllRunners, PortWatchLab.Shared.Last, vendor, r => LarpInstaller.IsInstalled(r, _config));
        var order = Enum.TryParse(ComboTag(CmbPortOrder, nameof(PortOrder.Score)), out PortOrder chosen) ? chosen : PortOrder.Score;
        IReadOnlyList<PortRow> shown = PortBoard.Select(_board, BoardFilter, order, TxtPortSearch.Text);

        TxtPortCount.Text = I18n.F("str.ports.count_fmt", shown.Count, _board.Count);
        TxtPortBoardEmpty.Visibility = shown.Count == 0 ? Visibility.Visible : Visibility.Collapsed;
        TxtPortBoardEmpty.Text = I18n.T(BoardFilter == PortFilter.Installed && TxtPortSearch.Text.Trim().Length == 0
            ? "str.ports.empty_installed" : "str.ports.empty_search");

        _boardFilling = true;
        if (!_boardRows.Select(r => r.Id).SequenceEqual(shown.Select(r => r.Port.Id)))
        {
            var before = _boardRows.ToDictionary(r => r.Id);
            _boardRows.Clear();
            foreach (PortRow row in shown)
                _boardRows.Add(before.TryGetValue(row.Port.Id, out PortRowView? same) ? same : new PortRowView(row));
        }
        string active = ActiveRunner.Id;
        for (int i = 0; i < shown.Count; i++) UpdateRow(_boardRows[i], shown[i], active, animate && SystemParameters.ClientAreaAnimation);

        _selectedPortId ??= active;
        ListPortBoard.SelectedItem = _boardRows.FirstOrDefault(r => r.Id == _selectedPortId);
        _boardFilling = false;
        ShowLabAge();
        RenderPortDetail();
    }

    private void UpdateRow(PortRowView view, PortRow row, string activeId, bool animate)
    {
        RunnerProfile port = row.Port;
        string? tag = row.Installed ? LarpInstaller.InstalledTag(port, _config) : null;
        bool update = row.Installed && _latestByRunnerId.TryGetValue(port.Id, out ReleaseInfo? latest)
            && LarpInstaller.IsUpdateAvailable(tag, latest.Tag);
        bool active = port.Id.Equals(activeId, StringComparison.OrdinalIgnoreCase);
        string state = update ? I18n.F("str.ports.state_update_fmt", LarpInstaller.ShortTag(port, _latestByRunnerId[port.Id].Tag))
            : row.Installed ? I18n.F(active ? "str.ports.state_active_fmt" : "str.ports.state_installed_fmt", LarpInstaller.ShortTag(port, tag ?? "local"))
            : port.ManualReason == "str.ports.manual_linux" ? I18n.T("str.ports.state_linux")
            : !row.InCatalog || port.IsCustom ? I18n.F("str.ports.state_unreviewed_fmt", port.Repo?.SiteLabel ?? "")
            : I18n.F("str.ports.state_available_fmt", port.Repo?.SiteLabel ?? "");
        view.Update(row, active, state, row.Installed, update, animate);
        view.SetIcon(PortThumb(port.Id));
        if (row.Lab is { IconUrl.Length: > 0 } lab && _iconsAsked.Add(lab.IconUrl)) _ = LoadIconAsync(port.Id, lab.IconUrl);
    }

    /// <summary>The image the player chose, else the icon of its developer, else its first letter.</summary>
    private ImageSource PortThumb(string id)
    {
        if (PortCoverService.HasCustomPortCover(_config, id)) return PortCoverService.LoadPortThumb(_config, id);
        if (_portIcons.TryGetValue(id, out ImageSource? icon)) return icon;
        if (PortCoverService.HasCustomDefaultCover(_config)) return PortCoverService.LoadPortThumb(_config, id);
        if (!_portLetters.TryGetValue(id, out ImageSource? letter))
            _portLetters[id] = letter = PortIcons.Letter(id, _board.FirstOrDefault(r => r.Port.Id == id)?.Port.Name ?? AllRunners.FirstOrDefault(r => r.Id == id)?.Name ?? id);
        return letter;
    }

    private async Task LoadIconAsync(string id, string url)
    {
        if (await PortIcons.GetAsync(url) is not { } icon) return;
        _portIcons[id] = icon;
        _boardRows.FirstOrDefault(r => r.Id == id)?.SetIcon(PortThumb(id));
        if (id == _selectedPortId) RenderPortDetail();
        if (AllRunners.FirstOrDefault(r => r.Id == id) is { } port && LarpInstaller.IsInstalled(port, _config))
        {
            RenderSidebarPorts();
            RenderHomePortCards();
        }
    }

    private void OnPortBoardSelected(object sender, SelectionChangedEventArgs e)
    {
        if (_boardFilling || ListPortBoard.SelectedItem is not PortRowView view) return;
        _selectedPortId = view.Id;
        RenderPortDetail();
        if (view.Row.Port.HasReleases && !_latestByRunnerId.ContainsKey(view.Id)) _ = CheckSelectedAsync(view.Row.Port);
    }

    private async Task CheckSelectedAsync(RunnerProfile port)
    {
        try
        {
            await CheckLatestAsync(port, force: false, _labCts.Token);
        }
        catch (OperationCanceledException)
        {
            return;
        }
        RenderPortBoard();
    }

    private void OnPortBoardDoubleClick(object sender, MouseButtonEventArgs e)
    {
        if (ListPortBoard.SelectedItem is PortRowView { Row.Installed: true } view && !_busy && !_runner.IsRunning) SelectRunner(view.Id);
    }

    private void SelectBoardPort(string id)
    {
        _selectedPortId = id;
        RenderPortBoard();
        if (ListPortBoard.SelectedItem is { } item) ListPortBoard.ScrollIntoView(item);
        if (_board.FirstOrDefault(r => r.Port.Id == id) is { Port.HasReleases: true } row && !_latestByRunnerId.ContainsKey(id))
            _ = CheckSelectedAsync(row.Port);
    }
}
