#!/usr/bin/env python3
"""Baut einen kleinen künstlichen rekordbox-Stick mit selbst erzeugten Klängen, für Prüfungen ohne echten Stick.
Aufruf: make_stick.py ORDNER [SEKUNDEN JE TRACK] [ANZAHL] [NAME] [kaputt] [gross]
Mehr als 6 Tracks teilen sich die Klänge der ersten sechs. NAME steht im Titel. kaputt: Texte mit ungültigen Zeichen, fehlende und leere Dateien.
gross: eine Sammlung wie im echten Leben, mit erfundenen Künstlern, Umlauten, allen Tonarten, Tempo 90 bis 176, Datum, einzelnen AAC-Dateien und
Lücken. Immer dieselbe bei gleicher ANZAHL. Klänge und Analyse sind Verweise auf die ersten sechs, 10.000 Tracks brauchen deshalb kaum Platz."""
import array, math, os, shutil, struct, sys, wave

root = sys.argv[1]
PS = 4096
TRACKS = [(1, 'Test Loop A', 140, 55.0, 1), (2, 'Test Loop B', 138, 65.4, 2), (3, 'Test Loop C', 140, 49.0, 1),
          (4, 'Test Loop D', 142, 61.7, 2), (5, 'Test Loop E', 136, 58.3, 1), (6, 'Test Loop F', 140, 52.0, 2)]
SEC = int(sys.argv[2]) if len(sys.argv) > 2 else 90
N, NAME, BAD = int(sys.argv[3]) if len(sys.argv) > 3 else 6, sys.argv[4] if len(sys.argv) > 4 else 'Test', 'kaputt' in sys.argv[5:]
BIG, LINKS = 'gross' in sys.argv[5:], {}
TRACKS = [(k + 1, f'{NAME} {k + 1:02}', *TRACKS[k % 6][2:]) for k in range(N)] if N > 6 or NAME != 'Test' else TRACKS[:N]


def text(s):
    return s.encode('ascii') if s.isascii() else b'\xff\xfe' + s.encode('utf-16le')


def dstr(s):
    b = s if isinstance(s, bytes) else text(s)
    if b[:2] == b'\xff\xfe':                      # UTF-16LE, auch mit halben Ersatzzeichen
        b = b[2:]
        return b'\x90' + struct.pack('<HB', len(b) + 4, 0) + b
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


def track(i, title, bpm, artist, path, anlz, key=None, sec=None, added=''):
    r = bytearray(0x5E + 21 * 2)
    struct.pack_into('<I', r, 0x48, i)
    struct.pack_into('<I', r, 0x38, round(bpm * 100))
    struct.pack_into('<H', r, 0x54, sec or SEC)
    struct.pack_into('<I', r, 0x44, artist)
    struct.pack_into('<I', r, 0x20, artist if key is None else key)
    tail = b''
    for k in range(21):
        struct.pack_into('<H', r, 0x5E + k * 2, len(r) + len(tail))
        tail += dstr({10: added, 17: title, 20: path, 14: anlz, 19: b'x.wav' if isinstance(path, bytes) else os.path.basename(path)}.get(k, ''))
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
if BIG:
    import datetime, random
    R = random.Random(23)
    VOR = 'Jörg,Zoë,Mia,Łukasz,Søren,André,Nadia,Kölner,DJ,Miro,Ana,Björk-ish,Tomáš,Ines,Paul,Renée,Ümit,Lena,Оля,Señor,Dana,Hans,Aşk,Kid'.split(',')
    NACH = 'Müller,Straße,Novák,Nord,Grün,Kowalski,Beats,Åkesson,Vega,Çelik,Echo,Voss,Laurent,Sound System,Fuchs,Rivera,Nacht,Weiß,Ortega,Pulse'.split(',')
    A = 'Night,Dark,Über,Deep,Neon,Schöne,Última,Fuzzy,Golden,Acid,Slow,Élan,Heavy,Lost,Kleine,Electric,Quiet,808,Paper,Solar,Café,Hidden,2 Step,Rusty'.split(',')
    B = 'Drive,Träume,Signal,Garden,Fever,Straße,Machine,Señal,Bassline,Ocean,Mirror,Fête,Voltage,Kitchen,Don\'t Stop,Shadows,Küste,Tunnel,Rain,Loop,Sugar,Motor'.split(',')
    MIX = ['', '', '', ' (Extended Mix)', ' (Original Mix)', ' (Dub)', ' (Jörg Müller Remix)', ' (Live at the Harbour)']
    names = [f'{v} {n}' for v in VOR for n in NACH]
    keys = [f'{n}{c}' for n in range(1, 13) for c in 'AB']
    tables[2] = [struct.pack('<HHIBB', 0x60, 0, a + 1, 3, 10) + dstr(x) for a, x in enumerate(names)]
    tables[5] = [struct.pack('<II', k + 1, k + 1) + dstr(x) for k, x in enumerate(keys)]
    n0, order = len(TRACKS), []
    for i in range(1, n0 + 1):
        title = f'{R.choice(A)} {R.choice(B)}{R.choice(MIX)}' + (f' {i}' if i % 3 == 0 else '')
        ext, day = 'm4a' if i % 97 == 0 else 'wav', datetime.date(2019, 1, 1) + datetime.timedelta(days=R.randrange(2900))
        bpm = 0 if i % 211 == 0 else TRACKS[i - 1][2] if i <= 6 else R.choice([R.uniform(90, 112), R.uniform(118, 130), R.uniform(120, 150), R.uniform(168, 176)])
        tables[0].append(track(i, title, bpm, R.randrange(len(names)) + 1, f'/Contents/{"weg" if i % 151 == 0 else "test"}{i}.{ext}', f'/PIONEER/USBANLZ/P{i % 1000:03}/{i:08}/ANLZ0000.DAT', 0 if i % 307 == 0 else R.randrange(24) + 1, SEC if i <= 6 or i % 9 == 1 else R.randrange(SEC, SEC + 400), '' if i % 503 == 0 else day.isoformat()))
        order.append(i)
    R.shuffle(order)
    lists = [('Warm Up', order[:max(4, n0 // 50)]), ('Peak Time', order[n0 // 4:n0 // 4 + max(5, n0 // 20)]), ('Whole collection', order)]
    tables[7] = [struct.pack('<IIIII', 0, 0, k, k + 1, 0) + dstr(n) for k, (n, _) in enumerate(lists)]
    tables[8] = [struct.pack('<III', k + 1, t, p + 1) for p, (_, l) in enumerate(lists) for k, t in enumerate(l)]
for i, title, bpm, hz, key in TRACKS:
    if BIG and i > 6:                           # nur Verweise
        if i % 151 and i % 97:
            k = (i - 1) % 6 + 1
            dst = root + f'/PIONEER/USBANLZ/P{i % 1000:03}/{i:08}'
            os.makedirs(dst, exist_ok=True)
            for a, b in [(f'/Contents/test{k}.wav', root + f'/Contents/test{i}.wav')] + [(f'/PIONEER/USBANLZ/P{k:03}/{k:08}/ANLZ0000' + e, dst + '/ANLZ0000' + e) for e in ('.DAT', '.EXT')]:
                part = (a, i // 6000)           # Windows erlaubt höchstens 1023 Verweise auf eine Datei, danach eine neue Kopie
                if part in LINKS or not part[1]: os.path.exists(b) or os.link(LINKS.get(part, root + a), b)
                else:
                    if os.path.exists(b): os.remove(b)
                    LINKS[part] = shutil.copyfile(root + a, b)
        continue
    name, anlz = f'/Contents/test{i}.wav', f'/PIONEER/USBANLZ/P{i:03}/{i:08}/ANLZ0000.DAT'
    show, where = title, name
    if BAD and i == 2: show, where = b'Kaputt \xff\xfe\x80 02', b'/Contents/\xe9\xff\x80.wav'             # kein UTF-8
    if BAD and i == 3: show, where = b'\xff\xfe' + b'K\0\0\xd8a\0' + b'\0\xdc', b'\xff\xfe' + '/Contents/'.encode('utf-16le') + b'\0\xd8a\0\0\xdc' + '.wav'.encode('utf-16le')   # halbe Ersatzzeichen
    if not BIG: tables[0].append(track(i, show, bpm, key, where, anlz))
    if BAD and i in (2, 3): continue
    os.makedirs(root + '/Contents', exist_ok=True)
    os.makedirs(os.path.dirname(root + anlz), exist_ok=True)
    per, sr = 60 / bpm, 44100
    if BAD and i == 4: continue                 # Datei und Analyse fehlen
    if i > 6: os.path.exists(root + name) or os.link(root + f'/Contents/test{(i - 1) % 6 + 1}.wav', root + name)
    bar = int(per * 4 * sr)
    if i <= 6:
        a = array.array('h')
        for n in range(bar):                    # ein Takt, dann wiederholt
            t = n / sr
            b, o = t % per, (t + per / 2) % per
            v = .6 * math.exp(-b * 14) * math.sin(2 * math.pi * (hz * b + 6 * (1 - math.exp(-b * 40)))) + .15 * math.exp(-o * 20) * math.sin(2 * math.pi * hz * 8 * t)
            a.extend((int(v * 32000),) * 2)
        with wave.open(root + name, 'wb') as w:
            w.setnchannels(2); w.setsampwidth(2); w.setframerate(sr)
            w.writeframes((a.tobytes() * (SEC * sr // bar + 1))[:SEC * sr * 4])
    beats = b''.join(struct.pack('>HHI', k % 4 + 1, bpm * 100, round(k * bar / 4 / sr * 1000)) for k in range(int(SEC / per)))
    wave5 = b''.join(struct.pack('>H', 5 << 13 | 2 << 10 | 3 << 7 | min(31, int(31 * math.exp(-(k / 150 % per) * 8))) << 2) for k in range(SEC * 150))
    cob, co2 = tag(b'PCOB', struct.pack('>IHHI', 1, 0, 0, 0xFFFFFFFF), b''), tag(b'PCO2', struct.pack('>IHH', 1, 0, 0), b'')      # noch keine Hot Cues
    dat = tag(b'PQTZ', struct.pack('>III', 0, 0x80000, len(beats) // 8), beats) + cob
    ext = tag(b'PWV5', struct.pack('>III', 2, len(wave5) // 2, 0x960305), wave5) + tag(b'PWV4', struct.pack('>III', 6, 1200, 0), bytes([20, 200, 40, 60, 60, 20]) * 1200) + cob + co2
    for e, x in (('.DAT', dat), ('.EXT', ext)):
        with open(root + anlz[:-4] + e, 'wb') as f:
            f.write(b'PMAI' + struct.pack('>II', 28, 28 + len(x)) + bytes(16) + x)

head = bytearray(PS)
struct.pack_into('<III', head, 0, 0, PS, len(tables))
out = b''
no = 1
for k, (kind, rows) in enumerate(tables.items()):
    part = [rows[x:x + 10] for x in range(0, len(rows), 10)] or [[]]      # höchstens zehn Zeilen je Seite
    struct.pack_into('<IIII', head, 0x1C + k * 16, kind, 0, no, no + len(part) - 1)
    for x in part:
        out += page(no, kind, x, no + 1)
        no += 1
os.makedirs(root + '/PIONEER/rekordbox', exist_ok=True)
with open(root + '/PIONEER/rekordbox/export.pdb', 'wb') as f:
    f.write(bytes(head) + out)
print('ok', root)
