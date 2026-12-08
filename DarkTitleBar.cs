using System.Runtime.InteropServices;
using System.Windows;
using System.Windows.Interop;

namespace ScarlettLauncher;

/// <summary>Paints the standard title bar dark on Windows 10 1809+ and Windows 11.</summary>
internal static class DarkTitleBar
{
    private const int DwmwaUseImmersiveDarkMode = 20;
    private const int DwmwaUseImmersiveDarkModeBefore20H1 = 19;

    [DllImport("dwmapi.dll", PreserveSig = true)]
    private static extern int DwmSetWindowAttribute(IntPtr hwnd, int attribute, ref int value, int size);

    public static void Apply(Window window)
    {
        try
        {
            IntPtr handle = new WindowInteropHelper(window).Handle;
            if (handle == IntPtr.Zero)
            {
                window.SourceInitialized += (_, _) => Apply(window);
                return;
            }

            int on = 1;
            if (DwmSetWindowAttribute(handle, DwmwaUseImmersiveDarkMode, ref on, sizeof(int)) != 0)
                DwmSetWindowAttribute(handle, DwmwaUseImmersiveDarkModeBefore20H1, ref on, sizeof(int));
        }
        catch
        {
            // An undecorated title bar is cosmetic; never let it stop the launcher.
        }
    }
}
