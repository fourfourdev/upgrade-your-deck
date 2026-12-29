// Decides what the start window says and shows. One thing at a time: a sentence, at most one line below it, one button, and the scene shows the same thing.
// In the program the state comes from launcher.cs. With ?demo in a browser it can be clicked through without any hardware.
import { makeScene, calm } from './scene.js';
const $ = s => document.querySelector(s), q = new URLSearchParams(location.search), host = window.chrome?.webview;
const send = (what, more) => host ? host.postMessage({ do: what, ...more }) : console.log('do', what, more || '');

// ---- what can happen. parts: 1 there, 'ghost' missing, 'quiet' in the background ----
const ALL = { laptop: 1, stick: 1, controller: 1, left: 1, right: 1 }, ONLY = (...n) => Object.fromEntries(Object.keys(ALL).map(k => [k, n.includes(k) ? 1 : 'quiet']));
const NAMES = d => d.names || 'DDJ-1000 or DDJ-FLX10';      // from the controller files, so a new controller shows up here by itself
// a sign in front of every smaller button says what it does
const ARROW = 'M5 12h14m-6-6 6 6-6 6', SIGN = { swap: 'M4 8h15m-4-4 4 4-4 4M20 16H5m4-4-4 4 4 4', screens: 'M3 5h18v12H3zM9 21h6', pick: 'M3 5h18v12H3zM9 21h6', later: ARROW, keep: ARROW, hereRight: ARROW, stay: 'M6 6l12 12M18 6 6 18', stop: 'M7 7h10v10H7z', tell: 'M4 5h16v11h-8l-5 4v-4H4z', log: 'M6 3h12v18H6zM9.5 8h5M9.5 12h5M9.5 16h3' };
const S = {
  hello: { say: "Let's plug it all in.", more: 'Free and open source.', parts: { laptop: 1, stick: 0, controller: 0, left: 0, right: 0 }, view: 'all' },
  controller: { say: 'Plug in your controller.', more: d => NAMES(d) + ', with its USB cable.', parts: { laptop: 1, stick: 'quiet', controller: 'ghost', left: 'quiet', right: 'quiet' }, view: 'all' },
  controllerWait: { say: 'Still nothing?', more: 'Check the power switch on the back. Then try another cable or USB port.', parts: { laptop: 1, stick: 'quiet', controller: 'ghost', left: 'quiet', right: 'quiet' }, view: 'controller' },
  foreign: { say: d => `Your ${d.other} isn't supported yet.`, more: d => 'Right now it works with the ' + NAMES(d) + '. Tell me which one you have.', act: [['Tell me', 'tell']], parts: { ...ONLY('laptop'), controller: 'quiet' }, view: 'all' },
  rekordbox: { say: 'Close rekordbox.', more: 'Only one app can use your controller at a time.', parts: ONLY('laptop'), view: 'laptop', lap: 'rekordbox' },
  driver: { say: 'One driver missing.', more: d => `Your ${d.name} needs it to play sound. Install it, then restart Windows.`, act: [['Get the driver', 'driver']], parts: ONLY('laptop'), view: 'laptop', lap: 'driver' },
  noScreen: { say: 'Connect your screens.', more: 'HDMI for the picture, USB for power.', act: [['Use the laptop instead', 'laptop']], parts: { ...ALL, left: 'ghost', right: 'ghost', stick: 'quiet' }, view: 'screens' },
  oneScreen: { say: 'One screen. Got a second?', more: 'One is enough, it can show both sides.', act: [['Use just this one', 'one']], parts: { ...ALL, right: 'ghost', stick: 'quiet' }, view: 'screens', deck: { left: 'both' } },
  assign: { say: 'Is L on the left?', more: 'Look at your real screens. Upside down? Click it here and it turns.', act: d => [['Looks right', 'ok'], ['Swap L and R', 'swap'], ...(d.extra > 2 ? [['Other screens', 'pick']] : [])], parts: { ...ONLY('controller', 'left', 'right') }, view: 'screens', deck: { left: 'L', right: 'R' } },
  pickLeft: { say: 'Click your left screen.', more: 'The real one. Move the mouse over to it and click.', act: [['Back', 'unpick']], parts: { ...ONLY('left', 'controller') }, view: 'screens', deck: { left: 'here' } },
  pickRight: { say: 'Now the right one.', more: 'Move the mouse over to it and click.', act: [['Back', 'unpick']], parts: { ...ONLY('left', 'right', 'controller') }, view: 'screens', deck: { left: 'L', right: 'here' } },
  assignHere: { say: 'Which screen is this?', more: "Your laptop is closed, so I'm asking right here.", act: [['The left one', 'hereLeft'], ['The right one', 'hereRight']], parts: ONLY('left', 'right', 'controller'), view: 'screens', deck: { left: 'L', right: 'R' } },
  mirror: { say: 'Both show the same.', more: 'Windows copies one picture to both screens. I can change that for you.', act: [['Fix it', 'extend']], parts: ONLY('left', 'right'), view: 'screens', deck: { left: 'L', right: 'L' } },
  stick: { say: 'Got your USB stick?', more: 'The one with your playlists from rekordbox. You can plug it in later too.', act: [['Start without', 'later']], parts: { ...ALL, stick: 'ghost' }, view: 'stick', deck: { left: 'deck', right: 'deck' } },
  empty: { say: 'No playlists on this stick.', more: 'In rekordbox, right-click a playlist and choose Export Playlist.', act: [['Start without', 'later']], parts: ONLY('stick', 'laptop'), view: 'stick' },
  lid: { say: 'Closing the laptop stops the music.', more: 'Windows goes to sleep then. Set the lid to "Do nothing", or just leave it open.', act: [['Change that', 'lid'], ['Leave it open', 'later']], parts: { ...ALL, stick: 1 }, view: 'all', film: 'lid', deck: { left: 'run', right: 'run' } },
  ready: { say: 'Ready.', more: '', act: [['Play', 'start'], ['Change screens', 'screens']], parts: ALL, view: 'all', deck: { left: 'deck', right: 'deck' } },
  full: { say: d => d.saved === 'one' ? 'The decks fill the screen.' : 'The decks fill both screens.', more: d => d.here ? 'This window hides behind them. Open the laptop and it comes back.' : 'This window stays here. Quit brings everything back.', act: [['Got it', 'start']], parts: ONLY('left', 'right', 'controller'), view: 'screens', deck: { left: 'deck', right: 'deck' } },
  starting: { say: 'Here we go.', more: '', parts: ALL, view: 'screens', deck: { left: 'run', right: 'run' }, spin: 1 },
  live: { say: "You're live.", more: '', act: [['Quit', 'quit'], ['Change screens', 'screens']], parts: ALL, view: 'live', deck: { left: 'run', right: 'run' }, spin: 1 },
  silent: { say: 'No sound yet.', more: d => d.error || 'Pull the USB cable out, plug it back in and try again.', act: [['Try again', 'again'], ['Report it', 'tell']], parts: ONLY('controller'), view: 'controller' },
  lost: { say: 'Controller lost.', more: 'Check the USB cable and the power switch. It connects again by itself.', act: [['Quit', 'quit']], parts: { ...ALL, controller: 'ghost' }, view: 'all', deck: { left: 'deck', right: 'deck' } },
  again: { say: "Controller's back.", more: 'Give it a moment, the sound returns by itself.', act: [], parts: ALL, view: 'all', deck: { left: 'deck', right: 'deck' } },
  lostLeft: { say: 'Left screen lost.', more: 'Check its cables. The music keeps playing.', act: [['Change screens', 'screens']], parts: { ...ALL, left: 'ghost' }, view: 'screens', deck: { right: 'run' }, spin: 1 },
  lostRight: { say: 'Right screen lost.', more: 'Check its cables. The music keeps playing.', act: [['Change screens', 'screens']], parts: { ...ALL, right: 'ghost' }, view: 'screens', deck: { left: 'run' }, spin: 1 },
  lostOne: { say: 'Screen lost.', more: 'Check its cables. The music keeps playing.', act: [['Change screens', 'screens']], parts: { ...ALL, left: 'ghost', right: 'quiet' }, view: 'screens', spin: 1 },
  newScreens: { say: d => d.saved === 'two' ? 'Both screens are back.' : 'New screen, nice.', more: 'Want the decks on there? The music keeps playing.', act: [['Put them there', 'decks'], ['Leave it', 'stay']], parts: ONLY('left', 'right', 'controller'), view: 'screens', deck: { left: 'L', right: 'R' }, spin: 1 },
  stop: { say: 'Stop the music?', more: '', act: [['Keep playing', 'back'], ['Stop', 'stop']], parts: ALL, view: 'live', deck: { left: 'run', right: 'run' }, spin: 1 },
  stopping: { say: 'See you.', more: '', parts: { ...ALL }, view: 'all' },
  old: { say: 'An older version is running.', more: 'Quit it once, then the new one can start.', act: [['Quit', 'quit']], parts: ALL, view: 'live', deck: { left: 'run', right: 'run' }, spin: 1 },
  failed: { say: "That didn't work.", more: 'Try again. If it stays like this, send me the log file.', act: [['Try again', 'start'], ['Show the log', 'log']], parts: { ...ALL }, view: 'all' },
  broken: { say: "Something's missing.", more: 'A file of the program is gone. Install it again, your settings stay.', act: [['Download', 'download']], parts: ONLY('laptop'), view: 'laptop' },
  chrome: { say: 'Chrome is missing.', more: 'It shows the decks on your screens.', act: [['Get Chrome', 'chrome']], parts: ONLY('laptop'), view: 'laptop', lap: 'chrome' },
  // only on a Mac, for the version to come. What each model can do is in Apple's technical data, nothing of this was tried on a real Mac yet
  macOne: { say: 'Your Mac runs one screen.', more: d => `That's all a ${d.mac || 'MacBook Air M2'} can do. One is enough, it can show both sides.`, act: [['Use just this one', 'one']], parts: { ...ALL, right: 'quiet', stick: 'quiet' }, view: 'screens', deck: { left: 'both' } },
  macLid: { say: 'Close the lid for two screens.', more: d => `A ${d.mac || 'MacBook Air M3'} needs that, plus power, a mouse and a keyboard.`, act: [['Use one screen', 'one']], parts: { ...ALL, right: 'ghost', stick: 'quiet' }, view: 'all', deck: { left: 'both' } },
  macAdapter: { say: 'One adapter per screen.', more: 'USB-C to HDMI, each in its own port. If your Mac has HDMI, one screen goes straight in there.', act: [['Use the laptop instead', 'laptop']], parts: { ...ALL, left: 'ghost', right: 'ghost', stick: 'quiet' }, view: 'screens' },
  macHub: { say: 'Both show the same.', more: 'Hubs with two HDMI ports often do that on a Mac. Use one adapter per screen.', act: [['Use it like this', 'one']], parts: ONLY('left', 'right'), view: 'screens', deck: { left: 'L', right: 'L' } },
};

// while the music plays the window goes dark. White again means: it needs you
const NIGHT = new Set(['starting', 'live', 'again', 'lostLeft', 'lostRight', 'lostOne', 'newScreens', 'stop', 'old']);
const FONT = (g, w = 680) => `${w} ${g}px ${getComputedStyle(document.documentElement).getPropertyValue('--font')}`; let seenExtra, sc, cur = '', data = { name: 'DDJ-1000', other: 'DDJ-400' }, turned = { left: 0, right: 0 };

// ---- pictures on the displays ----
const back = (x, c, col = '#0a0b0c') => { x.setTransform(1, 0, 0, 1, 0, 0); x.globalAlpha = 1; x.fillStyle = col; x.fillRect(0, 0, c.width, c.height); };
function letter(x, c, s) { back(x, c); x.fillStyle = '#ececec'; x.textAlign = 'center'; x.textBaseline = 'middle'; x.font = FONT(s.length > 2 ? 190 : 430); x.fillText(s === 'both' ? 'L + R' : s, c.width / 2, c.height / 2 + 14); }
const HILL = Array.from({ length: 640 }, (_, i) => { const beat = i % 16, k = Math.exp(-beat / 3.2), sw = .5 + .5 * Math.sin(i / 23) * Math.sin(i / 71); return [k, Math.max(0, .75 - Math.abs(beat - 8) / 6) * sw, .25 + .5 * Math.abs(Math.sin(i * 12.9898) * 43758.5453 % 1) * sw]; });
const song = side => { const p = (sc?.played() || 0) + (side === 'right' ? 15.4 : 0), left = (side === 'right' ? 165 : 135) - p % 130; return { p, time: `${String(Math.floor(left / 60)).padStart(2, '0')}:${String(Math.floor(left % 60)).padStart(2, '0')}` }; };      // both screens and both wheels show the same moment
function deck(x, c, side) {      // a drawn deck in the look of the player: waveform, playhead, time
  const w = c.width, h = c.height, { p, time } = song(side), off = p * 50, mid = h * .46; back(x, c, '#07080a');
  for (let px = 0; px < w; px += 5) { const s = HILL[Math.floor((px / 5 + off) % 640)]; const b = [['#2f6bff', s[0] * 165], ['#ff7a1a', s[1] * 118], ['#ffe2c4', s[2] * 62]]; for (const [col, a] of b) { x.fillStyle = col; x.fillRect(px, mid - a, 4, a * 2); } }
  x.fillStyle = '#ff3b30'; x.fillRect(w / 2 - 3, mid - 190, 6, 380); x.fillStyle = '#ececec'; x.font = FONT(58, 640); x.textBaseline = 'alphabetic'; x.textAlign = 'left'; x.fillText(side === 'left' ? '1' : '2', 34, 74);
  x.font = FONT(76, 640); x.fillText('-' + time, 34, h - 38); x.textAlign = 'right'; x.fillText('146.0', w - 34, h - 38);
}
// the display in a jog wheel. Only a few big things, so it stays readable at this size. The ring runs once around in 1.8 seconds, like a record at 33
function jog(x, c, side) {
  const w = 768, m = w / 2, { p, time } = song(side), col = side === 'left' ? '#4a98ff' : '#ff8c2e'; back(x, c, '#040506'); x.scale(c.width / w, c.width / w);
  x.lineWidth = 34; x.strokeStyle = '#25282d'; x.beginPath(); x.arc(m, m, m - 32, 0, 7); x.stroke(); const a = p / 1.8 * 2 * Math.PI - Math.PI / 2; x.strokeStyle = col; x.beginPath(); x.arc(m, m, m - 32, a - 1.15, a); x.stroke(); x.strokeStyle = '#fff'; x.beginPath(); x.arc(m, m, m - 32, a - .07, a + .07); x.stroke();
  x.textAlign = 'center'; x.textBaseline = 'middle'; x.fillStyle = '#fff'; x.font = FONT(158, 760); x.fillText('146.0', m, w * .29); x.fillStyle = '#fff'; x.font = FONT(118, 700); x.fillText('-' + time, m, w * .75);
  for (let i = -20; i <= 20; i++) { const n = Math.floor(p * 25) + i, s = HILL[((n % 640) + 640) % 640], q = m + i * 14 - (p * 25 % 1) * 14, b = 14 + s[0] * 62; x.fillStyle = col; x.globalAlpha = i < 0 ? .45 : 1; x.fillRect(q - 5, w * .525 - b, 10, b * 2); } x.globalAlpha = 1; x.fillStyle = '#fff'; x.fillRect(m - 4, w * .415, 8, w * .22);
}
const LAP = {
  text: (x, c, a, b) => { back(x, c, '#0b0c0d'); x.textAlign = 'center'; x.textBaseline = 'middle'; x.fillStyle = '#ececec'; x.font = FONT(112); x.fillText(a, c.width / 2, c.height / 2 - (b ? 62 : 0)); if (b) x.fillText(b, c.width / 2, c.height / 2 + 66); },
  win: (x, c, name, k = 1) => { back(x, c, '#ff4f00'); x.save(); x.translate(c.width / 2, c.height / 2); x.scale(k, k); x.globalAlpha = k; x.fillStyle = '#121315'; x.beginPath(); x.roundRect(-480, -290, 960, 580, 26); x.fill(); x.fillStyle = '#ececec'; x.textAlign = 'center'; x.textBaseline = 'middle'; x.font = FONT(96); x.fillText(name, 0, 20); x.lineWidth = 9; x.lineCap = 'round'; x.strokeStyle = '#ececec'; x.beginPath(); x.moveTo(400, -250); x.lineTo(436, -214); x.moveTo(436, -250); x.lineTo(400, -214); x.stroke(); x.restore(); },
};
function screen(n, what, t0) {
  // a click turns the real screen. The one in the picture spins once and ends up the right way round
  const d = sc.D[n]; delete sc.paint[n]; if (!what) { d.light.go(0, 260, 'inout'); return; } d.light.go(1, 420, 'out', 120);
  const turnBy = { from: d.turn ?? turned[n] * 2 * Math.PI, t: performance.now() }; const paint = (x, c, t) => { if (what === 'deck' || what === 'run') deck(x, c, n); else letter(x, c, what); };
  sc.paint[n] = (x, c, t) => {
    const goal = turned[n] * 2 * Math.PI, k = calm.matches ? 1 : Math.min(1, (t - turnBy.t) / 760), e = 1 - Math.pow(1 - k, 4), a = turnBy.from + (goal - turnBy.from) * e; d.turn = a; paint(x, c, t);
    if (a % (2 * Math.PI)) { const o = paint.o ||= new OffscreenCanvas(c.width, c.height), y = o.getContext('2d'); y.drawImage(c, 0, 0); back(x, c); x.translate(c.width / 2, c.height / 2); x.rotate(a); x.drawImage(o, -c.width / 2, -c.height / 2); x.setTransform(1, 0, 0, 1, 0, 0); }
    if (k >= 1 && what !== 'run') { d.t.needsUpdate = true; delete sc.paint[n]; } };
  sc.wake();
}
function laptop(what) {
  const d = sc.D.laptop, x = d.x, c = d.c; delete sc.paint.laptop; if (!what) { d.light.go(0, 260, 'inout'); return; } d.light.go(1, 400);
  if (what === 'rekordbox') { const t0 = performance.now(); if (calm.matches) LAP.win(x, c, 'rekordbox'); else sc.paint.laptop = (x, c, t) => { const u = ((t - t0) % 3600) / 3600, k = u < .62 ? 1 : u < .72 ? 1 - (u - .62) * 10 : u < .88 ? 0 : (u - .88) / .12; LAP.win(x, c, 'rekordbox', Math.max(.001, k)); }; }
  else if (what === 'driver') LAP.text(x, c, 'Audio driver', 'missing'); else if (what === 'chrome') LAP.text(x, c, 'Chrome', 'missing'); else LAP.text(x, c, what);
  d.t.needsUpdate = true; sc.wake();
}

// ---- go to a situation ----
let filmT; const wait = ms => new Promise(f => setTimeout(f, calm.matches ? 0 : ms));
function show(id, more = {}) {
  const s = S[id]; if (!s) return; if (id === cur && data.extra === seenExtra && !more.again) return; seenExtra = data.extra; const same = id === cur; const first = !cur; cur = id; clearTimeout(filmT); const f = v => (typeof v === 'function' ? v(data) : v || '').replaceAll("'", '\u2019');
  const m = $('main'); m.classList.add('out'); setTimeout(() => { $('#say').textContent = f(s.say); $('#say').className = f(s.say).length > 23 ? 'long' : ''; $('#more').textContent = f(s.more); $('#do').replaceChildren(...((typeof s.act === 'function' ? s.act(data) : s.act) || []).map(([t, a], i) => { const b = document.createElement('button'); b.textContent = f(t); b.dataset.do = a; if (i && SIGN[a]) b.insertAdjacentHTML('afterbegin', `<svg viewBox="0 0 24 24" aria-hidden="true"><path d="${SIGN[a]}"/></svg>`); return b; })); m.classList.remove('out'); }, NIGHT.has(id) !== dark && !first && !calm.matches ? 560 : first || calm.matches ? 0 : 170);
  night(NIGHT.has(id), first); if (!same) stage(id, first);
}
let dark = false; function night(on, first) {
  if (on === dark) return; dark = on; document.documentElement.classList.toggle('night', on); sc?.mood(on, first ? 1 : 900); setTimeout(() => send('frame', { side: dark ? 'night' : 'day' }), first || calm.matches ? 0 : 400);
  if (!first && !calm.matches) $('#head').animate([{ left: on ? '0' : '100%', opacity: 1 }, { left: on ? '100%' : '0', opacity: 1 }], { duration: 900, easing: 'cubic-bezier(.6, 0, .2, 1)' });
}
// the same situation in the 3D scene. It may load a moment longer than the words
function stage(id, first) {
  if (!sc) return; const s = S[id], p = s.parts, had = sc.P.controller.how; for (const n in p) sc.P[n].show(p[n]);
  sc.view(s.view, first ? 1 : 1300);
  if (p.controller === 1 || p.controller === 'quiet') sc.plug.go(1, 900, 'snap', had === 'ghost' || !had ? 620 : 0); else sc.plug.set(0);
  sc.lid.go(-16, 900, 'inout'); laptop(s.lap); screen('left', s.deck?.left); screen('right', s.deck?.right); sc.spin.go(s.spin || 0, s.spin ? 1600 : 900, 'inout');
  if (s.film === 'lid') lidFilm(id);
  document.querySelectorAll('#demo button').forEach(b => b.classList.toggle('is', b.dataset.id === id));
}
async function lidFilm(id) {      // what happens when the laptop is closed: the screens go dark
  if (calm.matches) return; await wait(1100); while (cur === id) { sc.spin.go(1, 700); await wait(1100); if (cur !== id) return; sc.lid.go(86, 1100, 'inout'); await wait(1000); if (cur !== id) return; sc.D.left.light.go(0, 200); sc.D.right.light.go(0, 200); sc.spin.go(0, 900, 'out'); await wait(1900); if (cur !== id) return; sc.lid.go(-16, 1100, 'inout'); await wait(700); if (cur !== id) return; sc.D.left.light.go(1, 400); sc.D.right.light.go(1, 400); await wait(1800); }
}
// the picture always shows how it should be. On a swap the two screens fly to the other side
function swap() { if (calm.matches || !sc) return; sc.swap.set(1); sc.wake(); sc.swap.go(0, 1000, 'inout', 60); }
function act(a) {
  if (a === 'swap') swap();
  if (!host && q.has('demo')) { const next = { ok: 'stick', later: 'ready', start: cur === 'ready' ? 'full' : 'starting', quit: 'stop', stop: 'ready', back: 'live', screens: 'assign', one: 'stick', laptop: 'stick', extend: 'assign', lid: 'ready', pick: 'pickLeft', unpick: 'assign', hereLeft: 'stick', hereRight: 'stick', decks: 'live', stay: 'live', again: 'starting' }[a]; if (next) show(next); if (next === 'starting') setTimeout(() => cur === 'starting' && show('live'), 2600); }
  send(a);
}
document.addEventListener('click', e => { const b = e.target.closest('[data-do]'); if (b) act(b.dataset.do); });
// the frame around a button is only for people who use the keyboard
document.addEventListener('keydown', e => e.key === 'Tab' && document.documentElement.classList.add('keys'), true); document.addEventListener('pointerdown', () => document.documentElement.classList.remove('keys'), true);
document.addEventListener('contextmenu', e => host && e.preventDefault());
$('#scene').addEventListener('click', e => { if (cur !== 'assign') return; const n = sc.at(e); if (n !== 'left' && n !== 'right') return; turned[n]++; screen(n, S.assign.deck[n]); send('turn', { side: n }); });
$('#scene').addEventListener('pointermove', e => { const n = cur === 'assign' && sc?.at(e); e.target.style.cursor = n === 'left' || n === 'right' ? 'pointer' : ''; });

// ---- start ----
host?.addEventListener('message', e => { data = { ...data, ...e.data }; sc?.kind(data.name); if (data.version) $('#version').textContent = data.version.replace('-', ' '); if (data.show) show(data.show); });
if (!host) $('#version').textContent = '0.4.0 beta';
if (q.has('demo')) { const box = document.createElement('div'); box.id = 'demo'; for (const id in S) { const b = document.createElement('button'); b.dataset.id = id; b.textContent = id; b.onclick = () => show(id); box.append(b); } document.body.append(box); if (q.get('demo') === '0') box.remove(); }
window.uyd = { show, S }; send('ready');      // the words are there at once, the scene follows
makeScene($('#scene'), data.name).then(x => { sc = window.uyd.scene = x; sc.jogs.paint = jog; document.fonts.ready.then(() => sc.jogs.again()); sc.kind(data.name); if (dark) sc.mood(true, 1); if (cur) stage(cur, true); document.body.classList.add('on'); }, e => console.error('3D is not available', e));
if (!host) { show(q.get('show') || 'hello'); if (!q.get('show')) { await wait(1500); show('controller'); } }
