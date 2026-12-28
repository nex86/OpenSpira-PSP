"""Runs the decoder with its VFPU code in PPSSPP and compares the pictures with those of the C version on the PC.
py -3 test/movie/movie_psp.py <PPSSPP folder> <folder for large files, with movie<n>.bin from movie_ref.py> <movie:first:count>
The times are the emulator's: it counts instructions, not the PSP's waiting for memory and for results."""
import os, shutil, struct, subprocess, sys, time

HERE = os.path.dirname(os.path.abspath(__file__))
WSL = ["wsl.exe", "-d", "Ubuntu-24.04", "--exec", "bash", "-c"]

def wsl(path):
    return "/mnt/" + path[0].lower() + path[2:].replace("\\", "/")

def main():
    emulator, work = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2])
    movie, first, count = (int(x) for x in sys.argv[3].split(":"))
    game = os.path.join(emulator, "memstick", "PSP", "GAME", "MOVIETEST")
    os.makedirs(game, exist_ok=True)
    subprocess.run(WSL + [f"cd '{wsl(HERE)}' && make -s OUT='{wsl(work)}'"], check=True)
    shutil.copy(os.path.join(work, "EBOOT.PBP"), game)
    index = open(os.path.join(work, f"movie{movie}.bin.index"), "rb").read()
    sizes = [x for x, in struct.iter_unpack("<I", index[128:len(index) & ~3])]
    sizes = sizes[:sizes.index(0)]
    with open(os.path.join(work, f"movie{movie}.bin"), "rb") as f:
        while True:     # from an intra picture on
            f.seek(sum(sizes[:first]))
            if f.read(9)[8] == 0:
                break
            first -= 1
        f.seek(sum(sizes[:first]))
        sizes = sizes[first:first + count]
        data = f.read(sum(sizes))
    index = index[:128] + struct.pack("<%dI" % (len(sizes) + 1), *sizes, 0)
    for name in ("movie.bin", os.path.join(game, "movie.bin")):
        open(os.path.join(work, name), "wb").write(data)
    for name in ("movie.idx", os.path.join(game, "movie.idx")):
        open(os.path.join(work, name), "wb").write(index)
    done = os.path.join(game, "done.txt")
    if os.path.exists(done):
        os.remove(done)
    p = subprocess.Popen([os.path.join(emulator, "PPSSPPWindows64.exe"), os.path.join(game, "EBOOT.PBP")])
    end = time.time() + 90
    while time.time() < end and not os.path.exists(done):
        time.sleep(0.5)
    time.sleep(1)
    p.kill()
    p.wait()
    if not os.path.exists(done):
        sys.exit("the program did not come to its end")
    subprocess.run(WSL + [f"cd '{wsl(work)}' && ./movie_test movie.bin movie.idx 0 {count} pictures.yuv"], check=True)
    times = [[int(x) for x in line.split()] for line in open(done)]
    ours, pc = open(os.path.join(game, "pictures.bin"), "rb"), open(os.path.join(work, "pictures.yuv"), "rb")
    worst, different, total, failed = 0, 0, 0, sum(t[4] != 0 for t in times)
    at = 0
    for size in sizes:
        w, h = data[at + 11] * 16, data[at + 12] * 16
        at += size
        for pw, ph in ((w, h), (w // 2, h // 2), (w // 2, h // 2)):
            blocks, rows = ours.read(pw * ph), pc.read(pw * ph)
            lines = bytearray(pw * ph)
            for i in range(0, pw * ph, 16):     # the GE's blocks of 16 x 8
                block, y, x = i >> 7, (i >> 4) & 7, 0
                to = ((block // (pw // 16)) * 8 + y) * pw + block % (pw // 16) * 16
                lines[to:to + 16] = blocks[i:i + 16]
            total += pw * ph
            if lines != rows:
                for a, b in zip(lines, rows):
                    if a != b:
                        different += 1
                        worst = max(worst, abs(a - b))
    print(f"movie {movie}, pictures {first}..{first + len(sizes) - 1}: {failed} failed, max difference {worst}, {different} of {total} values different")
    for kind, name in ((0, "intra"), (1, "predicted")):
        t = [x[2] for x in times if x[1] == kind]
        if t:
            print(f"{name}: {len(t)} pictures, {sum(t) / len(t) / 1000:.2f} ms average, {max(t) / 1000:.2f} ms most")

main()
