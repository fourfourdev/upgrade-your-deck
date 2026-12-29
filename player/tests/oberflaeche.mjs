// Prüft Player und Oberfläche ohne DDJ: startet den Player mit --no-ddj und Chrome unsichtbar mit eigenem Profil,
// drückt „Tasten“ über /sim und schaut nach, was die Monitore zeigen. Aufruf: node oberflaeche.mjs STICK ARBEITSORDNER
const wait = ms => new Promise(r => setTimeout(r, ms));
import { spawn } from 'node:child_process';
import { mkdirSync, writeFileSync, rmSync } from 'node:fs';
import { dirname, join } from 'node:path';
import { fileURLToPath } from 'node:url';
const [stick, tmp] = process.argv.slice(2), HERE = dirname(fileURLToPath(import.meta.url)), PORT = +process.env.PORT || 18791, CDP = PORT + 546, U = `http://127.0.0.1:${PORT}`;
mkdirSync(tmp, { recursive: true }); rmSync(join(tmp, 'chrome'), { recursive: true, force: true });
const player = spawn(process.env.PLAYER || join(HERE, '../build/Release/player.exe'), ['--no-ddj', '--stick-read-only', '--web', join(HERE, '../web'), '--port', PORT, '--stick', stick, '--data', join(tmp, 'daten'), '--jog-log', join(tmp, 'jog.bin')], { stdio: ['ignore', 'pipe', 'pipe'], windowsHide: true });
player.stdout.on('data', d => process.stdout.write('  [player] ' + d));
let weg = false; player.on('exit', () => { weg = true; });
await wait(700); if (weg) { console.log('Player startet nicht'); process.exit(1); }
const chrome = spawn('C:/Program Files/Google/Chrome/Application/chrome.exe', ['--headless=new', `--remote-debugging-port=${CDP}`, `--user-data-dir=${join(tmp, 'chrome')}`, '--no-first-run', '--window-size=1024,600', '--mute-audio', 'about:blank'], { stdio: 'ignore', windowsHide: true });
let bad = 0; const check = (ok, t, x = '') => { console.log(`  ${ok ? 'ok    ' : 'FEHLER'}  ${t}${x !== '' ? ': ' + x : ''}`); if (!ok) bad++; };
// Chrome zeichnet nur den Tab, der vorn ist
let oben = null; const vorn = async send => { if (oben === send) return; oben = send; await send('Page.bringToFront'); await wait(250); };
// ein Bild kann misslingen, während die Seite gerade umbaut: dann noch einmal
const bild = async send => { for (let i = 0; ; i++) { const m = await send('Page.captureScreenshot', { format: 'png' }); if (m.result?.data) return m.result.data; if (i > 4) throw new Error('kein Bild: ' + JSON.stringify(m.error)); console.log('    Bild noch einmal:', m.error?.message); await wait(300); } };
async function page(url) {
  for (let i = 0; ; i++) { try { const t = await (await fetch(`http://127.0.0.1:${CDP}/json/new?${encodeURIComponent(url)}`, { method: 'PUT' })).json(); const ws = new WebSocket(t.webSocketDebuggerUrl); await new Promise(r => ws.onopen = r);
    let n = 0; const P = new Map(), errors = []; ws.onmessage = e => { const m = JSON.parse(e.data); if (m.id) { P.get(m.id)?.(m); P.delete(m.id); } else if (m.method === 'Runtime.exceptionThrown') errors.push(m.params.exceptionDetails.exception?.description || m.params.exceptionDetails.text); };
    const send = (method, params = {}) => new Promise(r => { P.set(++n, r); ws.send(JSON.stringify({ id: n, method, params })); });
    await send('Runtime.enable'); await send('Page.enable'); await send('Emulation.setDeviceMetricsOverride', { width: 1024, height: 600, deviceScaleFactor: 1, mobile: false });
    return { errors, js: async x => (await vorn(send), await send('Runtime.evaluate', { expression: x, returnByValue: true, awaitPromise: true })).result?.result?.value, shot: async f => writeFileSync(join(tmp, f), Buffer.from((await vorn(send), await bild(send)), 'base64')) }; }
  catch (e) { if (i > 40) throw e; await wait(250); } }
}
const post = (p, o) => fetch(U + p, { method: 'POST', body: JSON.stringify(o) }), midi = (...m) => post('/sim', { midi: m.join('') }), state = async () => { const r = await fetch(U + '/events'), rd = r.body.getReader(); let s = ''; while (!s.includes('\n\n')) s += Buffer.from((await rd.read()).value).toString(); rd.cancel(); return JSON.parse(s.slice(6, s.indexOf('\n\n'))); };
let jogPos = [0, 0], hidTimer; const hid = (flags = 0x12, d = [0, 0]) => { jogPos = jogPos.map((x, i) => (x + d[i]) & 65535); const b = Buffer.alloc(64); b[1] = 0x20; b[2] = flags; b[4] = 0xC9; b.writeUInt16LE(jogPos[0], 5); b.writeUInt16LE(jogPos[1], 7); return post('/sim', { hid: b.toString('hex') }); };
try {
  const a = await page(U + '/?deck=1'), b = await page(U + '/?deck=2'); await wait(1200);
  check((await state()).connected, 'Stick gelesen');
  await a.shot('1-leer.png');
  // Startmeldung des DDJ: Tempofader Mitte, Regler Mitte, Fader Kanal 1 und 2 offen
  for (const c of [0, 1]) await midi(...[0x00, 0x04, 0x07, 0x0b, 0x0f].flatMap(n => [`b${c}${n.toString(16).padStart(2, '0')}40`, `b${c}${(n + 32).toString(16)}00`]), `b${c}137f`, `b${c}337f`);
  await hid();
  await midi('b64001'); await wait(900); check((await state()).browse.open, 'Drehen öffnet die Library');
  const names = (await (await fetch(U + '/browse')).json()).tree.map(x => x.name); console.log('   ', names.slice(0, 6).join(' | '));
  await a.shot('2-ordner.png');
  await midi('96467f'); await wait(100); await midi('b64002'); await wait(1500); await a.shot('3-liste.png');
  const l = await (await fetch(U + '/browse')).json(); check(l.focus === 'list' && l.sel === 2, 'Playlist offen, Zeile 3 markiert', l.title);
  const t0 = Date.now(); await midi('96467f'); let s; do { await wait(20); s = await state(); } while (!s.decks[0].track && Date.now() - t0 < 5000);
  check(s.decks[0].track === l.rows[2].id, 'LOAD 1 lädt den markierten Track', `${s.decks[0].title}, ${Date.now() - t0} ms`);
  await wait(700); await midi('b64001'); await wait(900); await midi('b64003'); await midi('96477f'); await wait(1500); s = await state();
  check(s.decks[1].track > 0 && s.decks[1].track !== s.decks[0].track, 'LOAD 2 lädt Deck 2', s.decks[1].title);
  await midi('900b7f'); await wait(1000); await midi('910b7f'); await midi('91547f'); await wait(2500); s = await state();
  check(s.decks[0].playing && s.decks[1].playing, 'beide Decks laufen'); check(s.master === 0, 'Deck 1 ist Master');
  await a.shot('4-deck1.png'); await b.shot('5-deck2.png');
  await midi('b1007f', 'b1207f'); await wait(200); s = await state(); check(Math.abs(s.decks[1].tempo - 1.06) < 1e-4, 'Tempofader ganz unten: +6 %', s.decks[1].tempo);
  await midi('91607f'); await wait(100); s = await state(); check(Math.abs(s.decks[1].tempo - 1.10) < 1e-4 && s.decks_usb[1].range === '10', 'SHIFT+MASTER TEMPO: Bereich 10', s.decks[1].tempo);
  const p0 = (await state()).decks[0]; for (let i = 0; i < 40; i++) { await hid(0x2A, [-60, 0]); await wait(8); } const p1 = (await state()).decks[0]; check(p1.time < p0.time, 'Teller links rückwärts mit Berührung: Track läuft zurück', `${(p1.time - p0.time).toFixed(3)} s`);
  await hid(0x12); await wait(400); const q0 = (await state()).decks[0]; await wait(1000); const q1 = (await state()).decks[0]; check(Math.abs((q1.time - q0.time) / (q1.stamp - q0.stamp) - 1) < 0.01, 'losgelassen: normales Tempo', ((q1.time - q0.time) / (q1.stamp - q0.stamp)).toFixed(4));
  // Loops und SYNC im ganzen Player
  await midi('90147f'); await wait(300); s = await state(); check(s.decks_usb[0].loop && Math.abs((s.decks_usb[0].loop[1] - s.decks_usb[0].loop[0]) * s.decks_usb[0].bpm / s.decks[0].tempo / 60 - 4) < 0.02, '4 BEAT LOOP: vier Schläge'); await a.shot('7-loop.png');
  await midi('90147f'); await wait(200); check(!(await state()).decks_usb[0].loop, 'noch einmal: Loop aus');
  await midi('91587f'); await wait(1500);
  const grid = {}; for (const d of [0, 1]) grid[d] = await (await fetch(U + '/track/' + (await state()).decks[d].track)).json();
  const phase = st => { const f = d => { const k = st.decks[d], t = (k.time + (Math.max(st.decks[0].stamp, st.decks[1].stamp) - k.stamp) * k.tempo) * 1000, g = grid[d]; let i = g.beat_ms.findIndex(x => x > t) - 1; i = Math.max(0, i); return (t - g.beat_ms[i]) * g.bpm100[i] / 6e6; }; let e = f(1) - f(0); e -= Math.round(e); return e * 60000 / st.decks_usb[0].bpm; };
  s = await state(); check(Math.abs(s.decks_usb[0].bpm - s.decks_usb[1].bpm) < 0.5, 'SYNC: gleiches Tempo', `${s.decks_usb[0].bpm} / ${s.decks_usb[1].bpm}`);
  const ph = []; for (let i = 0; i < 200; i++) { ph.push(phase(await state())); await wait(45); } check(Math.max(...ph.map(Math.abs)) < 3, 'SYNC: Schläge liegen 10 s lang aufeinander, größter Abstand', Math.max(...ph.map(Math.abs)).toFixed(2) + ' ms');
  await midi('91587f'); await wait(100); const keep = (await state()).decks[1].tempo; await midi('b1007e', 'b12000'); await wait(100); check(Math.abs((await state()).decks[1].tempo - keep) < 1e-4, 'SYNC aus: Tempo bleibt, solange der Fader es nicht erreicht', keep);
  await midi('b10040', 'b12000'); await wait(100); check((await state()).decks[1].tempo === 1, 'Fader am Tempo vorbei: greift wieder');
  // SYNC auf ein Tempo außerhalb des Bereichs: der Bereich wächst mit, danach ist der Fader wieder zu gebrauchen
  await midi('90607f', 'b0007f', 'b0207f', '91607f', '91607f', '91607f'); await wait(100); check((await state()).decks_usb[1].range === '6', 'Deck 2 wieder auf Bereich 6');
  await midi('91587f'); await wait(300); s = await state(); const weit = s.decks_usb[1], cap = r => r === 'WIDE' ? 100 : +r; check(Math.abs(weit.pct) > 6 && cap(weit.range) >= Math.abs(weit.pct), 'SYNC außerhalb von 6 %: Bereich wächst mit', `${weit.pct} %, Bereich ${weit.range}`);
  await midi('91587f', '91607f', '91607f', '91607f', '91607f'); await wait(100); s = await state(); check(cap(s.decks_usb[1].range) >= Math.abs(s.decks_usb[1].pct) && Math.abs(s.decks_usb[1].pct - weit.pct) < .01, 'SYNC aus, Bereich gewechselt: Tempo bleibt und bleibt erreichbar', s.decks_usb[1].range);
  for (let i = 64; i <= 127; i += 3) { await midi('b100' + i.toString(16).padStart(2, '0'), 'b12000'); await wait(8); } await wait(60); s = await state(); check(Math.abs(s.decks_usb[1].pct - cap(s.decks_usb[1].range) * (127 / 64 - 1)) < .1, 'Fader läuft am Tempo vorbei und greift', s.decks_usb[1].pct + ' %');
  await midi('90607f', '90607f', '90607f', 'b00040', 'b02000', 'b10040', 'b12000'); await wait(100); s = await state(); check(s.decks[0].tempo === 1 && s.decks[1].tempo === 1, 'beide wieder auf 0 %');
  // Beat FX: Wahlrad, Ziel, BEAT, ON/OFF
  const fx = async () => (await fetch(U + '/fx')).json();
  await midi('94257f', '94107f', '944b7f', '944b00', '94467f', 'b40260', 'b42200'); await wait(200); let f = await fx();
  check(f.name === 'TRANS' && f.value === '3/4' && f.on && f.target === 0 && Math.abs(f.bpm - 140) < 0.1, 'Beat FX: TRANS, 3/4, Kanal 1, Tempo vom Deck', JSON.stringify(f));
  await midi('944600', '94147f'); await wait(100); f = await fx(); check(!f.on && f.target === 4, 'Beat FX aus, Ziel Master');
  // Master Tempo und Key Sync
  s = await state(); check(s.decks[0].mt && s.decks[1].mt, 'MASTER TEMPO ist an'); await midi('911a7f'); await wait(100); check(!(await state()).decks[1].mt, 'Taste: aus'); await midi('911a7f');
  const feld = () => b.js("(e => e && e.textContent + (e.classList.contains('sync') ? ' an' : ''))(document.querySelector('.deck[data-i=\"1\"] .key'))");
  await midi('91657f'); await wait(300); s = await state(); let shown = await feld(); check(s.decks[1].ks && s.decks[1].shift && shown === `${s.decks[1].key}${s.decks[1].shift > 0 ? '+' : '−'}${Math.abs(s.decks[1].shift)} an`, 'KEY SYNC, Monitor zeigt neue Tonart', `Deck 1 ${grid[0].key}, Deck 2 ${grid[1].key}, Monitor ${shown}`); await b.shot('8-keysync.png');
  const an = () => b.js("[...document.querySelectorAll('.deck[data-i=\"1\"] .flags span')].filter(e => e.offsetWidth).map(e => e.className).join(' ')"), beide = await an(); await midi('911a7f'); await wait(200); const ohne = await an(); await midi('911a7f'); check(beide === 'mt ks' && ohne === 'ks', 'Tempo-Feld zeigt Master Tempo und Key Sync nur, solange sie an sind', `${beide} / ${ohne}`);
  await midi('91647f'); await wait(100); check((await state()).decks[1].shift === 0 && !(await feld()).includes('an'), 'KEY RESET');
  // Track Search
  await midi('905e7f'); await wait(150); s = await state(); check(s.decks[0].playing && s.decks[0].time < 1, 'TRACK SEARCH zurück im Lauf: an den Anfang');
  await midi('90717f'); await wait(500); await midi('907100'); await wait(60); s = await state(); check(s.decks[0].time > 5, 'gehalten: schnell vor', s.decks[0].time);
  await midi('900b7f'); await wait(200); const alt = (await state()).decks[0].track; await midi('905f7f'); await wait(1500); s = await state(); check(s.decks[0].track && s.decks[0].track !== alt, 'TRACK SEARCH vor: nächster Track', s.decks[0].title);
  if ((await state()).decks[0].time > 1) { await midi('905e7f'); await wait(150); } await midi('905e7f'); await wait(1500); s = await state(); check(s.decks[0].track === alt, 'am Anfang zurück: voriger Track', s.decks[0].title); await midi('900b7f'); await wait(200);
  await midi('900c7f'); await wait(60); await midi('900c00'); await wait(200); s = await state(); check(!s.decks[0].playing, 'CUE hält an'); const cue = s.decks[0].time;
  await midi('97047f'); await midi('970400'); await midi('900b7f'); await wait(600); await midi('97047f'); await wait(100); s = await state(); check(s.decks[0].time - cue < 0.3, 'Pad 5: Hot Cue gesetzt und angesprungen');
  // Hot Cue auf den Monitoren, nach dem Neuladen und nach dem Löschen
  const pads = () => a.js("D[0].v.cues.filter(c => c.n).map(c => c.n + c.s.toFixed(2)).join(' ')"), hat = x => x.split(' ').find(y => y[0] === 'E'), wo = 'E' + s.decks[0].hot[4][0].toFixed(2);
  check(hat(await pads()) === wo, 'Hot Cue E steht auf dem Monitor', await pads()); await a.shot('9-hotcue.png');
  await midi('900b7f'); await midi('900c7f', '900c00'); await wait(200); const id = (await state()).decks[0].track;
  await midi('905f7f'); await wait(1500); const weg2 = (await state()).decks[0].track !== id; await midi('905e7f'); await wait(1500); s = await state();
  check(weg2 && s.decks[0].track === id && s.decks[0].hot[4] && 'E' + s.decks[0].hot[4][0].toFixed(2) === wo && hat(await pads()) === wo, 'nach dem Neuladen ist er noch da', await pads());
  await midi('98047f', '980400'); await wait(300); check(!(await state()).decks[0].hot[4] && !hat(await pads()), 'SHIFT + Pad löscht ihn');
  await midi('96467f'); await wait(100); check(!(await state()).loading[0], 'LOAD ohne offene Library tut nichts Falsches');
  if ((await state()).browse.open) await post('/lib', { kind: 'view' });      // mit offener Liste gehört SHIFT+VIEW zum Sortieren
  await midi('96687f'); await wait(500); s = await state(); check(s.ui.view === 'dual', 'SHIFT+VIEW: zwei Decks je Monitor'); await a.shot('6-zwei.png'); await midi('96687f'); await wait(300);
  const c = await page(U + '/?deck=both'); await wait(1500); check(await c.js("view === 'duo' && document.querySelectorAll('.deck').length === 2 && document.documentElement.scrollWidth <= innerWidth") && (await state()).ui.view === 'solo', 'deck=both: beide Seiten auf einem Bildschirm'); await c.shot('8-beide.png'); check(!c.errors.length, 'deck=both ohne Skriptfehler', c.errors[0] || '');
  await midi('96657f'); const zeilen = await a.js("(SRC.openSet?.(true), 1)"); await wait(400); await a.shot('7-einstellungen.png'); check(await a.js("[...document.querySelectorAll('.sr')].every(r => r.getBoundingClientRect().bottom <= 600)") && await a.js("document.querySelectorAll('.sr').length") === 9, 'Einstellungen passen auf den Monitor');
  const st = await (await fetch(U + '/status')).json(); console.log('   ', JSON.stringify(st)); check(st.over <= 2, 'Ton rechtzeitig berechnet, zu spät', st.over);
  check(!a.errors.length && !b.errors.length, 'keine Skriptfehler', [...a.errors, ...b.errors].slice(0, 2).join(' / '));
  const evil = await fetch(U + '/quit', { method: 'POST', headers: { Origin: 'http://example.com' } }).catch(() => null); check(evil?.status === 403, 'fremde Webseiten werden abgewiesen');
} catch (e) { console.log(e); bad++; }
finally { await post('/quit', {}).catch(() => {}); await wait(600); player.kill(); chrome.kill(); }
console.log(bad ? 'NICHT BESTANDEN' : 'BESTANDEN'); process.exit(bad ? 1 : 0);
