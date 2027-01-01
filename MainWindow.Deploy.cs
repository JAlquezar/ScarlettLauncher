using System.IO;
using System.Windows;
using ScarlettLauncher.Services;

namespace ScarlettLauncher;

/// <summary>What has to be in the folder of the runner before the game starts, and before the plugin is given a session.</summary>
public partial class MainWindow
{
    /// <summary>Without a session in this window, the one on disk is from another day: story mode would start as if it were online.</summary>
    private void PrepareRunnerFolder(RunnerProfile runner, bool preload)
    {
        if (preload || !LarpInstaller.IsInstalled(runner, _config)) return;
        if (string.IsNullOrWhiteSpace(_activeSessionAddress)) ScarlettNetBridge.ClearSessionFile(runner, _config);
        try
        {
            if (ScarlettNetBridge.RefreshPlugin(runner, _config)) AppendLog("[scarlett-net] ScarlettNet.asi updated before starting the game");
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException)
        {
            AppendLog($"[scarlett-net] ScarlettNet.asi could not be updated: {ex.Message}");
        }
    }

    /// <summary>
    /// The plugin goes first. If the game has an older one open it cannot be replaced, and giving it the session would let two
    /// players in with different versions.
    /// </summary>
    private bool TryDeployPlugin(out string status)
    {
        try
        {
            (_, status) = ScarlettNetBridge.EnsurePluginDeployed(ActiveRunner, _config);
            return true;
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException)
        {
            status = I18n.T("str.session.plugin_in_use");
            AppendLog($"[scarlett-net] ScarlettNet.asi could not be updated: {ex.Message}");
            SetStatus(status);
            if (!GameEntry.Busy) MessageBox.Show(this, status, "Scarlett Launcher", MessageBoxButton.OK, MessageBoxImage.Warning);
            return false;
        }
    }
}
