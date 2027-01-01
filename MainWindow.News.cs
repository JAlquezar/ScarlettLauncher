using System.Diagnostics;
using System.Globalization;
using System.Windows;
using System.Windows.Controls;
using ScarlettLauncher.Services;

namespace ScarlettLauncher;

/// <summary>The news of the hub, over the list of servers: the last one is read at a glance, and the others when they are asked for.</summary>
public partial class MainWindow
{
    private List<NewsItem> _news = [];
    private DateTime _newsAt = DateTime.MinValue;
    private bool _newsOpen;

    private async Task RefreshNewsAsync(string hub, CancellationToken ct)
    {
        if (hub.Length == 0 || DateTime.UtcNow - _newsAt < HubNews.IsOld) return;
        if (await HubNews.FetchAsync(hub, ct) is not { } news) return;
        (_news, _newsAt) = (news, DateTime.UtcNow);
        RenderNews();
    }

    private void RenderNews()
    {
        if (PanelNews is null) return;
        List<NewsLine> lines = HubNews.In(_news, I18n.CurrentCode);
        PanelNews.Visibility = lines.Count > 0 ? Visibility.Visible : Visibility.Collapsed;
        ListNews.Children.Clear();
        for (int i = 0; i < (_newsOpen ? lines.Count : Math.Min(1, lines.Count)); i++)  // those that lead to the same place have one button, after the last
            ListNews.Children.Add(BuildNews(lines[i], _newsOpen && lines[i].Url.Length > 0 && (i + 1 == lines.Count || lines[i + 1].Url != lines[i].Url)));
        BtnMoreNews.Visibility = lines.Count > 1 ? Visibility.Visible : Visibility.Collapsed;
        BtnMoreNews.Content = _newsOpen ? I18n.T("str.news.less") : I18n.F("str.news.more_fmt", lines.Count - 1);
    }

    private void OnMoreNews(object sender, RoutedEventArgs e)
    {
        _newsOpen = !_newsOpen;
        RenderNews();
    }

    private StackPanel BuildNews(NewsLine line, bool leads)
    {
        var all = new StackPanel { Margin = new Thickness(0, 0, 0, 10) };
        string when = HubNews.IsDate(line.Date) ? DateOnly.ParseExact(line.Date, "yyyy-MM-dd", CultureInfo.InvariantCulture).ToString("M", CultureInfo.GetCultureInfo(I18n.CurrentCode)) : I18n.T("str.news.notice");
        all.Children.Add(new TextBlock { Text = when, Style = (Style)FindResource("Small"), Foreground = FindBrush("Muted") });
        all.Children.Add(new TextBlock { Text = line.Title, FontSize = 14, FontWeight = FontWeights.SemiBold, Foreground = FindBrush("Text"), TextWrapping = TextWrapping.Wrap });
        if (line.Text.Length > 0)
            all.Children.Add(new TextBlock { Text = line.Text, Style = (Style)FindResource("Small"), TextWrapping = TextWrapping.Wrap, Margin = new Thickness(0, 2, 0, 0) });
        if (leads)
        {
            Button read = MakeButton(I18n.T("str.news.read"), "Btn", true, (_, _) => OpenNews(line.Url));
            read.HorizontalAlignment = HorizontalAlignment.Left;
            read.Margin = new Thickness(0, 6, 0, 0);
            all.Children.Add(read);
        }
        return all;
    }

    private void OpenNews(string url)
    {
        if (!HubNews.IsSafe(url)) return;
        try { Process.Start(new ProcessStartInfo(url) { UseShellExecute = true })?.Dispose(); }
        catch (Exception ex) when (ex is System.ComponentModel.Win32Exception or InvalidOperationException) { SetStatus(ex.Message); }
    }
}
