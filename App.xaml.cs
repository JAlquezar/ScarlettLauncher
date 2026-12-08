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

        _instanceMutex = new Mutex(true, @"Local\ScarlettLauncher.SingleInstance", out _ownsMutex);
        if (!_ownsMutex)
        {
            MessageBox.Show(
                "Scarlett Launcher ya está en ejecución.",
                "Scarlett Launcher",
                MessageBoxButton.OK,
                MessageBoxImage.Information);
            Shutdown();
            return;
        }

        base.OnStartup(e);

        DispatcherUnhandledException += (_, args) =>
        {
            MessageBox.Show(args.Exception.Message, "Scarlett Launcher", MessageBoxButton.OK, MessageBoxImage.Error);
            args.Handled = true;
        };
    }

    protected override void OnExit(ExitEventArgs e)
    {
        if (_ownsMutex && _instanceMutex is not null)
        {
            try
            {
                _instanceMutex.ReleaseMutex();
            }
            catch (ApplicationException)
            {
                // Mutex may not belong to exiting thread if startup aborted early.
            }
        }

        _instanceMutex?.Dispose();
        _instanceMutex = null;
        base.OnExit(e);
    }
}
