// The way out on every deck: a small handle at the right edge and a menu. The window program puts this into the page of the player, the page itself knows nothing about it.
// Works the same in WebView2 (Windows) and WKWebView (Mac): the page calls send(), the program calls deckHost({...}).
(() => {
  if (window.top !== window || window.deckHost) return;
  const send = (what, more) => { const m = { do: what, ...more }, w = window.chrome?.webview || window.webkit?.messageHandlers?.deck; w?.postMessage(m); };
  let host = { left: false, pair: false, full: true, closed: false, playing: 0, note: '', quiet: true, hint: false }, open = false, ask = false, root, box, timer;
  const css = `
    :host{all:initial;position:fixed;inset:0;z-index:2147483000;pointer-events:none;--k:1;font-family:"Segoe UI",system-ui,sans-serif;color:#fff}
    button{all:unset;box-sizing:border-box;cursor:pointer;pointer-events:auto;-webkit-tap-highlight-color:transparent}
    button:focus-visible{outline:calc(3px*var(--k)) solid #4aa3ff;outline-offset:calc(2px*var(--k))}
    .handle{position:absolute;right:0;top:32%;width:calc(52px*var(--k));height:calc(92px*var(--k));display:var(--handle,grid);place-items:center end}
    .handle i{display:grid;place-content:center;gap:calc(5px*var(--k));width:calc(24px*var(--k));height:calc(60px*var(--k));background:rgb(18 20 26/.86);border-radius:calc(9px*var(--k)) 0 0 calc(9px*var(--k));box-shadow:0 0 0 1px rgb(255 255 255/.22)}
    .handle b{width:calc(5px*var(--k));height:calc(5px*var(--k));border-radius:9px;background:#fff}.handle:hover i{background:#2b303c}
    .hint{display:var(--handle,block);position:absolute;right:calc(34px*var(--k));top:calc(32% + 24px*var(--k));padding:calc(9px*var(--k)) calc(16px*var(--k));background:#fff;color:#0b0b0b;border-radius:calc(9px*var(--k));font-size:calc(20px*var(--k));font-weight:600;white-space:nowrap}
    .veil{position:absolute;inset:0;background:rgb(0 0 0/.72);pointer-events:auto;display:grid;place-items:center}
    .menu{width:calc(560px*var(--k));display:grid;gap:calc(10px*var(--k))}
    h2{margin:0 0 calc(6px*var(--k));font-size:calc(30px*var(--k));font-weight:700;line-height:1.2;text-align:center}
    p{margin:0 0 calc(8px*var(--k));font-size:calc(20px*var(--k));line-height:1.4;text-align:center;color:#c4cad6}
    .menu button{min-height:calc(66px*var(--k));padding:0 calc(24px*var(--k));border-radius:calc(12px*var(--k));background:#262b36;font-size:calc(24px*var(--k));font-weight:600;display:flex;align-items:center;justify-content:space-between;gap:calc(20px*var(--k))}
    .menu button span{font-size:calc(17px*var(--k));font-weight:400;color:#aab2c0;text-align:right}
    .menu button:hover{background:#353b49}.menu button.main{background:#fff;color:#0b0b0b}.menu button.main span{color:#4a4c50}.menu button.stop{background:#d61f1f}
    .note{position:absolute;left:0;right:0;bottom:0;min-height:calc(64px*var(--k));display:flex;align-items:center;justify-content:center;gap:calc(22px*var(--k));padding:calc(8px*var(--k)) calc(20px*var(--k));box-sizing:border-box;background:#ffb547;color:#1a1200;font-size:calc(22px*var(--k));font-weight:600;pointer-events:auto}
    .note button{min-height:calc(48px*var(--k));padding:0 calc(20px*var(--k));display:grid;place-items:center;border-radius:calc(9px*var(--k));background:#1a1200;color:#fff;font-size:calc(20px*var(--k));white-space:nowrap}.note button.x{background:none;color:#1a1200;padding:0 calc(8px*var(--k))}
    [hidden]{display:none!important}`;
  const NOTE = {
    left: ['The left screen is gone. The music keeps playing.', 'both', 'Show both sides here'], right: ['The right screen is gone. The music keeps playing.', 'both', 'Show both sides here'],
    new: ['New screen connected.', 'screens', 'Choose what it shows'] };
  const item = (what, text, more = '', cls = '') => `<button data-do="${what}" class="${cls}">${text}<span>${more}</span></button>`;
  function draw() {
    if (!root) return;
    const n = !open && NOTE[host.note];
    box.innerHTML = `<button class="handle" data-do="menu" aria-label="Menu: hide the decks, change screens, quit"><i><b></b><b></b><b></b></i></button>${host.hint && !open ? '<div class="hint">Way out: click here or press Esc</div>' : ''}
      ${n ? `<div class="note" role="alert">${n[0]}<button data-do="${n[1]}">${n[2]}</button><button class="x" data-do="later" aria-label="Close this message">Later</button></div>` : ''}
      ${!open ? '' : ask ? `<div class="veil"><div class="menu" role="dialog"><h2>Music is still playing</h2><p>If you quit now, the music stops.</p>${item('stay', 'Keep playing', '', 'main')}${item('stop', 'Quit and stop the music', '', 'stop')}</div></div>`
      : `<div class="veil"><div class="menu" role="dialog">${item('close', 'Back to the decks', 'Esc', 'main')}${host.closed ? item('show', 'Show all decks') : ''}${item('screens', 'Change screens', 'which deck goes where')}${host.pair ? item('swap', 'Swap left and right') : ''}${item('hide', 'Hide the decks', 'the music keeps playing')}${host.quiet ? '' : item('quiet', 'Block Windows messages', 'opens the setting')}${item('quit', 'Quit')}</div></div>`}`;
  }
  function menu(on, question = false) { open = on; ask = question; host.hint = false; draw(); if (on) root.querySelector('.main')?.focus(); send('menu', { open }); }
  function act(what) {
    if (what === 'menu') menu(!open); else if (what === 'close' || what === 'stay') menu(false);
    else if (what === 'later') { send('later'); host.note = ''; draw(); }
    else { if (what !== 'quit') menu(false); send(what); }
  }
  window.deckHost = m => { const q = m.ask; delete m.ask; Object.assign(host, m); if (m.hint) { clearTimeout(timer); timer = setTimeout(() => { host.hint = false; draw(); }, 12000); } if (q) menu(true, true); else if (!open || !ask) draw(); };
  const fit = () => root?.host.style.setProperty('--k', Math.max(.55, Math.min(innerWidth / 1024, innerHeight / 600)));
  function start() {
    const el = document.createElement('div'); el.id = 'deck-menu'; root = el.attachShadow({ mode: 'open' }); root.innerHTML = `<style>${css}</style><div></div>`; box = root.lastChild; document.documentElement.append(el);
    const st = document.createElement('style'); st.textContent = 'html.libopen #deck-menu{--handle:none}'; document.head.append(st);      // the open library has its scroll bar at the right edge, the handle would cover it
    root.addEventListener('click', e => { e.stopPropagation(); const b = e.composedPath().find(x => x.dataset?.do); if (b) act(b.dataset.do); else if (open && !ask && e.composedPath().every(x => !x.classList?.contains('menu'))) menu(false); });
    el.addEventListener('wheel', e => e.stopPropagation());
    addEventListener('resize', fit); fit(); draw(); send('ready');
  }
  // Before the page sees the key: while the menu is open, no other key reaches the decks. With the menu closed the page gets Esc first, it closes the search and then the library.
  // Only an Esc the page had no use for (it did not call preventDefault) opens the menu. A key that is held down never does
  addEventListener('keydown', e => { if (e.key === 'Escape') { if (open) { e.stopImmediatePropagation(); if (!e.repeat) menu(false); } else if (!e.repeat) setTimeout(() => { if (!e.defaultPrevented && !open) menu(true); }); } else if (e.key === 'F11') { e.preventDefault(); send('full'); } else if (open) e.stopImmediatePropagation(); }, true);
  if (document.readyState === 'loading') addEventListener('DOMContentLoaded', start); else start();
})();
