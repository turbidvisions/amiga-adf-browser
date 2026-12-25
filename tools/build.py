#!/usr/bin/env python3
"""Builds DSKA0001_MENU.adf: compile, link, relocate, boot block, ADF."""
import os, subprocess, struct, sys
from elftools.elf.elffile import ELFFile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
B = os.path.join(ROOT, 'build'); os.makedirs(B, exist_ok=True)
CC = 'm68k-linux-gnu-gcc'
CFLAGS = ['-m68000', '-mstrict-align', '-fno-store-merging', '-fno-expensive-optimizations', '-Os', '-ffreestanding', '-fno-builtin', '-nostdlib', '-fno-pic',
          '-fno-tree-loop-distribute-patterns', '-fomit-frame-pointer', '-fno-asynchronous-unwind-tables',
          '-fexec-charset=ISO-8859-1', '-Wall', '-Wextra', '-Wno-unused-parameter', '-Werror']
# --max-slots 1000: only to compare with the original selector's table.
MAX_SLOTS = sys.argv[sys.argv.index('--max-slots') + 1] if '--max-slots' in sys.argv else None
if MAX_SLOTS:
    B = os.path.join(B, 'slots' + MAX_SLOTS); os.makedirs(B, exist_ok=True)
SRC = ['src/crt0.S', 'src/main.c', 'src/da.c', 'src/mfm.S', 'src/fat.c', 'src/ui.c', 'src/hw_amiga.c', 'src/libc.c', 'src/font.c']
# Separate sections: the linker drops unused code and buffers.
V49_FLAGS = ['-ffunction-sections', '-fdata-sections',
             '-I' + os.path.join(ROOT, 'integration')]
# Original FlashFloppy modules (unmodified) and the integration bridge.
BRIDGE_SRC = ['integration/ff_bridge.c', 'integration/ff_writesector.c', 'integration/ff_libc.c']
FF_SRC = ['flashfloppy/config_file.c', 'flashfloppy/fat32/fat_access.c', 'flashfloppy/fat32/fat_cache.c',
          'flashfloppy/fat32/fat_filelib.c', 'flashfloppy/fat32/fat_misc.c', 'flashfloppy/fat32/fat_string.c',
          'flashfloppy/fat32/fat_table.c', 'flashfloppy/fat32/fat_write.c']
# integration/ first: its conf.h replaces the selector's.
FF_FLAGS = ['-I' + os.path.join(ROOT, d) for d in
            ('integration', 'src', 'flashfloppy', 'flashfloppy/fat32', 'flashfloppy/amiga/inc')]
FF_FLAGS += ['-DFATFS_IS_LITTLE_ENDIAN=0', '-DFAT_BUFFERS=1', '-DFATFS_MAX_OPEN_FILES=1',
             '-U_FORTIFY_SOURCE',  # Ubuntu turns it on: glibc __memcpy_chk calls
             # This GCC ignores -mstrict-align: see ff_align.h
             '-include', os.path.join(ROOT, 'integration', 'ff_align.h'),
             '-ffunction-sections', '-fdata-sections']
if MAX_SLOTS:
    FF_FLAGS.append('-DMAX_NUMBER_OF_SLOT=' + MAX_SLOTS)
# The original code is not written for -Wextra; -Wall -Werror stay on.
ORIG_FLAGS = ['-Wno-extra', '-Wno-sign-compare']

def run(cmd):
    r = subprocess.run(cmd, capture_output=True, text=True)
    if r.returncode:
        print(' '.join(cmd)); print(r.stdout, r.stderr); sys.exit(1)
    return r.stdout

objs = []
for s in SRC + BRIDGE_SRC + FF_SRC:
    o = os.path.join(B, os.path.basename(s).rsplit('.', 1)[0] + '.o')
    extra = V49_FLAGS if s in SRC else FF_FLAGS + (ORIG_FLAGS if s in FF_SRC else [])
    run([CC] + CFLAGS + extra + ['-c', os.path.join(ROOT, s), '-o', o]); objs.append(o)
elf = os.path.join(B, 'menu.elf')
run(['m68k-linux-gnu-ld', '-T', os.path.join(ROOT, 'tools', 'link.ld'), '-q', '--gc-sections',
     '-Map', os.path.join(B, 'menu.map'), '-o', elf] + objs)
print(run([sys.executable, os.path.join(ROOT, 'tools', 'check_align.py'), elf]).strip())
binf = os.path.join(B, 'menu.bin')
run(['m68k-linux-gnu-objcopy', '-O', 'binary', '-j', '.text', '-j', '.rodata', '-j', '.data', elf, binf])

with open(elf, 'rb') as f:
    e = ELFFile(f)
    syms = {s.name: s['st_value'] for s in e.get_section_by_name('.symtab').iter_symbols()}
    relocs = []
    for sec in e.iter_sections():
        if not sec.name.startswith('.rela'):
            continue
        tgt = sec.name[5:]
        if tgt not in ('.text', '.rodata', '.data'):
            continue
        base = e.get_section_by_name(tgt)['sh_addr']
        for r in sec.iter_relocations():
            t = r['r_info_type']
            if t == 1:            # R_68K_32: 32-bit absolute -> relocate
                relocs.append(r['r_offset'])  # ET_EXEC: virtual address
            elif t in (4, 5, 6):  # PC-relative: nothing to do
                pass
            else:
                sys.exit(f'unsupported relocation type {t} in {tgt}')
relocs.sort()
img = bytearray(open(binf, 'rb').read())
img_end, bss_end = syms['__image_end'], syms['__bss_end']
img += b'\0' * (img_end - len(img))
img += b'\0' * ((-len(img)) % 4)
roff = len(img)
for o in relocs:
    assert o % 2 == 0
    img += struct.pack('>I', o)
struct.pack_into('>II', img, 4, roff, len(relocs))
prog = bytes(img) + b'\0' * ((-len(img)) % 512)
alloc = max(bss_end, len(prog)) + 64
print(f'code+data {img_end} bytes, relocs {len(relocs)}, file {len(prog)} bytes, memory {alloc} bytes')

# bootblock
bbo = os.path.join(B, 'bootblock.o'); bbb = os.path.join(B, 'bootblock.bin')
run(['m68k-linux-gnu-as', '-m68000', f'--defsym', f'PROG_LEN={len(prog)}', '--defsym', f'ALLOC_LEN={alloc}',
     os.path.join(ROOT, 'boot', 'bootblock.S'), '-o', bbo])
run(['m68k-linux-gnu-objcopy', '-O', 'binary', '-j', '.text', bbo, bbb])
bb = bytearray(open(bbb, 'rb').read()); assert len(bb) <= 1024
bb += b'\0' * (1024 - len(bb))
s = 0
for i in range(0, 1024, 4):
    s += struct.unpack_from('>I', bb, i)[0]
    if s > 0xFFFFFFFF: s = (s & 0xFFFFFFFF) + 1
struct.pack_into('>I', bb, 4, (~s) & 0xFFFFFFFF)
adf = bytes(bb) + prog
assert len(adf) <= 901120
adf += b'\0' * (901120 - len(adf))
out = os.path.join(B if MAX_SLOTS else os.path.join(ROOT, 'output'), 'DSKA0001_MENU.adf')
os.makedirs(os.path.dirname(out), exist_ok=True)
open(out, 'wb').write(adf)
print('->', out)
