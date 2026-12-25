#include "hxc_slot.h"
/* Layout from keirf/flashfloppy-hxc-file-selector cfg_file.h:
 * disk_in_drive_v2: type[3], attributes, firstCluster, size, name[52].
 * GPL upstream copyright Jean-Francois Del Nero, 2009-2017.
 * This independent implementation is in-memory only.
 */
int hxc_v2_encode_slot(uint8_t *p, size_t cap, const char *name,
                       const char type[3], uint8_t attr,
                       uint32_t cluster, uint32_t bytes)
{
    unsigned i;
    if (!p || !name || !type || cap < 64 || !cluster) return HXC_SLOT_INVALID;
    for (i=0; name[i] && i<52; ++i) {
        if ((unsigned char)name[i] < 32) return HXC_SLOT_INVALID;
    }
    if (i == 0 || i >= 52 || name[i]) return HXC_SLOT_INVALID;
    for (i=0;i<64;i++) p[i]=0;
    for (i=0;i<3;i++) p[i]=(uint8_t)type[i];
    p[3]=attr;
    for (i=0;i<4;i++) {
        p[4+i]=(uint8_t)(cluster>>(8*i));
        p[8+i]=(uint8_t)(bytes>>(8*i));
    }
    for (i=0;name[i];i++) p[12+i]=(uint8_t)name[i];
    return HXC_SLOT_OK;
}
int hxc_v2_mark_slot(uint8_t *map, size_t cap, unsigned slot)
{
    if (!map || cap < HXC_SLOT_MAP_SIZE || slot >= 1000) return HXC_SLOT_INVALID;
    map[slot>>3] |= (uint8_t)(0x80u >> (slot&7));
    return HXC_SLOT_OK;
}
