using System.Windows;
using ScarlettLauncher.Services;
using ScarlettLauncher.Services.Meet;
using ScarlettLauncher.Services.Passage;

namespace ScarlettLauncher;

/// <summary>By where the launcher and the game reach a server: by its port of the game when it can be, and with a code when it has no port open.</summary>
public partial class MainWindow
{
    private bool _closes;

    private void InitializeWays() =>
        Passages.Tools = Passages.Tools with { Hub = ct => BackendDiscoveryService.ResolveEffectiveBackendUrlAsync(_config.MasterServerUrl, ct) };

    /// <summary>The address as the rest of the launcher uses it. A code may be written in several ways.</summary>
    private static string AddressOf(string written) => InviteCode.Clean(written) is { Length: > 0 } code ? code : written.Trim();

    /// <summary>Before asking the server anything. Without a way it is asked by its web port, as always.</summary>
    private async Task OpenWayAsync(string address, CancellationToken ct)
    {
        string? key = _masterServers.FirstOrDefault(s => s.Address.Equals(address, StringComparison.OrdinalIgnoreCase))?.ServerKeyHex;
        PassageWay? way = await Passages.OpenAsync(address, key, ct);
        string shown = StreamerPrivacyService.MaskServerAddress(address, _config.StreamerPrivacyMode);
        AppendLog(way is null ? $"[scarlett-net] {shown}: by its web port ({(Passages.Explain(address) is { Length: > 0 } why ? why : "it has no other way")})"
            : $"[scarlett-net] {shown}: by its port of the game, {(way.IsGuided ? "with its code" : "straight")}, {way.RoundTripMs:0} ms");
    }

    /// <summary>A code leads to its server or to nothing, and then the player is told which of the two sides has to do something.</summary>
    private bool StopsAtTheCode(string address)
    {
        string why = Passages.IsMistaken(address) ? I18n.T("str.invite.mistake") : InviteCode.Clean(address).Length > 0 ? Passages.Explain(address) : "";
        if (why.Length == 0) return false;
        SetStatus(why.Split('\n')[0]);
        MessageBox.Show(this, why, "Scarlett Launcher", MessageBoxButton.OK, MessageBoxImage.Information);
        return true;
    }

    /// <summary>Whether the player wants to close the launcher although the game goes by it.</summary>
    private bool MayClose() => _closes = _closes || !Passages.CarriesTheGame || !_runner.IsRunning || Ask(I18n.T("str.invite.close_ask"), MessageBoxImage.Warning);
}
