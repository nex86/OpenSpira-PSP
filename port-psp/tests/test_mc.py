"""Tests of the port's memory card library on Linux or WSL, with cuts at every write.
   python3 test_mc.py [--card <a copy of a real card image>] [--empty <a card formatted by a PS2 or PCSX2>] [--quick]
   --part card, raw, psp, lists, rest, new, layout, tools or real: only this part, in a folder of its own, so that they can run at the same time"""
import argparse
import concurrent.futures
import os
import random
import re
import shutil
import struct
import subprocess
import sys
from ps2card import Bad, Card, RAW, ecc

HERE = os.path.dirname(os.path.abspath(__file__))
WORK = '/dev/shm/osp-mc-test'
BIN = WORK + '/mc_host'
NAME = 'BESCES-50492FF0906'
SAVE = 0x64F8
passed = 0


def check(good, what):
    global passed
    if not good:
        print('FAILED:', what)
        sys.exit(1)
    passed += 1


def equal(got, want, what):
    check(got == want, f'{what}\n  got  {got}\n  want {want}')


class Place:
    """A program folder with settings for one mode."""
    def __init__(self, mode, name=None):
        self.mode = mode
        self.top = f'{WORK}/{name or mode}'
        self.dir = self.top + '/PSP/GAME/OPENSPIRA/'
        shutil.rmtree(self.top, ignore_errors=True)
        for d in ('memorycards', 'saves', 'config'):
            os.makedirs(self.dir + d)
        os.makedirs(self.top + '/PSP/SAVEDATA')
        open(self.dir + 'config/settings.ini', 'w').write(f'# test\nsave_mode={mode}\n')
        icon = b'\x89PNG' + bytes(range(256)) * 9
        open(self.dir + 'EBOOT.PBP', 'wb').write(struct.pack('<4sI8I', b'\0PBP', 0x10000, 40, 60, *[60 + len(icon)] * 6) + b's' * 20 + icon + b'rest')
        self.icon = icon

    def run(self, *command, cut=0, kind=0, binary=None):
        # the saves of the PSP lie at the top of the device, which is "." here
        r = subprocess.run([binary or BIN, './PSP/GAME/OPENSPIRA/', str(cut), str(kind)] + [str(c) for c in command], cwd=self.top, capture_output=True, text=True, timeout=60)
        self.log = r.stderr
        if r.returncode == 42:
            return None
        check(r.returncode == 0, f'{command}: exit {r.returncode}\n{r.stdout}{r.stderr}')
        return r.stdout.splitlines()

    def copy(self, name):
        other = object.__new__(Place)
        other.mode, other.icon, other.top = self.mode, self.icon, f'{WORK}/{name}'
        other.dir = other.top + '/PSP/GAME/OPENSPIRA/'
        shutil.rmtree(other.top, ignore_errors=True)
        shutil.copytree(self.top, other.top)
        return other

    def image(self, n=1): return self.dir + f'memorycards/Mcd{n:03}.ps2'
    def card(self, n=1): return Card(open(self.image(n), 'rb').read())
    def erased(self): open(self.image(), 'wb').write(b'\xff' * (16384 * 528)) # as a new card of a PS2

    def save_file(self, slot):
        if self.mode == 'raw':
            return f'{self.dir}saves/SCES-50492/ffx_{slot + 1:03}'
        return f'{self.top}/PSP/SAVEDATA/OPSP00001SCES50492{slot + 1:03}/BESCES-50492FF{90600 + slot:06}'

    def content(self, slot):
        if self.mode == 'card':
            f = self.card().files.get(f'/{NAME}{slot:02}/{NAME}{slot:02}')
            return f and f.data
        path = self.save_file(slot)
        return open(path, 'rb').read() if os.path.exists(path) else None

    def left(self):
        return [os.path.join(d, f) for d, _, files in os.walk(self.top) for f in files if '~' in f]


def make(seed):
    """a save file as mc_host.c makes it, except the first 0x20 bytes"""
    x, out = (seed * 2654435761 + 12345) & 0xFFFFFFFF, bytearray()
    for _ in range(SAVE):
        x = (x ^ x << 13) & 0xFFFFFFFF
        x ^= x >> 17
        x = (x ^ x << 5) & 0xFFFFFFFF
        out.append(x >> 11 & 0xFF)
    return struct.pack('<I', seed) + bytes(out[4:])


def seed_of(data): return None if data is None else struct.unpack_from('<I', data)[0]


def sfo(data):
    magic, version, keys, values, n = struct.unpack_from('<5I', data)
    check((magic, version) == (0x46535000, 0x101), 'SFO header')
    out = {}
    for i in range(n):
        key, kind, size, room, at = struct.unpack_from('<HHIII', data, 0x14 + i * 16)
        name = data[keys + key:data.index(b'\0', keys + key)].decode()
        raw = data[values + at:values + at + size]
        check(len(raw) == size <= room and values + at + room <= len(data), 'SFO value ' + name)
        out[name] = raw[:-1].decode() if kind == 0x204 else struct.unpack('<I', raw)[0] if kind == 0x404 else raw
    check(list(out) == sorted(out), 'SFO order')
    return out


def basic(mode):
    p = Place(mode)
    if mode == 'card':
        equal(p.run('info', 0, 'info', 0, 'dir', '/*', 1, 'save', 0, 1), ['-1 type 2 free 8000 format 1', '0 type 2 free 8000 format 1', '0', '0'], 'a missing card is made')
        check(p.card().free == 8000 - 64, 'free')
        p.erased()
        equal(p.run('info', 0, 'info', 0, 'dir', '/*', 1, 'save', 0, 1), ['-2 type 2 free 0 format 0', '0 type 2 free 0 format 0', '-2', '-2'], 'an erased card')
        equal(p.run('format', 'info', 0, 'info', 0), ['0', '-1 type 2 free 8000 format 1', '0 type 2 free 8000 format 1'], 'format')
        check(p.card().free == 8000, 'free')
    else:
        equal(p.run('info', 0, 'info', 0), ['-1 type 2 free 71928 format 1', '0 type 2 free 71928 format 1'], 'info')  # room for all rows
    equal(p.run('info', 1)[0], '-11 type 0 free 0 format 0', 'no card in slot 2')
    equal(p.run('load', 0, 'dir', f'/{NAME}00/{NAME}00', 1), ['-4', '-4'], 'nothing there')
    equal(p.run('save', 0, 11, 'load', 0, 'save', 5, 12, 'load', 5, 'load', 0), ['0', '11', '0', '12', '11'], 'save and load')
    out = p.run('load', 0, 'load', 5, 'load', 1, 'dir', f'/{NAME}??', 1, 'dir', f'/{NAME}05/*', 4)
    check(out[:3] == ['11', '12', '-4'], 'load after a restart')
    check([l.split()[0] for l in out[3:] if ' ' in l and l[0] == 'B' and l.split()[1] == '0'] == [NAME + '00', NAME + '05'], 'list')
    check(f'{NAME}05 {SAVE} 8497' in '\n'.join(out), 'size and mode of the save')
    equal(p.run('save', 5, 13, 'load', 5, 'load', 0), ['0', '13', '11'], 'overwrite')
    equal(p.run('open', f'/{NAME}05/{NAME}05', 1, 'seek', 0, 0x3D50, 0, 'read', 0, 4, 'seek', 0, -8, 1, 'seek', 0, -4, 2, 'read', 0, 100,
                'close', 0, 'close', 0, 'read', 7, 4)[1::1][:1], ['15696'], 'seek')
    check(len(p.content(5)) == SAVE and not p.left(), 'nothing left over')
    # names and handles
    equal(p.run('open', '/none/none', 1, 'open', '/', 1, 'open', '/a?', 0x202, 'mkdir', f'/{NAME}05'), ['-4'] * 4, 'missing')
    f = f'/{NAME}00/{NAME}00'
    equal(p.run('open', f, 1, 'open', f, 1, 'open', f, 1, 'open', f, 1, 'close', 1, 'open', f, 1, 'put', 0, 'x'), ['0', '1', '2', '-7', '0', '1', '-5'], 'three handles')
    check(p.run('chdir', f'/{NAME}00', 'open', f'{NAME}00', 1, 'open', f'../{NAME}05/./{NAME}05', 1, 'chdir', '..', 'chdir', 'none') ==
          [f'/{NAME}00 0', '0', '1', '/ 0', '/ -4'] or mode != 'card', 'folders')
    equal(p.run('delete', '/none', 'delete', f'/{NAME}05', 'delete', f)[:2], ['-4', '-6'], 'delete')
    equal(p.run('load', 0, 'load', 5), ['-4', '13'], 'after delete')
    if mode == 'card':
        out = p.run('mkdir', '/a', 'mkdir', '/a', 'write', '/a/f', 5000, 3, 'verify', '/a/f', 5000, 3, 'rename', '/a/f', 'g', 'verify', '/a/g', 5000, 3,
                    'rename', '/a/g', 'x/y', 'space', '/a', 'write', '/a/h', 10, 4, 'delete', '/a/g', 'space', '/a', 'delete', '/a/h', 'delete', '/a',
                    'write', '/r', 0, 1, 'verify', '/r', 0, 1, 'delete', '/r', 'attributes', f'/{NAME}05', '8427', 'info', 0)
        check(out[:-1] == ['0', '-4', '0', '0', '0', '0', '-4', '1', '0', '0', '1', '0', '0', '0', '0', '0', '0'], f'files {out}')
        c = p.card()
        check(sorted(c.folders) == [f'/{NAME}00', f'/{NAME}05'] and int(out[-1].split()[4]) == c.free, 'after delete')
        equal(p.run('open', '/w', 0x202, 'put', 0, 'abc', 'seek', 0, 1, 0, 'put', 0, 'X', 'flush', 0, 'open', '/w', 1, 'close', 0, 'open', '/w', 1,
                    'read', 0, 9), ['0', '3', '1', '1', '0', '-5', '0', '0', '61586300 3'], 'write twice')
        check(p.run('write', '/huge', 300 * 1024, 1, 'load', 5) == ['-3', '13'] and 'more than 253 KB' in p.log, 'too much at once')
        p.card()
    if mode == 'psp':
        folder = os.path.dirname(p.save_file(5))
        s = sfo(open(folder + '/PARAM.SFO', 'rb').read())
        check(s['CATEGORY'] == 'MS' and s['SAVEDATA_DIRECTORY'] == os.path.basename(folder) and s['SAVEDATA_TITLE'] == '[06] 13'
              and s['SAVEDATA_DETAIL'] == '%08x\n%08x' % struct.unpack('<I25836xI', p.content(5)[4:]) and s['TITLE'] == 'FINAL FANTASY X', f'PARAM.SFO {s}')
        check(open(folder + '/ICON0.PNG', 'rb').read() == p.icon, 'ICON0.PNG')
        check(sorted(os.listdir(p.top + '/PSP/SAVEDATA')) == ['OPSP00001SCES50492006'], 'folders')
        pictures = lambda *n: [open(os.path.dirname(p.save_file(i)) + '/ICON0.PNG', 'rb').read() for i in n]
        equal(p.run('picture', 'one', 'save', 5, 13, 'picture', 'another', 'save', 7, 14, 'load', 5, 'load', 7), ['0', '0', '13', '14'], 'with a picture')
        check(pictures(5, 7) == [b'one', b'another'], 'pictures of the game')
        os.remove(os.path.dirname(p.save_file(7)) + '/ICON0.PNG')
        equal(p.run('info', 0, 'picture', 'new', 'load', 7, 'delete', f'/{NAME}07/{NAME}07', 'delete', f'/{NAME}07')[1:2], ['14'], 'a lost picture')
        check(pictures(5) == [b'one'], 'the picture stays')
    print(f'{mode}: commands good')
    return p


def raw_layout():
    p = Place('raw', 'layout')
    d = p.dir + 'saves/SCES-50492/'
    os.makedirs(d + 'BESCES-50492FF090606')

    def put(name, seed):
        open(d + name, 'wb').write(make(seed))
    # the rules of the C# version: ffx_NNN first, then the names of a card, the rest in free slots
    put('ffx_003', 3); put('FFX_100', 100); put('ffx_0012', 9); put('ffx_1000', 1000); put('ffx_499', 499); put('readme.txt', 9)
    put('BESCES-50492FF090602', 30); put('BESCES-50492FF090604', 5); put('BESCES-50492FF090700', 101)
    put('BESCES-50490FF090607', 9); put('BESCES-50492FF090606/BESCES-50492FF090606', 7); put('ffx_000', 40)
    out = p.run('rows', 'load', 0, 'load', 1, 'load', 2, 'load', 4, 'load', 6, 'load', 99, 'load', 100, 'load', 498, 'load', 3)
    check(out[0] == '500: 0 1 2 3 4 6 99 100 498' and out[1:] == ['40', '1000', '3', '5', '7', '100', '101', '499', '30'], f'names {out}')
    os.remove(d + 'ffx_1000')
    out = p.run('rows', 'save', 1, 55, 'save', 6, 56, 'save', 499, 57, 'save', 3, 58, 'rows')
    check(out[-1] == '500: 0 1 2 3 4 6 99 100 498 499', f'new names {out}')
    names = {n: seed_of(open(os.path.join(d, n), 'rb').read()) for n in os.listdir(d) if os.path.isfile(d + n)}
    check(names['BESCES-50492FF090602'] == 55 and names['ffx_500'] == 57 and names['ffx_004'] == 58 and 'ffx_002' not in names
          and 'ffx_007' not in names, f'files keep their names {names}')
    check(seed_of(open(d + 'BESCES-50492FF090606/BESCES-50492FF090606', 'rb').read()) == 56, 'file in a folder')
    open(d + 'ffx_020', 'wb').write(bytes(0x6900))
    equal(p.run('save', 19, 5, 'dir', f'/{NAME}19/{NAME}19', 1)[:2], ['-5', f'{NAME}19 26880 8497 0000-00-00'], 'a save of the HD Remaster stays')
    print('raw: names and slots good')


def tree(top):
    return {os.path.relpath(os.path.join(d, f), top): open(os.path.join(d, f), 'rb').read() for d, _, files in os.walk(top) for f in files}


def head(seed, size=SAVE):
    """a save with the version that the list wants"""
    return make(seed)[:0x1D] + b'\1' + make(seed)[0x1E:size]


def regions_raw():
    """Saves of other releases: with the setting they are in the lists for loading, and nothing ever changes them."""
    p = Place('raw', 'regions')
    saves = p.dir + 'saves/'
    own, intl, usa = (saves + s + '/' for s in ('SCES-50492', 'SLPS-25088', 'SLUS-20312'))
    for d in (own, intl, usa, saves + 'SCES-50490', saves + 'SLUS-20672', saves + 'backup'):
        os.makedirs(d, exist_ok=True)

    def put(name, seed, size=SAVE):
        open(name, 'wb').write(head(seed, size))
    put(own + 'ffx_001', 1); put(own + 'ffx_003', 3); put(own + 'BISLPS-25088FF090603', 104)  # in the disc's own folder, too
    for i in range(8):
        put(f'{intl}BISLPS-25088FF{90600 + i:06}', 200 + i)
    put(intl + 'ffx_020', 220); put(usa + 'BASLUS-20312FF090650', 350); put(usa + 'BASLUS-20312FF090651', 351, 100)
    put(saves + 'SLUS-20672/BASLUS-20672FF101000', 9); put(saves + 'backup/ffx_100', 9)
    os.makedirs(usa + 'BASLUS-20312FF090652'); put(usa + 'BASLUS-20312FF090652/BASLUS-20312FF090652', 352)
    before = tree(saves)
    equal(p.run('rows', 'heads'), ['99: 0 2', '1 3 good 2 damaged 0'], 'without the setting')
    out = p.run('regions', 1, 'rows', 'heads', 'rows', 'load', 0, 'load', 2, 'load', 3, 'load', 1, 'load', 50, 'load', 52, 'load', 19, 'savelist', 'heads', 'load', 1)
    equal(out[0], '99: 0 1 2 3 4 5 6 7 8 9 10 19 50 52', 'all releases')
    equal(out[1].split(' good ')[1], '14 damaged 0', 'their heads')
    equal(sorted(map(int, out[1].split(' good ')[0].split())), sorted([1, 3, 104, 220, 350, 352] + list(range(200, 208))), 'each once')
    equal(out[3:10], ['1', '3', '104', '201', '350', '352', '220'], 'loading')
    equal(out[10:], ['99: 0 2', '1 3 good 2 damaged 0', '-4'], 'the list for saving has only its own')
    check(tree(saves) == before, 'reading changes nothing')
    # saving where the list for loading had one of another release, without a new list and with it
    p.run('regions', 1, 'rows', 'save', 3, 77, 'load', 3, 'savelist', 'save', 5, 78, 'load', 5)
    after = tree(saves)
    check(seed_of(after.pop('SCES-50492/ffx_004')) == 77 and seed_of(after.pop('SCES-50492/ffx_006')) == 78 and after == before, 'saving leaves them as they are')
    p.run('regions', 1, 'rows', 'delete', f'/{NAME}07', 'delete', f'/{NAME}07/{NAME}07')
    after = tree(saves)
    check(all(after.get(n) == before[n] for n in before), 'they cannot be deleted')
    # 500 rows at the most: the disc's own are all there
    for i in range(480):
        put(f'{own}ffx_{i + 1:03}', i)
    for i in range(108):
        put(f'{intl}BISLPS-25088FF{90600 + i:06}', 1000 + i)
    out = p.run('regions', 1, 'rows', 'heads', 'savelist', 'load', 479)
    row = out[0].split(' ')
    equal((row[0], len(row) - 1), ('500:', 500), 'the limit')
    check('good 500 damaged 0' in out[1] and out[1].split()[:480] == [str(i) for i in range(480)] and 'only the first 500' in p.log, f"the disc's own first {out[1][:200]}")
    equal((out[2].split(' ')[0], out[3]), ('481:', '479'), 'a free row after the last')
    for i in range(480, 530):
        put(f'{own}ffx_{i + 1:03}', i)
    out = p.run('savelist', 'save', 499, 5, 'load', 499)
    equal((out[0].split(' ')[0], out[1:]), ('500:', ['0', '5']), 'no more rows')
    check(len(os.listdir(own)) == 531, 'and no file is lost')
    print('raw: saves of other releases good')


def regions_psp():
    p = Place('psp', 'regions-psp')
    p.run('info', 0, 'list', 'save', 0, 21, 'list', 'save', 1, 22)
    top = p.top + '/PSP/SAVEDATA/'
    for slot, seed in ((0, 31), (2, 33)):  # as the same program with the other disc writes them
        name = f'OPSP00001SCES50490{slot + 1:03}'
        shutil.copytree(f'{top}OPSP00001SCES50492001', top + name)
        os.remove(top + name + '/DATA.BIN')
        os.rename(f'{top}{name}/{NAME}00', f'{top}{name}/BESCES-50490FF{90600 + slot:06}')
        open(f'{top}{name}/BESCES-50490FF{90600 + slot:06}', 'wb').write(make(seed))
    games = lambda: {n: data for n, data in tree(top).items() if '/BESCES' in n}
    before = games()
    equal(p.run('info', 0, 'list', 'load', 0, 0, 'list', 'load', 2, 0)[1:], ['21 in 0', '21 in 0'], 'without the setting')
    equal(p.run('info', 0, 'regions', 1, 'list', 'load', 2, 0)[1:], ['33 in 2'], 'of the other disc')
    check(games() == before, 'loading changes only the files for the system')
    equal(p.run('info', 0, 'regions', 1, 'list', 'load', 2, 0, 'list', 'save', 2, 44, 'load', 2)[1:], ['33 in 2', '44 in 2', '44'], 'the row is free for saving')
    after = games()
    check(all(after[n] == before[n] for n in before), 'saving leaves them as they are')
    print('psp: saves of the other disc good')


def regions_card(path):
    """a card with saves of all releases (--regions)"""
    p = Place('card', 'regions-card')
    before = open(path, 'rb').read()
    open(p.image(), 'wb').write(before)
    card = Card(before)
    names = sorted(f[1:] for f, e in card.folders.items() if re.fullmatch(r'/[A-Z]{6}-\d{5}FF0906\d\d', f))
    own = [n for n in names if n.startswith(NAME)]
    out = p.run('info', 0, 'info', 0, 'rows', 'regions', 1, 'rows', 'savelist')
    equal(out[2], out[4], 'the list for saving')
    equal(out[2].split(': ')[1].split(), [n[-2:].lstrip('0') or '0' for n in own], 'its own')
    rows = [int(r) for r in out[3].split(': ')[1].split()]
    equal(len(rows), min(len(names), 99), f'all of {len(names)}')
    found = [l.split() for l in p.run('info', 0, 'info', 0, 'regions', 1, 'rows', *sum((['sum', f'/{NAME}{r:02}/{NAME}{r:02}'] for r in rows), []))[3:]]

    def total(data):
        s = 1
        for v in data:
            s = (s * 31 + v) & 0xFFFFFFFF
        return f'{s:08x}'
    want = {total(card.files[f'/{n}/{n}'].data) for n in names}
    check({f[1] for f in found} <= want and all(int(f[0]) == SAVE for f in found), 'their contents')
    check(open(p.image(), 'rb').read() == before, 'reading changes nothing')
    print(f'card: {len(names)} saves of all releases, {len(own)} own, good')


def lists(quick):
    """save_mode=psp with the PSP's own lists (src/savedata.c): the system's file and the game's are cut in all ways, and the game's stays good."""
    p = Place('psp', 'lists')
    folder = lambda place, slot: os.path.dirname(place.save_file(slot))
    equal(p.run('info', 0, 'list', 'save', 0, 21, 'list', 'save', 1, 22, 'list', 'save', 1, 23, 'list', 'load', 0, 0, 'list', 'load', 1, 0, 'load', 1)[1:],
          ['21 in 0', '22 in 1', '23 in 1', '21 in 0', '23 in 1', '23'], 'save and load')
    check(p.content(1)[4] == 1 and p.content(1)[5:] == make(23)[5:], 'the save has its slot')
    check(not os.path.exists(p.dir + 'config/saving'), 'no mark is left')
    for name in ('DATA.BIN', 'PARAM.SFO'):  # from elsewhere: only the game's file
        os.remove(f'{folder(p, 1)}/{name}')
        equal(p.run('info', 0, 'list', 'load', 1, 0)[1:], ['23 in 1'], f'without {name}')
    open(f'{folder(p, 1)}/DATA.BIN', 'r+b').write(b'damaged')
    equal(p.run('info', 0, 'list', 'load', 1, 0)[1:], ['23 in 1'], 'a damaged file of the system')
    check(p.log.count(': -2') == 1, 'the player saw it once')
    os.remove(p.save_file(1))
    equal(p.run('info', 0, 'list', 'load', 1, 0, 'load', 1)[1:], ['23 in 1', '23'], "without the game's file")
    global passed
    runs = 0
    with concurrent.futures.ProcessPoolExecutor(4) as pool:
        for part in [pool.submit(list_kind, p, quick, slot, old, kind) for slot, old in ((1, 23), (2, None)) for kind in (0, 1, 2, 3, 4, 5, 6, 7, -1)]:
            r, good = part.result()
            runs += r
            passed += good
    print(f"psp: {runs} interrupted saves in the PSP's lists good")


def autosaves():
    """save_mode=psp: the folder 000 beside the others. A cut leaves the old one or the new one."""
    p = Place('psp', 'autosave')
    path = p.save_file(-1).replace('FF090599', 'FF090600')
    files = lambda place: sorted(os.listdir(os.path.dirname(path.replace(p.top, place.top))))
    names = ['BESCES-50492FF090600', 'ICON0.PNG', 'PARAM.SFO']
    equal(p.run('autosave', 41, 'list', 'load', -1, 0), ['0', '41 in 0'], 'the first one, before any other')
    equal(p.run('list', 'save', 0, 21, 'picture', 'new', 'autosave', 42), ['21 in 0', '0'], 'beside a save')
    check(files(p) == names and open(path, 'rb').read() == make(42)[:4] + b'\0' + make(42)[5:], 'the file')
    check(b'[-1] 42' in open(os.path.dirname(path) + '/PARAM.SFO', 'rb').read(), 'its title')
    equal(p.run('list', 'load', 0, 0, 'load', 0), ['21 in 0', '21'], 'the save beside it')
    equal(p.run('list', 'load', -1, 0, 'list', 'save', 0, 22, 'list', 'save', 1, 23, 'autosave', 43, 'list', 'load', -1, 0), ['42 in 1', '22 in 0', '23 in 1', '0', '43 in 2'], 'the order; it takes a free row')
    check(seed_of(open(path, 'rb').read()) == 43, 'never overwritten by the player')
    runs = 0
    for kind in (0, 1, 2, 3, 4, 5, 6, 7, -1):
        n = 0
        while True:
            n += 1
            t = p.copy('autocut')
            out = t.run('picture', 'x', 'autosave', 44, cut=n, kind=kind)
            runs += 1
            if kind >= 0 and out is not None:
                break
            failed = kind < 0 and int(re.search(r'changes (\d+)', t.log)[1]) >= n
            first = t.log
            after = t.run('info', 0, 'list', 'load', -1, 0, 'list', 'load', 0, 0, 'load', 1)[1:]
            check(after[0] in ('43 in 2', '44 in 2') and after[1:] == ['22 in 0', '23'], f'autosave, change {n}, kind {kind}: {after}\n{first}{t.log}')
            check(after[0] == '44 in 2' or 'autosave: written' not in first, f'autosave, change {n}, kind {kind}: reported as saved')
            check(not t.left(), f'autosave, change {n}, kind {kind}: left {t.left()}')
            equal(t.run('autosave', 45, 'list', 'load', -1, 0), ['0', '45 in 2'], f'autosave, change {n}, kind {kind}: again')
            if kind < 0 and not failed:
                break
    print(f'psp: the autosave, {runs} interrupted ones good')


def list_kind(p, quick, slot, old, kind):
    before, runs, n = passed, 0, 0
    while True:
        n += 1  # 1 = the mark: on a full stick there is none, and the player sees once that the system's file is damaged
        t = p.copy(f'list{slot}{kind}')
        out = t.run('info', 0, 'list', 'save', slot, 33, cut=n, kind=kind)
        runs += 1
        what = f'lists, slot {slot}, change {n}, kind {kind}'
        if kind >= 0 and out is not None:
            break
        failed = kind < 0 and int(re.search(r'changes (\d+)', t.log)[1]) >= n
        first = t.log
        u = t.copy(f'list{slot}{kind}b')
        after = u.run('info', 0, 'list', 'load', slot, 0, 'load', slot, 'list', 'load', 0, 0)
        now = None if after[2] == '-4' else int(after[2])
        check(now in (old, 33), f'{what}: {after}\n{first}{u.log}')
        check(after[1] == (f'{now} in {slot}' if now else after[1]) and after[3] == '21 in 0', f'{what}: {after}\n{first}{u.log}')
        check(not now or not re.search('dialog: load .*: -2', u.log) or n == 1 and kind < 0, f'{what}: the player saw an error\n{first}{u.log}')
        if out is not None and out[1] == f'33 in {slot}':
            check(now == 33, f'{what}: reported as saved\n{first}{u.log}')
        equal(t.run('info', 0, 'list', 'save', slot, 44, 'load', slot, 'list', 'load', slot, 0)[1:], [f'44 in {slot}', '44', f'44 in {slot}'], f'{what}: save again')
        check(not t.left() and not u.left(), f'{what}: left {t.left()} {u.left()}')
        if kind < 0 and not failed:
            break
    return runs, passed - before


def cuts(p, quick):
    """Every change of a file fails once: the power is off, or the stick is full."""
    p = p.copy('base')
    if p.mode == 'card':
        p.run('save', 0, 21)
        with_old = p.run('save', 1, 22)
    else:
        with_old = p.run('save', 0, 21, 'save', 1, 22)
    check(with_old[-1] == '0', 'base')
    global passed
    runs = 0
    with concurrent.futures.ProcessPoolExecutor(4) as pool: # a failed check ends its process, and with that this function
        for part in [pool.submit(cut_kind, p, quick, slot, old, kind) for slot, old in ((1, 22), (7, None)) for kind in (0, 1, 2, 3, 4, 5, 6, 7, -1)]:
            r, good = part.result()
            runs += r
            passed += good
    print(f'{p.mode}: {runs} interrupted saves good')


def cut_kind(p, quick, slot, old, kind):
    before, runs, n = passed, 0, 0
    random.seed()
    while True:
        n += 1 + (random.randrange(9) if quick else 0)
        t = p.copy(f'cut{slot}{kind}')
        out = t.run('save', slot, 33, cut=n, kind=kind)
        runs += 1
        what = f'{p.mode}, slot {slot}, change {n}, kind {kind}'
        if kind >= 0 and out is not None:
            break
        failed = kind < 0 and int(re.search(r'changes (\d+)', t.log)[1]) >= n
        after = t.run('info', 0, 'load', slot, 'load', 0, 'load', 1)
        now = None if after[1] == '-4' else int(after[1])
        check(now in (old, 33) and after[2] == '21', f'{what}: {after}\n{t.log}')
        check(slot == 1 or after[3] == '22', f'{what}: other save {after}')
        check(not t.left(), f'{what}: left {t.left()}')
        check(seed_of(t.content(slot)) == now, f'{what}: independent reader')
        if p.mode == 'card':
            c = t.card()
            check(len(c.folders[f'/{NAME}00'].name) and c.free == int(after[0].split()[4]), f'{what}: free')
            names = [f for f in c.files if f.startswith(f'/{NAME}{slot:02}/')]
            check(len(names) == (3 if now else 0), f'{what}: {names}')
        if p.mode == 'psp':
            for d in os.listdir(t.top + '/PSP/SAVEDATA'):
                check(sorted(os.listdir(f'{t.top}/PSP/SAVEDATA/{d}'))[1:] == ['ICON0.PNG', 'PARAM.SFO'], f'{what}: {d}')
        if out is not None and out[0] == '0':
            check(now == 33, f'{what}: reported as saved')
        if out is not None and out[0] != '0' and now == 33:
            check(old != 33, what)
        check(t.run('save', slot, 44, 'load', slot, 'load', 0) == ['0', '44', '21'], f'{what}: save again')
        if kind < 0 and not failed:
            break
    return runs, passed - before


def format_cuts():
    p = Place('card', 'format')
    p.erased()
    n = 0
    for kind in (0, 1, 2, 3, 4, 5):
        n = 0
        while n < 330:
            n += 1 if n < 70 else 40
            t = p.copy('cut')
            if t.run('format', cut=n, kind=kind) is not None:
                break
            state = t.run('info', 0, 'info', 0)[1]
            check(state.endswith('format 0') or t.card().free == 8000, f'format, change {n}, kind {kind}')
            check(t.run('format', 'save', 0, 5, 'load', 0) == ['0', '0', '5'], 'format again')
    # an image that was being made
    for kind in (0, 1, 2):
        for n in [1, 2, 3, 100, 250] + list(range(254, 500)):
            p = Place('card', 'new')
            done = p.run('info', 0, cut=n, kind=kind) is not None
            state = p.run('info', 0)[0]
            check(state in ('-1 type 2 free 8000 format 1', '-2 type 2 free 0 format 0') and os.path.getsize(p.image()) == 16384 * 528 and not p.left(), f'image, change {n}: {state}')
            check(state[1] == '1' and p.card().free == 8000 or p.run('format', 'save', 0, 5, 'load', 0) == ['0', '0', '5'], f'image, change {n}, again')
            if done:
                break
        check(done and n > 300, f'cuts: {n}')
    print('card: interrupted formatting good')


def times_away(image):
    for entry in (0, 528):
        for t in (8, 24):
            image[82 * 528 + entry + t:82 * 528 + entry + t + 8] = bytes(8)
        for q in range(12):
            image[82 * 528 + entry + 512 + q] = 0
    return image


def new_cards():
    """the launcher's "New memory card" beside a card with saves"""
    p = Place('card', 'newcard')
    equal(p.run('newcard'), ['0 Mcd001.ps2', 'Mcd001.ps2'], 'the first card')
    q = Place('card', 'byhand')
    q.erased()
    q.run('format')
    check(times_away(bytearray(open(p.image(), 'rb').read())) == times_away(bytearray(open(q.image(), 'rb').read())), 'as formatted by the game')
    p.run('save', 0, 7)
    before = open(p.image(), 'rb').read()
    for kind in range(6):
        for n in [1, 2, 3, 100, 250] + list(range(254, 500, 1 if kind < 2 else 7)):
            t = p.copy('cut')
            done = t.run('newcard', cut=n, kind=kind) is not None
            check(open(t.image(), 'rb').read() == before, f'new card, change {n}, kind {kind}: the other card changed')
            out = t.run('newcard')
            check(out[0] in ('0 Mcd002.ps2', '0 Mcd003.ps2'), f'new card, change {n}, kind {kind}: {out}')
            check(t.card(int(out[0][5:8])).free == 8000 and open(t.image(), 'rb').read() == before, f'new card, change {n}, kind {kind}')
            if done:
                break
        check(done, f'new card: {n} changes, kind {kind}')
    # the first number that is free; what is no card is not in the list; a journal alone belongs to a card that was moved away
    t = p.copy('cut')
    open(t.image(2), 'wb').write(b'x' * 1000)
    open(t.image(3) + '~journal', 'wb').write(b'x')
    os.makedirs(t.image(5))
    equal(t.run('newcard'), ['0 Mcd004.ps2', 'Mcd001.ps2', 'Mcd004.ps2'], 'free number')
    check(open(t.image(2), 'rb').read() == b'x' * 1000 and os.path.exists(t.image(3) + '~journal'), 'other files stay')
    # both slots; the same image in both is only in the first
    settings = t.dir + 'config/settings.ini'
    text = open(settings).read()
    open(settings, 'w').write(text + 'card2=Mcd004.ps2\n')
    equal(t.run('info', 0, 'info', 1), ['-1 type 2 free 7936 format 1', '-1 type 2 free 8000 format 1'], 'two cards')
    for name in ('Mcd001.ps2', 'mcd001.PS2', 'none'):
        open(settings, 'w').write(text + f'card2={name}\n')
        equal(t.run('info', 0, 'info', 1), ['-1 type 2 free 7936 format 1', '-11 type 0 free 0 format 0'], 'slot 2 with ' + name)
    # no folder yet
    shutil.rmtree(t.dir + 'memorycards')
    equal(t.run('newcard'), ['0 Mcd001.ps2', 'Mcd001.ps2'], 'without the folder')
    print('card: new cards good')


def full_card():
    p = Place('card', 'full')
    p.run('format')
    p.run('save', 0, 5)
    command = []
    for i in range(38):
        command += ['write', f'/file{i}', 200 * 1024, i, 'info', 0]
    out = p.run(*command)
    check(out[0::2] == ['0'] * 38, 'big files')
    free = int(out[-1].split()[4])
    p.run('write', '/rest', 150 * 1024, 77, 'info', 0, 'write', '/rest2', (free - 150 - 46) * 1024, 77, 'info', 0)
    before = open(p.image(), 'rb').read()
    out = p.run('info', 0, 'save', 0, 6, 'load', 0, 'save', 0, 6, 'save', 0, 6, 'save', 0, 6, 'save', 1, 6, 'info', 0, 'load', 1)
    check(out[0].split()[4] in ('44', '45'), f'free {out[0]}')
    check(out[1:7] == ['0', '6', '0', '0', '0', '-3'] and out[7].split()[4] == out[0].split()[4] and out[8] == '-4', f'full card {out}')
    c = p.card()
    check(sorted(c.files)[0].startswith('/BESCES') and f'/{NAME}01' not in c.folders and len(before) == len(c.image), 'full card, files')
    for i in range(38):
        equal(p.run('verify', f'/file{i}', 200 * 1024, i), ['0'], 'big file')
    equal(p.run('delete', '/file3', 'save', 1, 6, 'load', 1, 'load', 0), ['0', '0', '6', '6'], 'after delete')
    p.card()
    print('card: full card good')


def bad_bits():
    p = Place('card', 'bits')
    p.run('format')
    p.run('save', 0, 5)
    image = bytearray(open(p.image(), 'rb').read())
    data = p.card().files[f'/{NAME}00/{NAME}00']
    at = (41 + data.cluster) * 2 * 528
    for offset, bit in ((0, 0), (127, 7), (128 + 77, 3), (512 + 1, 2)):
        broken = bytearray(image)
        broken[at + offset] ^= 1 << bit
        open(p.image(), 'wb').write(broken)
        equal(p.run('load', 0), ['5'], f'one bad bit at {offset}')
    broken = bytearray(image)
    broken[at + 3] ^= 0x11
    open(p.image(), 'wb').write(broken)
    check(p.run('info', 0, 'load', 0, 'info', 0)[1:] == ['-12', '0 type 2 free 7936 format 1'] and 'ECC' in p.log, 'two bad bits')
    open(p.image(), 'wb').write(image[:-528])
    check(p.run('info', 0) == ['-11 type 0 free 0 format 0'] and 'no card image' in p.log, 'cut image')
    print('card: ECC good')


def real_card(path, empty):
    def total(data):
        s = 1
        for v in data:
            s = (s * 31 + v) & 0xFFFFFFFF
        return s
    if empty:
        p = Place('card', 'empty')
        p.run('format')
        ours, theirs = bytearray(open(p.image(), 'rb').read()), bytearray(open(empty, 'rb').read())
        times_away(ours)
        times_away(theirs)
        check(ours == theirs, 'formatted as by MCMAN: differs at %s' % [i for i in range(len(ours)) if ours[i] != theirs[i]][:5])
        print('card: formatted byte for byte as the PS2 does it, except the time')
    if not path:
        return
    p = Place('card', 'real')
    before = open(path, 'rb').read()
    open(p.image(), 'wb').write(before)
    card = Card(before)
    out = p.run('info', 0, 'info', 0, 'dir', '/*', 1)
    check(int(out[1].split()[4]) == card.free, 'free space')
    check([l.split()[0] for l in out[2:-1]] == [f[1:] for f, e in card.folders.items() if f.count('/') == 1 and not e.mode & 0x2000], 'folders')
    for name, e in card.files.items():
        out = p.run('sum', name)
        check(out == [f'{len(e.data)} {total(e.data):08x}'], f'{name} {out}')
    check(open(p.image(), 'rb').read() == before, 'reading changes nothing')
    p.run('save', 0, 71)
    p.run('save', 42, 72)
    after = p.card()
    for name, e in card.files.items():
        if not name.startswith(f'/{NAME}00/'):
            check(after.files[name].data == e.data and after.files[name].modified == e.modified, f'{name} is untouched')
    equal(p.run('load', 0, 'load', 42), ['71', '72'], 'saves in a real card')
    print(f'card: a real card with {len(card.files)} files good')


def settings():
    p = Place('raw', 'settings')
    test = WORK + '/config.c'
    open(test, 'w').write('''#include "config.h"
#include <stdio.h>
#include <string.h>
#define CHECK(x) if (!(x)) return printf("%d\\n", __LINE__), 1
#include "host.h"
int settings_test(void) {
    config_load();
    CHECK(!strcmp(config_get("save_mode", "x"), "raw")); CHECK(!strcmp(config_get("mode", "none"), "none"));
    CHECK(!config_set("save_mode", "card") && !config_set("card1", "My card.ps2") && !config_set("save_mode", "psp") && !config_save());
    config_load();
    CHECK(!strcmp(config_get("save_mode", "x"), "psp")); CHECK(!strcmp(config_get("card1", "x"), "My card.ps2"));
    { char big[4096]; memset(big, 'a', 4095); big[4095] = 0; CHECK(config_set("k", big)); }
    CHECK(!strcmp(config_get("save_mode", "x"), "psp"));
    return 0;
}
''')
    binary = WORK + '/config_test'
    subprocess.run(['gcc', '-Wall', '-fsanitize=address,undefined', '-I' + HERE + '/../src', '-Dmain=host_main', '-c', HERE + '/mc_host.c', '-o', WORK + '/host.o'], check=True)
    open(WORK + '/main.c', 'w').write('int settings_test(void); int host_main(int, char **);\nint main(int n, char **v) { char *a[] = { v[0], v[1], "0", "0" }; host_main(4, a); return settings_test(); }\n')
    subprocess.run(['gcc', '-Wall', '-fsanitize=address,undefined', '-I' + HERE + '/../src', test, WORK + '/main.c', WORK + '/host.o', HERE + '/../src/mc.c', HERE + '/../src/savedata.c',
                    HERE + '/../src/config.c', HERE + '/../src/paths.c', '-lpthread', '-o', binary], check=True)
    r = subprocess.run([binary or BIN, p.dir], capture_output=True, text=True)
    check(r.returncode == 0, 'settings ' + r.stdout + r.stderr)
    text = open(p.dir + 'config/settings.ini').read()
    check(text == '# test\nsave_mode=psp\ncard1=My card.ps2\n', 'settings.ini ' + text)
    print('settings good')


def tree(folder):
    """every file and its bytes"""
    out = {}
    for at, _, files in os.walk(folder):
        for f in files:
            path = os.path.join(at, f)
            out[os.path.relpath(path, folder)] = open(path, 'rb').read()
    return out


def older(name, settings=b'# mine\r\nsave_mode=card\r\nunknown=kept\r\ncard1=Mcd001.ps2\r\n'):
    """a folder as a version before December 2026 left it, on a file system where capitals make a difference"""
    p = Place('card', name)
    for d in ('memorycards', 'saves', 'config'):
        shutil.rmtree(p.dir + d)
        os.makedirs(p.dir + d.capitalize())
    if settings is not None:
        open(p.dir + 'Config/settings.txt', 'wb').write(settings)
    open(p.dir + 'Config/crash.txt', 'w').write('an older report\n')
    open(p.dir + 'Config/debug.txt', 'w').write('jump 69 0\nauto 24\n')
    return p


def layout():
    """The names of the folders and of the settings file: nothing of the player's is lost, doubled or changed, whenever the power fails."""
    p = older('older')
    made = Place('card', 'made')
    made.run('format', 'save', 0, 11)
    shutil.copy(made.image(), p.dir + 'Memorycards/Mcd001.ps2')
    before = tree(p.dir)
    equal(p.run('load', 0), ['11'], 'the card in the older folder is used')
    after = tree(p.dir)
    equal(sorted(os.listdir(p.dir)), ['Config', 'EBOOT.PBP', 'Memorycards', 'Saves', 'logs'], 'no second folder for a name that is there')
    check(all(after[f] == before[f] for f in before), 'all older files are the same')
    equal(sorted(set(after) - set(before)), ['Config/settings.ini'], 'only the settings are new')
    check(after['Config/settings.ini'] == before['Config/settings.txt'], 'the settings are the same bytes')
    p.run('load', 0)
    check(tree(p.dir) == after, 'the second start changes nothing')
    equal(p.run('config', 'unknown', 'card2=Mcd002.ps2', 'card2'), ['kept', '0', 'Mcd002.ps2', 'Config/settings.ini'], 'a change')
    equal(p.run('config', 'card2'), ['Mcd002.ps2', 'Config/settings.ini'], 'the new file counts from now on')
    check(tree(p.dir)['Config/settings.txt'] == before['Config/settings.txt'], 'the older file is still for the older version')
    open(p.dir + 'Config/settings.txt', 'a').write('card2=other.ps2\n')
    equal(p.run('config', 'card2'), ['Mcd002.ps2', 'Config/settings.ini'], 'also when the older version changed its own')

    # both spellings
    b = p.copy('both')
    os.makedirs(b.dir + 'config')
    equal(b.run('config', 'card2'), ['Mcd002.ps2', 'Config/settings.ini'], 'an empty new folder does not count')
    open(b.dir + 'config/settings.ini', 'w').write('card2=new.ps2\n')
    os.makedirs(b.dir + 'memorycards')
    before = tree(b.dir)
    equal(b.run('config', 'card2'), ['new.ps2', 'config/settings.ini'], 'the new one counts when both have something')
    check('config/ and Config/ are both there' in b.log and 'memorycards/' not in b.log, 'only a conflict is told ' + b.log)
    check(tree(b.dir) == before, 'both stay as they are')
    equal(b.run('info', 0), ['-1 type 2 free 7936 format 1'], 'no empty card in the place of the older folder\'s')
    check(not os.listdir(b.dir + 'memorycards'), 'nothing in the empty folder')

    # nothing there yet
    f = Place('card', 'fresh')
    for d in ('memorycards', 'saves', 'config'):
        shutil.rmtree(f.dir + d)
    equal(f.run('config', 'save_mode', 'save_mode=raw'), ['-', '0', 'config/settings.ini'], 'the first settings')
    equal(sorted(os.listdir(f.dir)), ['EBOOT.PBP', 'config', 'logs'], 'the folders for settings and reports')
    r = Place('card', 'readonly')
    for d in ('memorycards', 'saves', 'config'):
        shutil.rmtree(r.dir + d)
    equal(r.run('config', 'save_mode', cut=1, kind=-1), ['-', 'config/settings.ini'], 'a stick that cannot be written')

    # settings that are larger than what the program keeps, with nothing at the end of the last line
    big = b'# ' + b'x' * 3000 + b'\nsave_mode=card\nlast=1'
    equal(older('big', b'save_mode=raw\n' + big).run('config', 'save_mode'), ['raw', 'Config/settings.ini'], 'a large file')
    check(open(WORK + '/big/PSP/GAME/OPENSPIRA/Config/settings.ini', 'rb').read() == b'save_mode=raw\n' + big, 'all of it is copied')

    # what a cut left behind: in the older file, and a new one that is no settings file
    values = lambda t: t.run('config', 'save_mode', 'unknown')
    good = b'save_mode=psp\nunknown=x\n'
    for name, files, want in (
            ('between', {'settings.txt~old': b'save_mode=raw\n', 'settings.txt~new': good}, ['psp', 'x']),
            ('first', {'settings.txt~old': good}, ['psp', 'x']),
            ('unfinished', {'settings.txt': good, 'settings.txt~new': b'save_mode='}, ['psp', 'x']),
            ('done', {'settings.txt': good, 'settings.txt~old': b'save_mode=raw\n'}, ['psp', 'x']),
            ('empty', {'settings.txt': good, 'settings.ini': b''}, ['psp', 'x']),
            ('zeros', {'settings.txt': good, 'settings.ini': b'\0' * 600}, ['psp', 'x']),
            ('newcut', {'settings.txt': b'save_mode=raw\n', 'settings.ini~old': b'save_mode=raw\n', 'settings.ini~new': good}, ['psp', 'x']),
            ('copycut', {'settings.txt': good, 'settings.ini~new': good[:9]}, ['psp', 'x']),
            ('none', {}, ['-', '-'])):
        t = older('left-' + name, None)
        for n, data in files.items():
            open(t.dir + 'Config/' + n, 'wb').write(data)
        equal(values(t)[:2], want, name)
        first = tree(t.dir)
        equal(values(t)[:2], want, name + ' again')
        check(tree(t.dir) == first and not [n for n in first if '~' in n], name + ': all is put right the first time')

    # the power fails at every change while the settings are taken over
    source = older('cut-source', b'save_mode=raw\r\n# text\r\nunknown=' + b'y' * 100 + b'\r\n' + b'# long\n' * 200)
    count = 0
    for kind in range(7):
        for cut in range(1, 100):
            t = source.copy('cut')
            before = tree(t.dir)
            out = t.run('config', 'save_mode', cut=cut, kind=kind)
            middle = tree(t.dir)
            check(middle['Config/settings.txt'] == before['Config/settings.txt'], f'cut {cut}/{kind}: the older file')
            if out is None:
                equal(t.run('config', 'save_mode', 'unknown'), ['raw', 'y' * 100, 'Config/settings.ini'], f'cut {cut}/{kind}')
                after = tree(t.dir)
                check(after['Config/settings.ini'] == before['Config/settings.txt'] and all(after[f] == before[f] for f in before)
                      and len(after) == len(before) + 1, f'cut {cut}/{kind}: the same bytes and nothing left over {sorted(after)}')
                count += 1
            else:
                break
    check(count > 25, f'{count} cuts')
    for cut in range(1, 12): # the stick is full or cannot be written from some change on: the values are there all the same
        t = source.copy('full')
        before = tree(t.dir)
        out = t.run('config', 'save_mode', 'unknown', cut=cut, kind=-1)
        equal(out[:2], ['raw', 'y' * 100], f'no writing from change {cut} on')
        check(tree(t.dir)['Config/settings.txt'] == before['Config/settings.txt'], 'the older file')
        equal(t.run('config', 'save_mode')[:1], ['raw'], 'the next start')
    # a mark that an older version left in its folder: a save of the PSP that was not completed
    m = older('mark', b'save_mode=psp\n')
    open(m.dir + 'Config/saving', 'w').close()
    m.run('info', 0)
    check(os.path.exists(m.dir + 'Config/saving') and not os.path.exists(m.dir + 'config'), 'the mark is where the program looks for it')
    print(f'layout: older folders, settings and {count} cuts good')


def wide(text):
    """as the game writes a title for the PS2's browser"""
    return ''.join(chr(0x3000) if c == ' ' else chr(ord(c) + 0xFEE0) for c in text).encode('cp932')


TOOL_SAVE = 'BESCES-50490FF090606'


def tools():
    """The launcher's page TOOLS: saves from and to the PSP's savedata, copies between cards, deleting."""
    p = Place('card', 'tools')
    summary = struct.pack('<IB7BIIIHHBBBB', 4321, 9, 0, 1, 2, 255, 255, 255, 255, 0, 45 * 3600 + 67, 1000, 5, 0, 0, 1, 0, 0)
    head = bytearray(summary[:0x20].ljust(0x20, b'\0'))
    struct.pack_into('<I', head, 0x10, 45 * 3600 + 7 * 60)
    head[0x1D] = 1
    save = bytes(head) + make(5)[0x20:]
    open(p.top + '/save.bin', 'wb').write(save)
    equal(p.run('tools', 'saves', 'Mcd001.ps2'), ['-11 '], 'a card that is not there')
    check(not os.listdir(p.dir + 'memorycards'), 'no card is made')
    for n in (1, 2):
        equal(p.run('newcard')[0], f'0 Mcd00{n}.ps2', 'new cards')
    put = lambda t, number, card='Mcd001.ps2', region='90', place='Vergessene H\u00f6hle', icon=33688, **k: \
        t.run('tools', 'import', card, region, number, './save.bin', place, icon, **k)
    equal(put(p, 7), ['7 '], 'the wanted number')
    equal(put(p, 7), ['1 '], 'it is taken: the lowest one')
    equal(put(p, 0, region='92'), ['1 '], 'the autosave of another release')
    equal(put(p, 250, icon=0), ['2 '], 'a number that no card has, without an icon')
    c = p.card()
    name = TOOL_SAVE
    got = {f.split('/')[-1]: e for f, e in c.files.items() if f.startswith('/' + name + '/')}
    equal(sorted(got), sorted(['01090606.ico', name, 'icon.sys']), 'the files')
    check(got[name].data == save[:4] + b'\6' + save[5:], 'the save, with its slot')
    sys_ = got['icon.sys'].data
    check(len(sys_) == 0x3C4 and sys_[:0x10] == b'PS2D' + bytes([0, 0, 32, 0, 0, 0, 0, 0, 0x60, 0, 0, 0]) and sys_[0x10:0xC0] == bytes(range(1, 177)), 'icon.sys')
    check(sys_[0xC0:0x104].rstrip(b'\0') == wide('FF10 [07]  45:07Vergessene Hoehl'), 'the title ' + sys_[0xC0:0x104].decode('cp932'))
    check(all(sys_[at:at + 13] == b'01090606.ico\0' for at in (0x104, 0x144, 0x184)), 'the names of the icon')
    check(got['01090606.ico'].length == 33688, 'the icon')
    out = p.run('tools', 'saves', 'Mcd001.ps2')
    equal(out[0], f'4 saves, {c.free} free', 'the list')
    equal([l.split('|')[1:4] + l.split('|')[5:] for l in out[1:]], [[str(n), '1', str(45 * 3600 + 420), 'Vergessene Hoehl'] for n in (1, 2, 7, 1)], 'the saves')
    equal(p.run('load', 6), ['-4'], 'not a save of the German disc')
    os.environ['REGION'] = '90'
    check(p.run('load', 6)[0] in ('-1001', '4321'), 'the game reads it')
    del os.environ['REGION']

    # from card to card
    equal(p.run('tools', 'copy', 'Mcd001.ps2', name, 'Mcd002.ps2'), ['0 ' + name], 'a copy')
    second = p.card(2)
    check({f: e.data for f, e in second.files.items()} == {f: e.data for f, e in c.files.items() if name in f}, 'the same files')
    check(all(second.files[f].modified == c.files[f].modified for f in second.files), 'and times')
    equal(p.run('tools', 'copy', 'Mcd001.ps2', name, 'Mcd002.ps2'), ['0 ' + name[:-2] + '00'], 'once more: a free number')
    got = {f.split('/')[-1]: e.data for f, e in p.card(2).files.items() if name[:-2] + '00' in f}
    equal(sorted(got), sorted(['01090600.ico', name[:-2] + '00', 'icon.sys']), 'its files')
    check(got[name[:-2] + '00'][4] == 0 and got['icon.sys'][0xC0:0xDE] == wide('FF10 [01]  45:0') and got['icon.sys'][0x104:0x111] == b'01090600.ico\0', 'its number')
    check(open(p.image(1), 'rb').read() == c.image, 'the first card is as it was')
    before = p.card(2).free
    equal(p.run('tools', 'delete', 'Mcd002.ps2', name), ['0 '], 'deleting')
    d = p.card(2)
    check(not [f for f in d.files if name in f] and '/' + name not in d.folders and d.free > before + 58, 'it is gone')
    equal(p.run('tools', 'delete', 'Mcd002.ps2', name), ['-4 '], 'it is not there')
    small = p.copy('tools-small')
    # a hidden file, which no list of the PS2's library has
    image = bytearray(open(p.image(1), 'rb').read())
    at = [n for n in range(len(image) // RAW) if image[n * RAW + 64:n * RAW + 96].rstrip(b'\0') == b'01090606.ico' and image[n * RAW + 1] & 0x80]
    check(len(at) == 1, f'the entry of the icon {at}')
    image[at[0] * RAW + 1] |= 0x20
    for k in range(4):
        image[at[0] * RAW + 512 + k * 3:at[0] * RAW + 515 + k * 3] = ecc(image[at[0] * RAW + k * 128:at[0] * RAW + k * 128 + 128])
    h = p.copy('tools-hidden')
    open(h.image(1), 'wb').write(image)
    equal(h.run('tools', 'copy', 'Mcd001.ps2', name, 'Mcd002.ps2', 'delete', 'Mcd001.ps2', name), ['0 ' + name, '0 '], 'a hidden file')
    e = h.card(2).files[f'/{name}/01090606.ico']
    check(e.mode & 0x2000 and e.length == 33688 and '/' + name not in h.card(1).folders, 'it is copied and deleted, too')
    p.run('info', 0, 'mkdir', '/BIG', 'write', '/BIG/0', 100000, 0, 'save', 50, 1) # a save makes valid what was written before it
    for k in (1, 2):
        equal(p.run('info', 0, 'write', f'/BIG/{k}', 100000, k, 'save', 50, 1)[1:], ['0', '0'], 'a large save')
    equal(p.run('tools', 'copy', 'Mcd001.ps2', 'BIG', 'Mcd002.ps2'), ['-300 '], 'too large for one go')
    equal(p.run('info', 0, 'mkdir', '/MID', 'write', '/MID/a', 150000, 1, 'save', 50, 1)[1:], ['0', '0', '0'], 'a save of another game')
    equal(p.run('tools', 'copy', 'Mcd001.ps2', 'MID', 'Mcd002.ps2', 'copy', 'Mcd001.ps2', 'MID', 'Mcd002.ps2'), ['0 MID', '-299 '], 'another game: never over one')
    equal(p.run('tools', 'delete', 'Mcd001.ps2', 'BIG'), ['0 '], 'a large one can be deleted')
    f = p.copy('tools-full')
    n = 0
    while put(f, 0)[0][0] != '-':
        n += 1
    state = open(f.image(), 'rb').read()
    equal(put(f, 0), ['-3 ' if f.card().free < 70 else '-298 '], 'a full card')
    check(open(f.image(), 'rb').read() == state and n > 60, f'{n} saves, then nothing changes')

    # the PSP's side
    q = p.copy('tools-psp')
    out = q.run('tools', 'psp', './save.bin', 6, '91', 'psp', 'load', 0, '91', 'psp', 'load', 0, '90')
    check(out[0].startswith('2 SCES50491001') and out[1] == out[0] and out[2] == out[0], f'exported, and found from each disc {out}')
    data = open(q.top + '/PSP/SAVEDATA/OPSP00001SCES50491001/BESCES-50491FF090600', 'rb').read()
    check(data == save[:4] + b'\0' + save[5:], 'the PSP save')
    q.run('tools', 'psp', './save.bin', 7, '91')
    check(sorted(os.listdir(q.top + '/PSP/SAVEDATA')) == ['OPSP00001SCES50491001', 'OPSP00001SCES50491002'], 'the next one')
    print('tools: import, export, copies and deleting good')
    return small


def tool_job(t, what, **k):
    if what == 'import':
        return t.run('tools', 'import', 'Mcd002.ps2', '90', 7, './save.bin', 'Somewhere', 33688, **k)
    if what == 'copy':
        return t.run('tools', 'copy', 'Mcd001.ps2', TOOL_SAVE, 'Mcd002.ps2', **k)
    return t.run('tools', 'delete', 'Mcd002.ps2', TOOL_SAVE[:-2] + '00', **k)


def tool_cuts(p, what, kind):
    done = 0
    data = lambda t: {f: e.data for f, e in t.card(2).files.items()}
    first = open(p.image(1), 'rb').read()
    whole = p.copy(f'tools-{what}-{kind}')
    tool_job(whole, what)
    old, new = data(p), data(whole)
    check(new != old, what)
    for cut in range(1, 400):
        t = p.copy(f'tools-{what}-{kind}')
        if tool_job(t, what, cut=cut, kind=kind) is not None:
            break
        out = t.run('tools', 'saves', 'Mcd002.ps2')
        check(' saves, ' in out[0], f'{what} {cut}/{kind}: {out}')
        check(data(t) in (old, new), f'{what} {cut}/{kind}: the card is the old or the new one')
        check(open(t.image(1), 'rb').read() == first, f'{what} {cut}/{kind}: the other card')
        done += 1
    shutil.rmtree(whole.top)
    return done


def tools_cut(p):
    """the power fails at every change of the image and of its journal"""
    with concurrent.futures.ProcessPoolExecutor(8) as pool:
        jobs = [pool.submit(tool_cuts, p, what, kind) for what in ('import', 'copy', 'delete') for kind in range(7)]
        count = sum(j.result() for j in jobs)
    check(count > 60, f'{count} cuts')
    print(f'tools: {count} cuts good')


def tools_real(real):
    """a copy of a card with saves of many games: each one is copied and deleted"""
    r = Place('card', 'tools-real')
    shutil.copy(real, r.image(1))
    first = open(r.image(1), 'rb').read()
    r.run('newcard')
    source, moved = r.card(1), 0
    for folder in source.folders:
        if not folder.strip('/'):
            continue
        out = r.run('tools', 'copy', 'Mcd001.ps2', folder[1:], 'Mcd002.ps2')
        if out[0].startswith('-'):
            check(out[0] == '-300 ', f'{folder}: {out}')
            continue
        to = r.card(2)
        check({f: e.data for f, e in to.files.items() if f.startswith(folder + '/')} == {f: e.data for f, e in source.files.items() if f.startswith(folder + '/')}, folder)
        same = lambda c: [c.folders[folder].mode] + [(f, e.mode, e.created, e.modified) for f, e in sorted(c.files.items()) if f.startswith(folder + '/')]
        equal(same(to), same(source), folder + ': attributes and times')
        equal(r.run('tools', 'delete', 'Mcd002.ps2', folder[1:]), ['0 '], folder)
        moved += 1
    check(r.card(2).free >= 7999, 'the second card is empty again') # the root may keep a second cluster
    check(open(r.image(1), 'rb').read() == first, 'the real card is as it was')
    print(f'tools: {moved} saves of a real card with {len(source.folders)} folders copied and deleted')
    for line in r.run('tools', 'saves', 'Mcd001.ps2'):
        print('   ', line)


def main():
    global WORK, BIN
    a = argparse.ArgumentParser()
    a.add_argument('--card')
    a.add_argument('--empty')
    a.add_argument('--regions')
    a.add_argument('--quick', action='store_true')
    a.add_argument('--part', choices=('card', 'raw', 'psp', 'lists', 'rest', 'new', 'layout', 'tools', 'real'))
    a = a.parse_args()
    if a.part:
        WORK += '-' + a.part
        BIN = WORK + '/mc_host'
    modes = [m for m in ('card', 'raw', 'psp') if a.part in (None, m)]
    os.environ['ASAN_OPTIONS'] = 'detect_leaks=0'
    shutil.rmtree(WORK, ignore_errors=True)
    os.makedirs(WORK)
    subprocess.run(['gcc', '-std=gnu11', '-Wall', '-Wextra', '-g', '-O1', '-fsanitize=address,undefined', '-fno-sanitize-recover', '-I' + HERE + '/../src',
                    HERE + '/mc_host.c', HERE + '/../src/mc.c', HERE + '/../src/savedata.c', HERE + '/../src/config.c', HERE + '/../src/paths.c', '-lpthread', '-o', BIN], check=True)
    places = [basic(mode) for mode in modes]
    if a.part in (None, 'lists'):
        lists(a.quick)
        autosaves()
    if a.part in (None, 'rest'):
        settings()
        raw_layout()
        regions_raw()
        regions_psp()
        if a.regions:
            regions_card(a.regions)
        bad_bits()
        full_card()
        real_card(a.card, a.empty)
    if a.part in (None, 'tools'):
        small = tools()
        if a.quick:
            print('tools: without the cuts')
        else:
            tools_cut(small)
    if a.part in (None, 'real') and a.card:
        tools_real(a.card)
    if a.part in (None, 'new'):
        format_cuts()
        new_cards()
    if a.part in (None, 'layout'):
        layout()
    for p in places:
        cuts(p, a.quick)
    print(f'all good, {passed} checks' + (f' ({a.part})' if a.part else ''))


main()
