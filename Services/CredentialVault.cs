using System.Runtime.InteropServices;
using System.Text;

namespace ScarlettLauncher.Services;

/// <summary>
/// Encrypts and decrypts user server passwords locally using Windows DPAPI
/// (<c>crypt32.dll</c> current-user scope) without external dependencies.
/// </summary>
public static class CredentialVault
{
    [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)]
    private struct DataBlob
    {
        public int cbData;
        public IntPtr pbData;
    }

    [DllImport("crypt32.dll", SetLastError = true, CharSet = CharSet.Unicode)]
    private static extern bool CryptProtectData(
        ref DataBlob pDataIn,
        string? szDataDescr,
        IntPtr pOptionalEntropy,
        IntPtr pvReserved,
        IntPtr pPromptStruct,
        int dwFlags,
        ref DataBlob pDataOut);

    [DllImport("crypt32.dll", SetLastError = true, CharSet = CharSet.Unicode)]
    private static extern bool CryptUnprotectData(
        ref DataBlob pDataIn,
        IntPtr ppszDataDescr,
        IntPtr pOptionalEntropy,
        IntPtr pvReserved,
        IntPtr pPromptStruct,
        int dwFlags,
        ref DataBlob pDataOut);

    [DllImport("kernel32.dll")]
    private static extern IntPtr LocalFree(IntPtr hMem);

    public static string Protect(string? plainText)
    {
        if (string.IsNullOrEmpty(plainText))
            return string.Empty;

        byte[] raw = Encoding.UTF8.GetBytes(plainText);
        var inBlob = new DataBlob { cbData = raw.Length, pbData = Marshal.AllocHGlobal(raw.Length) };
        var outBlob = new DataBlob();
        try
        {
            Marshal.Copy(raw, 0, inBlob.pbData, raw.Length);
            if (!CryptProtectData(ref inBlob, "ScarlettServerPass", IntPtr.Zero, IntPtr.Zero, IntPtr.Zero, 0, ref outBlob))
                return string.Empty;

            byte[] encrypted = new byte[outBlob.cbData];
            Marshal.Copy(outBlob.pbData, encrypted, 0, outBlob.cbData);
            return Convert.ToBase64String(encrypted);
        }
        finally
        {
            if (inBlob.pbData != IntPtr.Zero) Marshal.FreeHGlobal(inBlob.pbData);
            if (outBlob.pbData != IntPtr.Zero) LocalFree(outBlob.pbData);
        }
    }

    public static string Unprotect(string? cipherBase64)
    {
        if (string.IsNullOrWhiteSpace(cipherBase64))
            return string.Empty;

        byte[] raw;
        try { raw = Convert.FromBase64String(cipherBase64); }
        catch { return string.Empty; }

        var inBlob = new DataBlob { cbData = raw.Length, pbData = Marshal.AllocHGlobal(raw.Length) };
        var outBlob = new DataBlob();
        try
        {
            Marshal.Copy(raw, 0, inBlob.pbData, raw.Length);
            if (!CryptUnprotectData(ref inBlob, IntPtr.Zero, IntPtr.Zero, IntPtr.Zero, IntPtr.Zero, 0, ref outBlob))
                return string.Empty;

            byte[] plain = new byte[outBlob.cbData];
            Marshal.Copy(outBlob.pbData, plain, 0, outBlob.cbData);
            return Encoding.UTF8.GetString(plain);
        }
        catch
        {
            return string.Empty;
        }
        finally
        {
            if (inBlob.pbData != IntPtr.Zero) Marshal.FreeHGlobal(inBlob.pbData);
            if (outBlob.pbData != IntPtr.Zero) LocalFree(outBlob.pbData);
        }
    }
}
