[README.md](https://github.com/user-attachments/files/36821545/README.md)
# Amiga ADF Browser

**Pick disk images for your FlashFloppy Gotek on the Amiga's own screen, then restart straight into them.**

If your Gotek holds hundreds or thousands of ADF files, finding one on its small display takes a lot of scrolling. This browser starts from the Gotek like a floppy disk and shows your folders and disks as a full-screen list, sorted by name. Choose one disk, or mark up to five for a multi-disk game or demo. The browser puts them in the Gotek's slots and restarts the Amiga with the first one in the drive.

![A folder with three disks of one set marked for loading](docs/images/marked-disks.png)

## Features

- **Full-screen browsing** of the folders and ADFs on the Gotek's USB stick, with the keyboard or a joystick.
- **Up to five disks at once.** Mark them in the order you want, even from different folders, then change between them with the Gotek's buttons or knob.
- **Large collections.** There is no fixed limit to the items in a folder. The limit is the Amiga's free memory: about 3,500 items with long names in 512 KB.
- **Sorted by name**, folders first, with Disk 2 before Disk 10.
- **Quick to load.** Saving takes about 5 seconds before the Amiga restarts.
- **Quick to return.** Folders you have opened stay in memory while there is room.
- **Careful saving.** Each write to the stick is read back and checked. The Amiga restarts only if everything matches.

## What you need

- An Amiga that starts from the Gotek as its first floppy drive (DF0:).
- A Gotek running [FlashFloppy](https://github.com/keirf/flashfloppy). The browser was tested with version 3.41.
- A USB stick formatted as FAT32 or FAT16, holding your own ADF files. No games, demos or Kickstart files are included here.

So far, the browser is confirmed on one real Amiga, with Kickstart 2.04 and later 1.3, 512 KB of chip memory and 1 MB of fast memory. Reports from other models are welcome under [Issues](../../issues).

## Install

1. **Copy everything on your USB stick to your PC as a backup.**
2. Look in the top folder of the stick for a file called `HXCSDFE.CFG`, which holds the Gotek's slots.
   - If it is there, keep it, and skip the next line. Copying the empty one over it would clear your slots.
   - If it is not there, download `HXCSDFE.CFG` from the [latest release](../../releases/latest) and copy it to the top folder. It is an empty one, with no disks in its slots.
3. If the stick already has a file called `AUTOBOOT.HFE`, rename it to `AUTOBOOT_OLD.HFE`. That is the file selector you use now.
4. Download `AUTOBOOT.HFE` from the [latest release](../../releases/latest) and copy it to the top folder of the stick.
5. If there is a file called `ff.cfg` on the stick, open it in Notepad. If it has the line `nav-mode = indexed`, change that to `nav-mode = default`.
6. Eject the stick safely, put it in the Gotek, and select slot 0. With FlashFloppy's normal settings, pressing both Gotek buttons together does this.
7. Switch on the Amiga. The browser starts.

To go back to your old selector, delete `AUTOBOOT.HFE` and give `AUTOBOOT_OLD.HFE` its old name again.

## Use

1. Move with the cursor keys or a joystick. RETURN or Fire opens a folder, and Left goes back.
2. For one disk, highlight it and press F10, RETURN or Fire.
3. For several disks, press F1 on each one in the order you want them, then press F10.
4. Wait for the restart. Do not switch off while it says "Saving".

**To get the browser back, select slot 0 on the Gotek and restart the Amiga.** The Gotek stays on slot 1 after a launch, even after you switch off.

| Key | What it does |
|---|---|
| Up, Down, joystick | Move |
| PgUp, PgDn (9 and 3 on the number pad) | Move one full screen |
| RETURN or Fire on a folder, Left | Open the folder, go back |
| F1 | Mark a disk. A yellow number shows its slot. F1 again removes the mark, and later numbers move up |
| F10, or RETURN or Fire on a disk | Load the marked disks and restart. With none marked, load the highlighted disk in slot 1 |
| R | Read the stick again. This clears the marks |
| F5 | Show the credits |

## Screenshots

These pictures come from version 1.5 running in a simulated Amiga. The disk names are made up.

**A folder with 803 disks**

![A large folder, three screens down](docs/images/large-folder.png)

**Saving three marked disks before the restart**

![The loading screen with three disk names](docs/images/loading.png)

**Credits (F5)**

![The credits screen](docs/images/credits.png)

## Good to know

- **Some disks do not run on every Amiga.** On the test Amiga with Kickstart 2.04, some games and demos started and then stopped with a Guru Meditation. After its Kickstart was changed to 1.3, more games loaded, so Kickstart 2.04 was probably the reason for at least some of them. Some still fail, and the reason for those is not known.
- Large folders take time to read the first time: in the simulation, about 20 seconds for 1,000 items with long names, and just under a minute for 3,200. If a folder does not fit in memory, the line under the title turns yellow and says how many items are shown.
- If a save fails after its first write, the slots may be partly saved, and the error screen says so. Restore `HXCSDFE.CFG` from your backup.
- Slots you did not fill keep their old disks, so an earlier set can still be in the slots after yours.
- If you move or replace ADFs on the stick, load them again from the browser. The slots remember where a file was stored, not its name.
- Files named `DSKAnnnn` are listed before the other ADFs.
- ADFs marked hidden or system show in the list but cannot be launched.
- The browser lists `.adf` files only.
- A stick was corrupted during early development, before version 1.0. The cause was never found, and it has not been seen since. Please keep your backup. [HARDWARE_TEST.md](docs/HARDWARE_TEST.md) describes a careful first test with a spare stick.

## Ideas and problems

If you have an idea for a new feature, or something does not work, open the [Issues](../../issues) tab at the top of this page and click **New issue**. You need a free GitHub account.

For a problem, please include:

- your Amiga model, Kickstart version and memory
- the FlashFloppy version, which the Gotek's display shows when it is switched on
- what you did, and what the screen showed. A photo helps.

## For developers

What happens on launch:

1. `HXCSDFE.CFG` is located and its layout is checked. Anything unexpected stops here, before any write.
2. Each chosen file is found again by its position on the stick, so long names that look alike cannot be mixed up.
3. FlashFloppy's own `save_cfg_file()` writes three sectors: the slot records, the slot map, then the header that selects slot 1.
4. Each sector is read back and compared before the next is sent. At the end all three are compared again.
5. Only then does the drive leave Direct Access mode, and the Amiga restarts. After any error there is no restart and no retry.

| Folder | Contents |
|---|---|
| `output/` | The finished program: `AUTOBOOT.HFE`, and the same disk as `DSKA0001_MENU.adf`. Also an empty `HXCSDFE.CFG` for new sticks |
| `src/`, `boot/` | The browser |
| `flashfloppy/` | Original FlashFloppy file selector modules, unmodified |
| `integration/` | The small bridge between the two |
| `original_v49/`, `patches/` | The prototype this version was built from, and the differences |
| `tools/` | Build scripts |
| `tests/` | A simulated Amiga and Gotek, and the test cases |

[BUILDING.md](docs/BUILDING.md) explains how to build it, [TEST_RESULTS.md](docs/TEST_RESULTS.md) lists what was and was not tested, and [CHANGELOG.md](CHANGELOG.md) lists the changes in each version.

## Credits

| Work | Author | Licence |
|---|---|---|
| [Gotek Menu for Amiga 1000](https://github.com/sohappy/Gotek-Menu-for-Amiga-1000), the menu this browser grew from | OlivierS. (sohappy), France | MIT |
| [FlashFloppy](https://github.com/keirf/flashfloppy) and its [file selector](https://github.com/keirf/flashfloppy-hxc-file-selector) | Keir Fraser | GPL v3 for the file selector |
| HxC Floppy Emulator file selector, the original of the FlashFloppy one | Jean-François DEL NERO (HxC2001) | GPL v2 or later |
| FAT16/32 File IO Library | Ultra-Embedded.com (Rob Riglar) | GPL v2 or later |
| 8x8 font | Daniel Hepper | Public domain |

This is an independent project. It is not an official part of FlashFloppy or HxC.

## Licence

Amiga ADF Browser, Copyright (C) 2026 TurbidVisions and the authors listed above.

This program is free software: you can redistribute it and/or modify it under the terms of the GNU General Public License, version 3. See [LICENSE](LICENSE). It comes with no warranty. The notices of the work it is built from are in [LICENSES](LICENSES/README.md) and must stay with it.
