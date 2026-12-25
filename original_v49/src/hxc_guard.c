#include "hxc_guard.h"
#include "fat.h"
#include "da.h"
#include "hxc_cfg.h"

/* Only root-level HXCSDFE.CFG is accepted. No directory recursion. */
static uint32_t cfg_cluster;
static unsigned cfg_count;
static int cfg_invalid;
static uint8_t sector_buffer[DA_NR_DATA_SEC*DA_SEC_SZ];

static int same_name(const char *a, const char *b)
{
    unsigned i=0;
    for (;;) {
        unsigned char x=(unsigned char)a[i], y=(unsigned char)b[i];
        if (x>='a' && x<='z') x=(unsigned char)(x-32);
        if (y>='a' && y<='z') y=(unsigned char)(y-32);
        if (x!=y) return 0;
        if (!x) return 1;
        ++i;
    }
}
static void find_config(const char *name, uint32_t size,
                        uint8_t attr, uint32_t cluster)
{
    if (!same_name(name,"HXCSDFE.CFG")) return;
    ++cfg_count;
    if ((attr & FAT_ATTR_DIR) || size!=65536u || cluster<2)
        cfg_invalid=1;
    else
        cfg_cluster=cluster;
}

int hxc_guard_locate(uint32_t *first_cluster)
{
    uint32_t lba, base;
    unsigned off;
    struct hxc_cfg_info info;
    cfg_count=0; cfg_cluster=0; cfg_invalid=0;
    if (!first_cluster) return HXC_GUARD_INVALID;
    if (fat_scan_root_meta(find_config)!=FAT_OK) return HXC_GUARD_IO;
    if (!cfg_count) return HXC_GUARD_MISSING;
    if (cfg_count!=1 || cfg_invalid) return HXC_GUARD_INVALID;
    if (fat_file_sector_lba(cfg_cluster,0,&lba)!=FAT_OK)
        return HXC_GUARD_IO;
    base=lba & ~(uint32_t)(DA_NR_DATA_SEC-1);
    off=(unsigned)(lba-base);
    if (da_read_lba(base,sector_buffer)!=DA_OK) return HXC_GUARD_IO;
    if (hxc_cfg_inspect_header(sector_buffer+off*DA_SEC_SZ,DA_SEC_SZ,&info)
        !=HXC_CFG_OK || info.version!=2 || info.max_slot_number!=1000u ||
        info.slots_map_position!=2u || info.slots_position!=3u ||
        info.drives_per_slot!=1u)
        return HXC_GUARD_INVALID;
    *first_cluster=cfg_cluster;
    return HXC_GUARD_OK;
}

/* Read-only diagnostic: resolve a configuration-relative sector through FAT. */
int hxc_guard_read_config_sector(uint32_t sector_index, uint8_t *out)
{
    uint32_t cluster,lba,base;
    unsigned offset,i;
    if (!out || sector_index>=128u) return HXC_GUARD_INVALID;
    if (hxc_guard_locate(&cluster)!=HXC_GUARD_OK) return HXC_GUARD_INVALID;
    if (fat_file_sector_lba(cluster,sector_index,&lba)!=FAT_OK)
        return HXC_GUARD_IO;
    base=lba & ~(uint32_t)(DA_NR_DATA_SEC-1);
    offset=(unsigned)(lba-base);
    if (da_read_lba(base,sector_buffer)!=DA_OK) return HXC_GUARD_IO;
    for (i=0;i<DA_SEC_SZ;i++) out[i]=sector_buffer[offset*DA_SEC_SZ+i];
    return HXC_GUARD_OK;
}

#ifdef ENABLE_EXPERIMENTAL_DA_WRITES
int hxc_guard_write_config_sector(uint32_t sector_index,const uint8_t *data)
{
    uint32_t cluster,lba;
    if (!data || sector_index<2 || sector_index>=128)
        return HXC_GUARD_INVALID;
    if (hxc_guard_locate(&cluster)!=HXC_GUARD_OK)
        return HXC_GUARD_INVALID;
    if (fat_file_sector_lba(cluster,sector_index,&lba)!=FAT_OK)
        return HXC_GUARD_IO;
    return da_write_sector_checked(lba,data)==DA_OK ? HXC_GUARD_OK : HXC_GUARD_IO;
}
#endif
