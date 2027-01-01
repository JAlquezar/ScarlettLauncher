using System.ComponentModel;
using System.Diagnostics;
using System.IO;
using System.Net.Http;
using System.Runtime.InteropServices;
using System.Security.Cryptography;
using System.Security.Cryptography.X509Certificates;

namespace ScarlettLauncher.Services;

/// <summary>
/// Puts WebView2 in Windows with the small installer of Microsoft. Without it the game works, but the pages of the servers are not
/// seen. It is installed for this user, so it does not ask for an administrator, and it does not need winget, which many Windows 10
/// do not have.
/// </summary>
public static class WebView2Installer
{
    private const string Address = "https://go.microsoft.com/fwlink/p/?LinkId=2124703";
    private const int MaxBytes = 32 * 1024 * 1024;

    private static readonly HttpClient Http = new() { Timeout = TimeSpan.FromMinutes(2), MaxResponseContentBufferSize = MaxBytes };

    public static async Task InstallAsync(CancellationToken ct)
    {
        string folder = Directory.CreateTempSubdirectory("scarlett-webview2-").FullName;
        string path = Path.Combine(folder, "MicrosoftEdgeWebview2Setup.exe");
        try
        {
            await File.WriteAllBytesAsync(path, await Http.GetByteArrayAsync(Address, ct), ct);

            // Held open, so that the file that runs is the one that was checked.
            using var held = new FileStream(path, FileMode.Open, FileAccess.Read, FileShare.Read);
            if (!IsFromMicrosoft(path))
                throw new InvalidDataException(I18n.T("str.preflight.webview2_not_signed"));

            using Process setup = Process.Start(new ProcessStartInfo(path, "/silent /install") { UseShellExecute = false })
                ?? throw new InvalidOperationException(I18n.T("str.preflight.webview2_failed"));
            await setup.WaitForExitAsync(ct);
            if (setup.ExitCode != 0 && SystemReadinessService.WebView2Version() is null)
                throw new InvalidOperationException($"{I18n.T("str.preflight.webview2_failed")} (0x{setup.ExitCode:X8})");
        }
        finally
        {
            TryDelete(folder);
        }
    }

    /// <summary>Windows accepts the signature of the file, and whoever signed it is Microsoft.</summary>
    public static bool IsFromMicrosoft(string path)
    {
        if (!HasValidSignature(path)) return false;
        try
        {
            using var signer = new X509Certificate2(X509Certificate.CreateFromSignedFile(path));
            return signer.Subject.Split(',', StringSplitOptions.TrimEntries).Contains("O=Microsoft Corporation");
        }
        catch (CryptographicException)
        {
            return false;
        }
    }

    private static bool HasValidSignature(string path)
    {
        var action = new Guid("00AAC56B-CD44-11d0-8CC2-00C04FC295EE"); // WINTRUST_ACTION_GENERIC_VERIFY_V2
        IntPtr name = Marshal.StringToCoTaskMemUni(path), file = Marshal.AllocCoTaskMem(Marshal.SizeOf<TrustFile>());
        try
        {
            Marshal.StructureToPtr(new TrustFile { Size = (uint)Marshal.SizeOf<TrustFile>(), Path = name }, file, false);
            var data = new TrustData
            {
                Size = (uint)Marshal.SizeOf<TrustData>(),
                Interface = 2, // no windows
                Choice = 1, // a file
                File = file,
            };
            return WinVerifyTrust(new IntPtr(-1), ref action, ref data) == 0;
        }
        finally
        {
            Marshal.FreeCoTaskMem(file);
            Marshal.FreeCoTaskMem(name);
        }
    }

    private static void TryDelete(string folder)
    {
        try
        {
            Directory.Delete(folder, recursive: true);
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or Win32Exception)
        {
            // The installer can still be letting go of its own file: it stays in the temporary folder of Windows.
        }
    }

    [StructLayout(LayoutKind.Sequential)]
    private struct TrustFile
    {
        public uint Size;
        public IntPtr Path, Handle, KnownSubject;
    }

    [StructLayout(LayoutKind.Sequential)]
    private struct TrustData
    {
        public uint Size;
        public IntPtr PolicyData, SipData;
        public uint Interface, Revocation, Choice;
        public IntPtr File;
        public uint StateAction;
        public IntPtr State, Url;
        public uint Flags, Context;
        public IntPtr SignatureSettings;
    }

    [DllImport("wintrust.dll", ExactSpelling = true)]
    private static extern int WinVerifyTrust(IntPtr window, ref Guid action, ref TrustData data);
}
