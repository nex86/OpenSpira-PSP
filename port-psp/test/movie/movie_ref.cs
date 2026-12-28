// See movie_ref.py: <iso> <folder for large files> <folder of movie_test.c> <movie:first:count | sound:movie> ...
using System.Diagnostics;
using System.Reflection;
using OpenSpira.PS2;

using var iso = new IsoGameSource(args[0]);
string work = args[1], here = args[2];
string Wsl(string p) => "/mnt/" + char.ToLower(p[0]) + p[2..].Replace('\\', '/');
int Shell(string command)
{
    var info = new ProcessStartInfo("wsl.exe") { UseShellExecute = false };
    foreach (string a in new[] { "-d", "Ubuntu-24.04", "--exec", "bash", "-c", command }) info.ArgumentList.Add(a);
    using var p = Process.Start(info);
    p.WaitForExit();
    return p.ExitCode;
}
if (Shell($"cd '{Wsl(here)}' && gcc -O2 -Wall -Wextra movie_test.c ../../src/movie_ipu.c -o '{Wsl(work)}/movie_test'") != 0) return 1;
int bad = 0;
foreach (string a in args[3..])
{
    if (a.StartsWith("sound:")) // the whole movie's sound: 48 kHz, 16 bits, left and right
    {
        int movie = int.Parse(a[6..]);
        var main = Ps2FfxMovie.FileForMovie(iso, movie, out var sizes) ?? throw new Exception($"no movie {movie}");
        var m = new Ps2FfxMovie(iso.Read(main), iso.Read(sizes));
        using var pcm = File.Create(Path.Combine(work, $"movie{movie}.pcm"));
        foreach (var c in m.Chunks) pcm.Write(System.Runtime.InteropServices.MemoryMarshal.AsBytes(m.DecodeAudio(c).AsSpan()));
        Console.WriteLine($"movie {movie}: {pcm.Length} bytes of sound");
        continue;
    }
    var n = a.Split(':').Select(int.Parse).ToArray();
    var id = Ps2FfxMovie.FileForMovie(iso, n[0], out var companion) ?? throw new Exception($"no movie {n[0]}");
    byte[] data = iso.Read(id), index = iso.Read(companion);
    string file = Path.Combine(work, $"movie{n[0]}.bin"), pictures = Path.Combine(work, "pictures.yuv");
    if (!File.Exists(file)) { File.WriteAllBytes(file, data); File.WriteAllBytes(file + ".index", index); }
    if (Shell($"cd '{Wsl(work)}' && ./movie_test movie{n[0]}.bin movie{n[0]}.bin.index {n[1]} {n[2]} pictures.yuv") != 0) bad++;
    // the C# decoder refuses movies whose picture size changes (32): it gets only the pictures from the last intra picture on
    int from = 0, start = 0;
    for (int i = 0, o = 0; i <= n[1]; o += BitConverter.ToInt32(index, 128 + 4 * i++)) if (data[o + 8] == 0) (from, start) = (i, o);
    var part = index.AsSpan(128 + 4 * from, 4 * (n[1] + n[2] - from));
    index = [.. index.AsSpan(0, 128), .. part, 0, 0, 0, 0];
    data = data[start..];
    n[1] -= from;
    var plain = new Reference(new Ps2FfxMovieDecoder(new Ps2FfxMovie(data, index)));
    var game = new Reference(new GameMotion.Ps2FfxMovieDecoder(new GameMotion.Ps2FfxMovie(data, index)));
    using var own = File.OpenRead(pictures);
    foreach (var (name, r) in new[] { ("C# as it is", plain), ("C# with the game's motion", game) })
    {
        own.Position = 0;
        r.Seek(n[1]);
        var max = new int[3]; var sum = new long[3]; var count = new long[3]; var differ = new long[3]; int same = 0, done = 0;
        var row = new byte[1024];
        for (; done < n[2] && r.Next(); done++)
        {
            bool equal = true;
            for (int p = 0; p < 3; p++)
            {
                var (plane, at, stride) = r.Plane(p);
                int w = p == 0 ? r.Width : r.Width / 2, h = p == 0 ? r.Height : r.Height / 2;
                for (int y = 0; y < h; y++, at += stride)
                {
                    own.ReadExactly(row, 0, w);
                    for (int x = 0; x < w; x++)
                    {
                        int d = Math.Abs(row[x] - plane[at + x]);
                        if (d == 0) continue;
                        equal = false; differ[p]++; sum[p] += d; max[p] = Math.Max(max[p], d);
                    }
                    count[p] += w;
                }
            }
            if (equal) same++;
        }
        Console.WriteLine($"movie {n[0]}, pictures {from + n[1]}..{from + n[1] + done - 1}, {r.Width}x{r.Height}, {name}: {same} equal; " + string.Join("; ",
            Enumerable.Range(0, 3).Select(p => $"{"Y Cb Cr".Split(' ')[p]} max {max[p]} mean {(double)sum[p] / count[p]:F6} different {100.0 * differ[p] / count[p]:F4} %")));
    }
}
return bad;

/// <summary>The planes of a decoder, which it does not show.</summary>
sealed class Reference(object decoder)
{
    const BindingFlags All = BindingFlags.Instance | BindingFlags.NonPublic | BindingFlags.Public;
    T Field<T>(string name) => (T)decoder.GetType().GetField(name, All).GetValue(decoder);
    public int Width => (int)decoder.GetType().GetProperty("Width").GetValue(decoder);
    public int Height => (int)decoder.GetType().GetProperty("Height").GetValue(decoder);
    public void Seek(int picture) => decoder.GetType().GetMethod("Seek").Invoke(decoder, [picture]);
    public bool Next() => (bool)decoder.GetType().GetMethod("Skip").Invoke(decoder, [0]);
    public (byte[], int, int) Plane(int p)
    {
        object shown = Field<object>("shown");
        var plane = (byte[])shown.GetType().GetField(p == 0 ? "Y" : p == 1 ? "Cb" : "Cr", All).GetValue(shown);
        return p == 0 ? (plane, Field<int>("originY"), Field<int>("strideY")) : (plane, Field<int>("originC"), Field<int>("strideC"));
    }
}
