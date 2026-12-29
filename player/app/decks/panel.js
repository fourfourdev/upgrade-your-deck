// The small window of the deck program: which screen shows what, the decks are hidden, music is still playing. The program says what to show with deckHost({...}).
const $ = s => document.querySelector(s), view = $('#view');
const send = (what, more) => { const w = window.chrome?.webview || window.webkit?.messageHandlers?.deck; w?.postMessage({ do: what, ...more }); };
const NAME = ['Nothing', 'Left deck', 'Right deck', 'Both sides'];
let m = {}, role = {};
const pic = s => { const max = s.w / s.h > 1.8 ? 200 : 170, w = max, h = Math.min(124, w * s.h / s.w), r = role[s.id] || 0;
  return s.mine ? `<div class="pic lap"><div class="${r ? '' : 'off'}" style="width:${w}px;height:${h}px">${r ? `<span class="win">${NAME[r]}<br><small>in a window</small></span>` : 'stays free'}</div></div>` : `<div class="pic"><div class="${r ? '' : 'off'}" style="width:${w}px;height:${h}px">${NAME[r]}${r ? '<small>fills the screen</small>' : ''}</div></div>`; };
function choose() {
  const l = m.screens, extra = l.filter(s => !s.mine).length, any = l.some(s => role[s.id]);
  const head = m.gone ? 'Your deck screens are gone' : l.length === 1 && l[0].mine ? 'No extra screen connected' : 'Which screen shows what?';
  const text = m.gone ? 'The music keeps playing. Plug the screens in again and the decks come back by themselves.' : extra ? `The decks fill ${extra > 1 ? 'the screens you choose' : 'your extra screen'}. ${l.some(s => s.mine) ? 'Your laptop stays free. ' : ''}To get out, click the three dots on a deck or press Esc.` : 'The decks open in a normal window. Connect your screens at any time, this window will ask again.';
  view.innerHTML = `<h1>${head}</h1><p>${text}</p><div class="screens">${l.map(s => `<div class="card">${pic(s)}<div class="name">${s.mine ? 'Main screen' : 'Screen ' + s.no}${s.here ? ', you are here' : ''}</div>
    <div class="pick">${[1, 2, 3, 0].map(r => `<button data-id="${s.no}" data-role="${r}" class="${(role[s.id] || 0) === r ? 'on' : ''}" aria-pressed="${(role[s.id] || 0) === r}">${NAME[r]}</button>`).join('')}</div>${s.mine ? '' : `<button class="turn" data-do="turn" data-id="${s.no}">Upside down? Turn it</button>`}</div>`).join('')}</div>
    <div class="go">${m.cancel ? '<button data-do="cancel">Cancel</button>' : ''}<button class="main" data-do="use" ${any ? '' : 'disabled'}>Show the decks</button></div>`;
}
const VIEWS = {
  choose,
  hidden() { view.innerHTML = `<h1>The decks are hidden</h1><p>${m.playing ? 'The music keeps playing.' : 'The player is still running.'}</p><div class="go"><button class="main" data-do="show">Show the decks</button><button data-do="screens">Change screens</button><button data-do="quit">Quit</button></div>`; },
  ask() { view.innerHTML = '<h1>Music is still playing</h1><p>If you quit now, the music stops.</p><div class="go"><button class="main" data-do="stay">Keep playing</button><button class="stop" data-do="stop">Quit and stop the music</button></div>'; } };
window.deckHost = x => { m = x; if (x.screens) { role = {}; for (const s of x.screens) if (s.role) role[s.id] = s.role; } VIEWS[x.show]?.(); view.querySelector('.main')?.focus(); };
view.addEventListener('click', e => {
  const b = e.target.closest('button'); if (!b || b.disabled) return; const s = (m.screens || []).find(x => x.no === +b.dataset.id);
  if (b.dataset.role !== undefined) {      // if another screen has that role, the two trade places. "Both sides" is only on one screen
    const r = +b.dataset.role, old = role[s.id] || 0; for (const k in role) if (k !== s.id && r && role[k] === r) role[k] = old === 3 ? 0 : old; if (r === 3) for (const k in role) role[k] = 0; else if (r) for (const k in role) if (role[k] === 3) role[k] = 0;
    role[s.id] = r; choose(); send('preview', { roles: roles() });
  } else if (b.dataset.do === 'turn') send('turn', { id: s.id }); else if (b.dataset.do === 'use') send('use', { roles: roles() }); else send(b.dataset.do);
});
const roles = () => Object.entries(role).filter(x => x[1]).map(([id, r]) => id + '|' + r).join('\n');
addEventListener('keydown', e => { if (e.key === 'Escape') send(m.show === 'ask' ? 'stay' : m.show === 'hidden' ? 'show' : 'cancel'); });
send('ready');
