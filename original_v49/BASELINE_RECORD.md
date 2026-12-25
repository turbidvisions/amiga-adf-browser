# v49 baseline build record (Phase A)

Built 2026-12-22 from an unmodified copy of the v49 prototype (`src`, `tools`, `boot`).

## Result

- `DSKA0001_MENU.adf`, 901120 bytes, SHA-256 `d1503bcbd7ceac1cf5b1cf0633b33008453a022a2d08a04741f858a17dfa8929`
- Two consecutive builds gave the same hash.
- Program: 20404 bytes, 751 relocations, 297676 bytes of memory allocated at boot.
- Not run on an Amiga or in an emulator.

## Build settings

- Command: `python3 tools/build.py`, run in WSL from this folder
- Ubuntu 24.04.1 LTS, m68k-linux-gnu-gcc 13.3.0, GNU binutils 2.42, Python 3.12.3, pyelftools 0.30
- Compiler flags: see `CFLAGS` in `tools/build.py` (hash below). `-Wall -Wextra -Werror` is on, so there were no compiler warnings.
- `ENABLE_EXPERIMENTAL_DA_WRITES` is not set, and `da_write_sector_checked` is absent from the built program.
- `src/hxc_slot.c` is present but the build script does not compile it.

## Comparison with the existing v49 image

`sdcard\AUTOBOOT.hfe` was only read. All 1760 sectors decoded with valid checksums.
Decoded image SHA-256: `071c0d7941a457096f907e998243b10d09d0ea7e3d92e8bc744819ac15b9b431`

The images are not identical. The source difference is in the read-only "V49 HxC HEADER CHECK" screen, in `launch()` in `src/main.c`:

| Row | Existing image | This source |
|---|---|---|
| 16 | `CountLE <n> bitmap 0x<xx>` | `Count <n> bitmap 0x<xx>` |
| 17 | `Hdr80-83 <four hex bytes>` | `Found <n> seen <n> scan+10 <n>` |

Check: with only those lines changed to the left-hand version in a throwaway copy, the build matched the decoded image byte for byte. That change is not in this folder.

## Source files (SHA-256)

```
2b1947236dedd0d4130fa6e864ee8f5a5b253a8cd0d8a00b284bdfa066adc0b5  src/ORIGINAL_BROWSER_BASELINE.txt
d39ad0f0ac665532d404f2e8089f52fe0c336fc2ef81e4c192947340f3df7c33  src/common.h
aef5a013963b7448f5008d9cc1607051183718a32b6371a18609d91390d714cc  src/crt0.S
5fea10d141880b881004283e48d033d6a9857f04a9319e6f00e706e7dbc7f790  src/da.c
9527c8cd5cca7f44ccb88ccd936995ce2092748c837c2581522d028cd74054d5  src/da.h
73ced653eb24c1de8bf4c4fb7f97ac5e360176639cbd2bf5c14bb018364a0bdb  src/fat.c
ae390290bfbafa70a4c013d517aed7477c359c0ba8d4449403a423a09c542f43  src/fat.h
ee4d6d63af1fb09e98484fa55edc9099e1c3367fe20d4a2ba79b139b7ca278db  src/font.c
22783622d32c53da8002bb183c874a21b79ea7d05dd05a655c1888edd0b262d4  src/hw.h
822c78723a8fe04af7d107df300b79aadba42da331a5513ec2751b92b99ba1c2  src/hw_amiga.c
9db941a439ce09a5659c62dd9ce8e6067d3654b7f81a42065786756ce1f4e91f  src/hxc_cfg.c
d3022212f663ca1809745e379029e139faba29f3fd2bbd99e7ca795b86015162  src/hxc_cfg.h
24d6cb1054d28c7457c4ab92a2ae66fc2388c5acb2325e7e1eafa7eb3e0ed289  src/hxc_guard.c
2326db87dbff4b69c77530247c4009bb76b63d86357d0ec64986e9b67935d892  src/hxc_guard.h
2d6031d667b02f2ffbf0d90d0b4d92ca8c265add6ded5af3e4d1b866df39d1e1  src/hxc_slot.c
f9848e3c522d4af63035906f45832bd9065a8ce26df175822ddf5e27c3f1a686  src/hxc_slot.h
a40fe955477d1b058213b26ec56d982c3fb015e420b209fa0d1bcdd4cfa1499a  src/libc.c
087dde3c1c78c2f88101124856b765c2de5ffedbe4a1e86a39b79d2163c15cb0  src/main.c
3c974684673676f905171554f16ece66940a148f28435eda724ee38fd7749d37  src/ui.c
bf0650b7be809a3655424fcac5f21e28f9aa5307832af9c05807b67aca1174cf  src/ui.h
5882c809ac26c1d2062b0cd88c941461782d0c36cea9e29a7db5805160f5a8e5  tools/build.py
9a69ce4a33921f1dbd17a845c7761f627032e6b0845441129bb0a06a5eb1c9fc  tools/link.ld
1fa19ed7e2c0a4419b0d829e6090544d8d41f8f93178238a13d05760b73a4a9c  boot/bootblock.S
```
