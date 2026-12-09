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

/// <summary>
/// Direct DXGI 1.6 COM P/Invoke inspector for GPU VRAM, per-display HDR peak luminance
/// (<c>IDXGIOutput6</c>), VRAM launch presets, and target-monitor window placement.
/// </summary>
public static class HardwareAdvisor
{
    private const uint DxgiAdapterFlagSoftware = 2;
    private const int DxgiColorSpaceRgbFullG2084 = 12;
    private const uint SwpNosize = 0x0001;
    private const uint SwpNozorder = 0x0004;
    private const uint SwpNoactivate = 0x0010;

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

    public static bool MoveProcessWindowToDisplay(int pid, DxgiDisplayInfo display)
    {
        if (pid <= 0)
            return false;

        bool moved = false;
        EnumWindows((hWnd, _) =>
        {
            GetWindowThreadProcessId(hWnd, out uint winPid);
            if (winPid != (uint)pid || !IsWindowVisible(hWnd))
                return true;

            if (SetWindowPos(hWnd, IntPtr.Zero, display.Left + 40, display.Top + 40, 0, 0, SwpNosize | SwpNozorder | SwpNoactivate))
                moved = true;
            return !moved;
        }, IntPtr.Zero);
        return moved;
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
