using System.Diagnostics;
using System.Text;
using System.Text.Json.Nodes;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Input;
using System.Windows.Media;
using System.Windows.Threading;
using ScarlettLauncher.Services;
using ScarlettLauncher.Services.Joining;

namespace ScarlettLauncher;

/// <summary>What the player sees while the resources of a server decide if it comes in: their text, or their form.</summary>
public sealed class JoinWaitWindow : Window
{
    private readonly JoinDoor _door;
    private readonly StackPanel _content = new() { Margin = new Thickness(0, 14, 0, 14) };
    private readonly TextBlock _note;
    private int _card = -1;
    private string _message = "\0";
    private bool _over;

    public JoinWaitWindow(JoinDoor door, string server)
    {
        _door = door;
        Title = "Scarlett Launcher";
        Width = 520;
        SizeToContent = SizeToContent.Height;
        MaxHeight = Math.Max(320, SystemParameters.WorkArea.Height * 0.85);
        WindowStartupLocation = WindowStartupLocation.CenterOwner;
        ResizeMode = ResizeMode.NoResize;
        ShowInTaskbar = false;
        Background = Paint("Bg");
        SourceInitialized += (_, _) => DarkTitleBar.Apply(this);

        var leave = new Button { Content = I18n.T("str.common.cancel"), Style = Look("Btn"), IsCancel = true, HorizontalAlignment = HorizontalAlignment.Right };
        leave.Click += (_, _) => Close();
        _note = new TextBlock { Style = Look("Small"), Margin = new Thickness(0, 0, 0, 10), Visibility = Visibility.Collapsed };
        var root = new DockPanel { Margin = new Thickness(22) };
        var title = new TextBlock { Text = server, Style = Look("H2"), TextTrimming = TextTrimming.CharacterEllipsis };
        DockPanel.SetDock(title, Dock.Top);
        DockPanel.SetDock(leave, Dock.Bottom);
        DockPanel.SetDock(_note, Dock.Bottom);
        root.Children.Add(title);
        root.Children.Add(leave);
        root.Children.Add(_note);
        root.Children.Add(new ScrollViewer { Content = _content, VerticalScrollBarVisibility = ScrollBarVisibility.Auto });
        Content = root;
        Closed += (_, _) => { if (!_over) _door.GiveUp(); };
    }

    public void Show(JoinWait wait)
    {
        if (wait.CardId == _card && wait.Message == _message) return;
        bool sameCard = wait.CardId == _card && _card != 0;
        (_card, _message) = (wait.CardId, wait.Message);
        if (sameCard) return;  // what is being written stays
        _content.Children.Clear();
        _note.Visibility = Visibility.Collapsed;
        if (wait.CardId == 0)
        {
            _content.Children.Add(new TextBlock { Text = wait.Message.Length > 0 ? wait.Message : I18n.T("str.online.door_waiting"), TextWrapping = TextWrapping.Wrap, FontSize = 14 });
            _content.Children.Add(new ProgressBar { IsIndeterminate = true, Height = 4, Margin = new Thickness(0, 14, 0, 0) });
            return;
        }
        var view = new CardView(Paint, Look);
        view.LinkAsked += OpenLink;
        view.Submitted += data => Send(view, wait.CardId, data);
        _content.Children.Add(view.Draw(wait.Card));
        Activate();
    }

    /// <summary>The server decided: closing the window now does not take the player out.</summary>
    public void Finish() { _over = true; Close(); }

    private void Send(CardView view, int card, JsonObject data)
    {
        if (Encoding.UTF8.GetByteCount(data.ToJsonString()) > JoinDoor.MaxAnswerBytes) { Note(I18n.T("str.online.door_too_long")); return; }
        _door.Answer(card, data);
        view.Enable(false);
        Note(I18n.T("str.online.door_sent"));
        // If the server keeps the same form, it can be sent again.
        var again = new DispatcherTimer { Interval = TimeSpan.FromSeconds(3) };
        again.Tick += (_, _) => { again.Stop(); view.Enable(true); _note.Visibility = Visibility.Collapsed; };
        again.Start();
    }

    private void Note(string text) => (_note.Text, _note.Visibility) = (text, Visibility.Visible);

    private void OpenLink(string url)
    {
        if (MessageBox.Show(this, I18n.F("str.online.door_link_fmt", url), Title, MessageBoxButton.YesNo, MessageBoxImage.Question) != MessageBoxResult.Yes) return;
        try { Process.Start(new ProcessStartInfo(url) { UseShellExecute = true }); }
        catch (Exception ex) when (ex is System.ComponentModel.Win32Exception or InvalidOperationException) { Note(ex.Message); }
    }

    private static Brush Paint(string key) => Application.Current?.TryFindResource(key) as Brush ?? Brushes.Gray;
    private static Style? Look(string key) => Application.Current?.TryFindResource(key) as Style;
}
