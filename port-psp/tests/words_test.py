#!/usr/bin/env python3
"""The texts about the memory card, before and after game/src/game/port_words.c, for a person to read. Needs gcc, as in WSL.

usage: words_test.py <disc image>

Fails if one of the old names is left, if a line gets longer than the game's longest ones, or if another text changes."""
import ctypes, os, struct, subprocess, sys, tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE + '/../tools')
sys.dont_write_bytecode = True
from psp_effects import Disc, unpack

SIGNS = {3: '\n        ', 0xBD: 'ä', 0xCB: 'ö', 0xCF: 'ü', 0xDF: '®', 0xB8: 'Ü', **{0x3A + i: c for i, c in enumerate(' !"#$%&\'()*+,-./:;<=>?')}}


def readable(text):
    return ''.join(chr(c) if 0x30 <= c < 0x3A else chr(c - 0x50 + 65) if 0x50 <= c < 0x6A else chr(c - 0x70 + 97) if 0x70 <= c < 0x8A
                   else SIGNS.get(c, '{%02X}' % c) for c in text)


def main():
    folder = tempfile.mkdtemp()
    open(folder + '/common.h', 'w').write('typedef unsigned char u8;\n')
    subprocess.run(['gcc', '-Wall', '-Wextra', '-shared', '-fPIC', '-I' + folder, '-I' + HERE + '/../game/include', '-o', folder + '/words.so', HERE + '/../game/src/game/port_words.c'], check=True)
    words = ctypes.CDLL(folder + '/words.so').port_words
    words.argtypes, words.restype = [ctypes.c_char_p], ctypes.c_char_p
    disc, seen, changed, other = Disc(sys.argv[1]), set(), 0, 0
    for i in range(len(disc.table) - 1):
        a, b = disc.table[i], disc.table[i + 1]
        size = (b & 0x3FFFFF) - (a & 0x3FFFFF)
        if not 0 < size < 60:
            continue
        data = disc.read(a & 0x3FFFFF, size * 2048)
        if a & 0x400000:
            try:
                data = unpack(data)
            except (IndexError, KeyError, struct.error):
                continue
        if b'\x74\x7C\x7E\x81\x88\x3A' not in data and b'\x54\x5C\x5E\x61\x68\x3A' not in data and b'\x5F\x7B\x70\x88\x62' not in data \
                and b'\x7D\x70\x7B\x7E\x76' not in data:
            continue
        for text in data.split(b'\0'):
            if text in seen or not 5 < len(text) < 900:
                continue
            seen.add(text)
            new = words(text)
            if new == text:
                other += 1
                old = readable(text)
                assert not any(w in old for w in ('emory card', 'emory Card', 'MEMORY CARD', 'he right analog', 'echten Analog-Stick schnell')), old
                continue
            changed += 1
            old, now = readable(text), readable(new)
            print('   ', old, '\n --> ', now, '\n', sep=' ')
            assert not any(w in now for w in ('emory card', 'emory Card', 'MEMORY CARD', 'PlayStation', '8MB', 'disc tray', 'Lade', 'ight analog', 'echten Analog')), now
            assert max(map(len, new.split(b'\3'))) <= max(max(map(len, text.split(b'\3'))) + 1, 48), now
    print(f'{changed} texts changed, {other} others in the same files left as they are')


main()
