using System.Collections.Concurrent;
using System.Globalization;
using System.Security.Cryptography;
using System.Text;
using FFXToolkit.Core;
using OpenSpira.PS2;

namespace FfxPrep;

/// <summary>Makes the remaster's movies into files for the PSP: H.264 Main 2.1 of 480 x 272 with 30 pictures a second, with AAC as MP4 or with ATRAC3plus as PMF. Movies have the numbers
/// with which the game's scripts start them (0, 2, ... 102).</summary>
sealed class MovieMaker(Destination to, Job job, Rates rates, HashSet<int>? only)
{
    sealed record Source(int Number, string Key, int Cue, byte[] Data);

    public sealed class Count { public int Made, Kept, Missing, Unclear, Failed; }
    readonly string work = Path.Combine(Path.GetTempPath(), "ffxprep-" + Environment.ProcessId);
    static readonly int Together = Math.Clamp(Environment.ProcessorCount / 4, 1, 4);

    const string Videos = "ffx_data/gamedata/ps3data/video/";

    /// <summary>The archive's list "number:,file,file"; null when it is not the remaster's archive. "us" has the English voices, as the PAL, American and
    /// International discs; "jp" the Japanese ones of the first Japanese disc, which the port does not run.</summary>
    static Dictionary<int, string>? HdList(Vbf archive)
    {
        string name = $"{Videos}us/ffx_videolist.txt";
        var list = new Dictionary<int, string>();
        if (!archive.Exists(name))
            return null;
        foreach (string[] w in Encoding.UTF8.GetString(archive.Read(name)).Split('\n').Select(l => l.Trim().Split(',')))
            if (w.Length > 1 && int.TryParse(w[0].TrimEnd(':'), out int n) && w[1].Length > 0)
                list[n] = Videos + w[1].Trim().ToLowerInvariant();
        return list;
    }

    /// <summary>What is wrong with a file that should be FFX_Data.VBF, or null.</summary>
    public static string? HdProblem(string path)
    {
        try
        {
            using var archive = new Vbf(path);
            return HdList(archive) is { Count: > 0 } ? null : "This archive has no movies of FINAL FANTASY X. FFX_Data.VBF is needed.";
        }
        catch (Exception e) when (e is InvalidDataException or IOException or UnauthorizedAccessException) { return $"{Path.GetFileName(path)}: {e.Message}"; }
    }

    public Count FromRemaster(string path, string disc, bool untested)
    {
        using var archive = new Vbf(path);
        var compared = HdTiming.For(disc);
        var list = HdList(archive) ?? throw new InvalidDataException("The archive has no list of movies.");
        var count = new Count();
        var numbers = Enumerable.Range(0, Ps2FfxMovie.LastMovieNumber / 2 + 1).Select(i => i * 2).Where(n => only?.Contains(n) != false).ToList();
        var gate = new Lock();
        string folder = to.Movies(Places.For(disc));
        var index = MovieIndex.Load(folder);

        index.Use(rates.Encoder);
        Directory.CreateDirectory(work);
        job.Begin(numbers.Count * 1000L);
        try
        {
            Parallel.ForEach(Partitioner.Create(numbers, EnumerablePartitionerOptions.NoBuffering), new ParallelOptions { MaxDegreeOfParallelism = Together, CancellationToken = job.Stop }, n =>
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
                    bool there = list.TryGetValue(n, out string? name) && archive.Exists(name);
                    if (!there || !compared.ContainsKey(n) && !untested)
                    {
                        lock (gate)
                            _ = there ? count.Unclear++ : count.Missing++;
                        job.Log($"HD movie {n}: " + (there ? "it was not compared with this disc's movie; the disc's own is played" : "not there"));
                        return;
                    }
                    byte[] data = archive.Read(name!);
                    var s = new Source(n, Key(data), compared.GetValueOrDefault(n).Cue, data);
                    if (Right(s) is { } old)
                    {
                        lock (gate)
                        {
                            if (old.Cue != s.Cue)
                                Publish(index, folder, old with { Cue = s.Cue });
                            count.Kept++;
                        }
                        return;
                    }
                    Directory.CreateDirectory(folder);
                    var made = Adopt(folder, disc, s) ?? Make(folder, disc, s, Share);
                    lock (gate)
                    {
                        Publish(index, folder, made);
                        count.Made++;
                        job.Sure[Path.Combine(folder, made.File)] = true;
                    }
                }
                catch (Exception e) when (e is InvalidDataException or IOException && !Full(e) || e is IndexOutOfRangeException or ArgumentException)
                {
                    lock (gate)
                        count.Failed++;
                    job.Log($"HD movie {n} failed: {e.Message}");
                }
                finally { Share(1); }
            });
        }
        catch (AggregateException e) when (e.InnerExceptions.Count > 0)
        {
            throw e.InnerExceptions.FirstOrDefault(i => i is not OperationCanceledException) ?? e.InnerExceptions[0];
        }
        finally { Files.Try(() => Directory.Delete(work, true)); }
        Clean(index, folder, numbers);
        return count;

        Entry? Right(Source s) // the movie's entry, when its file is whole
        {
            Entry? e;
            lock (gate)
                e = index.Movies.Find(m => m.Movie == s.Number && m.Of(disc) && m.Source == s.Key);
            if (e == null || !e.In(folder) || !job.Sure.ContainsKey(Path.Combine(folder, e.File)) && Crc32.OfFile(Path.Combine(folder, e.File), job.Stop) != e.Crc)
                return null;
            job.Sure[Path.Combine(folder, e.File)] = true;
            return e;
        }
    }

    string Key(byte[] data)
    {
        using var sha = IncrementalHash.CreateHash(HashAlgorithmName.SHA256);
        sha.AppendData(Encoding.ASCII.GetBytes(rates.Encoder));
        sha.AppendData(data);
        return Convert.ToHexStringLower(sha.GetHashAndReset())[..16];
    }

    static bool Full(Exception e) => e.HResult is unchecked((int)0x80070070) or unchecked((int)0x80070027);

    Entry Make(string folder, string disc, Source s, Action<double> share)
    {
        string log = Path.Combine(work, $"HD{s.Number}"), done = log + (rates.Pmf ? ".pmf" : ".mp4"), webm = log + ".webm", path = Path.Combine(folder, Name(s));
        int pictures = HdTiming.Known.TryGetValue(s.Number, out var t) ? t.Pictures : 3000; // the share of the progress only

        File.WriteAllBytes(webm, s.Data);
        for (int pass = 1; pass <= 2; pass++)
        {
            // Its pictures are marked as 29.97 in a second, but they run in step with its sound, and with the disc's movie, at 30 (HdTiming).
            List<string> a = ["-hide_banner", "-v", "error", "-nostats", "-progress", "pipe:1", "-y", "-r", "30", "-i", webm, "-map", "0:v:0",
                "-vf", "scale=480:270:flags=lanczos+accurate_rnd+full_chroma_int,format=yuv444p,setsar=1,pad=480:272:0:1:black,format=yuv420p",
                "-c:v", "libx264", "-preset", "slow", "-profile:v", "main", "-level:v", "2.1", "-refs", "2", "-bf", "0", "-g", "30", "-flags", "+cgop",
                "-b:v", $"{rates.Video}k", "-maxrate", $"{rates.Peak}k", "-bufsize", $"{Math.Min(rates.Peak, 2000)}k", "-color_range", "tv", "-colorspace", "smpte170m",
                "-x264-params", "slices=1:weightp=0" + (rates.Pmf ? ":aud=1" : ""), "-pass", pass.ToString(), "-passlogfile", log];
            string[] sound = ["-af", $"atrim=start={HdTiming.SoundBefore},asetpts=PTS-STARTPTS"]; // it begins where that of the disc's movie does
            if (pass == 1)
                a.AddRange(["-an", "-f", "null", "NUL"]);
            else if (rates.Pmf)
                a.AddRange(["-an", "-f", "h264", log + ".h264", "-map", "0:a:0", .. sound, "-c:a", "pcm_s16le", "-ar", "44100", "-ac", "2", "-map_metadata", "-1", "-fflags", "+bitexact", "-f", "wav", log + ".wav"]);
            else
                a.AddRange([.. sound, "-map", "0:a:0?", "-c:a", "aac", "-b:a", $"{rates.Sound}k", "-ar", "44100", "-ac", "2",
                    "-map_metadata", "-1", "-movflags", "+faststart", "-f", "mp4", done]);
            int before = (pass - 1) * pictures;
            job.Say($"HD movie {s.Number}, pass {pass} of 2");
            Tools.Run("ffmpeg", a, line =>
            {
                if (line.StartsWith("frame=", StringComparison.Ordinal) && int.TryParse(line.AsSpan(6), NumberStyles.AllowLeadingWhite, CultureInfo.InvariantCulture, out int f))
                    share((before + Math.Min(f, pictures)) / (pictures * 2.0));
            }, job.Stop);
        }
        if (rates.Pmf)
        {
            string own = $"HD{s.Number}";
            job.Say($"HD movie {s.Number}, ATRAC3plus sound");
            Tools.Run(Path.Combine(Tools.At3Folder ?? throw new InvalidDataException(Tools.At3Missing), "at3tool"), ["-e", "-br", $"{rates.At3}", own + ".wav", own + ".at3"], null, job.Stop, work);
            Tools.Run("ffmpeg", ["-hide_banner", "-v", "fatal", "-i", log + ".at3", "-f", "null", "NUL"], null, job.Stop); // it can be read
            Pmf.Write(log + ".h264", log + ".at3", done);
        }
        var file = Validate(done);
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
        job.Log($"HD movie {s.Number}: {new FileInfo(path).Length / 1048576.0:F1} MB, {Plan.Text(Destination.Free(folder))} free");
        var e = Describe(path, disc, s, file, crc);
        foreach (string f in Directory.GetFiles(work, $"HD{s.Number}.*").Concat(Directory.GetFiles(work, $"HD{s.Number}-*")))
            Files.Try(() => File.Delete(f));
        return e;
    }

    string Name(Source s) => $"{s.Number:000}-{s.Key[..8]}.{rates.Format.ToLowerInvariant()}";

    sealed record Made(int Pictures, int SoundRate, int SoundDelay);

    static Entry Describe(string path, string disc, Source s, Made file, uint crc) => new(s.Number, Places.Discs(disc), Path.GetFileName(path), new FileInfo(path).Length, crc,
        file.Pictures, 30, 1, file.SoundRate, file.SoundDelay, s.Cue, s.Key);

    Made Validate(string path)
    {
        if (rates.Pmf)
        {
            int pictures = Pmf.Check(path);
            Tools.Run("ffmpeg", ["-hide_banner", "-v", "error", "-xerror", "-f", "mpeg", "-i", path, "-map", "0:v:0", "-f", "null", "NUL"], null, job.Stop); // each picture can be read
            return new(pictures, 44100, Pmf.Delay);
        }
        var file = Mp4.Read(path);
        file.Check();
        Tools.Run("ffmpeg", ["-hide_banner", "-v", "error", "-xerror", "-i", path, "-f", "null", "NUL"], null, job.Stop); // each picture and the whole sound can be read
        return new(file.Pictures, file.SoundRate, file.SoundDelay);
    }

    /// <summary>A finished file that the index does not know, because it was lost.</summary>
    Entry? Adopt(string folder, string disc, Source s)
    {
        string path = Path.Combine(folder, Name(s));
        if (!File.Exists(path))
            return null;
        try { return Describe(path, disc, s, Validate(path), Crc32.OfFile(path, job.Stop)); }
        catch (Exception e) when (e is InvalidDataException or IOException or ArgumentException or IndexOutOfRangeException) { return null; }
    }

    /// <summary>The new entry takes the place of the movie's old one.</summary>
    static void Publish(MovieIndex index, string folder, Entry e)
    {
        var before = index.Movies.ToList();
        index.Movies.RemoveAll(m => m.Movie == e.Movie);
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
        if (!Directory.Exists(folder))
            return;
        foreach (string f in numbers.SelectMany(n => new[] { "mp4", "mp4.tmp", "pmf", "pmf.tmp" }.SelectMany(e => Directory.GetFiles(folder, $"{n:000}-????????.{e}"))))
            if (index.Movies.All(e => e.File != Path.GetFileName(f)))
                Files.Try(() => File.Delete(f));
    }
}
