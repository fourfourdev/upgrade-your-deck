// Prüft Störungen im laufenden Betrieb ohne DDJ: Controller und Stick ab und an, kaputte Daten, fremde Anfragen, Klicks während eines Umbaus.
// Aufruf: node stoerung.mjs STICK_A STICK_B ARBEITSORDNER [TEIL ...], Sticks aus make_stick.py   Teile: controller library klicks restzeit backspin stick hotcues kaputt tempo server
// Die beiden Sticks dürfen dieselben Track-Nummern und Pfade haben. Sie werden nur gelesen, geschrieben wird höchstens auf Kopien. STICK_K = Stick mit kaputten Zeichen. Mit WEB und PLAYER prüft man einen anderen Stand. PORT_PLUS verschiebt die Ports, damit zwei Prüfungen nebeneinander laufen.
import { spawn } from 'node:child_process';
import { mkdirSync, writeFileSync, truncateSync, readdirSync, rmSync, symlinkSync, existsSync, readFileSync, cpSync } from 'node:fs';
import { connect } from 'node:net';
import { dirname, join, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';
const [A, B, TMP, ...only] = process.argv.slice(2), HERE = dirname(fileURLToPath(import.meta.url)), wait = ms => new Promise(r => setTimeout(r, ms));
const WEB = process.env.WEB || join(HERE, '../web'), EXE = process.env.PLAYER || join(HERE, '../build/Release/player.exe');
let bad = 0; const check = (ok, t, x = '') => { console.log(`  ${ok ? 'ok    ' : 'FEHLER'}  ${t}${x !== '' ? ': ' + x : ''}`); if (!ok) bad++; };
const until = async (f, ms = 6000) => { const t0 = Date.now(); for (;;) { let v; try { v = await f(); } catch { v = null; } if (v) return v; if (Date.now() - t0 > ms) return v; await wait(30); } };

class Rig {      // ein Player mit eigenem Ordner, eigenem Port und auf Wunsch Chrome
  constructor(name, port) { this.port = port += +process.env.PORT_PLUS || 0; this.U = `http://127.0.0.1:${port}`; this.dir = join(TMP, name); rmSync(this.dir, { recursive: true, force: true }); mkdirSync(join(this.dir, 'daten'), { recursive: true }); this.stick = join(this.dir, 'stick'); }
  plug(src) { symlinkSync(resolve(src), this.stick, 'junction'); }
  pull() { rmSync(this.stick, { recursive: false, force: true }); }
  async start(...extra) {
    this.pl = spawn(EXE, ['--no-ddj', ...(this.write ? [] : ['--stick-read-only']), '--web', WEB, '--port', this.port, '--stick', this.stick, '--data', join(this.dir, 'daten'), ...extra], { stdio: 'ignore', windowsHide: true });
    this.gone = false; this.pl.on('exit', c => { this.gone = true; this.code = c; }); return until(() => this.status());
  }
  async status() { return (await fetch(this.U + '/status')).json(); }
  post(p, o) { return fetch(this.U + p, { method: 'POST', body: JSON.stringify(o) }); }
  midi(...m) { return this.post('/sim', { midi: m.join('') }); }
  async state() { const r = await fetch(this.U + '/events'), rd = r.body.getReader(); let s = ''; while (!s.includes('\n\n')) s += Buffer.from((await rd.read()).value).toString(); rd.cancel(); return JSON.parse(s.slice(6, s.indexOf('\n\n'))); }
  async browse() { return (await fetch(this.U + '/browse')).json(); }
  async list() { await this.midi('b64001'); await wait(900); if ((await this.browse()).focus !== 'list') await this.midi('96467f'); return until(async () => (await this.browse()).focus === 'list'); }      // Library auf, erste Playlist
  async load(d, row) { await this.list(); if (row) await this.midi(...Array(row).fill('b64001')); await this.midi(d ? '96477f' : '96467f'); const s = await until(async () => { const s = await this.state(); return s.decks[d].track && !s.loading[d] && s; }); await wait(700); return s; }
  async chrome(w = 1024, h = 600) {
    this.cdp = this.port + 500; this.ch = spawn('C:/Program Files/Google/Chrome/Application/chrome.exe', ['--headless=new', `--remote-debugging-port=${this.cdp}`, `--user-data-dir=${join(this.dir, 'chrome')}`, '--no-first-run', `--window-size=${w},${h}`, '--mute-audio', 'about:blank'], { stdio: 'ignore', windowsHide: true });
    await until(async () => (await fetch(`http://127.0.0.1:${this.cdp}/json/version`)).ok, 15000);
  }
  async page(q, w = 1024, h = 600) {
    const t = await (await fetch(`http://127.0.0.1:${this.cdp}/json/new?${encodeURIComponent(this.U + '/?deck=' + q)}`, { method: 'PUT' })).json(), ws = new WebSocket(t.webSocketDebuggerUrl); await new Promise(r => ws.onopen = r);
    let n = 0; const P = new Map(), errors = []; ws.onmessage = e => { const m = JSON.parse(e.data); if (m.id) { P.get(m.id)?.(m); P.delete(m.id); } else if (m.method === 'Runtime.exceptionThrown') errors.push(m.params.exceptionDetails.exception?.description || m.params.exceptionDetails.text); };
    const send = (method, params = {}) => new Promise(r => { P.set(++n, r); ws.send(JSON.stringify({ id: n, method, params })); });
    await send('Runtime.enable'); await send('Page.enable'); await send('Emulation.setDeviceMetricsOverride', { width: w, height: h, deviceScaleFactor: 1, mobile: false }); await send('Page.bringToFront'); await until(async () => (await send('Runtime.evaluate', { expression: "document.readyState === 'complete' && typeof build === 'function' && !!document.querySelector('#screen').children.length", returnByValue: true })).result?.result?.value, 15000); await wait(300);
    const js = async x => (await send('Runtime.evaluate', { expression: x, returnByValue: true, awaitPromise: true })).result?.result?.value, dir = this.dir;
    const mouse = (type, x, y) => send('Input.dispatchMouseEvent', { type, x, y, button: 'left', buttons: type === 'mousePressed' ? 1 : 0, clickCount: 1 });
    const at = sel => js(`(e => { if (!e) return null; const r = e.getBoundingClientRect(); return [r.x + r.width / 2, r.y + r.height / 2]; })(${sel.startsWith('(') ? sel : `document.querySelector(${JSON.stringify(sel)})`})`);
    const page = { errors, js, at, front: () => send('Page.bringToFront'), press: (x, y) => mouse('mousePressed', x, y), release: (x, y) => mouse('mouseReleased', x, y),
      click: async (sel, hold = 60) => { const p = await at(sel); if (!p) return false; await mouse('mousePressed', ...p); await wait(hold); await mouse('mouseReleased', ...p); return true; },
      shot: async f => { await send('Page.bringToFront'); await wait(200); const m = await send('Page.captureScreenshot', { format: 'png' }); if (m.result) writeFileSync(join(dir, f), Buffer.from(m.result.data, 'base64')); } };
    return page;
  }
  async stop() { await this.post('/quit', {}).catch(() => {}); await until(() => this.gone, 5000); this.pl?.kill(); this.ch?.kill(); if (existsSync(this.stick)) this.pull(); }
}
const alertOf = s => (s.alerts || []).map(a => a.text).join(' | ');

const TEILE = {
  async controller() {
    const r = new Rig('controller', 18801); r.plug(A); await r.start();
    try {
      await until(async () => (await r.state()).connected); await r.chrome(); const p = await r.page(1); await p.shot('0.png');
      await r.midi('b0137f', 'b1137f'); await r.load(0, 0); await r.midi('900b7f'); await wait(500);
      let s = await r.state(), st = await r.status(); check(s.decks[0].playing && !alertOf(s) && st.ddj && st.sound !== false, 'Deck läuft, keine Meldung');
      await r.midi('90367f');      // Hand auf dem Teller, während das Kabel rausgeht
      await r.post('/sim', { hid: Buffer.from([0, 0x20, 0x08, 0, 0xC9, 0, 0, 0, 0, ...Array(55).fill(0)]).toString('hex') }); await wait(100);
      const t0 = Date.now(); await r.post('/sim', { controller: 'out' }); s = await until(async () => { const s = await r.state(); return alertOf(s) && s; }, 5000);
      check(s && /Check the USB cable/.test(alertOf(s)), 'Controller ab: Meldung auf den Screens', s ? `${alertOf(s)} (${Date.now() - t0} ms)` : 'keine');
      await wait(400); check(await p.js("!document.querySelector('#alert')?.hidden && document.querySelector('#alert').textContent") === 'Controller disconnected. Check the USB cable.', 'sichtbar über die ganze Breite, obwohl ein Track geladen ist'); await p.shot('1-ab-solo.png');
      const b0 = (await r.status()).blocks; await wait(600); st = await r.status(); check(!st.ddj && st.error && st.blocks === b0, 'Status sagt es auch: kein Controller, kein Ton', st.error);
      const x0 = (await r.state()).decks[0]; await wait(1000); const x1 = (await r.state()).decks[0]; check(x1.playing && Math.abs((x1.time - x0.time) / (x1.stamp - x0.stamp) - 1) < .02, 'der Track läuft weiter, auch mit der Hand auf dem Teller', ((x1.time - x0.time) / (x1.stamp - x0.stamp)).toFixed(3));
      for (const v of ['dual', 'duo', 'quad']) { await r.post('/ui', { view: v }); await wait(400); await p.shot(`1-ab-${v}.png`); check(await p.js("document.querySelector('#screen').getBoundingClientRect().bottom <= innerHeight + 1 && [...document.querySelectorAll('.deck')].every(d => d.getBoundingClientRect().bottom <= innerHeight + 1)"), `Meldung verdeckt nichts: ${v}`); }
      await r.post('/ui', { view: 'solo', open: 'true' }); await wait(400); await p.shot('1-ab-einstellungen.png'); check(await p.js("[...document.querySelectorAll('.sr')].every(r => r.getBoundingClientRect().bottom <= innerHeight)"), 'Einstellungen passen auch mit Meldung'); await r.post('/ui', { open: 'false' });
      await r.post('/sim', { controller: 'in' }); s = await until(async () => { const s = await r.state(); return !alertOf(s) && s.ddj && s; }, 5000); check(!!s, 'wieder dran: ohne Neustart verbunden, Meldung weg');
      const b1 = (await r.status()).blocks; await wait(400); check((await r.status()).blocks > b1, 'der Ton läuft wieder'); await r.midi('900b7f'); await wait(200); check(!(await r.state()).decks[0].playing, 'die Tasten gehen wieder');
      check(!p.errors.length, 'keine Skriptfehler', p.errors[0] || '');
    } finally { await r.stop(); }
  },
  // Tippen in der Library: die Zeile unter dem Finger bleibt, wo sie ist, und genau sie wird geladen
  async library() {
    const r = new Rig('library', 18802); r.plug(A); await r.start();
    try {
      await until(async () => (await r.state()).connected); await r.chrome();
      const p = await r.page(1), sicht = "[...document.querySelectorAll('.row')].map(e => e.querySelector('.t b')?.textContent)", box = "(e => { const r = e.getBoundingClientRect(); return [r.x + 90, r.y + r.height / 2]; })";
      const tapAt = async (pg, xy) => { await pg.press(...xy); await wait(50); await pg.release(...xy); await wait(350); };
      let falsch = [], bewegt = 0;
      for (const n of [6, 0, 3, 5, 1, 6]) {      // auch die Zeilen am Rand, dort rutschte die Liste
        await r.midi('900c7f', '900c00'); await r.list(); await wait(500); await r.midi(...Array(30).fill('b6407f'), ...Array(12).fill('b64001')); await wait(400);
        await until(() => p.js(`document.querySelectorAll('.row .t b').length > ${n}`)); await wait(200); const vor = await p.js(sicht), xy = await p.js(`${box}(document.querySelectorAll('.row')[${n}])`), will = vor[n];
        await tapAt(p, xy); const nach = await p.js(sicht); if (nach.length && nach.join() !== vor.join()) bewegt++; await tapAt(p, xy);
        const s = await until(async () => { const s = await r.state(); return s.decks[0].track && !s.loading[0] && !s.browse.open && s; }, 2500); if (!s || s.decks[0].title !== will) falsch.push(`${will} -> ${s ? s.decks[0].title : 'nichts'}`);
        if (!s && (await r.state()).browse.open) await r.post('/lib', { kind: 'view', val: 0 }); await wait(700);
      }
      check(!bewegt, 'die Liste rutscht beim Tippen nicht', `${bewegt} von 6 Mal`); check(!falsch.length, 'zweimal tippen lädt genau diesen Track', falsch.join(', '));
      // geteiltes Bild: Knöpfe sagen, auf welches Deck
      const b = await r.page('both', 1280, 720); await r.midi('900c7f', '900c00', '910c7f', '910c00');
      for (const d of [0, 1]) {
        await r.list(); await until(() => b.js("document.querySelectorAll('.row .t b').length > 4")); await wait(500); const xy = await b.js(`${box}(document.querySelectorAll('.row')[${3 + d}])`), will = (await b.js(sicht))[3 + d]; await tapAt(b, xy); if (!d) await b.shot('geteilt.png');
        const da = await b.click(`[data-ld="${d}"]`); const s = da && await until(async () => { const s = await r.state(); return s.decks[d].title === will && !s.loading[d] && s; }, 3000); check(!!s, `geteilt: antippen und "Load ${d + 1}" lädt Deck ${d + 1}`, will); if (!s && (await r.state()).browse.open) await r.post('/lib', { kind: 'view', val: 0 }); await wait(900);
      }
      // Library und Einstellungen: nie verstellt ein Tipp in der Liste eine Einstellung
      await p.front(); await r.list(); await wait(400); await r.post('/ui', { open: 'true' }); await wait(300); let s = await r.state(); check(!s.browse.open && s.ui.open, 'Einstellungen auf: Library ist zu');
      const vorher = JSON.stringify({ ...s.ui, open: 0, si: 0 }); await r.post('/lib', { kind: 'view', val: 0 }); await wait(300); await r.post('/lib', { kind: 'tap', val: 2 }); await r.post('/lib', { kind: 'load', val: 1 }); await r.post('/lib', { kind: 'back', val: 0 }); await wait(300); s = await r.state();
      check(JSON.stringify({ ...s.ui, open: 0, si: 0 }) === vorher && !s.ui.open, 'Tippen in der Library ändert keine Einstellung');
      check(!p.errors.length && !b.errors.length, 'keine Skriptfehler', [...p.errors, ...b.errors][0] || '');
    } finally { await r.stop(); }
  },
  // Knöpfe, Layout und gemeinsame Werte; Klicks, während das Bild neu gebaut wird
  async klicks() {
    const r = new Rig('klicks', 18803); r.plug(A); await r.start();
    try {
      await until(async () => (await r.state()).connected); await r.chrome(); await r.midi('b0137f', 'b1137f'); await r.load(0, 0); await r.midi('900b7f');
      const p = await r.page(1), held = async (sel, umbau) => { const xy = await p.at(sel); if (!xy) return false; await p.press(...xy); await wait(60); await umbau(); await wait(120); await p.release(...xy); await wait(300); return true; };
      await held('.head', () => p.js('build()')); check(await until(async () => (await r.state()).browse.open, 3000), 'Titel gedrückt, Bild neu gebaut: Library geht trotzdem auf'); await until(() => p.js("!!document.querySelector('.lh')")); await wait(300);
      const f0 = (await r.browse()).focus; await held('.lh', () => p.js('drawLib()')); check(f0 === 'list' && await until(async () => (await r.browse()).focus === 'tree', 3000), 'Kopfzeile gedrückt, Liste neu gezeichnet: Zurück zählt', f0); if ((await r.state()).browse.open) await r.post('/lib', { kind: 'view', val: 0 }); await wait(300);
      const t = () => p.js("document.querySelector('.tl').textContent"), t0 = await t(); await held('.time', () => wait(250)); check(await t() !== t0, 'Klick auf die laufende Zeit schaltet um', await t());
      await r.post('/ui', { open: 'true' }); await wait(300); const knopf = v => `(() => [...document.querySelectorAll('.sg button')].find(b => b.dataset.v === '${v}'))()`;
      await held(knopf('vor'), () => p.js('build()')); check((await r.state()).ui.pegel === 'vor', '"Level meters": Before fader wirkt', (await r.state()).ui.pegel); await held(knopf('nach'), () => wait(1)); check((await r.state()).ui.pegel === 'nach', 'und zurück');
      await r.post('/ui', { phase: 'block' }); await r.post('/ui', { look: 2 }); await wait(200); check((await r.state()).ui.phase === 'block', 'Design noch einmal gewählt: das Phasemeter bleibt', (await r.state()).ui.phase); await r.post('/ui', { open: 'false', phase: 'spur' });
      // zweites Fenster: Zoom und Zeitanzeige gelten für beide und überleben das Neuladen
      const q = await r.page(2), zz = async () => [await p.js('zoom'), await q.js('zoom')]; const z0 = await zz(); await p.js("document.querySelector('#stage').dispatchEvent(new WheelEvent('wheel', { deltaY: 1, bubbles: true, cancelable: true }))"); await wait(300); const z1 = await zz(); check(z1[0] === z1[1] && z1[0] !== z0[0], 'Zoom läuft links und rechts gleich', `${z0} -> ${z1}`);
      await q.js('location.reload()'); await wait(1200); await p.front(); const z2 = await zz(); check(z2[1] === z1[0] && await q.js("document.querySelector('.tl').textContent") === await t(), 'nach dem Neuladen gleich: Zoom und Zeitanzeige', z2.join());
      await r.midi('b66401'); await wait(300); const z3 = await zz(); check(z3[0] === z3[1] && z3[0] < z2[0], 'SHIFT+BROWSE am Controller: beide näher heran', z3.join());
      await wait(500); const datei = readFileSync(join(r.dir, 'daten', 'settings.txt'), 'utf8'); check(/zoom=\d/.test(datei) && /zeit=lauf/.test(datei), 'steht in settings.txt');
      check(!p.errors.length && !q.errors.length, 'keine Skriptfehler', [...p.errors, ...q.errors][0] || '');
    } finally { await r.stop(); }
    // Layout auf einem Bildschirm für beide Seiten: jeder angebotene Knopf zeigt danach genau sich selbst
    const o = new Rig('layout', 18804); o.plug(A); await o.start();
    try {
      await o.chrome(1280, 720); const p = await o.page('both', 1280, 720); await o.post('/ui', { open: 'true' }); await wait(400); const all = await p.js("[...document.querySelectorAll('.sr')].find(r => /Layout/.test(r.textContent)).querySelectorAll('button').length"), falsch = [];
      for (let i = 0; i < all; i++) { const k = `[...[...document.querySelectorAll('.sr')].find(r => /Layout/.test(r.textContent)).querySelectorAll('button')]`, n = await p.js(k + `[${i}].textContent`); await p.click(`(() => ${k}[${i}])()`); let nun; await until(async () => (nun = await p.js(k + ".filter(b => b.classList.contains('cur')).map(b => b.textContent).join()")) === n, 3000); if (nun !== n) falsch.push(`${n} -> ${nun}`); }
      check(!falsch.length, 'Layout springt nicht auf etwas anderes', falsch.join(', ') || `${all} Möglichkeiten`);
      await o.post('/ui', { open: 'false', view: 'duo' }); await o.midi('96687f'); await wait(300); check(await p.js('view') === 'quad', 'SHIFT+VIEW wechselt sichtbar'); await o.midi('96687f'); await wait(300); check(await p.js('view') === 'duo', 'und zurück');
    } finally { await o.stop(); }
  },
  // die letzten 30 Sekunden: die Zeit bleibt lesbar
  async restzeit() {
    const r = new Rig('restzeit', 18805); r.plug(A); await r.start();
    try {
      await until(async () => (await r.state()).connected); await r.chrome(); await r.midi('b0137f'); await r.load(0, 0); await r.midi('900b7f'); await r.midi('90717f'); await until(async () => (await r.state()).decks[0].time > 35, 15000); await r.midi('907100');
      const p = await r.page(1);
      for (const [v, sel] of [['solo', '.warn .time'], ['duo', '.warn .time'], ['quad', '.warn .time'], ['solo', '.fd.warn .r']]) {
        await r.post('/ui', { view: v }); if (sel.startsWith('.fd')) await r.post('/lib', { kind: 'view', val: 0 }); await wait(300);
        const x = JSON.parse(await p.js(`(async () => { let lo = 1, n = 0, rahmen = new Set(); const t0 = performance.now(); while (performance.now() - t0 < 1300) { await new Promise(requestAnimationFrame); const e = document.querySelector('${sel}'); if (!e) continue; n++; lo = Math.min(lo, +getComputedStyle(e).opacity); for (const q of ['.warn', '.warn .bar', '.warn .info', '.fd.warn']) { const w = document.querySelector(q); if (w) rahmen.add(getComputedStyle(w, '::after').opacity); } } return JSON.stringify({ lo, n, blinkt: rahmen.size > 1 }); })()`));
        check(x.n > 10 && x.lo === 1 && x.blinkt, `letzte 30 s, ${sel.startsWith('.fd') ? 'Library' : v}: Zeit immer voll sichtbar, nur der Rahmen blinkt`, JSON.stringify(x)); await p.shot(`rest-${v}${sel.startsWith('.fd') ? '-library' : ''}.png`);
      }
    } finally { await r.stop(); }
  },
  // Backspin: die Screens legen denselben Weg zurück wie der Ton und hängen kaum hinterher
  async backspin() {
    const r = new Rig('backspin', 18810); r.plug(A); await r.start();
    try {
      await until(async () => (await r.state()).connected); await r.chrome(); await r.midi('b0137f'); await r.load(0, 0); await r.midi('900b7f'); await until(async () => (await r.state()).decks[0].time > 12, 20000); const p = await r.page(1); await wait(500);
      await p.js("window.W = []; window.Z = []; { const alt = take; take = st => { W.push([st.decks[0].stamp, st.decks[0].time]); alt(st); }; es.onmessage = e => take(JSON.parse(e.data)); } (function f(t) { Z.push([t / 1000 - CLK, D[0].pos]); requestAnimationFrame(f); })(performance.now()); 1");
      let pos = 0; const hid = (flags, d) => { pos = (pos + Math.round(d)) & 65535; const b = Buffer.alloc(64); b[1] = 0x20; b[2] = flags; b[4] = 0xC9; b.writeUInt16LE(pos, 5); return r.post('/sim', { hid: b.toString('hex') }); };
      // anreißen mit achtfachem Tempo, loslassen, ausrollen; 7,2 Ticks je ms sind normales Tempo
      const t0 = performance.now(); let last = t0; for (;;) { const t = performance.now(), a = (t - t0) / 1000; if (a > 1.6) break; const v = a < .15 ? -8 * a / .15 : -8 * Math.exp(-(a - .15) * 2.5); await hid(a < .15 ? 0x2A : 0x22, v * 7.2 * (t - last)); last = t; await wait(3); } await hid(0x12, 0); await wait(700);
      const { W, Z } = JSON.parse(await p.js('JSON.stringify({ W, Z })')), at = t => { let i = W.findIndex(w => w[0] >= t); if (i < 1) return null; const [a, b] = [W[i - 1], W[i]]; return a[1] + (b[1] - a[1]) * (t - a[0]) / (b[0] - a[0]); };
      const hi = Math.max(...W.map(w => w[1])), i0 = W.findIndex(w => w[1] === hi), ende = W.slice(i0).findIndex((w, i, a) => i > 5 && a[i + 1] && a[i + 1][1] > w[1] + .001) + i0, ta = W[i0][0], tb = W[ende][0], weg = hi - W[ende][1], F = Z.filter(z => z[0] > ta && z[0] < tb), bild = Math.max(...Z.map(z => z[1])) - Math.min(...F.map(z => z[1]), ...Z.filter(z => z[0] >= tb && z[0] < tb + .2).map(z => z[1]));
      let best = [1e9, 0]; for (let l = -10; l <= 120; l++) { let e = 0, n = 0; for (const [t, x] of F) { const y = at(t - l / 1000); if (y !== null) { e += (y - x) ** 2; n++; } } if (n && e / n < best[0]) best = [e / n, l]; } const fern = Math.max(...F.map(([t, x]) => Math.abs((at(t) ?? x) - x)));
      check(weg > 2 && Math.abs(bild / weg - 1) < .03, 'Backspin: derselbe Weg auf dem Screen wie im Ton', `${bild.toFixed(2)} von ${weg.toFixed(2)} s Musik in ${(tb - ta).toFixed(2)} s`); check(best[1] <= 35, 'Verzug des Bildes', `${best[1]} ms, höchstens ${fern.toFixed(2)} s Musik daneben, ${F.length} Bilder`);
      check(!p.errors.length, 'keine Skriptfehler', p.errors[0] || '');
    } finally { await r.stop(); }
  },
  // Stick im laufenden Betrieb ab, ein anderer mit denselben Nummern und Pfaden dran
  async stick() {
    const r = new Rig('stick', 18806); r.plug(A); await r.start();
    try {
      await until(async () => (await r.state()).connected); await r.chrome(); const p = await r.page(1); await r.midi('b0137f', 'b1137f'); await r.load(0, 1); await r.midi('900b7f'); await wait(600);
      let s = await r.state(); const id = s.decks[0].track, name = s.decks[0].title, welle = "document.querySelector('.deck') && D[act].v !== NT && !!D[act].v.W && !document.querySelector('.msg')?.textContent";
      const zeit = async ms => { const a = (await r.state()).decks[0]; await wait(ms); const b = (await r.state()).decks[0]; return b.playing ? (b.time - a.time) / (b.stamp - a.stamp) : 0; };
      const t0 = Date.now(); r.pull(); s = await until(async () => { const s = await r.state(); return /USB stick removed/.test(alertOf(s)) && s; }, 5000);
      check(!!s, 'Stick ab: Meldung', s ? `${alertOf(s)} (${Date.now() - t0} ms)` : 'keine'); const v = await zeit(1500); check(Math.abs(v - 1) < .02, 'der Track läuft weiter', v.toFixed(3));
      await wait(300); check(await p.js("D[act].v !== NT && !D[act].msg"), 'Titel und Waveform bleiben stehen'); await p.shot('1-ab.png');
      await p.js('location.reload()'); await wait(1500); check(await p.js("D[act].v !== NT && !D[act].msg"), 'auch nach dem Neuladen der Seite');
      await r.midi('b64001'); await wait(900); await r.midi('96467f'); await wait(300); await r.midi('b64001', '96477f'); await wait(300); await p.shot('2-library-leer.png'); s = await r.state(); check(!s.decks[1].track && s.decks[0].track === id, 'Library ohne Stick: nichts lädt, nichts stürzt ab'); await r.post('/lib', { kind: 'view', val: 0 }); await wait(700);
      r.plug(B); s = await until(async () => { const s = await r.state(); return s.connected && !alertOf(s) && s; }, 6000); check(!!s, 'anderer Stick dran: ohne Neustart gelesen, Meldung weg');
      if (!s) return; await r.midi('b64001'); await wait(900); await r.midi('96467f'); await wait(500); let b = await r.browse(); if (b.focus !== 'list') { await r.midi('96467f'); await wait(400); b = await r.browse(); }
      check(b.count === 9 && b.rows.every(x => /^Beta/.test(x.title)), 'die Library zeigt den neuen Stick', b.rows[0]?.title); check(!b.rows.some(x => x.id === id), 'seine Tracks haben eigene Nummern'); check(!b.rows.some(x => x.on || x.loaded), 'keiner gilt als geladen');
      await r.midi('b64001', '96477f'); s = await until(async () => { const s = await r.state(); return s.decks[1].track && !s.loading[1] && s; }); check(s && /^Beta/.test(s.decks[1].title) && s.decks[0].title === name && s.decks[0].playing, 'vom neuen Stick laden, Deck 1 läuft weiter', s ? `${s.decks[0].title} | ${s.decks[1].title}` : 'nichts');
      const tj = await (await fetch(r.U + '/track/' + s.decks[1].track)).json(), t1 = await (await fetch(r.U + '/track/' + id)).json(); check(tj.title === s.decks[1].title && t1.title === name, 'beide Decks zeigen ihren eigenen Track', `${t1.title} | ${tj.title}`);
      // kurz raus und wieder rein: dieselben Nummern, nichts wird doppelt
      r.pull(); await until(async () => !(await r.state()).connected, 5000); r.plug(A); await until(async () => (await r.state()).connected, 6000); await r.list(); b = await r.browse(); check(b.rows.some(x => x.id === id && x.title === name), 'erster Stick wieder dran: der geladene Track wird wiedererkannt'); await p.shot('3-wieder.png');
      const w = await zeit(1000); check(Math.abs(w - 1) < .02, 'Deck 1 lief die ganze Zeit', w.toFixed(3)); check(!p.errors.length, 'keine Skriptfehler', p.errors[0] || '');
    } finally { await r.stop(); }
  },
  // Hot Cues: nie auf den Stick eines anderen DJs, und was dort neuer ist, gilt
  async hotcues() {
    const r = new Rig('hotcues', 18807), a = join(r.dir, 'kopieA'), b = join(r.dir, 'kopieB'), d1 = x => join(x, 'PIONEER/USBANLZ/P001/00000001/ANLZ0000'), all = x => ['.DAT', '.EXT'].map(e => readFileSync(d1(x) + e).toString('base64')).join(); for (const [q, z] of [[A, a], [B, b]]) cpSync(q, z, { recursive: true });
    const a0 = all(a), b0 = all(b), hot = async () => (await r.state()).decks[0].hot, zeile = () => { try { return readFileSync(join(r.dir, 'daten/hotcues.txt'), 'utf8'); } catch { return ''; } };
    r.write = true; r.plug(a); await r.start();
    try {
      // Voreinstellung: es wird gemerkt, aber nie geschrieben
      await until(async () => (await r.state()).connected); await r.load(0, 0); await r.midi('97007f', '970000'); await wait(600); check((await hot())[0] && zeile().includes('test1.wav') && all(a) === a0, 'Hot Cue gesetzt: auf dem Rechner gemerkt, der Stick bleibt unberührt');
      const start = async () => { await r.post('/quit', {}); await until(() => r.gone, 5000); writeFileSync(join(r.dir, 'daten/save-cues-to-stick.txt'), 'on'); await r.start(); await until(async () => (await r.state()).connected); };
      // der andere Stick hat denselben Pfad: Speichern ist jetzt an
      r.pull(); r.plug(b); await start(); await r.load(0, 0); await wait(2500); check(!(await hot())[0], 'Stick eines anderen DJs, gleicher Pfad: der Hot Cue taucht dort nicht auf'); check(all(b) === b0, 'und wird nicht darauf geschrieben'); check(zeile().includes('test1.wav'), 'er wartet weiter auf seinen Stick');
      r.pull(); await until(async () => !(await r.state()).connected, 5000); r.plug(a); await until(async () => (await r.state()).connected, 6000); await until(() => all(a) !== a0, 13000); await wait(300); check(all(a) !== a0 && !zeile().includes('test1.wav') && all(b) === b0, 'eigener Stick wieder dran: jetzt steht er darauf, der andere ist unverändert');
      await r.load(0, 0); check((await hot())[0], 'und wird von dort geladen');
      // im selben Lauf auch auf den zweiten Stick: beide Originale sind gesichert
      r.pull(); await until(async () => !(await r.state()).connected, 5000); r.plug(b); await until(async () => (await r.state()).connected, 6000); await r.load(0, 0); await r.midi('97007f', '970000'); await until(() => all(b) !== b0, 13000); await wait(300);
      const sich = join(r.dir, 'daten/stick-backup'), dat = readdirSync(sich, { recursive: true }).filter(f => f.endsWith('.EXT')).map(f => readFileSync(join(sich, f)).toString('base64')); check(all(b) !== b0 && dat.length === 2 && dat.includes(a0.split(',')[1]) && dat.includes(b0.split(',')[1]), 'von beiden Sticks liegt das Original in der Sicherung', dat.length); r.pull(); r.plug(a);
      // offline geändert, danach mit rekordbox auf dem Stick geändert (hier: Originaldatei zurück)
      await r.post('/quit', {}); await until(() => r.gone, 5000); writeFileSync(join(r.dir, 'daten/save-cues-to-stick.txt'), 'off'); await r.start(); await until(async () => (await r.state()).connected); await r.load(0, 0); await r.midi('98007f', '980000'); await wait(600); check(!(await hot())[0] && /^1 -1/m.test(zeile()), 'Hot Cue gelöscht, nur gemerkt');
      for (const [i, e] of ['.DAT', '.EXT'].entries()) writeFileSync(d1(a) + e, Buffer.from(a0.split(',')[i], 'base64')); await r.load(0, 0); check(!zeile().includes('test1.wav'), 'Stick inzwischen anders: die alte Notiz ist erledigt');
    } finally { await r.stop(); }
  },
  // Kaputte Zeichen in Titel und Pfad, fehlende und abgeschnittene Dateien
  async kaputt() {
    if (!process.env.STICK_K) return check(false, 'STICK_K fehlt');
    const r = new Rig('kaputt', 18808), k = join(r.dir, 'kopie'); cpSync(process.env.STICK_K, k, { recursive: true }); truncateSync(join(k, 'Contents/test5.wav'), 44 + 44100 * 4 * 9); r.plug(k); await r.start();
    try {
      await until(async () => (await r.state()).connected); await r.midi('b0137f', 'b1137f'); await r.load(1, 0); await r.midi('910b7f');
      for (const n of [1, 2, 3]) { await r.list(); await wait(300); await r.midi(...Array(12).fill('b6407f'), ...Array(n).fill('b64001')); const b = await r.browse(); await r.midi('96467f'); const s = await until(async () => { const s = await r.state(); return s.loading[0]?.err && s; }, 4000); check(s && !r.gone && s.decks[1].playing, `Track ${n + 1} lädt nicht, sagt warum, Deck 2 spielt weiter`, r.gone ? 'Player beendet, Code ' + r.code : `${JSON.stringify(b.rows[n]?.title)}: ${s?.loading[0]?.err}`); if (r.gone) return; await wait(800); }
      await r.list(); await wait(300); await r.midi(...Array(12).fill('b6407f'), ...Array(4).fill('b64001'), '96467f'); const s = await until(async () => { const s = await r.state(); return alertOf(s) && s; }, 5000); check(s && /incomplete/.test(alertOf(s)), 'abgeschnittene Datei: Meldung', s ? alertOf(s) : 'keine');
      await wait(800); await r.list(); await r.midi(...Array(12).fill('b6407f'), '96467f'); check(await until(async () => { const s = await r.state(); return s.decks[0].title === 'Kaputt 01' && !alertOf(s); }, 4000), 'nächster Track: Meldung weg');
    } finally { await r.stop(); }
  },
  // Tempofader: Was SYNC, ein neuer Anschluss oder der Deckwechsel verstellt hat, übernimmt der Fader erst, wenn er dort vorbeikommt
  async tempo() {
    const r = new Rig('tempo', 18810); r.plug(A); await r.start();
    const R = { 6: 6, 10: 10, 16: 16, WIDE: 100 }, tol = .02;
    const cc = (d, p, b) => { const f = .5 + p / 2 / b, w = Math.max(0, Math.min(16383, Math.round(f >= .5 ? 8192 + (f - .5) * 16382 : f * 16384))), h = x => x.toString(16).padStart(2, '0'); return `b${d}00${h(w >> 7)}b${d}20${h(w & 127)}`; };
    const pct = async d => (await r.state()).decks_usb[d].pct, near = (a, b) => Math.abs(a - b) < tol;
    const fader = async (d, p, b) => { await r.midi(cc(d, p, b)); await wait(70); return pct(d); };
    const slide = async (d, from, to, b, n = 12) => { for (let i = 1; i <= n; i++) await r.midi(cc(d, from + (to - from) * i / n, b)); await wait(70); return pct(d); };
    const range = async (d, name) => { for (let i = 0; i < 4 && (await r.state()).decks_usb[d].range !== name; i++) { await r.midi(`9${d}607f`); await wait(60); } return (await r.state()).decks_usb[d].range === name; };
    const play = async (d, on) => { if ((await r.state()).decks[d].playing !== on) await r.midi(`9${d}0b7f`); return until(async () => (await r.state()).decks[d].playing === on, 2000); };
    const sync = async (d, on) => { if ((await r.state()).decks_usb[d].sync !== on) await r.midi(`9${d}587f`); return until(async () => (await r.state()).decks_usb[d].sync === on, 2000); };
    // beide Decks frei, in der Mitte, Deck 1 ist Master und beide laufen vom Anfang
    const frisch = async name => {
      for (const d of [0, 1]) { await sync(d, false); await play(d, false); await range(d, name); await slide(d, -R[name], R[name], R[name], 40); await fader(d, 0, R[name]); await r.midi(`9${d}5e7f`); }
      await play(0, true); await until(async () => (await r.state()).master === 0, 2000); await play(1, true);
      const s = await r.state(); return s.master === 0 && [0, 1].every(d => s.decks_usb[d].range === name && s.decks_usb[d].pct === 0 && s.decks[d].playing);
    };
    try {
      await until(async () => (await r.state()).connected); await r.midi('b0137f', 'b1137f', 'b0337f', 'b1337f'); await r.load(0, 0); await r.load(1, 0);
      let s = await r.state(); check(s.decks[0].track && s.decks[0].track === s.decks[1].track, 'derselbe Track auf beiden Decks', s.decks[0].title);
      for (const [name, b] of Object.entries(R)) for (const dir of [1, -1]) {
        const wo = `Bereich ${name}, Fader ${dir > 0 ? 'unten' : 'oben'}`, t = +(dir * b * .25).toFixed(2), q = dir * b * .95;
        check(await frisch(name), `${wo}: Ausgangslage`);
        // ohne SYNC folgt das Tempo dem Fader sofort, auch bei großen Schritten
        const n1 = await fader(1, q, b), n2 = await fader(1, -q, b), n3 = await fader(1, q, b); check(near(n1, q) && near(n2, -q) && near(n3, q), `${wo}: ohne SYNC sofort`, `${n1} / ${n2} / ${n3} %`);
        // SYNC auf Deck 2, dann hört Deck 1 auf: Deck 2 wird selbst Master
        await fader(0, t, b); await sync(1, true); await until(async () => near(await pct(1), t), 2000); const v0 = await pct(1); await play(0, false); s = await until(async () => { const s = await r.state(); return s.master === 1 && s; }, 2000);
        check(near(v0, t) && s && s.decks_usb[1].sync, `${wo}: Deck 2 steht über SYNC auf ${t} % und ist jetzt Master`, v0);
        const a1 = await fader(1, q * .97, b), a2 = await slide(1, q * .97, t + dir * b * .03, b); check(near(a1, t) && near(a2, t), `${wo}: Fader bewegt, Tempo bleibt`, `${t} -> ${a1} / ${a2} %`);
        const z = t - dir * b * .1, a3 = await slide(1, t + dir * b * .03, z, b), a4 = await fader(1, q * .5, b); check(near(a3, z) && near(a4, q * .5), `${wo}: am Tempo vorbei greift er und folgt wieder sofort`, `${a3} / ${a4} %`);
        // Kabel ab, Fader verschoben, Kabel wieder dran: die Startmeldung meldet die neue Stellung
        const vor = await pct(1); await r.post('/sim', { controller: 'out' }); await until(async () => !(await r.state()).ddj, 6000); await r.post('/sim', { controller: 'in' }); await until(async () => (await r.state()).ddj, 6000);
        const c1 = await fader(1, q, b), c2 = await fader(1, q * .9, b); check((await r.state()).decks[1].playing && near(c1, vor) && near(c2, vor), `${wo}: neu verbunden, Fader steht woanders, Tempo bleibt`, `${vor} -> ${c1} / ${c2} %`);
        const c3 = await slide(1, q * .9, -q, b); check(near(c3, -q), `${wo}: danach am Tempo vorbei, er greift`, c3);
        const d1 = await fader(0, -t, b); check(!(await r.state()).decks[0].playing && near(d1, -t), `${wo}: das stehende Deck übernimmt die Stellung sofort`, d1);
      }
      const b = 10; await frisch('10');
      // neu verbunden, ohne dass jemand den Fader bewegt hat
      await fader(0, 3, b); await r.post('/sim', { controller: 'out' }); await until(async () => !(await r.state()).ddj, 6000); await r.post('/sim', { controller: 'in' }); await until(async () => (await r.state()).ddj, 6000);
      const e1 = await fader(0, 3, b), e2 = await fader(0, 7, b); check(near(e1, 3) && near(e2, 7), 'neu verbunden, Fader unverändert: er folgt sofort', `${e1} / ${e2} %`);
      // MASTER-Taste, während beide laufen
      await frisch('10'); await fader(1, 9, b); await fader(0, 2, b); await sync(1, true); await until(async () => near(await pct(1), 2), 2000); await r.midi('915c7f'); s = await until(async () => { const s = await r.state(); return s.master === 1 && s; }, 2000); const m1 = await fader(1, 8.8, b); check(s && near(m1, 2), 'MASTER gedrückt auf dem Deck mit SYNC: Tempo bleibt', m1);
      await r.midi('91607f'); await wait(80); s = await r.state(); check(near(s.decks_usb[1].pct, 2), 'Bereich gewechselt, solange der Fader wartet: Tempo bleibt', `${s.decks_usb[1].pct} %, Bereich ${s.decks_usb[1].range}`);
      // SYNC an und aus auf dem Master selbst verstellt nichts, also darf der Fader auch nicht hängen
      await frisch('10'); for (const [von, nach] of [[3.33, 6], [3.33, 1], [-4.44, -7], [-4.44, -1]]) { await fader(0, von, b); await sync(0, true); await sync(0, false); const x = await fader(0, nach, b); check(near(x, nach), `SYNC an und aus auf dem Master: Fader folgt weiter, ${von} -> ${nach}`, x); }
      // Deck 1 und 3 teilen sich einen Fader. Er wurde für Deck 3 bewegt, Deck 1 lief so lange weiter
      const links = k => r.post('/sim', { hid: Buffer.from([0, 0x20, 0, 0, k === 2 ? 0xD9 : 0xC9, ...Array(59).fill(0)]).toString('hex') });
      await range(2, '10');
      for (const dir of [1, -1]) {
        await frisch('10'); await fader(0, dir * 2, b); await links(2); await wait(60); const f1 = await slide(2, dir * 2, dir * 8, b), f2 = await pct(0); await links(0); await wait(60);
        const f3 = await fader(0, dir * 7.8, b), f4 = await slide(0, dir * 7.8, dir * 3, b), f5 = await slide(0, dir * 3, dir * 1, b); check(near(f1, dir * 8) && near(f2, dir * 2) && near(f3, dir * 2) && near(f4, dir * 2) && near(f5, dir), `Fader für Deck 3 bewegt, zurück auf Deck 1: ${dir > 0 ? 'plus' : 'minus'}`, `${f2} -> ${f3} / ${f4} / ${f5} %`);
      }
    } finally { await r.stop(); }
  },
  // Der lokale Server: nur die eigene Seite, und keine Anfrage beendet den Player
  async server() {
    const r = new Rig('server', 18809); r.plug(A); await r.start();
    const roh = text => new Promise(ok => { const c = connect(r.port, '127.0.0.1'); let s = ''; c.on('data', d => { s += d; if (s.includes('\r\n')) c.destroy(); }); c.on('close', () => ok(+(s.match(/^HTTP\S+ (\d+)/)?.[1] || 0))); c.on('error', () => ok(-1)); c.write(text); setTimeout(() => c.destroy(), 1500); });
    const frage = (host, extra = '') => roh(`GET /status HTTP/1.1\r\nHost: ${host}\r\n${extra}\r\n`);
    try {
      const P = r.port; for (const h of [`127.0.0.1:${P}`, `localhost:${P}`, `LOCALHOST:${P}`]) check(await frage(h) === 200, `Host ${h} darf`);
      for (const h of [`localhost.example.com:${P}`, `127.0.0.1.example.com:${P}`, `localhost@example.com`, `localhost:${P + 1}`, 'example.com', '127.0.0.1', '']) { const c = await frage(h); check(c !== 200 && c >= 0 && !r.gone, `Host "${h}" darf nicht`, c); if (r.gone) return; }
      check(await frage(`127.0.0.1:${P}`, 'Origin: http://example.com\r\n') !== 200, 'fremde Seite darf nicht');
      for (const t of ['GET /status HTTP/1.1\r\nHost:\r\n\r\n', 'GET /status HTTP/1.1\r\nHost:', 'GET /status HTTP/1.1\r\nHost:   \r\nOrigin:\r\n\r\n', 'GET\r\n\r\n', '\r\n\r\n', 'POST /ui HTTP/1.1\r\nHost: x\r\nContent-Length: -5\r\n\r\n', `POST /ui HTTP/1.1\r\nHost: 127.0.0.1:${P}\r\nContent-Length: 99999999999999999999\r\n\r\n`, `GET /%ff%fe%80 HTTP/1.1\r\nHost: 127.0.0.1:${P}\r\n\r\n`, `GET /\xe9\xff.js HTTP/1.1\r\nHost: 127.0.0.1:${P}\r\n\r\n`, `GET /../daten/settings.txt HTTP/1.1\r\nHost: 127.0.0.1:${P}\r\n\r\n`]) { const c = await roh(t); await wait(100); check(!r.gone && c !== 200, `übersteht ${JSON.stringify(t.slice(0, 60))}`, r.gone ? 'Player beendet' : c); if (r.gone) return; }
      check((await r.status()).version, 'antwortet danach normal');
    } finally { await r.stop(); }
  },
};
for (const [n, f] of Object.entries(TEILE)) if (!only.length || only.includes(n)) { console.log(n); try { await f(); } catch (e) { console.log(e); bad++; } }
console.log(bad ? 'NICHT BESTANDEN' : 'BESTANDEN'); process.exit(bad ? 1 : 0);
