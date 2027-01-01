using System.Windows;
using ScarlettLauncher.Services;
using ScarlettLauncher.Services.Joining;
using ScarlettLauncher.Services.Security;

namespace ScarlettLauncher;

/// <summary>Joining a server whose resources may ask the player to wait or to fill in a form.</summary>
public partial class MainWindow
{
    /// <summary>Says what would stop the player before asking for the password or opening the game.</summary>
    private async Task<bool> MayEnterAsync(string address, RemoteServerInfo info, CancellationToken ct)
    {
        JoinObstacle why = JoinCheck.Of(info, await JoinCheck.AskAsync(address, info, ct));
        if (why == JoinObstacle.None) return true;
        string text = JoinCheck.Explain(why, info);
        AppendLog($"[scarlett-net] before joining {info.Name}: {why} (server v{info.ServerVersion}, protocol {info.ProtocolVersion})");
        if (why == JoinObstacle.GamePortSilent) return Ask(text, MessageBoxImage.Warning);
        SetStatus(text.Split('\n')[0]);
        if (why == JoinObstacle.LauncherTooOld) await OfferLauncherUpdateAsync(text);
        else MessageBox.Show(this, text, "Scarlett Launcher", MessageBoxButton.OK, MessageBoxImage.Warning);
        return false;
    }

    private async Task OfferLauncherUpdateAsync(string why)
    {
        if (!Ask($"{why}\n\n{I18n.T("str.join.update_ask")}", MessageBoxImage.Warning)) return;
        await CheckLauncherUpdateAsync(silent: false);
        if (_pendingLauncherUpdate is not null) OnApplyLauncherUpdate(this, new RoutedEventArgs());
    }

    private ExpectedKey ExpectedKeyOf(string address, RemoteServerInfo? info) => ServerKeys.Expected(
        _config, address, _masterServers.FirstOrDefault(s => s.Address.Equals(address.Trim(), StringComparison.OrdinalIgnoreCase))?.ServerKeyHex,
        ScarlettNetBridge.ModsDirectory(ActiveRunner, _config), $"{info?.Host}:{info?.RelayPort}");

    /// <summary>The server at that address has another key. Only the player knows whether that was to be expected.</summary>
    private bool AcceptsOtherKey(string server, JoinServerResult res)
    {
        AppendLog($"[scarlett-net] {server}: the key of the server is not the one that was known ({(res.ServerKeyHex.Length > 0 ? res.ServerKeyHex[..16] : "it says none")})");
        return MessageBox.Show(this, $"{res.Message}\n\n{I18n.T("str.join.key_ask")}", server, MessageBoxButton.YesNo, MessageBoxImage.Warning, MessageBoxResult.No) == MessageBoxResult.Yes;
    }

    private async Task<JoinServerResult> JoinWithDoorAsync(string address, string server, string? password, CancellationToken ct, ExpectedKey expected, string? rulesVersion = null, bool quiet = false)
    {
        var door = new JoinDoor();
        JoinWaitWindow? window = null;
        door.Changed += wait => Dispatcher.Invoke(() =>
        {
            if (door.GaveUp) return;
            if (window is null)
            {
                window = new JoinWaitWindow(door, server) { Owner = IsVisible ? this : null, ShowActivated = !quiet };
                window.Show();
            }
            window.Show(wait);
        });
        try { return await ScarlettServerClient.JoinServerAsync(address, _config.Profile, password, InstalledModTokens(), ct, rulesVersion, door: door, expected: expected); }
        finally { window?.Finish(); }
    }
}
