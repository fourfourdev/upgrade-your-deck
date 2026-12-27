#!/usr/bin/env python3
"""Baut einen kleinen künstlichen rekordbox-Stick mit selbst erzeugten Klängen, für Prüfungen ohne echten Stick.
Aufruf: make_stick.py ORDNER [SEKUNDEN JE TRACK] [ANZAHL]"""
import array, math, os, struct, sys, wave

root = sys.argv[1]
PS = 4096
TRACKS = [(1, 'Test Loop A', 140, 55.0, 1), (2, 'Test Loop B', 138, 65.4, 2), (3, 'Test Loop C', 140, 49.0, 1),
          (4, 'Test Loop D', 142, 61.7, 2), (5, 'Test Loop E', 136, 58.3, 1), (6, 'Test Loop F', 140, 52.0, 2)]
SEC = int(sys.argv[2]) if len(sys.argv) > 2 else 90
TRACKS = TRACKS[:int(sys.argv[3])] if len(sys.argv) > 3 else TRACKS


def dstr(s):
    b = s.encode('ascii')
    return bytes([(len(b) + 1) << 1 | 1]) + b if len(b) < 120 else b'\x40' + struct.pack('<HB', len(b) + 4, 0) + b


def page(no, kind, rows, nxt):
    heap, offs = b'', []
    for r in rows:
        offs.append(len(heap))
        heap += r + bytes(-len(r) % 4)
    p = bytearray(PS)
    struct.pack_into('<IIII', p, 0, 0, no, kind, nxt)
    n = len(rows)
    p[0x18:0x1B] = (n | n << 13).to_bytes(3, 'little')
    p[0x1B] = 0x24
    p[0x28:0x28 + len(heap)] = heap
    c = PS
    for g in range((n + 15) // 16):
        part = offs[g * 16:g * 16 + 16]
        c -= 4
        struct.pack_into('<H', p, c, (1 << len(part)) - 1)
        for o in part:
            c -= 2
            struct.pack_into('<H', p, c, o)
    return bytes(p)


def track(i, title, bpm, artist, path, anlz):
    r = bytearray(0x5E + 21 * 2)
    struct.pack_into('<I', r, 0x48, i)
    struct.pack_into('<I', r, 0x38, bpm * 100)
    struct.pack_into('<H', r, 0x54, SEC)
    struct.pack_into('<I', r, 0x44, artist)
    struct.pack_into('<I', r, 0x20, artist)
    tail = b''
    for k in range(21):
        struct.pack_into('<H', r, 0x5E + k * 2, len(r) + len(tail))
        tail += dstr({17: title, 20: path, 14: anlz, 19: os.path.basename(path)}.get(k, ''))
    return bytes(r) + tail


def tag(name, head, body):
    return name + struct.pack('>II', 12 + len(head), 12 + len(head) + len(body)) + head + body


tables = {
    2: [struct.pack('<HHIBB', 0x60, 0, a, 3, 10) + dstr('Upgrade Your Deck') for a in (1, 2)],
    5: [struct.pack('<II', 1, 1) + dstr('Am'), struct.pack('<II', 2, 2) + dstr('Cm')],
    7: [struct.pack('<IIIII', 0, 0, 0, 1, 0) + dstr('Test')],
    8: [struct.pack('<III', k + 1, t[0], 1) for k, t in enumerate(TRACKS)],
    0: [],
}
for i, title, bpm, hz, key in TRACKS:
    name, anlz = f'/Contents/test{i}.wav', f'/PIONEER/USBANLZ/P00{i}/0000000{i}/ANLZ0000.DAT'
    tables[0].append(track(i, title, bpm, key, name, anlz))
    os.makedirs(root + '/Contents', exist_ok=True)
    os.makedirs(os.path.dirname(root + anlz), exist_ok=True)
    per, sr = 60 / bpm, 44100
    a = array.array('h')
    for n in range(int(per * 4 * sr)):          # ein Takt, dann wiederholt
        t = n / sr
        b, o = t % per, (t + per / 2) % per
        v = .6 * math.exp(-b * 14) * math.sin(2 * math.pi * (hz * b + 6 * (1 - math.exp(-b * 40)))) + .15 * math.exp(-o * 20) * math.sin(2 * math.pi * hz * 8 * t)
        a.extend((int(v * 32000),) * 2)
    bar = len(a) // 2
    with wave.open(root + name, 'wb') as w:
        w.setnchannels(2); w.setsampwidth(2); w.setframerate(sr)
        w.writeframes((a.tobytes() * (SEC * sr // bar + 1))[:SEC * sr * 4])
    beats = b''.join(struct.pack('>HHI', k % 4 + 1, bpm * 100, round(k * bar / 4 / sr * 1000)) for k in range(int(SEC / per)))
    wave5 = b''.join(struct.pack('>H', 5 << 13 | 2 << 10 | 3 << 7 | min(31, int(31 * math.exp(-(k / 150 % per) * 8))) << 2) for k in range(SEC * 150))
    dat = tag(b'PQTZ', struct.pack('>III', 0, 0x80000, len(beats) // 8), beats)
    ext = tag(b'PWV5', struct.pack('>III', 2, len(wave5) // 2, 0x960305), wave5) + tag(b'PWV4', struct.pack('>III', 6, 1200, 0), bytes([20, 200, 40, 60, 60, 20]) * 1200)
    for e, x in (('.DAT', dat), ('.EXT', ext)):
        with open(root + anlz[:-4] + e, 'wb') as f:
            f.write(b'PMAI' + struct.pack('>II', 28, 28 + len(x)) + bytes(16) + x)

head = bytearray(PS)
struct.pack_into('<III', head, 0, 0, PS, len(tables))
out = b''
for k, (kind, rows) in enumerate(tables.items()):
    struct.pack_into('<IIII', head, 0x1C + k * 16, kind, 0, k + 1, k + 1)
    out += page(k + 1, kind, rows, 0)
os.makedirs(root + '/PIONEER/rekordbox', exist_ok=True)
with open(root + '/PIONEER/rekordbox/export.pdb', 'wb') as f:
    f.write(bytes(head) + out)
print('ok', root)
