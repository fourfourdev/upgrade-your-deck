// ============================================================================
//  Live-Daten vom Player. Aufruf: /?deck=1 bzw. deck=2 (1 = Monitor für Deck 1/3, 2 = für 2/4)
//  oder deck=both: beide Seiten auf einem Bildschirm, statt „ein Deck“ dann „geteilt“
// ============================================================================
const DECK = new URLSearchParams(location.search).get('deck'), SIDE = DECK === '2' ? 1 : 0, GETEILT = { solo: 'duo', dual: 'quad' };
document.body.classList.add('live');
let ST = null, online = false, uiSeen = '', libSeq = -1, libData = null, libBusy = false, shape = '';
const P = D.map(() => ({ track: 0, loading: 0, failed: 0, ld: null, ldT: 0, last: null, aPos: 0, aT: 0, tr: {}, d: {}, u: null, nach: 0, ldTitel: '' }));
const post = (url, o) => fetch(url, { method: 'POST', headers: { 'Content-Type': 'application/json' }, body: JSON.stringify(o) }).catch(() => {});
// Track-Daten: die letzten 8 bleiben im Speicher, damit der Wechsel zwischen den Decks sofort geht
const bild = url => { if (!url) return Promise.resolve(); const im = new Image(); im.src = url; return Promise.race([im.decode().catch(() => {}), new Promise(ok => setTimeout(ok, 300))]); };      // Cover vorab holen, damit Waveform und Cover zusammen erscheinen
const TC = new Map(), ver = () => '?r=' + (ST && ST.run || 0);
function getTrack(id) {
  if (!TC.has(id)) { TC.set(id, fetch('/track/' + id + ver()).then(r => r.ok ? r.json() : null).catch(() => null).then(j => { if (!j || j.error || !j.pwv5) TC.delete(id); if (!j || j.error) return null; const cover = j.cover ? `/cover/${id}${ver()}` : ''; return bild(cover).then(() => makeTrack({ ...j, cover })); })); if (TC.size > 8) TC.delete(TC.keys().next().value); }
  return TC.get(id);
}
// Hot Cues, wie sie gerade im Deck stehen: unveränderte behalten die Farbe vom Stick, neue bekommen die des Pads
const PAD = ['255,0,23', '0,196,255', '51,255,0', '77,0,255', '0,255,48', '255,94,0', '0,0,255', '255,140,0'];
function ownCues(v, hot) {
  const raw = v.raw || v, cues = raw.cues.filter(c => !c.n);
  hot.forEach((h, i) => { if (!h) return; const n = String.fromCharCode(65 + i), o = raw.cues.find(c => c.n === n && Math.abs(c.s - h[0]) < .002); cues.push(o || { n, s: h[0], e: h[1] > h[0] ? h[1] : 0, c: `rgb(${PAD[i]})` }); });
  return { ...raw, raw, cues: cues.sort((a, b) => a.s - b.s) };
}
const MINI = new Map();
const miniOf = id => again => { if (!id) return null; if (!MINI.has(id)) { MINI.set(id, null); fetch('/mini/' + id + ver()).then(r => r.json()).then(j => { MINI.set(id, bytes(j.w)); again(); }).catch(() => MINI.delete(id)); if (MINI.size > 400) MINI.delete(MINI.keys().next().value); } else if (!MINI.get(id)) setTimeout(() => MINI.get(id) && again(), 250); return MINI.get(id); };

// Positions-Nachführung. Der Player meldet die Position rund 60 Mal pro Sekunde. Die Anzeige läuft LAG Sekunden hinterher:
// so liegt fast immer schon der nächste Messwert vor, und beim Anhalten oder bei CUE muss nichts geschätzt und wieder zurückgenommen werden.
const LAG = .04, LAG_S = .012, STILL = .03;      // LAG_S: mit der Hand am Teller, da zählt jede Millisekunde. STILL: kommt so lange kein neuer Wert, steht das Deck
function sample(tr, t, x, r, LP) {
  const b = tr.b || (tr.b = []), l = b[b.length - 1]; if (!l) { b.push([t, x]); return; }
  const dt = t - l[0]; if (dt <= 0) { l[1] = x; return; }
  const L = LP ? LP[1] - LP[0] : 0; if (L > 0 && x >= LP[0] - .05 && x < LP[1] + .05) { const n = Math.round((l[1] + dt * r - x) / L); if (n) for (const q of b) q[1] -= n * L; }      // Loop-Rücksprung: Verlauf mitnehmen
  if (Math.abs(x - l[1]) > .08 + 3 * dt) { b.length = 0; tr.jump = true; }                // CUE, Hot Cue, Beat Jump: neu ansetzen
  else if (dt > .06) { const y = l[1]; b.length = 0; b.push([t - .017, y]); }              // stand vorher
  b.push([t, x]); if (b.length > 6) b.shift();
}
// now und last in der Uhr des Players (s); last = Zeitpunkt ihrer letzten Ablesung
function follow(tr, now, last, r, LP, scr) {
  const b = tr.b, n = b ? b.length : 0; if (!n) { tr.run = false; return tr.p = 0; }
  const e = b[n - 1], f = b[0], T = now - (scr ? LAG_S : LAG), fresh = last - e[0] < STILL, v = n > 1 ? (e[1] - f[1]) / (e[0] - f[0]) : 0, run = tr.run = !scr && fresh && n > 3 && Math.abs(v / r - 1) < .25;
  const L = LP ? LP[1] - LP[0] : 0, inL = L > 0 && e[1] >= LP[0] - .05 && e[1] < LP[1] + .05, wrap = x => inL && x >= LP[1] ? LP[0] + (x - LP[0]) % L : x; let x;
  if (run) { let m = 0; for (const q of b) m += q[1] - r * q[0]; x = m / n + r * Math.min(T, now - last < .06 ? e[0] + .012 : e[0] + .3); }
  else if (T >= e[0]) x = e[1] + (fresh ? (scr && n > 1 ? (e[1] - b[n - 2][1]) / (e[0] - b[n - 2][0]) : v) * Math.min(.02, T - e[0]) : 0);
  else { let i = n - 1; while (i > 0 && b[i - 1][0] > T) i--; x = i ? b[i - 1][1] + (b[i][1] - b[i - 1][1]) * (T - b[i - 1][0]) / (b[i][0] - b[i - 1][0]) : f[1]; }
  const dt = tr.t === undefined ? 0 : clamp(0, .1, now - tr.t); tr.t = now; x = wrap(x);
  let p = !Number.isFinite(tr.p) || tr.jump ? x : wrap(tr.p + (run ? dt * r : 0)), d = x - p; if (inL && Math.abs(d) > L / 2) d -= Math.sign(d) * L; tr.jump = false;
  p = Math.abs(d) > .08 ? x : wrap(p + d * (run ? .03 + .09 * Math.min(1, Math.abs(d) / .015) : scr ? .9 : .5)); return tr.p = !run && Math.abs(x - p) < .0005 ? x : p;
}
// Loop-Länge aus dem Beatgrid; nur glatte Längen bekommen eine Zahl
function loopText(v, LP) {
  if (v.beat.length < 2) return 'Loop'; const n = frac(v.beat, LP[1]) - frac(v.beat, LP[0]);
  for (let e = -5; e <= 9; e++) { const x = 2 ** e; if (Math.abs(n - x) < Math.max(.01, x * .01)) return (x >= 1 ? x : '1/' + 2 ** -e) + (x > 1 ? ' Beats' : ' Beat'); } return Math.abs(n - Math.round(n)) < .02 && n > 1 ? Math.round(n) + ' Beats' : 'Loop';
}

// neuer Stand vom Player, rund 60 Mal pro Sekunde
let CLK; let ziel = null;      // Deck, dessen Titelzeile angeklickt wurde: nur dann weiß ein Mausklick im geteilten Bildschirm, wohin er laden soll
function take(st) {
  if (ST && ST.run !== st.run) return location.reload();      // Player neu gestartet: alte Track-Nummern gelten nicht mehr
  ST = st; online = true;
  // Uhr des Players auf die der Seite umrechnen: die schnellste Nachricht zählt, verspätete verschieben nichts
  const c = performance.now() / 1000 - st.t; CLK = CLK === undefined || Math.abs(c - CLK) > 1 ? c : Math.min(c, CLK + 5e-6);
  for (let i = 0; i < 4; i++) {
    const k = D[i], p = P[i], d = st.decks[i] || {}, u = (st.decks_usb || [])[i], ld = (st.loading || [])[i] || null; p.d = d; p.ld = ld; k.key = d.key || ''; k.ks = !!d.ks; k.mt = !!d.mt; k.shift = d.shift || 0; p.u = u && u.t && st.t - u.t < 1.5 ? u : null;
    // Ladevorgang: Deck leeren und rot melden; läuft der alte Track noch, bleibt er sichtbar, bis der neue da ist
    if (ld && !ld.err && !d.playing && p.ldT !== ld.t) { p.ldT = ld.t; p.track = 0; k.v = NT; }
    const hold = ld && !ld.err && p.ldT === ld.t; if (hold) { p.nach = performance.now() + 600; p.ldTitel = ld.title; }      // nach: so lange darf die Meldung noch stehen, bis der neue Track da ist (sonst blitzt „Kein Track“ auf)
    if (d.track !== p.tid) { p.tid = d.track; p.tr = {}; p.last = null; }
    if (Number.isFinite(d.time) && d.time !== p.last) { p.last = d.time; const q = p.u ? p.u.loop : u && u.loop && d.time > u.loop[0] - .05 && d.time < u.loop[1] + .1 ? u.loop : null; sample(p.tr, d.stamp || st.t, d.time, d.tempo || d.rate || 1, q); }
    if (d.track !== p.failed) p.failed = 0;
    if (!hold && d.track > 0 && d.title && d.track !== p.track && d.track !== p.loading && d.track !== p.failed) { const id = d.track; p.loading = id; getTrack(id).then(t => { if (p.loading !== id) return; p.loading = 0; if (t) { k.v = t; p.track = id; if (lib) drawLib(); } else p.failed = id; }); }
    if (p.track && p.track === d.track && d.hot && (k.v !== p.hv || p.hk !== d.hot.join('|'))) { p.hk = d.hot.join('|'); k.v = p.hv = ownCues(k.v, d.hot); }
    if (!(d.track > 0)) { p.loading = 0; if (p.track) { p.track = 0; k.v = NT; } }
  }
  strip(st.alerts || []);
  zoom = ZOOMS[st.zoom ?? 3]; elapsed = st.zeit === 'lauf';      // gelten für alle Fenster
  if (st.master >= 0 && st.master < 4) MASTER = st.master;
  const ui = JSON.stringify(st.ui || {}), neu = ui !== uiSeen; if (neu) { uiSeen = ui; const { view: v, open, si: r, ...o } = st.ui || {}; Object.assign(S, o); if (v) view = DECK === 'both' && GETEILT[v] || v; setOpen = !!open; si = r || 0; paint(); }
  const ly = (st.layer || [1, 2]).map(x => x - 1), b = st.browse || {}; act = ly[SIDE]; acts = view === 'solo' || view === 'dual' ? [act] : ly; if (lib && !b.open) ziel = null; lib = !!b.open;
  const sh = [view, act, acts, MASTER, lib, setOpen, SRC.decks()].join('|'); if (neu || sh !== shape) { shape = sh; advance(performance.now()); build(); }
  if (lib && b.seq !== libSeq && !libBusy) { libBusy = true; fetch('/browse').then(r => r.json()).then(x => { libData = x; libSeq = b.seq; if (lib) drawLib(); }).catch(() => {}).finally(() => { libBusy = false; }); }
}
// Streifen über die ganze Breite: was abgezogen ist oder nicht geht. Er bleibt, bis es behoben ist, auch wenn ein Track geladen ist
let alertSeen = '';
function strip(list) {
  const key = JSON.stringify(list); if (key === alertSeen) return; alertSeen = key;
  const el = $('#alert'); el.hidden = !list.length; el.className = list.some(a => a.what !== 'stick') ? 'bad' : ''; el.innerHTML = list.map(a => `<span>${esc(a.text)}</span>`).join('');
  AL = list.length ? 46 : 0; fit(); if (lib) drawLib();
}
function message(k, p) {
  const d = p.d, ld = p.ld; if (!online) return { text: 'Player is not running', grey: true }; if (!ST.connected && k.v === NT && !ld && !d.playing) return { text: ST.error || 'Starting …', grey: true };      // ein geladener Track bleibt sichtbar, auch wenn der Stick weg ist
  if (ST.error && k.v === NT && !ld && !d.playing) return { text: ST.error, grey: true };      // z. B. DDJ nicht gefunden
  if (ld && ld.err) return { text: ld.err, sub: ld.title }; if (ld) return { text: d.playing && !(d.track > 0) ? 'Analyzing waveform …' : 'Loading track …', sub: ld.title }; if (k.v === NT && (p.loading || !d.playing && performance.now() < p.nach)) return { text: 'Loading track …', sub: d.title || p.ldTitel }; if (p.loading && !k.v.W) return { text: 'Loading track …', sub: d.title };
  if (k.v.W) return null; return k.v !== NT ? { text: k.v.id >= 95e8 ? 'Analyzing waveform …' : 'No waveform' } : { text: d.playing ? 'No waveform' : 'No track' };
}
// Werte für das nächste Bild hochrechnen
function advance(now) {
  if (!ST) return;
  for (let i = 0; i < 4; i++) {
    const k = D[i], p = P[i], d = p.d, u = p.u, v = k.v; k.playing = online && !!d.playing;
    const lu = ST.decks_usb[i] || {}, lp = u ? u.loop : lu.loop && d.time > lu.loop[0] - .05 && d.time < lu.loop[1] + .1 ? lu.loop : null;      // am DDJ nicht gewähltes Deck: Bereich und Loop von zuletzt
    if (u) k.pct = u.pct; else if (d.tempo) k.pct = (d.tempo - 1) * 100; else if (k.playing && d.rate > 0) k.pct = Math.round((d.rate - 1) * 1000) / 10; else if (v === NT) k.pct = 0;
    const r = k.rate = d.tempo || (u ? 1 + u.pct / 100 : 1 + k.pct / 100), has = v !== NT || k.playing; k.dur = v.W ? v.dur : has && (u && u.dur || d.dur) || 0; k.pos = clamp(0, k.dur || 0, follow(p.tr, now / 1000 - CLK, ST.t, r, lp, d.scr)) || 0; k.run = p.tr.run;
    if (!(lp && has)) k.loop = null; else if (!k.loop || k.loop[0] !== lp[0] || k.loop[1] !== lp[1] || k.loop[3] !== v) k.loop = [lp[0], lp[1], loopText(v, lp), v];
    k.bpm = !has ? 0 : u ? u.bpm : (d.tempo && d.obpm || v.bpm) * r; k.range = lu.range || null; const ld = p.ld && !p.ld.err && v === NT; k.title = v.title || (ld ? p.ld.title : v === NT && performance.now() < p.nach ? p.ldTitel : '') || (has || p.loading ? d.title : '') || ''; k.artist = v.artist || (has && d.artist) || ''; k.msg = message(k, p);
  }
}
// Library: der Player schickt 12 Zeilen rund um die Markierung
const IC = { USB1: 'usb', Settings: 'gear' };
const rowOf = r => ({ id: r.id, title: r.title, artist: r.artist, bpm: r.bpm || 0, key: cam(r.key), dur: r.dur || 0, date: r.date || '', played: !!r.played, bad: r.bad || '', g: r.g || '', cover: r.id ? `/cover/${r.id}${ver()}` : '', mini: miniOf(r.id) });
let libSeen = null;
SRC = {
  partner: () => ((ST && ST.layer || [1, 2])[1 - SIDE]) - 1,
  decks() { const ly = (ST && ST.layer || [1, 2]).map(x => x - 1); return view === 'solo' ? [ly[SIDE]] : view === 'dual' ? [SIDE, SIDE + 2] : view === 'duo' ? ly : [0, 1, 2, 3]; },
  track: rowOf,
  library() {
    const d = libData || { wait: true }, menu = d.title === 'SOURCE', tree = d.focus !== 'list', first = !tree && d.rows && d.rows[0] && d.rows[0].no ? d.rows[0].no - 1 : 0, fresh = libSeen !== d; libSeen = d;
    if (fresh || !d._rows) d._rows = (d.rows || []).map(rowOf);
    const items = tree ? (d.tree || []).map(e => ({ name: e.name, level: e.level, sub: e.n, icon: menu ? IC[e.name] : e.all ? 'all' : e.pl ? 'list' : 'folder' })) : null;
    return { kind: tree ? 'dirs' : 'tracks', title: menu ? 'Sources' : tree && d.title === 'PLAYLIST' ? 'USB1' : d.title || '', root: menu, rev: d.rev ?? 0, count: tree ? items.length : d.count || 0, of: d.of || 0, abs: first + Math.max(0, (tree ? d.tree_sel : d.sel) ?? 0), first, fresh, rows: tree ? null : d._rows, items, peek: tree ? d._rows : null,
      q: d.q || '', sort: d.sort || 'order', down: !!d.down, bar: d.bar || null, all: !!d.all, dates: !!d.dates, fits: d.fits || {}, msg: d.msg, note: d.wait ? 'Reading list …' : tree && !items.length ? 'No entries' : '' };
  },
  // Maus oder Touch: Ordner und Playlists öffnen sofort. Ein Track zeigt erst seine Load-Knöpfe, noch einmal tippen lädt auf das Deck dieser Seite. Geteilt sagen die Knöpfe, wohin
  open(no) { post('/lib', { kind: 'open', val: no }); }, again(id) { if (ziel !== null || acts.length === 1) SRC.load(id, ziel ?? act); },
  load(id, deck) { post('/lib', { kind: 'load', val: deck + 1, id }); }, time(on) { post('/ui', { zeit: on ? 'lauf' : 'rest' }); }, layouts: DECK === 'both' ? ['duo', 'quad'] : null,
  back() { post('/lib', { kind: 'back', val: 0 }); }, title(i) { ziel = lib ? null : i; post('/lib', { kind: 'view', val: 0 }); }, openSet(on) { post('/ui', { open: on }); }, put(k, v) { post('/ui', { [k]: v }); } };
$('#stage').addEventListener('wheel', e => { e.preventDefault(); const n = Math.sign(e.deltaY); if (lib) libWheel(e); else if (!setOpen) post('/ui', { zoomstep: n }); }, { passive: false });
addEventListener('keydown', e => { if (lib) return libKeys(e); if (e.key === '/' || e.ctrlKey && (e.key === 'f' || e.key === 'F')) { e.preventDefault(); SRC.title(act); const t = performance.now(); (function warten() { if (lib) openSearch(false); else if (performance.now() - t < 1500) setTimeout(warten, 30); })(); } else if (e.key === 'e' || e.key === 'E') SRC.openSet(!setOpen); else if (e.key === 'ArrowUp') post('/ui', { zoomstep: -1 }); else if (e.key === 'ArrowDown') post('/ui', { zoomstep: 1 }); });
function tick(now) { advance(now); render(); requestAnimationFrame(tick); }
paint(); D.forEach(k => { k.msg = { text: 'Starting …', grey: true }; }); build();
const es = new EventSource('/events'); es.onmessage = e => take(JSON.parse(e.data)); es.onerror = () => { online = false; strip([{ what: 'player', text: 'The player is not running. Start it again.' }]); };
requestAnimationFrame(tick);
post('/ui', { screen: DECK || '1' });
fetch('/status').then(r => r.json()).then(s => { VERSION = s.version || ''; }).catch(() => {});
