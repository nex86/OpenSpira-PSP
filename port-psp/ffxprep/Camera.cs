using System.Buffers.Binary;
using System.Text;
using OpenSpira.PS2;

namespace FfxPrep;

/// <summary>Some of the disc's movies carry the camera's place for each picture, for the figures that the game draws over them. A converted file has none,
/// so it goes into gamedata/movies/SCES_504.90.CAM, read by src/movie_file.c of the port. Little endian: "OPSCAM 1", number of movies; for each movie its
/// number, its pictures, how many of the first ones are 512 wide (the others 640; 16 bits each), a zero, the place of its cameras in the file (32
/// bits); the cameras, 48 bytes for each picture; the CRC-32 of all before.</summary>
static class Camera
{
    const int Head = 12, Entry = 12, One = 48;

    public static string Name(string disc) => disc + ".CAM";

    static byte[] Make(string image)
    {
        using var disc = new IsoGameSource(image);
        var movies = new List<(int Number, int Pictures, int Narrow, byte[] Data)>();

        for (int n = 0; n <= Ps2FfxMovie.LastMovieNumber; n += 2)
        {
            if (Ps2FfxMovie.FileForMovie(disc, n, out _) is not { } file)
                continue;
            byte[] data = disc.Read(file);
            var chunks = new Ps2FfxMovie(data, disc.Read(new GameFileId(file.Value - 1))).Chunks;
            var cameras = new MemoryStream();
            foreach (var c in chunks)
            {
                int sound = c.VideoOffset + c.VideoSize, at = sound + 16 + BinaryPrimitives.ReadInt32LittleEndian(data.AsSpan(sound + 8)), size = BinaryPrimitives.ReadInt32LittleEndian(data.AsSpan(at));
                if (size == One && at + 16 + One <= c.Offset + c.Length)
                    cameras.Write(data, at + 16, One);
                else if (size != 0)
                    throw new InvalidDataException($"Movie {n}: unknown data behind the sound.");
            }
            if (cameras.Length == 0)
                continue;
            if (cameras.Length != chunks.Count * One)
                throw new InvalidDataException($"Movie {n}: not every picture has a camera.");
            movies.Add((n, chunks.Count, chunks.TakeWhile(c => data[c.Offset + 11] == 32).Count(), cameras.ToArray()));
        }
        var all = new MemoryStream();
        var w = new BinaryWriter(all);
        w.Write(Encoding.ASCII.GetBytes("OPSCAM 1"));
        w.Write(movies.Count);
        int place = Head + movies.Count * Entry;
        foreach (var m in movies)
        {
            foreach (int v in new[] { m.Number, m.Pictures, m.Narrow, 0 })
                w.Write((ushort)v);
            w.Write(place);
            place += m.Data.Length;
        }
        foreach (var m in movies)
            w.Write(m.Data);
        w.Write(Crc32.Of(all.ToArray()));
        return all.ToArray();
    }

    public static void Write(string image, Destination to, string disc, Job job)
    {
        string path = Path.Combine(to.MoviesRoot, Name(disc));

        if (File.Exists(path) && File.ReadAllBytes(path) is { Length: > Head } there && Crc32.Of(there.AsSpan(0, there.Length - 4)) == BinaryPrimitives.ReadUInt32LittleEndian(there.AsSpan(there.Length - 4)))
            return;
        job.Say("Reading the cameras of the movies");
        Directory.CreateDirectory(Path.GetDirectoryName(path)!);
        Files.Replace(path, Make(image));
    }
}
