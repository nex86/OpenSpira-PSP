// Runtime adapter. No HD lookup, registry access, name-list executable or toolkit cache.
namespace FFXToolkit.Core.Ps2;
public static class Ps2Names
{
    public sealed class Result
    {
        public string Source { get; set; }
        public string[] Path { get; set; }
        public string[] How { get; set; }
        public long[] Size { get; set; }
        public string[] Type { get; set; }
        public bool[] Opaque { get; set; }
    }
    public static Result Resolve(Ps2Disc d) => new()
    {
        Source = "PS2 numeric file IDs; no external naming data",
        Path = new string[d.Table.Files], How = Enumerable.Repeat("unnamed", d.Table.Files).ToArray(),
        Size = Enumerable.Repeat(-1L, d.Table.Files).ToArray(), Type = new string[d.Table.Files], Opaque = new bool[d.Table.Files]
    };
}
