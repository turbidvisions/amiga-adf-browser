#ifndef FF_WRITESECTOR_H
#define FF_WRITESECTOR_H
#include <stdint.h>
/* Encode one 512-byte sector as a FlashFloppy "named sector" and send it.
 * The head must already be on the Direct Access cylinder with DF0 selected.
 * Returns 0 when the DMA finished, or a negative ERR_* code. 0 does NOT mean
 * the Gotek stored the sector: the caller must read it back. */
int ff_writesector(uint8_t sectornum, uint8_t *data);
#endif
