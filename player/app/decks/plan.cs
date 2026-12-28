// Which deck goes on which screen, and what happens when a screen comes or goes. Only names and numbers, no windows are touched,
// so app\decks\test-plan.ps1 can try every case without any hardware. C# 5 only.
using System; using System.Collections.Generic;
public class Spot { public string Id = ""; public int[] At; public bool Mine; }      // one connected screen. Mine: the one people work on
public class Show { public int Role; public string Id = ""; public int[] At; public bool Full; }      // one deck window. Role: 1 left, 2 right, 3 both sides
public class Plan {
  public List<Show> Decks = new List<Show>();
  public string Lost = "";      // "left", "right" or "both": this one was shown until now and its screen is gone
  public bool New;      // there is a screen nobody was asked about

  // Small screens without a laptop panel next to them are deck screens, also when there is only one: then the laptop is closed.
  public static List<Spot> Spots(List<int[]> at, List<string> ids, string builtIn) {
    int own = builtIn == "" ? -1 : ids.FindIndex(delegate(string x) { return string.Equals(x, builtIn, StringComparison.OrdinalIgnoreCase); }), work = Guide.Work(at, own);
    if (own < 0 && at.Count == 1 && at[0][2] <= 1366 && at[0][3] <= 800) work = -1;
    var o = new List<Spot>(); for (int i = 0; i < at.Count; i++) o.Add(new Spot { Id = ids[i], At = at[i], Mine = i == work }); return o;
  }
  // \\?\DISPLAY#GSM77BE#5&a72dc11&0&UID517#{...}: the second part is the model, the rest depends on the connector
  public static string Model(string id) { string[] p = id.Split('#'); return p.Length > 2 ? p[1] : ""; }

  // choice: the saved answer for exactly these screens, or empty. last: what was shown until now
  public static Plan For(List<Spot> spots, List<Dictionary<string, object>> choice, List<Dictionary<string, object>> last) {
    var o = new Plan(); bool known = choice.Count > 0; List<Dictionary<string, object>> use = known ? choice : last; var taken = new List<string>();
    foreach (var s in use) if (Find(spots, Text(s, "id")) != null) taken.Add(Text(s, "id"));
    foreach (var s in use) {
      int role = Role(s); Spot at = Find(spots, Text(s, "id"));
      if (at == null) {      // the same screen on another connector has another name. If exactly one of that model is free, it is the one
        List<Spot> same = spots.FindAll(delegate(Spot x) { return !x.Mine && !taken.Contains(x.Id) && Model(x.Id) != "" && Model(x.Id) == Model(Text(s, "id")); });
        if (same.Count == 1) { at = same[0]; taken.Add(at.Id); }
      }
      if (at == null) { o.Lost = o.Lost != "" || role == 3 ? "both" : role == 2 ? "right" : "left"; continue; }
      object main; bool window = s.TryGetValue("main", out main) ? true.Equals(main) : at.Mine;      // what was a deck screen stays one, also when it is the main screen because the laptop was closed
      o.Decks.Add(new Show { Role = role, Id = at.Id, At = at.At, Full = !window });
    }
    if (!known) foreach (Spot x in spots) if (!x.Mine && !taken.Contains(x.Id)) o.New = true;
    return o;
  }
  // a window in the middle of the working area, never larger than 80 percent
  public static int[] Window(int[] m, int role) {
    double w = Math.Min(m[2] * .8, m[3] * .8 * 16 / 9), h = w * (role == 3 ? 9.0 / 16 : 600.0 / 1024); if (h > m[3] * .8) { w *= m[3] * .8 / h; h = m[3] * .8; }
    return new[] { m[0] + (int)((m[2] - w) / 2), m[1] + (int)((m[3] - h) / 2.5), (int)w, (int)h }; }
  // a first guess, the same as in setup.ps1: the two smallest extra screens from left to right, one for both sides, or a window on the laptop
  public static Dictionary<string, int> Guess(List<Spot> spots) {
    var o = new Dictionary<string, int>(); var e = spots.FindAll(delegate(Spot x) { return !x.Mine; });
    if (e.Count == 0) { if (spots.Count > 0) o[spots[0].Id] = 3; return o; } if (e.Count == 1) { o[e[0].Id] = 3; return o; }
    e.Sort(delegate(Spot a, Spot b) { int d = (a.At[2] * a.At[3]).CompareTo(b.At[2] * b.At[3]); return d != 0 ? d : a.At[0] != b.At[0] ? a.At[0].CompareTo(b.At[0]) : a.At[1].CompareTo(b.At[1]); });
    bool turn = e[0].At[0] > e[1].At[0] || e[0].At[0] == e[1].At[0] && e[0].At[1] > e[1].At[1]; o[e[turn ? 1 : 0].Id] = 1; o[e[turn ? 0 : 1].Id] = 2; return o;
  }
  public static Spot Find(List<Spot> l, string id) { return l.Find(delegate(Spot x) { return x.Id == id; }); }
  public static string Text(Dictionary<string, object> d, string k) { object v; return d.TryGetValue(k, out v) ? v as string ?? "" : ""; }
  public static int Role(Dictionary<string, object> d) { object v; int r; return d.TryGetValue("role", out v) && int.TryParse(Convert.ToString(v), out r) ? r : 0; }
}
