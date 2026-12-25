#ifndef HXC_CFG_H
#define HXC_CFG_H
#include "common.h"
/* Read-only 512-byte HxC config header validation. No writes or slot changes. */
#define HXC_CFG_OK 0
#define HXC_CFG_BAD_HEADER -1
struct hxc_cfg_info {
    uint8_t version;
    uint8_t slot_count;
    uint8_t selected_slot;
    uint16_t update_counter;
    uint32_t slots_map_position;
    uint32_t max_slot_number;
    uint32_t slots_position;
    uint32_t drives_per_slot;
};
int hxc_cfg_inspect_header(const uint8_t *header, size_t length,
                           struct hxc_cfg_info *info);
#endif
