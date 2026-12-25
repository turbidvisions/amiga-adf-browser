# v1.5 (23 December 2026)

- The limit of 500 items per folder is gone. Lists use the memory the Amiga has free, and names take only their real length.
- Folders are read about twice as fast: the next part is requested while the last one is handled, and the slowest routines were rewritten (`src/mfm.S`, `src/da.c`, `src/fat.c`).
- A count shows the progress while a folder is read.
- Folders that were read stay in memory as long as there is room (up to 8, before 2). R now reads every folder again.
- An empty folder now shows its message, which was wiped at once before.
- The program itself takes 153,848 bytes at start (before 274,948).

# v1.4 (22 December 2026)

- Folders and ADFs are listed in name order, folders first. Before, they were in the order stored on the stick.
- PgUp and PgDn (9 and 3 on the number pad) move one full screen. Before, 9 went back to the parent folder.
- Memory at start is 274,948 bytes.

# v1.3 (22 December 2026)

- The title now ends with "Brought to you in 2026 by -=< TurbidVisions >=-".
- F5 shows a credits screen with the authors of the code this program is built from.
- Added the MIT licence of Gotek Menu for Amiga 1000, which earlier packages left out.
- The tests run in several processes at once. Memory at start is 273,148 bytes.

# v1.2 (22 December 2026)

- A folder can now show 500 items instead of 400.
- If a folder has more, the line under the title turns yellow and gives the total. Before, extra items were left out silently.
- Each file name is now stored once instead of twice, so memory at start fell to 272,176 bytes (v1.1: 329,108).
- The line under the title is shown again after a failed launch.

# v1.1 (22 December 2026)

- F1 marks up to five disks, with a yellow number for the slot. F10 (or Fire) saves them to slots 1 to 5 and restarts with slot 1 selected.
- Marks are kept across folders, and after a failed save. R clears them.
- The same three config sectors are written as for one disk, with the same checks. Nothing is written unless every marked disk was found.
- If a disk is not found, the error screen names it.
- The screen has a second bitplane for the yellow numbers. Memory at start is 329,108 bytes (v1.0: 310,696).

# v1.0 (22 December 2026)

First named release. Changes from the first test build:

- Faster launch: about 5.5 seconds from F10 to reboot in the simulation, where the first test build took 20.3 (about 15 on the real machine). Folders open faster too.
  - The track is decoded while it is being read, and the read stops once everything needed has arrived.
  - Each block of the stick is read once per launch and then kept. The cache is emptied at the start of every launch.
  - After a sector is sent, the program waits for the Gotek's own write counter and then reads the sector back, instead of sending another command first.
  - The pause after leaving Direct Access is 0.3 seconds instead of 1.7. The original selector has none.
  - The save checks are the same: every sector is read back and compared, with no reboot and no retry on any error.
- Removed the disk diagnostics from the loading and error screens and from the line under the title.
- Removed "FlashFloppy slot 1 launch" from the title.
- Translated the French comments and build messages to English.
- Memory at start is 310,696 bytes (first test build: 290,364, v49: 297,676).

# First test build, changes from v49

- F10, Fire, RETURN and Space on an ADF use one launch routine: save to slot 1, verify, restart.
- Removed from `main.c`: the read-only slot 1 preview, the config header check screen, and direct mounting of `DSKAnnnn` files.
- Title, help and hint lines reworded. Browsing, caching, sorting, input and hardware start-up were unchanged.
- Added the original `config_file.c` and FAT library, used through `integration/ff_bridge.c`.
- `writesector()` from the selector's `amiga.c` is extracted into `ff_writesector.c` and sends through v49's disk routine.
- `conf.h` keeps 8 slots in memory instead of 1000 (only the sector holding slot 1 is written). A 1000-slot build gives the same result.
- `ff_align.h` replaces FlashFloppy's byte-swap macro. Ubuntu's 68000 compiler ignores `-mstrict-align` and turned the original into odd-address reads that crash a 68000.
- `build.py` drops unused code and refuses to build if odd-address accesses appear. Memory at start was 290,364 bytes.
- `ENABLE_EXPERIMENTAL_DA_WRITES` stays off and its code is not in the program.
