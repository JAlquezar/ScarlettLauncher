using System.IO;
using System.Text;
using System.Windows;
using System.Windows.Threading;
using ScarlettLauncher.Services;

namespace ScarlettLauncher;

/// <summary>The log: on the screen, and whole on disk. Lines are gathered, because painting it again for each one took time from the game.</summary>
public partial class MainWindow
{
    private const int LogMostChars = 600_000, LogKeptChars = 300_000;

    private readonly LauncherLogFile _logFile = new(Path.Combine(ConfigStore.Dir, "launcher.log"));
    private readonly StringBuilder _logToPaint = new(), _logToWrite = new();
    private DispatcherTimer? _logTimer;
    private bool _logRepaint;

    private void AppendLog(string line)
    {
        _recentLines.Add(line);
        if (_recentLines.Count > MaxRecentLines)
            _recentLines.RemoveAt(0);

        _log.AppendLine(line);
        _logToWrite.Append(DateTime.UtcNow.ToString("HH:mm:ss.fff")).Append("Z ").AppendLine(line);
        if (_log.Length > LogMostChars)
        {
            _log.Remove(0, _log.Length - LogKeptChars);
            _logRepaint = true;
        }
        else if (!_logRepaint)
        {
            _logToPaint.AppendLine(line);
        }

        if (_logTimer is null)
        {
            _logTimer = new DispatcherTimer(DispatcherPriority.Background) { Interval = TimeSpan.FromMilliseconds(400) };
            _logTimer.Tick += (_, _) => FlushLog();
            LogBox.IsVisibleChanged += (_, _) => PaintLog();
        }
        _logTimer.Start();
    }

    /// <summary>Writes and paints what is waiting. Before exporting and closing it is called by hand.</summary>
    private void FlushLog()
    {
        _logTimer?.Stop();
        if (_logToWrite.Length > 0)
        {
            _logFile.Append(_logToWrite.ToString());
            _logToWrite.Clear();
        }
        PaintLog();
    }

    private void PaintLog()
    {
        // On another page nobody sees it. It is painted when they come back.
        if (!LogBox.IsVisible) { if (_logToPaint.Length > LogKeptChars) { _logRepaint = true; _logToPaint.Clear(); } return; }
        if (_logRepaint) LogBox.Text = _log.ToString();
        else if (_logToPaint.Length > 0) LogBox.AppendText(_logToPaint.ToString());
        else return;
        _logRepaint = false;
        _logToPaint.Clear();
        LogBox.ScrollToEnd();
    }

    private void OnClearLog(object sender, RoutedEventArgs e) => ClearLog();

    /// <summary>Only the screen. The one on disk keeps the whole day.</summary>
    private void ClearLog()
    {
        _log.Clear();
        _logToPaint.Clear();
        _logRepaint = false;
        _recentLines.Clear();
        LogBox.Clear();
    }
}
