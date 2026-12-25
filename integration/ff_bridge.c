/*
 * ff_bridge.c: the only link between the v49 browser and the original
 * FlashFloppy selector modules (config_file.c and fat32/, both unmodified).
 *
 * getext(), the filling of the slot record and the slot assignment come
 * from the selector's fectrl.c:
 *   Copyright (C) 2009-2017 Jean-Francois DEL NERO, GPL v2 or later.
 *   This copyright statement must not be removed. See LICENSES/.
 */
#include <string.h>
#include <stdint.h>

#include "cfg_file.h"
#include "conf.h"
#include "ui_context.h"
#include "gui_utils.h"
#include "errors_def.h"
#include "fat_opts.h"
#include "fat_misc.h"
#include "fat_defs.h"
#include "fat_filelib.h"
#include "config_file.h"
#include "media_access.h"

#include "da.h"
#include "fat.h"
#include "ff_writesector.h"
#include "ff_bridge.h"

/* fat.c, v49: exact lookup of HXCSDFE.CFG in the root directory. */
extern int fat_v40_find_hxc(uint32_t *, uint32_t *, unsigned *, unsigned *);

/* Globals config_file.c expects from fectrl.c. */
disk_in_drive_v2 disks_slots[MAX_NUMBER_OF_SLOT];
static ui_context ctx;

/* The layout this bridge accepts. */
#define CFG_SECTORS   4         /* header, unused, slot map, slots 0-7 */
#define SEC_HEADER    0
#define SEC_MAP       2
#define SEC_SLOTS     3

unsigned ff_writes_sent;
static int      ff_err;                 /* first error seen by a callback */
static uint32_t cfg_lba;                /* LBA of the config's first sector */
static int      cfg_lba_known;

/* config_file.c shows its progress with this. v49 owns the screen. */
int hxc_printf_box(ui_context *c, char *chaine, ...)
{
    (void)c;
    (void)chaine;
    return 0;
}

static int fail(int err)
{
    if (!ff_err)
        ff_err = err;
    return ff_err;
}

/* ------------------------------------------------------------------ */
/* Sector access through v49's Direct Access code                        */

static uint8_t *get_sector_from(uint32_t lba, int fresh)
{
    uint32_t base = lba & ~(uint32_t)(DA_NR_DATA_SEC - 1);
    const uint8_t *p = da_block(base, fresh);
    if (!p) {
        fail(FF_ERR_READ);
        return NULL;
    }
    return (uint8_t *)p + (lba - base) * DA_SEC_SZ;
}

/* Each block is read from the stick once per launch, then kept. */
static uint8_t *get_sector(uint32_t lba)
{
    return get_sector_from(lba, 0);
}

static int same(const uint8_t *a, const uint8_t *b, unsigned n)
{
    while (n--)
        if (*a++ != *b++)
            return 0;
    return 1;
}

/* FAT library callbacks: 1 = success, 0 = failure. */
static int bridge_read(uint32 sector, uint8 *buffer, uint32 count)
{
    while (count--) {
        const uint8_t *p = get_sector(sector++);
        if (!p)
            return 0;
        memcpy(buffer, p, DA_SEC_SZ);
        buffer += DA_SEC_SZ;
    }
    return 1;
}

/* Accepts only the three config sectors a save of slots 1 to 5 touches, sends each
 * once, and reads it back before reporting success. */
static int bridge_write(uint32 sector, uint8 *buffer, uint32 count)
{
    uint8_t prm[6] __attribute__((aligned(4)));
    uint32_t base, off;
    const uint8_t *p;

    if (ff_err)
        return 0;
    off = sector - cfg_lba;
    if (!cfg_lba_known || count != 1 ||
        (off != SEC_HEADER && off != SEC_MAP && off != SEC_SLOTS)) {
        fail(FF_ERR_REFUSED);
        return 0;
    }

    base = sector & ~(uint32_t)(DA_NR_DATA_SEC - 1);
    /* Move the Gotek's window, unless its last status already shows it. */
    if (!da_window_ready(base)) {
        prm[0] = (uint8_t)base;
        prm[1] = (uint8_t)(base >> 8);
        prm[2] = (uint8_t)(base >> 16);
        prm[3] = (uint8_t)(base >> 24);
        prm[4] = 0;
        prm[5] = DA_NR_DATA_SEC;
        if (da_command(DA_CMD_SET_LBA, prm, 6, NULL) != DA_OK ||
            !da_window_ready(base)) {
            fail(FF_ERR_WINDOW);
            return 0;
        }
    }

    da_write_begin(base);
    ff_writes_sent++;
    if (ff_writesector((uint8_t)(sector - base + 1), buffer) != ERR_NO_ERROR) {
        fail(FF_ERR_WRITE);
        return 0;
    }

    /* Read back once the Gotek has counted the write. If it never does, look
     * at what is on the stick: only an exact match may pass. */
    p = da_write_readback(base);
    if (p)
        p += (sector - base) * DA_SEC_SZ;
    else
        p = get_sector_from(sector, 1);
    if (!p)
        return 0;
    if (!same(p, buffer, DA_SEC_SZ)) {
        fail(FF_ERR_VERIFY);
        return 0;
    }
    return 1;
}

/* ------------------------------------------------------------------ */
/* Read-only checks made before anything is written                      */

static int check_layout(const uint8_t *h, uint32_t size)
{
    const cfgfile *c = (const cfgfile *)h;
    uint32_t max;

    if (strncmp(c->signature, "HXCFECFGV2", 10) || c->index_mode)
        return 0;
    max = le32((const uint8_t *)&c->max_slot_number);
    return le32((const uint8_t *)&c->slots_map_position) == SEC_MAP
        && le32((const uint8_t *)&c->slots_position) == SEC_SLOTS
        && le32((const uint8_t *)&c->number_of_drive_per_slot) == 1
        && max >= 8 && max <= 4096
        && size >= SEC_SLOTS * DA_SEC_SZ + max * sizeof(disk_in_drive_v2);
}

static int locate_config(void)
{
    uint32_t cluster, size, lba, i;
    unsigned seen, matches;
    const uint8_t *p;

    if (fat_v40_find_hxc(&cluster, &size, &seen, &matches) != FAT_OK)
        return FF_ERR_READ;
    if (matches != 1 || cluster < 2)
        return FF_ERR_NO_CFG;
    if (size < CFG_SECTORS * DA_SEC_SZ)
        return FF_ERR_LAYOUT;
    /* fl_fswrite() ignores the FAT chain, so the sectors it will reach must
     * be the ones the chain really gives. */
    for (i = 0; i < CFG_SECTORS; i++) {
        if (fat_file_sector_lba(cluster, i, &lba) != FAT_OK)
            return FF_ERR_READ;
        if (i == 0)
            cfg_lba = lba;
        else if (lba != cfg_lba + i)
            return FF_ERR_FRAGMENTED;
    }
    p = get_sector(cfg_lba);
    if (!p)
        return FF_ERR_READ;
    if (!check_layout(p, size))
        return FF_ERR_LAYOUT;
    cfg_lba_known = 1;
    return 0;
}

/* What the original code loaded must be what v49's own FAT reader finds. */
static int check_loaded(void)
{
    const uint8_t *p = get_sector(cfg_lba + SEC_HEADER);
    if (!p)
        return FF_ERR_READ;
    if (!same(p, cfgfile_header, DA_SEC_SZ))
        return FF_ERR_MISMATCH;
    p = get_sector(cfg_lba + SEC_MAP);
    if (!p)
        return FF_ERR_READ;
    return same(p, ctx.slot_map, DA_SEC_SZ) ? 0 : FF_ERR_MISMATCH;
}

/* ------------------------------------------------------------------ */
/* From the selector's fectrl.c                                          */

static int getext(char * path,char * exttodest)
{
    int i;

    i = 0;
    while(path[i] && i<256)
    {
        i++;
    }

    while( i && path[i]!='.')
    {
        i--;
    }

    if(path[i]=='.')
    {
        i++;
        exttodest[0] = path[i];
        exttodest[1] = path[i+1];
        exttodest[2] = path[i+2];

        // Remove trailing space
        i = 2;
        while(i>=0 && exttodest[i]==' ')
        {
            exttodest[i] = 0;
            i--;
        }
    }

    return 0;
}

static fl_dirent dir_entry;

static disk_in_drive_v2 new_slot[FF_MAX_DISKS];
unsigned ff_missing_disk;

/* Builds a slot record from dir_entry. Kept as a function of its own so that
 * GCC addresses the record from its even start (see tools/check_align.py). */
static __attribute__((noinline)) void fill_record(disk_in_drive_v2 *rec)
{
    int j;
    memset(rec, 0, sizeof(*rec));
    getext(dir_entry.filename, rec->type);
    for (j = 0; j < MAX_SHORT_NAME_LENGHT && dir_entry.filename[j]; j++)
        rec->name[j] = dir_entry.filename[j];
    rec->attributes = 0x00;
    if (dir_entry.is_readonly)
        rec->attributes |= FILE_ATTR_READ_ONLY;
    if (dir_entry.is_system)
        rec->attributes |= FILE_ATTR_SYSTEM;
    if (dir_entry.is_hidden)
        rec->attributes |= FILE_ATTR_HIDDEN;
    rec->firstCluster = ENDIAN_32BIT(dir_entry.cluster);
    rec->size = ENDIAN_32BIT(dir_entry.size);
}

/* Find the chosen files again with the original FAT library and build their
 * records. Matching on cluster and size does not depend on the name, which
 * v49 may have shortened for display. Each folder is read only once. */
static int find_records(const struct ff_disk *disk, unsigned count)
{
    FL_DIR dir;
    unsigned found = 0, first, i;

    for (first = 0; first < count; first++) {
        if (found & (1u << first))
            continue;
        ff_missing_disk = first + 1;
        if (!fl_opendir("/", &dir))
            return FF_ERR_NO_FILE;
        if (disk[first].dir_cluster)    /* sector and offset are already 0 */
            dir.cluster = disk[first].dir_cluster;

        for (;;) {
            unsigned wanted = 0;
            for (i = first; i < count; i++)
                if (!(found & (1u << i))
                    && disk[i].dir_cluster == disk[first].dir_cluster) {
                    if (!wanted)
                        ff_missing_disk = i + 1;
                    wanted = 1;
                }
            if (!wanted)
                break;
            memset(&dir_entry, 0, sizeof(dir_entry));
            if (fl_readdir(&dir, &dir_entry))
                return FF_ERR_NO_FILE;
            if (dir_entry.is_dir)
                continue;
            for (i = first; i < count; i++)
                if (disk[i].dir_cluster == disk[first].dir_cluster
                    && dir_entry.cluster == disk[i].cluster
                    && dir_entry.size == disk[i].size) {
                    fill_record(&new_slot[i]);
                    found |= 1u << i;
                }
        }
        if (ff_err)                     /* a read error can look like the end */
            break;
    }
    ff_missing_disk = 0;
    return ff_err;
}

/* ------------------------------------------------------------------ */

static int launch(const struct ff_disk *disk, unsigned count)
{
    struct da_status st;
    unsigned i;
    int r;

    ff_err = 0;
    ff_writes_sent = 0;
    ff_missing_disk = 0;
    cfg_lba_known = 0;
    memset(&ctx, 0, sizeof(ctx));

    if (count < 1 || count > FF_MAX_DISKS)
        return FF_ERR_NO_FILE;
    for (i = 0; i < count; i++)
        if (disk[i].cluster < 2 || disk[i].size == 0) {
            ff_missing_disk = i + 1;
            return FF_ERR_NO_FILE;
        }
    if (da_enter(&st) != DA_OK)
        return FF_ERR_NO_GOTEK;

    r = locate_config();
    if (r)
        return r;

    /* fl_init() for every launch: config_file.c never closes the config, and
     * an already open file cannot be opened again. */
    fl_init();
    if (fl_attach_media(bridge_read, bridge_write) != FAT_INIT_OK)
        return ff_err ? ff_err : FF_ERR_MISMATCH;

    /* media_init() picks this type for a version string like "FF-3.41". */
    ctx.firmware_type = HXC_CLONE_FIRMWARE;
    r = read_cfg_file(&ctx, cfgfile_header);
    if (ff_err)                         /* the original ignores read errors */
        return ff_err;
    if (r != ERR_NO_ERROR)
        return r;
    r = check_loaded();
    if (r)
        return r;

    r = find_records(disk, count);
    if (ff_err) {                       /* the stick failed, not the file */
        ff_missing_disk = 0;
        return ff_err;
    }
    if (r)
        return r;

    // Update the slots, select slot 1...
    for (i = 0; i < count; i++) {
        unsigned slot = i + 1;
        memcpy((void*)&disks_slots[slot*ctx.number_of_drive],(void*)&new_slot[i],sizeof(disk_in_drive_v2));
        ctx.slot_map[slot>>3]   |= (0x80 >> (slot&7));
        ctx.change_map[slot>>3] |= (0x80 >> (slot&7));
    }
    r = save_cfg_file(&ctx, cfgfile_header, 1);
    if (ff_err)
        return ff_err;
    if (r != ERR_NO_ERROR)
        return r;

    /* Final look at the whole result, as read after the last write. */
    {
        const uint8_t *p;
        if (ff_writes_sent != 3)
            return FF_ERR_VERIFY;
        if (!(p = get_sector_from(cfg_lba + SEC_SLOTS, 1)))
            return FF_ERR_READ;
        if (!same(p, (const uint8_t *)disks_slots, DA_SEC_SZ))
            return FF_ERR_VERIFY;
        if (!(p = get_sector_from(cfg_lba + SEC_MAP, 1)))
            return FF_ERR_READ;
        if (!same(p, ctx.slot_map, DA_SEC_SZ))
            return FF_ERR_VERIFY;
        if (!(p = get_sector_from(cfg_lba + SEC_HEADER, 1)))
            return FF_ERR_READ;
        if (!same(p, cfgfile_header, DA_SEC_SZ))
            return FF_ERR_VERIFY;
    }
    return 0;
}

int ff_launch(const struct ff_disk *disk, unsigned count)
{
    int r;
    da_cache_start();
    r = launch(disk, count);
    da_cache_stop();
    return r;
}

const char *ff_error_text(int err)
{
    switch (err) {
    case FF_ERR_NO_GOTEK:   return "Gotek did not respond in Direct Access mode.";
    case FF_ERR_READ:       return "USB storage read error.";
    case FF_ERR_NO_CFG:     return "HXCSDFE.CFG not found in the root folder.";
    case FF_ERR_LAYOUT:     return "HXCSDFE.CFG has an unsupported format.";
    case FF_ERR_FRAGMENTED: return "HXCSDFE.CFG is fragmented. Copy it again.";
    case FF_ERR_MISMATCH:   return "Storage check failed (FAT readers disagree).";
    case FF_ERR_NO_FILE:    return "ADF not found, or marked hidden or system.";
    case FF_ERR_REFUSED:    return "Unexpected write blocked.";
    case FF_ERR_WINDOW:     return "Gotek did not accept the sector address.";
    case FF_ERR_WRITE:      return "Disk write failed.";
    case FF_ERR_VERIFY:     return "Read-back does not match what was sent.";
    }
    return "Original save code reported an error.";
}
