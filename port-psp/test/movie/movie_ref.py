"""Compares the port's movie decoder with the C# decoder (src/OpenSpira.PS2/Ps2FfxMovieDecoder.cs), picture by picture.
py -3 test/movie/movie_ref.py <iso> <folder for large files> [movie:first:count | sound:movie ...]

Two references: the C# decoder as it is, and a copy with the two rules of the game's own motion compensation that it does not have
(SaMovAddMotionPrediction, SaMovFillBlackMacroblock): color planes move by whole pixels, places outside of the picture have Y = 0."""
import os, re, subprocess, sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "../../.."))

def replace(text, old, new):
    if old not in text:
        sys.exit("the C# decoder has changed: " + old)
    return text.replace(old, new)

def main():
    iso, work = sys.argv[1], os.path.abspath(sys.argv[2])
    project = os.path.join(work, "ref")
    os.makedirs(project, exist_ok=True)
    ps2 = os.path.join(ROOT, "src", "OpenSpira.PS2")
    for name in ("Ps2FfxMovie.cs", "Ps2FfxMovieDecoder.cs"):
        text = open(os.path.join(ps2, name), encoding="utf-8-sig").read()
        text = replace(text, "namespace OpenSpira.PS2;", "using OpenSpira.PS2;\nnamespace GameMotion;")
        if "Decoder" in name:
            text = replace(text, "Y.AsSpan().Fill(16)", "Y.AsSpan().Fill(0)")
            text = replace(text, "halfX=vectorX&1,halfY=vectorY&1", "halfX=0,halfY=0")
        open(os.path.join(project, name), "w", encoding="utf-8").write(text)
    source = open(os.path.join(HERE, "movie_ref.cs"), encoding="utf-8").read()
    open(os.path.join(project, "Program.cs"), "w", encoding="utf-8").write(source)
    open(os.path.join(project, "ref.csproj"), "w", encoding="utf-8").write(
        '<Project Sdk="Microsoft.NET.Sdk"><PropertyGroup><OutputType>Exe</OutputType><TargetFramework>net10.0</TargetFramework>'
        "<Nullable>disable</Nullable><ImplicitUsings>enable</ImplicitUsings><AllowUnsafeBlocks>true</AllowUnsafeBlocks></PropertyGroup><ItemGroup>"
        f'<ProjectReference Include="{os.path.join(ps2, "OpenSpira.PS2.csproj")}" /></ItemGroup></Project>')
    sys.exit(subprocess.run(["dotnet", "run", "-c", "Release", "-v", "q", "-p:RunAnalyzers=false", "-p:WarningLevel=0", "--project", project, "--", iso, work, HERE] + sys.argv[3:]).returncode)

main()
