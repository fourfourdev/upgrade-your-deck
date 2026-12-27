# Which screen shows what. Used by start.ps1. The choice is kept in data\screens.json.
# Roles: 0 = not used, 1 = left decks (1/3), 2 = right decks (2/4), 3 = both sides
if (-not ('SetupForm' -as [type])) { Add-Type -ReferencedAssemblies System.Windows.Forms, System.Drawing @"
using System; using System.Collections.Generic; using System.Drawing; using System.Drawing.Drawing2D; using System.Drawing.Text; using System.Runtime.InteropServices; using System.Windows.Forms;
public class SetupForm : Form {
  [DllImport("user32.dll")] static extern IntPtr SetThreadDpiAwarenessContext(IntPtr v);
  [DllImport("user32.dll")] static extern IntPtr MonitorFromPoint(Point p, uint f);
  [DllImport("shcore.dll")] static extern int GetDpiForMonitor(IntPtr m, int t, out uint x, out uint y);
  static readonly string[] NAME = { "Not used", "Left decks", "Right decks", "Both sides" }, DECKS = { "", "1 and 3", "2 and 4", "1 to 4" };
  static readonly Color BG = Color.FromArgb(11, 13, 18), CARD = Color.FromArgb(30, 34, 44), TEXT = Color.FromArgb(244, 246, 251), DIM = Color.FromArgb(160, 168, 184), DARK = Color.FromArgb(11, 13, 18);
  static readonly Color[] COL = { CARD, Color.FromArgb(77, 163, 255), Color.FromArgb(255, 177, 61), Color.FromArgb(61, 220, 151) };
  readonly List<int[]> m; public readonly int[] Role; public bool Ok;
  readonly List<Sign> signs = new List<Sign>(); Rectangle[] box; Rectangle go, stop, swap; float k = 1; int hot = -1;
  public SetupForm(List<int[]> monitors, int[] role, float scale) {
    m = monitors; Role = role; k = scale; Text = "DDJ-1000 player: screens"; FormBorderStyle = FormBorderStyle.FixedSingle; MaximizeBox = MinimizeBox = false; AutoScaleMode = AutoScaleMode.None;
    BackColor = BG; DoubleBuffered = true; KeyPreview = true; StartPosition = FormStartPosition.Manual; ClientSize = new Size((int)(860 * k), (int)(540 * k)); TopMost = true; Lay();
  }
  static bool Home(int[] r) { return r[0] == 0 && r[1] == 0; }
  // a click gives the next role; if another screen has that role, the two trade places
  public static void Next(int[] role, int i) { int old = role[i], n = (old + 1) % 4; if (n > 0) for (int j = 0; j < role.Length; j++) if (j != i && role[j] == n) role[j] = old; role[i] = n; }
  public static void Swap(int[] role) { for (int i = 0; i < role.Length; i++) role[i] = role[i] == 1 ? 2 : role[i] == 2 ? 1 : role[i]; }
  bool Pair() { return Array.IndexOf(Role, 1) >= 0 && Array.IndexOf(Role, 2) >= 0; }
  public static bool Any(int[] role) { foreach (int r in role) if (r > 0) return true; return false; }
  void Lay() {
    int l = int.MaxValue, t = int.MaxValue, r = int.MinValue, b = int.MinValue;
    foreach (int[] x in m) { l = Math.Min(l, x[0]); t = Math.Min(t, x[1]); r = Math.Max(r, x[0] + x[2]); b = Math.Max(b, x[1] + x[3]); }
    RectangleF a = new RectangleF(40 * k, 120 * k, 780 * k, 270 * k); float f = Math.Min(a.Width / (r - l), a.Height / (b - t)), ox = a.X + (a.Width - (r - l) * f) / 2, oy = a.Y + (a.Height - (b - t) * f) / 2;
    box = new Rectangle[m.Count]; for (int i = 0; i < m.Count; i++) box[i] = Rectangle.Round(new RectangleF(ox + (m[i][0] - l) * f + 3 * k, oy + (m[i][1] - t) * f + 3 * k, m[i][2] * f - 6 * k, m[i][3] * f - 6 * k));
    go = new Rectangle((int)(640 * k), (int)(468 * k), (int)(180 * k), (int)(48 * k)); swap = new Rectangle((int)(40 * k), (int)(468 * k), (int)(230 * k), (int)(48 * k)); stop = new Rectangle((int)(500 * k), (int)(468 * k), (int)(124 * k), (int)(48 * k));
  }
  static GraphicsPath Round(Rectangle r, float d) { GraphicsPath p = new GraphicsPath(); p.AddArc(r.X, r.Y, d, d, 180, 90); p.AddArc(r.Right - d, r.Y, d, d, 270, 90); p.AddArc(r.Right - d, r.Bottom - d, d, d, 0, 90); p.AddArc(r.X, r.Bottom - d, d, d, 90, 90); p.CloseFigure(); return p; }
  static void Fill(Graphics g, Rectangle r, float d, Color c) { using (GraphicsPath p = Round(r, d)) using (SolidBrush b = new SolidBrush(c)) g.FillPath(b, p); }
  static void Write(Graphics g, string s, float px, FontStyle st, Color c, RectangleF r, StringAlignment h) {
    using (StringFormat f = new StringFormat(StringFormatFlags.NoWrap)) { f.Alignment = h; f.LineAlignment = StringAlignment.Center;
      for (; ; px *= 0.94f) using (Font o = new Font("Segoe UI", px, st, GraphicsUnit.Pixel)) { if (px > 7 && g.MeasureString(s, o, 100000, f).Width > r.Width) continue; using (SolidBrush b = new SolidBrush(c)) g.DrawString(s, o, b, r, f); break; } } }
  static RectangleF Part(Rectangle r, float y, float h) { return new RectangleF(r.X + r.Width * 0.04f, r.Y + r.Height * y, r.Width * 0.92f, r.Height * h); }
  static void Card(Graphics g, Rectangle r, int no, int role, string foot, float d, float max) {
    Color ink = role > 0 ? DARK : DIM; Fill(g, r, d, COL[role]); float u = Math.Min(r.Height, r.Width * 0.62f), q = Math.Min(max, u * 0.2f);
    Write(g, no.ToString(), Math.Min(max * 0.8f, u * 0.16f), FontStyle.Bold, ink, Part(r, 0.04f, 0.18f), StringAlignment.Near);
    Write(g, NAME[role], q, FontStyle.Bold, ink, Part(r, 0.24f, 0.28f), StringAlignment.Center);
    if (role > 0) Write(g, "Deck " + DECKS[role], q * 0.68f, FontStyle.Regular, ink, Part(r, 0.5f, 0.2f), StringAlignment.Center);
    if (q * 0.52f > 8) Write(g, foot, q * 0.52f, FontStyle.Regular, ink, Part(r, 0.76f, 0.18f), StringAlignment.Center);
  }
  public void Draw(Graphics g) {
    g.SmoothingMode = SmoothingMode.AntiAlias; g.TextRenderingHint = TextRenderingHint.AntiAliasGridFit; g.Clear(BG);
    Write(g, "Which screen shows what?", 28 * k, FontStyle.Bold, TEXT, new RectangleF(36 * k, 24 * k, 780 * k, 40 * k), StringAlignment.Near);
    Write(g, "Click a screen to change it. Your extra screens show their choice too.", 16 * k, FontStyle.Regular, DIM, new RectangleF(37 * k, 66 * k, 780 * k, 28 * k), StringAlignment.Near);
    for (int i = 0; i < m.Count; i++) {
      Card(g, box[i], i + 1, Role[i], Home(m[i]) ? (Role[i] > 0 ? "Main screen, in a window" : "Main screen") : m[i][2] + " x " + m[i][3], 16 * k, 30 * k);
      if (i == hot) using (GraphicsPath p = Round(box[i], 16 * k)) using (Pen e = new Pen(TEXT, 2.5f * k)) g.DrawPath(e, p);
    }
    bool any = Any(Role);
    Write(g, any ? "Only one screen? Set it to \"Both sides\". You can change all this later with Setup.cmd." : "No screen chosen: only the player starts, open the decks in a browser yourself.", 15 * k, FontStyle.Regular, DIM, new RectangleF(37 * k, 410 * k, 780 * k, 24 * k), StringAlignment.Near);
    if (Pair()) { Fill(g, swap, 12 * k, hot == -4 ? Color.FromArgb(48, 54, 68) : CARD); Write(g, "Swap left and right", 17 * k, FontStyle.Regular, TEXT, swap, StringAlignment.Center); }
    Fill(g, stop, 12 * k, hot == -3 ? Color.FromArgb(48, 54, 68) : CARD); Write(g, "Cancel", 17 * k, FontStyle.Regular, TEXT, stop, StringAlignment.Center);
    Fill(g, go, 12 * k, hot == -2 ? Color.White : TEXT); Write(g, "Start", 18 * k, FontStyle.Bold, DARK, go, StringAlignment.Center);
  }
  protected override void OnPaint(PaintEventArgs e) { Draw(e.Graphics); }
  int At(Point p) { for (int i = 0; i < box.Length; i++) if (box[i].Contains(p)) return i; return go.Contains(p) ? -2 : stop.Contains(p) ? -3 : Pair() && swap.Contains(p) ? -4 : -1; }
  protected override void OnMouseMove(MouseEventArgs e) { int h = At(e.Location); if (h != hot) { hot = h; Cursor = h == -1 ? Cursors.Default : Cursors.Hand; Invalidate(); } }
  protected override void OnMouseDown(MouseEventArgs e) { Do(At(e.Location)); }
  protected override void OnKeyDown(KeyEventArgs e) { int n = e.KeyValue - 49; if (e.KeyCode == Keys.Enter) Do(-2); else if (e.KeyCode == Keys.Escape) Do(-3); else if (e.KeyCode == Keys.S) Do(-4); else if (n >= 0 && n < m.Count) Do(n); }
  public void Do(int w) { if (w == -2 || w == -3) { Ok = w == -2; Close(); } else if (w >= 0 || w == -4) { if (w >= 0) Next(Role, w); else Swap(Role); Invalidate(); foreach (Sign s in signs) s.Invalidate(); } }
  // on every extra screen, what it will show
  class Sign : Form {
    readonly SetupForm f; readonly int i;
    public Sign(SetupForm f, int i) { this.f = f; this.i = i; int[] r = f.m[i]; FormBorderStyle = FormBorderStyle.None; ShowInTaskbar = false; TopMost = true; AutoScaleMode = AutoScaleMode.None; StartPosition = FormStartPosition.Manual; BackColor = BG; DoubleBuffered = true; Cursor = Cursors.Hand; Bounds = new Rectangle(r[0], r[1], r[2], r[3]); }
    protected override bool ShowWithoutActivation { get { return true; } }
    protected override void OnPaint(PaintEventArgs e) { SignTo(e.Graphics, ClientSize, i + 1, f.Role[i]); }
    protected override void OnMouseDown(MouseEventArgs e) { f.Do(i); }
  }
  public static void SignTo(Graphics g, Size s, int no, int role) { g.SmoothingMode = SmoothingMode.AntiAlias; g.TextRenderingHint = TextRenderingHint.AntiAliasGridFit; g.Clear(BG); int p = Math.Min(s.Width, s.Height) / 24; Card(g, new Rectangle(p, p, s.Width - 2 * p, s.Height - 2 * p), no, role, "Click to change", s.Height * 0.08f, s.Height * 0.2f); }
  // false = cancelled; role holds the choice
  public static bool Ask(List<int[]> monitors, int[] role) {
    IntPtr old = SetThreadDpiAwarenessContext((IntPtr)(-4));
    try {
      uint x = 96, y; GetDpiForMonitor(MonitorFromPoint(new Point(0, 0), 1), 0, out x, out y); int[] h = monitors.Find(Home) ?? monitors[0];
      float k = Math.Min(x / 96f, Math.Min(h[2] / 900f, h[3] / 640f));
      using (SetupForm f = new SetupForm(monitors, role, k)) {
        f.Location = new Point(h[0] + (h[2] - f.Width) / 2, h[1] + (h[3] - f.Height) / 2);
        for (int i = 0; i < monitors.Count; i++) if (!Home(monitors[i])) { Sign s = new Sign(f, i); f.signs.Add(s); s.Show(); }
        f.Shown += delegate { f.Activate(); }; f.ShowDialog(); foreach (Sign s in f.signs) s.Dispose(); return f.Ok; }
    } finally { SetThreadDpiAwarenessContext(old); }
  }
}
"@ }
function Test-Main($b) { $b[0] -eq 0 -and $b[1] -eq 0 }
# a first guess: two small extra screens, one extra screen for both sides, or a window on the only screen
function Get-ScreenGuess($all) {
  $role = [int[]]::new($all.Count)
  $extra = @(0..($all.Count - 1) | Where-Object { -not (Test-Main $all[$_]) } | Sort-Object { $all[$_][2] * $all[$_][3] }, { $all[$_][0] })
  if ($extra.Count -ge 2) { $two = @($extra[0..1] | Sort-Object { $all[$_][0] }, { $all[$_][1] }); $role[$two[0]] = 1; $role[$two[1]] = 2 } elseif ($extra.Count) { $role[$extra[0]] = 3 } else { $role[0] = 3 }
  , $role
}
# the saved choice, or nothing if there is none or a screen it uses is gone
function Read-Screens([string]$file, $all) {
  if (-not (Test-Path -LiteralPath $file)) { return }
  try { $saved = @((Get-Content -LiteralPath $file -Raw | ConvertFrom-Json).screens) } catch { return }
  $role = [int[]]::new($all.Count); $ids = [Screens]::Ids()
  foreach ($s in $saved) {      # by its fixed name; files from older versions only have the position
    $hit = -1; for ($i = 0; $i -lt $all.Count; $i++) { if ($s.id) { if ($ids[$i] -eq $s.id) { $hit = $i } } elseif (($all[$i] -join ',') -eq $s.at) { $hit = $i } }
    if ($hit -lt 0 -or $s.role -notin 1, 2, 3 -or $role -contains $s.role) { return }
    $role[$hit] = $s.role
  }
  , $role
}
# Is this the screen people work on? Then the decks get a normal window there. With the laptop closed a deck screen becomes the main one, so the first answer is kept.
function Test-Window([string]$file, $all, [int]$i) {
  $id = [Screens]::Ids()[$i]
  if ($id) { try { $s = @((Get-Content -LiteralPath $file -Raw -ErrorAction Stop | ConvertFrom-Json).screens) | Where-Object { $_.id -eq $id -and $null -ne $_.main }; if ($s) { return [bool]@($s)[0].main } } catch {} }
  Test-Main $all[$i]
}
function Save-Screens([string]$file, $all, $role) {
  $ids = [Screens]::Ids()
  $list = @(for ($i = 0; $i -lt $all.Count; $i++) { if ($role[$i]) { @{ role = $role[$i]; at = $all[$i] -join ','; id = $ids[$i]; main = (Test-Window $file $all $i); turn = [Screens]::Turn($ids[$i]) } } })
  ConvertTo-Json @{ screens = $list; with = Get-ScreenSet } -Depth 4 | Set-Content -LiteralPath $file -Encoding ascii
}
function Get-ScreenText($all, $role) {
  $n = '', 'left decks', 'right decks', 'both sides'
  $t = @(for ($i = 0; $i -lt $all.Count; $i++) { if ($role[$i]) { "$($n[$role[$i]]) on screen $($i + 1)$(if (Test-Main $all[$i]) { ' (window)' })" } })
  if ($t) { $t -join ', ' } else { 'none, open them in a browser yourself' }
}
