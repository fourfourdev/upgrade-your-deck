// ============================================================================
//  Gemeinsamer Kern der Deck-Anzeige: Farben, Einstellungen, Aufbau, Zeichnen, Library.
//  Die Daten kommen aus live.js.
// ============================================================================
const CPS = 150, WARN = 30;
const $ = s => document.querySelector(s), esc = s => String(s ?? '').replace(/[&<>"]/g, c => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;' }[c]));
const bytes = s => Uint8Array.from(atob(s || ''), c => c.charCodeAt(0)), clamp = (a, b, x) => Math.max(a, Math.min(b, x));
const mmss = t => `${String(Math.floor(t / 60)).padStart(2, '0')}:${String(Math.floor(t % 60)).padStart(2, '0')}`;
// Tonarten einheitlich als Camelot: "Gbm" wird "11A"
const CAM = {}; 'Abm G#m,Ebm D#m,Bbm A#m,Fm,Cm,Gm,Dm,Am,Em,Bm Cbm,Gbm F#m,Dbm C#m'.split(',').forEach((x, i) => x.split(' ').forEach(k => { CAM[k] = i + 1 + 'A'; })); 'B Cb,Gb F#,Db C#,Ab G#,Eb D#,Bb A#,F,C,G,D,A,E'.split(',').forEach((x, i) => x.split(' ').forEach(k => { CAM[k] = i + 1 + 'B'; }));
const cam = k => CAM[k] || k || '';
// gleich, Nachbar oder Dur/Moll-Partner passt
const keyOf = d => d.key || d.v.key;      // nach KEY SYNC gilt die verschobene Tonart
const fits = (a, b) => { const p = k => { const m = /^(\d+)([AB])$/.exec(k || ''); return m && [+m[1], m[2]]; }, x = p(a), y = p(b); if (!x || !y) return false; const d = Math.abs(x[0] - y[0]); return x[1] === y[1] ? d === 0 || d === 1 || d === 11 : d === 0; };
const frac = (b, p) => { let lo = 0, hi = b.length - 1; while (lo < hi) { const m = (lo + hi + 1) >> 1; if (b[m] <= p) lo = m; else hi = m - 1; } const k = Math.max(0, Math.min(lo, b.length - 2)); return k + (p - b[k]) / (b[k + 1] - b[k]); };

// ---------- Farbwelten: eine Zeile = eine komplette Kombi. w = Waveform (Bass, Mitten, Überlappung, Höhen), lane = Spur des eigenen Decks, key = KEY SYNC (MASTER TEMPO ist red) ----------
const TH = {
  nacht: { n: 'Night', bg: '#07080a', panel: '#14161a', panel2: '#23272e', line: '#2f343c', text: '#f5f6f8', mute: '#9aa1ad', ph: '#626975', acc: '#1a6fd0', accT: '#ffffff', sel: '#153a63', on: '#ffb547', ok: '#3ddc97', red: '#ff3b3b', key: '#4aa3ff', lane: '#4aa3ff', w: ['#1f8fff', '#ff8b3d', '#c96a3c', '#fbf7ef'] },
  eis: { n: 'Ice', bg: '#040a0f', panel: '#0c1a24', panel2: '#162a37', line: '#234052', text: '#eefaff', mute: '#8fb0c0', ph: '#54717f', acc: '#4fd2f7', accT: '#04222d', sel: '#0f4156', on: '#ffd166', ok: '#4fe3a1', red: '#ff4b55', key: '#5cb0ff', lane: '#4fd2f7', w: ['#1767e0', '#41d3ff', '#1e9be0', '#ffffff'] },
  glut: { n: 'Ember', bg: '#0c0705', panel: '#1d120d', panel2: '#2f1e16', line: '#463026', text: '#fff3ea', mute: '#bea193', ph: '#7a6054', acc: '#ff8a2b', accT: '#2a1200', sel: '#5a2c0c', on: '#ffdb5c', ok: '#5fdc8c', red: '#ff3d3d', key: '#6fb0ff', lane: '#ff9d4d', w: ['#e8431c', '#ffb02e', '#f07a1c', '#fff4d6'] },
  neon: { n: 'Neon', bg: '#08050f', panel: '#171026', panel2: '#271b3f', line: '#3b2b5c', text: '#f8f3ff', mute: '#ad9fc9', ph: '#6b5d88', acc: '#8b45f5', accT: '#ffffff', sel: '#3d2170', on: '#ffe14d', ok: '#39e6a0', red: '#ff3f5f', key: '#6f9dff', lane: '#b98aff', w: ['#6f3cff', '#ff3fa4', '#b93ad6', '#fdf2ff'] },
  wald: { n: 'Forest', bg: '#050a07', panel: '#101b14', panel2: '#1d2d22', line: '#2e4435', text: '#f1f8ee', mute: '#9db5a2', ph: '#5f7665', acc: '#b7dd4a', accT: '#1a2600', sel: '#34491a', on: '#ffb547', ok: '#3ddc97', red: '#ff4a3d', key: '#57b4ff', lane: '#c6e860', w: ['#0f9d63', '#c9e250', '#64b64f', '#fbffe9'] },
  mono: { n: 'Mono', bg: '#060606', panel: '#161616', panel2: '#282828', line: '#383838', text: '#f7f7f7', mute: '#a6a6a6', ph: '#686868', acc: '#e9e9e9', accT: '#111111', sel: '#3a3a3a', on: '#ffb547', ok: '#3ddc97', red: '#ff3b3b', key: '#8db8e8', lane: '#f0f0f0', w: ['#6f757d', '#b4b9c0', '#8f959d', '#ffffff'] },
  tag: { n: 'Day', bg: '#eef0f3', panel: '#ffffff', panel2: '#dde1e7', line: '#c3c9d2', text: '#12151a', mute: '#555d69', ph: '#98a1ae', acc: '#0b5cc0', accT: '#ffffff', sel: '#cbe0fb', on: '#ffb31a', mast: '#a85f00', ok: '#078551', red: '#d91c1c', key: '#0b5cc0', lane: '#0b5cc0', w: ['#0a6fe0', '#f2801f', '#b4541c', '#fff3dc'] } };
// ---------- Einstellungen ----------
const LOOK = { 1: { phase: 'punkt', ms: 'aus' }, 2: { phase: 'spur', ms: 'an' } };
const S = { look: 2, theme: 'nacht', farbe: 'dezent', wave: 'theme', phase: 'spur', phase2: 'an', ms: 'an', pegel: 'nach' };
// Reihenfolge und Werte müssen zu anzeige.py passen: dort werden sie mit dem BROWSE-Regler bedient
const SETS = [
  ['look', 'Design', [[1, 'Classic'], [2, 'Modern']]], ['theme', 'Theme', Object.entries(TH).map(([k, t]) => [k, t.n])], ['farbe', 'Deck color', [['dezent', 'Subtle'], ['kraeftig', 'Bold']]], ['wave', 'Waveform', [['theme', 'Match theme'], ['std', 'Blue-orange'], ['rgb', 'RGB']]],
  ['phase', 'Phase meter', [['spur', 'Lanes'], ['punkt', 'Dot'], ['block', 'Blocks'], ['aus', 'Off']]], ['phase2', 'Phase meter (split)', [['an', 'On'], ['aus', 'Off']]], ['ms', 'Milliseconds', [['an', 'On'], ['aus', 'Off']]],
  ['view', 'Layout', [['solo', '1 Deck'], ['dual', '1/3 + 2/4'], ['duo', 'Split 2'], ['quad', 'Split 4']]],
  ['pegel', 'Level meters', [['nach', 'After fader'], ['vor', 'Before fader']]]];
let T, C;
// Deckfarbe "Kräftig": Flächen, Linien und Zahlen nehmen die Hauptfarbe der Farbwelt an
const mix = (a, b, f) => '#' + [1, 3, 5].map(i => Math.round(parseInt(a.substr(i, 2), 16) * f + parseInt(b.substr(i, 2), 16) * (1 - f)).toString(16).padStart(2, '0')).join('');
function strong(t) { const h = t.lane, day = t.bg > '#888888', m = f => mix(h, t.bg, f); return { ...t, bg: m(day ? .1 : .07), panel: m(day ? .26 : .27), panel2: m(.38), line: m(.42), ph: m(.6), mute: mix(t.text, h, day ? .55 : .5), digit: mix(h, t.text, day ? .75 : .72), sel: m(day ? .42 : .48) }; }
function paint() {      // Farben setzen
  T = TH[S.theme] || TH.nacht; if (S.farbe === 'kraeftig') T = strong(T); const w = (S.wave === 'std' ? TH.nacht : T).w; C = { low: w[0], mid: w[1], mix: w[2], high: w[3], rgb: S.wave === 'rgb', id: w.join('') + (S.wave === 'rgb') };
  const st = $('#screen').style; for (const k of ['bg', 'panel', 'panel2', 'line', 'text', 'mute', 'ph', 'acc', 'accT', 'sel', 'on', 'ok', 'red', 'key']) st.setProperty('--' + k, T[k]); st.setProperty('--mast', T.mast || T.on); st.setProperty('--digit', T.digit || T.text); $('#stage').style.background = T.bg;
}

// ---------- Zustand ----------
// Deck: v = sichtbarer Track, title/artist = was im Kopf steht, msg = Meldung {text, sub, grey} oder null
const NT = { id: 0, title: '', artist: '', key: '', cover: '', W: null, n: 0, dur: 0, beat: [], beats: [], bar: [], bpm: 0, cues: [], ovl: null };
const D = [0, 1, 2, 3].map(i => ({ i, v: NT, title: '', artist: '', pos: 0, dur: 0, bpm: 0, pct: 0, range: null, loop: null, playing: false, msg: null }));
let view = 'solo', act = 0, acts = [0], MASTER = 1, zoom = 4, elapsed = false, lib = false, setOpen = false, si = 0;
let VERSION = '';      // Versionsnummer des Players, steht oben in den Einstellungen
let SRC = {};      // Datenquelle: decks(), put(k, v), openSet(an), layouts, library(), track(zeile), open(no), again(id), load(id, deck), title(i), back()
const ZOOMS = [.5, 1, 2, 4, 8, 16, 32];
const nophase = () => S.phase === 'aus' || (view !== 'solo' && S.phase2 === 'aus');
const partner = () => act === MASTER ? (SRC.partner ? SRC.partner() : act % 2 ? act - 1 : act + 1) : MASTER;      // Vergleichsdeck für die Phase
const other = () => acts.length > 1 ? MASTER : partner();      // Vergleichsdeck in der Library. Geteilt: der DDJ verrät erst beim Drücken, welche Seite lädt, also zählt der Master
// Track aus den Analysedaten von rekordbox (gleiches Format für Demo und Live)
const HOT = ['#3ddc97', '#ff5fa2', '#b58cff', '#ffe14d', '#4aa3ff', '#ff8b3d', '#4fd2f7', '#c9e250'];
function makeTrack(j) {
  let W = bytes(j.pwv7);
  if (!W.length && j.pwv5) {      // ältere Analyse ohne 3-Band-Daten: aus der farbigen Waveform ableiten
    const p = bytes(j.pwv5), n = p.length / 2; W = new Uint8Array(n * 3);
    for (let i = 0; i < n; i++) { const v = p[2 * i] << 8 | p[2 * i + 1], h = (v >> 2 & 31) * 4, r = v >> 13 & 7, g = v >> 10 & 7, b = v >> 7 & 7, m = Math.max(r, g, b, 1); W[i * 3] = h * r / m; W[i * 3 + 1] = h * g / m * .8; W[i * 3 + 2] = h * b / m * .5; }
  }
  const n = W.length / 3, beat = (j.beat_ms || []).map(x => x / 1000), beats = j.beats || [], bpms = [].concat(j.bpm100 || []); let b = 0;
  const cues = (j.cues || []).map(c => ({ n: c.hot ? String.fromCharCode(64 + c.hot) : '', s: c.ms / 1000, e: c.loop_ms > c.ms ? c.loop_ms / 1000 : 0, c: c.hot ? (c.rgb && c.rgb.some(x => x > 24) ? `rgb(${c.rgb})` : HOT[(c.hot - 1) % 8]) : null })).sort((a, b) => a.s - b.s);
  return { id: j.id, title: j.title || j.name || '', artist: j.artist || '', key: cam(j.key), cover: j.cover || '', W: n > 1 ? W : null, n, dur: n > 1 ? n / CPS : 0, beat: beat.length > 1 ? beat : [], beats, rgb: n > 1 ? colors(j.pwv5, W, n) : null, bar: beats.map(x => x === 1 ? ++b : b), bpm: (bpms[Math.floor(bpms.length / 2)] || 0) / 100, cues, ovl: n > 1 ? shrink(W, 1400) : null };
}
// RGB-Waveform: Farbe je Spalte aus der rekordbox-Analyse (PWV5, 3 Bit je Kanal), sonst aus den drei Bändern angenähert
const bandRgb = (l, m, h) => { const k = Math.max(l, m, h, 1); l /= k; m /= k; h /= k; return vivid(1.21 * l - .15 * m - .04 * h - .16, -.22 * l + .78 * m + .06 * h + .08, -.17 * l + .52 * m + .69 * h + .19); };
const vivid = (r, g, b) => { const k = Math.max(r, g, b, .01), f = x => Math.round(238 * Math.max(.08, x / k) ** 1.15); return [f(r), f(g), f(b)]; };
function colors(p5, W, n) {
  const p = bytes(p5), o = new Uint8Array(n * 3); for (let i = 0; i < n; i++) { const v = 2 * i + 1 < p.length ? p[2 * i] << 8 | p[2 * i + 1] : 0; o.set(v >> 7 ? vivid(v >> 13 & 7, v >> 10 & 7, v >> 7 & 7) : bandRgb(W[i * 3], W[i * 3 + 1], W[i * 3 + 2]), i * 3); } return o;
}
// Farbe einer Übersichtsspalte: Mittel der Spalten, laute zählen mehr
const colAvg = (t, a, e) => { let r = 0, g = 0, b = 0, s = 1; for (let i = a; i < e; i++) { const k = Math.max(t.W[i * 3], t.W[i * 3 + 1]); r += t.rgb[i * 3] * k; g += t.rgb[i * 3 + 1] * k; b += t.rgb[i * 3 + 2] * k; s += k; } return vivid(r / s, g / s, b / s); };
// Übersicht aus der Detail-Waveform: je Spalte Mischung aus Mittelwert und Spitzen, je Track auf volle Höhe gebracht
function shrink(W, N) {
  const n = W.length / 3, o = new Float32Array(N * 3), tops = [];
  for (let i = 0; i < N; i++) {
    const a = Math.min(n - 1, Math.floor(i / N * n)), e = Math.max(a + 1, Math.floor((i + 1) / N * n));
    for (let k = 0; k < 3; k++) { const c = []; let s = 0; for (let x = a; x < e; x++) { const v = W[x * 3 + k]; c.push(v); s += v; } c.sort((p, q) => p - q); o[i * 3 + k] = .55 * s / c.length + .45 * c[Math.floor((c.length - 1) * .92)]; }
    tops.push(Math.max(o[i * 3], o[i * 3 + 1]));
  }
  tops.sort((p, q) => p - q); const f = 250 / Math.max(1, tops[Math.floor(N * .99)]); return Uint8Array.from(o, x => Math.min(255, x * f));
}

// ---------- Aufbau ----------
const svg = (w, h, p, sw = 3) => `<svg width="${w}" height="${h}" viewBox="0 0 ${w} ${h}" fill="none" stroke="currentColor" stroke-width="${sw}" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true">${p}</svg>`;
const LOOPI = svg(26, 22, '<path d="M4 10V9a4 4 0 0 1 4-4h14M18 1l4 4-4 4M22 12v1a4 4 0 0 1-4 4H4M8 21l-4-4 4-4"/>');
const FLOW = '<canvas class="flow"></canvas>';
// MASTER TEMPO und KEY SYNC, sichtbar nur solange sie an sind; auf schmalen Feldern steht die Kurzform
const FLAGS = '<div class="flags"><span class="mt" hidden><u>Master Tempo</u><s>MT</s></span><span class="ks" hidden><u>Key Sync</u><s>KEY</s></span></div>';
// Loop: Symbol, Länge und ein Balken, der mit dem Loop mitläuft
const LOOP = `<div class="loop num" hidden><span class="li">${LOOPI}</span><b></b><u></u><i></i></div>`;
const parts = {
  cover: `<div class="cover"><svg width="36" height="36" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true"><path d="M9 18V6l11-2v12"/><circle cx="6.5" cy="18" r="2.5"/><circle cx="17.5" cy="16" r="2.5"/></svg></div>`, name: `<div class="name"><b></b><i></i></div>`,
  time: `<div class="cell"><span class="lab tl"></span><div class="time num"></div></div>`, tempo: `<div class="cell"><span class="lab">Tempo<em> %</em></span><div class="tb"><div class="mid num tempo"></div><span class="range"></span>${FLAGS}</div></div>`,
  loop: `<div class="loopbox">${LOOP}</div>`, bpm: `<div class="cell bpm num"><span class="lab"><span class="tag">Master</span>BPM</span><span class="bv"></span></div>` };
let EL = [], AL = 0;      // AL: Höhe des Streifens mit Störungen; so viel gibt die Waveform ab, verdeckt wird nichts
function build() {
  const typing = document.activeElement === SQ, s = $('#screen'), np = nophase(), two = view === 'dual', show = SRC.decks(); s.className = [two ? 'duo dual' : view, np ? 'nophase' : '', lib ? 'libopen' : ''].join(' '); document.documentElement.classList.toggle('libopen', !!lib);
  const head = 'open" role="button" tabindex="0" aria-label="Open library"', wav = '<div class="wave"><canvas></canvas><div class="msg"></div></div>', ov = '<div class="over"><canvas></canvas></div>', no = i => `<div class="no num">${FLOW}<span>${i + 1}</span></div>`, cl = i => view === 'solo' || acts.includes(i) ? ' act' : '';
  const syn = np ? '' : two ? `<div class="sync two">${show.map(i => `<div class="${i === MASTER ? 'm' : ''}"><b>${i === MASTER ? 'Master' : 'Deck'} ${i + 1}</b><div><canvas data-i="${i}"></canvas></div></div>`).join('')}</div>` : '<div class="sync"><canvas></canvas></div>';
  const deck = {
    solo: i => `<section class="deck${cl(i)}" data-i="${i}"><div class="head ${head}>${no(i)}${parts.cover}${parts.name}<div class="meta num"><span class="len"></span><span class="orig"></span><span class="key"></span></div></div>${syn}${wav}<div class="vals">${parts.time}${parts.loop}${parts.tempo}${parts.bpm}</div>${ov}</section>`,
    duo: (i, low) => `<section class="deck${low ? ' low' : ''}${cl(i)}" data-i="${i}">${ov}<div class="bar ${head}>${no(i)}${parts.cover}${parts.name}${parts.loop}<span class="key num"></span>${parts.tempo}${parts.time}${parts.bpm}</div>${wav}</section>`,
    quad: i => `<section class="deck${cl(i)}" data-i="${i}"><div class="info ${head}><div class="q1">${no(i)}${parts.cover}${parts.name}</div><div class="q2"><div class="time num"></div><span class="tag">Master</span><div class="bpm num"><span class="bv"></span></div></div><div class="q3"><span class="key num"></span><span class="mid num tempo"></span><span class="range"></span>${FLAGS}${LOOP}</div><div class="pm"><canvas></canvas></div></div><div class="qr">${wav}${ov}</div></section>` }[two ? 'duo' : view];
  s.innerHTML = (view === 'duo' || two ? deck(show[0]) + syn + deck(show[1], true) : show.map(i => deck(i)).join('')) + (lib ? '<div class="lib"></div>' : '') + (setOpen ? '<div class="set"></div>' : '');
  EL = [...s.querySelectorAll('.deck')].map(el => { const r = { el, d: D[+el.dataset.i] }; for (const c of ['name b', 'name i', 'no', 'flow', 'cover', 'tl', 'len', 'orig', 'key', 'msg', 'tag', 'tempo', 'range', 'bv', 'loop', 'time', 'mt', 'ks']) r[c] = el.querySelector('.' + c); r.wave = el.querySelector('.wave canvas'); r.over = el.querySelector('.over canvas'); r.pm = el.querySelector('.pm canvas'); r.lb = r.loop.querySelector('b'); r.lu = r.loop.querySelector('u'); r.lr = r.loop.querySelector('i'); return r; });
  if (lib) { s.querySelector('.lib').replaceWith(LIB); if (typing) SQ.focus({ preventScroll: true }); } else libClosed();
  fit(); if (lib) drawLib(); if (setOpen) drawSet(); render(performance.now()); if (SRC.built) SRC.built();
}
const put1 = (e, h, ph) => { if (!e) return; if (e._h !== h) { e._h = h; e.innerHTML = h; } if (e._p !== ph) { e._p = ph; e.classList.toggle('ph', !!ph); } };
// Feld mit der Decknummer: Das Cover zerfließt schon im eigenen linken Drittel und läuft ohne Kante bis zum Rand aus.
// Die Abtastung wird nach links immer langsamer (am Übergang gleiche Steigung), dazu wächst die Unschärfe; daher sieht man nirgends einen Schnitt.
const EDGE = new Map(), MELT = .34;
function flow(r, url) {
  const no = r.no, cv = r.flow; no.classList.remove('has', 'hell'); if (!url) return;
  const w = no.clientWidth, h = no.clientHeight; if (!w || !h) return; const N = Math.round(96 * w / h), key = N + url;
  if (!EDGE.has(key)) { EDGE.set(key, new Promise(ok => { const im = new Image(); im.onload = () => { try { ok(edge(im, N)); } catch { ok(null); } }; im.onerror = () => { EDGE.delete(key); ok(null); }; im.src = url; })); if (EDGE.size > 40) EDGE.delete(EDGE.keys().next().value); }
  EDGE.get(key).then(e => { if (!e || r.cover._c !== url) return; cv.width = e.im.width; cv.height = e.im.height; cv.style.width = e.ruhig ? w + 1.5 + 'px' : w + h * MELT + 'px'; cv.getContext('2d').putImageData(e.im, 0, 0); no.classList.add('has'); no.classList.toggle('hell', e.light); });
}
function edgeRuhig(im) {
  const H = 64, N = 48, s = Math.min(im.naturalWidth, im.naturalHeight), c = new OffscreenCanvas(H, H), g = c.getContext('2d', { willReadFrequently: true }); g.drawImage(im, (im.naturalWidth - s) / 2, (im.naturalHeight - s) / 2, s, s, 0, 0, H, H);
  const p = g.getImageData(0, 0, 2, H).data, row = [], avg = [0, 0, 0]; for (let y = 0; y < H; y++) { row.push([0, 1, 2].map(k => (p[y * 8 + k] + p[y * 8 + 4 + k]) / 2)); row[y].forEach((v, k) => { avg[k] += v / H; }); }
  const o = new ImageData(N, H); for (let x = 0; x < N; x++) { const far = 1 - x / (N - 1), R = Math.round(far * 22), m = far * .55; for (let y = 0; y < H; y++) { const v = [0, 0, 0]; let n = 0; for (let i = Math.max(0, y - R); i <= Math.min(H - 1, y + R); i++) { const w = R + 1 - Math.abs(i - y); n += w; for (let k = 0; k < 3; k++) v[k] += row[i][k] * w; } const q = (y * N + x) * 4; for (let k = 0; k < 3; k++) o.data[q + k] = v[k] / n * (1 - m) + avg[k] * m; o.data[q + 3] = 255; } }
  return { im: o, light: avg[0] * .3 + avg[1] * .59 + avg[2] * .11 > 140 };
}
function edge(im, N) {
  const H = 96, A = Math.round(H * MELT), K = A * .92, W = N + A, s = Math.min(im.naturalWidth, im.naturalHeight), c = new OffscreenCanvas(H, H), g = c.getContext('2d', { willReadFrequently: true });
  g.imageSmoothingQuality = 'high'; g.drawImage(im, (im.naturalWidth - s) / 2, (im.naturalHeight - s) / 2, s, s, 0, 0, H, H);
  const p = g.getImageData(0, 0, H, H).data;
  // Klare Form auf ruhiger Fläche (rundes Logo, einfarbiger Grund): mindestens drei Ecken glatt und gleichfarbig, dann die Fläche nur fortführen, das Cover bleibt unberührt.
  const ecken = [[2, 2], [H - 12, 2], [2, H - 12], [H - 12, H - 12]].map(([x0, y0]) => { const m = [0, 0, 0]; let q = 0; for (let y = y0; y < y0 + 10; y++) for (let x = x0; x < x0 + 10; x++) for (let k = 0; k < 3; k++) { const v = p[(y * H + x) * 4 + k]; m[k] += v / 100; q += v * v / 300; } return { m, s: Math.sqrt(Math.max(0, q - (m[0] ** 2 + m[1] ** 2 + m[2] ** 2) / 3)) }; });
  const L = [], med = [0, 1, 2].map(k => { const q = []; for (let y = 0; y < H; y++) q.push((p[y * H * 4 + k] + p[(y * H + 1) * 4 + k]) / 2); L.push(q); return [...q].sort((a, b) => a - b)[H >> 1]; });
  let same = 0; for (let y = 0; y < H; y++) if (Math.hypot(L[0][y] - med[0], L[1][y] - med[1], L[2][y] - med[2]) < 34) same++;      // oder der ganze linke Rand ist eine einzige Farbe
  const glatt = ecken.filter(c => c.s < 14); if (same > H * .92 || glatt.some(c => glatt.filter(b => Math.hypot(...b.m.map((v, k) => v - c.m[k])) < 30).length > 2)) return Object.assign(edgeRuhig(im), { ruhig: true });
  const o = new ImageData(W, H), col = new Float32Array(H * 3), soft = t => t * t * (3 - 2 * t); let lum = 0, cnt = 0;
  for (let x = 0; x < W; x++) {
    const d = W - x - .5, t = d / W, sx = Math.max(0, A - K * (1 - Math.exp(-d / K)) - .5), x0 = Math.floor(sx), f = sx - x0, x1 = Math.min(H - 1, x0 + 1), R = 26 * t ** 1.5, alpha = Math.min(1, soft(Math.min(1, d / (A * .45))));
    for (let y = 0; y < H; y++) for (let k = 0; k < 3; k++) col[y * 3 + k] = p[(y * H + x0) * 4 + k] * (1 - f) + p[(y * H + x1) * 4 + k] * f;
    const n = Math.ceil(R * 2), sig = Math.max(.01, R * R * .5);
    for (let y = 0; y < H; y++) {
      const v = [0, 0, 0]; let sum = 0;
      for (let i = -n; i <= n; i++) { let j = y + i; j = j < 0 ? -j : j >= H ? 2 * H - 2 - j : j; j = Math.max(0, Math.min(H - 1, j)); const w = Math.exp(-i * i / sig / 2); sum += w; v[0] += col[j * 3] * w; v[1] += col[j * 3 + 1] * w; v[2] += col[j * 3 + 2] * w; }
      const q = (y * W + x) * 4, z = Math.random() - .5; for (let k = 0; k < 3; k++) o.data[q + k] = v[k] / sum + z;      // z: feines Rauschen gegen Streifen im Verlauf
      o.data[q + 3] = alpha * 255; if (x < N && y > H * .25 && y < H * .75) { lum += o.data[q] * .3 + o.data[q + 1] * .59 + o.data[q + 2] * .11; cnt++; }
    }
  }
  lum /= cnt; const light = lum > 150, dim = light ? 0 : Math.max(0, 1 - 80 / lum);      // mittlere Helligkeit: nach links abdunkeln, damit die weiße Zahl lesbar bleibt
  if (dim) for (let x = 0; x < W; x++) { const u = 1 - dim * soft(Math.min(1, Math.max(0, (W - x - A * .6) / N))); for (let y = 0; y < H; y++) for (let k = 0; k < 3; k++) o.data[(y * W + x) * 4 + k] *= u; }
  return { im: o, light };
}
// Texte eines Decks; schreibt nur, was sich geändert hat, läuft deshalb bei jedem Bild mit
function texts(r) {
  const d = r.d, v = d.v, has = d.dur > 0, left = Math.max(0, d.dur - d.pos);
  put1(r['name b'], esc(d.title) || '– – –', !d.title); put1(r['name i'], esc(d.artist), false);
  if (r.cover._c !== v.cover) { r.cover._c = v.cover; r.cover.classList.toggle('has', !!v.cover); r.cover.style.backgroundImage = v.cover ? `url("${v.cover}")` : ''; flow(r, v.cover); }
  put1(r.tl, elapsed ? 'Elapsed' : 'Remain', false); put1(r.len, has ? mmss(d.dur) : '--:--', !has); put1(r.orig, v.bpm ? v.bpm.toFixed(1) : '---.-', !v.bpm); put1(r.key, `<b>${keyOf(d) || '--'}</b>` + (d.ks || d.shift ? `<small>${d.shift > 0 ? '+' : d.shift < 0 ? '−' : '±'}${Math.abs(d.shift)}</small>` : ''), !v.key); r.key.classList.toggle('sync', !!d.ks);
  r.key.classList.toggle('fit', d.i !== MASTER && fits(keyOf(d), keyOf(D[MASTER]))); r.tag.hidden = d.i !== MASTER;
  put1(r.tempo, (d.pct < 0 ? '−' : '+') + Math.abs(d.pct).toFixed(2) + '<small> %</small>', false); const rg = d.range || ''; put1(r.range, rg === 'WIDE' ? rg : rg ? '±' + rg : '', false); const rc = 'range r' + (rg === 'WIDE' ? 'W' : rg); if (r._r !== rc) { r._r = rc; r.range.className = rc; } r.range.hidden = !rg;
  const bp = d.bpm > 0 ? d.bpm.toFixed(2).split('.') : ['---', '-']; put1(r.bv, `${bp[0]}<small>.${bp[1]}</small>`, !(d.bpm > 0));
  r.mt.hidden = !d.mt || !d.title; r.ks.hidden = !d.ks || !d.title;
  r.loop.hidden = !d.loop; if (d.loop) { const [a, b, t] = d.loop, [n, e] = t.split(' '); put1(r.lb, n, false); put1(r.lu, e || '', false); r.lr.style.transform = `scaleX(${clamp(0, 1, (d.pos - a) / (b - a)).toFixed(3)})`; }
  const sh = elapsed ? d.pos : left; put1(r.time, has ? `${mmss(sh)}<small>.${Math.floor(sh * 10 % 10)}</small>` : '--:--<small>.-</small>', !has);
  const m = d.msg; put1(r.msg, m ? `<div class="${m.grey ? 'grey' : ''}"><b>${esc(m.text)}</b>${m.sub ? `<span>${esc(m.sub)}</span>` : ''}</div>` : '', false); r.msg.classList.toggle('tief', !!(m && v.W && d.playing));
  const warn = has && left < WARN && d.playing; r.el.classList.toggle('warn', warn); r.el.classList.toggle('last', warn && left < 10);
}
function fit() {
  const [w, h] = view === 'solo' || view === 'dual' ? [1024, 600] : [1280, 720], st = $('#stage'), live = document.body.classList.contains('live'), nav = $('nav');
  if (!live) st.style.maxWidth = Math.max(560, Math.min(1280, (innerHeight - (nav ? nav.offsetHeight : 0) - 110) * w / h)) + 'px';
  const k = live ? Math.min(innerWidth / w, innerHeight / h) : st.clientWidth / w; if (live) st.style.width = w * k + 'px'; st.style.height = h * k + 'px'; const s = $('#screen'), al = $('#alert'); s.style.setProperty('--al', AL + 'px'); s.style.transform = `scale(${k})`; s.style.top = AL * k + 'px'; s.dataset.k = k; if (al) { al.style.transform = `scale(${k})`; al.style.width = w + 'px'; }
}

// ---------- Zeichnen ----------
const scaleK = () => Math.min(2, (+$('#screen').dataset.k || 1) * devicePixelRatio);
function ctx(cv) { const k = scaleK(), w = cv.clientWidth, h = cv.clientHeight, W = Math.max(1, Math.round(w * k)), H = Math.max(1, Math.round(h * k)); if (cv.width !== W || cv.height !== H) { cv.width = W; cv.height = H; } const g = cv.getContext('2d'); g.setTransform(k, 0, 0, k, 0, 0); g.clearRect(0, 0, w, h); return [g, w, h, k]; }
// Waveform in Kacheln vorzeichnen, beim Abspielen nur noch verschieben. z = Detailspalten je Bildpunkt (auch kleiner als 1)
const TILES = new Map(), TW = 1024;
function tile(t, z, k, H, n) {
  const id = [t.id, z, k.toFixed(3), H, n, C.id].join(); let c = TILES.get(id); if (c) return c;
  c = new OffscreenCanvas(TW, H); const g = c.getContext('2d'), cy = H / 2, f = (H / 2 - ({ quad: 17, dual: 19 }[view] || 24) * k) / 127, P = { low: new Path2D, mid: new Path2D, mix: new Path2D, high: new Path2D }, rgb = C.rgb && t.rgb;
  for (let X = 0; X < TW; X++) {
    const c0 = Math.floor((n * TW + X) / k), a = Math.floor(c0 * z), e = Math.min(t.n, Math.max(a + 1, Math.floor((c0 + 1) * z))); if (a < 0 || a >= t.n) continue;
    const lo = t.W[a * 3] * f, mi = t.W[a * 3 + 1] * f; let hi = 255; for (let i = a; i < e; i++) hi = Math.min(hi, t.W[i * 3 + 2]); hi *= f * .9;
    const A = Math.max(lo, mi), B = Math.min(lo, mi); if (rgb) { const q = a * 3, h = Math.max(A, hi), R = t.rgb[q], G = t.rgb[q + 1], L = t.rgb[q + 2]; g.fillStyle = `rgb(${R},${G},${L})`; g.fillRect(X, cy - h, 1, 2 * h); if (hi > 0) { g.fillStyle = `rgba(255,255,255,.2)`; g.fillRect(X, cy - Math.min(h, hi) * .8, 1, Math.min(h, hi) * 1.6); } continue; }
    (lo >= mi ? P.low : P.mid).rect(X, cy - A, 1, 2 * A); P.mix.rect(X, cy - B, 1, 2 * B); if (hi > 0) P.high.rect(X, cy - hi, 1, 2 * hi);
  }
  for (const n of ['low', 'mid', 'mix', 'high']) { g.fillStyle = C[n]; g.fill(P[n]); }
  TILES.set(id, c); if (TILES.size > 60) TILES.delete(TILES.keys().next().value); return c;
}
// Ganze Bildpunkte halten die Waveform scharf. Damit alle Decks im selben Bild weiterspringen, gibt ein gemeinsamer Takt den Schritt vor (dank Maßstab nach Tempo laufen alle gleich schnell);
// je Deck zählt nur der Abstand dazu, und der ändert sich erst bei einer echten Abweichung
let FRAME = 0;
function snap(d, o, speed) {
  if (!(d.run ?? d.playing)) {      // gerade angehalten: ein Rest von gut einem Bildpunkt bleibt stehen, statt sichtbar zurückzuzucken
    d.oq = undefined; if (d.po !== undefined && o <= d.po && d.po - o < 1.8) return d.po; d.po = undefined; return Math.round(o);
  }
  const s = FRAME / 1000 * speed, r = o - s; if (d.oq === undefined || Math.abs(r - d.oq) > .7) d.oq = Math.round(r); return d.po = Math.round(s) + d.oq;
}
function wave(cv, d) {
  const [g, w, h, k] = ctx(cv), cx = w / 2, cy = h / 2, t = d.v, one1 = S.look === 1, A = (a, c, f) => { g.globalAlpha = a; g.fillStyle = c; f(); g.globalAlpha = 1; };
  if (!t.W) { g.fillStyle = T.line; g.fillRect(0, cy - 1, w, 2); }
  if (!t.beat.length && !t.W) { for (let i = -48; i < 49; i++) { const one = i % 4 === 0, x = cx + i * 15.5, L = one ? 15 : 8; A(one ? .42 : 1, one ? T.red : T.line, () => { if (one1) g.fillRect(x - .5, 0, 1, h); else { g.fillRect(x - 1, 0, one ? 2 : 1, L); g.fillRect(x - 1, h - L, one ? 2 : 1, L); } }); } return; }
  // Maßstab folgt dem Tempo: laufen zwei Decks gleich schnell, sind ihre Beats auch gleich breit. Während der Regler bewegt wird, wird das alte Bild gestreckt, danach neu gezeichnet
  const Z = zoom * (d.rate || 1), now = performance.now(); if (d.zw !== Z) { d.zw = Z; d.zt = now; } if (!d.zr || d.zb !== zoom || (d.zr !== Z && (now - d.zt > 200 || Math.abs(d.zr / Z - 1) > .06))) { d.zr = Z; d.zb = zoom; }
  const zr = d.zr, sc = zr / Z, off = snap(d, d.pos * CPS / Z * k, CPS / zoom * k), c0 = Math.round(cx * k), x = s => (c0 + Math.round(s * CPS / Z * k) - off) / k, bp = t.bpm ? 60 / t.bpm * CPS / Z : 20;
  if (d.loop) A(.2, T.on, () => g.fillRect(x(d.loop[0]), 0, x(d.loop[1]) - x(d.loop[0]), h));
  const vis = [], sec = Z / CPS; for (let i = t.beat.length ? Math.max(0, Math.floor(frac(t.beat, d.pos - (cx + 60) * sec))) : 0; i < t.beat.length; i++) { const X = x(t.beat[i]); if (X > w + 4) break; if (X > -60) vis.push([X, i]); }
  // Taktanfang rot. Entwurf 1: durchgehende Linien, Entwurf 2: feine Linie hinter der Waveform und kräftige Striche am Rand
  for (const [X, i] of vis) { const one = t.beats[i] === 1; if (one && bp > 2) A(one1 ? .75 : .36, T.red, () => g.fillRect(X - .5, 0, one1 ? 1.5 : 1, h)); else if (one1 && bp > 6) A(1, T.line, () => g.fillRect(X - .5, 0, 1, h)); }
  if (t.W) { g.setTransform(sc, 0, 0, 1, c0 - off, 0); const H = cv.height, a = Math.floor((off - c0) / sc / TW), e = Math.floor((off - c0 + cv.width) / sc / TW); for (let n = a; n <= e; n++) if (n >= 0 && n * TW * zr / k < t.n) g.drawImage(tile(t, zr, k, H, n), n * TW, 0); g.setTransform(k, 0, 0, k, 0, 0); }
  g.font = (view === 'quad' ? 13 : 15) + 'px Bahnschrift, sans-serif'; g.textAlign = 'left'; const each = bp < 2 ? 64 : bp < 5 ? 16 : bp < 10 ? 8 : one1 ? 1 : 4, big = view === 'quad' ? 11 : 15;
  for (const [X, i] of vis) {
    const one = t.beats[i] === 1; if (!one && bp < 6) continue; if (one && bp < 2 && (t.bar[i] - 1) % 4) continue; const L = one ? big : big / 2, W = one ? 2.5 : 1; if (!one1) { g.fillStyle = one ? T.red : T.mute; g.fillRect(X - W / 2, 0, W, L); g.fillRect(X - W / 2, h - L, W, L); }
    if (one && (t.bar[i] - 1) % each === 0 && Math.abs(X - cx + 10) > 24) { g.fillStyle = T.mute; g.fillText(t.bar[i], X + 6, big - 1); }
  }
  if (d.loop) { g.fillStyle = T.on; for (const s of [0, 1]) g.fillRect(x(d.loop[s]) - 1.5, 0, 3, h); }
  const q = view === 'quad' ? 18 : 24; for (const c of t.cues) { const X = x(c.s); if (X < -24 || X > w) continue; if (!c.n) { g.fillStyle = T.on; g.beginPath(); g.moveTo(X - 7, h); g.lineTo(X + 7, h); g.lineTo(X, h - 13); g.fill(); continue; } g.fillStyle = c.c; g.fillRect(X - 1, 0, 2, h); g.beginPath(); g.roundRect(X - 1, h - q, q - 2, q, [0, 4, 4, 0]); g.fill(); g.fillStyle = dark(c.c) ? '#fff' : '#07080a'; g.font = q * .75 + 'px Bahnschrift, sans-serif'; g.fillText(c.n, X + q / 6, h - q / 4); }
  A(.6, T.bg, () => g.fillRect(cx - 3.5, 0, 7, h)); g.fillStyle = d.playing || !t.W ? T.text : T.red; g.fillRect(cx - 1.5, 0, 3, h);
  for (const [y, s] of [[0, 1], [h, -1]]) { g.beginPath(); if (one1) g.arc(cx, y + s * 6, 6, 0, 7); else { g.moveTo(cx - 9, y); g.lineTo(cx + 9, y); g.lineTo(cx, y + s * 11); } g.fill(); }
}
const dark = c => { const m = /rgb\((\d+),\s*(\d+),\s*(\d+)/.exec(c); return m ? m[1] * .3 + m[2] * .59 + m[3] * .11 < 110 : false; };
// Übersicht: gleiche Farblogik wie die große Waveform, steht auf der Grundlinie
function graph(g, o, W, H, t) {
  if (C.rgb) { const n = o.length / 3; for (let X = 0; X < W; X++) { const i = Math.min(n - 1, Math.floor(X / W * n)), q = i * 3, h = Math.max(o[q], o[q + 1]) / 255 * H, c = t && t.rgb ? colAvg(t, Math.floor(X / W * t.n), Math.max(Math.floor(X / W * t.n) + 1, Math.floor((X + 1) / W * t.n))) : bandRgb(o[q], o[q + 1], o[q + 2]), w = Math.min(h, o[q + 2] * .42 / 255 * H); g.fillStyle = `rgb(${c})`; g.fillRect(X, H - h, 1, h); g.fillStyle = 'rgba(255,255,255,.16)'; g.fillRect(X, H - w, 1, w); } return; }
  const n = o.length / 3, P = [new Path2D, new Path2D, new Path2D, new Path2D], at = (X, b) => { const f = (X + .5) / W * n - .5, a = Math.max(0, Math.floor(f)), c = Math.min(n - 1, a + 1), m = Math.max(0, f - a); return (o[a * 3 + b] * (1 - m) + o[c * 3 + b] * m) / 255 * H; };
  for (let X = 0; X < W; X++) { const lo = at(X, 0), mi = at(X, 1), hi = at(X, 2) * .42, A = Math.max(lo, mi), B = Math.min(lo, mi), E = Math.min(hi, A); P[lo >= mi ? 0 : 1].rect(X, H - A, 1, A); P[2].rect(X, H - B, 1, B); P[3].rect(X, H - E, 1, E); }
  [C.low, C.mid, C.mix, C.high].forEach((c, i) => { g.fillStyle = c; g.fill(P[i]); });
}
// Entwurf 1: gespiegelte Balken um die Mitte
function bars(g, o, W, H, k, t) {
  const n = o.length / 3, p = 3 * k, N = Math.floor(W / p); let m = 1; for (let s = 0; s < n; s++) m = Math.max(m, o[s * 3] * .5 + o[s * 3 + 1] * .32 + o[s * 3 + 2] * .25); const f = H / 2 / m;
  for (let i = 0; i < N; i++) { let l = 0, mi = 0, hi = 0; for (let s = Math.floor(i / N * n); s < Math.max(Math.floor(i / N * n) + 1, Math.floor((i + 1) / N * n)); s++) { l = Math.max(l, o[s * 3]); mi = Math.max(mi, o[s * 3 + 1]); hi = Math.max(hi, o[s * 3 + 2]); }
    const A = l * .5 * f, B = A + mi * .32 * f, E = B + hi * .25 * f; for (const [v, c] of C.rgb ? [[E, `rgb(${t.rgb ? colAvg(t, Math.floor(i / N * t.n), Math.floor((i + 1) / N * t.n)) : bandRgb(l, mi, hi)})`]] : [[E, C.high], [B, C.mid], [A, C.low]]) { const h = Math.min(H / 2, v); g.fillStyle = c; g.fillRect(i * p, H / 2 - h, 2 * k, 2 * h); } }
}
const OV = new Map(), ovImg = (t, W, H, k) => { const id = [t.id, W, H, C.id, S.look].join(); if (!OV.has(id)) { const c = new OffscreenCanvas(W, H); S.look === 1 ? bars(c.getContext('2d'), t.ovl, W, H, k, t) : graph(c.getContext('2d'), t.ovl, W, H, t); OV.set(id, c); if (OV.size > 16) OV.delete(OV.keys().next().value); } return OV.get(id); };
function over(cv, d) {
  const [g, w, h, k] = ctx(cv), t = d.v, mini = view === 'quad', by = h - (mini ? 2 : 14), dur = d.dur;
  if (!(dur > 0)) { g.fillStyle = T.line; g.fillRect(0, by - 2, w, 2); return; }
  const px = clamp(0, w, d.pos / dur * w), X = Math.round(px * k), warn = dur - d.pos < WARN && d.playing;
  if (warn && performance.now() % 1000 < 500) { g.globalAlpha = .38; g.fillStyle = T.red; g.fillRect(px, 0, w - px, by); g.globalAlpha = 1; }
  if (t.ovl) { const im = ovImg(t, cv.width, Math.max(1, Math.round((by - 2) * k)), k); g.setTransform(1, 0, 0, 1, 0, 0); g.globalAlpha = .3; g.drawImage(im, 0, 0); g.globalAlpha = 1; if (X < cv.width) g.drawImage(im, X, 0, cv.width - X, im.height, X, 0, cv.width - X, im.height); g.setTransform(k, 0, 0, k, 0, 0); }
  g.fillStyle = T.line; g.fillRect(0, by - 2, w, 2); g.fillStyle = warn ? T.red : T.text; g.fillRect(px, by - 2, w - px, 2);
  g.font = '13px Bahnschrift, sans-serif'; g.textAlign = 'center'; for (let m = 1; !mini && m * 60 < dur - 8; m++) { const x = m * 60 / dur * w; g.fillStyle = T.ph; g.fillRect(x - .5, by, 1, 4); g.fillStyle = T.mute; g.fillText(m + ' min', x, h); }
  if (d.loop) { g.fillStyle = T.on; g.fillRect(d.loop[0] / dur * w - 1, 0, Math.max(4, (d.loop[1] - d.loop[0]) / dur * w), by); }
  for (const c of t.cues) { const X = c.s / dur * w; g.fillStyle = c.n ? T.bg : T.on; if (c.n) { g.fillRect(X - 2.5, 0, 5, by); g.fillStyle = c.c; g.fillRect(X - 1.5, 0, 3, by); } g.beginPath(); g.moveTo(X - 6, 0); g.lineTo(X + 6, 0); g.lineTo(X, 8); g.fill(); }
  g.fillStyle = T.bg; g.fillRect(px - 3, 0, 6, by); g.fillStyle = T.text; g.fillRect(px - 1.5, 0, 3, by + (mini ? 2 : 4));
}
// Phasemeter in drei Arten. top/bot sind die beiden Decks; verglichen wird mit dem Master, sonst mit dem oberen Deck. mini = schmale Fassung
const beatOf = d => frac(d.v.beat, d.pos), noBeat = d => d.v.beat.length < 2;
function sync(cv, top, bot, mini) {
  const [g, w, h] = ctx(cv), cy = h / 2, self = top === bot, ref = bot.i === MASTER ? bot : top, oth = ref === top ? bot : top, no = noBeat(ref) || noBeat(oth); let o = no ? 0 : (beatOf(oth) - beatOf(ref)) % 1; if (o > .5) o -= 1; if (o < -.5) o += 1;
  const ms = o * 60000 / (ref.bpm || 120), run = !no && ref.playing && oth.playing, ok = !no && Math.abs(ms) < 12, col = d => noBeat(d) ? T.ph : d.i === MASTER ? T.mast || T.on : T.lane, lab = d => (d.i === MASTER ? 'Master ' : 'Deck ') + (d.i + 1), mark = no ? T.ph : ok ? T.ok : T.text;
  const showMs = S.ms === 'an', cx = mini ? (showMs ? (w - 66) / 2 : w / 2) : w / 2, pill = (x, y, W, H, r, c) => { g.fillStyle = c; g.beginPath(); g.roundRect(x, y, W, H, r); g.fill(); };
  const text = (s, x, y, c, al, f) => { g.font = f || '600 16px "Segoe UI", sans-serif'; g.textAlign = al; g.fillStyle = c; g.fillText(s, x, y); }, nr = d => noBeat(d) ? 0 : d.v.beats[clamp(0, d.v.beats.length - 1, Math.floor(beatOf(d)))];
  let edge = 0;
  if (S.phase === 'spur' || S.phase === 'aus') {      // laufende Spuren wie am CDJ: Striche übereinander = im Takt
    const R = mini ? cx : Math.min(330, w / 2 - 170), B = mini ? 46 : 74, y0 = mini ? 11 : 18, z = mini ? .55 : 1; edge = R;
    for (const [d, y, dir] of [[top, cy - y0, 1], [bot, cy + y0, -1]]) {
      const off = noBeat(d), f = off ? 0 : beatOf(d), bs = d.v.beats; pill(cx - R, y - 2 * z, 2 * R, 4 * z, 2, off ? T.line : col(d)); if (!mini) text(lab(d), cx - R - 16, y + 6, col(d), 'right'); if (off) continue;
      for (let i = Math.max(0, Math.ceil(f - R / B)); i <= Math.min(bs.length - 1, f + R / B); i++) { const x = cx + (i - f) * B, one = bs[i] === 1, W = (one ? 5 : 3) * (mini ? .8 : 1), L = (one ? 18 : 13) * z, e = one && !mini ? 8 : 0; g.globalAlpha = clamp(0, 1, (R - Math.abs(x - cx)) / 40); pill(x - W / 2, dir > 0 ? y - e : y - L, W, L + e, 1.5, one ? T.red : T.text); }
      g.globalAlpha = 1;
    }
    g.fillStyle = mini ? T.panel : T.bg; g.fillRect(cx - 3.5, 0, 7, h); pill(cx - 1.5, mini ? 0 : 3, 3, mini ? h : h - 6, 1.5, mark);
  } else if (S.phase === 'punkt') {      // Punkt links = zu spät, rechts = zu früh
    const R = mini ? cx - 8 : 150; edge = mini ? R : 400; pill(cx - R, cy - 2, 2 * R, 4, 2, T.line); g.fillStyle = T.line; for (const s of [-1, -.5, .5, 1]) g.fillRect(cx + s * R - 1, cy - 8, 2, 16); g.fillStyle = T.mute; g.fillRect(cx - 1, cy - (mini ? 11 : 15), 2, mini ? 22 : 30);
    if (!mini) for (const [d, x, right] of [[top, cx - 324], [bot, cx + 200, true]]) { const n = nr(d); text(lab(d), right ? x + 136 : x - 14, cy + 6, col(d), right ? 'left' : 'right'); for (let i = 1; i < 5; i++) pill(x + (i - 1) * 31, cy - 8, 26, 16, 4, i === n ? (i === 1 ? T.red : T.text) : T.line); }
    if (!no) { g.fillStyle = ok ? T.ok : T.on; g.beginPath(); g.arc(cx + clamp(-.5, .5, o) * 2 * R, cy, mini ? 8 : 10, 0, 7); g.fill(); }
  } else {      // Blöcke: vier Schläge je Deck, das andere Deck verschiebt sich gegen den Master
    const W = mini ? (cx - 16) / 2 - 4 : 96, H = mini ? 9 : 20, G = mini ? 4 : 6, x0 = cx - 2 * W - 1.5 * G; edge = mini ? cx : 2 * W + 60;
    for (const [d, y] of [[top, cy - H - 2], [bot, cy + 2]]) { const n = nr(d), sh = d === oth && d !== ref && !no ? o * (W + G) : 0; for (let i = 1; i < 5; i++) pill(x0 + (i - 1) * (W + G) + sh, y, W, H, 3, i === n ? (i === 1 ? T.red : col(d)) : T.line); if (!mini) text(lab(d), cx - edge - 14, y + 16, col(d), 'right'); }
  }
  if (showMs && !self) text(!run ? '-- ms' : (ms < -.5 ? '−' : ms > .5 ? '+' : '') + Math.abs(ms).toFixed(0) + ' ms', mini ? w : cx + edge + (S.phase === 'punkt' ? 14 : 18), cy + (mini ? 6 : 8), !run ? T.ph : ok ? T.ok : T.text, mini ? 'right' : 'left', (mini ? 18 : 24) + 'px Bahnschrift, sans-serif');
}

// ---------- Einstellungen-Fenster ----------
const val = k => k === 'view' ? view : S[k], dots = t => `<div class="dots">${[t.bg, t.acc, ...t.w.slice(0, 2)].map(c => `<i style="background:${c}"></i>`).join('')}</div>`;
function drawSet() {
  const el = $('.set'); if (!el) return;
  el.innerHTML = `<div class="sh"><span>Settings${VERSION ? `<small>Version ${VERSION.replace('-', ' ')}</small>` : ''}</span><button type="button" aria-label="Close">${svg(20, 20, '<path d="M3 3l14 14M17 3 3 17"/>')}</button></div><div class="srs">${SETS.map(([k, n, o], i) => [k, n, k === 'view' && SRC.layouts ? o.filter(x => SRC.layouts.includes(x[0])) : o]).map(([k, n, o], i) => `<div class="sr${i === si ? ' on' : ''}${k === 'theme' ? ' th' : ''}"><b>${n}</b><div class="sg">${o.map(([v, t]) => `<button type="button" class="${v === val(k) ? 'cur' : ''}" aria-pressed="${v === val(k)}" data-r="${i}" data-v="${v}">${k === 'theme' ? dots(TH[v]) : ''}${t}</button>`).join('')}</div>${k === 'phase' && S.phase !== 'aus' ? '<div class="pv"><canvas></canvas></div>' : ''}</div>`).join('')}</div>`;
}

// ---------- ein Bild ----------
function render() {
  FRAME = performance.now();
  const full = lib && (view === 'solo' || view === 'dual');      // Library deckt die Decks ganz ab
  if (!full) for (const r of EL) { texts(r); if (!lib) wave(r.wave, r.d); if (!lib || view === 'duo') over(r.over, r.d); if (view === 'quad' && !nophase()) sync(r.pm, D[MASTER], r.d, true); }
  if (lib) footer();
  const pv = $('.pv canvas'); if (pv) sync(pv, D[MASTER], D[act === MASTER ? partner() : act], true);      // Vorschau in den Einstellungen
  if (lib || nophase()) return;
  if (view === 'dual') document.querySelectorAll('.two canvas').forEach(c => sync(c, D[MASTER], D[+c.dataset.i], true));
  else if (view !== 'quad') { const c = $('.sync canvas'), p = SRC.decks(); if (c) view === 'solo' ? sync(c, D[MASTER], D[act === MASTER ? partner() : act]) : sync(c, D[p[0]], D[p[1]]); }
}
// Titelzeile öffnet die Library, die Zeit schaltet zwischen Restzeit und gespielter Zeit um
// Es zählt der Moment des Drückens: Bis zum Loslassen kann das Bild neu gebaut sein, dann käme gar kein Klick mehr an
function press(e) {
  const at = s => e.target.closest(s); let x;
  if (at('.set')) { if (at('.sh button')) SRC.openSet(false); else if (x = at('.sg button')) { si = +x.dataset.r; SRC.put(SETS[si][0], SETS[si][2].find(o => String(o[0]) === x.dataset.v)[0]); } }
  else if (libPress(e)) return;
  else if (at('.time')) SRC.time ? SRC.time(!elapsed) : elapsed = !elapsed;
  else if (at('.open')) SRC.title(+at('.deck').dataset.i);
}
$('#screen').addEventListener('pointerdown', e => { if (e.button === 0) press(e); });
$('#screen').addEventListener('click', e => { if (e.detail === 0) press(e); });      // nur Tastatur und Skripte
$('#screen').addEventListener('keydown', e => { if (e.target.closest('.open') && e.key === 'Enter') { e.stopPropagation(); e.target.click(); } });
addEventListener('resize', () => { fit(); if (lib) drawLib(); });
