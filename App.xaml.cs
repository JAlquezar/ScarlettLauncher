using System.Threading;
using System.Windows;
using ScarlettLauncher.Services;

namespace ScarlettLauncher;

public partial class App : Application
{
    private Mutex? _instanceMutex;
    private bool _ownsMutex;

    protected override void OnStartup(StartupEventArgs e)
    {
        LauncherUpdater.WaitForPreviousProcess(e.Args);
        LauncherUpdater.CleanupOldUpdateFiles();

        AppConfig startupConfig = ConfigStore.Load();
        I18n.Apply(startupConfig.Language);

        if (e.Args.Any(a => string.Equals(a, "--software-render", StringComparison.OrdinalIgnoreCase)))
            System.Windows.Media.RenderOptions.ProcessRenderMode = System.Windows.Interop.RenderMode.SoftwareOnly;

        _instanceMutex = new Mutex(true, @"Local\ScarlettLauncher.SingleInstance", out _ownsMutex);
        if (!_ownsMutex)
        {
            MessageBox.Show(
                I18n.T("str.app.already_running"),
                "Scarlett Launcher",
                MessageBoxButton.OK,
                MessageBoxImage.Information);
            Shutdown();
            return;
        }

        base.OnStartup(e);

        DispatcherUnhandledException += (_, args) =>
        {
            Exception root = args.Exception.InnerException ?? args.Exception;
            MessageBox.Show(root.Message, "Scarlett Launcher", MessageBoxButton.OK, MessageBoxImage.Error);
            args.Handled = true;
            if (MainWindow is null || !MainWindow.IsVisible)
                Shutdown(1);
        };

        try
        {
            var win = new MainWindow();
            MainWindow = win;
            win.Show();
        }
        catch (Exception ex)
        {
            Exception root = ex.InnerException ?? ex;
            MessageBox.Show(
                $"{root.Message}\n\n{root.GetType().Name}",
                "Scarlett Launcher",
                MessageBoxButton.OK,
                MessageBoxImage.Error);
            Shutdown(1);
        }
    }

    protected override void OnExit(ExitEventArgs e)
    {
        if (_ownsMutex && _instanceMutex is not null)
        {
            try { _instanceMutex.ReleaseMutex(); }
            catch (ApplicationException) { /* Mutex may not belong to exiting thread. */ }
        }

        _instanceMutex?.Dispose();
        _instanceMutex = null;
        base.OnExit(e);
    }
}
