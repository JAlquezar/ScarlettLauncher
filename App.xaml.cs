using System.Threading;
using System.Windows;
using ScarlettLauncher.Services;

namespace ScarlettLauncher;

public partial class App : Application
{
    private Mutex? _instanceMutex;
    private bool _ownsMutex;
    private CancellationTokenSource? _deepLinkPipeCts;

    public static bool ForceTourRequested { get; private set; }

    protected override void OnStartup(StartupEventArgs e)
    {
        LauncherProfile.Choose(e.Args);
        ForceTourRequested = e.Args.Any(a => string.Equals(a, "--tour", StringComparison.OrdinalIgnoreCase));
        LauncherUpdater.WaitForPreviousProcess(e.Args);
        LauncherUpdater.CleanupOldUpdateFiles();

        AppConfig startupConfig = ConfigStore.Load();
        I18n.Apply(startupConfig.Language);

        if (e.Args.Any(a => string.Equals(a, "--software-render", StringComparison.OrdinalIgnoreCase)))
            System.Windows.Media.RenderOptions.ProcessRenderMode = System.Windows.Interop.RenderMode.SoftwareOnly;

        DeepLinkService.TryFindDeepLinkArg(e.Args, out string initialDeepLink);

        _instanceMutex = new Mutex(true, LauncherProfile.Own(@"Local\ScarlettLauncher.SingleInstance"), out _ownsMutex);
        if (!_ownsMutex)
        {
            if (!string.IsNullOrWhiteSpace(initialDeepLink) &&
                DeepLinkService.TryForwardToRunningInstance(initialDeepLink, LauncherProfile.Own(DeepLinkService.PipeName)))
            {
                Shutdown();
                return;
            }
            MessageBox.Show(
                I18n.T("str.app.already_running"),
                "Scarlett Launcher",
                MessageBoxButton.OK,
                MessageBoxImage.Information);
            Shutdown();
            return;
        }

        try
        {
            string? exePath = Environment.ProcessPath;
            if (!string.IsNullOrWhiteSpace(exePath) && LauncherProfile.IsMain)
                DeepLinkService.RegisterCurrentUserProtocol(exePath);
        }
        catch { /* non-fatal registry check */ }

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

            _deepLinkPipeCts = DeepLinkService.StartPipeListener(uri =>
                Dispatcher.BeginInvoke(() => win.HandleIncomingDeepLink(uri)), LauncherProfile.Own(DeepLinkService.PipeName));

            win.StartGameLine();
            win.BringWebView2();

            if (!string.IsNullOrWhiteSpace(initialDeepLink))
                Dispatcher.BeginInvoke(() => win.HandleIncomingDeepLink(initialDeepLink));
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
        try { _deepLinkPipeCts?.Cancel(); } catch { }
        _deepLinkPipeCts?.Dispose();
        _deepLinkPipeCts = null;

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
