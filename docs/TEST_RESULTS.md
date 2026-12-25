# Test results for Amiga ADF Browser v1.5, 23 December 2026

| File | SHA-256 |
|---|---|
| `output/DSKA0001_MENU.adf` | `2b052671c605658a51b34236f8d5c1cae7f9a022bc2c72e93a6650590c7c2abd` |
| `output/AUTOBOOT.HFE` | `1670677aaefa87b9b0f9e372850bf2d8787a66bbcf8d9c8d640af7371073d259` |

## Tested on the PC

The real disk image was started in a simulated 68000 Amiga, talking to a simulated Gotek with card images held in memory. **187 of 187 cases passed** (list below).

- Successful launches: every byte of `HXCSDFE.CFG` was as expected, only its three intended sectors were written, the simulated Gotek mounted the chosen file, and the restart came after the head was back at track 0.
- Failures: no restart, no further writes, a matching message, and the menu came back.
- Browsing: 17 screens matched v49, apart from the title, help and hint lines and the removed diagnostics.
- Large folders: every item was in the list once, with its own name and position, in the right order. The folders were made up, with the size and name lengths of the largest one on a real stick (3,238 items). They were also read with damaged reads, lost commands and a slow Gotek.
- Two builds gave the same file. The untouched v49 source still builds to its recorded hash.
- Stack use was 1,968 of 8,192 bytes.

During the first test build the simulation found one real fault, since fixed: the compiler had produced reads from odd addresses, which crash a 68000. It happened before any write. The build now checks for this.

## Only inspected, not run

- The simulated Gotek was written from the FlashFloppy 3.41 source (`src/image/da.c`, `src/main.c`). It is a model by the same author as the bridge, so a misreading of the firmware could be in both.
- 7,601 of 9,710 program instructions ran. The rest include FlashFloppy's file creation and growth code and its version 1 config code. The bridge blocks both.
- The version 1 code still contains 8 odd-address accesses. Version 1 files are refused before it is reached.

## On a real Amiga and Gotek

All of this was on one Amiga with 512 KB of chip memory and 1 MB of fast memory, and a Gotek with FlashFloppy v3.41. It had Kickstart 2.04 at first and was later changed to 1.3. The browser runs successfully on both.

- **v1.5:** a very large folder was listed completely, in reasonable time (Kickstart 2.04). The browser also ran successfully after the change to Kickstart 1.3.
- **v1.4:** sorting, PgUp and PgDn worked.
- **Marking (v1.1 or v1.2):** several disks were marked with F1 and loaded, and the Gotek's rotary knob changed between them.
- **v1.0:** several disks started without problems, about 5 seconds after F10.

These are the user's reports. The config file was compared byte for byte only after the first test build.

First test build:

| Test | Result |
|---|---|
| Browse only | `HXCSDFE.CFG` unchanged, byte for byte |
| F10 on an ADF in a folder | Saved, restarted. The disk itself did not start (possibly the Kickstart version; not investigated) |
| Fire on a demo | Saved, restarted, demo started |

After each launch only the slot 1 record and the selected slot number differed in the config, and Windows' read-only disk check found no problems.

## Not proven

- The speed of the real Gotek. The times below come from the simulation.
- Why some games and demos fail on the test Amiga. With Kickstart 2.04, some started and later stopped with a Guru Meditation (8000 000B seen). More games loaded after the change to Kickstart 1.3, which points to 2.04 for at least some of them. Some still fail, and it is not known whether they do the same without the browser.
- Any other Amiga model, Kickstart or memory size on real hardware.
- How much memory is free on a real Amiga at start. The simulation assumes 512 KB, less the program and 64 KB for the system.
- Launching from a folder inside a folder has only been run in the simulation.
- Long-term use, other cards and other firmware versions.
- **The cause of a corrupted stick during early development, before v1.0, is still unknown.** It has not been seen since.

## Cases

```
PASS  same screens as v49: root, folders, nested folder, parent, cache, rescan  [7 screens]
PASS  same screens as v49: long folder, paging  [7 screens]
PASS  same screens as v49: FAT16, DSKA names  [3 screens]
PASS  F10 on a file in the root folder
PASS  Fire on a file in the root folder
PASS  RETURN on a file in the root folder
PASS  F10 on the last file, upper case .ADF
PASS  F10 in a folder
PASS  Fire in a folder
PASS  F10 in a nested folder
PASS  Fire in a nested folder
PASS  RETURN in a nested folder
PASS  after going back to the parent (cached list)
PASS  after a rescan
PASS  name over 66 characters, disk 1
PASS  name over 66 characters, disk 2 (same first 66)
PASS  accented name
PASS  hidden file (the original selector skips these too)
PASS  several dots in name, read-only
PASS  folder with 61 files spanning clusters, last one
PASS  DSKA name goes to slot 1
PASS  FAT32 with partition table, 512 byte clusters
PASS  FAT32 with partition table, 1024 byte clusters
PASS  FAT32 with partition table, 4096 byte clusters
PASS  FAT32 with partition table, 32768 byte clusters
PASS  FAT32 without partition table, 512 byte clusters
PASS  FAT32 without partition table, 1024 byte clusters
PASS  FAT32 without partition table, 4096 byte clusters
PASS  FAT32 without partition table, 32768 byte clusters
PASS  FAT16 with partition table, 512 byte clusters
PASS  FAT16 with partition table, 1024 byte clusters
PASS  FAT16 with partition table, 4096 byte clusters
PASS  FAT16 with partition table, 32768 byte clusters
PASS  FAT16 without partition table, 512 byte clusters
PASS  FAT16 without partition table, 1024 byte clusters
PASS  FAT16 without partition table, 4096 byte clusters
PASS  FAT16 without partition table, 32768 byte clusters
PASS  file and folders beyond cluster 65535 (high LBA)
PASS  empty HXCSDFE.CFG as shipped
PASS  HXCSDFE.CFG from the project folder
PASS  config fragmented after the part that is used
PASS  program loaded at 7000
PASS  program loaded at C348
PASS  program loaded at 25678
PASS  program loaded at 2C000
PASS  every 2nd read has a damaged sector
PASS  every 3rd read has a damaged sector
PASS  every 5th read has a damaged sector
PASS  command counter starts at 243 and rolls over
PASS  command counter starts at 246 and rolls over
PASS  command counter starts at 249 and rolls over
PASS  command counter starts at 252 and rolls over
PASS  command counter starts at 255 and rolls over
PASS  1000-slot table build gives the same result
PASS  Gotek needs 5 ms per write
PASS  Gotek needs 50 ms per write
PASS  Gotek needs 300 ms per write
PASS  Gotek needs 1500 ms per write
PASS  Gotek needs 5 ms per command
PASS  Gotek needs 50 ms per command
PASS  Gotek needs 300 ms per command
PASS  write of slot record is lost
PASS  write of slot record is corrupted
PASS  write of slot record never completes
PASS  write of slot map is lost
PASS  write of slot map is corrupted
PASS  write of slot map never completes
PASS  write of header is lost
PASS  write of header is corrupted
PASS  write of header never completes
PASS  Gotek stops following the address
PASS  Gotek stops answering before launch
PASS  config sector 0 unreadable
PASS  config sector 2 unreadable
PASS  config sector 3 unreadable
PASS  folder unreadable at launch
PASS  file no longer in the folder
PASS  F10 on a folder
PASS  no HXCSDFE.CFG
PASS  config: version 1
PASS  config: wrong signature
PASS  config: index mode on
PASS  config: two drives per slot
PASS  config: slot map somewhere else
PASS  config: slots somewhere else
PASS  config: slot count 0
PASS  config: slot count too big for the file
PASS  config: file too short
PASS  config: fragmented in the part that is used
PASS  second try works after a lost write
PASS  mark: 2 disks
PASS  mark: 2 disks, chosen in the opposite order
PASS  mark: 1 disk, F10 pressed on another one
PASS  mark: Fire pressed on an unmarked disk
PASS  mark: F10 pressed on a folder
PASS  mark: 5 disks from two folders
PASS  mark: 5 disks from four folders
PASS  mark: a 6th disk is refused
PASS  mark: first of three removed, rest move up
PASS  mark: removed and marked again goes last
PASS  mark: all marks removed, F10 loads the highlighted disk
PASS  mark: rescan clears the marks
PASS  mark: folder ignored
PASS  mark: first and last file of a 61-file folder
PASS  mark: FAT16
PASS  mark: empty config as shipped
PASS  mark: 1000-slot table build gives the same result
PASS  mark: 5 disks, damaged reads (1 in 2)
PASS  mark: 5 disks, damaged reads (1 in 3)
PASS  mark: 5 disks, write 1 is lost
PASS  mark: 5 disks, write 2 is lost
PASS  mark: 5 disks, write 3 is lost
PASS  mark: one of the disks is gone, its name is shown
PASS  mark: second folder unreadable
PASS  mark: still marked after a failed save, second try works
PASS  mark, on screen: numbers in the order chosen
PASS  mark, on screen: numbers move up
PASS  mark, on screen: kept when coming back to a folder
PASS  mark, on screen: not shown in another folder
PASS  mark, on screen: message for a folder
PASS  mark, on screen: message for a 6th disk
PASS  mark, on screen: cleared by a rescan
PASS  folder with 1 items: line under the title
PASS  folder with 399 items: line under the title
PASS  folder with 500 items: line under the title
PASS  folder with 501 items: line under the title
PASS  folder with 998 items: line under the title
PASS  folder with 600 items, last one
PASS  mark: first and last of 600
PASS  large folder: 3238 items on a 512 KB Amiga  [52 s to read and sort]
PASS  large folder: 3238 items, not sorted on the stick  [57 s to read and sort]
PASS  large folder: 3238 items with a 512 KB expansion  [53 s to read and sort]
PASS  large folder: 6000 items with a 512 KB expansion  [94 s to read and sort]
PASS  large folder: 1000 items, FAT32, 1 sectors per cluster  [23 s to read and sort]
PASS  large folder: 1000 items, FAT32, 2 sectors per cluster  [22 s to read and sort]
PASS  large folder: 1000 items, FAT32, 4 sectors per cluster  [23 s to read and sort]
PASS  large folder: 1000 items, FAT32, 8 sectors per cluster  [23 s to read and sort]
PASS  large folder: 1000 items, FAT32, 16 sectors per cluster  [21 s to read and sort]
PASS  large folder: 1000 items, FAT32, 64 sectors per cluster  [19 s to read and sort]
PASS  large folder: 700 items, FAT16, 1 sectors per cluster  [17 s to read and sort]
PASS  large folder: 700 items, folder in pieces, 1 sectors per cluster  [73 s to read and sort]
PASS  large folder: 700 items, FAT16, 4 sectors per cluster  [17 s to read and sort]
PASS  large folder: 700 items, folder in pieces, 4 sectors per cluster  [48 s to read and sort]
PASS  large folder: 700 items, FAT16, 8 sectors per cluster  [15 s to read and sort]
PASS  large folder: 700 items, folder in pieces, 8 sectors per cluster  [26 s to read and sort]
PASS  large folder: 700 items, FAT16, 32 sectors per cluster  [15 s to read and sort]
PASS  large folder: 700 items, folder in pieces, 32 sectors per cluster  [16 s to read and sort]
PASS  large folder: Gotek needs 5 ms per command
PASS  large folder: Gotek needs 50 ms per command
PASS  large folder: Gotek needs 300 ms per command
PASS  large folder: every 2th read damaged
PASS  large folder: every 3th read damaged
PASS  large folder: every 7th read damaged
PASS  large folder: a command is lost while reading ahead
PASS  large folder: unreadable sector, then retry
PASS  large folder: the disk loaded is the highlighted one
PASS  memory: two large folders in turn, parent folder kept
PASS  memory: with an expansion both stay, no second read
PASS  memory: full with 3000 bytes  [37 items fit]
PASS  memory: full with 20000 bytes  [246 items fit]
PASS  memory: full with 60000 bytes  [734 items fit]
PASS  memory: full with 60008 bytes  [734 items fit]
PASS  memory: full with 100000 bytes  [1225 items fit]
PASS  memory: full, last one shown can be loaded
PASS  memory: none at all
PASS  empty folder: message, and back
PASS  memory: nine folders in turn, first one again
PASS  folder warning is still there after a failed launch, gone in the parent
PASS  credits: open with F5, close with F5
PASS  credits: open with F5, close with Fire
PASS  credits: open with F5, close with RETURN
PASS  credits: marked disks load after closing
PASS  credits: opened in a folder, then F10
PASS  sort: names, capitals, numbers, folders first
PASS  sort: the highlighted disk is the one loaded
PASS  sort: folder opens the right one
PASS  sort: marks in name order
PASS  sort: very long names, disk number not visible
PASS  sort: 500 shuffled names, first, last and time  [1.8 s more than for a sorted folder]
PASS  sort: 499 shuffled names, first, last and time  [1.7 s more than for a sorted folder]
PASS  sort: 257 shuffled names, first, last and time  [0.9 s more than for a sorted folder]
PASS  page: down and up through 61 entries
PASS  page: a folder shorter than one screen
PASS  page: load after PgDn
PASS  page: PgUp no longer leaves the folder
PASS  mark: time for 5 disks  [5.8 s from key to reboot]
PASS  timing and stack  [stack 1968 of 8192 bytes, 1.2 s between leaving the Direct Access track and reboot, 5.8 s from key to reboot]
187 of 187 passed
```
