// Small 68000 interpreter for the tests. It stops with an exception on odd word
// accesses, on 68020-only encodings and on any opcode it does not know, so a
// build for the wrong CPU or with bad alignment fails instead of passing.
using System;
public class CpuFault : Exception { public CpuFault(string m) : base(m) { } }
public interface IBus { uint Read(uint a, int size); void Write(uint a, uint v, int size); uint Fetch(uint a); }
public class Cpu68000 {
  public uint[] D = new uint[8], A = new uint[8];
  public uint PC; public bool X, N, Z, V, C;
  public long Cycles, Instructions; public bool ResetHit;
  IBus bus;
  public Cpu68000(IBus b) { bus = b; }
  static uint Mask(int s) { return s == 1 ? 0xFFu : s == 2 ? 0xFFFFu : 0xFFFFFFFFu; }
  static uint Msb(int s) { return s == 1 ? 0x80u : s == 2 ? 0x8000u : 0x80000000u; }
  static uint Sx(uint v, int s) { return s == 1 ? (uint)(int)(sbyte)(byte)v : s == 2 ? (uint)(int)(short)(ushort)v : v; }
  uint Rd(uint a, int s) { a &= 0xFFFFFF; if (s > 1 && (a & 1) != 0) throw new CpuFault("odd read " + a.ToString("X") + " pc " + PC.ToString("X")); Cycles += s == 4 ? 8 : 4; return bus.Read(a, s); }
  void Wr(uint a, uint v, int s) { a &= 0xFFFFFF; if (s > 1 && (a & 1) != 0) throw new CpuFault("odd write " + a.ToString("X") + " pc " + PC.ToString("X")); Cycles += s == 4 ? 8 : 4; bus.Write(a, v & Mask(s), s); }
  uint F16() { if ((PC & 1) != 0) throw new CpuFault("odd PC"); uint v = bus.Fetch(PC); PC += 2; Cycles += 4; return v; }
  uint F32() { uint h = F16(); return (h << 16) | F16(); }
  public void Push(uint v) { A[7] -= 4; Wr(A[7], v, 4); }
  public uint Pop() { uint v = Rd(A[7], 4); A[7] += 4; return v; }
  Exception Ill(uint op) { return new CpuFault("unsupported opcode " + op.ToString("X4") + " at " + (PC - 2).ToString("X")); }
  uint Index(uint b) {
    uint e = F16(); if ((e & 0x0700) != 0) throw new CpuFault("68020 addressing mode at " + PC.ToString("X"));
    uint r = (e & 0x8000) != 0 ? A[(e >> 12) & 7] : D[(e >> 12) & 7];
    if ((e & 0x800) == 0) r = Sx(r, 2);
    Cycles += 2; return b + r + Sx(e & 0xFF, 1);
  }
  // Effective address of a memory operand
  uint Ea(uint m, uint r, int s) {
    int step = (s == 1 && r == 7) ? 2 : s; uint a, p;
    switch (m) {
      case 2: return A[r];
      case 3: a = A[r]; A[r] += (uint)step; return a;
      case 4: A[r] -= (uint)step; Cycles += 2; return A[r];
      case 5: return A[r] + Sx(F16(), 2);
      case 6: return Index(A[r]);
      case 7:
        switch (r) {
          case 0: return Sx(F16(), 2);
          case 1: return F32();
          case 2: p = PC; return p + Sx(F16(), 2);
          case 3: p = PC; return Index(p);
        } break;
    }
    throw new CpuFault("bad EA " + m + "/" + r + " at " + PC.ToString("X"));
  }
  uint Get(uint m, uint r, int s) {
    if (m == 0) return D[r] & Mask(s);
    if (m == 1) { if (s == 1) throw new CpuFault("byte An"); return A[r] & Mask(s); }
    if (m == 7 && r == 4) return s == 4 ? F32() : F16() & Mask(s);
    return Rd(Ea(m, r, s), s);
  }
  void SetD(uint r, uint v, int s) { uint k = Mask(s); D[r] = (D[r] & ~k) | (v & k); }
  void Nz(uint v, int s) { N = (v & Msb(s)) != 0; Z = (v & Mask(s)) == 0; }
  void Logic(uint v, int s) { Nz(v, s); V = C = false; }
  uint Add(uint d, uint q, int s, uint x) {
    uint k = Mask(s), h = Msb(s); d &= k; q &= k; ulong t = (ulong)d + q + x; uint v = (uint)t & k;
    C = X = t > k; V = ((d ^ v) & (q ^ v) & h) != 0; N = (v & h) != 0; Z = v == 0; return v;
  }
  uint Sub(uint d, uint q, int s, uint x, bool cmp) {
    uint k = Mask(s), h = Msb(s); d &= k; q &= k; uint v = (d - q - x) & k; bool c = (ulong)q + x > d;
    C = c; if (!cmp) X = c; V = ((d ^ q) & (d ^ v) & h) != 0; N = (v & h) != 0; Z = v == 0; return v;
  }
  bool Cond(uint c) {
    switch (c) {
      case 0: return true; case 1: return false; case 2: return !C && !Z; case 3: return C || Z;
      case 4: return !C; case 5: return C; case 6: return !Z; case 7: return Z; case 8: return !V; case 9: return V;
      case 10: return !N; case 11: return N; case 12: return N == V; case 13: return N != V;
      case 14: return !Z && N == V; default: return Z || N != V;
    }
  }
  uint Shift(uint v, int cnt, int type, bool left, int s) {
    uint k = Mask(s), h = Msb(s); v &= k; V = false; if (cnt == 0) { C = type == 2 ? X : false; Nz(v, s); return v; }
    Cycles += 2 * cnt;
    for (int i = 0; i < cnt; i++) {
      bool o;
      if (left) {
        o = (v & h) != 0; uint inb = type == 3 ? (o ? 1u : 0) : type == 2 ? (X ? 1u : 0) : 0; uint n = ((v << 1) | inb) & k;
        if (type == 0 && ((n ^ v) & h) != 0) V = true; v = n;
      } else {
        o = (v & 1) != 0; uint inb = type == 0 ? v & h : type == 3 ? (o ? h : 0) : type == 2 ? (X ? h : 0) : 0; v = (v >> 1) | inb;
      }
      C = o; if (type != 3) X = o;
    }
    Nz(v, s); return v;
  }
  // read-modify-write helper: type 0 or,1 and,2 sub,3 add,5 eor
  uint Alu(int t, uint d, uint q, int s) {
    uint v; switch (t) {
      case 0: v = (d | q) & Mask(s); Logic(v, s); return v;
      case 1: v = d & q & Mask(s); Logic(v, s); return v;
      case 2: return Sub(d, q, s, 0, false);
      case 3: return Add(d, q, s, 0);
      case 5: v = (d ^ q) & Mask(s); Logic(v, s); return v;
    } throw new CpuFault("alu");
  }
  void AluEa(int t, uint q, uint m, uint r, int s) {
    if (m == 0) SetD(r, Alu(t, D[r], q, s), s);
    else { uint a = Ea(m, r, s); Wr(a, Alu(t, Rd(a, s), q, s), s); }
  }
  void Bit(uint op, uint num, uint m, uint r) {
    int t = (int)((op >> 6) & 3);
    if (m == 0) { uint b = 1u << (int)(num & 31); Z = (D[r] & b) == 0; if (t == 1) D[r] ^= b; else if (t == 2) D[r] &= ~b; else if (t == 3) D[r] |= b; }
    else {
      uint b = 1u << (int)(num & 7); if (t == 0) { Z = (Get(m, r, 1) & b) == 0; return; }
      uint a = Ea(m, r, 1), v = Rd(a, 1); Z = (v & b) == 0; Wr(a, t == 1 ? v ^ b : t == 2 ? v & ~b : v | b, 1);
    }
  }
  public void Step() {
    Instructions++;
    uint op = F16(), m = (op >> 3) & 7, r = op & 7, x = (op >> 9) & 7; int sz = (int)((op >> 6) & 3), s = sz == 0 ? 1 : sz == 1 ? 2 : 4; uint a, v, q;
    switch (op >> 12) {
      case 0:
        if ((op & 0x100) != 0) { if (m == 1) throw Ill(op); Bit(op, D[x], m, r); return; }
        if (x == 4) { q = F16(); Bit(op, q, m, r); return; }
        if (sz == 3 || x == 7) throw Ill(op);
        q = s == 4 ? F32() : F16() & Mask(s);
        if (m == 7 && r == 4) throw Ill(op);
        if (x == 6) { Sub(Get(m, r, s), q, s, 0, true); return; }
        AluEa((int)x, q, m, r, s); return;
      case 1: case 2: case 3: {
        s = (op >> 12) == 1 ? 1 : (op >> 12) == 3 ? 2 : 4; v = Get(m, r, s); uint dm = (op >> 6) & 7;
        if (dm == 1) { if (s == 1) throw Ill(op); A[x] = Sx(v, s); return; }
        if (dm == 7 && x > 1) throw Ill(op);
        if (dm == 0) SetD(x, v, s); else Wr(Ea(dm, x, s), v, s);
        Logic(v, s); return; }
      case 4: Op4(op, m, r, x, sz, s); return;
      case 5:
        if (sz == 3) {
          uint c = (op >> 8) & 15;
          if (m == 1) { a = PC; q = F16(); if (!Cond(c)) { v = (D[r] - 1) & 0xFFFF; SetD(r, v, 2); if (v != 0xFFFF) PC = a + Sx(q, 2); } Cycles += 2; return; }
          v = Cond(c) ? 0xFFu : 0; if (m == 7 && r > 1) throw Ill(op); if (m == 0) SetD(r, v, 1); else Wr(Ea(m, r, 1), v, 1); return;
        }
        q = x == 0 ? 8 : x; if (m == 1) { if (s == 1) throw Ill(op); if ((op & 0x100) != 0) A[r] -= q; else A[r] += q; Cycles += 4; return; }
        AluEa((op & 0x100) != 0 ? 2 : 3, q, m, r, s); return;
      case 6: {
        uint c = (op >> 8) & 15; a = PC; q = op & 0xFF; if (q == 0xFF) throw new CpuFault("68020 Bcc.L"); q = q == 0 ? Sx(F16(), 2) : Sx(q, 1);
        if (c == 1) { Push(PC); PC = a + q; } else if (Cond(c)) PC = a + q; Cycles += 2; return; }
      case 7: if ((op & 0x100) != 0) throw Ill(op); D[x] = Sx(op & 0xFF, 1); Logic(D[x], 4); return;
      case 8:
        if (sz == 3) {
          q = Get(m, r, 2); if (q == 0) throw new CpuFault("divide by zero"); Cycles += 130;
          if ((op & 0x100) == 0) { v = D[x] / q; if (v > 0xFFFF) { V = true; C = false; } else { D[x] = ((D[x] % q) << 16) | v; Logic(v, 2); } }
          else { long n = (int)D[x], d = (short)q, w = n / d; if (w > 32767 || w < -32768) { V = true; C = false; } else { D[x] = ((uint)(n % d) << 16) | ((uint)w & 0xFFFF); Logic((uint)w, 2); } }
          return;
        }
        if ((op & 0x100) != 0) { if (m < 2) throw Ill(op); AluEa(0, D[x], m, r, s); } else SetD(x, Alu(0, D[x], Get(m, r, s), s), s); return;
      case 9: case 13: {
        bool add = (op >> 12) == 13;
        if (sz == 3) { s = (op & 0x100) != 0 ? 4 : 2; v = Sx(Get(m, r, s), s); if (add) A[x] += v; else A[x] -= v; Cycles += 4; return; }
        if ((op & 0x100) != 0 && m < 2) {
          uint cx = X ? 1u : 0; bool oz = Z;
          if (m == 0) { v = add ? Add(D[x], D[r], s, cx) : Sub(D[x], D[r], s, cx, false); SetD(x, v, s); }
          else { q = Rd(Ea(4, r, s), s); a = Ea(4, x, s); v = Rd(a, s); v = add ? Add(v, q, s, cx) : Sub(v, q, s, cx, false); Wr(a, v, s); }
          Z = v == 0 && oz; return;
        }
        if ((op & 0x100) != 0) AluEa(add ? 3 : 2, D[x], m, r, s); else SetD(x, Alu(add ? 3 : 2, D[x], Get(m, r, s), s), s); return; }
      case 11:
        if (sz == 3) { s = (op & 0x100) != 0 ? 4 : 2; Sub(A[x], Sx(Get(m, r, s), s), 4, 0, true); return; }
        if ((op & 0x100) == 0) { q = Get(m, r, s); Sub(D[x], q, s, 0, true); return; }
        if (m == 1) { q = Rd(Ea(3, r, s), s); v = Rd(Ea(3, x, s), s); Sub(v, q, s, 0, true); return; }
        AluEa(5, D[x], m, r, s); return;
      case 12:
        if (sz == 3) { q = Get(m, r, 2); Cycles += 50; D[x] = (op & 0x100) == 0 ? (D[x] & 0xFFFF) * q : (uint)((int)(short)D[x] * (int)(short)q); Logic(D[x], 4); return; }
        if ((op & 0x100) != 0) {
          uint k = (op >> 3) & 0x1F;
          if (k == 8) { v = D[x]; D[x] = D[r]; D[r] = v; return; }
          if (k == 9) { v = A[x]; A[x] = A[r]; A[r] = v; return; }
          if (k == 17) { v = D[x]; D[x] = A[r]; A[r] = v; return; }
          if (m < 2) throw Ill(op);
          AluEa(1, D[x], m, r, s); return;
        }
        SetD(x, Alu(1, D[x], Get(m, r, s), s), s); return;
      case 14:
        if (sz == 3) { if ((op & 0x800) != 0) throw new CpuFault("68020 bitfield"); a = Ea(m, r, 2); Wr(a, Shift(Rd(a, 2), 1, (int)(x & 3), (op & 0x100) != 0, 2), 2); return; }
        { int cnt = (op & 0x20) != 0 ? (int)(D[x] & 63) : (int)(x == 0 ? 8 : x); SetD(r, Shift(D[r], cnt, (int)((op >> 3) & 3), (op & 0x100) != 0, s), s); return; }
    }
    throw Ill(op);
  }
  void Op4(uint op, uint m, uint r, uint x, int sz, int s) {
    uint a, v, k;
    if ((op & 0x1C0) == 0x1C0) { if (m < 2 || m == 3 || m == 4) { if (op == 0x49C0) { } throw Ill(op); } A[x] = Ea(m, r, 4); return; }
    if ((op & 0x100) != 0) throw Ill(op); // CHK
    if (op == 0x4E70) { ResetHit = true; return; }
    if (op == 0x4E71) return;
    if (op == 0x4E75) { PC = Pop(); return; }
    if ((op & 0xFFF8) == 0x4E50) { Push(A[r]); A[r] = A[7]; A[7] += Sx(F16(), 2); return; }
    if ((op & 0xFFF8) == 0x4E58) { A[7] = A[r]; A[r] = Pop(); return; }
    if ((op & 0xFFC0) == 0x4E80) { a = Ea(m, r, 4); Push(PC); PC = a; return; }
    if ((op & 0xFFC0) == 0x4EC0) { PC = Ea(m, r, 4); return; }
    if ((op & 0xFFF8) == 0x4840) { D[r] = (D[r] >> 16) | (D[r] << 16); Logic(D[r], 4); return; }
    if ((op & 0xFFF8) == 0x4880) { v = Sx(D[r], 1); SetD(r, v, 2); Logic(v, 2); return; }
    if ((op & 0xFFF8) == 0x48C0) { D[r] = Sx(D[r], 2); Logic(D[r], 4); return; }
    if ((op & 0xFFC0) == 0x4840) { a = Ea(m, r, 4); Push(a); return; }
    if ((op & 0xFB80) == 0x4880) {
      k = F16(); s = (op & 0x40) != 0 ? 4 : 2; int i;
      if ((op & 0x400) == 0) {
        if (m == 4) { a = A[r]; for (i = 15; i >= 0; i--) if ((k & (1u << (15 - i))) != 0) { a -= (uint)s; Wr(a, i > 7 ? A[i - 8] : D[i], s); } A[r] = a; }
        else { a = Ea(m, r, s); for (i = 0; i < 16; i++) if ((k & (1u << i)) != 0) { Wr(a, i > 7 ? A[i - 8] : D[i], s); a += (uint)s; } }
      } else {
        a = m == 3 ? A[r] : Ea(m, r, s);
        for (i = 0; i < 16; i++) if ((k & (1u << i)) != 0) { v = Sx(Rd(a, s), s); if (i > 7) A[i - 8] = v; else D[i] = v; a += (uint)s; }
        if (m == 3) A[r] = a;
      } return;
    }
    if ((op & 0xFFC0) == 0x44C0) { v = Get(m, r, 2); C = (v & 1) != 0; V = (v & 2) != 0; Z = (v & 4) != 0; N = (v & 8) != 0; X = (v & 16) != 0; return; } // MOVE to CCR
    if (sz == 3) throw Ill(op);
    switch (x) {
      case 0: case 2: case 3: // NEGX CLR/NEG NOT : opcode bits 11-9 = 0,1,2,3
      case 1:
        if (x == 1) { if (m == 0) SetD(r, 0, s); else { a = Ea(m, r, s); Rd(a, s); Wr(a, 0, s); } Logic(0, s); return; }
        a = 0; if (m == 0) v = D[r]; else { a = Ea(m, r, s); v = Rd(a, s); }
        if (x == 0) { bool oz = Z; v = Sub(0, v, s, X ? 1u : 0, false); Z = v == 0 && oz; }
        else if (x == 2) v = Sub(0, v, s, 0, false);
        else { v = ~v & Mask(s); Logic(v, s); }
        if (m == 0) SetD(r, v, s); else Wr(a, v, s); return;
      case 5: if (m == 1 || (m == 7 && r > 1)) throw Ill(op); Logic(Get(m, r, s), s); return;
    }
    throw Ill(op);
  }
}
