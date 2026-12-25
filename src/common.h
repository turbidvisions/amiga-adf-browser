/*
 * common.h: shared types and helpers for the Amiga ADF browser
 */
#ifndef COMMON_H
#define COMMON_H

#include <stdint.h>
#include <stddef.h>

/* Little-endian reads from a byte buffer (independent of the CPU). */
static inline uint16_t le16(const uint8_t *p)
{
    return (uint16_t)(p[0] | (p[1] << 8));
}
static inline uint32_t le32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8)
        | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

void *mem_set(void *d, int c, size_t n);
void *mem_cpy(void *d, const void *s, size_t n);
int str_len(const char *s);

/* Image prefix in indexed mode (indexed-prefix in FF.CFG). */
#define INDEX_PREFIX "DSKA"

#endif
