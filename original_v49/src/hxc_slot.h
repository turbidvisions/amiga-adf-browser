#ifndef HXC_SLOT_H
#define HXC_SLOT_H
#include "common.h"
/* Experimental in-memory V2 slot encoder; no disk writes.
 * Caller supplies verified FAT first cluster and image metadata.
 */
#define HXC_SLOT_RECORD_SIZE 64
#define HXC_SLOT_MAP_SIZE 512
#define HXC_SLOT_OK 0
#define HXC_SLOT_INVALID -1
int hxc_v2_encode_slot(uint8_t *record, size_t capacity,
                       const char *name, const char type[3],
                       uint8_t attributes, uint32_t first_cluster,
                       uint32_t image_bytes);
int hxc_v2_mark_slot(uint8_t *map, size_t capacity, unsigned slot);
#endif
