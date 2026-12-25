/*
 * ff_align.h: included before every FlashFloppy module (see tools/build.py).
 *
 * Ubuntu's m68k-linux-gnu-gcc ignores -mstrict-align. When the original
 * ENDIAN_32BIT() is cut down to 16 bits, GCC reads a word from an odd address,
 * which is an address error (crash) on a 68000. These versions give the same
 * result, but load the whole value into a register first. The FlashFloppy
 * sources themselves are not modified.
 */
#ifndef FF_ALIGN_H
#define FF_ALIGN_H

#include "fat_misc.h"

static inline uint32 ff_swap32(uint32 v)
{
    __asm__ ("ror.w #8,%0\n\tswap %0\n\tror.w #8,%0" : "+d" (v) : : "cc");
    return v;
}

static inline uint16 ff_swap16(uint16 v)
{
    __asm__ ("ror.w #8,%0" : "+d" (v) : : "cc");
    return v;
}

#undef ENDIAN_32BIT
#undef ENDIAN_16BIT
#define ENDIAN_32BIT(value) ff_swap32(value)
#define ENDIAN_16BIT(value) ff_swap16(value)

#endif
