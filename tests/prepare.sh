#!/bin/bash
# Builds what run_tests.ps1 needs: the new image twice, the 1000-slot variant
# and the unmodified v49 from original_v49/ (all into build/).
set -e
cd "$(dirname "$0")/.."
rm -rf build
python3 tools/build.py; sha256sum output/DSKA0001_MENU.adf > build/first.sha
rm -rf /tmp/v49ff_o; mkdir /tmp/v49ff_o; cp -r original_v49/src original_v49/tools original_v49/boot /tmp/v49ff_o/
(cd /tmp/v49ff_o; python3 tools/build.py)
python3 tools/build.py; sha256sum -c build/first.sha
python3 tools/build.py --max-slots 1000
mkdir -p build/v49; cp $(find /tmp/v49ff_o -name DSKA0001_MENU.adf) /tmp/v49ff_o/build/menu.elf build/v49/
rm -rf /tmp/v49ff_o
cmp build/v49/DSKA0001_MENU.adf original_v49/DSKA0001_MENU.adf && echo "v49 rebuild identical to the baseline"
for d in build build/v49 build/slots1000; do m68k-linux-gnu-nm $d/menu.elf > $d/menu.nm; done
python3 tools/adf2hfe.py output/DSKA0001_MENU.adf output/AUTOBOOT.HFE
python3 tools/adf2hfe.py --decode output/AUTOBOOT.HFE build/back.adf; cmp build/back.adf output/DSKA0001_MENU.adf && echo "HFE holds the same disk"
! grep -E "da_write_sector_checked|preview_slot|hxc_guard" build/menu.nm && echo "experimental writer absent"
m68k-linux-gnu-readelf -h build/menu.elf | grep Flags
