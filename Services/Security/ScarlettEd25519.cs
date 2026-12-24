using System.IO;
using System.Numerics;
using System.Security.Cryptography;
using System.Text;

namespace ScarlettLauncher.Services.Security;

/// <summary>
/// Clean-room RFC 8032 Ed25519 digital signature primitive for update verification and identity keys.
/// Zero external NuGet dependencies.
/// </summary>
public static class ScarlettEd25519
{
    private static readonly long[] BaseX =
    [
        0xd51a, 0x8f25, 0x2d60, 0xc956, 0xa7b2, 0x9525, 0xc760, 0x692c,
        0xdc5c, 0xfdd6, 0xe231, 0xc0a4, 0x53fe, 0xcd6e, 0x36d3, 0x2169
    ];

    private static readonly long[] BaseY =
    [
        0x6658, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666,
        0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666
    ];

    private static readonly BigInteger OrderL =
        (BigInteger.One << 252) + BigInteger.Parse("27742317777372353535851937790883648493");

    private sealed class ExtPoint
    {
        public readonly long[] X = new long[16];
        public readonly long[] Y = new long[16];
        public readonly long[] Z = new long[16];
        public readonly long[] T = new long[16];
    }

    private static ExtPoint NeutralPoint()
    {
        var p = new ExtPoint();
        p.Y[0] = 1; p.Z[0] = 1;
        return p;
    }

    private static ExtPoint BasePoint()
    {
        var p = new ExtPoint();
        ScarlettField25519.Copy(p.X, BaseX);
        ScarlettField25519.Copy(p.Y, BaseY);
        p.Z[0] = 1;
        ScarlettField25519.Mul(p.T, p.X, p.Y);
        return p;
    }

    private static void AddPoints(ExtPoint p, ExtPoint q)
    {
        long[] a = new long[16], b = new long[16], c = new long[16], d = new long[16];
        long[] e = new long[16], f = new long[16], g = new long[16], h = new long[16], t = new long[16];

        ScarlettField25519.Sub(a, p.Y, p.X);
        ScarlettField25519.Sub(t, q.Y, q.X);
        ScarlettField25519.Mul(a, a, t);

        ScarlettField25519.Add(b, p.X, p.Y);
        ScarlettField25519.Add(t, q.X, q.Y);
        ScarlettField25519.Mul(b, b, t);

        ScarlettField25519.Mul(c, p.T, q.T);
        ScarlettField25519.Mul(c, c, ScarlettField25519.CurveD2);

        ScarlettField25519.Mul(d, p.Z, q.Z);
        ScarlettField25519.Add(d, d, d);

        ScarlettField25519.Sub(e, b, a);
        ScarlettField25519.Sub(f, d, c);
        ScarlettField25519.Add(g, d, c);
        ScarlettField25519.Add(h, b, a);

        ScarlettField25519.Mul(p.X, e, f);
        ScarlettField25519.Mul(p.Y, g, h);
        ScarlettField25519.Mul(p.T, e, h);
        ScarlettField25519.Mul(p.Z, f, g);
    }

    private static void CSwapPoints(ExtPoint p, ExtPoint q, int bit)
    {
        ScarlettField25519.CSwap(p.X, q.X, bit);
        ScarlettField25519.CSwap(p.Y, q.Y, bit);
        ScarlettField25519.CSwap(p.Z, q.Z, bit);
        ScarlettField25519.CSwap(p.T, q.T, bit);
    }

    private static ExtPoint ScalarMult(ExtPoint q, ReadOnlySpan<byte> scalar32)
    {
        ExtPoint p = NeutralPoint();
        var n = new ExtPoint();
        ScarlettField25519.Copy(n.X, q.X);
        ScarlettField25519.Copy(n.Y, q.Y);
        ScarlettField25519.Copy(n.Z, q.Z);
        ScarlettField25519.Copy(n.T, q.T);

        for (int i = 255; i >= 0; i--)
        {
            int b = (scalar32[i >> 3] >> (i & 7)) & 1;
            CSwapPoints(p, n, b);
            AddPoints(n, p);
            AddPoints(p, p);
            CSwapPoints(p, n, b);
        }
        return p;
    }

    private static byte[] EncodePoint(ExtPoint p)
    {
        long[] zi = new long[16], tx = new long[16], ty = new long[16];
        ScarlettField25519.Inv(zi, p.Z);
        ScarlettField25519.Mul(tx, p.X, zi);
        ScarlettField25519.Mul(ty, p.Y, zi);
        byte[] r = new byte[32];
        ScarlettField25519.Pack(r, ty);
        r[31] ^= (byte)(ScarlettField25519.Parity(tx) << 7);
        return r;
    }

    private static bool TryDecodePoint(ReadOnlySpan<byte> enc32, out ExtPoint point)
    {
        point = NeutralPoint();
        if (enc32.Length != 32) return false;

        long[] t = new long[16], chk = new long[16], num = new long[16], den = new long[16];
        long[] den2 = new long[16], den4 = new long[16], den6 = new long[16];

        point.Z[0] = 1;
        ScarlettField25519.Unpack(point.Y, enc32);
        ScarlettField25519.Sqr(num, point.Y);
        ScarlettField25519.Mul(den, num, ScarlettField25519.CurveD);
        ScarlettField25519.Sub(num, num, point.Z);
        ScarlettField25519.Add(den, point.Z, den);

        ScarlettField25519.Sqr(den2, den);
        ScarlettField25519.Sqr(den4, den2);
        ScarlettField25519.Mul(den6, den4, den2);
        ScarlettField25519.Mul(t, den6, num);
        ScarlettField25519.Mul(t, t, den);

        ScarlettField25519.Pow22523(t, t);
        ScarlettField25519.Mul(t, t, num);
        ScarlettField25519.Mul(t, t, den);
        ScarlettField25519.Mul(t, t, den);
        ScarlettField25519.Mul(point.X, t, den);

        ScarlettField25519.Sqr(chk, point.X);
        ScarlettField25519.Mul(chk, chk, den);
        if (ScarlettField25519.Neq(chk, num) != 0)
            ScarlettField25519.Mul(point.X, point.X, ScarlettField25519.SqrtM1);

        ScarlettField25519.Sqr(chk, point.X);
        ScarlettField25519.Mul(chk, chk, den);
        if (ScarlettField25519.Neq(chk, num) != 0) return false;

        int wantSign = (enc32[31] >> 7) & 1;
        if (ScarlettField25519.Parity(point.X) == (1 - wantSign))
            ScarlettField25519.Sub(point.X, ScarlettField25519.FeZero, point.X);

        ScarlettField25519.Mul(point.T, point.X, point.Y);
        return true;
    }

    private static byte[] ReduceScalarModL(ReadOnlySpan<byte> leBytes)
    {
        BigInteger v = new(leBytes, isUnsigned: true, isBigEndian: false);
        v %= OrderL;
        byte[] raw = v.ToByteArray(isUnsigned: true, isBigEndian: false);
        byte[] out32 = new byte[32];
        Array.Copy(raw, 0, out32, 0, Math.Min(32, raw.Length));
        return out32;
    }

    private static void ExpandSeed(ReadOnlySpan<byte> seed32, out byte[] clampedScalar, out byte[] prefix32)
    {
        if (seed32.Length != 32) throw new ArgumentException("Ed25519 seed must be 32 bytes.", nameof(seed32));
        byte[] d = SHA512.HashData(seed32);
        d[0] &= 248; d[31] &= 127; d[31] |= 64;
        clampedScalar = d[..32];
        prefix32 = d[32..64];
    }

    public static byte[] PublicKeyFromSeed(ReadOnlySpan<byte> seed32)
    {
        ExpandSeed(seed32, out byte[] a, out _);
        return EncodePoint(ScalarMult(BasePoint(), a));
    }

    public static (byte[] Seed, byte[] PublicKey) GenerateKeyPair()
    {
        byte[] seed = RandomNumberGenerator.GetBytes(32);
        return (seed, PublicKeyFromSeed(seed));
    }

    public static byte[] Sign(ReadOnlySpan<byte> seed32, ReadOnlySpan<byte> message)
    {
        ExpandSeed(seed32, out byte[] aBytes, out byte[] prefix);
        byte[] pub = EncodePoint(ScalarMult(BasePoint(), aBytes));

        byte[] rBuf = new byte[32 + message.Length];
        prefix.CopyTo(rBuf, 0);
        message.CopyTo(rBuf.AsSpan(32));
        byte[] rScalar = ReduceScalarModL(SHA512.HashData(rBuf));
        byte[] rEnc = EncodePoint(ScalarMult(BasePoint(), rScalar));

        byte[] hBuf = new byte[64 + message.Length];
        rEnc.CopyTo(hBuf, 0);
        pub.CopyTo(hBuf, 32);
        message.CopyTo(hBuf.AsSpan(64));
        byte[] kScalar = ReduceScalarModL(SHA512.HashData(hBuf));

        BigInteger rInt = new(rScalar, isUnsigned: true, isBigEndian: false);
        BigInteger kInt = new(kScalar, isUnsigned: true, isBigEndian: false);
        BigInteger aInt = new(aBytes, isUnsigned: true, isBigEndian: false);
        BigInteger sInt = (rInt + kInt * aInt) % OrderL;

        byte[] sRaw = sInt.ToByteArray(isUnsigned: true, isBigEndian: false);
        byte[] sig = new byte[64];
        rEnc.CopyTo(sig, 0);
        Array.Copy(sRaw, 0, sig, 32, Math.Min(32, sRaw.Length));
        return sig;
    }

    public static bool Verify(ReadOnlySpan<byte> publicKey32, ReadOnlySpan<byte> message, ReadOnlySpan<byte> signature64)
    {
        if (publicKey32.Length != 32 || signature64.Length != 64) return false;
        BigInteger sInt = new(signature64[32..64], isUnsigned: true, isBigEndian: false);
        if (sInt >= OrderL) return false;
        if (!TryDecodePoint(publicKey32, out ExtPoint aPoint)) return false;

        byte[] hBuf = new byte[64 + message.Length];
        signature64[..32].CopyTo(hBuf.AsSpan(0));
        publicKey32.CopyTo(hBuf.AsSpan(32));
        message.CopyTo(hBuf.AsSpan(64));
        byte[] kScalar = ReduceScalarModL(SHA512.HashData(hBuf));

        ScarlettField25519.Sub(aPoint.X, ScarlettField25519.FeZero, aPoint.X);
        ScarlettField25519.Sub(aPoint.T, ScarlettField25519.FeZero, aPoint.T);

        ExtPoint lhs = ScalarMult(BasePoint(), signature64[32..64]);
        ExtPoint rhs = ScalarMult(aPoint, kScalar);
        AddPoints(lhs, rhs);
        return CryptographicOperations.FixedTimeEquals(EncodePoint(lhs), signature64[..32]);
    }

    /// <summary>The restoring of a backup used to write a document instead of the key itself.</summary>
    private static byte[]? SeedOfRestoredFile(string text)
    {
        if (!text.StartsWith('{')) return null;
        try
        {
            using var doc = System.Text.Json.JsonDocument.Parse(text);
            return doc.RootElement.TryGetProperty("SeedBase64", out var value) && value.GetString() is { } seed
                && Convert.FromBase64String(seed) is { Length: 32 } bytes ? bytes : null;
        }
        catch (Exception ex) when (ex is System.Text.Json.JsonException or FormatException or InvalidOperationException)
        {
            return null;
        }
    }

    public static (byte[] Seed, byte[] PublicKey) LoadOrCreateIdentity(string keyFilePath)
    {
        if (File.Exists(keyFilePath))
        {
            byte[] raw = File.ReadAllBytes(keyFilePath);
            if (raw.Length == 32) return (raw, PublicKeyFromSeed(raw));
            string txt = Encoding.UTF8.GetString(raw).Trim();
            if (txt.Length == 64)
            {
                byte[] seed = Convert.FromHexString(txt);
                return (seed, PublicKeyFromSeed(seed));
            }
            if (SeedOfRestoredFile(txt) is { } restored) return (restored, PublicKeyFromSeed(restored));
            // Not understood is not a reason to lose it: it may be the only copy of who this player is.
            File.Copy(keyFilePath, $"{keyFilePath}.unknown-{DateTime.UtcNow:yyyyMMddHHmmss}", overwrite: true);
        }
        string? dir = Path.GetDirectoryName(keyFilePath);
        if (!string.IsNullOrEmpty(dir)) Directory.CreateDirectory(dir);
        byte[] created = RandomNumberGenerator.GetBytes(32);
        string tmp = keyFilePath + ".tmp";
        File.WriteAllBytes(tmp, created);
        File.Move(tmp, keyFilePath, overwrite: true);
        return (created, PublicKeyFromSeed(created));
    }
}
