/*
 * ff_writesector.c: BuildCylinder() and writesector() extracted from the
 * FlashFloppy file selector, amiga/amiga.c. Changes from the original:
 *  - the finished track goes to v49's hw_write_raw() instead of writetrack()
 *  - the track buffer is static (the whole program is loaded in Chip RAM)
 *  - the selector's read cache flag is dropped (ff_bridge.c has its own)
 *  - crc16_ccitt() is v49's, from da.c (same algorithm and arguments)
 *
 * Modifications for the FlashFloppy project:
 * Copyright (c) 2017 Keir Fraser
 *
 * Original HxC version:
 * Copyright (C) 2009-2017 Jean-Francois DEL NERO
 *
 * This file is part of the FlashFloppy file selector.
 *
 * FlashFloppy file selector may be used and distributed without
 * restriction provided that this copyright statement is not removed from the
 * file and that any derivative work contains the original copyright notice and
 * the associated disclaimer.
 *
 * FlashFloppy file selector is free software; you can redistribute it
 * and/or modify  it under the terms of the GNU General Public License as
 * published by the Free Software Foundation; either version 2 of the License,
 * or (at your option) any later version.
 *
 * FlashFloppy file selector is distributed in the hope that it will be
 * useful, but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 *   See the GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License along
 * with FlashFloppy file selector; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA  02110-1301  USA
 */
#include "ff_writesector.h"
#include "da.h"             /* crc16_ccitt() */
#include "hw.h"             /* hw_write_raw() */
#include "mfm_table.h"
#include "cfg_file.h"
#include "ui_context.h"
#include "errors_def.h"

#define WR_TRACK_BUFFER_SIZE 600

static uint16_t track_buffer_wr[WR_TRACK_BUFFER_SIZE];

/* Fast Bin to MFM converter */
static void BuildCylinder(
    void *mfm_buffer, void *track_data, int size, uint16_t *p_lastbit)
{
    uint8_t byte;
    uint16_t mfm_code;
    uint8_t *in = track_data;
    uint8_t *out = mfm_buffer;
    uint16_t lastbit = *p_lastbit;

    /* MFM Encoding */
    while (size--) {
        byte = *in++;

        mfm_code = MFM_tab[byte] & lastbit;

        *out++ = (uint8_t)(mfm_code >> 8);
        *out++ = (uint8_t)mfm_code;

        lastbit = ~(MFM_tab[byte] << 15);
    }

    *p_lastbit = lastbit;
}

int ff_writesector(uint8_t sectornum, uint8_t *data)
{
    const uint8_t header[4] = { 0xa1, 0xa1, 0xa1, 0x01 };
    uint16_t i, j, lastbit, crc;
    uint8_t byte;

    /* Calculate the data CRC. */
    crc = crc16_ccitt(header, 4, 0xffff);
    crc = crc16_ccitt(&sectornum, 1, crc);
    crc = crc16_ccitt(data, 512, crc);

    /* MFM: pre-gap */
    for (i = 0; i < 12; i++)
        track_buffer_wr[i]=0xAAAA;
    /* MFM: sync */
    track_buffer_wr[i++]=0x4489;
    track_buffer_wr[i++]=0x4489;
    track_buffer_wr[i++]=0x4489;
    lastbit = 0x7FFF;
    /* MFM: Data Address Mark (0x01, secnum). */
    byte = header[3];
    BuildCylinder(&track_buffer_wr[i++], &byte, 1, &lastbit);
    BuildCylinder(&track_buffer_wr[i++], &sectornum, 1, &lastbit);
    /* MFM: 512 bytes data. */
    BuildCylinder(&track_buffer_wr[i], data, 512, &lastbit);
    i += 512;
    /* MFM: CRC. */
    BuildCylinder(&track_buffer_wr[i], &crc, 2, &lastbit);
    i += 2;
    /* MFM: post-gap. */
    byte = 0x4E;
    for (j = 0; j < 4; j++)
        BuildCylinder(&track_buffer_wr[i++], &byte, 1, &lastbit);

    return hw_write_raw(track_buffer_wr, i) ? -ERR_TIMEOUT : ERR_NO_ERROR;
}
