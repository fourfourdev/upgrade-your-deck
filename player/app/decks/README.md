# Deck windows without Chrome (trial)

A small program that shows the decks in windows of its own. It uses WebView2, the browser part that comes with Windows, and the page in `web` as it is. The player stays a separate program: if a window fails, the music goes on.

| File | What it does | On a Mac |
|---|---|---|
| `menu.js` | the handle and the menu on every deck, put into the page from outside | the same file, as a `WKUserScript` |
| `panel.html`, `.css`, `.js` | the small window: choose the screens, decks are hidden, music is still playing | the same files |
| `plan.cs` | which deck goes on which screen, only names and numbers | the same rules, written again |
| `decks.cs` | windows, messages from Windows, WebView2, start and end of the player | written again with `NSWindow` and `WKWebView` |

    .\build.ps1                      the player, once
    .\app\decks\build.ps1            the trial in dist\deck-windows, start "Deck Screens.exe"
    .\app\decks\test-plan.ps1        all screen cases, no windows
    node app\decks\test-windows.mjs  real windows on invented screens, nobody can see them
    node app\decks\measure.mjs 30 own chrome

**The bridge between page and program** is two functions: the page sends `{do: "hide"}` with `postMessage`, the program answers by calling `deckHost({...})`. Both exist in WebView2 and in WKWebView.

**Not part of the trial yet:** the installer, `start.ps1` and the start window still open Chrome. `data\decks.log` lists the screens and everything that happened to the windows.
