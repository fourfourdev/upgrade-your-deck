// The deck windows without Chrome: windows of our own that show the page of the player with WebView2, the browser part that comes with Windows.
// A program of its own, separate from the player: if a window fails, the music goes on. It reacts to messages from Windows instead of looking again and again.
//   plan.cs    which deck goes on which screen (no hardware needed to test it)
//   menu.js    the way out on every deck, panel.html/.js/.css the small window. Both are plain web pages and meant for the Mac too
// Options: --port N   --data DIR   --demo (two demo tracks, no controller, no sound)
// For tests: UYD_SCREENS=FILE (invented screens, one per line: id|x,y,w,h|mine), UYD_GHOST=1 (windows nobody can see or click), UYD_DEBUG_PORT=N, UYD_PROFILES=shared|own
// C# 5 only, compiled by app\decks\build.ps1 with the compiler that comes with Windows.
using System; using System.Collections.Generic; using System.Diagnostics; using System.Drawing; using System.Globalization; using System.IO; using System.Net; using System.Runtime.InteropServices; using System.Text; using System.Threading; using System.Threading.Tasks; using System.Web.Script.Serialization; using System.Windows.Forms; using Microsoft.Web.WebView2.Core;

static class Win {
  public delegate void Hook(IntPtr h, uint e, IntPtr w, int o, int c, uint t, uint ms);
  [DllImport("user32.dll")] public static extern IntPtr SetWinEventHook(uint a, uint b, IntPtr m, Hook p, uint pid, uint tid, uint f);
  [DllImport("user32.dll")] public static extern bool UnhookWinEvent(IntPtr h);
  [DllImport("user32.dll", CharSet = CharSet.Unicode)] public static extern uint RegisterWindowMessage(string s);
  [DllImport("user32.dll")] public static extern bool PostMessage(IntPtr h, uint m, IntPtr w, IntPtr l);
  [DllImport("user32.dll")] public static extern bool SetWindowPos(IntPtr h, IntPtr a, int x, int y, int w, int e, uint f);
  [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr h);
  [DllImport("user32.dll")] public static extern bool SetLayeredWindowAttributes(IntPtr h, uint k, byte a, uint f);
  [DllImport("user32.dll")] public static extern IntPtr MonitorFromPoint(Point p, uint f);
  [DllImport("shcore.dll")] public static extern int GetDpiForMonitor(IntPtr m, int t, out uint x, out uint y);
  [DllImport("kernel32.dll")] public static extern uint SetThreadExecutionState(uint f);
  [DllImport("dwmapi.dll")] public static extern int DwmSetWindowAttribute(IntPtr h, int a, ref int v, int n);
  // tells the taskbar that this window fills its screen, so it stays below
  [ComImport, Guid("602D4995-B13A-429b-A66E-1935E44F4317"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)] interface ITaskbarList2 { void HrInit(); void AddTab(IntPtr h); void DeleteTab(IntPtr h); void ActivateTab(IntPtr h); void SetActiveAlt(IntPtr h); void MarkFullscreenWindow(IntPtr h, [MarshalAs(UnmanagedType.Bool)] bool on); }
  [ComImport, Guid("56FDF344-FD6D-11d0-958A-006097C9A090")] class TaskbarList { }
  static ITaskbarList2 bar;
  public static void Fullscreen(IntPtr h, bool on) { try { if (bar == null) { bar = (ITaskbarList2)new TaskbarList(); bar.HrInit(); } bar.MarkFullscreenWindow(h, on); } catch (COMException) { } catch (InvalidCastException) { } }
  // no swiping in of Windows menus from the edge of a touch screen while a deck fills it
  [StructLayout(LayoutKind.Sequential)] struct KEY { public Guid g; public uint id; }
  [StructLayout(LayoutKind.Explicit, Size = 24)] struct VAR { [FieldOffset(0)] public ushort vt; [FieldOffset(8)] public short b; }
  [ComImport, Guid("886d8eeb-8cf2-4446-8d02-cdba1dbdcf99"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)] interface IPropertyStore { void GetCount(out uint n); void GetAt(uint i, out KEY k); void GetValue(ref KEY k, out VAR v); void SetValue(ref KEY k, ref VAR v); void Commit(); }
  [DllImport("shell32.dll")] static extern int SHGetPropertyStoreForWindow(IntPtr h, ref Guid i, out IPropertyStore s);
  public static void NoEdgeSwipes(IntPtr h) { try { var i = new Guid("886d8eeb-8cf2-4446-8d02-cdba1dbdcf99"); IPropertyStore s; if (SHGetPropertyStoreForWindow(h, ref i, out s) != 0) return; var k = new KEY { g = new Guid("32CE38B2-2C9A-41B1-9BC5-B3784394AA44"), id = 2 }; var v = new VAR { vt = 11, b = -1 }; s.SetValue(ref k, ref v); Marshal.ReleaseComObject(s); } catch (COMException) { } }
  // are Windows messages blocked right now? True also when Windows does not say
  public static bool Quiet() { try { Type t = Type.GetType("Windows.UI.Notifications.ToastNotificationManager, Windows.UI.Notifications, ContentType=WindowsRuntime"); if (t == null) return true; object u = t.GetMethod("GetDefault").Invoke(null, null); return Convert.ToInt32(u.GetType().GetProperty("NotificationMode").GetValue(u, null)) != 0; } catch (Exception) { return true; } }
  public static float Scale(Point p) { uint x = 96, y; try { GetDpiForMonitor(MonitorFromPoint(p, 2), 0, out x, out y); } catch (DllNotFoundException) { } return x / 96f; }
}

// a window with one web page in it
class Pane : Form {
  protected readonly Decks app; protected CoreWebView2Controller web; readonly string profile; protected readonly string from; public bool Ready;
  static readonly JavaScriptSerializer json = new JavaScriptSerializer();
  protected Pane(Decks app, string profile, string from) { this.app = app; this.profile = profile; this.from = from; AutoScaleMode = AutoScaleMode.None; StartPosition = FormStartPosition.Manual; Icon = app.Icon; KeyPreview = true; }
  protected override CreateParams CreateParams { get { CreateParams p = base.CreateParams; if (Decks.Ghost) p.ExStyle |= 0x80000 | 0x20 | 0x08000000; return p; } }
  protected override bool ShowWithoutActivation { get { return Decks.Ghost; } }
  protected override void OnHandleCreated(EventArgs e) { base.OnHandleCreated(e); if (Decks.Ghost) Win.SetLayeredWindowAttributes(Handle, 0, 1, 2); }
  protected async Task Open(bool scale) {
    CoreWebView2Environment env = await app.Web(); if (IsDisposed) return;
    CoreWebView2ControllerOptions o = env.CreateCoreWebView2ControllerOptions(); if (profile != "") o.ProfileName = profile;
    var c = await env.CreateCoreWebView2ControllerAsync(Handle, o); if (IsDisposed) { c.Close(); return; } web = c;
    c.DefaultBackgroundColor = BackColor; c.AllowExternalDrop = false; c.BoundsMode = CoreWebView2BoundsMode.UseRawPixels;
    if (!scale) { c.ShouldDetectMonitorScaleChanges = false; c.RasterizationScale = 1; }      // the decks always fill their window, whatever scale is set in Windows
    CoreWebView2Settings s = c.CoreWebView2.Settings; s.AreDefaultContextMenusEnabled = s.AreDevToolsEnabled = s.IsStatusBarEnabled = s.IsZoomControlEnabled = s.AreBrowserAcceleratorKeysEnabled = s.IsGeneralAutofillEnabled = s.IsPasswordAutosaveEnabled = s.IsPinchZoomEnabled = s.IsSwipeNavigationEnabled = s.IsReputationCheckingRequired = s.AreDefaultScriptDialogsEnabled = false;
    c.CoreWebView2.NavigationStarting += (x, a) => { if (!a.Uri.StartsWith(from, StringComparison.OrdinalIgnoreCase)) a.Cancel = true; else Ready = false; }; c.CoreWebView2.NewWindowRequested += (x, a) => { a.Handled = true; }; c.CoreWebView2.DownloadStarting += (x, a) => { a.Cancel = true; }; c.CoreWebView2.PermissionRequested += (x, a) => { a.State = CoreWebView2PermissionState.Deny; };
    c.CoreWebView2.WebMessageReceived += (x, a) => { if (!a.Source.StartsWith(from, StringComparison.OrdinalIgnoreCase)) return; var m = json.DeserializeObject(a.WebMessageAsJson) as Dictionary<string, object>; if (m == null) return; string what = Plan.Text(m, "do"); if (what == "ready") Ready = true; Heard(what, m); };
    c.CoreWebView2.ProcessFailed += (x, a) => { app.Say(Text + ": " + a.ProcessFailedKind + ", " + a.Reason); Ready = false; if (a.ProcessFailedKind == CoreWebView2ProcessFailedKind.RenderProcessExited || a.ProcessFailedKind == CoreWebView2ProcessFailedKind.RenderProcessUnresponsive) { try { c.CoreWebView2.Reload(); } catch (Exception e) { app.Say("Reload: " + e.Message); app.Lost(); } } else if (a.ProcessFailedKind == CoreWebView2ProcessFailedKind.BrowserProcessExited) app.Lost(); };
    Fit(); Opened(c.CoreWebView2);
  }
  protected virtual void Opened(CoreWebView2 c) { }
  protected virtual void Heard(string what, Dictionary<string, object> m) { }
  public void Tell(object o) { if (web != null && Ready) web.CoreWebView2.ExecuteScriptAsync("deckHost(" + json.Serialize(o) + ")"); }
  protected void Fit() { if (web != null && WindowState != FormWindowState.Minimized && ClientSize.Width > 0) web.Bounds = new Rectangle(0, 0, ClientSize.Width, ClientSize.Height); }
  protected override void OnResize(EventArgs e) { base.OnResize(e); Fit(); }
  protected override void OnVisibleChanged(EventArgs e) { base.OnVisibleChanged(e); if (web != null) web.IsVisible = Visible; }
  protected override void OnActivated(EventArgs e) { base.OnActivated(e); if (web != null && !Decks.Ghost) try { web.MoveFocus(CoreWebView2MoveFocusReason.Programmatic); } catch (ArgumentException) { } }
  protected override void WndProc(ref Message m) { if (m.Msg == 0x3 && web != null) web.NotifyParentWindowPositionChanged(); base.WndProc(ref m); }
  protected override void Dispose(bool all) { if (web != null) { var w = web; web = null; try { w.Close(); } catch (Exception) { } } base.Dispose(all); }
}

class Deck : Pane {
  public Show What; public bool Shut;      // Shut: closed by the person, comes back with "Show all decks"
  bool full; static readonly string[] NAME = { "", "Left deck", "Right deck", "Both decks" }, ASK = { "", "1", "2", "both" };
  public Deck(Decks app, Show s) : base(app, app.Profiles ? "deck" + ASK[s.Role] : "", app.Url + "/") {
    Text = NAME[s.Role]; BackColor = Color.Black; What = s; full = s.Full; Dress(); ShowInTaskbar = !Decks.Ghost;
  }
  protected override bool ShowWithoutActivation { get { return full || Decks.Ghost; } }      // decks on the extra screens never take the keyboard away from another program
  void Dress() { FormBorderStyle = full ? FormBorderStyle.None : FormBorderStyle.Sizable; }
  public async Task Start() { Put(); Show(); Put(); await Open(false); }
  protected override async void Opened(CoreWebView2 c) { await c.AddScriptToExecuteOnDocumentCreatedAsync(File.ReadAllText(Path.Combine(app.Pages, "decks", "menu.js"), Encoding.UTF8)); c.Navigate(app.Url + "/?deck=" + ASK[What.Role]); }
  protected override void OnHandleCreated(EventArgs e) { base.OnHandleCreated(e); Win.NoEdgeSwipes(Handle); }
  public bool AtPlace() { return !full || Screens.At(Handle, What.At); }
  // puts the window where it belongs. A window on the laptop is only placed when it opens, after that people move it themselves
  public void Put() {
    bool other = full != What.Full; if (other) { full = What.Full; Dress(); }
    if (full) { if (WindowState != FormWindowState.Normal) WindowState = FormWindowState.Normal; Screens.Place(Handle, What.At, true); if (!Decks.Ghost) Win.Fullscreen(Handle, true); }
    else if (web == null || other) Restore();
  }
  void Restore() { Win.Fullscreen(Handle, false); int[] w = Plan.Window(What.At, What.Role); Screens.Place(Handle, w, false); }
  public void Raise() { if (full && Visible) Win.SetWindowPos(Handle, (IntPtr)(-1), 0, 0, 0, 0, 0x13); }
  public void Toggle() { What.Full = !What.Full; full = What.Full; Dress(); if (full) Put(); else Restore(); }      // F11
  protected override void Heard(string what, Dictionary<string, object> m) { app.Do(this, what, m); }
  protected override void OnResize(EventArgs e) {
    base.OnResize(e);
    if (full && Visible && WindowState == FormWindowState.Minimized) BeginInvoke((MethodInvoker)delegate { if (Visible) Put(); });      // "Show desktop" would leave the DJ without a picture. The way out is in the menu
  }
  protected override void WndProc(ref Message m) {
    if (m.Msg == 0x2E0) { if (!full) { var r = new int[4]; Marshal.Copy(m.LParam, r, 0, 4); SetBounds(r[0], r[1], r[2] - r[0], r[3] - r[1]); } return; }      // moved to a screen with another scale. A full deck keeps its real pixels
    base.WndProc(ref m);
  }
  protected override void OnFormClosing(FormClosingEventArgs e) { if (e.CloseReason == CloseReason.WindowsShutDown) app.Quit(); else if (!app.Over) { e.Cancel = true; app.Closing(this); } base.OnFormClosing(e); }
}

// which screen shows what, "the decks are hidden", "music is still playing"
class Panel : Pane {
  public string Show_ = ""; public string On = "";      // On: the screen this window is on
  public Panel(Decks app) : base(app, "panel", "https://panel.example/") {
    Text = Decks.TITLE; BackColor = app.Back; ShowInTaskbar = !Decks.Ghost; MaximizeBox = false; TopMost = true;
    HandleCreated += delegate { int c = app.Back.R | app.Back.G << 8 | app.Back.B << 16; Win.DwmSetWindowAttribute(Handle, 35, ref c, 4); };
  }
  public void Place(int[] m, int w, int h) { float k = Win.Scale(new Point(m[0] + m[2] / 2, m[1] + m[3] / 2)); w = (int)Math.Min(w * k, m[2] * .96); h = (int)Math.Min(h * k, m[3] * .92); Screens.Place(Handle, new[] { m[0] + (m[2] - w) / 2, m[1] + (m[3] - h) / 2, w, h }, true); }
  public async Task Start() { await Open(true); }
  protected override void Opened(CoreWebView2 c) { c.SetVirtualHostNameToFolderMapping("panel.example", app.Pages, CoreWebView2HostResourceAccessKind.DenyCors); c.Navigate("https://panel.example/decks/panel.html"); }      // .example never exists on the internet
  protected override void Heard(string what, Dictionary<string, object> m) { app.Do(this, what, m); }
  protected override void OnFormClosing(FormClosingEventArgs e) { if (e.CloseReason == CloseReason.WindowsShutDown) app.Quit(); else if (!app.Over) { e.Cancel = true; app.Closing(this); } base.OnFormClosing(e); }
}

// a word on a real screen while the screens are being chosen, so everybody sees which one is which
class Sign : Form {
  public string Id, Word = "", Small = "";
  public Sign(Decks app) { FormBorderStyle = FormBorderStyle.None; ShowInTaskbar = false; StartPosition = FormStartPosition.Manual; BackColor = Color.FromArgb(11, 11, 11); ForeColor = Color.FromArgb(236, 236, 236); DoubleBuffered = true; AutoScaleMode = AutoScaleMode.None; }
  protected override bool ShowWithoutActivation { get { return true; } }
  protected override CreateParams CreateParams { get { CreateParams p = base.CreateParams; p.ExStyle |= 0x80 | 0x08000000; if (Decks.Ghost) p.ExStyle |= 0x80000 | 0x20; return p; } }      // not in Alt+Tab, never takes the keyboard
  protected override void OnHandleCreated(EventArgs e) { base.OnHandleCreated(e); if (Decks.Ghost) Win.SetLayeredWindowAttributes(Handle, 0, 1, 2); }
  protected override void OnPaint(PaintEventArgs e) {
    Rectangle r = ClientRectangle; e.Graphics.TextRenderingHint = System.Drawing.Text.TextRenderingHint.AntiAlias;
    using (var f = new Font("Segoe UI Semibold", Math.Max(12, Math.Min(r.Height * .24f, r.Width * .12f)), FontStyle.Regular, GraphicsUnit.Pixel)) using (var g = new Font("Segoe UI", Math.Max(10, r.Height * .06f), FontStyle.Regular, GraphicsUnit.Pixel)) using (var b = new SolidBrush(ForeColor)) using (var s = new StringFormat(StringFormatFlags.NoWrap)) {
      s.Alignment = s.LineAlignment = StringAlignment.Center; e.Graphics.DrawString(Word, f, b, r, s); r.Y = (int)(r.Height * .3f); e.Graphics.DrawString(Small, g, b, r, s); }
  }
}

// a window nobody sees, it only receives what Windows tells every program
class Ear : Form {
  readonly Action<int, IntPtr> heard; public Ear(Action<int, IntPtr> f) { heard = f; Text = "Upgrade Your Deck messages"; ShowInTaskbar = false; CreateHandle(); }
  protected override void SetVisibleCore(bool v) { base.SetVisibleCore(false); }
  protected override void WndProc(ref Message m) { heard(m.Msg, m.WParam); base.WndProc(ref m); }
}

class Decks : ApplicationContext {
  public const string TITLE = "Upgrade Your Deck"; public readonly string Url, Pages; public static readonly bool Ghost = Environment.GetEnvironmentVariable("UYD_GHOST") == "1"; public readonly bool Profiles; public readonly Icon Icon; public readonly Color Back;
  readonly string dir, data, fake, log; readonly int port; readonly uint knock; readonly Choices choices; readonly Ear ear; readonly SynchronizationContext ui; readonly System.Windows.Forms.Timer settle = new System.Windows.Forms.Timer(), pulse = new System.Windows.Forms.Timer(); readonly Win.Hook hook; readonly IntPtr hooked;
  readonly List<Deck> decks = new List<Deck>(); readonly List<Sign> signs = new List<Sign>(); Panel panel; Task<CoreWebView2Environment> env; List<Spot> spots = new List<Spot>(); List<Dictionary<string, object>> last = new List<Dictionary<string, object>>(); Dictionary<string, int> picked;
  bool hidden, choosing, quitting, hinted, later, asking, busy, again; string seen = "", note = "", gone = ""; int again_, playing; bool quiet = true; DateTime turned = DateTime.MinValue;

  public Decks(string dir, int port, string data) {
    this.dir = dir; this.port = port; this.data = data; Url = "http://127.0.0.1:" + port; Pages = Path.Combine(dir, "app"); log = Path.Combine(data, "decks.log"); Profiles = Env("UYD_PROFILES") != "shared"; fake = Env("UYD_SCREENS"); Directory.CreateDirectory(data);
    Icon = Icon.ExtractAssociatedIcon(Application.ExecutablePath); Back = Color.FromArgb(0xDC, 0xDC, 0xDC); var b = System.Text.RegularExpressions.Regex.Match(File.ReadAllText(Path.Combine(Pages, "ui", "look.css")), @"--back:\s*#([0-9a-fA-F]{6})"); if (b.Success) Back = Color.FromArgb(255, Color.FromArgb(Convert.ToInt32(b.Groups[1].Value, 16)));
    choices = new Choices(data); knock = Win.RegisterWindowMessage("UpgradeYourDeckShow" + port); ear = new Ear(Heard); if (SynchronizationContext.Current == null) SynchronizationContext.SetSynchronizationContext(new WindowsFormsSynchronizationContext()); ui = SynchronizationContext.Current;
    settle.Tick += delegate { settle.Stop(); Arrange(); if (--again_ > 0) { settle.Interval = 2500; settle.Start(); } }; pulse.Interval = 2000; pulse.Tick += delegate { Pulse(); }; pulse.Start();
    hook = delegate { foreach (Deck d in decks) d.Raise(); if (panel != null && panel.Visible) Win.SetWindowPos(panel.Handle, (IntPtr)(-1), 0, 0, 0, 0, 0x13); }; hooked = Win.SetWinEventHook(3, 3, IntPtr.Zero, hook, 0, 0, 0);      // another program came to the front: stay above it
    string v = ""; try { v = CoreWebView2Environment.GetAvailableBrowserVersionString(); } catch (WebView2RuntimeNotFoundException) { } Say("Deck windows started, WebView2 " + (v == "" ? "missing" : v) + ", " + Environment.OSVersion.VersionString);
    Application.ThreadException += delegate(object o, ThreadExceptionEventArgs x) { Say("Error: " + x.Exception); };      // the music goes on, so no error window over the decks. It is in the log
    ui.Post(delegate { Arrange(); }, null);
  }
  public bool Over { get { return quitting; } }
  static string Env(string n) { return Environment.GetEnvironmentVariable(n) ?? ""; }
  public void Say(string s) { try { File.AppendAllText(log, DateTime.Now.ToString("yyyy-MM-dd HH:mm:ss.fff", CultureInfo.InvariantCulture) + "  " + s + "\r\n"); } catch (IOException) { } catch (UnauthorizedAccessException) { } }

  // ---- WebView2 ----
  // One browser for all windows. It may only reach the player on this computer, everything else is not found: WebView2 likes to call Microsoft by itself.
  // Windows that are covered must not be slowed down, and every deck has a profile of its own, because each one keeps a connection open and a browser allows six per profile.
  public Task<CoreWebView2Environment> Web() {
    if (env != null) return env; string x = Env("UYD_DEBUG_PORT");
    var o = new CoreWebView2EnvironmentOptions("--host-resolver-rules=\"MAP * ~NOTFOUND, EXCLUDE 127.0.0.1\" --disable-background-networking --disable-component-update --disable-features=CalculateNativeWinOcclusion --disable-backgrounding-occluded-windows --disable-renderer-backgrounding --disable-background-timer-throttling" + (x == "" ? "" : " --remote-debugging-port=" + x)); o.IsCustomCrashReportingEnabled = true;
    return env = CoreWebView2Environment.CreateAsync(null, Path.Combine(data, "window"), o);
  }
  // the browser part has ended: open the windows again. If that happens over and over, say so instead of trying forever
  DateTime failed = DateTime.MinValue; int fails;
  public void Lost() {
    if (quitting || env == null) return; env = null; fails = (DateTime.Now - failed).TotalSeconds < 60 ? fails + 1 : 1; failed = DateTime.Now; foreach (Deck d in decks) d.Dispose(); decks.Clear(); if (panel != null) { panel.Dispose(); panel = null; }
    if (fails > 3) { Missing(new Exception("The browser part of Windows (WebView2) keeps closing.")); return; } bool c = choosing; choosing = false; settle.Stop(); settle.Interval = 500; again_ = 1; if (c) Choose(null); else settle.Start();
  }
  void Missing(Exception x) {
    if (quitting) return; Say("WebView2: " + x.Message); bool none = x is WebView2RuntimeNotFoundException;
    using (var f = new Missing(none ? "One part of Windows is missing" : "The deck windows cannot open", none ? "The decks need WebView2, a free part of Windows from Microsoft. Most computers already have it, this one does not.\n\nInstall it once (about 2 MB, then it loads the rest), then start again. Until then the decks also work in your browser." : x.Message + "\n\nThe decks also work in your browser.", Icon)) {
      DialogResult r = Ghost ? DialogResult.Cancel : f.ShowDialog(); if (r == DialogResult.Yes) Go("https://go.microsoft.com/fwlink/p/?LinkId=2124703"); else if (r == DialogResult.No) { Go(Url + "/?deck=both"); quitting = true; Say("Decks opened in the browser"); ExitThread(); return; } }
    Quit();
  }
  void Go(string what) { try { Process.Start(what); } catch (Exception e) { Say(what + ": " + e.Message); } }

  // ---- what Windows says ----
  void Heard(int m, IntPtr w) {
    if (ui == null || quitting) return;
    if (m == 0x7E) { Unplugged(); Soon("The screens have changed"); }
    else if (m == 0x218 && (w == (IntPtr)0x12 || w == (IntPtr)0x7)) Soon("Awake again");
    else if (m == 0x1A && w == (IntPtr)0x2F) Soon("");      // the working area changed, for example the taskbar
    else if (m == (int)knock) ui.Post(delegate { Say("Started once more: show the decks"); ShowAll(); }, null);
  }
  // Windows is still arranging when it tells the first time, and sometimes moves windows once more later. So look now and twice again
  void Soon(string why) { if (why != "") { Say(why); turned = DateTime.Now; } settle.Stop(); settle.Interval = 700; again_ = 3; settle.Start(); }
  // at once: a deck whose screen is gone must not jump onto the laptop
  void Unplugged() { if (fake != "") return; List<string> ids = Screens.Ids(); foreach (Deck d in decks) if (d.What.Full && !ids.Contains(d.What.Id)) d.Hide(); }

  void LookAtScreens() {
    List<int[]> at; List<string> ids; string own;
    if (fake == "") { at = Screens.All(); ids = Screens.Ids(); own = Screens.BuiltIn(); if (at.Count != ids.Count) return; }
    else { at = new List<int[]>(); ids = new List<string>(); own = ""; foreach (string l in File.ReadAllLines(fake)) { string[] p = l.Split('|'); if (p.Length < 2) continue; ids.Add(p[0]); at.Add(Array.ConvertAll(p[1].Split(','), int.Parse)); if (p.Length > 2 && p[2] == "mine") own = p[0]; } }
    if (at.Count == 0) return; spots = Plan.Spots(at, ids, own); choices.Look(ids, spots.FindAll(delegate(Spot x) { return !x.Mine; }).Count);
    var t = new StringBuilder(); foreach (Spot s in spots) t.Append("\r\n    " + (s.Mine ? "main  " : "extra ") + string.Join(",", s.At) + "  turn " + (fake == "" ? Screens.Turn(s.Id) : 0) + "  scale " + (int)Math.Round(100 * Win.Scale(new Point(s.At[0] + s.At[2] / 2, s.At[1] + s.At[3] / 2))) + " %  " + s.Id);
    if (t.ToString() != seen) { seen = t.ToString(); later = false; Say("Screens:" + seen); }
  }
  // Windows keeps the rotation separately for every combination of screens. For ten seconds after a change it was Windows and is put right, later it was a person and is remembered
  void Turns() {
    if (fake != "" || choices.Kind == "") return; bool save = false;
    foreach (var s in choices.Now) { object v; int t; if (!s.TryGetValue("turn", out v) || !int.TryParse(Convert.ToString(v), out t) || t < 0) continue; int now = Screens.Turn(Plan.Text(s, "id")); if (now < 0 || now == t) continue; if ((DateTime.Now - turned).TotalSeconds < 10) { Say("Turned back to " + t * 90 + " degrees"); Screens.SetTurn(Plan.Text(s, "id"), t); } else { s["turn"] = now; save = true; } }
    if (save) choices.Save(choices.Now);
  }

  // ---- the windows ----
  async void Arrange() {
    if (quitting) return; if (busy) { again = true; return; } busy = true;
    try {
      LookAtScreens(); Turns(); if (choosing && gone != "" && choices.Kind != "") { choosing = false; Signs(null); if (panel != null) panel.Hide(); Say("The deck screens are back"); }      // the small window only came because they were gone
      if (choosing) { ShowPanel("choose"); return; }
      Plan p = Plan.For(spots, choices.Kind != "" ? choices.Now : new List<Dictionary<string, object>>(), last); if (choices.Kind != "") { try { choices.Use(); } catch (IOException) { } catch (UnauthorizedAccessException) { } last = choices.Now; }
      if (p.Decks.Count == 0) { gone = p.Lost; foreach (Deck d in decks) d.Hide(); Choose(null); return; }
      gone = ""; note = later ? "" : p.Lost == "both" ? "" : p.Lost != "" ? p.Lost : p.New ? "new" : ""; if (hidden) { ShowPanel("hidden"); return; }
      foreach (Deck d in decks.ToArray()) { Show s = p.Decks.Find(delegate(Show x) { return x.Role == d.What.Role; }); if (s != null) continue; if (p.Lost != "" && d.What.Role != 3) d.Hide(); else { decks.Remove(d); d.Dispose(); } }      // a lost one only hides, so it is back at once
      foreach (Show s in p.Decks) {
        Deck d = decks.Find(delegate(Deck x) { return x.What.Role == s.Role; });
        if (d == null) { d = new Deck(this, s); decks.Add(d); await d.Start(); if (d.IsDisposed || quitting) return; Say(d.Text + (s.Full ? " fills " : " is a window on ") + string.Join(",", s.At)); }
        else { bool moved = d.What.Id != s.Id || !d.AtPlace(); if (d.What.Id == s.Id && !s.Full) s.Full = d.What.Full; d.What = s; if (d.Shut) continue; if (!d.Visible) { d.Put(); d.Show(); moved = true; } d.Put(); if (moved) Say(d.Text + " is back at " + string.Join(",", s.At)); }
      }
      TellAll();
    } catch (Exception x) { if (x is WebView2RuntimeNotFoundException || x is COMException || x is InvalidOperationException) Missing(x); else throw; }
    finally { busy = false; if (again) { again = false; Soon(""); } }
  }
  void TellAll() {
    bool closed = decks.Exists(delegate(Deck x) { return x.Shut; }), pair = decks.FindAll(delegate(Deck x) { return x.What.Role < 3 && x.Visible; }).Count == 2;
    foreach (Deck d in decks) d.Tell(new Dictionary<string, object> { { "pair", pair }, { "full", d.What.Full }, { "closed", closed }, { "playing", playing }, { "note", note }, { "quiet", quiet } });
  }
  Deck Any() { return decks.Find(delegate(Deck x) { return x.Visible; }); }
  void ShowAll() { hidden = choosing = false; Signs(null); foreach (Deck d in decks) d.Shut = false; if (panel != null) panel.Hide(); Arrange(); }
  void HideAll(string on) { hidden = true; foreach (Deck d in decks) { Win.Fullscreen(d.Handle, false); d.Hide(); } Say("Decks hidden"); ShowPanel("hidden", on); }

  async void ShowPanel(string what, string on = null) {
    if (panel == null) { panel = new Panel(this); try { await panel.Start(); } catch (Exception x) { Missing(x); return; } if (panel == null || quitting) return; }
    if (!panel.Ready) { panel.Show_ = what; if (on != null) panel.On = on; return; }      // the page asks for it when it is loaded
    if (on != null) panel.On = on; panel.Show_ = what; Spot at = spots.Find(delegate(Spot x) { return x.Mine; }) ?? Plan.Find(spots, panel.On) ?? spots[0]; if (what == "ask" || what == "hidden") at = Plan.Find(spots, panel.On) ?? at; panel.On = at.Id;
    var m = new Dictionary<string, object> { { "show", what }, { "playing", playing }, { "gone", gone != "" }, { "cancel", last.Count > 0 && gone == "" } };
    if (what == "choose") {
      if (picked == null) { picked = new Dictionary<string, int>(); foreach (var s in choices.Kind != "" ? choices.Now : last) if (Plan.Find(spots, Plan.Text(s, "id")) != null) picked[Plan.Text(s, "id")] = Plan.Role(s); if (picked.Count == 0 || choices.Kind == "") picked = Plan.Guess(spots); }
      var l = new List<object>(); int n = 0; foreach (Spot s in spots) { n++; int r; picked.TryGetValue(s.Id, out r); l.Add(new Dictionary<string, object> { { "id", s.Id }, { "no", n }, { "w", s.At[2] }, { "h", s.At[3] }, { "mine", s.Mine }, { "here", s == at && spots.Count > 1 }, { "role", r } }); } m["screens"] = l; Signs(at.Id);
    }
    bool big = what == "choose"; if (!panel.Visible || !big) panel.Place(at.At, big ? Math.Max(720, 120 + 270 * Math.Min(spots.Count, 4)) : 560, big ? 560 : 300); if (!panel.Visible) panel.Show(); panel.Place(at.At, big ? Math.Max(720, 120 + 270 * Math.Min(spots.Count, 4)) : 560, big ? 560 : 300); panel.Tell(m); if (!Ghost) panel.Activate();
  }
  void Choose(string on) { if (!choosing) { choosing = true; picked = null; Say("Choosing the screens"); } foreach (Deck d in decks) if (d.What.Full) d.Hide(); ShowPanel("choose", on); }
  // the choice on every real screen, except where the panel is
  void Signs(string without) {
    foreach (Sign s in signs.ToArray()) if (without == null || s.Id == without || Plan.Find(spots, s.Id) == null) { signs.Remove(s); s.Dispose(); } if (without == null) return;
    int n = 0; foreach (Spot x in spots) {
      n++; if (x.Mine || x.Id == without) continue; string id = x.Id; Sign s = signs.Find(delegate(Sign y) { return y.Id == id; }); if (s == null) { s = new Sign(this) { Id = id }; signs.Add(s); s.Show(); }
      int r; picked.TryGetValue(id, out r); s.Word = new[] { "Nothing", "Left deck", "Right deck", "Both sides" }[r]; s.Small = "Screen " + n; s.Invalidate(); if (!Screens.At(s.Handle, x.At)) Screens.Place(s.Handle, x.At, true); }
  }
  static Dictionary<string, int> Roles(Dictionary<string, object> m) { var o = new Dictionary<string, int>(); foreach (string l in Plan.Text(m, "roles").Split('\n')) { int i = l.LastIndexOf('|'), r; if (i > 0 && int.TryParse(l.Substring(i + 1), out r) && r > 0 && r < 4) o[l.Substring(0, i)] = r; } return o; }
  void Save(Dictionary<string, int> roles) {
    var l = new List<Dictionary<string, object>>(); foreach (var r in roles) { Spot s = Plan.Find(spots, r.Key); if (s != null) l.Add(new Dictionary<string, object> { { "role", r.Value }, { "at", string.Join(",", s.At) }, { "id", s.Id }, { "main", s.Mine }, { "turn", fake == "" ? Screens.Turn(s.Id) : 0 } }); }
    if (l.Count == 0) return; try { choices.Save(l); } catch (IOException e) { Say(e.Message); } catch (UnauthorizedAccessException e) { Say(e.Message); }
    last = l; note = gone = ""; Say("Chosen: " + string.Join(", ", new List<string>(roles.Values.Count == 0 ? new string[0] : new List<Dictionary<string, object>>(l).ConvertAll(delegate(Dictionary<string, object> x) { return Plan.Role(x) + " on " + x["at"]; }).ToArray()).ToArray())); ShowAll();
  }

  // ---- what people click ----
  public void Do(Pane from, string what, Dictionary<string, object> m) {
    if (quitting) return; var d = from as Deck; object v; if (what != "ready" && what != "menu" && what != "preview") Say(from.Text + ": " + what);
    switch (what) {
      case "ready": if (d == null) ShowPanel(panel.Show_); else { TellAll(); if (!hinted && d.What.Full) { hinted = true; d.Tell(new { hint = true }); } } break;
      case "menu": if (d != null && m.TryGetValue("open", out v) && !true.Equals(v)) asking = false; break;
      case "screens": hidden = false; Choose(d == null ? null : d.What.Id); break;
      case "preview": picked = Roles(m); Signs(panel.On); break;
      case "turn": { string id = Plan.Text(m, "id"); int t = fake == "" ? Screens.Turn(id) : -1; if (t >= 0) { Screens.SetTurn(id, (t + 2) % 4); turned = DateTime.MinValue; } break; }
      case "use": Save(Roles(m)); break;
      case "cancel": if (last.Count > 0 && gone == "") ShowAll(); else AskQuit(from); break;
      case "swap": { var r = new Dictionary<string, int>(); foreach (Deck x in decks) r[x.What.Id] = x.What.Role == 1 ? 2 : x.What.Role == 2 ? 1 : 3; Save(r); break; }
      case "both": if (d != null) Save(new Dictionary<string, int> { { d.What.Id, 3 } }); break;
      case "later": later = true; note = ""; TellAll(); break;
      case "hide": HideAll(d == null ? null : d.What.Id); break;
      case "show": ShowAll(); break;
      case "full": if (d != null && Plan.Find(spots, d.What.Id) != null && Plan.Find(spots, d.What.Id).Mine) d.Toggle(); break;
      case "quiet": Go("ms-settings:notifications"); break;
      case "quit": AskQuit(from); break;
      case "stop": Quit(); break;
      case "stay": asking = false; if (panel != null && from == panel) { if (Any() == null) ShowPanel("hidden"); else panel.Hide(); } break;
    }
  }
  // the X of a window. The program never goes on without a window: the last one ends it
  public void Closing(Pane from) {
    if (quitting) return; var d = from as Deck; Say(from.Text + " closed");
    if (d == null) { if (panel.Show_ == "ask") { Do(panel, "stay", null); return; } if (choosing && last.Count > 0 && gone == "") { ShowAll(); return; } AskQuit(from); return; }
    if (decks.FindAll(delegate(Deck x) { return x.Visible; }).Count > 1) { d.Shut = true; d.Hide(); TellAll(); } else AskQuit(from);
  }
  void AskQuit(Pane from) {
    playing = Playing(700); if (playing <= 0) { Quit(); return; } var d = from as Deck; if (asking && d != null) return; asking = true; Say("Music is playing, asking first");
    if (d != null && d.Ready) { d.Tell(new { ask = true }); if (!Ghost) { d.Activate(); Win.SetForegroundWindow(d.Handle); } } else ShowPanel("ask", d == null ? null : d.What.Id);
  }
  public void Quit() {
    if (quitting) return; quitting = true; settle.Stop(); pulse.Stop(); Win.UnhookWinEvent(hooked); Win.SetThreadExecutionState(0x80000000); Say("Quit, the player too");
    try { Post(Url, "/quit", "{}"); } catch (WebException) { } foreach (Sign s in signs) s.Dispose(); foreach (Deck d in decks) d.Dispose(); if (panel != null) panel.Dispose(); ear.Dispose(); ExitThread();
  }

  // ---- the player, every two seconds ----
  public static string Get(string url, string path, int ms) { var q = (HttpWebRequest)WebRequest.Create(url + path); q.Timeout = ms; q.Proxy = null; q.KeepAlive = false; using (var a = q.GetResponse()) using (var r = new StreamReader(a.GetResponseStream(), Encoding.UTF8)) return r.ReadToEnd(); }
  public static void Post(string url, string path, string body) { var q = (HttpWebRequest)WebRequest.Create(url + path); q.Method = "POST"; q.ContentType = "application/json"; q.Timeout = 1500; q.Proxy = null; q.KeepAlive = false; byte[] b = Encoding.UTF8.GetBytes(body); using (var s = q.GetRequestStream()) s.Write(b, 0, b.Length); q.GetResponse().Close(); }
  int Playing(int ms) { try { var s = new JavaScriptSerializer().DeserializeObject(Get(Url, "/status", ms)) as Dictionary<string, object>; object v; return s != null && s.TryGetValue("playing", out v) ? Convert.ToInt32(v) : 0; } catch (WebException) { return -1; } catch (IOException) { return -1; } catch (ArgumentException) { return -1; } }
  bool awake;
  void Pulse() {
    ThreadPool.QueueUserWorkItem(delegate {
      int n = Playing(1500); bool q = Win.Quiet(); ui.Post(delegate {
        if (quitting) return; bool on = n > 0; if (on != awake) { awake = on; Win.SetThreadExecutionState(on ? 0x80000003 : 0x80000000); Say(on ? "Music is playing, the computer stays awake" : "No music, the computer may sleep"); }      // as long as a track runs: no sleep, no dark screens
        bool news = Math.Max(0, n) != playing || q != quiet; playing = Math.Max(0, n); quiet = q; if (news) TellAll();
        if (!busy && !hidden && !choosing) foreach (Deck d in decks) if (d.Visible && !d.AtPlace()) { Say(d.Text + " was moved away"); Soon(""); break; }      // Windows sometimes moves windows without a word
      }, null); });
  }
}

// plain Windows window, because the browser part is what is missing
class Missing : Form {
  public Missing(string head, string text, Icon icon) {
    float k; using (Graphics g = CreateGraphics()) k = g.DpiX / 96f; Text = Decks.TITLE; Icon = icon; AutoScaleMode = AutoScaleMode.None; FormBorderStyle = FormBorderStyle.FixedDialog; MaximizeBox = MinimizeBox = false; StartPosition = FormStartPosition.CenterScreen; TopMost = true; BackColor = Color.FromArgb(0xDC, 0xDC, 0xDC); ForeColor = Color.FromArgb(11, 11, 11); ClientSize = new Size((int)(640 * k), (int)(330 * k));
    Controls.Add(new Label { Text = head, Font = new Font("Segoe UI Semibold", 22 * k, FontStyle.Regular, GraphicsUnit.Pixel), Bounds = new Rectangle((int)(32 * k), (int)(26 * k), (int)(580 * k), (int)(40 * k)) }); Controls.Add(new Label { Text = text, Font = new Font("Segoe UI", 16 * k, FontStyle.Regular, GraphicsUnit.Pixel), Bounds = new Rectangle((int)(33 * k), (int)(76 * k), (int)(574 * k), (int)(160 * k)) });
    Add("Get it from Microsoft", DialogResult.Yes, 32, 190, k, true); Add("Open in the browser", DialogResult.No, 234, 190, k, false); Add("Quit", DialogResult.Cancel, 488, 120, k, false);
  }
  void Add(string t, DialogResult r, int x, int w, float k, bool main) { var b = new Button { Text = t, DialogResult = r, FlatStyle = FlatStyle.Flat, Font = new Font("Segoe UI Semibold", 15 * k, FontStyle.Regular, GraphicsUnit.Pixel), BackColor = main ? ForeColor : Color.White, ForeColor = main ? Color.White : ForeColor, Bounds = new Rectangle((int)(x * k), (int)(256 * k), (int)(w * k), (int)(46 * k)) }; b.FlatAppearance.BorderSize = 0; Controls.Add(b); if (main) AcceptButton = b; if (r == DialogResult.Cancel) CancelButton = b; }
}

static class Program {
  static bool Answers(string url) { try { Decks.Get(url, "/status", 800); return true; } catch (WebException) { return false; } catch (IOException) { return false; } }
  static string Version(string url) { try { var m = System.Text.RegularExpressions.Regex.Match(Decks.Get(url, "/status", 800), "\"version\":\"([^\"]*)\""); return m.Success ? m.Groups[1].Value : ""; } catch (WebException) { return null; } catch (IOException) { return null; } }
  static void Ask(string t) { MessageBox.Show(t, Decks.TITLE, MessageBoxButtons.OK, MessageBoxIcon.Information); }
  [STAThread] static int Main(string[] args) {
    string dir = AppDomain.CurrentDomain.BaseDirectory.TrimEnd('\\'), data = File.Exists(Path.Combine(dir, "installed.txt")) ? Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "Upgrade Your Deck") : Path.Combine(dir, "data"), exe = Path.Combine(dir, "player.exe"), stick = Path.Combine(dir, "demo-stick"); int port = 8790; bool demo = false, only = false;
    for (int i = 0; i < args.Length; i++) { if (args[i] == "--demo") demo = true; else if (args[i] == "--attach") only = true; else if (args[i] == "--port" && i + 1 < args.Length) port = int.Parse(args[++i]); else if (args[i] == "--data" && i + 1 < args.Length) data = Path.GetFullPath(args[++i]); }
    Application.SetUnhandledExceptionMode(UnhandledExceptionMode.CatchException); Application.EnableVisualStyles(); Application.SetCompatibleTextRenderingDefault(false); string url = "http://127.0.0.1:" + port;
    bool first; using (var one = new Mutex(true, @"Local\UpgradeYourDeckScreens" + port, out first)) {
      if (!first) { Win.PostMessage((IntPtr)0xFFFF, Win.RegisterWindowMessage("UpgradeYourDeckShow" + port), IntPtr.Zero, IntPtr.Zero); return 0; }      // already running: show the decks again
      string runs = Version(url), mine = File.ReadAllText(Path.Combine(dir, "VERSION")).Trim();      // null: no player there
      if (runs != null && runs != mine && !only) {
        if (MessageBox.Show("Another player is still running (" + (runs == "" ? "an older version" : "version " + runs) + "). Quit it and start this one?\n\nIf it is playing music right now, the music stops.", Decks.TITLE, MessageBoxButtons.YesNo, MessageBoxIcon.Question) != DialogResult.Yes) return 1;
        try { Decks.Post(url, "/quit", "{}"); } catch (WebException) { } for (int t = 0; t < 20 && Answers(url); t++) Thread.Sleep(250); runs = Version(url); if (runs != null) { Ask("The other player did not stop. Please end player.exe in the Task Manager."); return 1; } }
      if (runs == null) {
        if (only) return 1;
        if (!demo) foreach (Check c in Checks.Run(dir, data, exe, "", false, false)) {
          if (c.State != "stop") continue; if (c.Id != "controller" && c.Id != "driver") { Ask(c.Text + "\n\n" + c.Fix); return 1; }
          if (Directory.Exists(stick) && MessageBox.Show(c.Text + "\n\n" + c.Fix + "\n\nWant to look at the decks without a controller? Two demo tracks run, without sound.", Decks.TITLE, MessageBoxButtons.YesNo, MessageBoxIcon.Question) == DialogResult.Yes) { demo = true; break; } return 1; }
        if (!Play(exe, dir, data, port, demo ? stick : "")) { Ask("The player did not start. Windows or your virus scanner may have blocked it.\n\nThe log is in " + data); return 1; }
        if (demo) new Thread(delegate() { Demo(url); }) { IsBackground = true }.Start();
      }
      var app = new Decks(dir, port, data); Application.Run(app); GC.KeepAlive(one); return 0;
    }
  }
  static bool Play(string exe, string dir, string data, int port, string stick) {
    try { Directory.CreateDirectory(data); var i = new ProcessStartInfo(exe, "--port " + port + " --data \"" + data + "\" --web \"" + Path.Combine(dir, "web") + "\"" + (stick == "" ? "" : " --no-ddj --stick-read-only --stick \"" + stick + "\"")); i.UseShellExecute = false; i.CreateNoWindow = true; i.WorkingDirectory = dir; using (Process p = Process.Start(i)) for (int t = 0; t < 40 && !p.HasExited; t++) { if (Answers("http://127.0.0.1:" + port)) return true; Thread.Sleep(250); } } catch (System.ComponentModel.Win32Exception) { } return false;
  }
  // what a person would do at the controller: faders up, open the list, load two tracks, press play twice
  static void Demo(string url) {
    try {
      Action<string, int> midi = delegate(string m, int ms) { Decks.Post(url, "/sim", "{\"midi\":\"" + m + "\"}"); Thread.Sleep(ms); }; Thread.Sleep(1500);
      for (int c = 0; c < 2; c++) { var b = new StringBuilder(); foreach (int n in new[] { 0, 4, 7, 11, 15 }) b.AppendFormat("b{0}{1:x2}40b{0}{2:x2}00", c, n, n + 32); b.AppendFormat("b{0}137fb{0}337f", c); midi(b.ToString(), 50); }
      midi("b64001", 900); midi("96467f", 1500); midi("96467f", 2500); midi("b64001", 900); midi("b64001", 300); midi("96477f", 2500); midi("900b7f", 800); midi("910b7f", 100);
    } catch (WebException) { }
  }
}
