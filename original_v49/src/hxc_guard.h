#ifndef HXC_GUARD_H
#define HXC_GUARD_H
#include "common.h"
#define HXC_GUARD_OK 0
#define HXC_GUARD_MISSING -1
#define HXC_GUARD_INVALID -2
#define HXC_GUARD_IO -3
/* Read-only: validate root HXCSDFE.CFG entry and actual header on media. */
int hxc_guard_locate(uint32_t *first_cluster);
/* Read-only diagnostic; does not modify the configuration. */
int hxc_guard_read_config_sector(uint32_t sector_index, uint8_t *out);
#ifdef ENABLE_EXPERIMENTAL_DA_WRITES
/* Experimental only, disabled by default; not called by menu. */
int hxc_guard_write_config_sector(uint32_t sector_index, const uint8_t *data);
#endif
#endif
