// The LZ codec of the PS2 disc files of FFX / FFX-2 (entries with bit 22 of cdrom.mdg): sa_decode / sa_meth00dec..02dec.
// Stream: u8 method (0 stored, 1, 2), u32 decoded size (unaligned), codes from +5:
//   0 end; 1..0x7d c literals; 0x7e n b = n + 4 bytes b; 0x7f n:u16 b = n bytes b;
//   0x80.. x back reference: method 1 length (c >> 3 & 15) + 3, distance ((c & 7) << 8 | x) + 1;
//                            method 2 length (c >> 4 & 7) + 3, distance ((c & 15) << 8 | x) + 1.
// Bytes before the output start read as 0. Format: ffx-rust docs/formats/main.md "Round 15" and crates/ffx-sg/src/decode.rs
// (github.com/yutamago/ffx-rust, Apache-2.0); the encoder is ours (greedy hash chains), verified by decoding.
namespace FFXToolkit.Core.Ps2;

public static class Ps2Lz
{
    /// <summary>Decoded size from the stream header (-1 = not a stream).</summary>
    public static long DecodedSize(ReadOnlySpan<byte> s) => s.Length >= 5 && s[0] <= 2 ? BitConverter.ToUInt32(s.Slice(1, 4)) : -1;

    /// <summary>Decodes a stream; used = bytes of the stream up to and including its end code.</summary>
    public static byte[] Decode(ReadOnlySpan<byte> s, out int used, long expect = -1)
    {
        try { return Run(s, out used, expect); }
        catch (Exception e) when (e is ArgumentOutOfRangeException or IndexOutOfRangeException) { throw new InvalidDataException("stream runs past its data"); }
    }

    static byte[] Run(ReadOnlySpan<byte> s, out int used, long expect)
    {
        if (s.Length < 5 || s[0] > 2) throw new InvalidDataException("not a compressed PS2 stream");
        int method = s[0]; uint size = BitConverter.ToUInt32(s.Slice(1, 4));
        long cap = expect >= 0 ? expect : size; if (cap > 0x40000000) throw new InvalidDataException("decoded size out of range");
        if (method == 0) { if (5 + size > s.Length) throw new InvalidDataException("stored stream cut"); used = 5 + (int)size; return s.Slice(5, (int)size).ToArray(); }
        var o = new byte[Math.Min(Math.Max(cap, size), 64L << 20)]; int p = 5, n = 0;
        while (true)
        {
            if (p >= s.Length) throw new InvalidDataException("stream without end code");
            int c = s[p++];
            if (c == 0) break;
            if (c <= 0x7d) { Need(ref o, n, c); s.Slice(p, c).CopyTo(o.AsSpan(n)); p += c; n += c; }
            else if (c == 0x7e) { int k = s[p] + 4; byte b = s[p + 1]; p += 2; Need(ref o, n, k); o.AsSpan(n, k).Fill(b); n += k; }
            else if (c == 0x7f) { int k = s[p] | s[p + 1] << 8; byte b = s[p + 2]; p += 3; if (k == 0) throw new InvalidDataException("run of 2^32"); Need(ref o, n, k); o.AsSpan(n, k).Fill(b); n += k; }
            else
            {
                int x = s[p++], len, dist;
                if (method == 1) { len = (c >> 3 & 15) + 3; dist = ((c & 7) << 8 | x) + 1; } else { len = (c >> 4 & 7) + 3; dist = ((c & 15) << 8 | x) + 1; }
                Need(ref o, n, len);
                if (dist >= len && n >= dist) { o.AsSpan(n - dist, len).CopyTo(o.AsSpan(n)); n += len; }   // source before the target: one copy (same bytes)
                else for (int k = 0; k < len; k++, n++) o[n] = n - dist < 0 ? (byte)0 : o[n - dist];
            }
        }
        used = p;
        if (n != o.Length) Array.Resize(ref o, n);   // shorter or longer than the header says: what the codes give
        return o;
    }

    /// <summary>The first count decoded bytes of a stream (fewer when the stream ends or its given bytes run out first): content checks
    /// without decoding whole files. Same codes as Decode; null when s is no stream.</summary>
    public static byte[] DecodePrefix(ReadOnlySpan<byte> s, int count)
    {
        if (s.Length < 5 || s[0] > 2 || count <= 0) return null;
        int method = s[0];
        if (method == 0) return s.Slice(5, Math.Min(count, s.Length - 5)).ToArray();
        var o = new byte[count]; int p = 5, n = 0;
        while (n < count && p < s.Length)
        {
            int c = s[p++];
            if (c == 0) break;
            if (c <= 0x7d) { int k = Math.Min(c, Math.Min(count - n, s.Length - p)); s.Slice(p, k).CopyTo(o.AsSpan(n)); n += k; if (k < c) break; p += c; }
            else if (c <= 0x7f)
            {
                int need = c == 0x7e ? 2 : 3; if (p + need > s.Length) break;
                int k = c == 0x7e ? s[p] + 4 : s[p] | s[p + 1] << 8; byte b = s[p + need - 1]; p += need;
                k = Math.Min(k, count - n); o.AsSpan(n, k).Fill(b); n += k;
            }
            else
            {
                if (p >= s.Length) break;
                int x = s[p++], len, dist;
                if (method == 1) { len = (c >> 3 & 15) + 3; dist = ((c & 7) << 8 | x) + 1; } else { len = (c >> 4 & 7) + 3; dist = ((c & 15) << 8 | x) + 1; }
                for (int k = 0; k < len && n < count; k++, n++) o[n] = n - dist < 0 ? (byte)0 : o[n - dist];
            }
        }
        return n == count ? o : o[..n];
    }

    // the game's decoder writes as long as the codes say (header size only allocates): grow
    static void Need(ref byte[] o, int n, int k) { if (n + k > o.Length) { if (n + k > 0x40000000) throw new InvalidDataException("stream too long"); Array.Resize(ref o, Math.Max(n + k, o.Length * 2)); } }

    /// <summary>Encodes with method 1 and 2 and returns the shorter stream (method 0 if neither is shorter than stored).</summary>
    public static byte[] Encode(ReadOnlySpan<byte> d)
    {
        byte[] a = Encode(d, 1), b = Encode(d, 2); var best = a.Length <= b.Length ? a : b;
        if (best.Length > d.Length + 5) { best = new byte[d.Length + 5]; best[0] = 0; BitConverter.TryWriteBytes(best.AsSpan(1), (uint)d.Length); d.CopyTo(best.AsSpan(5)); }
        return best;
    }

    /// <summary>Greedy encoder for method 1 (lengths 3..18, distances 1..2048) or 2 (3..10, 1..4096).</summary>
    public static byte[] Encode(ReadOnlySpan<byte> d, int method)
    {
        int maxLen = method == 1 ? 18 : 10, maxDist = method == 1 ? 2048 : 4096;
        var o = new MemoryStream(d.Length / 2 + 16); o.WriteByte((byte)method); Span<byte> h = stackalloc byte[4]; BitConverter.TryWriteBytes(h, (uint)d.Length); o.Write(h);
        var head = new int[1 << 15]; Array.Fill(head, -1); var prev = new int[d.Length];
        int lit0 = 0, i = 0;
        void Lits(MemoryStream o, ReadOnlySpan<byte> d, int from, int to) { while (from < to) { int k = Math.Min(0x7d, to - from); o.WriteByte((byte)k); o.Write(d.Slice(from, k)); from += k; } }
        void Ins(int p, ReadOnlySpan<byte> d) { if (p + 2 >= d.Length) return; int hh = (d[p] << 7 ^ d[p + 1] << 4 ^ d[p + 2]) & 0x7fff; prev[p] = head[hh]; head[hh] = p; }
        while (i < d.Length)
        {
            // run of one byte
            int run = 1; while (i + run < d.Length && d[i + run] == d[i] && run < 0xffff) run++;
            // best back reference
            int bl = 0, bd = 0;
            if (i + 2 < d.Length)
            {
                int hh = (d[i] << 7 ^ d[i + 1] << 4 ^ d[i + 2]) & 0x7fff, lim = Math.Min(maxLen, d.Length - i);
                for (int c = head[hh], tries = 0; c >= 0 && i - c <= maxDist && tries < 256; c = prev[c], tries++)
                {
                    int l = 0; while (l < lim && d[c + l] == d[i + l]) l++;
                    if (l > bl) { bl = l; bd = i - c; if (l == lim) break; }
                }
            }
            if (run >= 4 && run > bl)
            {
                Lits(o, d, lit0, i);
                if (run <= 259) { o.WriteByte(0x7e); o.WriteByte((byte)(run - 4)); o.WriteByte(d[i]); }
                else { o.WriteByte(0x7f); o.WriteByte((byte)run); o.WriteByte((byte)(run >> 8)); o.WriteByte(d[i]); }
                for (int k = 0; k < run; k++) Ins(i + k, d);
                i += run; lit0 = i; continue;
            }
            if (bl >= 3)
            {
                Lits(o, d, lit0, i); int dd = bd - 1;
                if (method == 1) { o.WriteByte((byte)(0x80 | (bl - 3) << 3 | dd >> 8)); o.WriteByte((byte)dd); }
                else { o.WriteByte((byte)(0x80 | (bl - 3) << 4 | dd >> 8)); o.WriteByte((byte)dd); }
                for (int k = 0; k < bl; k++) Ins(i + k, d);
                i += bl; lit0 = i; continue;
            }
            Ins(i, d); i++;
        }
        Lits(o, d, lit0, d.Length); o.WriteByte(0);
        return o.ToArray();
    }
}
