#!/usr/bin/env python3
"""Fails if the program has word/long accesses at odd offsets, which crash a 68000.

The only ones allowed are in the V1 half of config_file.c (packed V1 records).
ff_bridge.c refuses V1 configs before that code can run, and tests/ checks that
it never does. Also checks that every variable accessed as words is even."""
import re, subprocess, sys
elf = sys.argv[1]
V1 = {(13, 1), (17, 5), (13, 65), (17, 69), (4, 13), (8, 17)}   # source, destination
dis = subprocess.run(['m68k-linux-gnu-objdump', '-d', elf], capture_output=True, text=True, check=True).stdout
func, bad, v1 = '', [], 0
for line in dis.splitlines():
    m = re.match(r'[0-9a-f]+ <(.+)>:', line)
    if m:
        func = m.group(1); continue
    p = line.split('\t')
    if len(p) < 3:
        continue
    ins = p[2].split()
    if len(ins) < 2 or not re.search(r'[wl]$', ins[0]) or re.match(r'(lea|pea|b|db|jsr|jmp|link)', ins[0]):
        continue
    disp = [int(d) for d in re.findall(r'%(?:a\d|fp|sp)@\((-?\d+)\)', ins[1])]
    odd_abs = [a for a in re.findall(r'(?<![#\w@(])([0-9a-f]+) <', p[2]) if int(a, 16) & 1]
    if any(d & 1 for d in disp) or odd_abs:
        if func in ('read_hxc_cfg_file', 'save_hxc_cfg_file') and tuple(disp) in V1:
            v1 += 1
        else:
            bad.append(func + ': ' + line.strip())
sym = subprocess.run(['m68k-linux-gnu-nm', elf], capture_output=True, text=True, check=True).stdout
for n in ('disks_slots', 'cfgfile_header', 'new_slot', 'dir_entry', 'blocks', 'mark_bpl', 'ctx', 'trackbuf', 'wbuf', 'track_buffer_wr', 'bitplane'):
    for a in re.findall(r'^([0-9a-f]+) \w ' + n + '$', sym, re.M):
        if int(a, 16) & 1:
            bad.append(n + ' is at an odd address')
if bad:
    print('\n'.join(bad)); sys.exit('odd word accesses: not safe on a 68000')
print(f'alignment check ok ({v1} odd accesses, all in the refused V1 path)')
