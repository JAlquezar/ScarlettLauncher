using System.Diagnostics;
using System.Runtime.InteropServices;

namespace ScarlettLauncher.Services;

public sealed record GpuInfo(string Name, long DedicatedVramBytes, int VramGb);

public sealed record DxgiDisplayInfo(
    string DeviceName,
    int Left,
    int Top,
    int Width,
    int Height,
    int RefreshHz,
    bool IsPrimary,
    bool HdrSupported,
    float MaxLuminanceNits,
    float MinLuminanceNits)
{
    public string Label
    {
        get
        {
            string hdr = HdrSupported
                ? $" · HDR {(MaxLuminanceNits > 0 ? $"{Math.Round(MaxLuminanceNits)} nits" : "")}".TrimEnd()
                : "";
            string prim = IsPrimary ? " *" : "";
            return $"{DeviceName.TrimStart('\\', '.')}{prim} · {Width}×{Height} @ {RefreshHz} Hz{hdr}";
        }
    }
}

public sealed record HardwarePreset(string NameKey, string ConsoleMode, string StreamBudget, int FrameRate);

public readonly record struct WindowPlacementRect(int X, int Y, int Width, int Height);

/// <summary>
/// Direct DXGI 1.6 COM P/Invoke inspector for GPU VRAM, per-display HDR peak luminance
/// (<c>IDXGIOutput6</c>), VRAM launch presets, and target-monitor window placement.
/// </summary>
public static class HardwareAdvisor
{
    private const uint DxgiAdapterFlagSoftware = 2;
    private const int DxgiColorSpaceRgbFullG2084 = 12;
    private const uint SwpNozorder = 0x0004;
    private const uint SwpNoactivate = 0x0010;
    private const uint GwOwner = 4;
    private const int GwlStyle = -16;
    private const int GwlExStyle = -20;
    private const long WsCaption = 0x00C00000L;
    private const long WsExToolWindow = 0x00000080L;
    private const long WsExLayered = 0x00080000L;
    private const uint MonitorDefaultToNearest = 2;

    public static (GpuInfo? PrimaryGpu, IReadOnlyList<DxgiDisplayInfo> Displays) DetectHardware()
    {
        GpuInfo? bestGpu = null;
        var displays = new List<DxgiDisplayInfo>();
        IReadOnlyList<DisplayInfo> win32Displays = DisplayDetector.EnumerateDisplays();

        try
        {
            Guid iidFactory = typeof(IDXGIFactory1).GUID;
            if (CreateDXGIFactory1(ref iidFactory, out object? factoryObj) == 0 && factoryObj is IDXGIFactory1 factory)
            {
                try
                {
                    for (uint a = 0; factory.EnumAdapters1(a, out IDXGIAdapter1? adapter) == 0 && adapter is not null; a++)
                    {
                        try
                        {
                            if (adapter.GetDesc1(out DxgiAdapterDesc1 desc) == 0 && (desc.Flags & DxgiAdapterFlagSoftware) == 0)
                            {
                                long vram = (long)(ulong)desc.DedicatedVideoMemory;
                                int gb = Math.Max(1, (int)Math.Round(vram / (1024.0 * 1024.0 * 1024.0)));
                                if (bestGpu is null || vram > bestGpu.DedicatedVramBytes)
                                    bestGpu = new GpuInfo((desc.Description ?? "GPU").Trim(), vram, gb);

                                EnumOutputsForAdapter(adapter, win32Displays, displays);
                            }
                        }
                        finally { Marshal.ReleaseComObject(adapter); }
                    }
                }
                finally { Marshal.ReleaseComObject(factory); }
            }
        }
        catch (Exception ex)
        {
            Debug.WriteLine($"[scarlett] DXGI inspection fallback: {ex.Message}");
        }

        if (displays.Count == 0)
        {
            foreach (DisplayInfo d in win32Displays)
                displays.Add(new DxgiDisplayInfo(d.DeviceName, 0, 0, d.Width, d.Height, d.RefreshHz, d.IsPrimary, false, 0, 0));
        }

        return (bestGpu, displays);
    }

    public static HardwarePreset RecommendPreset(GpuInfo? gpu)
    {
        if (gpu is null || gpu.VramGb < 10)
            return new HardwarePreset("str.settings.preset_vram_low", "series-s", "2000", 30);
        if (gpu.VramGb < 14)
            return new HardwarePreset("str.settings.preset_vram_mid", "series-x", "3500", 60);
        return new HardwarePreset("str.settings.preset_vram_high", "series-x", "default", 60);
    }

    public static WindowPlacementRect ComputeWindowPlacement(
        DxgiDisplayInfo display,
        int workLeft,
        int workTop,
        int workWidth,
        int workHeight,
        int currentWidth,
        int currentHeight,
        bool borderlessOrFullscreen)
    {
        if (borderlessOrFullscreen)
        {
            return new WindowPlacementRect(display.Left, display.Top, Math.Max(320, display.Width), Math.Max(240, display.Height));
        }

        int safeWorkW = workWidth > 0 ? workWidth : Math.Max(320, display.Width);
        int safeWorkH = workHeight > 0 ? workHeight : Math.Max(240, display.Height);
        int w = currentWidth > 0 ? currentWidth : safeWorkW;
        int h = currentHeight > 0 ? currentHeight : safeWorkH;

        if (w > safeWorkW || h > safeWorkH)
        {
            double scale = Math.Min((double)safeWorkW / w, (double)safeWorkH / h);
            w = Math.Max(320, (int)Math.Floor(w * scale));
            h = Math.Max(240, (int)Math.Floor(h * scale));
        }

        int x = workLeft + Math.Max(0, (safeWorkW - w) / 2);
        int y = workTop + Math.Max(0, (safeWorkH - h) / 2);
        return new WindowPlacementRect(x, y, Math.Max(320, w), Math.Max(240, h));
    }

    public static bool MoveProcessWindowToDisplay(int pid, DxgiDisplayInfo display, string? displayMode = null)
    {
        if (pid <= 0)
            return false;

        IntPtr bestHwnd = IntPtr.Zero;
        long bestArea = 0;
        int curX = 0, curY = 0, curW = 0, curH = 0;

        EnumWindows((hWnd, _) =>
        {
            GetWindowThreadProcessId(hWnd, out uint winPid);
            if (winPid != (uint)pid || !IsWindowVisible(hWnd) || GetWindow(hWnd, GwOwner) != IntPtr.Zero)
                return true;

            long exStyle = GetWindowLongPtr(hWnd, GwlExStyle).ToInt64();
            if ((exStyle & (WsExToolWindow | WsExLayered)) != 0)
                return true;

            if (!GetWindowRect(hWnd, out Rect r))
                return true;

            int w = r.Right - r.Left;
            int h = r.Bottom - r.Top;
            if (w < 320 || h < 240)
                return true;

            long area = (long)w * h;
            if (area > bestArea)
            {
                bestArea = area;
                bestHwnd = hWnd;
                curX = r.Left;
                curY = r.Top;
                curW = w;
                curH = h;
            }
            return true;
        }, IntPtr.Zero);

        if (bestHwnd == IntPtr.Zero)
            return false;

        long style = GetWindowLongPtr(bestHwnd, GwlStyle).ToInt64();
        bool isBorderlessWindow =
            string.Equals(displayMode, "borderless", StringComparison.OrdinalIgnoreCase)
            || string.Equals(displayMode, "fullscreen", StringComparison.OrdinalIgnoreCase)
            || (style & WsCaption) == 0;

        int workLeft = display.Left, workTop = display.Top, workW = display.Width, workH = display.Height;
        IntPtr hMon = MonitorFromPoint(new Win32Point { X = display.Left + 16, Y = display.Top + 16 }, MonitorDefaultToNearest);
        if (hMon != IntPtr.Zero)
        {
            var mi = new MonitorInfoEx { CbSize = Marshal.SizeOf<MonitorInfoEx>() };
            if (GetMonitorInfoW(hMon, ref mi))
            {
                workLeft = mi.Work.Left;
                workTop = mi.Work.Top;
                workW = mi.Work.Right - mi.Work.Left;
                workH = mi.Work.Bottom - mi.Work.Top;
            }
        }

        WindowPlacementRect target = ComputeWindowPlacement(display, workLeft, workTop, workW, workH, curW, curH, isBorderlessWindow);
        if (Math.Abs(curX - target.X) <= 2 && Math.Abs(curY - target.Y) <= 2 && Math.Abs(curW - target.Width) <= 2 && Math.Abs(curH - target.Height) <= 2)
            return true;
        return SetWindowPos(bestHwnd, IntPtr.Zero, target.X, target.Y, target.Width, target.Height, SwpNozorder | SwpNoactivate);
    }

    private static void EnumOutputsForAdapter(
        IDXGIAdapter1 adapter,
        IReadOnlyList<DisplayInfo> win32Displays,
        List<DxgiDisplayInfo> results)
    {
        for (uint o = 0; adapter.EnumOutputs(o, out IDXGIOutput? output) == 0 && output is not null; o++)
        {
            try
            {
                if (output is IDXGIOutput6 out6 && out6.GetDesc1(out DxgiOutputDesc1 d1) == 0)
                {
                    if (d1.AttachedToDesktop != 0)
                    {
                        string dev = (d1.DeviceName ?? "").Trim();
                        DisplayInfo? match = win32Displays.FirstOrDefault(x => x.DeviceName.Equals(dev, StringComparison.OrdinalIgnoreCase));
                        bool hdr = d1.ColorSpace == DxgiColorSpaceRgbFullG2084 || (d1.BitsPerColor >= 10 && d1.MaxLuminance > 300f);
                        results.Add(new DxgiDisplayInfo(
                            dev,
                            d1.DesktopCoordinates.Left,
                            d1.DesktopCoordinates.Top,
                            d1.DesktopCoordinates.Right - d1.DesktopCoordinates.Left,
                            d1.DesktopCoordinates.Bottom - d1.DesktopCoordinates.Top,
                            match?.RefreshHz ?? 60,
                            match?.IsPrimary ?? results.Count == 0,
                            hdr,
                            d1.MaxLuminance,
                            d1.MinLuminance));
                    }
                }
            }
            catch { /* output may not implement IDXGIOutput6 on older OS */ }
            finally { Marshal.ReleaseComObject(output); }
        }
    }

    private delegate bool EnumWindowsProc(IntPtr hWnd, IntPtr lParam);

    [DllImport("dxgi.dll")]
    private static extern int CreateDXGIFactory1(ref Guid riid, [MarshalAs(UnmanagedType.IUnknown)] out object? ppFactory);

    [DllImport("user32.dll")]
    private static extern bool EnumWindows(EnumWindowsProc lpEnumFunc, IntPtr lParam);

    [DllImport("user32.dll")]
    private static extern uint GetWindowThreadProcessId(IntPtr hWnd, out uint lpdwProcessId);

    [DllImport("user32.dll")]
    private static extern bool IsWindowVisible(IntPtr hWnd);

    [DllImport("user32.dll")]
    private static extern bool SetWindowPos(IntPtr hWnd, IntPtr hWndInsertAfter, int x, int y, int cx, int cy, uint flags);

    [DllImport("user32.dll")]
    private static extern IntPtr GetWindow(IntPtr hWnd, uint uCmd);

    [DllImport("user32.dll")]
    private static extern IntPtr GetWindowLongPtr(IntPtr hWnd, int nIndex);

    [DllImport("user32.dll")]
    private static extern bool GetWindowRect(IntPtr hWnd, out Rect lpRect);

    [DllImport("user32.dll")]
    private static extern IntPtr MonitorFromPoint(Win32Point pt, uint dwFlags);

    [DllImport("user32.dll", CharSet = CharSet.Unicode)]
    private static extern bool GetMonitorInfoW(IntPtr hMonitor, ref MonitorInfoEx lpmi);

    [StructLayout(LayoutKind.Sequential)]
    private struct Win32Point { public int X, Y; }

    [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)]
    private struct MonitorInfoEx
    {
        public int CbSize;
        public Rect Monitor;
        public Rect Work;
        public uint Flags;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 32)]
        public string DeviceName;
    }

    [ComImport, Guid("770aae78-f26f-4dba-a829-253c83d1b387"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    private interface IDXGIFactory1
    {
        [PreserveSig] int SetPrivateData(ref Guid name, uint dataSize, IntPtr data);
        [PreserveSig] int SetPrivateDataInterface(ref Guid name, [MarshalAs(UnmanagedType.IUnknown)] object unknown);
        [PreserveSig] int GetPrivateData(ref Guid name, ref uint dataSize, IntPtr data);
        [PreserveSig] int GetParent(ref Guid riid, [MarshalAs(UnmanagedType.IUnknown)] out object parent);
        [PreserveSig] int EnumAdapters(uint adapter, out IntPtr ppAdapter);
        [PreserveSig] int MakeWindowAssociation(IntPtr hwnd, uint flags);
        [PreserveSig] int GetWindowAssociation(out IntPtr hwnd);
        [PreserveSig] int CreateSwapChain([MarshalAs(UnmanagedType.IUnknown)] object device, IntPtr desc, out IntPtr swapChain);
        [PreserveSig] int CreateSoftwareAdapter(IntPtr module, out IntPtr adapter);
        [PreserveSig] int EnumAdapters1(uint adapter, [MarshalAs(UnmanagedType.Interface)] out IDXGIAdapter1? ppAdapter);
        [PreserveSig] bool IsCurrent();
    }

    [ComImport, Guid("29038f61-3839-4626-91fd-086879011a05"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    private interface IDXGIAdapter1
    {
        [PreserveSig] int SetPrivateData(ref Guid name, uint dataSize, IntPtr data);
        [PreserveSig] int SetPrivateDataInterface(ref Guid name, [MarshalAs(UnmanagedType.IUnknown)] object unknown);
        [PreserveSig] int GetPrivateData(ref Guid name, ref uint dataSize, IntPtr data);
        [PreserveSig] int GetParent(ref Guid riid, [MarshalAs(UnmanagedType.IUnknown)] out object parent);
        [PreserveSig] int EnumOutputs(uint output, [MarshalAs(UnmanagedType.Interface)] out IDXGIOutput? ppOutput);
        [PreserveSig] int GetDesc(IntPtr pDesc);
        [PreserveSig] int CheckInterfaceSupport(ref Guid interfaceName, out long umdVersion);
        [PreserveSig] int GetDesc1(out DxgiAdapterDesc1 pDesc);
    }

    [ComImport, Guid("ae02eedb-c735-4690-8d52-5a8dc20213aa"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    private interface IDXGIOutput
    {
        [PreserveSig] int UnusedSlot();
    }

    [ComImport, Guid("068346e8-aaec-4b84-add7-137f513f77a1"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    private interface IDXGIOutput6
    {
        [PreserveSig] int SetPrivateData(ref Guid name, uint dataSize, IntPtr data);
        [PreserveSig] int SetPrivateDataInterface(ref Guid name, [MarshalAs(UnmanagedType.IUnknown)] object unknown);
        [PreserveSig] int GetPrivateData(ref Guid name, ref uint dataSize, IntPtr data);
        [PreserveSig] int GetParent(ref Guid riid, [MarshalAs(UnmanagedType.IUnknown)] out object parent);
        [PreserveSig] int GetDesc(IntPtr pDesc);
        [PreserveSig] int GetDisplayModeList(int enumFormat, uint flags, ref uint numModes, IntPtr desc);
        [PreserveSig] int FindClosestMatchingMode(IntPtr modeToMatch, IntPtr closestMatch, [MarshalAs(UnmanagedType.IUnknown)] object? concernedDevice);
        [PreserveSig] int WaitForVBlank();
        [PreserveSig] int TakeOwnership([MarshalAs(UnmanagedType.IUnknown)] object device, bool exclusive);
        [PreserveSig] void ReleaseOwnership();
        [PreserveSig] int GetGammaControlCapabilities(IntPtr gammaCaps);
        [PreserveSig] int SetGammaControl(IntPtr array);
        [PreserveSig] int GetGammaControl(IntPtr array);
        [PreserveSig] int SetDisplaySurface(IntPtr scanoutSurface);
        [PreserveSig] int GetDisplaySurfaceData(IntPtr destination);
        [PreserveSig] int GetFrameStatistics(IntPtr stats);
        [PreserveSig] int GetDisplayModeList1(int enumFormat, uint flags, ref uint numModes, IntPtr desc);
        [PreserveSig] int FindClosestMatchingMode1(IntPtr modeToMatch, IntPtr closestMatch, [MarshalAs(UnmanagedType.IUnknown)] object? concernedDevice);
        [PreserveSig] int GetDisplaySurfaceData1(IntPtr destination);
        [PreserveSig] int DuplicateOutput([MarshalAs(UnmanagedType.IUnknown)] object device, out IntPtr outputDuplication);
        [PreserveSig] bool SupportsOverlays();
        [PreserveSig] int CheckOverlaySupport(int enumFormat, [MarshalAs(UnmanagedType.IUnknown)] object concernedDevice, out uint flags);
        [PreserveSig] int CheckOverlayColorSpaceSupport(int format, int colorSpace, [MarshalAs(UnmanagedType.IUnknown)] object concernedDevice, out uint flags);
        [PreserveSig] int DuplicateOutput1([MarshalAs(UnmanagedType.IUnknown)] object device, uint flags, uint formatsCount, IntPtr pSupportedFormats, out IntPtr outputDuplication);
        [PreserveSig] int GetDesc1(out DxgiOutputDesc1 pDesc);
        [PreserveSig] int CheckHardwareCompositionSupport(out uint flags);
    }

    [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)]
    private struct DxgiAdapterDesc1
    {
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 128)]
        public string Description;
        public uint VendorId;
        public uint DeviceId;
        public uint SubSysId;
        public uint Revision;
        public nuint DedicatedVideoMemory;
        public nuint DedicatedSystemMemory;
        public nuint SharedSystemMemory;
        public uint LuidLow;
        public int LuidHigh;
        public uint Flags;
    }

    [StructLayout(LayoutKind.Sequential)]
    private struct Rect { public int Left, Top, Right, Bottom; }

    [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)]
    private struct DxgiOutputDesc1
    {
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 32)]
        public string DeviceName;
        public Rect DesktopCoordinates;
        public int AttachedToDesktop;
        public int Rotation;
        public IntPtr Monitor;
        public uint BitsPerColor;
        public int ColorSpace;
        [MarshalAs(UnmanagedType.ByValArray, SizeConst = 2)] public float[] RedPrimary;
        [MarshalAs(UnmanagedType.ByValArray, SizeConst = 2)] public float[] GreenPrimary;
        [MarshalAs(UnmanagedType.ByValArray, SizeConst = 2)] public float[] BluePrimary;
        [MarshalAs(UnmanagedType.ByValArray, SizeConst = 2)] public float[] WhitePoint;
        public float MinLuminance;
        public float MaxLuminance;
        public float MaxFullFrameLuminance;
    }
}
