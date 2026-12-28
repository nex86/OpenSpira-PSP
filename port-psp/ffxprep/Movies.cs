using System.Collections.Concurrent;
using System.Globalization;
using System.Runtime.InteropServices;
using System.Security.Cryptography;
using System.Text;
using FFXToolkit.Core;
using OpenSpira.PS2;

namespace FfxPrep;

/// <summary>Makes the movies of a set into MP4 files for the PSP: H.264 Main 2.1 of 480 x 272 and AAC. Movies have the numbers with which the game's
/// scripts start them (0, 2, ... 102).</summary>
sealed class MovieMaker(Destination to, Job job, Rates rates, HashSet<int>? only)
{
    sealed record Source(int Number, string Key, int Pictures, int RateNumber, int RateScale, bool Sound, int Cue, Action<string, Encoder> Encode);
    public delegate void Encoder(string[] input, Action<Stream>? feed, string filter, string[]? sound);

    public sealed class Count { public int Made, Kept, Missing, Unclear, Failed; }
    readonly string work = Path.Combine(Path.GetTempPath(), "ffxprep-" + Environment.ProcessId);
    static readonly int Together = Math.Clamp(Environment.ProcessorCount / 4, 1, 4);

    // ------------------------------------------------------------------------------------------------ the disc's movies

    public static List<(int Number, double Seconds)> DiscSeconds(IGameSource disc, HashSet<int>? only)
    {
        var list = new List<(int, double)>();
        for (int n = 0; n <= Ps2FfxMovie.LastMovieNumber; n += 2)
            if (only?.Contains(n) != false && Ps2FfxMovie.FileForMovie(disc, n, out var companion) != null)
                list.Add((n, (disc.Read(companion).Length - 128) / 4 / 25.0));
        return list;
    }

    public Count FromDisc(string image)
    {
        using var disc = new IsoGameSource(image);
        var gate = new Lock(); // the reader has one position
        return Run("PS2", disc.Profile.Serial, Enumerable.Range(0, Ps2FfxMovie.LastMovieNumber / 2 + 1).Select(i => i * 2), n =>
        {
            byte[] data, table;
            lock (gate)
            {
                if (Ps2FfxMovie.FileForMovie(disc, n, out var companion) is not { } file)
                    return null;
                (data, table) = (disc.Read(file), disc.Read(companion));
            }
            var movie = new Ps2FfxMovie(data, table);
            var parts = Parts(movie, data, table);
            bool told = false;
            int width = parts.Max(p => p.Width);
            short[] pcm = movie.DecodePcm();
            bool sound = pcm.AsSpan().ContainsAnyExcept((short)0);
            return new Source(n, Key(data, table), movie.Chunks.Count, movie.PictureRate, 1, sound, 0, (folder, encode) =>
            {
                string wav = Path.Combine(folder, n + ".wav");
                if (sound)
                    Wave(wav, pcm);
                // the whole picture is 4:3 on a television, as src/gfx_ge.c shows it (gfx_planes)
                encode(["-f", "rawvideo", "-pix_fmt", "rgba", "-s", $"{width}x{movie.Height}", "-r", movie.PictureRate.ToString(), "-i", "pipe:0"], to =>
                {
                    byte[] wide = new byte[width * movie.Height * 4];
                    foreach (var part in parts)
                    {
                        var decoder = new Ps2FfxMovieDecoder(part);
                        byte[] rgba = new byte[part.Width * part.Height * 4];
                        while (decoder.Position < decoder.PictureCount)
                        {
                            int at = decoder.Position, next = at + 1;
                            try { decoder.Next(rgba.AsSpan(), out _); }
                            catch (InvalidDataException) // on the PAL discs some pictures of movie 94
                            {
                                var chunks = part.Chunks;
                                for (; chunks[at].Intra && next < chunks.Count && !chunks[next].Intra; next++) { }
                                if (!told)
                                    job.Log($"PS2 movie {n}: some pictures are too short on the disc itself. As on the PS2 the bytes behind them are taken for their end.");
                                told = true;
                                var mended = new Ps2FfxMovieDecoder(ReadOn(part, table, chunks, at, next));
                                mended.Seek(mended.PictureCount - (next - at));
                                while (mended.Next(rgba.AsSpan(), out _))
                                    Show();
                                decoder.Seek(next);
                                continue;
                            }
                            Show();
                        }

                        void Show()
                        {
                            if (part.Width != width)
                                Widen(rgba, part.Width, wide, width);
                            to.Write(part.Width != width ? wide : rgba);
                        }
                    }
                }, "scale=362:272:flags=lanczos+accurate_rnd+full_chroma_int,setsar=1,pad=480:272:59:0:black,scale=out_color_matrix=bt601:out_range=tv:flags=accurate_rnd,format=yuv420p",
                    sound ? ["-i", wav] : null);
            });
        });
    }

    /// <summary>The movies 32 and 70 begin with 512 pixels in a line and go on with 640, both over the whole screen: one movie for each width, which
    /// is what the decoder can read.</summary>
    static List<Ps2FfxMovie> Parts(Ps2FfxMovie movie, byte[] data, byte[] table)
    {
        var list = new List<Ps2FfxMovie>();
        var chunks = movie.Chunks;
        for (int i = 0, end; i < chunks.Count; i = end)
        {
            for (end = i + 1; end < chunks.Count && chunks[end].WidthMb == chunks[i].WidthMb; end++) { }
            if (i == 0 && end == chunks.Count)
                return [movie];
            byte[] sizes = [.. table[..128], .. table[(128 + i * 4)..(128 + end * 4)]];
            list.Add(new Ps2FfxMovie(data[chunks[i].Offset..(chunks[end - 1].Offset + chunks[end - 1].Length)], sizes));
        }
        return list;
    }

    /// <summary>The pictures from the last intra picture up to "end", of which "wrong" goes on with the bytes behind it. Without their sound.</summary>
    static Ps2FfxMovie ReadOn(Ps2FfxMovie movie, byte[] table, IReadOnlyList<Ps2FfxMovie.Chunk> chunks, int wrong, int end)
    {
        const int More = 4096;
        int first = wrong;
        for (; first > 0 && !chunks[first].Intra; first--) { }
        using var pictures = new MemoryStream();
        using var sizes = new MemoryStream();
        sizes.Write(table, 0, 128);
        for (int i = first; i < end; i++)
        {
            var c = chunks[i];
            int video = c.VideoSize + (i == wrong ? More : 0);
            byte[] piece = new byte[16 + video + 32]; // 32: no sound
            movie.Data.AsSpan(c.Offset, Math.Min(16 + video, movie.Data.Length - c.Offset)).CopyTo(piece);
            BitConverter.TryWriteBytes(piece, video);
            pictures.Write(piece);
            sizes.Write(BitConverter.GetBytes(piece.Length));
        }
        return new Ps2FfxMovie(pictures.ToArray(), sizes.ToArray());
    }

    static void Widen(byte[] from, int fromWidth, byte[] to, int width)
    {
        Parallel.For(0, from.Length / fromWidth / 4, y =>
        {
            for (int x = 0; x < width; x++)
            {
                int at = Math.Clamp(((x * 2 + 1) * fromWidth * 128 / width) - 128, 0, (fromWidth - 1) * 256), part = at & 255; // 1/256 pixels
                int a = (y * fromWidth + (at >> 8)) * 4, b = part > 0 ? a + 4 : a, o = (y * width + x) * 4;
                for (int c = 0; c < 4; c++)
                    to[o + c] = (byte)((from[a + c] * (256 - part) + from[b + c] * part + 128) >> 8);
            }
        });
    }

    static void Wave(string path, short[] pcm)
    {
        using var w = new BinaryWriter(File.Create(path));
        w.Write("RIFF"u8); w.Write(36 + pcm.Length * 2); w.Write("WAVEfmt "u8); w.Write(16); w.Write((short)1); w.Write((short)2);
        w.Write(Ps2FfxMovie.SampleRate); w.Write(Ps2FfxMovie.SampleRate * 4); w.Write((short)4); w.Write((short)16);
        w.Write("data"u8); w.Write(pcm.Length * 2); w.Write(MemoryMarshal.AsBytes(pcm.AsSpan()));
    }

    // ------------------------------------------------------------------------------------------------ the remaster's movies

    const string Videos = "ffx_data/gamedata/ps3data/video/";

    /// <summary>The archive's list "number:,file,file" for the discs of a region; null when it is not the remaster's archive.</summary>
    static Dictionary<int, string>? HdList(Vbf archive, string region)
    {
        string name = $"{Videos}{region}/ffx_videolist.txt";
        var list = new Dictionary<int, string>();
        if (!archive.Exists(name))
            return null;
        foreach (string[] w in Encoding.UTF8.GetString(archive.Read(name)).Split('\n').Select(l => l.Trim().Split(',')))
            if (w.Length > 1 && int.TryParse(w[0].TrimEnd(':'), out int n) && w[1].Length > 0)
                list[n] = Videos + w[1].Trim().ToLowerInvariant();
        return list;
    }

    static (string Region, string Discs) HdRegion(string disc) => disc.StartsWith("SLP") || disc.StartsWith("SCP") ? ("jp", "SLPS,SLPM") : ("us", "SCES,SLUS");

    /// <summary>What is wrong with a file that should be FFX_Data.VBF, or null.</summary>
    public static string? HdProblem(string path)
    {
        try
        {
            using var archive = new Vbf(path);
            return HdList(archive, "us") is { Count: > 0 } ? null : "This archive has no movies of FINAL FANTASY X. FFX_Data.VBF is needed.";
        }
        catch (Exception e) when (e is InvalidDataException or IOException or UnauthorizedAccessException) { return $"{Path.GetFileName(path)}: {e.Message}"; }
    }

    public Count FromRemaster(string path, string disc, bool untested)
    {
        using var archive = new Vbf(path);
        var (region, discs) = HdRegion(disc);
        var list = HdList(archive, region) ?? throw new InvalidDataException("The archive has no list of movies.");

        return Run("HD", discs, Enumerable.Range(0, Ps2FfxMovie.LastMovieNumber / 2 + 1).Select(i => i * 2), n =>
        {
            if (!list.TryGetValue(n, out string? name) || !archive.Exists(name))
                return null;
            bool known = HdTiming.Known.TryGetValue(n, out var timing);
            if (region != "us" || (!known || !timing.Same) && !untested)
                return new Source(n, "", 0, 0, 0, false, 0, (_, _) => { });
            byte[] data = archive.Read(name);
            return new Source(n, Key(data), 0, 30, 1, true, timing.Cue, (folder, encode) =>
            {
                string webm = Path.Combine(folder, n + ".webm");
                File.WriteAllBytes(webm, data);
                // Its pictures are marked as 29.97 in a second, but they run in step with its sound, and with the disc's movie, at 30 (tools/compare_movies.py).
                encode(["-r", "30", "-i", webm], null, "scale=480:270:flags=lanczos+accurate_rnd+full_chroma_int,format=yuv444p,setsar=1,pad=480:272:0:1:black,format=yuv420p", []);
            });
        });
    }

    // ------------------------------------------------------------------------------------------------ both

    string Key(params byte[][] data)
    {
        using var sha = IncrementalHash.CreateHash(HashAlgorithmName.SHA256);
        sha.AppendData(Encoding.ASCII.GetBytes(rates.Encoder));
        foreach (byte[] d in data)
            sha.AppendData(d);
        return Convert.ToHexStringLower(sha.GetHashAndReset())[..16];
    }

    Count Run(string set, string discs, IEnumerable<int> numbers, Func<int, Source?> open)
    {
        string folder = to.Movies(set);
        var count = new Count();
        var numbersLeft = numbers.Where(n => only?.Contains(n) != false).ToList();
        var gate = new Lock();
        MovieIndex index;

        Directory.CreateDirectory(folder);
        Directory.CreateDirectory(work);
        index = MovieIndex.Load(folder, set);
        index.Encoder = rates.Encoder;
        job.Begin(numbersLeft.Count * 1000L);
        try
        {
            Parallel.ForEach(Partitioner.Create(numbersLeft, EnumerablePartitionerOptions.NoBuffering), new ParallelOptions { MaxDegreeOfParallelism = Together, CancellationToken = job.Stop }, n =>
            {
                long told = 0;
                void Share(double share) // of this movie's 1000 units
                {
                    long now = (long)(Math.Clamp(share, 0, 1) * 1000);
                    job.Add(now - told);
                    told = now;
                }
                try
                {
                    var s = open(n);
                    if (s == null || s.Key == "")
                    {
                        lock (gate)
                            _ = s == null ? count.Missing++ : count.Unclear++;
                        job.Log($"{set} movie {n}: " + (s == null ? "not there" : "its timing was not compared with the disc's movie; the disc's movie is played"));
                        return;
                    }
                    Entry? old;
                    lock (gate)
                        old = index.Movies.Find(e => e.Movie == n && e.Source == s.Key);
                    if (old != null && new FileInfo(Path.Combine(folder, old.File)) is { Exists: true } there && there.Length == old.Bytes
                        && Crc32.OfFile(there.FullName, job.Stop) == old.Crc)
                    {
                        lock (gate)
                        {
                            if (!old.Discs.Split(',').Contains(discs) && old.Discs != discs || old.Cue != s.Cue)
                                Publish(index, folder, old, old with { Discs = old.Discs == discs ? discs : old.Discs + "," + discs, Cue = s.Cue });
                            count.Kept++;
                        }
                        return;
                    }
                    var made = Adopt(folder, discs, s) ?? Make(set, folder, discs, s, Share);
                    lock (gate)
                    {
                        Publish(index, folder, old, old == null || old.Discs == discs ? made : made with { Discs = old.Discs + "," + discs });
                        count.Made++;
                    }
                }
                catch (Exception e) when (e is InvalidDataException or IOException && !Full(e) || e is IndexOutOfRangeException or ArgumentException)
                {
                    lock (gate)
                        count.Failed++;
                    job.Log($"{set} movie {n} failed: {e.Message}");
                }
                finally { Share(1); }
            });
        }
        catch (AggregateException e) when (e.InnerExceptions.Count > 0)
        {
            throw e.InnerExceptions.FirstOrDefault(i => i is not OperationCanceledException) ?? e.InnerExceptions[0];
        }
        finally { Files.Try(() => Directory.Delete(work, true)); }
        Clean(index, folder, numbersLeft);
        return count;
    }

    static bool Full(Exception e) => e.HResult is unchecked((int)0x80070070) or unchecked((int)0x80070027);

    Entry Make(string set, string folder, string discs, Source s, Action<double> share)
    {
        string log = Path.Combine(work, $"{set}{s.Number}"), done = log + ".mp4", name = $"{s.Number:000}-{s.Key[..8]}.mp4", path = Path.Combine(folder, name);
        int distance = (s.RateNumber + s.RateScale / 2) / s.RateScale, pictures = s.Pictures;

        if (pictures == 0) // the share of the progress only
            pictures = HdTiming.Known.TryGetValue(s.Number, out var t) && t.Pictures > 0 ? t.Pictures : 3000;
        s.Encode(work, (input, feed, filter, sound) =>
        {
            for (int pass = 1; pass <= 2; pass++)
            {
                List<string> a = ["-hide_banner", "-v", "error", "-nostats", "-progress", "pipe:1", "-y", .. input];
                if (pass == 2 && sound != null)
                    a.AddRange(sound);
                a.AddRange(["-map", "0:v:0", "-vf", filter, "-c:v", "libx264", "-preset", "slow", "-profile:v", "main", "-level:v", "2.1", "-refs", "2", "-bf", "0",
                    "-g", distance.ToString(), "-flags", "+cgop", "-b:v", $"{rates.Video}k", "-maxrate", $"{rates.Peak}k", "-bufsize", $"{Math.Min(rates.Peak, 2000)}k", "-color_range", "tv", "-colorspace", "smpte170m",
                    "-x264-params", "slices=1:weightp=0", "-pass", pass.ToString(), "-passlogfile", log]);
                if (pass == 1)
                    a.AddRange(["-an", "-f", "null", "NUL"]);
                else
                {
                    if (sound?.Length == 0) // the remaster's own: begin where the disc's movie does
                        a.AddRange(["-af", $"atrim=start={HdTiming.SoundBefore},asetpts=PTS-STARTPTS"]);
                    if (sound != null)
                        a.AddRange(["-map", sound.Length == 0 ? "0:a:0?" : "1:a:0", "-c:a", "aac", "-b:a", $"{rates.Sound}k", "-ar", "44100", "-ac", "2"]);
                    a.AddRange(["-map_metadata", "-1", "-movflags", "+faststart", "-f", "mp4", done]);
                }
                int before = (pass - 1) * pictures;
                job.Say($"{set} movie {s.Number}, pass {pass} of 2");
                Tools.Run("ffmpeg", a, feed, line =>
                {
                    if (line.StartsWith("frame=", StringComparison.Ordinal) && int.TryParse(line.AsSpan(6), NumberStyles.AllowLeadingWhite, CultureInfo.InvariantCulture, out int f))
                        share((before + Math.Min(f, pictures)) / (pictures * 2.0));
                }, job.Stop);
            }
        });
        var file = Validate(done, s);
        uint crc = Crc32.OfFile(done, job.Stop);
        try
        {
            using (var from = File.OpenRead(done))
            using (var into = new FileStream(path + ".tmp", FileMode.Create, FileAccess.Write, FileShare.None, 1 << 20))
            {
                from.CopyTo(into, 1 << 20);
                into.Flush(true);
            }
            if (Crc32.OfFile(path + ".tmp", job.Stop) != crc)
                throw new InvalidDataException("the file is not the same after writing. Check the memory stick.");
            File.Move(path + ".tmp", path, true);
        }
        catch
        {
            Files.Try(() => File.Delete(path + ".tmp"));
            throw;
        }
        job.Log($"{set} movie {s.Number}: {new FileInfo(path).Length / 1048576.0:F1} MB, {Plan.Text(Destination.Free(folder))} free");
        var e = new Entry(s.Number, discs, name, new FileInfo(path).Length, crc, file.Pictures, s.RateNumber, s.RateScale, file.SoundRate, file.SoundDelay, s.Cue, s.Key);
        foreach (string f in Directory.GetFiles(work, $"{set}{s.Number}.*").Concat(Directory.GetFiles(work, $"{set}{s.Number}-*")).Concat(Directory.GetFiles(work, $"{s.Number}.*")))
            Files.Try(() => File.Delete(f));
        return e;
    }

    Mp4 Validate(string path, Source s)
    {
        var file = Mp4.Read(path);
        file.Check(s.Pictures, s.RateNumber, s.RateScale, s.Sound);
        Tools.Run("ffmpeg", ["-hide_banner", "-v", "error", "-xerror", "-i", path, "-f", "null", "NUL"], null, null, job.Stop); // each picture and the whole sound can be read
        return file;
    }

    /// <summary>A finished file that the index does not know, because it was lost.</summary>
    Entry? Adopt(string folder, string discs, Source s)
    {
        string name = $"{s.Number:000}-{s.Key[..8]}.mp4", path = Path.Combine(folder, name);
        if (!File.Exists(path))
            return null;
        try
        {
            var file = Validate(path, s);
            return new Entry(s.Number, discs, name, new FileInfo(path).Length, Crc32.OfFile(path, job.Stop), file.Pictures, s.RateNumber, s.RateScale, file.SoundRate, file.SoundDelay, s.Cue, s.Key);
        }
        catch (Exception e) when (e is InvalidDataException or IOException or ArgumentException or IndexOutOfRangeException) { return null; }
    }

    /// <summary>The new entry takes the place of the ones for the same discs.</summary>
    static void Publish(MovieIndex index, string folder, Entry? old, Entry e)
    {
        var before = index.Movies.ToList();
        var mine = e.Discs.Split(',');
        if (old != null)
            index.Movies.Remove(old);
        for (int i = index.Movies.Count - 1; i >= 0; i--)
            if (index.Movies[i].Movie == e.Movie)
            {
                string left = string.Join(',', index.Movies[i].Discs.Split(',').Except(mine));
                if (left == "")
                    index.Movies.RemoveAt(i);
                else
                    index.Movies[i] = index.Movies[i] with { Discs = left };
            }
        index.Movies.Add(e);
        try { index.Save(folder); }
        catch
        {
            index.Movies = before;
            throw;
        }
    }

    /// <summary>Files that no entry has any more.</summary>
    static void Clean(MovieIndex index, string folder, List<int> numbers)
    {
        foreach (string f in numbers.SelectMany(n => Directory.GetFiles(folder, $"{n:000}-????????.mp4").Concat(Directory.GetFiles(folder, $"{n:000}-????????.mp4.tmp"))))
            if (index.Movies.All(e => e.File != Path.GetFileName(f)))
                Files.Try(() => File.Delete(f));
    }
}
