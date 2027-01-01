using System.Buffers.Binary;

namespace FfxPrep;

/// <summary>The event files with long scripts, above all Blitzball's (4.6 of its 5.4 MB), for a PSP with 32 MB: the scripts' commands stay out of the memory, the port reads pages of them when
/// they are due. In PSP_OPTIMIZED.BIN such a file is a group of Motions.cs with one "motion", the commands. In the file itself 64 bytes are left where they were, and every offset to what
/// comes behind them is smaller. game/src/game/port_script.c reads them.</summary>
static class Scripts
{
    const int Least = 200_000, Left = 64;

    static int Int(byte[] b, int at) => BinaryPrimitives.ReadInt32LittleEndian(b.AsSpan(at));

    /// <summary>null: no event file, one with short scripts, or one of an unknown form (then nothing is changed).</summary>
    public static Motions.Group? Split(byte[] f)
    {
        if (f.Length < Least || !f.AsSpan(0, 2).SequenceEqual("EV"u8))
            return null;
        int script = Int(f, 4);
        if (script < 0x1C || script % 16 != 0 || script > 0x1000)
            return null;
        int bytes = Int(f, script), code = Int(f, script + 0x30), actors = BinaryPrimitives.ReadUInt16LittleEndian(f.AsSpan(script + 0x34));
        if (bytes < Least || code <= 0 || code > 0x10000 || bytes > f.Length - script - code)
            return null;
        int hole = (script + code + 15) / 16 * 16, less = (script + code + bytes - hole - Left) / 64 * 64, end = code + bytes;
        byte[] rest = [.. f.AsSpan(0, hole + Left), .. f.AsSpan(hole + Left + less)];
        bool good = true;

        int Moved(int at, int from) // the offset at this place, from there on; what it was
        {
            int to = at >= 0 && at + 4 <= f.Length ? Int(f, at) : -1;
            if (to < 0 || to > f.Length - from || to + from > script + code && to + from < script + end)
                good = false;
            else if (to + from >= script + end)
                BinaryPrimitives.WriteInt32LittleEndian(rest.AsSpan(at < hole ? at : at - less), to - less);
            return good ? to : 0;
        }

        for (int i = 8; i <= 0x18; i += 4)
            if (Int(f, i) != -1)
                Moved(i, 0);
        Moved(script + 0x10, script);                       // the script's length
        Moved(script + 0x20, script);                       // shared variables
        Moved(script + 0x24, script);
        if ((f[script + 0x1F] & 0x80) != 0)                 // else it is a number
            Moved(script + 0x28, script);
        int more = Moved(script + 0x2C, script);
        for (int i = 0; i < actors && good; i++)
        {
            int actor = Int(f, script + 0x38 + i * 4);
            if (actor <= 0 || actor > code - 52)
                return null;
            for (int k = 20; k < 52; k += 4)
                if (Moved(script + actor + k, script) != 0 && k == 40)
                    return null;                            // a table of offsets: no long script has one
        }
        if (more != 0 && good)
        {
            foreach (int k in (ReadOnlySpan<int>)[0x0C, 0x10, 0x18, 0x1C, 0x20, 0x24, 0x28, 0x2C, 0x30, 0x34])
                Moved(script + more + k, script);
            int extra = Moved(script + more + 0x3C, script);
            for (int k = 4; extra != 0 && k <= 12; k += 4)
                Moved(script + extra + k, script);
        }
        return good ? new Motions.Group(rest, [(hole, f[(script + code)..(script + end)], 0)]) : null;
    }
}
