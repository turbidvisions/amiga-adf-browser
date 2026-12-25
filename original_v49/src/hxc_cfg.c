#include "hxc_cfg.h"
/* Offsets verified against upstream flashfloppy-hxc-file-selector/cfg_file.h.
 * Original HxC code copyright (C) 2009-2017 Jean-Francois Del Nero,
 * GPL; this small independent reader does not modify the configuration. */
int hxc_cfg_inspect_header(const uint8_t *p, size_t n,
                           struct hxc_cfg_info *out)
{
    static const char sig[] = "HXCFECFGV";
    unsigned i;
    if (!p || !out || n < 512) return HXC_CFG_BAD_HEADER;
    for (i = 0; i < 9; ++i)
        if (p[i] != (uint8_t)sig[i]) return HXC_CFG_BAD_HEADER;
    if (p[9] != '1' && p[9] != '2') return HXC_CFG_BAD_HEADER;
    out->version = (uint8_t)(p[9] - '0');
    out->slot_count = p[0x16];
    out->selected_slot = p[0x17];
    out->update_counter = le16(p + 0x18);
    out->slots_map_position = le32(p + 0x40);
    out->max_slot_number = le32(p + 0x44);
    out->slots_position = le32(p + 0x48);
    out->drives_per_slot = le32(p + 0x4c);
    return HXC_CFG_OK;
}
