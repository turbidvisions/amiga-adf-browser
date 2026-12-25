// Minimal A500 around Cpu68000: boots the real ADF through its boot block and
// models DF0, disk DMA, beam position, keyboard and joystick fire.
using System; using System.Collections.Generic; using System.Text;
public class Amiga : IBus {
  public byte[] Ram = new byte[0x80000]; public Cpu68000 Cpu; public Gotek G; byte[] adf;
  // Memory left for the folder lists: the rest of the 512 KB, or a 512 KB expansion at C00000. Free limits its size.
  public uint Free = 0xFFFFFFFF, PoolAt, PoolLen; public bool Expansion; byte[] slow = new byte[0x80000];
  bool InPool(uint a, int s) { return PoolLen != 0 && a >= PoolAt && a + s <= PoolAt + PoolLen; }
  uint Largest() { return Math.Min(Free, Expansion ? 0x80000u : (uint)Ram.Length - Base - Alloc) & ~7u; }
  public uint Base, Alloc; bool booted; uint dskpt, cop; int intreq, adkcon, lastLen; byte prb = 0xFF, cra; bool motor;
  long dmaEnd = -1; bool dmaWrite; uint dmaPtr; int dmaWords; ushort[] dmaData; int dmaDone; long dmaFrom; public long KeyAt; public int Reads;
  public Dictionary<string, uint> Sym = new Dictionary<string, uint>(); public uint MinSp = 0xFFFFFFFF; public bool Rebooted; public int RebootCyl; public long LeftDaAt, RebootAt;
  // Input script: "K45" raw key, "FIRE", "SNAP"
  public List<long> SnapAt = new List<long>(); public Action Hook; public bool[] Cov; public Queue<string> Script = new Queue<string>(); public List<string[]> Snaps = new List<string[]>(); int polls; byte sdr; bool keyReady; int fire; bool done; int upKey = -1; public string Error;
  const uint EXEC = 0x2000; const long LINE = 454, WORD = 227; public int Dmas;
  public Amiga(byte[] a, string[] nm, Gotek g, uint loadAt) {
    adf = a; G = g; Base = loadAt; Cpu = new Cpu68000(this); foreach (var l in nm) { var p = l.Trim().Split(' '); if (p.Length == 3) Sym[p[2]] = Convert.ToUInt32(p[0], 16); }
    P32(4, EXEC); P16(EXEC - 30, 0x4ED5); Array.Copy(adf, 0, Ram, 0x5000, 1024); Cpu.A[1] = 0x6000; Cpu.A[6] = EXEC; Cpu.A[7] = 0x4000; Cpu.PC = 0x500C;
    uint s = 0; for (int i = 0; i < 1024; i += 4) { uint v = (uint)(adf[i] << 24 | adf[i + 1] << 16 | adf[i + 2] << 8 | adf[i + 3]); uint t = s + v; if (t < s) t++; s = t; } if (s != 0xFFFFFFFF) throw new Exception("boot block checksum");
  }
  void P16(uint a, uint v) { Ram[a] = (byte)(v >> 8); Ram[a + 1] = (byte)v; } void P32(uint a, uint v) { P16(a, v >> 16); P16(a + 2, v & 0xFFFF); }
  uint G16(uint a) { return (uint)(Ram[a] << 8 | Ram[a + 1]); } uint G32(uint a) { return G16(a) << 16 | G16(a + 2); }
  public uint Fetch(uint a) { if (a >= Ram.Length || (booted && !(a >= Base && a < Base + Alloc) && a != EXEC - 30)) throw new CpuFault("executing outside the program: " + a.ToString("X")); return G16(a); }
  void Check(uint a, int s, bool w) { if (InPool(a, s)) return; if (a + s > Ram.Length) throw new CpuFault("bad address " + a.ToString("X") + " pc " + Cpu.PC.ToString("X")); if (booted && !(a >= Base && a + s <= Base + Alloc) && (w || a != 4)) throw new CpuFault((w ? "write" : "read") + " outside the program: " + a.ToString("X") + " pc " + (Cpu.PC - Base).ToString("X")); }
  public uint Read(uint a, int s) {
    if (a >= 0xDFF000 && a < 0xDFF200) { if (s == 4) return Reg(a & 0x1FE) << 16 | Reg((a & 0x1FE) + 2); return Reg(a & 0x1FE); }
    switch (a) { case 0xBFE001: return Pra(); case 0xBFEC01: return sdr; case 0xBFED01: { uint v = keyReady ? 8u : 0; keyReady = false; Poll(); if (keyReady && v == 0) { v = 8; keyReady = false; } return v; } case 0xBFEE01: return cra; case 0xBFD100: return prb; }
    Check(a, s, false); if (dmaEnd >= 0 && !dmaWrite && a >= dmaPtr && a < dmaPtr + dmaWords * 2) Progress(); uint r = 0; if (a >= 0xC00000) { for (int i = 0; i < s; i++) r = r << 8 | slow[a - 0xC00000 + i]; return r; } for (int i = 0; i < s; i++) r = r << 8 | Ram[a + i]; return r;
  }
  uint Reg(uint r) {
    long line = (Cpu.Cycles / LINE) % 313; switch (r) { case 4: Cpu.Cycles += 90; return (uint)(line >> 8); case 6: return (uint)((line & 0xFF) << 8 | (Cpu.Cycles % LINE) / 2); case 0x0C: return 0; case 0x1E: Dma(); return (uint)intreq; }
    throw new CpuFault("unmodelled register read " + r.ToString("X"));
  }
  bool Sel { get { return (prb & 8) == 0; } }
  uint Pra() { uint v = 0xFF; if (Sel) { if (motor) v &= ~0x20u; if (G.Cyl == 0) v &= ~0x10u; } if (fire > 0) v &= ~0x80u; return v; }
  void Poll() { // called once per hw_input()
    polls++; if (fire > 0) { fire--; polls = 0; return; } if (polls < 6) return;
    if (upKey >= 0) { Send((byte)(upKey | 0x80)); upKey = -1; polls = 0; return; }
    if (Script.Count == 0) { if (polls > 40) done = true; return; }
    string c = Script.Dequeue(); polls = 0; if (c == "SNAP") { SnapAt.Add(Cpu.Cycles); Snaps.Add(Screen()); } else if (c == "HOOK") Hook(); else if (c == "FIRE") { fire = 4; KeyAt = Cpu.Cycles; } else { KeyAt = Cpu.Cycles; byte k = Convert.ToByte(c.Substring(1), 16); Send(k); upKey = k; }
  }
  void Send(byte k) { sdr = (byte)~(k << 1 | k >> 7); keyReady = true; }
  public void Write(uint a, uint v, int s) {
    if (a >= 0xDFF000 && a < 0xDFF200) { if (s == 4) { WReg(a & 0x1FE, v >> 16); WReg((a & 0x1FE) + 2, v & 0xFFFF); } else if (s == 2) WReg(a & 0x1FE, v); else throw new CpuFault("byte write to custom chip"); return; }
    if (a == 0xBFEE01) { cra = (byte)v; return; }
    if (a == 0xBFD100) {
      byte o = prb; prb = (byte)v; if ((o & 8) != 0 && Sel) motor = (prb & 0x80) == 0;
      if (Sel && (o & 1) != 0 && (prb & 1) == 0) { int c = G.Cyl; G.Step((prb & 2) == 0, Cpu.Cycles); if (c == 255 && G.Cyl < 255) LeftDaAt = Cpu.Cycles; } return;
    }
    Check(a, s, true); if (a >= 0xC00000) { for (int i = 0; i < s; i++) slow[a - 0xC00000 + i] = (byte)(v >> (8 * (s - 1 - i))); return; } for (int i = 0; i < s; i++) Ram[a + i] = (byte)(v >> (8 * (s - 1 - i)));
    if (booted && Cpu.A[7] < MinSp && Cpu.A[7] >= Base) MinSp = Cpu.A[7];
  }
  void WReg(uint r, uint v) {
    switch (r) {
      case 0x20: dskpt = dskpt & 0xFFFF | v << 16; break; case 0x22: dskpt = dskpt & 0xFFFF0000 | v; break; case 0x80: cop = cop & 0xFFFF | v << 16; break; case 0x82: cop = cop & 0xFFFF0000 | v; break;
      case 0x9C: if ((v & 0x8000) != 0) intreq |= (int)(v & 0x7FFF); else intreq &= ~(int)v; break; case 0x9E: if ((v & 0x8000) != 0) adkcon |= (int)(v & 0x7FFF); else adkcon &= ~(int)v; break;
      case 0x24: if ((v & 0x8000) != 0 && lastLen == (int)v) StartDma(v); else if ((v & 0x8000) == 0) dmaEnd = -1; lastLen = (int)v; break;
      case 0x7E: if (v != 0x4489) throw new CpuFault("sync word"); break;
      case 0x88: case 0x96: case 0x9A: case 0x180: break;
      default: if (r >= 0x140 && r < 0x180) break; throw new CpuFault("unmodelled register write " + r.ToString("X"));
    }
  }
  void StartDma(uint v) {
    lastLen = 0; Dmas++; dmaWords = (int)(v & 0x3FFF); dmaWrite = (v & 0x4000) != 0; dmaPtr = dskpt; if ((dmaPtr & 1) != 0 || dmaPtr < Base || dmaPtr + dmaWords * 2 > Base + Alloc) throw new CpuFault("disk DMA outside the program");
    dmaEnd = -1; if (!Sel || !motor || !G.InDa || G.Dead) return; // no flux: DSKBLK never comes
    if (dmaWrite) { if ((adkcon & 0x1100) != 0x1100 || (adkcon & 0x400) != 0) throw new CpuFault("ADKCON for write"); if (dmaWords < 700 && G.Hang()) return; // v49 commands are 871 words, data writes 535
      dmaEnd = Cpu.Cycles + dmaWords * WORD; return; }
    var t = G.Track(Cpu.Cycles); int p = (int)(Cpu.Cycles / WORD % t.Length), skip = 0; while (t[(p + skip) % t.Length] != 0x4489) skip++; skip++;
    dmaDone = 0; dmaFrom = Cpu.Cycles + skip * WORD; dmaData = new ushort[dmaWords]; for (int i = 0; i < dmaWords; i++) dmaData[i] = t[(p + skip + i) % t.Length]; dmaEnd = Cpu.Cycles + (skip + dmaWords) * WORD; Reads++;
  }
  void Progress() { // a read fills memory word by word, as on the real machine
    int n = (int)Math.Min(dmaWords, Math.Max(0, (Cpu.Cycles - dmaFrom) / WORD)); for (; dmaDone < n; dmaDone++) P16(dmaPtr + (uint)dmaDone * 2, dmaData[dmaDone]);
  }
  void Dma() {
    if (dmaEnd < 0 || Cpu.Cycles < dmaEnd) return; dmaEnd = -1; intreq |= 2;
    if (dmaWrite) { var w = new ushort[dmaWords]; for (int i = 0; i < dmaWords; i++) w[i] = (ushort)G16(dmaPtr + (uint)i * 2); G.WriteTrack(w, Cpu.Cycles); } else Progress();
  }
  public uint MarkColor; public string Marks = ""; // yellow cells in the last screen, row:column=character
  public string[] Screen() { Marks = "";
    uint bpl = 0, bp2 = 0, con = 0; for (uint c = cop; G16(c) != 0xFFFF && (G16(c) & 1) == 0; c += 4) { uint r = G16(c), v = G16(c + 2); if (r == 0x100) con = v; if (r == 0x184) MarkColor = v; if (r == 0xE4) bp2 = bp2 & 0xFFFF | v << 16; if (r == 0xE6) bp2 = bp2 & 0xFFFF0000 | v; if (r == 0xE0) bpl = bpl & 0xFFFF | v << 16; if (r == 0xE2) bpl = bpl & 0xFFFF0000 | v; }
    if ((con & 0x7000) != 0x2000) bp2 = 0;
    uint font = Base + Sym["font8x8"]; var o = new string[25];
    for (int y = 0; y < 25; y++) { var sb = new StringBuilder(); for (int x = 0; x < 80; x++) { int on = 0; if (bp2 != 0) for (int i = 0; i < 8; i++) on += Ram[bp2 + y * 640 + x + i * 80]; int inv = on == 8 * 255 ? 255 : 0; if (on != 0 && inv == 0) throw new CpuFault("broken mark"); char ch = '#'; for (int g = 0x20; g < 0x100 && ch == '#'; g++) { bool ok = (g - 0x20) * 8 < 1792; for (int i = 0; ok && i < 8; i++) ok = (Ram[bpl + y * 640 + x + i * 80] ^ inv) == Ram[font + (g - 0x20) * 8 + i]; if (ok) ch = (char)g; } if (inv != 0) Marks += y + ":" + x + "=" + ch + " "; sb.Append(ch); } o[y] = sb.ToString().TrimEnd(); }
    return o;
  }
  public bool Run(long maxInstr) {
    try {
      for (long n = 0; n < maxInstr; n++) {
        uint pc = Cpu.PC;
        if (pc == EXEC - 216) { if (!booted || PoolLen != 0 || Cpu.D[1] != 0x20000) throw new CpuFault("AvailMem"); Cpu.D[0] = Largest(); Cpu.PC = Cpu.Pop(); continue; }
        if (pc == EXEC - 198 && booted) { if (PoolLen != 0 || Cpu.D[0] > Largest() || Cpu.D[1] != 0) throw new CpuFault("AllocMem"); PoolLen = Cpu.D[0]; PoolAt = Expansion ? 0xC00000 : Base + Alloc; for (uint i = 0; i < PoolLen; i++) if (Expansion) slow[i] = 0xA5; else Ram[PoolAt + i] = 0xA5; Cpu.D[0] = PoolAt; Cpu.PC = Cpu.Pop(); continue; }
        if (pc == EXEC - 198) { Alloc = Cpu.D[0]; if (Base + Alloc > Ram.Length) throw new CpuFault("does not fit"); Cpu.D[0] = Base; Cpu.PC = Cpu.Pop(); continue; }
        if (pc == EXEC - 456) { uint io = Cpu.A[1]; if (G16(io + 28) == 2) { uint len = G32(io + 36), dst = G32(io + 40), off = G32(io + 44); if (dst != Base || len > Alloc || len % 512 != 0) throw new CpuFault("boot read"); Array.Copy(adf, off, Ram, dst, len); } Cpu.D[0] = 0; Cpu.PC = Cpu.Pop(); continue; }
        if (pc == Base) booted = true;
        if (Cov != null && booted && pc >= Base) Cov[pc - Base] = true;
        Cpu.Step(); if (Cpu.ResetHit) { Rebooted = true; RebootCyl = G.Cyl; RebootAt = Cpu.Cycles; return true; } if (done) return true;
      }
      Error = "no result after " + maxInstr + " instructions, pc " + (Cpu.PC - Base).ToString("X"); return false;
    } catch (CpuFault e) { Error = e.Message; return false; }
  }
  // The folder list as it is in memory: is_dir, cluster, slot, disk number, name
  uint Peek(uint a, int s) { uint r = 0; for (int i = 0; i < s; i++) r = r << 8 | (a >= 0xC00000 ? slow[a - 0xC00000 + i] : Ram[a + i]); return r; }
  uint Var(string n) { return Peek(Base + Sym[n], 4); }
  public List<object[]> Listing() {
    if (Var("pool") != PoolAt || Var("pool_end") != PoolAt + PoolLen) throw new Exception("lists are not in the allocated memory"); var o = new List<object[]>(); uint nm = Var("names"), rec = Var("rec_end"), ord = Var("order"), n = Var("n_entries");
    for (uint i = 0; i < n; i++) { uint e = rec - 20 * (1 + Peek(ord + 2 * i, 2)); var sb = new StringBuilder(); for (uint p = nm + Peek(e + 12, 4); Peek(p, 1) != 0; p++) sb.Append((char)Peek(p, 1)); o.Add(new object[] { (int)Peek(e + 18, 1), Peek(e, 4), (int)Peek(e + 16, 2), (int)Peek(e + 19, 1), sb.ToString() }); }
    return o;
  }
  public int StackUsed { get { return (int)(Base + Sym["__stack_top"] - MinSp); } }
}
