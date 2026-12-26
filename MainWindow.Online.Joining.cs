using System.Windows;
using ScarlettLauncher.Services;
using ScarlettLauncher.Services.Joining;

namespace ScarlettLauncher;

/// <summary>Joining a server whose resources may ask the player to wait or to fill in a form.</summary>
public partial class MainWindow
{
    private async Task<JoinServerResult> JoinWithDoorAsync(string address, string server, string? password, CancellationToken ct, string? rulesVersion = null)
    {
        var door = new JoinDoor();
        JoinWaitWindow? window = null;
        door.Changed += wait => Dispatcher.Invoke(() =>
        {
            if (door.GaveUp) return;
            if (window is null)
            {
                window = new JoinWaitWindow(door, server) { Owner = IsVisible ? this : null };
                window.Show();
            }
            window.Show(wait);
        });
        try { return await ScarlettServerClient.JoinServerAsync(address, _config.Profile, password, InstalledModTokens(), ct, rulesVersion, door: door); }
        finally { window?.Finish(); }
    }
}
