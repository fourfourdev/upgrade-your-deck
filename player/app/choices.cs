// Remembers which screen shows what, once for every combination of screens, like Windows does it itself. Only files and names, no screens are touched, so installer\test-guide.ps1 can play through whole evenings.
// screens.json is the choice that start.ps1 uses. screens-known.json holds one answer for each combination that was ever used. C# 5 only.
using System; using System.Collections.Generic; using System.IO; using System.Text; using System.Web.Script.Serialization;
public class Choices {
  readonly string file, known; readonly JavaScriptSerializer json = new JavaScriptSerializer(); string with = ""; List<string> ids = new List<string>(); List<Dictionary<string, object>> use;
  public string Kind = "", Running = "", Lost = "";      // Kind: the choice that counts now, "" = ask. Running: what screens.json says. Lost: "left", "right" or "both" if a screen of screens.json is gone
  public bool New;      // the decks could be shown better than they are now: screens were connected that nobody was asked about, or a known pair is complete again
  public Choices(string folder) { file = Path.Combine(folder, "screens.json"); known = Path.Combine(folder, "screens-known.json"); }
  static string Text(Dictionary<string, object> d, string k) { object v; return d.TryGetValue(k, out v) ? v as string ?? "" : ""; }
  static int Role(Dictionary<string, object> d) { object v; int r; return d.TryGetValue("role", out v) && int.TryParse(Convert.ToString(v), out r) ? r : 0; }
  Dictionary<string, object> Read(string f) { try { return json.DeserializeObject(File.ReadAllText(f)) as Dictionary<string, object> ?? new Dictionary<string, object>(); } catch (IOException) { } catch (UnauthorizedAccessException) { } catch (ArgumentException) { } catch (InvalidOperationException) { } return new Dictionary<string, object>(); }
  static List<Dictionary<string, object>> List(object v) {      // files written by Windows PowerShell have a plain object when there is only one screen
    var o = new List<Dictionary<string, object>>(); if (v != null) foreach (object x in v as object[] ?? new[] { v }) { var d = x as Dictionary<string, object>; if (d != null && Role(d) > 0) o.Add(d); } return o; }
  static string KindOf(List<Dictionary<string, object>> l) { if (l.Count == 0) return ""; bool window = false, both = false; foreach (var s in l) { object v; both |= Role(s) == 3; window |= s.TryGetValue("main", out v) && true.Equals(v); } return window && l.Count == 1 ? "laptop" : both ? "one" : "two"; }
  bool Here(Dictionary<string, object> s) { return ids.Contains(Text(s, "id")); }
  bool Gone(List<Dictionary<string, object>> l) { return !l.TrueForAll(Here); }
  static bool Equal(List<Dictionary<string, object>> a, List<Dictionary<string, object>> b) { return a.Count == b.Count && a.TrueForAll(delegate(Dictionary<string, object> x) { return b.Exists(delegate(Dictionary<string, object> y) { return Role(x) == Role(y) && Text(x, "id") == Text(y, "id"); }); }); }
  public static string Set(List<string> ids) { var l = new List<string>(ids); l.Sort(StringComparer.InvariantCultureIgnoreCase); return string.Join("|", l); }      // the same text as Get-ScreenSet in windows.ps1
  // all connected screens, and how many of them are not the one people work on
  public void Look(List<string> connected, int extra) {
    ids = connected; with = Set(ids); Dictionary<string, object> f = Read(file), k = Read(known); object v; f.TryGetValue("screens", out v); var now = List(v); string at = Text(f, "with");
    if (now.Count > 0 && at != "") { object old; k.TryGetValue(at, out old); if (!Equal(List(old), now)) { k[at] = now.ToArray(); Write(known, k); } }      // also what was chosen with Setup.cmd
    Running = KindOf(now); Lost = ""; foreach (var s in now) if (!Here(s)) Lost = Role(s) == 3 ? "both" : Role(s) == 2 ? "right" : "left";
    use = k.TryGetValue(with, out v) ? List(v) : new List<Dictionary<string, object>>(); Kind = Guide.Choice(KindOf(use), Gone(use), true, extra);
    if (Kind == "") { use = now; Kind = Guide.Choice(Running, Gone(now), false, extra); }
    if (Kind == "") foreach (object x in k.Values) { var l = List(x); if (KindOf(l) == "two" && !Gone(l)) { use = l; Kind = "two"; break; } }      // both deck screens are back, next to something new
    New = now.Count > 0 && Lost == "" && (Kind == "" || !Equal(use, now));
  }
  // before a start: put the choice for these screens where start.ps1 finds it. Without "with" it also turns the screens the way they were
  public void Use() { if (Kind != "" && !Equal(use, List(Value(Read(file), "screens")))) Write(file, new Dictionary<string, object> { { "screens", use }, { "with", "" } }); }
  static object Value(Dictionary<string, object> d, string k) { object v; d.TryGetValue(k, out v); return v; }
  public void Save(List<Dictionary<string, object>> l) { Write(file, new Dictionary<string, object> { { "screens", l }, { "with", with } }); Look(ids, l.Count); }
  // it is fine as it is, do not ask again for these screens
  public void Stay() { var k = Read(known); k[with] = List(Value(Read(file), "screens")); Write(known, k); }
  // the choice that counts now: role, id, main and turn of each screen
  public List<Dictionary<string, object>> Now { get { return use ?? new List<Dictionary<string, object>>(); } }
  public string[] Pair() { var p = new[] { "", "" }; foreach (var s in use ?? new List<Dictionary<string, object>>()) if (Role(s) == 1 || Role(s) == 2) p[Role(s) - 1] = Text(s, "id"); return p; }
  void Write(string f, object o) { Directory.CreateDirectory(Path.GetDirectoryName(f)); File.WriteAllText(f, json.Serialize(o), Encoding.ASCII); }
}
