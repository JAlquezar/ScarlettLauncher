using System.Windows;
using ScarlettLauncher.Services;

namespace ScarlettLauncher;

/// <summary>To enter a server that is not in the list: with its code or its address, or looking for it in the network of the house.</summary>
public partial class MainWindow
{
    private void OnToggleEnterByCode(object sender, RoutedEventArgs e)
    {
        bool show = PanelEnterByCode.Visibility != Visibility.Visible;
        PanelEnterByCode.Visibility = show ? Visibility.Visible : Visibility.Collapsed;
        if (!show) { PwdDirectPass.Clear(); return; }
        PanelOnlineServers.ScrollToTop();
        TxtDirectIp.Focus();
        TxtDirectIp.SelectAll();
    }

    private async void OnDirectConnect(object sender, RoutedEventArgs e)
    {
        string addr = TxtDirectIp.Text.Trim();
        if (string.IsNullOrWhiteSpace(addr))
        {
            MessageBox.Show(this, I18n.T("str.online.direct_ip_missing"), "Scarlett Launcher", MessageBoxButton.OK, MessageBoxImage.Warning);
            return;
        }

        string? pass = string.IsNullOrEmpty(PwdDirectPass.Password) ? null : PwdDirectPass.Password;
        await ConnectToScarlettServerAsync(addr, pass, null, ChkDirectRememberPass.IsChecked == true);
    }

    private void OnToggleListAddress(object sender, RoutedEventArgs e) =>
        PanelListAddress.Visibility = PanelListAddress.Visibility == Visibility.Visible ? Visibility.Collapsed : Visibility.Visible;

    private void OnToggleAddServer(object sender, RoutedEventArgs e)
    {
        bool show = BorderAddServer.Visibility != Visibility.Visible;
        BorderAddServer.Visibility = show ? Visibility.Visible : Visibility.Collapsed;
        if (show) TxtServerName.Focus();
        else { TxtServerName.Clear(); TxtServerAddr.Clear(); }
    }

    private void OnSaveCustomServer(object sender, RoutedEventArgs e)
    {
        string name = TxtServerName.Text.Trim();
        string addr = TxtServerAddr.Text.Trim();
        string kind = ComboTag(CmbServerKind, "scarlett-server");
        if (string.IsNullOrWhiteSpace(addr))
        {
            MessageBox.Show(this, I18n.T("str.online.add_server_invalid"), "Scarlett Launcher", MessageBoxButton.OK, MessageBoxImage.Warning);
            return;
        }

        var server = new ServerEndpoint
        {
            Id = $"custom-{Guid.NewGuid():N}"[..16],
            Name = name.Length > 0 ? name : StreamerPrivacyService.MaskServerAddress(addr, _config.StreamerPrivacyMode),
            Address = addr,
            ProviderKind = kind,
            Region = "Private / Custom",
            IsCustom = true,
        };
        _config.SavedServers.Add(server);
        ConfigStore.Save(_config);
        BorderAddServer.Visibility = PanelEnterByCode.Visibility = Visibility.Collapsed;
        TxtServerName.Clear();
        TxtServerAddr.Clear();
        RenderServerCards();
        _ = ShowServerDetailsAsync(server, open: false);
    }
}
