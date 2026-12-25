/*
 * ff_bridge.h: assign ADFs to slots 1 to 5 of HXCSDFE.CFG with the original
 * FlashFloppy selector code, using v49's Direct Access and disk hardware.
 */
#ifndef FF_BRIDGE_H
#define FF_BRIDGE_H
#include <stdint.h>

/* Bridge errors. Smaller values (-1 to -21) are the selector's own ERR_*. */
#define FF_ERR_NO_GOTEK    -101  /* no Direct Access reply */
#define FF_ERR_READ        -102  /* a sector could not be read */
#define FF_ERR_NO_CFG      -103  /* no single HXCSDFE.CFG in the root */
#define FF_ERR_LAYOUT      -104  /* not the V2, one-drive, slot-mode layout */
#define FF_ERR_FRAGMENTED  -105  /* first four sectors not contiguous */
#define FF_ERR_MISMATCH    -106  /* the two FAT readers disagree */
#define FF_ERR_NO_FILE     -107  /* selected ADF not found again */
#define FF_ERR_REFUSED     -108  /* write outside the three allowed sectors */
#define FF_ERR_WINDOW      -109  /* Gotek did not move the sector window */
#define FF_ERR_WRITE       -110  /* disk DMA write failed */
#define FF_ERR_VERIFY      -111  /* read-back differs from what was sent */

/*
 * Puts disk[0] in slot 1, disk[1] in slot 2 and so on, and selects slot 1.
 * Other slots keep what they had. Nothing is written unless every disk was
 * found. Directory and file are given by FAT cluster (0 = root directory).
 * Returns 0 ONLY when the three config sectors were written and read back
 * identical. The head is then still on the Direct Access cylinder: the caller
 * calls da_leave(), which makes the Gotek load the new slot, and reboots.
 * Any other value is negative: do not reboot. Nothing is ever retried.
 */
#define FF_MAX_DISKS 5
struct ff_disk {
    uint32_t dir_cluster, cluster, size;
};
int ff_launch(const struct ff_disk *disk, unsigned count);

/* After FF_ERR_NO_FILE: which disk was not found (1 = first), else 0. */
extern unsigned ff_missing_disk;

/* Sector writes sent by the last call. 0 = the config was not touched. */
extern unsigned ff_writes_sent;

const char *ff_error_text(int err);
#endif
