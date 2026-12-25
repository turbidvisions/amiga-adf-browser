# Careful first test on your own Gotek

Optional, for anyone who wants to check the program before trusting it with a full stick. A stick was corrupted during early development, before v1.0. The cause was never found, and it has not been seen since.

**Before**

1. Copy everything on your normal stick or card to the PC. Check that the copy of `HXCSDFE.CFG` opens and is 65,536 bytes. Put the original away.
2. Check the FlashFloppy version on the Gotek's display at power-up. The program was checked against version 3.41 source.
3. Format a spare USB stick as FAT32 (this erases it). Copy to it `ff.cfg`, `HXCSDFE.CFG`, and a few ADFs, some in a folder and one in a folder inside that.
4. Copy `output/AUTOBOOT.HFE` to its root. Keep a copy of that stick's `HXCSDFE.CFG` on the PC as `before.cfg`.

**Test 1: browse only.** Start with slot 0. Move around, open folders, go back, rescan. Switch off, and compare `HXCSDFE.CFG` with `before.cfg` on the PC. They must be identical. Stop if they are not.

**Test 2: one save.** Start with slot 0, choose an ADF in the root folder, press F10. Wait for the restart. If an error appears, photograph it and do not try again.

**Test 3: check the stick on the PC before going on.** Save its `HXCSDFE.CFG` as `after.cfg` and run Windows' error check on the stick **without** letting it repair anything. In PowerShell:

```
fc.exe /b before.cfg after.cfg
```

For one disk, differences are expected only at 17, 50 to 53, 400 and 640 to 67F (hexadecimal). With more disks marked, 680 to 77F can change too.

**Test 4.** Repeat from a folder and a nested folder, once with F10 and once with Fire.

Slot 1 stays selected after power-off. Select slot 0 on the Gotek to get the browser back.
