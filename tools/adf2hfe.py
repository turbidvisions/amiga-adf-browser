#!/usr/bin/env python3
"""adf2hfe.py in.adf out.hfe : wraps an 880 KB ADF as an HFE v1 file, for AUTOBOOT.HFE.
adf2hfe.py --decode in.hfe out.adf : the reverse, checking every sector checksum."""
import struct, sys
M = 0x55555555
REV = bytes(int(f'{i:08b}'[::-1], 2) for i in range(256))
CYLS, SIDE = 80, 12650                  # MFM bytes per side: 253 kbit/s, 300 rpm

def longs(b): return struct.unpack(f'>{len(b)//4}I', b)
def split(b): l = longs(b); return [(x >> 1) & M for x in l] + [x & M for x in l]
def csum(l):
    c = 0
    for x in l: c ^= x
    return c

def track(adf, t):
    out, raw = [], set()                # longs; raw = positions already complete
    for s in range(11):
        d = adf[(t * 11 + s) * 512:][:512]
        out.append(0); raw.add(len(out)); out.append(0x44894489)
        hdr = split(bytes([0xFF, t, s, 11 - s])) + split(bytes(16))
        data = split(d)
        out += hdr + split(struct.pack('>I', csum(hdr))) + split(struct.pack('>I', csum(data))) + data
    out += [0] * ((SIDE - len(out) * 4 + 3) // 4)
    prev, res = 0, bytearray()
    for i, x in enumerate(out):         # add clock bits
        if i not in raw:
            x |= ~((x << 1) | (x >> 1) | (prev << 31)) & 0xAAAAAAAA
        prev = x & 1
        res += struct.pack('>I', x)
    return bytes(res[:SIDE])

def encode(adf):
    assert len(adf) == CYLS * 22 * 512, 'not an 880 KB ADF'
    blocks = (SIDE + 255) // 256
    h = struct.pack('<8s4B2H2BH', b'HXCPICFE', 0, CYLS, 2, 1, 253, 0, 4, 1, 1)
    out = bytearray(h.ljust(512, b'\xff'))
    out += b''.join(struct.pack('<2H', 2 + c * blocks, SIDE * 2) for c in range(CYLS)).ljust(512, b'\xff')
    for c in range(CYLS):
        a, b = (track(adf, c * 2 + s).translate(REV).ljust(blocks * 256, b'\x55') for s in (0, 1))
        for k in range(blocks):
            out += a[k * 256:][:256] + b[k * 256:][:256]
    return bytes(out)

def decode(hfe):
    assert hfe[:8] == b'HXCPICFE'
    tl = struct.unpack_from('<H', hfe, 18)[0] * 512
    adf, seen = bytearray(CYLS * 22 * 512), set()
    for c in range(CYLS):
        off, n = struct.unpack_from('<2H', hfe, tl + c * 4)
        raw = hfe[off * 512:][:(n + 511) // 512 * 512]
        for side in (0, 1):
            b = b''.join(raw[k + side * 256:][:256] for k in range(0, len(raw), 512))[:n // 2].translate(REV)
            bits = ''.join(f'{x:08b}' for x in b); bits += bits
            p = bits.find(f'{0x44894489:032b}')
            while 0 <= p < n * 4:
                q = p + 32; w = [int(bits[q + i * 32:][:32], 2) & M for i in range(270)]
                j = lambda i, k: (w[i] << 1) | w[i + k]
                info = j(0, 1); t, s = (info >> 16) & 255, (info >> 8) & 255
                assert info >> 24 == 255 and t == c * 2 + side and s < 11, 'bad header'
                assert csum(w[:10]) == j(10, 1) and csum(w[14:270]) == j(12, 1), 'bad checksum'
                adf[(t * 11 + s) * 512:(t * 11 + s + 1) * 512] = struct.pack('>128I', *(j(14 + i, 128) for i in range(128)))
                seen.add((t, s)); p = bits.find(f'{0x44894489:032b}', q)
    assert len(seen) == 1760, f'{len(seen)} of 1760 sectors'
    return bytes(adf)

if __name__ == '__main__':
    a = sys.argv[1:]
    f = decode if a[0] == '--decode' else encode
    a = [x for x in a if x != '--decode']
    d = f(open(a[0], 'rb').read())
    open(a[1], 'wb').write(d); print('->', a[1], len(d))
