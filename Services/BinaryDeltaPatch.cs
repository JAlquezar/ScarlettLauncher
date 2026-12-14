using System.Buffers.Binary;
using System.IO;
using System.Security.Cryptography;

namespace ScarlettLauncher.Services;

/// <summary>
/// Clean-room binary delta patch generator and SHA-256 verified applier (SCARLETT_DELTA_V1).
/// Format: "SLDLTA01"[8] | baseSha256[32] | targetSha256[32] | targetLen(u32LE) | ops... (0x01 COPY, 0x02 INSERT, 0x00 EOF).
/// </summary>
public static class BinaryDeltaPatch
{
    public static readonly byte[] Magic = "SLDLTA01"u8.ToArray();
    private const int BlockSize = 64;
    private const byte OpEnd = 0x00;
    private const byte OpCopy = 0x01;
    private const byte OpInsert = 0x02;

    public static byte[] CreateDelta(ReadOnlySpan<byte> baseData, ReadOnlySpan<byte> targetData)
    {
        byte[] baseSha = SHA256.HashData(baseData);
        byte[] targetSha = SHA256.HashData(targetData);

        var index = new Dictionary<ulong, int>();
        for (int off = 0; off + BlockSize <= baseData.Length; off += BlockSize)
            index.TryAdd(HashBlock64(baseData.Slice(off, BlockSize)), off);

        using var ms = new MemoryStream();
        ms.Write(Magic);
        ms.Write(baseSha);
        ms.Write(targetSha);
        Span<byte> u32 = stackalloc byte[4];
        BinaryPrimitives.WriteUInt32LittleEndian(u32, (uint)targetData.Length);
        ms.Write(u32);

        int tPos = 0;
        var literalBuf = new MemoryStream();
        while (tPos < targetData.Length)
        {
            if (tPos + BlockSize <= targetData.Length &&
                index.TryGetValue(HashBlock64(targetData.Slice(tPos, BlockSize)), out int bOff) &&
                targetData.Slice(tPos, BlockSize).SequenceEqual(baseData.Slice(bOff, BlockSize)))
            {
                FlushLiteral(ms, literalBuf);
                int matchLen = BlockSize;
                while (tPos + matchLen < targetData.Length &&
                       bOff + matchLen < baseData.Length &&
                       targetData[tPos + matchLen] == baseData[bOff + matchLen])
                {
                    matchLen++;
                }
                ms.WriteByte(OpCopy);
                BinaryPrimitives.WriteUInt32LittleEndian(u32, (uint)bOff);
                ms.Write(u32);
                BinaryPrimitives.WriteUInt32LittleEndian(u32, (uint)matchLen);
                ms.Write(u32);
                tPos += matchLen;
            }
            else
            {
                literalBuf.WriteByte(targetData[tPos++]);
            }
        }

        FlushLiteral(ms, literalBuf);
        ms.WriteByte(OpEnd);
        return ms.ToArray();
    }

    public static bool ApplyDeltaVerified(
        ReadOnlySpan<byte> baseData,
        ReadOnlySpan<byte> deltaData,
        out byte[] targetData,
        out string error)
    {
        targetData = Array.Empty<byte>();
        error = "";

        const int headerSize = 8 + 32 + 32 + 4;
        if (deltaData.Length < headerSize + 1 || !deltaData[..8].SequenceEqual(Magic))
        {
            error = "Invalid delta magic header.";
            return false;
        }

        ReadOnlySpan<byte> expectedBaseSha = deltaData.Slice(8, 32);
        ReadOnlySpan<byte> expectedTargetSha = deltaData.Slice(40, 32);
        uint targetLen = BinaryPrimitives.ReadUInt32LittleEndian(deltaData.Slice(72, 4));

        if (!CryptographicOperations.FixedTimeEquals(SHA256.HashData(baseData), expectedBaseSha))
        {
            error = "Base file SHA-256 does not match delta prerequisite.";
            return false;
        }

        if (targetLen > 512U * 1024U * 1024U)
        {
            error = "Target size exceeds safety limit.";
            return false;
        }

        byte[] output = new byte[targetLen];
        int outPos = 0;
        int dPos = headerSize;
        bool sawEnd = false;

        while (dPos < deltaData.Length)
        {
            byte op = deltaData[dPos++];
            if (op == OpEnd) { sawEnd = true; break; }

            if (op == OpCopy)
            {
                if (dPos + 8 > deltaData.Length) { error = "Truncated COPY instruction."; return false; }
                uint bOff = BinaryPrimitives.ReadUInt32LittleEndian(deltaData.Slice(dPos, 4));
                uint len = BinaryPrimitives.ReadUInt32LittleEndian(deltaData.Slice(dPos + 4, 4));
                dPos += 8;
                if ((ulong)bOff + len > (ulong)baseData.Length || (ulong)outPos + len > targetLen)
                {
                    error = "COPY out of bounds.";
                    return false;
                }
                baseData.Slice((int)bOff, (int)len).CopyTo(output.AsSpan(outPos));
                outPos += (int)len;
            }
            else if (op == OpInsert)
            {
                if (dPos + 4 > deltaData.Length) { error = "Truncated INSERT header."; return false; }
                uint len = BinaryPrimitives.ReadUInt32LittleEndian(deltaData.Slice(dPos, 4));
                dPos += 4;
                if ((ulong)dPos + len > (ulong)deltaData.Length || (ulong)outPos + len > targetLen)
                {
                    error = "INSERT out of bounds.";
                    return false;
                }
                deltaData.Slice(dPos, (int)len).CopyTo(output.AsSpan(outPos));
                dPos += (int)len;
                outPos += (int)len;
            }
            else
            {
                error = $"Unknown delta opcode 0x{op:X2}.";
                return false;
            }
        }

        if (!sawEnd || outPos != (int)targetLen)
        {
            error = "Incomplete delta stream or target length mismatch.";
            return false;
        }

        if (!CryptographicOperations.FixedTimeEquals(SHA256.HashData(output), expectedTargetSha))
        {
            error = "Reconstructed target failed SHA-256 verification.";
            return false;
        }

        targetData = output;
        return true;
    }

    private static void FlushLiteral(MemoryStream dst, MemoryStream literalBuf)
    {
        if (literalBuf.Length == 0) return;
        dst.WriteByte(OpInsert);
        Span<byte> u32 = stackalloc byte[4];
        BinaryPrimitives.WriteUInt32LittleEndian(u32, (uint)literalBuf.Length);
        dst.Write(u32);
        byte[] buf = literalBuf.ToArray();
        dst.Write(buf, 0, buf.Length);
        literalBuf.SetLength(0);
    }

    private static ulong HashBlock64(ReadOnlySpan<byte> block)
    {
        ulong h = 14695981039346656037UL;
        foreach (byte b in block) { h ^= b; h *= 1099511628211UL; }
        return h;
    }
}
