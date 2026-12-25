/*
 * da.h: FlashFloppy "Direct Access" protocol (HxC compatible).
 * At cylinder 255 the Gotek presents an IBM MFM track of nine 512-byte
 * sectors: sector 0 holds status and commands, sectors 1..8 are raw sectors
 * of the USB stick starting at the chosen LBA address.
 */
#ifndef DA_H
#define DA_H

#include "common.h"

#define DA_CYL           255
#define DA_SEC_SZ        512
#define DA_NR_DATA_SEC   8
#define DA_BLOCK_SZ      (DA_NR_DATA_SEC * DA_SEC_SZ)

#define DA_CMD_NOP           0
#define DA_CMD_SET_LBA       1
#define DA_CMD_SELECT_IMAGE  4

struct da_status {
    char     fw_ver[13];      /* e.g. "FF-v3.44" */
    uint32_t lba_base;
    uint8_t  cmd_cnt;
    uint8_t  write_cnt;       /* data sectors the Gotek has written */
    uint8_t  last_cmd_status; /* 0 = OK */
    uint8_t  nr_sec;
    uint16_t current_index;   /* mounted slot (DSKAxxxx) */
};

/* Errors */
#define DA_OK          0
#define DA_ERR_NOSIG  -1   /* no Direct Access reply */
#define DA_ERR_CMD    -2   /* command refused */
#define DA_ERR_READ   -3   /* sectors could not be read */

int  da_enter(struct da_status *st);       /* moves the head to cylinder 255 */
void da_leave(void);                       /* back to cylinder 0 (the image is remounted) */
int  da_status(struct da_status *st);
int  da_command(uint8_t cmd, const uint8_t *param, unsigned plen,
                struct da_status *st);
/* Reads 8 consecutive sectors of the USB stick, starting at lba. */
int  da_read_lba(uint32_t lba, uint8_t *dst);
/* Starts reading the 8 sectors at lba and returns. The next call must be
 * da_read_lba(), which then takes them (or reads others), or
 * da_prefetch_cancel(). */
void da_prefetch(uint32_t lba);
void da_prefetch_cancel(void);

/*
 * Block cache, used only while an ADF is being launched. da_cache_start()
 * empties it, so every launch works from data read during that launch.
 * While it is on, da_read_lba() uses it too.
 */
void da_cache_start(void);
void da_cache_stop(void);
/* The 8 sectors at base (a multiple of 8), or NULL if they can't be read.
 * fresh: only accept data read from the stick after the last sector write. */
const uint8_t *da_block(uint32_t base, int fresh);

/* Writing one sector: da_window_ready() says whether the Gotek's last status
 * already shows this window. Call da_write_begin() just before sending, then
 * da_write_readback() to wait until the Gotek has counted the write and to
 * read the window again. NULL if that did not happen. */
int  da_window_ready(uint32_t base);
void da_write_begin(uint32_t base);
const uint8_t *da_write_readback(uint32_t base);

uint16_t crc16_ccitt(const uint8_t *p, unsigned n, uint16_t crc);

#endif
