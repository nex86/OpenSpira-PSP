using System.Security.Cryptography;
using System.Text.Json;
using FFXToolkit.Core.Ps2;

namespace OpenSpira.PS2;

public readonly record struct GameFileId(int Value);
public sealed record GameResource(GameFileId Id, long Size, int Module, long Offset, bool Compressed);
public sealed record DiscProfile(string Game, string Serial, string Region, string Language, short[] Modules);
public interface IGameSource : IDisposable
{
    DiscProfile Profile { get; }
    IReadOnlyList<GameResource> Files { get; }
    byte[] Read(GameFileId id);
}
public sealed class IsoGameSource : IGameSource
{
    readonly Ps2Disc disc;
    public DiscProfile Profile { get; }
    public IReadOnlyList<GameResource> Files { get; }
    /// <summary>Opens a Final Fantasy X disc (the only game the runtime, its saves, caches and natives support). Any other disc is
    /// refused with an InvalidDataException; for a recognized Final Fantasy X-2 disc it carries the game (<see cref="UnsupportedGame"/>).</summary>
    public IsoGameSource(string path) : this(path, inspection: false) { }
    /// <summary>Opens a Final Fantasy X or Final Fantasy X-2 disc for read-only inspection (Ps2GameProbe: identity, numbered reads,
    /// decoders). Never pass the result to FFX-only consumers (new game, scene loader, battle, saves, menus, ATEL natives): check
    /// <see cref="DiscProfile.Game"/> first.</summary>
    public static IsoGameSource OpenForInspection(string path) => new(path, inspection: true);
    IsoGameSource(string path, bool inspection)
    {
        disc = Ps2Disc.Open(path);
        bool accepted = disc.Table != null && (disc.Game == "FFX" || inspection && disc.Game == "FFX-2");
        if (!accepted)
        {
            string game = disc.Game, serial = disc.Serial; bool table = disc.Table != null; disc.Dispose();
            if (game == "FFX-2")
                throw new InvalidDataException($"This is Final Fantasy X-2 ({serial ?? "unknown serial"}). OpenSpira can only inspect it (OpenSpira.Diagnostics --iso <image> --probe-game); it is not playable.")
                { Data = { [UnsupportedGameKey] = game, [UnsupportedSerialKey] = serial } };
            throw new InvalidDataException(table ? "Expected an FFX PS2 disc with a file table." : "Expected an FFX PS2 disc with a file table (no file table found).");
        }
        Profile = new(disc.Game, disc.Serial, disc.Region, disc.Language, disc.Table.Fid);
        Files = disc.Files.Where(f => f.Index >= 0).Select(f => new GameResource(new(f.Index), f.Size, f.Module, f.Sector * 2048L, f.Kind == "packed")).ToArray();
    }
    const string UnsupportedGameKey = "OpenSpira.UnsupportedGame", UnsupportedSerialKey = "OpenSpira.UnsupportedSerial";
    /// <summary>The recognized game ("FFX-2") and its serial of a disc the constructor refused, (null, null) for other errors.</summary>
    public static (string Game, string Serial) UnsupportedGame(Exception e) => e is InvalidDataException && e.Data[UnsupportedGameKey] is string g ? (g, e.Data[UnsupportedSerialKey] as string) : (null, null);
    /// <summary>The disc reader behind this source (inspection: Ps2GameProbe).</summary>
    internal Ps2Disc Disc => disc;
    public byte[] Read(GameFileId id)
    {
        if (id.Value < 0 || id.Value >= disc.ByIndex.Length || disc.ByIndex[id.Value] == null) throw new FileNotFoundException($"Missing PS2 file ID {id.Value}.");
        var file = disc.ByIndex[id.Value];
        var bytes = disc.Read(file);
        if (file.Kind == "opaque") throw new InvalidDataException($"Invalid compressed PS2 stream at ID {id.Value}.");
        return bytes;
    }
    /// <summary>length bytes from offset of a file (fewer at its end) without reading the whole file (the 100+ MB music banks).
    /// A compressed entry whose stream does not decode is refused like <see cref="Read"/> does (never its stored bytes).</summary>
    public byte[] ReadRange(GameFileId id, long offset, int length)
    {
        if (id.Value < 0 || id.Value >= disc.ByIndex.Length || disc.ByIndex[id.Value] == null) throw new FileNotFoundException($"Missing PS2 file ID {id.Value}.");
        var file = disc.ByIndex[id.Value];
        var buf = new byte[Math.Max(0, length)]; int n = disc.ReadRange(file, offset, buf);
        if (file.Kind == "opaque") throw new InvalidDataException($"Invalid compressed PS2 stream at ID {id.Value}.");
        return n == buf.Length ? buf : buf[..n];
    }
    public byte[] BootElf() => disc.Read(disc.Serial);
    public void Dispose() => disc.Dispose();
}
public sealed record RawEntry(int Id, string Path, long Size, string Sha256, int Module, long Offset, bool Compressed);
public sealed record RawManifest(int Format, DiscProfile Profile, RawEntry[] Files);
public sealed class RawGameSource : IGameSource
{
    readonly string root;
    readonly Dictionary<int, RawEntry> entries;
    public DiscProfile Profile { get; }
    public IReadOnlyList<GameResource> Files { get; }
    public RawGameSource(string directory)
    {
        root = Path.GetFullPath(directory) + Path.DirectorySeparatorChar;
        var manifest = JsonSerializer.Deserialize<RawManifest>(File.ReadAllText(Path.Combine(root, "openspira-ps2.json")));
        if (manifest?.Format != 1 || manifest.Profile?.Game != "FFX") throw new InvalidDataException("Expected OpenSpira PS2 raw manifest format 1 / FFX.");
        Profile = manifest.Profile;
        entries = manifest.Files.ToDictionary(f => f.Id);
        foreach (var e in entries.Values) Resolve(e.Path);
        Files = entries.Values.Select(e => new GameResource(new(e.Id), e.Size, e.Module, e.Offset, e.Compressed)).ToArray();
    }
    string Resolve(string relative)
    {
        if (Path.IsPathRooted(relative)) throw new InvalidDataException("Raw path must be relative.");
        string full = Path.GetFullPath(Path.Combine(root, relative));
        if (!full.StartsWith(root, StringComparison.OrdinalIgnoreCase)) throw new InvalidDataException("Raw path escapes source directory.");
        // Reject reparse points, including the root, so a manifest cannot redirect reads outside its source.
        for (var p = new FileInfo(full) as FileSystemInfo; p != null; p = p is FileInfo fi ? fi.Directory : ((DirectoryInfo)p).Parent)
        {
            if (p.Exists && (p.Attributes & FileAttributes.ReparsePoint) != 0) throw new InvalidDataException("Raw source contains a reparse point.");
            if (p.FullName.Equals(root.TrimEnd(Path.DirectorySeparatorChar), StringComparison.OrdinalIgnoreCase)) break;
        }
        return full;
    }
    public byte[] Read(GameFileId id)
    {
        if (!entries.TryGetValue(id.Value, out var entry)) throw new FileNotFoundException($"Missing raw PS2 ID {id.Value}.");
        byte[] bytes = File.ReadAllBytes(Resolve(entry.Path));
        if (bytes.LongLength != entry.Size || !Convert.ToHexString(SHA256.HashData(bytes)).Equals(entry.Sha256, StringComparison.OrdinalIgnoreCase)) throw new InvalidDataException($"Raw resource {id.Value} failed size/hash validation.");
        return bytes;
    }
    public void Dispose() { }
}
