using System.Diagnostics;
using System.Runtime.InteropServices;

namespace ScarlettLauncher.Services;

public sealed record DisplayInfo(string DeviceName, int Width, int Height, int RefreshHz, bool IsPrimary)
{
    public string Label =>
        $"{DeviceName.TrimStart('\\', '.')} · {Width}×{Height} @ {RefreshHz} Hz{(IsPrimary ? " (Principal)" : "")}";
}

/// <summary>
/// Enumerates active Windows monitors and refresh rates via Win32 User32 P/Invoke (zero NuGet).
/// </summary>
public static class DisplayDetector
{
    private const int EnumCurrentSettings = -1;
    private const uint MonitorInfoFPrimary = 1;

    private delegate bool MonitorEnumProc(IntPtr hMonitor, IntPtr hdcMonitor, ref Rect lprcMonitor, IntPtr dwData);

    [DllImport("user32.dll")]
    private static extern bool EnumDisplayMonitors(IntPtr hdc, IntPtr lprcClip, MonitorEnumProc lpfnEnum, IntPtr dwData);

    [DllImport("user32.dll", CharSet = CharSet.Unicode)]
    private static extern bool GetMonitorInfoW(IntPtr hMonitor, ref MonitorInfoEx lpmi);

    [DllImport("user32.dll", CharSet = CharSet.Unicode)]
    private static extern bool EnumDisplaySettingsW(string lpszDeviceName, int iModeNum, ref DevModeW lpDevMode);

    public static IReadOnlyList<DisplayInfo> EnumerateDisplays()
    {
        var list = new List<DisplayInfo>();
        try
        {
            EnumDisplayMonitors(IntPtr.Zero, IntPtr.Zero, (IntPtr hMon, IntPtr _, ref Rect _, IntPtr _) =>
            {
                var mi = new MonitorInfoEx { cbSize = (uint)Marshal.SizeOf<MonitorInfoEx>() };
                if (GetMonitorInfoW(hMon, ref mi))
                {
                    int w = mi.rcMonitor.Right - mi.rcMonitor.Left;
                    int h = mi.rcMonitor.Bottom - mi.rcMonitor.Top;
                    int hz = 60;

                    var dm = new DevModeW { dmSize = (ushort)Marshal.SizeOf<DevModeW>() };
                    if (EnumDisplaySettingsW(mi.szDevice, EnumCurrentSettings, ref dm))
                    {
                        if (dm.dmPelsWidth > 0) w = (int)dm.dmPelsWidth;
                        if (dm.dmPelsHeight > 0) h = (int)dm.dmPelsHeight;
                        if (dm.dmDisplayFrequency > 0) hz = (int)dm.dmDisplayFrequency;
                    }

                    list.Add(new DisplayInfo(mi.szDevice, w, h, hz, (mi.dwFlags & MonitorInfoFPrimary) != 0));
                }

                return true;
            }, IntPtr.Zero);
        }
        catch (Exception ex)
        {
            Debug.WriteLine($"[scarlett] DisplayDetector failed: {ex.Message}");
        }

        return list;
    }

    [StructLayout(LayoutKind.Sequential)]
    private struct Rect { public int Left, Top, Right, Bottom; }

    [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)]
    private struct MonitorInfoEx
    {
        public uint cbSize;
        public Rect rcMonitor;
        public Rect rcWork;
        public uint dwFlags;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 32)]
        public string szDevice;
    }

    [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)]
    private struct DevModeW
    {
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 32)]
        public string dmDeviceName;
        public ushort dmSpecVersion;
        public ushort dmDriverVersion;
        public ushort dmSize;
        public ushort dmDriverExtra;
        public uint dmFields;
        public int dmPositionX;
        public int dmPositionY;
        public uint dmDisplayOrientation;
        public uint dmDisplayFixedOutput;
        public short dmColor;
        public short dmDuplex;
        public short dmYResolution;
        public short dmTTOption;
        public short dmCollate;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 32)]
        public string dmFormName;
        public ushort dmLogPixels;
        public uint dmBitsPerPel;
        public uint dmPelsWidth;
        public uint dmPelsHeight;
        public uint dmDisplayFlags;
        public uint dmDisplayFrequency;
        public uint dmICMMethod;
        public uint dmICMIntent;
        public uint dmMediaType;
        public uint dmDitherType;
        public uint dmReserved1;
        public uint dmReserved2;
        public uint dmPanningWidth;
        public uint dmPanningHeight;
    }
}
