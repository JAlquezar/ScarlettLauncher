namespace ScarlettLauncher.Services.Security;

/// <summary>
/// Clean-room constant-time GF(2^255 - 19) field arithmetic (16 limbs of 16 bits).
/// Zero third-party dependencies.
/// </summary>
public static class ScarlettField25519
{
    internal static readonly long[] FeZero = new long[16];
    internal static readonly long[] CurveD =
    [
        0x78a3, 0x1359, 0x4dca, 0x75eb, 0xd8ab, 0x4141, 0x0a4d, 0x0070,
        0xe898, 0x7779, 0x4079, 0x8cc7, 0xfe73, 0x2b6f, 0x6cee, 0x5203
    ];
    internal static readonly long[] CurveD2 =
    [
        0xf159, 0x26b2, 0x9b94, 0xebd6, 0xb156, 0x8283, 0x149a, 0x00e0,
        0xd130, 0xeef3, 0x80f2, 0x198e, 0xfce7, 0x56df, 0xd9dc, 0x2406
    ];
    internal static readonly long[] SqrtM1 =
    [
        0xa0b0, 0x4a0e, 0x1b27, 0xc4ee, 0xe478, 0xad2f, 0x1806, 0x2f43,
        0xd7a7, 0x3dfb, 0x0099, 0x2b4d, 0xdf0b, 0x4fc1, 0x2480, 0x2b83
    ];

    public static void Unpack(long[] o, ReadOnlySpan<byte> n)
    {
        for (int i = 0; i < 16; i++)
            o[i] = n[2 * i] + ((long)n[2 * i + 1] << 8);
        o[15] &= 0x7fff;
    }

    public static void Carry(long[] o)
    {
        for (int i = 0; i < 16; i++)
        {
            o[i] += 1L << 16;
            long c = o[i] >> 16;
            o[(i + 1) * ((i < 15) ? 1 : 0)] += c - 1 + 37 * (c - 1) * (i == 15 ? 1 : 0);
            o[i] -= c << 16;
        }
    }

    public static void Pack(Span<byte> o, long[] n)
    {
        long[] t = new long[16];
        long[] m = new long[16];
        Array.Copy(n, t, 16);
        Carry(t); Carry(t); Carry(t);
        for (int j = 0; j < 2; j++)
        {
            m[0] = t[0] - 0xffed;
            for (int i = 1; i < 15; i++)
            {
                m[i] = t[i] - 0xffff - ((m[i - 1] >> 16) & 1);
                m[i - 1] &= 0xffff;
            }
            m[15] = t[15] - 0x7fff - ((m[14] >> 16) & 1);
            long b = (m[15] >> 16) & 1;
            m[14] &= 0xffff;
            CSwap(t, m, (int)(1 - b));
        }
        for (int i = 0; i < 16; i++)
        {
            o[2 * i] = (byte)(t[i] & 0xff);
            o[2 * i + 1] = (byte)(t[i] >> 8);
        }
    }

    public static void CSwap(long[] p, long[] q, int bit)
    {
        long c = ~(long)(bit - 1);
        for (int i = 0; i < 16; i++)
        {
            long t = c & (p[i] ^ q[i]);
            p[i] ^= t;
            q[i] ^= t;
        }
    }

    public static void Add(long[] o, long[] a, long[] b)
    {
        for (int i = 0; i < 16; i++) o[i] = a[i] + b[i];
    }

    public static void Sub(long[] o, long[] a, long[] b)
    {
        for (int i = 0; i < 16; i++) o[i] = a[i] - b[i];
    }

    public static void Mul(long[] o, long[] a, long[] b)
    {
        long[] t = new long[31];
        for (int i = 0; i < 16; i++)
            for (int j = 0; j < 16; j++)
                t[i + j] += a[i] * b[j];
        for (int i = 0; i < 15; i++)
            t[i] += 38 * t[i + 16];
        for (int i = 0; i < 16; i++) o[i] = t[i];
        Carry(o); Carry(o);
    }

    public static void Sqr(long[] o, long[] a) => Mul(o, a, a);

    public static void Inv(long[] o, long[] i)
    {
        long[] c = new long[16];
        Array.Copy(i, c, 16);
        for (int a = 253; a >= 0; a--)
        {
            Sqr(c, c);
            if (a != 2 && a != 4) Mul(c, c, i);
        }
        Array.Copy(c, o, 16);
    }

    public static void Pow22523(long[] o, long[] i)
    {
        long[] c = new long[16];
        Array.Copy(i, c, 16);
        for (int a = 250; a >= 0; a--)
        {
            Sqr(c, c);
            if (a != 1) Mul(c, c, i);
        }
        Array.Copy(c, o, 16);
    }

    public static void Copy(long[] dst, long[] src) => Array.Copy(src, dst, 16);

    public static int Neq(long[] a, long[] b)
    {
        Span<byte> pa = stackalloc byte[32];
        Span<byte> pb = stackalloc byte[32];
        Pack(pa, a); Pack(pb, b);
        int diff = 0;
        for (int i = 0; i < 32; i++) diff |= pa[i] ^ pb[i];
        return (1 & ((diff - 1) >> 8)) ^ 1;
    }

    public static int Parity(long[] a)
    {
        Span<byte> d = stackalloc byte[32];
        Pack(d, a);
        return d[0] & 1;
    }
}
