#!/usr/bin/env python3
"""After a test run: confirms the V1 odd accesses never ran, and lists word/long
accesses through address registers that no test executed (for manual review)."""
import os, re, subprocess, sys
R = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
cov = {int(x, 16) for x in open(os.path.join(R, 'build/coverage.txt'))}
dis = subprocess.run(['m68k-linux-gnu-objdump', '-d', os.path.join(R, 'build/menu.elf')], capture_output=True, text=True, check=True).stdout
f, total, ran, ptr, odd_ran, miss = '', 0, 0, 0, 0, []
for l in dis.splitlines():
    m = re.match(r'[0-9a-f]+ <(.+)>:', l)
    if m: f = m.group(1); continue
    p = l.split('\t')
    if len(p) < 3 or not p[2].strip(): continue
    a = int(p[0].strip(' :'), 16); total += 1; ran += a in cov
    i = p[2].split()
    if len(i) < 2 or not re.search('[wl]$', i[0]) or re.match('(lea|pea|b|db|j|link)', i[0]): continue
    if any(int(d) & 1 for d in re.findall(r'@\((-?\d+)\)', i[1])): odd_ran += a in cov
    if re.search(r'%(a\d|fp)@', i[1]):
        ptr += 1
        if a not in cov: miss.append(f'{f}: {p[0].strip()} {p[2]}')
print(f'{ran} of {total} instructions executed; odd V1 accesses executed: {odd_ran}')
print(f'{len(miss)} of {ptr} word/long accesses through pointers not executed:')
if '-v' in sys.argv: print('\n'.join(miss))
sys.exit(1 if odd_ran else 0)
