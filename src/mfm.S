/*
 * mfm.S: decodes the 512 bytes of a sector and computes their CRC.
 *
 * uint16_t mfm_sector(const uint16_t *mfm, uint8_t *dst, const uint8_t *tab,
 *                     uint16_t crc);
 * tab: four tables of 256 bytes: data bits of the first and second half of an
 * MFM word, then the high and low bytes of the CRC-CCITT table.
 */
        .text
        .globl  mfm_sector
mfm_sector:
        movem.l %d2-%d5/%a2-%a5,-(%sp)  /* 32 bytes */
        move.l  36(%sp),%a0
        move.l  40(%sp),%a1
        move.l  44(%sp),%a2             /* first half */
        lea     256(%a2),%a3            /* second half */
        lea     512(%a2),%a4            /* CRC, high bytes */
        lea     768(%a2),%a5            /* CRC, low bytes */
        moveq   #0,%d0
        moveq   #0,%d2                  /* CRC, high byte */
        moveq   #0,%d3                  /* CRC, low byte */
        move.b  50(%sp),%d2
        move.b  51(%sp),%d3
        move.w  #511,%d5
1:      move.b  (%a0)+,%d0
        move.b  0(%a2,%d0.w),%d1
        move.b  (%a0)+,%d0
        or.b    0(%a3,%d0.w),%d1
        move.b  %d1,(%a1)+
        eor.b   %d1,%d2
        move.b  0(%a4,%d2.w),%d4
        eor.b   %d3,%d4
        move.b  0(%a5,%d2.w),%d3
        move.b  %d4,%d2
        dbra    %d5,1b
        moveq   #0,%d0
        move.b  %d2,%d0
        lsl.w   #8,%d0
        move.b  %d3,%d0
        movem.l (%sp)+,%d2-%d5/%a2-%a5
        rts
