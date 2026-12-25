// Runs the real disk images in the simulated machine against disk images built
// in memory. No file outside this folder and no real drive is opened.
using System; using System.Collections.Generic; using System.IO; using System.Linq; using System.Text; using System.Threading.Tasks;
public static class Tests {
  static bool[] cov = new bool[0x80000];
  static string R; static byte[] sample, empty; static Dictionary<string, byte[]> adf = new Dictionary<string, byte[]>(); static Dictionary<string, string[]> nm = new Dictionary<string, string[]>();
  static void Load(string k, string a, string n) { adf[k] = File.ReadAllBytes(Path.Combine(R, a)); nm[k] = File.ReadAllLines(Path.Combine(R, n)); }
  public class Card { public Volume V; public Gotek G; public Dictionary<string, Entry> F = new Dictionary<string, Entry>(); public Dictionary<string, uint> D = new Dictionary<string, uint>(); public byte[] Cfg; public Action Hook; public Opt O; }
  public class Opt { public int Type = 32, Spc = 8; public bool Mbr = true; public byte[] Cfg; public uint Gap; public bool NoCfg; public int Many; public uint Clusters, First; public bool Dska, Hidden; public string[] Extra, Extra2; public uint Free = 0xFFFFFFFF; public bool Expansion; public uint DirGap; }
  static void P32(byte[] b, int o, uint v) { for (int i = 0; i < 4; i++) b[o + i] = (byte)(v >> (8 * i)); }
  // A config with other slots in use, in the same sector as slot 1 and in the next one
  static byte[] Busy() { var c = (byte[])sample.Clone(); foreach (int s in new[] { 2, 5, 7, 8, 9 }) { c[1024 + s / 8] |= (byte)(0x80 >> (s & 7)); int p = 1536 + 64 * s; Encoding.ASCII.GetBytes("adf").CopyTo(c, p); P32(c, p + 4, (uint)(5000 + s)); P32(c, p + 8, 901120); Encoding.ASCII.GetBytes("Other slot " + s + ".adf").CopyTo(c, p + 12); } return c; }
  static Card Make(Opt o) {
    uint cl = o.Clusters != 0 ? o.Clusters : o.Type == 32 ? 70000u : 60000u; var c = new Card(); var v = c.V = new Volume(o.Type, o.Spc, o.Mbr, cl); c.O = o; c.G = new Gotek { Vol = v }; c.Cfg = o.Cfg ?? Busy();
    if (o.First != 0) v.Next = o.First;
    v.AddFile(0, "AUTOBOOT.HFE", 40000, null, 0); if (!o.NoCfg) c.G.Cfg = v.AddFile(0, "HXCSDFE.CFG", (uint)c.Cfg.Length, c.Cfg, o.Gap);
    Action<uint, string, uint> f = (d, n, s) => c.F[n] = v.AddFile(d, n, s, null, 0);
    f(0, "Alpha.adf", 901120); f(0, "Second Disk.ADF", 901120); uint g = c.D["games"] = v.AddDir(0, "games", 1), dm = c.D["tools"] = v.AddDir(0, "tools", 1); f(0, "readme.txt", 100);
    f(g, "Game One.adf", 901120); f(g, "I very long game name that goes on and on past sixty six characters (disk 1 of 2) v1.adf", 901120); f(g, "I very long game name that goes on and on past sixty six characters (disk 2 of 2) v1.adf", 901120); f(g, "Pok\u00e9 \u00dcber.adf", 901120);
    // The card is stored in name order, so v49 (stored order) and the new program (name order) list it alike
    uint sub = c.D["sub"] = v.AddDir(g, "sub", 1); f(sub, "Deep.adf", 901120); f(sub, "Small.adf", 11264);
    f(dm, "Demo.v1.2.adf", 901120); c.F["Demo.v1.2.adf"].Attr = 0x21; if (o.Hidden) c.F["Demo.v1.2.adf"].Attr = 0x22; for (int i = 0; i < o.Many; i++) f(dm, "Many " + i.ToString("000") + ".adf", 11264);
    if (o.Extra != null) { uint x = c.D["extra"] = v.AddDir(0, "zz", 1); foreach (var n in o.Extra) if (n.EndsWith("/")) v.AddDir(x, n.TrimEnd('/'), 1); else f(x, n, 11264); }
    if (o.Extra2 != null) { uint x = c.D["extra2"] = v.AddDir(0, "zzz", 1); foreach (var n in o.Extra2) f(x, n, 11264); }
    if (o.Dska) { f(0, "DSKA0003_Indexed.adf", 901120); f(0, "DSKA0002_Other.adf", 901120); }
    v.DirGap = o.DirGap; v.Flush(); return c;
  }
  // Names like those of a large collection: similar starts, several disks, often longer than the list is wide
  static string[] Big(string start, int n, int seed, bool shuffled) {
    var rnd = new Random(seed); var y = "ta ri lo ne ka mu so ve pi dra con ster wor ball ship tar un der ro bo".Split(' '); Func<int, string> w = k => string.Concat(Enumerable.Range(0, k).Select(q => y[rnd.Next(y.Length)])); var o = new List<string>(); var used = new HashSet<string>();
    while (o.Count < n) { string t = start + w(rnd.Next(1, 6)) + (rnd.Next(5) < 3 ? " " + w(2).ToUpper() : "") + " (19" + rnd.Next(85, 96) + ")(" + w(rnd.Next(2, 9)) + ")"; string x = new[] { "", "[cr " + w(1) + "]", "(M4)[cr " + w(1) + "][t +4 " + w(1) + "]", "(AGA)[cr " + w(1) + "][h " + w(1) + "][m Kickstart fix]" }[rnd.Next(4)]; int d = rnd.Next(3) == 0 ? rnd.Next(2, 13) : 1; for (int k = 1; k <= d && o.Count < n; k++) { string f = t + (d > 1 ? "(Disk " + k + " of " + d + ")" : "") + x + ".adf"; if (used.Add(f.ToLowerInvariant())) o.Add(f); } }
    return (shuffled ? o.OrderBy(q => rnd.Next()) : o.OrderBy(q => q, StringComparer.OrdinalIgnoreCase)).ToArray();
  }
  // An independent version of the order: split into numbers and single characters, capitals ignored
  static int Order(string a, string b) {
    Func<string, string[]> cut = q => System.Text.RegularExpressions.Regex.Matches(q, "[0-9]+|[^0-9]", System.Text.RegularExpressions.RegexOptions.Singleline).Cast<System.Text.RegularExpressions.Match>().Select(m => m.Value).ToArray(); var x = cut(a); var y = cut(b);
    for (int i = 0; i < x.Length && i < y.Length; i++) { int r = char.IsDigit(x[i][0]) && char.IsDigit(y[i][0]) ? decimal.Parse(x[i]).CompareTo(decimal.Parse(y[i])) : string.CompareOrdinal(x[i][0] <= 'Z' ? x[i].ToLowerInvariant() : x[i], y[i][0] <= 'Z' ? y[i].ToLowerInvariant() : y[i]); if (r != 0) return r; }
    return x.Length.CompareTo(y.Length);
  }
  // Every file is in the list once, with its own cluster and name, in the right order
  static string Whole(Card c, Amiga a, string[] files, int expect) {
    var l = a.Listing(); if (l.Count != expect) return "listed " + l.Count + ", expected " + expect; var by = files.ToDictionary(f => c.F[f].Cluster, f => f); var seen = new HashSet<uint>(); object[] p = null;
    foreach (var e in l) { uint cl = (uint)e[1]; string f; if (!by.TryGetValue(cl, out f) || !seen.Add(cl)) return "wrong or double cluster " + cl; string w = f.Substring(0, f.Length - 4).Replace('_', ' '); if (w.Length > 66) w = w.Substring(0, 66).TrimEnd(' '); if ((string)e[4] != w) return "name " + e[4] + " for " + f;
      if (p != null) { int r = Order((string)p[4], (string)e[4]); if (r > 0 || (r == 0 && (int)p[3] > (int)e[3])) return "order: " + p[4] + " before " + e[4]; } p = e; }
    return null;
  }
  static byte[] Expected(Card c, string name) {
    var x = (byte[])c.Cfg.Clone(); P32(x, 0x50, 1); x[0x17] = 0; int slot = 0; foreach (var one in name.Split('|')) Put(c, x, ++slot, one); return x;
  }
  static void Put(Card c, byte[] x, int slot, string name) {
    var e = c.F[name]; x[1024] |= (byte)(0x80 >> slot); int p = 1536 + 64 * slot; Array.Clear(x, p, 64);
    int d = name.LastIndexOf('.'); for (int i = 0; i < 3; i++) x[p + i] = (byte)name[d + 1 + i]; x[p + 3] = (byte)(e.Attr & 7); P32(x, p + 4, e.Cluster); P32(x, p + 8, e.Size); for (int i = 0; i < 52 && i < name.Length; i++) x[p + 12 + i] = (byte)name[i];
  }
  static Amiga Run(string prog, Card c, string keys, uint at, long max) { var a = new Amiga(adf[prog], nm[prog], c.G, at) { Hook = c.Hook, Free = c.O.Free, Expansion = c.O.Expansion, Cov = prog == "new" ? cov : null }; foreach (var k in keys.Split(' ')) if (k != "") a.Script.Enqueue(k); a.Run(max); if (prog == "new" && a.Error == null) a.Listing(); return a; }
  static List<KeyValuePair<string, Func<string>>> T = new List<KeyValuePair<string, Func<string>>>();
  static void Add(string n, Func<string> f) { T.Add(new KeyValuePair<string, Func<string>>(n, f)); }
  const long MAX = 600000000; const string DN = "K4D ", RET = "K44 ", F10 = "K59 ", SN = "SNAP ";
  // Success: exact config bytes, only 3 sectors changed, mounted file, clean reboot
  static string Good(string prog, Opt o, string keys, string name, uint at, Action<Card> tweak, out Card card, out Amiga am) {
    var c = card = Make(o); if (tweak != null) tweak(c); var before = c.V.Disk.Copy(); var a = am = Run(prog, c, keys, at, MAX);
    if (a.Error != null) return a.Error; if (!a.Rebooted) return "no reboot. Screen: " + string.Join(" / ", a.Screen().Where(s => s.Trim() != ""));
    var got = c.V.ReadFile(c.G.Cfg, c.V.Disk); var want = Expected(c, name); for (int i = 0; i < want.Length; i++) if (got[i] != want[i]) return "config byte " + i.ToString("X") + " is " + got[i].ToString("X") + ", expected " + want[i].ToString("X");
    uint b = c.V.Lba(c.G.Cfg.Cluster); foreach (var l in c.V.Disk.Diff(before)) if (l != b && l != b + 2 && l != b + 3) return "sector " + l + " changed outside the config";
    if (string.Join(",", c.G.WriteLog) != (b + 3) + "," + (b + 2) + "," + b) return "writes " + string.Join(",", c.G.WriteLog); if (c.G.BadSectors + c.G.OutOfBounds > 0) return "bad sectors sent";
    var e = c.F[name.Split('|')[0]]; if (c.G.MountedCluster != e.Cluster || c.G.MountedSize != e.Size) return "mounted " + c.G.Mounted; if (a.RebootCyl != 0) return "reboot with head at " + a.RebootCyl;
    double sec = (a.RebootAt - a.LeftDaAt) / 7093790.0; if (sec < 1.0) return "only " + sec + " s before reboot"; if (a.StackUsed > 6144) return "stack " + a.StackUsed; return null;
  }
  static void Ok(string t, Opt o, string keys, string name, uint at = 0x10000, Action<Card> tweak = null, string prog = "new") { Add(t, () => { Card c; Amiga a; return Good(prog, o, keys, name, at, tweak, out c, out a); }); }
  // Failure: no reboot, expected text, expected number of writes, never writes elsewhere, menu usable afterwards
  static void Bad(string t, Opt o, string keys, Action<Card> tweak, string text, int sent, string second) {
    Add(t, () => {
      var c = Make(o); if (tweak != null) tweak(c); var before = c.V.Disk.Copy(); var hook = c.Hook; if (hook != null) c.Hook = () => { hook(); before = c.V.Disk.Copy(); }; var a = Run("new", c, keys + SN + "FIRE " + SN, 0x10000, MAX * 2);
      if (a.Error != null) return a.Error; if (a.Rebooted) return "REBOOTED"; if (a.Snaps.Count < 2) return "no screen";
      string sc = string.Join("\n", a.Snaps[0]); if (!sc.Contains(text)) return "screen: " + sc; if (!sc.Contains(second)) return "second line: " + sc; if (sent >= 0 && !sc.Contains("sectors sent " + sent)) return "count: " + sc;
      if (!string.Join("\n", a.Snaps[1]).Contains("F10/FIRE load")) return "menu did not come back"; var d = c.V.Disk.Diff(before); if (sent <= 0 && d.Count > 0) return "disk changed";
      if (c.G.Cfg != null) { uint b = c.V.Lba(c.G.Cfg.Cluster); foreach (var l in d) if (l != b && l != b + 2 && l != b + 3) return "sector " + l + " changed"; } else if (d.Count > 0) return "disk changed"; if (c.G.RawWrites > Math.Max(sent, 0)) return "extra writes " + c.G.RawWrites; return null;
    });
  }
  static byte[] Edit(Action<byte[]> f) { var c = Busy(); f(c); return c; }
  public static int Main(string[] args) {
    R = args[0]; sample = File.ReadAllBytes(Path.Combine(R, "tests/data/HXCSDFE_SAMPLE.CFG")); empty = File.ReadAllBytes(Path.Combine(R, "tests/data/HXCSDFE_EMPTY.CFG"));
    Load("new", "output/DSKA0001_MENU.adf", "build/menu.nm"); Load("v49", "original_v49/DSKA0001_MENU.adf", "build/v49/menu.nm"); Load("1000", "build/slots1000/DSKA0001_MENU.adf", "build/slots1000/menu.nm");
    if (args.Length > 1 && args[1] == "show") { var o = new Opt(); if (args.Length > 4) { o.Spc = 32; o.Extra = File.ReadAllLines(args[4]); } if (args.Length > 5) o.Extra2 = File.ReadAllLines(args[5]); if (args.Length > 6) { o.Expansion = args[6] == "exp"; if (!o.Expansion) o.Free = uint.Parse(args[6]); } var c = Make(o); var a = Run(args[2], c, args[3], 0x10000, MAX * 20); Console.WriteLine("seconds " + string.Join(" ", a.SnapAt.Select(t => (t / 7093790.0).ToString("0.0"))) + " pool " + a.PoolLen); foreach (var s in a.Snaps) Console.WriteLine(string.Join("\n", s) + "\n" + new string('=', 80)); Console.WriteLine("error=" + a.Error + " rebooted=" + a.Rebooted + " instr=" + a.Cpu.Instructions + " cyc=" + a.Cpu.Cycles + " writes=" + string.Join(",", c.G.WriteLog) + " key-to-reboot=" + (a.RebootAt - a.KeyAt) / 7093790.0 + " leave=" + (a.RebootAt - a.LeftDaAt) / 7093790.0 + " reads=" + a.Reads + " cmds=" + c.G.Commands + " mounted=" + c.G.Mounted + " stack=" + a.StackUsed); return 0; }
    Define(); if (args.Length > 1 && args[1] == "part") return Part(int.Parse(args[2]), int.Parse(args[3]));
    // Every case runs once, shared out over separate processes (faster than threads in one process)
    int n = Math.Max(1, Math.Min(6, Environment.ProcessorCount - 2)); var ps = new List<System.Diagnostics.Process>(); var outs = new List<Task<string>>();
    for (int k = 0; k < n; k++) { var si = new System.Diagnostics.ProcessStartInfo(System.Reflection.Assembly.GetExecutingAssembly().Location, "\"" + R.TrimEnd('\\') + "\" part " + k + " " + n) { UseShellExecute = false, RedirectStandardOutput = true, StandardOutputEncoding = Encoding.UTF8 }; var q = System.Diagnostics.Process.Start(si); ps.Add(q); outs.Add(q.StandardOutput.ReadToEndAsync()); }
    var res = new string[T.Count]; var hit = new HashSet<string>(); foreach (var o in outs) foreach (var line in o.Result.Split('\n')) { var f = line.TrimEnd('\r').Split(new[] { '\t' }, 3); if (f[0] == "R") res[int.Parse(f[1])] = f[2].Replace("\\n", "\n"); else if (f[0] == "C") hit.Add(f[1]); }
    foreach (var q in ps) q.WaitForExit();
    int bad = 0; for (int i = 0; i < res.Length; i++) { string x = res[i] ?? "test error: no result"; bool info = x.StartsWith("INFO "), ok = x == "" || info; if (!ok) bad++; Console.WriteLine((ok ? "PASS  " : "FAIL  ") + T[i].Key + (info ? "  [" + x.Substring(5) + "]" : ok ? "" : "\n      " + x)); }
    File.WriteAllLines(Path.Combine(R, "build/coverage.txt"), hit.ToArray());
    Console.WriteLine("\n" + (T.Count - bad) + " of " + T.Count + " passed"); return bad;
  }
  static int Part(int k, int n) {
    Console.OutputEncoding = new UTF8Encoding(false); for (int i = k; i < T.Count; i += n) { string r; try { r = T[i].Value() ?? ""; } catch (Exception e) { r = "test error: " + e; } Console.WriteLine("R\t" + i + "\t" + r.Replace("\r", "").Replace("\n", "\\n")); }
    for (int i = 0; i < cov.Length; i++) if (cov[i]) Console.WriteLine("C\t" + i.ToString("x")); return 0;
  }
  static void Browse(string t, Opt o, string keys) { // v49 and the new program must show the same, except title, help and hint text
    Add("same screens as v49: " + t, () => {
      var a = Run("v49", Make(o), keys, 0x10000, MAX); var c = Make(o); var before = c.V.Disk.Copy(); var b = Run("new", c, keys, 0x10000, MAX); if (a.Error != null || b.Error != null) return a.Error + " / " + b.Error;
      if (a.Snaps.Count != b.Snaps.Count || a.Snaps.Count == 0) return "snap count"; for (int i = 0; i < a.Snaps.Count; i++) for (int r = 1; r < 25; r++) { string x = a.Snaps[i][r], y = b.Snaps[i][r]; if (r == 23) continue; if (r == 1) { if (y.Contains(" rd ") || y.Contains("CACHE")) return "diagnostics still shown: " + y; x = x.Trim().Split(' ')[0]; y = y.Trim().Split(' ')[0]; } if (r == 24) { x = x.Split('(')[0].Substring(0, 14); y = y.Substring(0, 14); } if (x != y) return "screen " + i + " row " + r + "\n" + x + "\n" + y; }
      if (c.V.Disk.Diff(before).Count > 0 || c.G.RawWrites > 0) return "browsing wrote to the disk"; if (!b.Snaps[0][0].EndsWith("  Amiga ADF Browser v1.5 / Brought to you in 2026 by -=< TurbidVisions >=-")) return "title: " + b.Snaps[0][0]; if (b.Snaps[0][0].Contains("FlashFloppy")) return "title text still there"; return "INFO " + a.Snaps.Count + " screens";
    });
  }
  static void Hk(Card c, Action f) { c.Hook = f; }
  static uint Base(Card c) { return c.V.Lba(c.G.Cfg.Cluster); }
  static void Define() {
    string N = "Nothing was written.", P = "The slots may be partly saved. Check HXCSDFE.CFG before use."; string alpha = DN + DN; const string L = "K4F ", RT = "K4E ", UP = "K4C ", R_ = "K13 "; var std = new Opt();
    Browse("root, folders, nested folder, parent, cache, rescan", std, SN + DN + DN + SN + UP + SN + RET.Trim() + " " + SN + L + SN + RET + RET + SN + L + L + R_ + SN);
    Browse("long folder, paging", new Opt { Many = 60 }, DN + RET + SN + RT + SN + RT + SN + DN + SN + RT + RT + RT + SN + "K3D " + SN + "K1D " + SN);
    Browse("FAT16, DSKA names", new Opt { Type = 16, Dska = true }, SN + DN + DN + DN + SN + RET.Replace("K44", "K4C") + SN);
    Ok("F10 on a file in the root folder", std, alpha + F10, "Alpha.adf"); Ok("Fire on a file in the root folder", std, alpha + "FIRE", "Alpha.adf"); Ok("RETURN on a file in the root folder", std, alpha + RET, "Alpha.adf");
    Ok("F10 on the last file, upper case .ADF", std, alpha + DN + F10, "Second Disk.ADF");
    Ok("F10 in a folder", std, RET + DN + F10, "Game One.adf"); Ok("Fire in a folder", std, "FIRE " + DN + "FIRE", "Game One.adf");
    Ok("F10 in a nested folder", std, RET + RET + F10, "Deep.adf"); Ok("Fire in a nested folder", std, RET + RET + DN + "FIRE", "Small.adf"); Ok("RETURN in a nested folder", std, RET + RET + RET, "Deep.adf");
    Ok("after going back to the parent (cached list)", std, RET + RET + L + DN + F10, "Game One.adf"); Ok("after a rescan", std, R_ + alpha + F10, "Alpha.adf");
    Ok("name over 66 characters, disk 1", std, RET + DN + DN + F10, "I very long game name that goes on and on past sixty six characters (disk 1 of 2) v1.adf");
    Ok("name over 66 characters, disk 2 (same first 66)", std, RET + DN + DN + DN + F10, "I very long game name that goes on and on past sixty six characters (disk 2 of 2) v1.adf");
    Ok("accented name", std, RET + DN + DN + DN + DN + F10, "Pok\u00e9 \u00dcber.adf"); Bad("hidden file (the original selector skips these too)", new Opt { Hidden = true }, DN + RET + F10, null, "marked hidden", 0, N); Ok("several dots in name, read-only", std, DN + RET + F10, "Demo.v1.2.adf");
    Ok("folder with 61 files spanning clusters, last one", new Opt { Many = 60, Spc = 1 }, DN + RET + "K1D " + F10, "Many 059.adf"); Ok("DSKA name goes to slot 1", new Opt { Dska = true }, alpha + F10, "DSKA0002_Other.adf");
    foreach (int t in new[] { 32, 16 }) foreach (bool m in new[] { true, false }) foreach (int s in new[] { 1, 2, 8, 64 }) Ok("FAT" + t + (m ? " with" : " without") + " partition table, " + s * 512 + " byte clusters", new Opt { Type = t, Mbr = m, Spc = s }, RET + DN + F10, "Game One.adf");
    Ok("file and folders beyond cluster 65535 (high LBA)", new Opt { Clusters = 900000, First = 800000, Spc = 64 }, RET + RET + DN + F10, "Small.adf");
    Ok("empty HXCSDFE.CFG as shipped", new Opt { Cfg = empty }, alpha + F10, "Alpha.adf"); Ok("HXCSDFE.CFG from the project folder", new Opt { Cfg = sample }, alpha + F10, "Alpha.adf"); Ok("config fragmented after the part that is used", new Opt { Gap = 1 }, alpha + F10, "Alpha.adf");
    foreach (uint at in new uint[] { 0x7000, 0xC348, 0x25678, 0x2C000 }) Ok("program loaded at " + at.ToString("X"), std, RET + DN + F10, "Game One.adf", at);
    foreach (int n in new[] { 2, 3, 5 }) { int k = n; Ok("every " + n + (n == 2 ? "nd" : n == 3 ? "rd" : "th") + " read has a damaged sector", std, RET + DN + F10, "Game One.adf", 0x10000, c => c.G.Flaky = k); }
    foreach (int n in new[] { 243, 246, 249, 252, 255 }) { int k = n; Ok("command counter starts at " + n + " and rolls over", std, alpha + F10, "Alpha.adf", 0x10000, c => { c.G.StartCmd = (byte)k; c.G.StartWr = (byte)(253 + k % 3); }); }
    Ok("1000-slot table build gives the same result", std, RET + DN + F10, "Game One.adf", 0x10000, null, "1000");
    foreach (int ms in new[] { 5, 50, 300, 1500 }) { int k = ms; Ok("Gotek needs " + ms + " ms per write", std, alpha + F10, "Alpha.adf", 0x10000, c => c.G.WriteDelay = k * 7094L); }
    foreach (int ms in new[] { 5, 50, 300 }) { int k = ms; Ok("Gotek needs " + ms + " ms per command", std, alpha + F10, "Alpha.adf", 0x10000, c => c.G.CmdDelay = k * 7094L); }
    Func<Opt> clr = () => new Opt { Cfg = Edit(c => c[1024] &= 0xBF) };
    for (int i = 0; i < 3; i++) { int k = i; string w = new[] { "slot record", "slot map", "header" }[i];
      Bad("write of " + w + " is lost", clr(), alpha + F10, c => c.G.DropWrite = k, "Read-back does not match", k + 1, P); Bad("write of " + w + " is corrupted", clr(), alpha + "FIRE ", c => c.G.CorruptWrite = k, "Read-back does not match", k + 1, P); Bad("write of " + w + " never completes", clr(), alpha + F10, c => c.G.HangWrite = k, "Disk write failed.", k + 1, P); }
    Bad("Gotek stops following the address", std, alpha + F10, c => c.G.IgnoreSetLbaAfterWrite = 1, "Gotek did not accept", 2, P);
    Bad("Gotek stops answering before launch", std, alpha + "HOOK " + F10, c => Hk(c, () => c.G.Dead = true), "Gotek did not respond", 0, N);
    foreach (int s in new[] { 0, 2, 3 }) { int k = s; Bad("config sector " + s + " unreadable", std, alpha + F10, c => c.G.BadReadLba = Base(c) + (uint)k, "USB storage read error.", 0, N); }
    Bad("folder unreadable at launch", std, RET + DN + "HOOK " + F10, c => Hk(c, () => c.G.BadReadLba = c.V.Lba(c.D["games"])), "USB storage read error.", 0, N);
    Bad("file no longer in the folder", std, alpha + "HOOK " + F10, c => Hk(c, () => { uint l = c.V.Lba(2); var b = c.V.Disk.Read(l); for (int i = 0; i < 512; i += 32) if (Volume.G16(b, i + 26) == (c.F["Alpha.adf"].Cluster & 0xFFFF) && b[i + 11] == 0x20) b[i] = 0xE5; c.V.Disk.Write(l, b); }), "ADF not found", 0, N);
    Bad("F10 on a folder", std, F10, null, "Select an ADF, not a folder", -1, "Select an ADF"); Bad("no HXCSDFE.CFG", new Opt { NoCfg = true }, alpha + F10, null, "HXCSDFE.CFG not found", 0, N);
    Action<string, Action<byte[]>> cfg = (t, f) => Bad("config: " + t, new Opt { Cfg = Edit(f) }, alpha + F10, null, "unsupported format", 0, N);
    cfg("version 1", c => c[9] = (byte)'1'); cfg("wrong signature", c => c[0] = (byte)'X'); cfg("index mode on", c => c[0x1F] = 1); cfg("two drives per slot", c => c[0x4C] = 2); cfg("slot map somewhere else", c => c[0x40] = 5); cfg("slots somewhere else", c => c[0x48] = 9); cfg("slot count 0", c => { c[0x44] = 0; c[0x45] = 0; }); cfg("slot count too big for the file", c => c[0x45] = 0x0F);
    Bad("config: file too short", new Opt { Cfg = new byte[1024] }, alpha + F10, null, "unsupported format", 0, N); Bad("config: fragmented in the part that is used", new Opt { Spc = 1, Gap = 1 }, alpha + F10, null, "is fragmented", 0, N);
    Add("second try works after a lost write", () => { var c = Make(clr()); c.G.DropWrite = 0; var a = Run("new", c, alpha + F10 + "FIRE " + F10, 0x10000, MAX * 2); if (a.Error != null) return a.Error; if (!a.Rebooted) return "no reboot"; if (c.G.DataWrites != 4) return "writes " + c.G.DataWrites; var g = c.V.ReadFile(c.G.Cfg, c.V.Disk); return g.SequenceEqual(Expected(c, "Alpha.adf")) ? null : "config differs"; });
    string F1 = "K50 ", A = "Alpha.adf", B = "Second Disk.ADF", G1 = "Game One.adf", L1 = "I very long game name that goes on and on past sixty six characters (disk 1 of 2) v1.adf", L2 = L1.Replace("disk 1", "disk 2"), PK = "Pok\u00e9 \u00dcber.adf"; const string S = "|";
    string five = RET + DN + F1 + DN + F1 + DN + F1 + DN + F1 + L + alpha + F1; string all5 = G1 + S + L1 + S + L2 + S + PK + S + A;
    Ok("mark: 2 disks", std, alpha + F1 + DN + F1 + F10, A + S + B); Ok("mark: 2 disks, chosen in the opposite order", std, alpha + DN + F1 + UP + F1 + F10, B + S + A);
    Ok("mark: 1 disk, F10 pressed on another one", std, alpha + F1 + DN + F10, A); Ok("mark: Fire pressed on an unmarked disk", std, alpha + F1 + DN + F1 + UP + "FIRE", A + S + B);
    Ok("mark: F10 pressed on a folder", std, alpha + F1 + DN + F1 + UP + UP + UP + F10, A + S + B);
    Ok("mark: 5 disks from two folders", std, five + F10, all5); Ok("mark: 5 disks from four folders", std, RET + RET + DN + F1 + L + DN + F1 + L + DN + RET + F1 + L + alpha + F1 + DN + F1 + F10, "Small.adf|" + G1 + "|Demo.v1.2.adf|" + A + S + B);
    Ok("mark: a 6th disk is refused", std, five + DN + F1 + F10, all5); Ok("mark: first of three removed, rest move up", std, five.Substring(0, five.IndexOf(L)) + "K3D " + DN + F1 + F10, L1 + S + L2 + S + PK);
    Ok("mark: removed and marked again goes last", std, alpha + F1 + DN + F1 + UP + F1 + F1 + F10, B + S + A); Ok("mark: all marks removed, F10 loads the highlighted disk", std, alpha + F1 + F1 + DN + F10, B);
    Ok("mark: rescan clears the marks", std, alpha + F1 + R_ + alpha + DN + F10, B); Ok("mark: folder ignored", std, F1 + alpha + F1 + DN + F1 + F10, A + S + B);
    Ok("mark: first and last file of a 61-file folder", new Opt { Many = 60, Spc = 1 }, DN + RET + F1 + "K1D " + F1 + F10, "Demo.v1.2.adf|Many 059.adf"); Ok("mark: FAT16", new Opt { Type = 16 }, five + F10, all5);
    Ok("mark: empty config as shipped", new Opt { Cfg = empty }, five + F10, all5); Ok("mark: 1000-slot table build gives the same result", std, five + F10, all5, 0x10000, null, "1000");
    foreach (int n in new[] { 2, 3 }) { int k = n; Ok("mark: 5 disks, damaged reads (1 in " + n + ")", std, five + F10, all5, 0x10000, c => c.G.Flaky = k); }
    for (int i = 0; i < 3; i++) { int k = i; Bad("mark: 5 disks, write " + (i + 1) + " is lost", clr(), five + F10, c => c.G.DropWrite = k, "Read-back does not match", k + 1, P); }
    Bad("mark: one of the disks is gone, its name is shown", std, RET + DN + F1 + L + alpha + F1 + DN + F1 + "HOOK " + F10, c => Hk(c, () => { uint l = c.V.Lba(2); var b = c.V.Disk.Read(l); for (int i = 0; i < 512; i += 32) if (Volume.G16(b, i + 26) == (c.F[A].Cluster & 0xFFFF) && b[i + 11] == 0x20) b[i] = 0xE5; c.V.Disk.Write(l, b); }), "ADF not found", 0, "Alpha");
    Bad("mark: second folder unreadable", std, alpha + F1 + UP + UP + RET + DN + F1 + "HOOK " + F10, c => Hk(c, () => c.G.BadReadLba = c.V.Lba(c.D["games"])), "USB storage read error.", 0, N);
    Add("mark: still marked after a failed save, second try works", () => { var c = Make(clr()); c.G.DropWrite = 0; var a = Run("new", c, five + F10 + "FIRE " + F10, 0x10000, MAX * 2); if (a.Error != null) return a.Error; if (!a.Rebooted) return "no reboot"; return c.V.ReadFile(c.G.Cfg, c.V.Disk).SequenceEqual(Expected(c, all5)) ? null : "config differs"; });
    Action<string, string, string, string> look = (t, keys, marks, status) => Add("mark, on screen: " + t, () => { var c = Make(std); var a = Run("new", c, keys + SN, 0x10000, MAX); if (a.Error != null) return a.Error; if (a.Marks.Trim() != marks) return "marks " + a.Marks; if (marks != "" && a.MarkColor != 0xFF0) return "not yellow"; if (!a.Snaps.Last()[24].Contains(status)) return a.Snaps.Last()[24]; return c.G.RawWrites == 0 ? null : "wrote"; });
    look("numbers in the order chosen", alpha + DN + F1 + UP + F1, "5:8=2 6:8=1", "F10: load the marked disks in slots 1-2"); look("numbers move up", alpha + F1 + DN + F1 + UP + F1, "6:8=1", "load the marked disk in slot 1");
    look("kept when coming back to a folder", alpha + F1 + UP + UP + RET + L, "5:8=1", "marked disk"); look("not shown in another folder", alpha + F1 + UP + UP + RET, "", "marked disk"); look("message for a folder", F1, "", "F1 marks disks, not folders."); look("message for a 6th disk", five + DN + F1, "5:8=5", "5 disks are already marked");
    look("cleared by a rescan", alpha + F1 + R_, "", "RETURN to open");
    foreach (int n in new[] { 1, 399, 500, 501, 998 }) { int k = n; string want = n + (n == 1 ? " entry" : " entries") + " in current folder";
      Add("folder with " + n + " items: line under the title", () => { var c = Make(new Opt { Many = k - 1 }); var a = Run("new", c, DN + RET + SN + "K1D " + SN + L + DN + RET + SN, 0x10000, MAX); if (a.Error != null) return a.Error; foreach (int z in new[] { 0, 2 }) if (a.Snaps[z][1].Trim() != want) return "screen " + z + ": " + a.Snaps[z][1]; string end = k == 1 ? "Demo.v1.2" : "Many " + (k - 2).ToString("000"); return !a.Snaps[1].Any(s => s.EndsWith(end)) || !a.Snaps[1][24].Contains("/ " + k) ? "last item: " + a.Snaps[1][24] : a.Reads > 0 && c.G.RawWrites == 0 ? null : "wrote"; }); }
    Ok("folder with 600 items, last one", new Opt { Many = 599 }, DN + RET + "K1D " + F10, "Many 598.adf"); Ok("mark: first and last of 600", new Opt { Many = 599 }, DN + RET + F1 + "K1D " + F1 + F10, "Demo.v1.2.adf|Many 598.adf");
    // Large folders. zz is the third entry of the root folder, zzz the fourth.
    string Z = DN + DN + RET, ZZ = DN + DN + DN + RET;
    Action<string, Func<Opt>, int> big = (t, mk, n) => Add("large folder: " + t, () => { var o = mk(); var c = Make(o); var a = Run("new", c, SN + Z + SN + "K1D " + SN, 0x10000, MAX * 4); if (a.Error != null) return a.Error; string w = Whole(c, a, o.Extra, n); if (w != null) return w; if (a.Snaps[1][1].Trim() != n + " entries in current folder") return a.Snaps[1][1]; if (!a.Snaps[2][24].Contains(n + " / " + n)) return a.Snaps[2][24]; if (c.G.RawWrites != 0) return "wrote"; double sec = (a.SnapAt[1] - a.SnapAt[0]) / 7093790.0; return o.Extra.Length > 3000 && sec > 60 * o.Extra.Length / 3238.0 ? "takes " + sec + " s" : "INFO " + sec.ToString("0", System.Globalization.CultureInfo.InvariantCulture) + " s to read and sort"; });
    big("3238 items on a 512 KB Amiga", () => new Opt { Spc = 32, Extra = Big("S", 3238, 1, false) }, 3238); big("3238 items, not sorted on the stick", () => new Opt { Spc = 32, Extra = Big("S", 3238, 2, true) }, 3238);
    big("3238 items with a 512 KB expansion", () => new Opt { Spc = 32, Expansion = true, Extra = Big("S", 3238, 3, false) }, 3238); big("6000 items with a 512 KB expansion", () => new Opt { Spc = 32, Expansion = true, Extra = Big("T", 6000, 4, false) }, 6000);
    foreach (int sp in new[] { 1, 2, 4, 8, 16, 64 }) { int k = sp; big("1000 items, FAT32, " + k + " sectors per cluster", () => new Opt { Spc = k, Extra = Big("C", 1000, k, true) }, 1000); }
    foreach (int sp in new[] { 1, 4, 8, 32 }) { int k = sp; big("700 items, FAT16, " + k + " sectors per cluster", () => new Opt { Type = 16, Spc = k, Extra = Big("C", 700, k, true) }, 700); big("700 items, folder in pieces, " + k + " sectors per cluster", () => new Opt { Spc = k, DirGap = 5, Mbr = false, Extra = Big("C", 700, k + 50, false) }, 700); }
    foreach (int ms in new[] { 5, 50, 300 }) { int k = ms; Add("large folder: Gotek needs " + ms + " ms per command", () => { var c = Make(new Opt { Extra = Big("C", 300, k, true) }); c.G.CmdDelay = k * 7094L; var a = Run("new", c, Z, 0x10000, MAX * 4); return a.Error ?? Whole(c, a, c.O.Extra, 300); }); }
    foreach (int fl in new[] { 2, 3, 7 }) { int k = fl; Add("large folder: every " + k + "th read damaged", () => { var c = Make(new Opt { Extra = Big("C", 700, k, true) }); c.G.Flaky = k; var a = Run("new", c, Z, 0x10000, MAX * 4); return a.Error ?? Whole(c, a, c.O.Extra, 700); }); }
    Add("large folder: a command is lost while reading ahead", () => { for (int q = 6; q < 12; q++) { var c = Make(new Opt { Extra = Big("C", 300, q, true) }); c.G.LoseCommand = q; var a = Run("new", c, Z, 0x10000, MAX * 4); string w = a.Error ?? Whole(c, a, c.O.Extra, 300); if (w != null) return "command " + q + ": " + w; if (c.G.LoseCommand >= 0) return "not reached"; } return null; });
    Add("large folder: unreadable sector, then retry", () => { var c = Make(new Opt { Extra = Big("C", 700, 9, true) }); c.G.BadReadLba = c.V.Lba(c.V.GetFat(c.V.GetFat(c.D["extra"]))) + 3; c.Hook = () => c.G.BadReadLba = 0xFFFFFFFF; var a = Run("new", c, Z + SN + "HOOK FIRE " + SN, 0x10000, MAX * 4); if (a.Error != null) return a.Error; if (!a.Snaps[0].Any(q => q.Contains("USB storage read error"))) return "no error shown"; return Whole(c, a, c.O.Extra, 700); });
    Add("large folder: the disk loaded is the highlighted one", () => { foreach (int down in new[] { 0, 1, 57, 169 }) { var ex = Big("S", 3238, 5, true); var c = Make(new Opt { Spc = 32, Extra = ex }); var p = Run("new", c, Z, 0x10000, MAX * 4); if (p.Error != null) return p.Error; uint cl = (uint)p.Listing()[down * 19][1]; string f = ex.First(q => c.F[q].Cluster == cl); Card c2; Amiga a2; string w = Good("new", new Opt { Spc = 32, Extra = ex }, Z + string.Concat(Enumerable.Repeat("K1F ", down)) + F10, f, 0x10000, null, out c2, out a2); if (w != null) return down + ": " + w; } return null; });
    // Memory: 512 KB holds one of these folders, not both
    Add("memory: two large folders in turn, parent folder kept", () => { var c = Make(new Opt { Spc = 32, Extra = Big("S", 3238, 6, false), Extra2 = Big("B", 2117, 7, false) }); var a = Run("new", c, Z + L + SN + ZZ + SN + L + SN + Z + SN, 0x10000, MAX * 8); if (a.Error != null) return a.Error; string got = string.Join(" ", a.Snaps.Select(q => q[1].Trim().Split(' ')[0])); if (got != "6 2117 6 3238") return got; for (int z = 0; z < 3; z += 2) if (!a.Snaps[z].Any(q => q.EndsWith("DIR   zzz"))) return "parent " + z; return Whole(c, a, c.O.Extra, 3238); });
    Add("memory: with an expansion both stay, no second read", () => { var c = Make(new Opt { Spc = 32, Expansion = true, Extra = Big("S", 3238, 6, false), Extra2 = Big("B", 2117, 7, false) }); var a = Run("new", c, Z + L + ZZ + L + SN + Z + SN, 0x10000, MAX * 8); if (a.Error != null) return a.Error; double t = (a.SnapAt[1] - a.SnapAt[0]) / 7093790.0; return t > 2 ? "read again, " + t + " s" : Whole(c, a, c.O.Extra, 3238); });
    foreach (uint fr in new uint[] { 3000, 20000, 60000, 60008, 100000 }) { uint k = fr; Add("memory: full with " + k + " bytes", () => { var c = Make(new Opt { Free = k, Extra = Big("C", 1500, 8, true) }); var a = Run("new", c, Z + SN + "K1D " + SN + L + SN, 0x10000, MAX * 4); if (a.Error != null) return a.Error; int n = int.Parse(a.Snaps[0][1].Trim().Split(' ')[0]); if (n < k / 110 - 2 || a.Snaps[0][1].Trim() != n + " of 1500 entries shown (memory full). Split this folder to see the rest.") return a.Snaps[0][1]; if (!a.Snaps[1][24].Contains(n + " / " + n)) return a.Snaps[1][24]; if (a.Snaps[2][1].Trim() != "5 entries in current folder") return a.Snaps[2][1]; var a2 = Run("new", Make(c.O), Z, 0x10000, MAX * 4); string w = a2.Error ?? Whole(c, a2, c.O.Extra, n); return w ?? "INFO " + n + " items fit"; }); }
    Ok("memory: full, last one shown can be loaded", new Opt { Free = 3000, Many = 400 }, DN + RET + DN + DN + F10, "Many 001.adf");
    Add("memory: none at all", () => { var a = Run("new", Make(new Opt { Free = 0 }), SN + DN + RET + F10 + F1 + SN, 0x10000, MAX); return a.Error ?? (a.Snaps[1].Any(q => q.Contains("Not enough memory to list this folder.")) ? null : string.Join("\n", a.Snaps[1])); });
    Add("empty folder: message, and back", () => { var a = Run("new", Make(new Opt { Extra = new string[0] }), DN + DN + RET + SN + F1 + F10 + RET + DN + L + SN, 0x10000, MAX); return a.Error ?? (a.Snaps[0].Any(q => q.Contains("This folder contains no supported entries.")) && a.Snaps[0][24].Trim() == "" && a.Snaps[1][1].Trim() == "5 entries in current folder" ? null : string.Join("\n", a.Snaps[0])); });
    Add("memory: nine folders in turn, first one again", () => { string k = ""; for (int i = 0; i < 9; i++) k += Z + string.Concat(Enumerable.Repeat(DN, i)) + RET + L + L; var a = Run("new", Make(new Opt { Extra = Enumerable.Range(1, 9).Select(i => "dir" + i + "/").ToArray() }), k + SN + Z + SN, 0x10000, MAX * 4); return a.Error ?? (a.Snaps[0][1].Trim() == "5 entries in current folder" && a.Snaps[1][1].Trim() == "9 entries in current folder" && a.Snaps[1][3].EndsWith("dir1") ? null : a.Snaps[1][1]); });
    Add("folder warning is still there after a failed launch, gone in the parent", () => { var c = Make(new Opt { Many = 599, Free = 9000 }); c.Hook = () => c.G.Dead = !c.G.Dead; var a = Run("new", c, DN + RET + "HOOK " + F10 + SN + "FIRE " + SN + "HOOK " + L + SN, 0x10000, MAX * 2); if (a.Error != null) return a.Error; if (!a.Snaps[0].Any(q => q.Contains("did not respond"))) return "no error"; if (!a.Snaps[1][1].Contains(" of 600 entries shown (memory full)")) return a.Snaps[1][1]; return a.Snaps[2][1].Trim() == "4 entries in current folder" ? null : a.Snaps[2][1]; });
    foreach (string close in new[] { "K54 ", "FIRE ", RET }) { string k = close; Add("credits: open with F5, close with " + (k == RET ? "RETURN" : k == "FIRE " ? "Fire" : "F5"), () => { var c = Make(std); var a = Run("new", c, alpha + F1 + DN + F1 + SN + "K54 " + F10 + SN + k + SN, 0x10000, MAX); if (a.Error != null) return a.Error; if (a.Rebooted || c.G.RawWrites > 0) return "acted on a key"; string s = string.Join("\n", a.Snaps[1]);
      foreach (var w in new[] { "OlivierS.", "sohappy/Gotek-Menu-for-Amiga-1000", "Keir Fraser", "Jean-Francois DEL NERO", "Ultra-Embedded.com", "Daniel Hepper", "GPL v2 or later", "MIT licence" }) if (!s.Contains(w)) return "missing " + w; if (s.Contains("Alpha")) return "list still shown"; for (int r = 0; r < 25; r++) if (a.Snaps[0][r] != a.Snaps[2][r]) return "row " + r + " differs after closing: " + a.Snaps[2][r]; return a.Marks.Trim() == "5:8=1 6:8=2" ? null : a.Marks; }); }
    Ok("credits: marked disks load after closing", std, alpha + F1 + DN + F1 + "K54 K54 " + F10, A + S + B); Ok("credits: opened in a folder, then F10", std, RET + DN + "K54 FIRE " + F10, G1);
    // Sorting. The folder zz is the third entry of the root folder.
    string LN = "Name that is much longer than the sixty six characters shown on screen "; string zz = DN + DN + RET;
    Func<string[], int, string> rows = (sc, n) => string.Join("|", sc.Skip(3).Take(n).Select(q => q.Length > 10 ? q.Substring(4, 3) + ":" + q.Substring(10).TrimEnd() : ""));
    Add("sort: names, capitals, numbers, folders first", () => { var ex = new[] { "zeta.adf", "Disk 10.adf", "I/", "beta.adf", "Disk 2.adf", "Alpha.adf", "b/", "10 Pin.adf", "Disk 1.adf", "A/", "2 Fast.adf", "BETA 2.adf", "Disk 02 b.adf", "Under_score.adf" }; var c = Make(new Opt { Extra = ex }); var a = Run("new", c, zz + SN, 0x10000, MAX); if (a.Error != null) return a.Error;
      string want = "DIR:A|DIR:b|DIR:I|---:2 Fast|---:10 Pin|---:Alpha|---:beta|---:BETA 2|---:Disk 1|---:Disk 2|---:Disk 02 b|---:Disk 10|---:Under score|---:zeta", got = rows(a.Snaps[0], 14); return got == want ? null : got; });
    Ok("sort: the highlighted disk is the one loaded", new Opt { Extra = new[] { "zeta.adf", "beta.adf", "I/", "alpha.adf" } }, zz + DN + DN + F10, "beta.adf"); Ok("sort: folder opens the right one", new Opt { Extra = new[] { "zeta.adf", "beta.adf" } }, zz + L + RET + DN + F10, G1);
    Ok("sort: marks in name order", new Opt { Extra = new[] { "Set (Disk 10 of 10).adf", "Set (Disk 9 of 10).adf", "Set (Disk 1 of 10).adf" } }, zz + F1 + DN + F1 + DN + F1 + F10, "Set (Disk 1 of 10).adf|Set (Disk 9 of 10).adf|Set (Disk 10 of 10).adf");
    Ok("sort: very long names, disk number not visible", new Opt { Extra = new[] { LN + "(Disk 3 of 3).adf", LN + "(Disk 1 of 3).adf", LN + "(Disk 2 of 3).adf" } }, zz + F1 + DN + F1 + DN + F1 + F10, LN + "(Disk 1 of 3).adf|" + LN + "(Disk 2 of 3).adf|" + LN + "(Disk 3 of 3).adf");
    for (int seed = 1; seed <= 3; seed++) { int k = seed, cnt = new[] { 500, 499, 257 }[seed - 1]; Add("sort: " + cnt + " shuffled names, first, last and time", () => { var rnd = new Random(k); var ex = Enumerable.Range(0, cnt).Select(i => "Commodore Game Title " + i + " (1991)(Publisher)[cr].adf").OrderBy(q => rnd.Next()).ToArray(); Func<string[], Amiga> go = e => Run("new", Make(new Opt { Extra = e }), zz + SN + "K1D " + SN, 0x10000, MAX);
      var a = go(ex); var b = go(ex.OrderBy(q => int.Parse(q.Split(' ')[3])).ToArray()); if (a.Error != null || b.Error != null) return a.Error + b.Error; for (int z = 0; z < 2; z++) for (int q = 0; q < 19; q++) { int id = z == 0 ? q : cnt - 19 + q; if (!a.Snaps[z][3 + q].Contains("Title " + id + " (")) return "row " + q + ": " + a.Snaps[z][3 + q]; }
      double t = (a.SnapAt[0] - b.SnapAt[0]) / 7093790.0; return t > 3 ? "sorting takes " + t + " s" : "INFO " + t.ToString("0.0", System.Globalization.CultureInfo.InvariantCulture) + " s more than for a sorted folder"; }); }
    // PgUp is keypad 9 (3F), PgDn is keypad 3 (1F)
    Add("page: down and up through 61 entries", () => { var c = Make(new Opt { Many = 60 }); string D = "K1F ", U = "K3F "; var a = Run("new", c, DN + RET + DN + DN + SN + D + SN + D + SN + D + SN + D + SN + U + SN + U + SN + U + SN + U + SN + U + SN, 0x10000, MAX); if (a.Error != null) return a.Error;
      string got = string.Join(" ", a.Snaps.Select(s => { int r = Enumerable.Range(3, 19).First(q => s[q].Length > 2 && s[q][2] != ' '); return s[24].Trim().Split(' ')[1] + "/" + (r - 3); })); return got == "3/2 22/2 41/2 60/17 61/18 42/18 23/18 4/3 1/0 1/0" ? null : got; });
    Add("page: a folder shorter than one screen", () => { var a = Run("new", Make(std), "K1F " + SN + "K1F " + SN + "K3F " + SN, 0x10000, MAX); if (a.Error != null) return a.Error; string got = string.Join(" ", a.Snaps.Select(s => s[24].Trim().Split(' ')[1])); return got == "4 4 1" && a.Snaps[2][1].Contains("4 entries") ? null : got; });
    Ok("page: load after PgDn", new Opt { Many = 60 }, DN + RET + "K1F K1F K3F " + F10, "Many 018.adf"); Ok("page: PgUp no longer leaves the folder", std, RET + DN + "K3F " + DN + F10, G1);
    Add("mark: time for 5 disks", () => { Card c; Amiga a; var r = Good("new", std, five + F10, all5, 0x10000, null, out c, out a); return r ?? "INFO " + ((a.RebootAt - a.KeyAt) / 7093790.0).ToString("0.0", System.Globalization.CultureInfo.InvariantCulture) + " s from key to reboot"; });
    Add("timing and stack", () => { Card c; Amiga a; var r = Good("new", std, RET + DN + F10, "Game One.adf", 0x10000, null, out c, out a); return r ?? "INFO stack " + a.StackUsed + " of 8192 bytes, " + ((a.RebootAt - a.LeftDaAt) / 7093790.0).ToString("0.0", System.Globalization.CultureInfo.InvariantCulture) + " s between leaving the Direct Access track and reboot, " + ((a.RebootAt - a.KeyAt) / 7093790.0).ToString("0.0", System.Globalization.CultureInfo.InvariantCulture) + " s from key to reboot"; });
  }
}
