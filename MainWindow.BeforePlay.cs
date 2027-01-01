using System.Windows;
using ScarlettLauncher.Services;

namespace ScarlettLauncher;

/// <summary>What the launcher asks before the game starts, when something is not as it should be.</summary>
public partial class MainWindow
{
    /// <summary>The player already said to play with it: once for each time that the launcher is opened is enough.</summary>
    private string _acceptedGameDir = "";

    private bool MayPlay(RunnerProfile active)
    {
        if (!_config.ChecksBeforePlaying) return true;

        string exe = System.IO.Path.Combine(_config.GameDir, GameLocator.ExeName);
        if (_acceptedGameDir != _config.GameDir && GameBuild.Explain(GameBuild.Read(exe)) is { } problem)
        {
            AppendLog($"[preflight] {problem}");
            if (!Ask($"{problem}\n\n{exe}\n\n{I18n.T("str.preflight.build_ask")}", MessageBoxImage.Warning))
            {
                SetStatus(problem);
                return false;
            }
            _acceptedGameDir = _config.GameDir;
        }

        IReadOnlyList<string> copies = PluginCopies.Find(active, _config);
        if (copies.Count > 0 && Ask($"{I18n.F("str.preflight.copies_found_fmt", "\n\n" + string.Join("\n", copies))}\n\n{I18n.T("str.preflight.copies_ask")}", MessageBoxImage.Warning))
        {
            IReadOnlyList<string> stayed = PluginCopies.SetAside(copies);
            AppendLog($"[preflight] set aside: {string.Join(" · ", copies.Except(stayed))}");
            if (stayed.Count > 0)
                MessageBox.Show(this, I18n.F("str.preflight.copies_stayed_fmt", "\n\n" + string.Join("\n", stayed)), "Scarlett Launcher",
                    MessageBoxButton.OK, MessageBoxImage.Warning);
        }
        return true;
    }

    private Task _webView2 = Task.CompletedTask;
    private bool LacksWebView2 => _config.ChecksBeforePlaying && !_config.WebView2OfferRefused && SystemReadinessService.WebView2Version() is null;

    /// <summary>It is a part of Scarlett as any other, so it comes by itself when the launcher opens. Almost every Windows has it already.</summary>
    internal void BringWebView2()
    {
        if (LacksWebView2) _webView2 = InstallWebView2Async(alone: true);
    }

    /// <summary>If it could not come by itself, it is asked when joining a server, which is when it is needed. Whoever says no is not asked again, and finds it in PC setup.</summary>
    private async Task OfferWebView2Async()
    {
        if (!_webView2.IsCompleted) SetStatus(I18n.T("str.preflight.webview2_installing"));
        await _webView2;
        if (!LacksWebView2) return;
        if (!Ask(I18n.T("str.preflight.webview2_ask"), MessageBoxImage.Question))
        {
            _config.WebView2OfferRefused = true;
            ConfigStore.Save(_config);
            return;
        }
        await InstallWebView2Async(alone: false);
    }

    private async Task InstallWebView2Async(bool alone)
    {
        SetStatus(I18n.T("str.preflight.webview2_installing"));
        try
        {
            using var limit = new CancellationTokenSource(TimeSpan.FromMinutes(5));
            await WebView2Installer.InstallAsync(limit.Token);
            AppendLog($"[preflight] WebView2 {SystemReadinessService.WebView2Version()}");
            SetStatus(I18n.T("str.preflight.webview2_done"));
        }
        catch (Exception ex)
        {
            AppendLog($"[preflight] WebView2: {ex.Message}");
            SetStatus(I18n.T("str.preflight.webview2_failed"));
            if (!alone) MessageBox.Show(this, $"{I18n.T("str.preflight.webview2_failed")}\n\n{ex.Message}", "Scarlett Launcher", MessageBoxButton.OK, MessageBoxImage.Warning);
        }
    }

    private bool Ask(string question, MessageBoxImage image) =>
        MessageBox.Show(this, question, "Scarlett Launcher", MessageBoxButton.YesNo, image) == MessageBoxResult.Yes;
}
