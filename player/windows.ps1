# Finds, places and closes the windows on the extra monitors. Used by start.ps1 and stop.ps1.
# The windows are found by their address, so those of another copy of the player are closed too.
if (-not ('Screens' -as [type])) { Add-Type @"
using System; using System.Runtime.InteropServices; using System.Collections.Generic;
public class Screens {
  public delegate bool EW(IntPtr h, IntPtr l); public delegate bool EM(IntPtr m, IntPtr d, ref RECT r, IntPtr l);
  [StructLayout(LayoutKind.Sequential)] public struct RECT { public int L, T, R, B; }
  [DllImport("user32.dll")] static extern IntPtr SetThreadDpiAwarenessContext(IntPtr v);
  [DllImport("user32.dll")] static extern bool EnumWindows(EW p, IntPtr l);
  [DllImport("user32.dll")] static extern bool EnumDisplayMonitors(IntPtr a, IntPtr b, EM p, IntPtr l);
  [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)] struct MI { public int cb; public RECT m, w; public uint f; [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 32)] public string dev; }
  [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)] struct DD { public int cb; [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 32)] public string name; [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 128)] public string text; public uint f; [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 128)] public string id; [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 128)] public string key; }
  [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern bool GetMonitorInfoW(IntPtr m, ref MI i);
  [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern bool EnumDisplayDevicesW(string d, uint n, ref DD o, uint f);
  [DllImport("user32.dll")] public static extern bool IsWindow(IntPtr h);
  [DllImport("user32.dll")] static extern bool IsWindowVisible(IntPtr h);
  [DllImport("user32.dll")] static extern int GetWindowTextLength(IntPtr h);
  [DllImport("user32.dll")] static extern bool GetWindowRect(IntPtr h, out RECT r);
  [DllImport("user32.dll")] static extern bool SetWindowPos(IntPtr h, IntPtr a, int x, int y, int w, int e, uint f);
  [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr h, out uint p);
  // all monitors in real pixels: left, top, width, height
  public static List<int[]> All() { var old = SetThreadDpiAwarenessContext((IntPtr)(-4)); var o = new List<int[]>();
    EnumDisplayMonitors(IntPtr.Zero, IntPtr.Zero, delegate(IntPtr m, IntPtr d, ref RECT r, IntPtr l) { o.Add(new int[] { r.L, r.T, r.R - r.L, r.B - r.T }); return true; }, IntPtr.Zero);
    SetThreadDpiAwarenessContext(old); return o; }
  // a fixed name for each monitor (model and connector), in the same order as All(). Positions change when the laptop is closed, this does not
  public static List<string> Ids() { var o = new List<string>();
    EnumDisplayMonitors(IntPtr.Zero, IntPtr.Zero, delegate(IntPtr m, IntPtr d, ref RECT r, IntPtr l) { var i = new MI(); i.cb = Marshal.SizeOf(i); var x = new DD(); x.cb = Marshal.SizeOf(x);
      o.Add(GetMonitorInfoW(m, ref i) && EnumDisplayDevicesW(i.dev, 0, ref x, 1) ? x.id : ""); return true; }, IntPtr.Zero); return o; }
  // rotation of a monitor: 0 = normal, 1 = 90, 2 = 180, 3 = 270 degrees; -1 = not connected
  [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)] struct DM { [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 32)] public string dev; public ushort spec, drv, size, extra; public uint fields; public int x, y; public uint turn, fixedOut; public short color, duplex, yres, tt, collate;
    [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 32)] public string form; public ushort logpix; public uint bpp, w, h, flags, freq, icm1, icm2, media, dither, r1, r2, pw, ph; }
  [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern bool EnumDisplaySettingsExW(string d, int n, ref DM m, uint f);
  [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern int ChangeDisplaySettingsExW(string d, ref DM m, IntPtr h, uint f, IntPtr l);
  static string Dev(string id) { for (uint n = 0; n < 32; n++) { var a = new DD(); a.cb = Marshal.SizeOf(a); if (!EnumDisplayDevicesW(null, n, ref a, 0)) break; if ((a.f & 1) == 0) continue;
      var x = new DD(); x.cb = Marshal.SizeOf(x); if (EnumDisplayDevicesW(a.name, 0, ref x, 1) && x.id == id) return a.name; } return null; }
  static bool Mode(string id, out string dev, out DM m) { m = new DM(); m.size = (ushort)Marshal.SizeOf(m); dev = Dev(id); return dev != null && EnumDisplaySettingsExW(dev, -1, ref m, 0); }
  public static int Turn(string id) { string dev; DM m; return Mode(id, out dev, out m) ? (int)m.turn : -1; }
  // 0 = done. Windows keeps it for this combination of screens
  public static int SetTurn(string id, int turn) { string dev; DM m; if (!Mode(id, out dev, out m)) return -1; if (m.turn == turn) return 0;
    if ((m.turn + turn) % 2 == 1) { uint t = m.w; m.w = m.h; m.h = t; } m.turn = (uint)turn; m.fields = 0x80 | 0x80000 | 0x100000; return ChangeDisplaySettingsExW(dev, ref m, IntPtr.Zero, 1, IntPtr.Zero); }
  [StructLayout(LayoutKind.Sequential)] struct PT { public int X, Y; }
  [DllImport("user32.dll")] static extern IntPtr WindowFromPoint(PT p);
  [DllImport("user32.dll")] static extern IntPtr GetAncestor(IntPtr h, uint f);
  [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern int GetClassNameW(IntPtr h, System.Text.StringBuilder s, int n);
  // is the taskbar in front of the window on this monitor?
  public static bool Taskbar(int[] m) { var old = SetThreadDpiAwarenessContext((IntPtr)(-4)); bool hit = false; int cx = m[0] + m[2] / 2, cy = m[1] + m[3] / 2;
    foreach (var p in new PT[] { new PT { X = cx, Y = m[1] + m[3] - 6 }, new PT { X = cx, Y = m[1] + 6 }, new PT { X = m[0] + 6, Y = cy }, new PT { X = m[0] + m[2] - 6, Y = cy } }) {
      var s = new System.Text.StringBuilder(64); GetClassNameW(GetAncestor(WindowFromPoint(p), 2), s, 64); string c = s.ToString(); hit |= c == "Shell_TrayWnd" || c == "Shell_SecondaryTrayWnd"; }
    SetThreadDpiAwarenessContext(old); return hit; }
  public static IntPtr Find(uint pid) { IntPtr f = IntPtr.Zero;
    EnumWindows(delegate(IntPtr h, IntPtr l) { uint p; GetWindowThreadProcessId(h, out p); if (p == pid && IsWindowVisible(h) && GetWindowTextLength(h) > 0) { f = h; return false; } return true; }, IntPtr.Zero); return f; }
  public static bool At(IntPtr h, int[] m) { var old = SetThreadDpiAwarenessContext((IntPtr)(-4)); RECT r; GetWindowRect(h, out r); SetThreadDpiAwarenessContext(old); return r.L == m[0] && r.T == m[1] && r.R - r.L == m[2] && r.B - r.T == m[3]; }
  // full screen goes above the taskbar, which is always on top itself
  public static bool Place(IntPtr h, int[] m, bool top) { var old = SetThreadDpiAwarenessContext((IntPtr)(-4));
    SetWindowPos(h, (IntPtr)(top ? -1 : -2), m[0], m[1], m[2], m[3], 0x30); SetThreadDpiAwarenessContext(old); return true; }
}
"@ }
# Windows keeps the rotation separately for every combination of screens, so screens mounted upside down flip back when the laptop is closed.
# screens.json has the right rotation and the combination it was read with.
function Get-ScreenSet { (@([Screens]::Ids()) | Sort-Object) -join '|' }
function Read-ScreenFile([string]$file) { try { Get-Content -LiteralPath $file -Raw -ErrorAction Stop | ConvertFrom-Json } catch {} }
function Restore-Turns([string]$file) {
  foreach ($s in @((Read-ScreenFile $file).screens)) { if ($s.id -and $null -ne $s.turn) { $now = [Screens]::Turn($s.id); if ($now -ge 0 -and $now -ne $s.turn) { [Screens]::SetTurn($s.id, $s.turn) | Out-Null } } }
}
# someone turned a screen in the Windows settings: that is the right rotation from now on
function Update-Turns([string]$file) {
  $j = Read-ScreenFile $file; $new = $false
  foreach ($s in @($j.screens)) { if ($s.id) { $now = [Screens]::Turn($s.id); if ($now -ge 0 -and $now -ne $s.turn) { $s | Add-Member -Force turn $now; $new = $true } } }
  if ($new) { $j | Add-Member -Force with (Get-ScreenSet); ConvertTo-Json $j -Depth 4 | Set-Content -LiteralPath $file -Encoding ascii }
}
function Get-DeckWindow([string]$url, [string]$deck) { Get-CimInstance Win32_Process -Filter "Name='chrome.exe'" | Where-Object { $_.CommandLine -and $_.CommandLine.Contains("--app=$url/?deck=$deck") -and -not $_.CommandLine.Contains('--type=') } }
function Stop-DeckWindows([string]$url) { $p = @(Get-DeckWindow $url ''); foreach ($x in $p) { Stop-Process -Id $x.ProcessId -Force -ErrorAction SilentlyContinue }; if ($p) { Start-Sleep -Milliseconds 500 } }
