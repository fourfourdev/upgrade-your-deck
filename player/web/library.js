// ============================================================================
//  Library: Liste, Wischen, Suche mit Bildschirmtastatur, Sortieren, "Fits".
//  Gesucht und sortiert wird im Player, hier stehen immer nur die sichtbaren Zeilen.
//  Suchen lädt nie etwas: geladen wird nur mit den Load-Knöpfen in der Zeile oder am Controller.
// ============================================================================
const LIBV = new URLSearchParams(location.search).get('lib') === 'b' ? 'b' : 'a';      // zwei Entwürfe zur Auswahl. a: Leiste oben mit Sortier-Knopf, b: Tabelle mit Spaltenköpfen
const ROW = 59;
const ICON = { usb: '<rect x="7" y="9" width="12" height="15" rx="2"/><path d="M9.500 9V3h7v6M12 5.500v1M14 5.500v1"/>', cloud: '<path d="M8 20a5 5 0 0 1 .5-10 6.5 6.5 0 0 1 12 2A4 4 0 0 1 20 20z"/>', list: '<path d="M4 7h12M4 13h12M4 19h7M19.5 10v9"/><circle cx="17" cy="19.5" r="2.5"/>', all: '<path d="M4 6h18M4 11h18M4 16h18M4 21h18"/>', folder: '<path d="M3 21V5h7l3 3h10v13z"/>', gear: '<circle cx="13" cy="13" r="3.5"/><path d="M13 3v3.5M13 19.5V23M3 13h3.5M19.5 13H23M6 6l2.4 2.4M17.600 17.600 20 20M20 6l-2.400 2.400M8.400 17.600 6 20"/>', box: '<rect x="3" y="5" width="20" height="16" rx="2"/><path d="M3 10h20M9 14h8"/>' };
const icon = n => svg(26, 26, ICON[n] || ICON.list, 2).replace('width="26" height="26"', 'width="30" height="30"');
const LENS = svg(24, 24, '<circle cx="10" cy="10" r="6.500"/><path d="M15 15l6 6"/>', 2.5), CROSS = svg(20, 20, '<path d="M3 3l14 14M17 3 3 17"/>'), KEYS = svg(30, 22, '<rect x="1.500" y="2.500" width="27" height="17" rx="3"/><path d="M7 8h.1M12 8h.1M17 8h.1M22 8h.1M9 14h12"/>', 2.2), BACKI = svg(14, 22, '<path d="M11 3 3 11l8 8"/>'), TICK = svg(16, 14, '<path d="M2 7l4 4 8-9"/>', 2.4);
const arrow = down => svg(14, 16, down ? '<path d="M7 2v12M2 9l5 5 5-5"/>' : '<path d="M7 14V2M2 7l5-5 5 5"/>', 2.4);
const SORT = { order: 'Playlist', title: 'Title', artist: 'Artist', bpm: 'BPM', key: 'Key', time: 'Time', date: 'Date added' };
// Bilder bleiben im Speicher, damit beim Blättern nichts flackert
const IMG = new Map(); function image(slot, url, cls) { const id = slot + url; let im = IMG.get(id); if (!im) { im = new Image(); im.alt = ''; im.draggable = false; im.src = url; im.onerror = () => { im.style.visibility = 'hidden'; }; IMG.set(id, im); if (IMG.size > 300) IMG.delete(IMG.keys().next().value); } if (im.isConnected) im = im.cloneNode(); im.className = cls; return im; }

// Das Element lebt über jeden Umbau des Bildes hinweg, sonst ginge beim Tippen der Cursor verloren
const LIB = document.createElement('div'); LIB.className = 'lib v' + LIBV;
LIB.innerHTML = `<div class="top"><div class="lh"></div><div class="sq">${LENS}<input type="text" inputmode="none" maxlength="60" placeholder="Search all tracks" aria-label="Search all tracks" autocomplete="off" autocorrect="off" spellcheck="false"><button type="button" class="kt" aria-label="Keyboard">${KEYS}</button><button type="button" class="sx" aria-label="Clear search">${CROSS}</button></div><button type="button" class="ft"></button><button type="button" class="so"></button></div><div class="rule"></div><div class="hd"></div><div class="rows"><div class="lane"></div><p class="note"></p><div class="sb"><u></u></div><div class="bub num"></div></div><div class="side"></div><div class="sp"></div><div class="kb"></div><div class="foot num"></div>`;
const $l = s => LIB.querySelector(s), SQ = $l('.sq input'), ROWS = $l('.rows'), LANE = $l('.lane');

// ---------- Zustand dieses Fensters ----------
let libTop = 0, libTap = -1, libWas = -1, libAbs = -1, libKey = '';      // libTop: oberste Zeile, beim Wischen mit Bruchteil. libTap: angetippte Zeile, dort stehen die Load-Knöpfe. libWas: Markierung davor, bis der Player den Tipp bestätigt
let cache = new Map(), cacheRev = -1, rowsBusy = false, rowsStale = false, movedT = -1e9, stillT = 0;
let sOpen = false, sKb = false, sNum = false, typedT = -1e9, findNext = null, findBusy = false, keepT = 0, bubT = 0;
const send = o => post('/lib', o), keepOpen = () => { const t = performance.now(); if (t - keepT > 4000) { keepT = t; send({ kind: 'keep' }); } };

// ---------- Suche ----------
// Immer nur eine Anfrage unterwegs, danach gleich der neueste Text: so überholt nie ein alter Buchstabe einen neuen
async function find(text) { typedT = performance.now(); findNext = text; if (findBusy) return; findBusy = true; while (findNext !== null) { const t = findNext; findNext = null; await send({ kind: 'find', text: encodeURIComponent(t) }); } findBusy = false; typedT = performance.now(); }
function openSearch(finger) { sOpen = true; sKb = !!finger; libTap = -1; drawLib(); SQ.focus({ preventScroll: true }); }
function closeSearch() { const had = SQ.value || (libData && libData.q); sOpen = sKb = false; SQ.value = ''; SQ.blur(); if (had) find(''); drawLib(); }
function libClosed() { sOpen = sKb = false; libTap = -1; libKey = ''; findNext = null; SQ.value = ''; SQ.blur(); motion = null; }
SQ.addEventListener('input', () => { libTap = -1; find(SQ.value); drawLib(); });
const KB = () => [sNum ? '1234567890' : /^de/.test(navigator.language) ? 'qwertzuiop' : 'qwertyuiop', 'asdfghjkl', /^de/.test(navigator.language) ? 'yxcvbnm' : 'zxcvbnm'].map(r => [...r]);
function drawKb() {
  const [a, b, c] = KB(), k = x => `<button type="button" data-k="${x}">${x}</button>`, w = (id, t, n, cls = '') => `<button type="button" data-k="${id}" class="${cls}" style="flex-grow:${n}">${t}</button>`;
  put1($l('.kb'), `<div>${a.map(k).join('')}</div><div class="in">${b.map(k).join('')}</div><div>${w('num', sNum ? 'abc' : '123', 1.5, 'w')}${c.map(k).join('')}${w('del', svg(30, 22, '<path d="M9 3h18v16H9l-7-8zM14 8l7 6M21 8l-7 6"/>', 2.2), 1.5, 'w')}</div><div>${w('clear', 'Clear', 1.5, 'w')}${w(' ', '', 5)}${w('done', 'Done', 1.5, 'go')}</div>`, false);
}
let delT = 0;
function kbPress(b) {
  const k = b.dataset.k; b.classList.add('dn'); setTimeout(() => b.classList.remove('dn'), 120); if (document.activeElement !== SQ) SQ.focus({ preventScroll: true });
  if (k === 'num') { sNum = !sNum; return drawKb(); } if (k === 'done') { sKb = false; if (!SQ.value) closeSearch(); else SQ.blur(); return drawLib(); }
  const old = SQ.value; if (k === 'clear') SQ.value = ''; else if (k === 'del') { SQ.value = [...old].slice(0, -1).join(''); clearTimeout(delT); delT = setTimeout(function r() { SQ.value = [...SQ.value].slice(0, -1).join(''); find(SQ.value); drawLib(); if (SQ.value) delT = setTimeout(r, 90); }, 450); } else if (old.length < 60) SQ.value += k;
  if (SQ.value !== old) { libTap = -1; find(SQ.value); drawLib(); }
}
addEventListener('pointerup', () => clearTimeout(delT)); addEventListener('pointercancel', () => clearTimeout(delT));

// ---------- Zeilen ----------
const rowAt = (m, no) => m.kind === 'dirs' ? m.items[no] : cache.get(no);
function feed(rev, from, rows) { if (rev !== cacheRev) { cache = new Map(); cacheRev = rev; } rows.forEach((r, i) => cache.set(from + i, r)); if (cache.size > 1500) cache = new Map([...cache].slice(-600)); }
// fehlende Zeilen holen, höchstens eine Anfrage zugleich
function fetchRows(m, N) {
  if (rowsBusy || m.kind !== 'tracks' || !m.count) return; const a = Math.max(0, Math.floor(libTop)), e = Math.min(m.count, a + N + 1); let miss = rowsStale; for (let i = a; i < e && !miss; i++) miss = !cache.has(i); if (!miss) return;
  rowsBusy = true; rowsStale = false; fetch('/rows/' + Math.max(0, a - 12)).then(r => r.json()).then(j => { if (libData && j.rev === libData.rev) feed(j.rev, j.from, j.rows.map(SRC.track)); }).catch(() => {}).finally(() => { rowsBusy = false; if (lib) drawLib(); });
}
const still = () => performance.now() - movedT > 130;      // beim schnellen Blättern keine Cover und Waveforms vom Stick holen, das darf das Laden nicht bremsen
const onDecks = t => t.id ? D.filter(d => d.v.id === t.id).map(d => `<span class="dk">${d.i + 1}</span>`).join('') : '';
function rowHtml(m, x, no, R) {
  if (!x) return ['row', '<div class="nocov"></div>'];
  if (m.kind === 'dirs') return ['row dir' + (no === m.abs ? ' sel' : ''), `<div class="ic">${icon(x.icon)}</div><b>${esc(x.name)}</b><div class="b num">${typeof x.sub === 'number' ? x.sub.toLocaleString('en') : esc(x.sub)}</div>`];
  const sel = no === m.abs, tap = no === libTap, ld = tap ? `<div class="ld">${acts.map(d => `<button type="button" data-ld="${d}" data-id="${x.id}">Load ${d + 1}</button>`).join('')}</div>` : '', key = `<div class="k num${fits(x.key, keyOf(R)) ? ' fit' : ''}">${esc(x.key)}</div>`, bpm = `<div class="b num">${x.bpm ? x.bpm.toFixed(1) : ''}</div>`, bad = x.bad ? `<span class="bad">${esc(x.bad)}</span>` : '';
  const extra = bad || (m.sort === 'time' ? `<div class="x num">${x.dur ? mmss(x.dur) : ''}</div>` : m.sort === 'date' ? `<div class="x num">${esc(x.date)}</div>` : '<canvas></canvas>');
  return ['row' + (sel ? ' sel' : '') + (x.played ? ' pl' : '') + (x.bad ? ' np' : ''), `<div class="nocov"></div><div class="t"><b>${onDecks(x)}${x.played ? `<span class="tk" title="Played">${TICK}</span>` : ''}${esc(x.title)}</b><i>${esc(x.artist)}${LIBV === 'b' && bad ? (x.artist ? ' &nbsp;' : '') + bad : ''}</i></div>` + (ld || (LIBV === 'b' ? `${bpm}${key}<div class="x num">${x.dur ? mmss(x.dur) : ''}</div><div class="x num d">${esc(x.date)}</div>` : extra + bpm + key))];
}
function drawRows(m, N, R) {
  const a = Math.floor(libTop), e = Math.min(m.count, Math.ceil(libTop + N)), have = new Map([...LANE.children].map(r => [+r.dataset.no, r])), calm = still(); let at = LANE.firstChild;
  for (let no = a; no < e; no++) {
    const x = rowAt(m, no), [cls, html] = rowHtml(m, x, no, R), id = m.rev + '|' + html; let r = have.get(no);
    if (!r || r._h !== id) { const neu = document.createElement('div'); neu._h = id; neu.dataset.no = no; neu.innerHTML = html; if (r) { if (at === r) at = r.nextSibling; r.remove(); } r = neu; }
    have.delete(no); if (r.className !== cls) r.className = cls; const ident = x && x.id || 0; if (+r.dataset.id !== ident) r.dataset.id = ident; if (m.kind === 'dirs') r.style.paddingLeft = 10 + (x.level || 0) * 24 + 'px';
    if (r === at) at = at.nextSibling; else LANE.insertBefore(r, at);
    if (x && m.kind === 'tracks' && !r._i && (calm || IMG.has('r' + x.cover))) { r._i = true; const c = r.querySelector('.nocov'); if (x.cover && c) c.replaceWith(image('r', x.cover, '')); const cv = r.querySelector('canvas'); if (cv) mini(cv, x); }
  }
  for (const r of have.values()) r.remove(); LANE.style.transform = `translateY(${(a - libTop) * ROW}px)`;
  if (!calm) { clearTimeout(stillT); stillT = setTimeout(() => lib && drawLib(), 140); }
}
const rowsN = () => Math.max(1, Math.floor((ROWS.clientHeight + 4) / ROW));

// ---------- die ganze Library ----------
function drawLib() {
  if (!LIB.isConnected) return;
  const m = SRC.library(), tr = m.kind === 'tracks', q = m.q || '', search = sOpen || !!q, f = m.fits || {}, R = tr && f.on && f.deck ? D[f.deck - 1] : D[other()];
  if (tr && m.rows) { if (m.rev !== cacheRev) { feed(m.rev, m.first, m.rows); } else if (m.fresh) { feed(m.rev, m.first, m.rows); rowsStale = true; } }
  if (!findBusy && SQ.value !== q && performance.now() - typedT > 700) { SQ.value = q; if (!q && !sKb && document.activeElement !== SQ) sOpen = false; }
  LIB.classList.toggle('find', search); LIB.classList.toggle('kbd', sKb); LIB.classList.toggle('tree', !tr); LIB.classList.toggle('sorting', !!m.bar); LIB.classList.toggle('typed', !!SQ.value);
  // Kopf: links zurück und wo man ist, dann Suche, "Fits", Sortieren
  const n = m.count || 0, abs = m.abs, cnt = !tr ? '' : search ? (q ? n.toLocaleString('en') + ' found' : '') : f.on ? `${n.toLocaleString('en')} of ${m.of.toLocaleString('en')}` : n ? `${(abs + 1).toLocaleString('en')} / ${n.toLocaleString('en')}` : '';
  put1($l('.lh'), `${m.root ? '' : BACKI}${search ? '' : `<b>${esc(m.title)}</b>`}<span class="num">${cnt}</span>`, false);
  const rule = f.deck ? `${f.key || 'any key'} · ${Math.ceil(f.lo - .05)}–${Math.floor(f.hi + .05)}` : 'no deck playing'; $l('.ft').hidden = !tr; put1($l('.ft'), `<b>Fits${f.deck ? ' deck ' + f.deck : ''}</b><i class="num">${rule}</i>`, false); $l('.ft').className = 'ft' + (f.on ? ' on' : '') + (m.bar === 'fits' ? ' cur' : '') + (f.deck || f.on ? '' : ' off'); $l('.ft').setAttribute('aria-pressed', !!f.on);
  const names = { ...SORT, order: q ? 'Best match' : 'Playlist' }, opts = Object.keys(SORT).filter(k => (k !== 'order' || !m.all) && (k !== 'date' || m.dates)); $l('.so').hidden = !tr || LIBV === 'b'; put1($l('.so'), `<b>Sort</b><i>${names[m.sort] || ''}${m.sort === 'order' && !m.down ? '' : arrow(m.down)}</i>`, false);
  put1($l('.sp'), tr && m.bar && LIBV === 'a' ? opts.map(k => `<button type="button" data-so="${k}" class="${k === m.sort ? 'on' : ''}${m.bar === k ? ' cur' : ''}">${names[k]}${k === m.sort && (k !== 'order' || m.down) ? arrow(m.down) : ''}</button>`).join('') : '', false);
  put1($l('.hd'), tr && LIBV === 'b' ? ['order', 'title', 'artist', 'bpm', 'key', 'time', 'date'].map(k => opts.includes(k) ? `<button type="button" data-so="${k}" class="h-${k}${k === m.sort ? ' on' : ''}${m.bar === k ? ' cur' : ''}" aria-label="Sort by ${names[k]}">${k === 'order' ? '#' : k === 'date' ? 'Date' : names[k]}${k === m.sort && (k !== 'order' || m.down) ? arrow(m.down) : ''}</button>` : `<span class="h-${k}"></span>`).join('') : '', false);
  // Die Regel in Worten, solange sie gilt
  const near = k => { const z = /^(\d+)([AB])$/.exec(k); if (!z) return ''; const p = +z[1]; return [(p + 10) % 12 + 1 + z[2], k, p % 12 + 1 + z[2], p + (z[2] === 'A' ? 'B' : 'A')].join(', '); }, ru = $l('.rule');
  ru.className = 'rule' + (m.msg ? (m.msg.kind === 'error' ? ' bad' : ' info') : ''); put1(ru, m.msg ? `<b>${esc(m.msg.text)}</b>` : tr && f.on && !sKb ? `Only tracks that fit deck ${f.deck}: ${f.key ? `key <b>${near(f.key)}</b> and ` : ''}tempo <b>${Math.ceil(f.lo - .05)} to ${Math.floor(f.hi + .05)} BPM</b> (6 % up or down)` : '', false);
  if (sKb) drawKb();
  // Liste: die Markierung bleibt sichtbar, wenn der Regler sie bewegt. Nach Tippen und Wischen bleibt alles stehen
  const N = rowsN(), max = Math.max(0, n - N), key = [m.kind, m.title, m.rev].join('|'), tap = libTap >= 0 && (abs === libTap || abs === libWas);
  if (key !== libKey) { const soft = libKey && tr; libKey = key; libAbs = abs; if (!soft || !G) { motion = null; G = null; } libTop = clamp(0, max, abs - (abs < N - 1 ? abs : Math.floor(N / 2))); }
  else if (abs !== libAbs) { if (Math.abs(abs - libAbs) > 8 && tr) { bubble(m, abs); movedT = performance.now(); } libAbs = abs; if (!tap) { libTap = -1; motion = null; const t = Math.round(libTop); libTop = clamp(0, max, abs < t + 1 ? abs - 1 : abs > t + N - 2 ? abs - N + 2 : t); } }
  if (!motion && !(G && G.moved)) libTop = clamp(0, max, Math.round(libTop)); libTop = clamp(0, max, libTop);
  const note = $l('.note'), text = n ? '' : m.note || (q ? `Nothing found for “${esc(q)}”${f.on ? '. Fits is on.' : ''}` : f.on ? 'Nothing in this list fits right now.' : 'Playlist is empty'); note.hidden = !text; put1(note, text, false);
  drawRows(n ? m : { ...m, count: 0 }, N, R); fetchRows(m, N);
  const sb = $l('.sb'), th = Math.max(9, N / Math.max(N, n) * 100); sb.hidden = n <= N; ROWS.classList.toggle('sc', n > N); if (n > N) { const u = sb.firstChild; u.style.height = th + '%'; u.style.top = libTop / max * (100 - th) + '%'; }
  drawSide(m, tr ? rowAt(m, abs) : m.items[abs], R);
  const foot = view === 'solo' || view === 'dual' ? SRC.decks().map(i => D[i]).map(d => `<div class="fd${acts.includes(d.i) ? ' act' : ''}" data-i="${d.i}"><div class="n">${d.i + 1}</div><b>${esc(d.title) || '– – –'}</b><span class="p">${esc(d.v.key)}</span><span class="r"></span><u></u></div>`).join('') : '', fo = $l('.foot');
  if (fo._h !== foot) { put1(fo, foot, false); LIB._f = [...fo.querySelectorAll('.fd')].map(e => ({ el: e, d: D[+e.dataset.i], r: e.querySelector('.r'), u: e.querySelector('u') })); } footer();
}
function drawSide(m, x, R) {
  const el = $l('.side'); if (!el.clientWidth) return; let side = ''; if (m.kind === 'tracks' && x) {
    const bpm = R.bpm || 0, p = x.bpm && bpm ? (bpm / x.bpm - 1) * 100 : null, f = fits(x.key, keyOf(R)), known = /^\d+[AB]$/.test(x.key) && keyOf(R), rn = 'Deck ' + (R.i + 1);
    side = `<div class="big"></div><h3>${esc(x.title)}</h3><p>${esc(x.artist)}</p><div class="f num"><span>${x.bpm ? x.bpm.toFixed(1) : '---.-'}</span><span class="key${f ? ' fit' : ''}"><b>${esc(x.key || '--')}</b></span>${x.dur ? `<span>${mmss(x.dur)}</span>` : ''}</div><div class="sw"><canvas></canvas></div>${known ? `<div class="fitline${f ? ' fit' : ''}">${f ? `Key matches ${rn}` : `Key does not match ${rn} (${esc(keyOf(R))})`}</div>` : ''}${p !== null ? `<div class="fitline">Tempo for ${bpm.toFixed(1).replace('.0', '')} BPM: ${p < 0 ? '−' : '+'}${Math.abs(p).toFixed(1)} %</div>` : ''}${x.date ? `<div class="fitline">Added ${esc(x.date)}</div>` : ''}`;
  } else if (m.kind === 'dirs' && x) side = `<h3 style="margin:0">${esc(x.name)}</h3><p>${typeof x.sub === 'number' ? x.sub.toLocaleString('en') + (x.sub === 1 ? ' track' : ' tracks') : esc(x.sub)}</p>${(m.peek || []).slice(0, view === 'duo' ? 5 : 8).map(t => `<div class="pk"><b>${esc(t.title)}</b><i>${esc(t.artist)}</i></div>`).join('')}`;
  const id = (x && x.id || 0) + side; if (el._h !== id) { el._h = id; el._i = false; el.innerHTML = side; }
  if (!el._i && m.kind === 'tracks' && x && still()) { el._i = true; if (x.cover) el.querySelector('.big').replaceWith(image('g', x.cover, 'big')); mini(el.querySelector('.sw canvas'), x); }
}
function footer() { if (LIB._f) for (const f of LIB._f) { const d = f.d, left = Math.max(0, d.dur - d.pos), w = d.dur > 0 && left < WARN && d.playing; put1(f.r, d.dur > 0 ? '−' + mmss(left) : '--:--', false); f.u.style.width = d.dur > 0 ? `calc((100% - var(--nw)) * ${clamp(0, 1, d.pos / d.dur).toFixed(4)})` : '0'; f.el.classList.toggle('warn', w); f.el.classList.toggle('last', w && left < 10); } }
// x.mini: Bytes der kleinen Waveform oder eine Funktion, die sie (später) liefert
function mini(cv, x) { const o = typeof x.mini === 'function' ? x.mini(() => cv.isConnected && mini(cv, x)) : x.mini, [g, w, h] = ctx(cv); if (!o || !o.length) { g.fillStyle = T.line; g.fillRect(0, h - 2, w, 2); return; } g.setTransform(1, 0, 0, 1, 0, 0); graph(g, o, cv.width, cv.height); }
// Beim schnellen Blättern groß in der Mitte: wo man gerade ist
function bubble(m, no) { const x = rowAt(m, no), b = $l('.bub'); b.textContent = x && x.g || (no + 1).toLocaleString('en'); b.classList.add('on'); clearTimeout(bubT); bubT = setTimeout(() => b.classList.remove('on'), 700); }

// ---------- Finger und Maus ----------
// Eine Zeile zählt erst beim Loslassen, denn vorher könnte es ein Wischen werden. Gemerkt wird, was beim Drücken dort stand
let G = null, motion = null;      // G: Finger liegt auf. motion: Liste läuft nach dem Loslassen aus
const kOf = () => +$('#screen').dataset.k || 1;
function scrollTo(t) { const m = SRC.library(), max = Math.max(0, (m.count || 0) - rowsN()); libTop = clamp(0, max, t); movedT = performance.now(); keepOpen(); drawLib(); return libTop > 0 && libTop < max; }
function settle() { motion = null; libTop = Math.round(libTop); drawLib(); }
function glide(v) {      // v in Zeilen je Sekunde
  const me = motion = {}; let last = performance.now(); if (Math.abs(v) < 2) { const to = Math.round(libTop); v = (to - libTop) * 8; }
  requestAnimationFrame(function run(t) { if (motion !== me || !lib) return; const dt = clamp(0, .05, (t - last) / 1000); last = t; v *= Math.exp(-dt * 2); const go = scrollTo(libTop + v * dt); if (motion !== me) return; if (Math.abs(v) > 40) bubble(SRC.library(), Math.round(libTop)); if (!go || Math.abs(v) < 1.5) return settle(); requestAnimationFrame(run); });
}
function sbTo(y) { const r = $l('.sb').getBoundingClientRect(), m = SRC.library(), max = Math.max(0, m.count - rowsN()), th = $l('.sb u').offsetHeight * kOf(); scrollTo(Math.round(clamp(0, 1, (y - r.top - th / 2) / (r.height - th)) * max)); bubble(m, Math.round(libTop)); }
function libPress(e) {      // wahr: gehört zur Library
  const at = s => e.target.closest(s), finger = e.pointerType === 'touch' || e.pointerType === 'pen'; let x; if (!at('.lib')) return false;
  if (x = at('.kb button')) { e.preventDefault(); kbPress(x); }
  else if (at('.kb')) e.preventDefault();
  else if (at('.sx')) { e.preventDefault(); if (SQ.value) { SQ.value = ''; find(''); SQ.focus({ preventScroll: true }); drawLib(); } else closeSearch(); }
  else if (at('.kt')) { e.preventDefault(); sKb = !sKb; if (!sOpen) openSearch(sKb); else { SQ.focus({ preventScroll: true }); drawLib(); } }
  else if (at('.sq')) { if (!at('input') || !sOpen) e.preventDefault(); if (!sOpen) openSearch(finger); else { if (finger) sKb = true; SQ.focus({ preventScroll: true }); drawLib(); } }
  else if (at('.ft')) send({ kind: 'fits', on: !(libData && libData.fits && libData.fits.on) });
  else if (at('.so')) send({ kind: 'bar' });
  else if (x = at('[data-so]')) { libTap = -1; send({ kind: 'sort', by: x.dataset.so }); }
  else if (x = at('[data-ld]')) SRC.load(+x.dataset.id, +x.dataset.ld);
  else if (at('.sb')) { G = { sb: true, moved: true }; motion = null; sbTo(e.clientY); }
  else if (at('.rows')) { x = at('.row'); G = { y: e.clientY, no: x ? +x.dataset.no : -1, id: x ? +x.dataset.id : 0, top: libTop, stop: !!motion, moved: false, tr: [[e.timeStamp, e.clientY]] }; motion = null; if (e.detail === 0 && e.type === 'click') libUp(); }
  else if (at('.lh')) { if (sOpen && !(libData && libData.q)) closeSearch(); else { sOpen = sKb = false; SQ.blur(); SRC.back(); } }
  return true;
}
function libUp(e) {      // gemessen wird mit den Zeiten der Ereignisse: stockt der Rechner kurz, läuft die Liste trotzdem richtig aus
  const g = G; G = null; if (!g || !lib) return; if (g.sb) return settle();
  if (g.moved) { const a = g.tr[0], b = g.tr[g.tr.length - 1], dt = (b[0] - a[0]) / 1000; return glide(dt > .01 && (!e || e.timeStamp - b[0] < 120) ? clamp(-600, 600, (a[1] - b[1]) / kOf() / ROW / dt * 1.15) : 0); }
  if (g.stop) return settle();      // der Finger hat nur die laufende Liste angehalten
  if (g.no < 0) return; const m = SRC.library(); if (m.bar) return send({ kind: 'bar' });
  if (m.kind === 'dirs') return SRC.open(g.no); if (!g.id) return;
  if (g.no === libTap) return SRC.again(g.id);      // die Knöpfe stehen schon da: zweites Tippen lädt, wenn klar ist, wohin
  libWas = m.abs; libTap = g.no; if (sKb) { sKb = false; SQ.blur(); } send({ kind: 'tap', val: g.no, id: g.id }); drawLib();
}
addEventListener('pointermove', e => {
  if (!G || !lib) return; if (G.sb) return sbTo(e.clientY); const d = G.y - e.clientY; if (!G.moved && Math.abs(d) < 12 * Math.max(.7, kOf())) return; if (!G.moved) { G.moved = true; G.y = e.clientY; return; }
  G.tr.push([e.timeStamp, e.clientY]); while (G.tr.length > 2 && e.timeStamp - G.tr[0][0] > 90) G.tr.shift(); const g = G; scrollTo(g.top + d / kOf() / ROW);
});
addEventListener('pointerup', e => libUp(e)); addEventListener('pointercancel', () => { if (G) { G = null; settle(); } });
let wheelT = 0; function libWheel(e) { motion = null; libTop += (e.deltaMode ? e.deltaY * 3 : e.deltaY / 40); scrollTo(e.deltaMode || Math.abs(e.deltaY) >= 40 ? Math.round(libTop) : libTop); clearTimeout(wheelT); wheelT = setTimeout(() => lib && settle(), 150); }

// ---------- Tastatur am Rechner ----------
// Lostippen sucht. Pfeile wählen, Enter öffnet oder zeigt die Load-Knöpfe, erst danach lädt eine Ziffer. Esc geht einen Schritt zurück
function libKeys(e) {
  const m = SRC.library(), typing = document.activeElement === SQ, k = e.key, go = no => { if (m.count) { libTap = -1; send({ kind: 'tap', val: clamp(0, m.count - 1, no), id: 0 }); } };
  if (e.ctrlKey && k.toLowerCase() === 'f') { e.preventDefault(); return openSearch(false); } if (e.ctrlKey || e.altKey && k.length > 1 || e.metaKey) return;
  if (sKb && k.length === 1) { sKb = false; drawLib(); }      // es gibt eine echte Tastatur
  if (k === 'ArrowDown' || k === 'ArrowUp') { e.preventDefault(); libTap = -1; send({ kind: 'turn', val: k === 'ArrowDown' ? 1 : -1 }); }
  else if (k === 'PageDown' || k === 'PageUp') { e.preventDefault(); go(m.abs + (k === 'PageDown' ? 1 : -1) * rowsN()); }
  else if (!typing && (k === 'Home' || k === 'End')) { e.preventDefault(); go(k === 'Home' ? 0 : m.count - 1); }
  else if (k === 'Enter') {
    e.preventDefault(); if (e.repeat) return; sKb = false; if (m.bar) return send({ kind: 'bar' });
    if (typing) { SQ.blur(); if (!SQ.value) sOpen = false; return drawLib(); } if (m.kind === 'dirs') return SRC.open(m.abs); if (m.count) { libTap = libTap === m.abs ? -1 : m.abs; drawLib(); }
  } else if (k === 'Escape') { e.preventDefault(); if (libTap >= 0) { libTap = -1; drawLib(); } else if (m.bar) send({ kind: 'bar' }); else if (sOpen || m.q) closeSearch(); else SRC.back(); }
  else if (!typing && libTap >= 0 && /^[1-4]$/.test(k)) { const x = rowAt(m, libTap); if (x && !e.repeat) SRC.load(x.id, +k - 1); }
  else if (!typing && k.length === 1 && k !== ' ') { if (k === '/') e.preventDefault(); openSearch(false); }      // das Zeichen landet gleich im Suchfeld
}
