// Model of the parts of FlashFloppy 3.41 the program talks to, written from
// src/image/da.c and hxc_cfg_update() in src/main.c, plus a sparse disk and an
// image builder. All data is in memory or in files made by the tests.
using System; using System.Collections.Generic; using System.Text;
public class SparseDisk {
  public Dictionary<uint, byte[]> S = new Dictionary<uint, byte[]>();
  public byte[] Read(uint l) { byte[] b; return S.TryGetValue(l, out b) ? (byte[])b.Clone() : new byte[512]; }
  public void Write(uint l, byte[] d) { S[l] = (byte[])d.Clone(); }
  public SparseDisk Copy() { var n = new SparseDisk(); foreach (var k in S) n.S[k.Key] = (byte[])k.Value.Clone(); return n; }
  public static bool Eq(byte[] a, byte[] b) { for (int i = 0; i < 512; i++) if (a[i] != b[i]) return false; return true; }
  public List<uint> Diff(SparseDisk o) { var r = new List<uint>(); var ks = new HashSet<uint>(S.Keys); ks.UnionWith(o.S.Keys); foreach (var k in ks) if (!Eq(Read(k), o.Read(k))) r.Add(k); r.Sort(); return r; }
}
public class Entry { public string Name, Short; public byte Attr = 0x20; public uint Cluster, Size; }
public class Volume {
  public SparseDisk Disk = new SparseDisk();
  public uint Start, FatStart, FatSz, RootStart, RootSecs, DataStart, Total, Clusters, Next = 3; public int Spc, Type, NFats = 2; public byte[] Map; public uint DirGap;
  public Dictionary<uint, List<Entry>> Dirs = new Dictionary<uint, List<Entry>>();
  static void P16(byte[] b, int o, uint v) { b[o] = (byte)v; b[o + 1] = (byte)(v >> 8); }
  static void P32(byte[] b, int o, uint v) { P16(b, o, v & 0xFFFF); P16(b, o + 2, v >> 16); }
  public static uint G16(byte[] b, int o) { return (uint)(b[o] | b[o + 1] << 8); }
  public static uint G32(byte[] b, int o) { return G16(b, o) | G16(b, o + 2) << 16; }
  public Volume(int type, int spc, bool mbr, uint clusters) {
    Type = type; Spc = spc; Clusters = clusters; Start = mbr ? 2048u : 0; uint rsv = type == 32 ? 32u : 4u; int esz = type == 32 ? 4 : 2;
    FatSz = (uint)(((clusters + 2) * esz + 511) / 512); RootSecs = type == 32 ? 0u : 32u; FatStart = Start + rsv; RootStart = FatStart + 2 * FatSz; DataStart = RootStart + RootSecs; Total = DataStart - Start + clusters * (uint)spc;
    var b = new byte[512]; b[0] = 0xEB; b[1] = 0x58; b[2] = 0x90; Encoding.ASCII.GetBytes("MSDOS5.0").CopyTo(b, 3); P16(b, 11, 512); b[13] = (byte)spc; P16(b, 14, rsv); b[16] = 2; b[21] = 0xF8; P32(b, 32, Total); b[510] = 0x55; b[511] = 0xAA;
    if (type == 32) { P32(b, 36, FatSz); P32(b, 44, 2); P16(b, 48, 1); P16(b, 50, 6); } else { P16(b, 17, 512); P16(b, 22, FatSz); }
    Disk.Write(Start, b);
    if (mbr) { var m = new byte[512]; m[450] = (byte)(type == 32 ? 0x0C : 0x06); P32(m, 454, Start); P32(m, 458, Total); m[510] = 0x55; m[511] = 0xAA; Disk.Write(0, m); }
    if (type == 32) SetFat(2, 0x0FFFFFFF); Dirs[0] = new List<Entry>();
  }
  public void SetFat(uint c, uint v) {
    for (uint f = 0; f < 2; f++) { uint o = c * (uint)(Type == 32 ? 4 : 2); uint l = FatStart + f * FatSz + o / 512; var b = Disk.Read(l); if (Type == 32) P32(b, (int)(o % 512), v); else P16(b, (int)(o % 512), v & 0xFFFF); Disk.Write(l, b); }
  }
  public uint GetFat(uint c) { uint o = c * (uint)(Type == 32 ? 4 : 2); var b = Disk.Read(FatStart + o / 512); return Type == 32 ? G32(b, (int)(o % 512)) & 0x0FFFFFFF : G16(b, (int)(o % 512)); }
  public uint Lba(uint c) { return DataStart + (c - 2) * (uint)Spc; }
  uint Eoc { get { return Type == 32 ? 0x0FFFFFFFu : 0xFFFFu; } }
  public uint[] Alloc(uint n, uint gap) { var r = new uint[n]; for (uint i = 0; i < n; i++) { r[i] = Next++; Next += gap; } for (uint i = 0; i < n; i++) SetFat(r[i], i + 1 < n ? r[i + 1] : Eoc); return r; }
  public Entry AddFile(uint dir, string name, uint size, byte[] data, uint gap) {
    uint cb = (uint)Spc * 512; uint[] c = Alloc((size + cb - 1) / cb, gap); var e = new Entry { Name = name, Cluster = c[0], Size = size }; Dirs[dir].Add(e);
    if (data != null) for (uint i = 0; i * 512 < size; i++) { var s = new byte[512]; Array.Copy(data, i * 512, s, 0, Math.Min(512, data.Length - i * 512)); Disk.Write(Lba(c[i / Spc]) + i % (uint)Spc, s); }
    else { var s = new byte[512]; for (int i = 0; i < 512; i++) s[i] = (byte)(c[0] * 7 + i); Disk.Write(Lba(c[0]), s); }
    return e;
  }
  public uint AddDir(uint parent, string name, uint clusters) { uint[] c = Alloc(clusters, 1); Dirs[parent].Add(new Entry { Name = name, Attr = 0x10, Cluster = c[0] }); Dirs[c[0]] = new List<Entry>(); return c[0]; }
  public void Flush() { // write all directories
    foreach (var d in Dirs) {
      var o = new List<byte>(); int n = 0;
      if (d.Key != 0) { o.AddRange(Sfn(".          ", 0x10, d.Key, 0)); o.AddRange(Sfn("..         ", 0x10, 0, 0)); } else o.AddRange(Sfn("TESTCARD   ", 0x08, 0, 0));
      foreach (var e in d.Value) {
        string s = (e.Short ?? "F" + (d.Key % 1000).ToString("000") + (n % 1000).ToString("000") + "~").PadRight(8).Substring(0, 8); int dot = e.Name.LastIndexOf('.'); s += e.Attr == 0x10 || dot < 0 ? "   " : e.Name.Substring(dot + 1).ToUpper().PadRight(3).Substring(0, 3); n++;
        if (e.Name != "HXCSDFE.CFG") {
          byte sum = 0; foreach (char ch in s) sum = (byte)(((sum & 1) << 7) + (sum >> 1) + ch); int cnt = (e.Name.Length + 12) / 13;
          for (int i = cnt; i > 0; i--) { var b = new byte[32]; b[0] = (byte)(i | (i == cnt ? 0x40 : 0)); b[11] = 0x0F; b[13] = sum; int[] off = { 1, 3, 5, 7, 9, 14, 16, 18, 20, 22, 24, 28, 30 }; for (int k = 0; k < 13; k++) { int p = (i - 1) * 13 + k; P16(b, off[k], p < e.Name.Length ? e.Name[p] : p == e.Name.Length ? 0u : 0xFFFFu); } o.AddRange(b); }
        } else s = "HXCSDFE CFG";
        o.AddRange(Sfn(s, e.Attr, e.Cluster, e.Size));
      }
      var all = o.ToArray(); uint c = d.Key == 0 && Type == 32 ? 2 : d.Key; int pos = 0; uint sec = 0;
      while (pos < all.Length) {
        var s = new byte[512]; Array.Copy(all, pos, s, 0, Math.Min(512, all.Length - pos)); pos += 512;
        if (c == 0) { if (sec >= RootSecs) throw new Exception("root full"); Disk.Write(RootStart + sec, s); sec++; }
        else { if (sec == Spc) { uint nx = GetFat(c); if (nx >= (Eoc & ~7u)) { nx = Alloc(1, DirGap)[0]; SetFat(c, nx); } c = nx; sec = 0; } Disk.Write(Lba(c) + sec, s); sec++; }
      }
    }
  }
  static byte[] Sfn(string n, byte attr, uint c, uint size) { var b = new byte[32]; for (int i = 0; i < 11; i++) b[i] = (byte)n[i]; b[11] = attr; P16(b, 20, c >> 16); P16(b, 26, c & 0xFFFF); P32(b, 28, size); return b; }
  public byte[] ReadFile(Entry e, SparseDisk d) { var r = new byte[(e.Size + 511) / 512 * 512]; uint c = e.Cluster; for (uint i = 0; i * 512 < e.Size; i++) { if (i > 0 && i % Spc == 0) c = GetFat(c); d.Read(Lba(c) + i % (uint)Spc).CopyTo(r, i * 512); } return r; }
}
public class Gotek {
  public Volume Vol; public Entry Cfg; public SparseDisk Disk { get { return Vol.Disk; } }
  public int Cyl; public bool InDa; uint lba; byte cmdCnt, wrCnt, lastStatus; bool lbaSet; byte nrSec = 8;
  public int DataWrites, BadSectors, OutOfBounds, Commands; public List<uint> WriteLog = new List<uint>();
  // Fault injection. -1 = off. Write numbers count from 0.
  public int DropWrite = -1, CorruptWrite = -1, HangWrite = -1, IgnoreSetLbaAfterWrite = -1; public uint BadReadLba = 0xFFFFFFFF; public bool Dead; public long WriteDelay, CmdDelay;
  public byte StartCmd, StartWr; public int Flaky; int trackNo; // Flaky: every n-th read has a damaged sector
  public int RawWrites, LoseCommand = -1; // LoseCommand: this command never arrives
  public string Mounted = "AUTOBOOT.HFE"; public uint MountedCluster, MountedSize; public int Remounts;
  class Op { public long At; public byte[] Data; public uint Sect; } List<Op> queue = new List<Op>(); long busy;
  public static ushort Crc(byte[] d, int o, int n, ushort c) { for (int i = 0; i < n; i++) { c ^= (ushort)(d[o + i] << 8); for (int j = 0; j < 8; j++) c = (ushort)((c & 0x8000) != 0 ? (c << 1) ^ 0x1021 : c << 1); } return c; }
  public void Step(bool inward, long now) {
    Drain(long.MaxValue); int o = Cyl; if (inward) { if (Cyl < 255) Cyl++; } else if (Cyl > 0) Cyl--;
    if (o < 255 && Cyl == 255) { InDa = true; lba = 0; cmdCnt = StartCmd; wrCnt = StartWr; lastStatus = 0; lbaSet = false; nrSec = 8; }
    if (o == 255 && Cyl < 255) { InDa = false; Remount(); }
  }
  void Remount() { // hxc_cfg_update(CFG_READ_SLOT_NR), V2 slot mode
    Remounts++; Mounted = "?"; MountedCluster = 0; if (Cfg == null) { Mounted = "native"; return; }
    var c = Vol.ReadFile(Cfg, Disk); if (Encoding.ASCII.GetString(c, 0, 10) != "HXCFECFGV2") { Mounted = "BAD SIGNATURE"; return; }
    uint slot = Volume.G32(c, 0x50); if (c[0x1F] != 0) { Mounted = "index mode"; return; } if (slot == 0) { Mounted = "AUTOBOOT.HFE"; return; }
    uint map = Volume.G32(c, 0x40) * 512; if ((c[map + slot / 8] & (0x80 >> (int)(slot & 7))) == 0) { Mounted = "invalid slot"; return; }
    uint p = Volume.G32(c, 0x48) * 512 + slot * 64 * Volume.G32(c, 0x4C); int n = 0; while (n < 51 && c[p + 12 + n] != 0) n++;
    Mounted = Encoding.GetEncoding(28591).GetString(c, (int)p + 12, n) + "|" + Encoding.ASCII.GetString(c, (int)p, 3).ToLower(); MountedCluster = Volume.G32(c, (int)p + 4); MountedSize = Volume.G32(c, (int)p + 8);
  }
  static ushort Mfm(byte b, ref int prev) { int w = 0; for (int i = 7; i >= 0; i--) { int d = (b >> i) & 1; w = w << 2 | ((prev | d) == 0 ? 2 : 0) | d; prev = d; } return (ushort)w; }
  public ushort[] Track(long now) {
    Drain(now); trackNo++; int hurt = Flaky > 0 && trackNo % Flaky == 0 ? trackNo / Flaky % 9 : -1; var t = new List<ushort>(6260); int pr = 0;
    Action<byte, int> g = (b, n) => { while (n-- > 0) t.Add(Mfm(b, ref pr)); }; Action sync = () => { for (int i = 0; i < 3; i++) t.Add(0x4489); pr = 1; };
    g(0x4E, 80); g(0, 12); for (int i = 0; i < 3; i++) t.Add(0x5224); pr = 0; g(0xFC, 1); g(0x4E, 50);
    for (int s = 0; s <= nrSec; s++) {
      g(0, 12); sync(); byte[] id = { 0xA1, 0xA1, 0xA1, 0xFE, 255, 0, (byte)s, 2 }; for (int i = 3; i < 8; i++) g(id[i], 1); ushort c = Crc(id, 0, 8, 0xFFFF); g((byte)(c >> 8), 1); g((byte)c, 1); g(0x4E, 22);
      byte[] d; if (s == 0) { d = new byte[512]; Encoding.ASCII.GetBytes("HxCFEDA").CopyTo(d, 0); Encoding.ASCII.GetBytes("FF-3.41").CopyTo(d, 8); for (int i = 0; i < 4; i++) d[20 + i] = (byte)(lba >> (8 * i)); d[24] = cmdCnt; d[25] = 1; d[26] = wrCnt; d[27] = lastStatus; d[33] = nrSec; }
      else d = Disk.Read(lba + (uint)s - 1);
      g(0, 12); sync(); g(0xFB, 1); byte[] h = { 0xA1, 0xA1, 0xA1, 0xFB }; c = Crc(d, 0, 512, Crc(h, 0, 4, 0xFFFF)); if (s > 0 && lba + (uint)s - 1 == BadReadLba) c ^= 0x55; if (s == hurt) c ^= 0x100; foreach (byte b in d) g(b, 1); g((byte)(c >> 8), 1); g((byte)c, 1); g(0x4E, 84);
    }
    g(0x4E, 192); return t.ToArray();
  }
  static byte Bin(ushort w) { int b = 0; for (int i = 7; i >= 0; i--) b = b << 1 | (w >> (2 * i)) & 1; return (byte)b; }
  public bool Hang() { return HangWrite >= 0 && RawWrites == HangWrite; }
  public void WriteTrack(ushort[] w, long now) { // mfm_write_track()
    int c = 0, p = w.Length;
    while (p - c > 128) {
      int sc = c; if (w[c++] != 0x4489) continue; byte x = Bin(w[c]); if (x == 0xA1) continue; c++; uint sect; ushort crc;
      if (x == 1) { sect = Bin(w[c++]); crc = Crc(new byte[] { 0xA1, 0xA1, 0xA1, 1, (byte)sect }, 0, 5, 0xFFFF); } else continue;
      if (p - c < 514) return; var d = new byte[514]; for (int i = 0; i < 514; i++) d[i] = Bin(w[c + i]); c += 514;
      if (Crc(d, 0, 514, crc) != 0 || sect > nrSec) { BadSectors++; continue; }
      if (sect != 0) RawWrites++;
      busy = Math.Max(busy, now) + (sect == 0 ? CmdDelay : WriteDelay); queue.Add(new Op { At = busy, Data = d, Sect = sect });
    }
  }
  public void Drain(long now) { while (queue.Count > 0 && queue[0].At <= now) { var o = queue[0]; queue.RemoveAt(0); Apply(o); } }
  void Apply(Op o) { // process_wdata()
    var d = new byte[512]; Array.Copy(o.Data, d, 512);
    if (o.Sect == 0) { if (LoseCommand == Commands) { LoseCommand = -1; return; }
      cmdCnt++; Commands++; lastStatus = 1; if (Encoding.ASCII.GetString(d, 0, 8) != "HxCFEDA\0") return;
      if (d[8] == 0) lastStatus = 0; else if (d[8] == 1) { lastStatus = 0; lbaSet = true; if (IgnoreSetLbaAfterWrite >= 0 && DataWrites >= IgnoreSetLbaAfterWrite) return; lba = Volume.G32(d, 9); nrSec = d[14] == 0 ? (byte)8 : d[14]; }
      return;
    }
    if (!lbaSet) return; uint l = lba + o.Sect - 1; if (l < Vol.Start || l >= Vol.Start + Vol.Total) { OutOfBounds++; return; }
    int n = DataWrites++; WriteLog.Add(l); if (n == DropWrite) return; if (n == CorruptWrite) d[100] ^= 0x10; wrCnt++; Disk.Write(l, d);
  }
}
