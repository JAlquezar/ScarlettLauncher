using System.Diagnostics;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Media;
using ScarlettLauncher.Services;

namespace ScarlettLauncher;

/// <summary>
/// The AmericasM tab: the public servers of another multiplayer program, beside the Scarlett directory.
/// Its list is read only while the tab is open, and joining opens the AmericasM that is already installed.
/// </summary>
public partial class MainWindow
{
    private const int MaxAmericasMCards = 100;
    private AmericasMList? _americasM;
    private DateTimeOffset _americasMAt;
    private bool _americasMLoading;

    private async Task ShowAmericasMAsync(bool refresh = false)
    {
        if (_americasMLoading || TabOnlineAmericasM?.IsChecked != true || NavOnline.IsChecked != true)
            return;

        TimeSpan age = DateTimeOffset.UtcNow - _americasMAt;
        if (!refresh && _americasM is { State: AmericasMListState.Ok } && age >= TimeSpan.Zero && age < TimeSpan.FromMinutes(1))
        {
            RenderAmericasM();
            return;
        }

        _americasMLoading = true;
        _americasM = null;
        RenderAmericasM();
        try
        {
            using var cts = new CancellationTokenSource(TimeSpan.FromSeconds(20));
            _americasM = await AmericasMDirectory.FetchAsync(cts.Token);
        }
        catch (OperationCanceledException) { _americasM = new AmericasMList(AmericasMListState.Offline, []); }
        finally { _americasMLoading = false; }
        _americasMAt = DateTimeOffset.UtcNow;
        RenderAmericasM();
    }

    private void RenderAmericasM()
    {
        if (ListAmericasM is null)
            return;

        bool installed = AmericasMDirectory.IsInstalled();
        TxtAmericasMStatus.Text = I18n.T(installed ? "str.americasm.installed" : "str.americasm.missing");
        BtnAmericasMSite.Visibility = installed ? Visibility.Collapsed : Visibility.Visible;
        BtnAmericasMRefresh.IsEnabled = !_americasMLoading;

        IReadOnlyList<ServerEndpoint> all = _americasM?.Servers ?? [];
        string[] words = TxtAmericasMSearch.Text.Split((char[]?)null, StringSplitOptions.RemoveEmptyEntries);
        List<ServerEndpoint> found = all.Where(s => words.All(w =>
            s.Name.Contains(w, StringComparison.CurrentCultureIgnoreCase)
            || s.Description.Contains(w, StringComparison.CurrentCultureIgnoreCase)
            || s.Tags.Any(t => t.Contains(w, StringComparison.CurrentCultureIgnoreCase)))).ToList();

        string? notice = _americasM switch
        {
            null => "str.americasm.loading",
            { State: AmericasMListState.Offline } => "str.americasm.offline",
            { State: AmericasMListState.BadAnswer } => "str.americasm.bad_answer",
            _ when all.Count == 0 => "str.americasm.none",
            _ when found.Count == 0 => "str.americasm.no_match",
            _ => null,
        };
        int shown = Math.Min(found.Count, MaxAmericasMCards);
        TxtAmericasMMeta.Text = notice is null ? I18n.F("str.americasm.meta_fmt", shown, all.Count) : "";

        ListAmericasM.Children.Clear();
        if (notice is not null)
        {
            ListAmericasM.Children.Add(new Border
            {
                Style = (Style)FindResource("Card"),
                Padding = new Thickness(24, 20, 24, 20),
                Margin = new Thickness(0, 4, 0, 12),
                MinWidth = 420,
                Child = new TextBlock
                {
                    Text = I18n.T(notice),
                    Style = (Style)FindResource("Small"),
                    Foreground = FindBrush("Muted"),
                    TextWrapping = TextWrapping.Wrap,
                },
            });
            return;
        }

        bool canJoin = installed && !_runner.IsRunning;
        foreach (ServerEndpoint srv in found.Take(shown))
            ListAmericasM.Children.Add(BuildAmericasMCard(srv, canJoin));
    }

    private Border BuildAmericasMCard(ServerEndpoint srv, bool canJoin)
    {
        var body = new StackPanel();
        body.Children.Add(new TextBlock
        {
            Text = srv.Name,
            FontSize = 15.5,
            FontWeight = FontWeights.Bold,
            Foreground = FindBrush("Text"),
            TextTrimming = TextTrimming.CharacterEllipsis,
            ToolTip = srv.Name,
        });
        body.Children.Add(new TextBlock
        {
            Text = srv.Description.Length > 0 ? srv.Description : "AmericasM",
            Style = (Style)FindResource("Small"),
            Foreground = FindBrush("Text"),
            TextWrapping = TextWrapping.Wrap,
            TextTrimming = TextTrimming.CharacterEllipsis,
            Height = 36,
            Margin = new Thickness(0, 6, 0, 0),
            ToolTip = srv.Description.Length > 0 ? srv.Description : null,
        });

        var chips = new WrapPanel { Margin = new Thickness(-8, 8, 0, 10), MinHeight = 22 };
        bool full = srv.MaxPlayers > 0 && srv.PlayersOnline >= srv.MaxPlayers;
        chips.Children.Add(MakePill($"{srv.PlayersOnline}/{(srv.MaxPlayers > 0 ? srv.MaxPlayers : "?")}", FindBrush("Panel2"), FindBrush(full ? "Warn" : "Ok")));
        if (full)
            chips.Children.Add(MakePill(I18n.T("str.americasm.full"), FindBrush("Panel2"), FindBrush("Warn")));
        if (srv.WhitelistEnabled)
            chips.Children.Add(MakePill(I18n.T("str.online.whitelist_badge"), FindBrush("Panel2"), FindBrush("Warn")));
        foreach (string tag in srv.Tags)
            chips.Children.Add(MakePill($"#{tag}", FindBrush("Panel2"), FindBrush("Muted")));
        foreach (Border chip in chips.Children)
            chip.Margin = new Thickness(8, 0, 0, 4);
        body.Children.Add(chips);

        Button join = MakeButton(I18n.T("str.americasm.join"), "BtnAccent", canJoin, (_, _) => JoinAmericasM(srv));
        join.Padding = new Thickness(12, 6, 12, 6);
        body.Children.Add(join);

        return new Border
        {
            Width = 320,
            Margin = new Thickness(0, 0, 16, 16),
            Padding = new Thickness(14, 12, 14, 14),
            CornerRadius = new CornerRadius(14),
            Background = FindBrush("Panel"),
            BorderBrush = FindBrush("Stroke"),
            BorderThickness = new Thickness(1),
            Child = body,
        };
    }

    private void JoinAmericasM(ServerEndpoint srv)
    {
        string? link = AmericasMDirectory.BuildLink(srv.Id);
        if (link is null) return;
        if (_runner.IsRunning || !AmericasMDirectory.IsInstalled())
        {
            SetStatus(I18n.T(_runner.IsRunning ? "str.americasm.close_game" : "str.americasm.missing"));
            RenderAmericasM();
            return;
        }
        try
        {
            Process.Start(new ProcessStartInfo(link) { UseShellExecute = true });
            SetStatus(I18n.F("str.americasm.opening_fmt", srv.Name));
        }
        catch (Exception ex) { MessageBox.Show(this, ex.Message, "Scarlett Launcher", MessageBoxButton.OK, MessageBoxImage.Warning); }
    }

    private async void OnRefreshAmericasM(object sender, RoutedEventArgs e) => await ShowAmericasMAsync(refresh: true);

    private void OnOpenAmericasMSite(object sender, RoutedEventArgs e) => OpenSafeHttpUrl(AmericasMDirectory.SiteUrl);

    private void OnAmericasMSearchChanged(object sender, TextChangedEventArgs e) => RenderAmericasM();
}
