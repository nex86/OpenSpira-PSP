"""An independent reader for PS2 memory card images with ECC (8 MB, 528 bytes a page), used by test_mc.py.
   python3 ps2card.py <image>...   checks the images and lists their files"""
import struct
import sys

PAGE, RAW, END, LINK = 512, 528, 0xFFFFFFFF, 0x80000000


class Bad(Exception):
    pass


def ecc(data):
    """A Hamming code over 1024 bits: the XOR of the numbers of all set bits, and of their complements, all inverted."""
    odd = even = 0
    for i, v in enumerate(data):
        if v:
            for bit in range(8):
                if v >> bit & 1:
                    odd ^= i << 3 | bit
                    even ^= (i << 3 | bit) ^ 0x3FF
    return bytes([(even & 7 | (odd & 7) << 4) ^ 0x77, even >> 3 ^ 0x7F, odd >> 3 ^ 0x7F])


class Entry:
    def __init__(self, raw):
        self.mode, self.unused, self.length = struct.unpack_from('<HHI', raw)
        self.created, self.modified = raw[8:16], raw[24:32]
        self.cluster, self.entry = struct.unpack_from('<II', raw, 16)
        self.name = raw[64:96].split(b'\0')[0].decode('latin1')
        self.rest = raw[96:]


class Card:
    def __init__(self, image):
        self.image, self.checked = image, set()
        if len(image) != 16384 * RAW:
            raise Bad(f'size {len(image)}')
        s = self.page(0) # page 1 may hold anything
        if s[:28] != b'Sony PS2 Memory Card Format ':
            raise Bad('not formatted')
        page, pages, block, _, self.clusters, self.first, self.end, self.root = struct.unpack_from('<HHHHIIII', s, 0x28)
        self.limit = struct.unpack_from('<I', s, 0x170)[0]
        if (page, pages, block, self.clusters, self.root) != (512, 2, 16, 8192, 0):
            raise Bad('superblock')
        tables = [c for c in struct.unpack_from('<32I', s, 0x50) if c]
        fat = [f for t in tables for f in struct.unpack('<256I', self.cluster(t)) if f != END]
        self.fat = [n for f in fat for n in struct.unpack('<256I', self.cluster(f))]
        self.owner, self.files, self.folders = {}, {}, {}
        root = Entry(self.cluster(self.first)[:512])
        self.walk('', 0, root.length, None, None)
        lost = [n for n in range(self.limit) if self.fat[n] & LINK and n not in self.owner]
        if lost:
            raise Bad(f'clusters without an owner: {lost[:8]}')
        self.free = self.limit - len(self.owner)

    def page(self, p):
        raw = self.image[p * RAW:p * RAW + RAW]
        if p not in self.checked and raw != b'\xFF' * RAW:
            self.checked.add(p)
            for i in range(4):
                if ecc(raw[i * 128:i * 128 + 128]) != raw[PAGE + i * 3:PAGE + i * 3 + 3]:
                    raise Bad(f'ECC of page {p}')
            if raw[PAGE + 12:] != bytes(4):
                raise Bad(f'spare bytes of page {p}')
        return raw[:PAGE]

    def cluster(self, n): return self.page(2 * n) + self.page(2 * n + 1)

    def chain(self, n, name):
        out = []
        while n != END:
            n &= ~LINK
            if n >= self.end or n in self.owner or not self.fat[n] & LINK:
                raise Bad(f'chain of {name} at {n}, owner {self.owner.get(n)}')
            self.owner[n] = name
            out.append(self.cluster(self.first + n))
            n = self.fat[n]
        return b''.join(out)

    def walk(self, path, cluster, count, parent, index):
        raw = self.chain(cluster, path + '/')
        if len(raw) != (count + 1) // 2 * 1024:
            raise Bad(f'{path}/ has {count} entries in {len(raw)} bytes')
        entries = [Entry(raw[i * 512:i * 512 + 512]) for i in range(count)]
        if [e.name for e in entries[:2]] != ['.', '..']:
            raise Bad(f'{path}/ begins with {[e.name for e in entries[:2]]}')
        if parent is not None and (entries[0].cluster, entries[0].entry) != (parent, index):
            raise Bad(f'"." of {path}/')
        names = set()
        for i, e in enumerate(entries[2:], 2):
            if not e.mode & 0x8000:
                continue
            if e.name in names or not e.name:
                raise Bad(f'name {path}/{e.name}')
            names.add(e.name)
            if e.mode & 0x20:
                self.folders[f'{path}/{e.name}'] = e
                self.walk(f'{path}/{e.name}', e.cluster, e.length, cluster, i)
            else:
                data = self.chain(e.cluster, f'{path}/{e.name}') if e.length or e.cluster != END else b''
                if (e.length + 1023) // 1024 * 1024 != len(data) and (e.length or len(data) > 1024):
                    raise Bad(f'{path}/{e.name}: {e.length} bytes in {len(data)}')
                e.data = data[:e.length]
                self.files[f'{path}/{e.name}'] = e


if __name__ == '__main__':
    for name in sys.argv[1:]:
        card = Card(open(name, 'rb').read())
        print(f'{name}: good, {card.free} KB free, {len(card.folders)} folders')
        for path, e in card.files.items():
            print(f'  {path} {e.length} mode {e.mode:04x}')
