/*
 * main.c : GotekMenu — menu de lancement pour Amiga 1000 + Gotek FlashFloppy.
 *
 * Fonctionnement :
 *  1. lit le répertoire racine de la clé USB via le mode Direct Access ;
 *  2. affiche les images DSKAnnnn*.adf (mode indexé) ;
 *  3. au choix, envoie CMD_SELECT_IMAGE au Gotek, ramène la tête au
 *     cylindre 0 (le Gotek monte la nouvelle image) puis redémarre l'Amiga
 *     à chaud : le Kickstart reste en mémoire (WCS) et le disque démarre.
 */
#include "common.h"
#include "hw.h"
#include "da.h"
#include "fat.h"
#include "hxc_guard.h"
#include "ui.h"

#define MAX_ENTRIES 400
#define NAME_MAX    66

struct entry {
    uint16_t slot;
    uint32_t cluster;
    uint32_t file_size;
    uint8_t is_dir;
    char raw_name[NAME_MAX + 1];
    char     name[NAME_MAX + 1] __attribute__((aligned(4)));
};

static struct entry entries[MAX_ENTRIES];
static uint16_t     order[MAX_ENTRIES];
static unsigned     n_entries;
static uint8_t      slot_seen[1000 / 8 + 1];
static uint16_t     own_slot;
static struct da_status dast;
#define DIR_DEPTH 12
static uint32_t directory_stack[DIR_DEPTH] = {0};
static unsigned directory_depth;
static uint32_t current_directory;
#define PATH_MAX_V26 256
static char folder_path[PATH_MAX_V26];
static unsigned path_lengths[DIR_DEPTH];
static unsigned folder_path_len;
/* Full path is reconstructed from folder_path and raw_name on selection. */
static int path_enter(const char *name)
{
    unsigned i=0;
    while(name[i]) i++;
    if (folder_path_len+i+1 >= PATH_MAX_V26) return 0;
    path_lengths[directory_depth]=folder_path_len;
    if(folder_path_len) folder_path[folder_path_len++]='/';
    for(i=0;name[i];i++) folder_path[folder_path_len++]=name[i];
    folder_path[folder_path_len]=0;
    return 1;
}
static void path_parent(void)
{
    folder_path_len=path_lengths[directory_depth];
    folder_path[folder_path_len]=0;
}

static uint8_t      bitplane[UI_BPL_BYTES];
/* Two-slot directory listing cache. LRU, bounded by MAX_ENTRIES. */
#define CACHE_SLOTS 2
struct folder_cache {
    uint32_t cluster;
    uint32_t age;
    unsigned count;
    uint8_t valid;
    struct entry items[MAX_ENTRIES];
    uint16_t sorted[MAX_ENTRIES];
};
static struct folder_cache folder_cache[CACHE_SLOTS];
static uint32_t cache_clock;
static unsigned last_cache_hit, last_reads, last_retries, last_blocks;
static unsigned cache_hits, cache_misses;
static int force_refresh;
static void cache_restore(unsigned i)
{
    unsigned j;
    n_entries=folder_cache[i].count;
    for(j=0;j<n_entries;j++) {
        entries[j]=folder_cache[i].items[j];
        order[j]=folder_cache[i].sorted[j];
    }
    folder_cache[i].age=++cache_clock;
}
static int cache_lookup(uint32_t cluster)
{
    unsigned i;
    for(i=0;i<CACHE_SLOTS;i++)
        if(folder_cache[i].valid && folder_cache[i].cluster==cluster) {
            cache_restore(i);
            return 1;
        }
    return 0;
}
static void cache_save(uint32_t cluster)
{
    unsigned i, target=0, j;
    for(i=0;i<CACHE_SLOTS;i++) {
        if(folder_cache[i].valid && folder_cache[i].cluster==cluster) {
            target=i; break;
        }
        if(!folder_cache[i].valid || folder_cache[i].age<folder_cache[target].age)
            target=i;
    }
    folder_cache[target].cluster=cluster;
    folder_cache[target].count=n_entries;
    folder_cache[target].valid=1;
    folder_cache[target].age=++cache_clock;
    for(j=0;j<n_entries;j++) {
        folder_cache[target].items[j]=entries[j];
        folder_cache[target].sorted[j]=order[j];
    }
}


/* Couleurs */
#define C_BG      0x113
#define C_TEXT    0xBBC
#define C_HEAD_BG 0x25A
#define C_HEAD_FG 0xFFF
#define C_BAR_BG  0xFA2
#define C_BAR_FG  0x000
#define C_FOOT_BG 0x335
#define C_FOOT_FG 0xDDF
#define C_DIM     0x68A
#define C_LINE    0x46A
#define C_ERR     0xF66

/* Mise en page */
#define ROW_TITLE   0
#define ROW_SUB     1
#define ROW_SEP1    2
#define ROW_LIST0   3
#define LIST_ROWS   19
#define ROW_SEP2    22
#define ROW_FOOT    23
#define ROW_STATUS  24

/* ------------------------------------------------------------------ */
/* petites aides texte                                                   */

static char *put_str(char *d, const char *s)
{
    while (*s)
        *d++ = *s++;
    *d = 0;
    return d;
}

static char *put_uint(char *d, unsigned v, int width)
{
    char tmp[6] __attribute__((aligned(4)));
    int n = 0;
    do {
        unsigned q = 0, r = v;
        while (r >= 10) { /* division par 10 sans libgcc */
            r -= 10;
            q++;
        }
        tmp[n++] = (char)('0' + r);
        v = q;
    } while (v && n < 5);
    while (n < width)
        tmp[n++] = '0';
    while (n)
        *d++ = tmp[--n];
    *d = 0;
    return d;
}

static unsigned char lower(unsigned char c)
{
    return (c >= 'A' && c <= 'Z') ? (unsigned char)(c + 32) : c;
}

/* ------------------------------------------------------------------ */
/* Catalogue                                                             */

static int ext_is_image(const char *ext, uint32_t size)
{
    static const char *const exts[] = {
        "adf", "hfe", "img", "ima", "dsk", "st", "scp", "d81", "xdf", 0
    };
    char e[5] __attribute__((aligned(4)));
    int i, j;
    for (i = 0; i < 4 && ext[i]; i++)
        e[i] = (char)lower((unsigned char)ext[i]);
    if (ext[i])
        return 0;
    e[i] = 0;
    for (j = 0; exts[j]; j++) {
        const char *x = exts[j];
        for (i = 0; x[i] && x[i] == e[i]; i++)
            ;
        if (!x[i] && !e[i]) {
            if (j == 0) { /* .adf : multiple de 11*2*512 (comme FlashFloppy) */
                uint32_t t = size;
                while (t >= 11264u * 16)
                    t -= 11264u * 16;
                while (t >= 11264u)
                    t -= 11264u;
                return t == 0;
            }
            return 1;
        }
    }
    return 0;
}

/* Browse ordinary ADF names. Indexed entries retain a launchable slot.
 * Arbitrary names are display-only: Direct Access SELECT_IMAGE takes a slot,
 * not a filename. Never issue an invalid slot command. */
static void add_entry(const char *fname, uint32_t size, uint8_t attr, uint32_t cluster)
{
    const char *q, *ext = 0;
    struct entry *e;
    unsigned idx = 0, i, n = 0;
    int indexed = 1;
    if (n_entries >= MAX_ENTRIES) return;
    if (attr & FAT_ATTR_DIR) {
        if ((fname[0]=='.' && (fname[1]==0 ||
             (fname[1]=='.' && fname[2]==0))) || cluster<2) return;
        e=&entries[n_entries++];
        e->slot=0xFFFF;
        e->cluster=cluster;
        e->file_size=0;
        e->is_dir=1;
        for(i=0;fname[i] && i<NAME_MAX;i++) e->raw_name[i]=fname[i];
        e->raw_name[i]=0;
        for (i=0;fname[i] && i<NAME_MAX;i++) e->name[i]=fname[i];
        e->name[i]=0;
        return;
    }
    if (size == 0) return;
    for (q = fname; *q; q++) if (*q == '.') ext = q;
    if (!ext || !ext_is_image(ext + 1, size)) return;
    /* Only ADFs in this first prototype; other formats are not shown. */
    if (lower((unsigned char)ext[1]) != 'a' ||
        lower((unsigned char)ext[2]) != 'd' ||
        lower((unsigned char)ext[3]) != 'f' || ext[4]) return;
    for (i = 0; i < 4; i++)
        if (!fname[i] || lower((unsigned char)fname[i]) != lower((unsigned char)INDEX_PREFIX[i]))
            indexed = 0;
    if (indexed) {
        for (i = 4; i < 8; i++) {
            if (fname[i] < '0' || fname[i] > '9') { indexed = 0; break; }
            idx = idx * 10 + (unsigned)(fname[i] - '0');
        }
        if (idx > 999 || idx == 0 || idx == own_slot) indexed = 0;
        if (indexed && (slot_seen[idx >> 3] & (1 << (idx & 7)))) indexed = 0;
    }
    if (indexed) slot_seen[idx >> 3] |= (uint8_t)(1 << (idx & 7));
    e = &entries[n_entries++];
    e->slot = indexed ? (uint16_t)idx : 0xFFFF;
    e->cluster=cluster;
    e->file_size=size;
    e->is_dir=0;
    for(i=0;fname[i] && i<NAME_MAX;i++) e->raw_name[i]=fname[i];
    e->raw_name[i]=0;
    q = indexed ? fname + 8 : fname;
    while (*q == '_' || *q == '-' || *q == ' ' || *q == '.') q++;
    while (q < ext && n < NAME_MAX) {
        char c = *q++;
        e->name[n++] = (c == '_') ? ' ' : c;
    }
    while (n && e->name[n-1] == ' ') n--;
    e->name[n] = 0;
    if (!n) put_str(e->name, "(unnamed)");
}
static void sort_entries(void)
{
    unsigned i, j;
    for (i = 0; i < n_entries; i++)
        order[i] = (uint16_t)i;
    for (i = 1; i < n_entries; i++) {
        uint16_t v = order[i];
        for (j = i; j > 0 && (entries[order[j - 1]].is_dir < entries[v].is_dir ||
               (entries[order[j - 1]].is_dir == entries[v].is_dir &&
                entries[order[j - 1]].slot > entries[v].slot)); j--)
            order[j] = order[j - 1];
        order[j] = v;
    }
}

/* ------------------------------------------------------------------ */
/* Écran                                                                 */

static void show(void)
{
    hw_set_display(bitplane, ui_build_copper());
}

static void draw_frame(void)
{
    int r;
    for (r = 0; r < UI_ROWS; r++)
        ui_row_colors(r, C_BG, C_TEXT);
    ui_clear_rows(0, UI_ROWS - 1);
    ui_row_colors(ROW_TITLE, C_HEAD_BG, C_HEAD_FG);
    ui_row_colors(ROW_SUB, C_HEAD_BG, 0xACF);
    ui_print(2, ROW_TITLE, "\x82  AMIGA ADF BROWSER v49");
    ui_print(UI_COLS - 31, ROW_TITLE, "On-demand browsing prototype");
    ui_row_colors(ROW_SEP1, C_BG, C_LINE);
    ui_hline(ROW_SEP1, 3);
    ui_row_colors(ROW_SEP2, C_BG, C_LINE);
    ui_hline(ROW_SEP2, 4);
    ui_row_colors(ROW_FOOT, C_FOOT_BG, C_FOOT_FG);
    ui_row_colors(ROW_STATUS, C_BG, C_DIM);
}

static void footer(const char *s)
{
    ui_clear_row(ROW_FOOT);
    ui_print(2, ROW_FOOT, s);
}

static void status_line(const char *s)
{
    ui_clear_row(ROW_STATUS);
    ui_print(2, ROW_STATUS, s);
}

static void subtitle(const char *s)
{
    ui_clear_row(ROW_SUB);
    ui_print(2, ROW_SUB, s);
}

/* Message centré dans la zone de liste (2 lignes). */
static void message(const char *l1, const char *l2, uint16_t color)
{
    int r;
    for (r = ROW_LIST0; r < ROW_LIST0 + LIST_ROWS; r++)
        ui_row_colors(r, C_BG, C_TEXT);
    ui_clear_rows(ROW_LIST0, ROW_LIST0 + LIST_ROWS - 1);
    ui_row_colors(11, C_BG, color);
    ui_center(11, l1);
    if (l2)
        ui_center(13, l2);
    show();
}

static void wait_fire(void)
{
    int k;
    do {
        hw_wait_frame();
        k = hw_input();
    } while (k != KEY_FIRE && k != KEY_RESCAN);
}

/* ------------------------------------------------------------------ */
/* Liste                                                                 */

static unsigned sel, top;

static void draw_list(void)
{
    unsigned i;
    char buf[12] __attribute__((aligned(4)));
    for (i = 0; i < LIST_ROWS; i++) {
        unsigned k = top + i;
        int row = ROW_LIST0 + (int)i;
        ui_clear_row(row);
        ui_row_colors(row, C_BG, C_TEXT);
        if (k < n_entries) {
            const struct entry *e = &entries[order[k]];
            if (e->is_dir) put_str(buf, "DIR");
            else if (e->slot == 0xFFFF) put_str(buf, "---");
              else put_uint(buf, e->slot, 3);
            ui_print(4, row, buf);
            ui_print_n(10, row, e->name, NAME_MAX);
        }
    }
    if (top > 0)
        ui_putc(UI_COLS - 2, ROW_LIST0, 0x80);
    if (top + LIST_ROWS < n_entries)
        ui_putc(UI_COLS - 2, ROW_LIST0 + LIST_ROWS - 1, 0x81);
}

static void update_selection(int redraw)
{
    char buf[80], *p;
    int row;
    if (sel < top) {
        top = sel;
        redraw = 1;
    } else if (sel >= top + LIST_ROWS) {
        top = sel - LIST_ROWS + 1;
        redraw = 1;
    }
    if (redraw)
        draw_list();
    else {
        int r;
        for (r = ROW_LIST0; r < ROW_LIST0 + LIST_ROWS; r++) {
            ui_row_colors(r, C_BG, C_TEXT);
            ui_putc(2, r, ' ');
        }
    }
    row = ROW_LIST0 + (int)(sel - top);
    ui_row_colors(row, C_BAR_BG, C_BAR_FG);
    ui_putc(2, row, 0x83);

    p = put_str(buf, "Image ");
    p = put_uint(p, sel + 1, 1);
    p = put_str(p, " / ");
    p = put_uint(p, n_entries, 1);
          if (entries[order[sel]].is_dir) {
          p = put_str(p, "   folder: RETURN to open");
      } else if (entries[order[sel]].slot == 0xFFFF) {
          p = put_str(p, "   browse only - no mount command");
      } else {
          p = put_str(p, "   launchable slot ");
          put_uint(p, entries[order[sel]].slot, 4);
      }
status_line(buf);
    show();
}

/* ------------------------------------------------------------------ */
/* Lecture de la clé                                                     */

static char *put_hex(char *d, unsigned v, int digits)
{
    while (digits--) {
        unsigned n = (v >> (digits * 4)) & 15;
        *d++ = (char)(n < 10 ? '0' + n : 'A' + n - 10);
    }
    *d = 0;
    return d;
}

static int diag_on;

/* Compteurs de diagnostic, affichés en direct pendant la lecture. */
static void diag_draw(void)
{
    char b[80], *p;
    int i;
    if (!diag_on)
        return;
    p = put_str(b, "reads ");    p = put_uint(p, da_diag.reads, 1);
    p = put_str(p, "  no-sync "); p = put_uint(p, da_diag.nosync, 1);
    p = put_str(p, "  sync "); p = put_uint(p, da_diag.last_sync, 1);
    p = put_str(p, "  IDAM ");  p = put_uint(p, da_diag.idam, 1);
    p = put_str(p, "  CRC- ");  p = put_uint(p, da_diag.crc_err, 1);
    p = put_str(p, "  status ");  put_uint(p, da_diag.status_ok, 1);
    ui_clear_row(16);
    ui_center(16, b);
    p = put_str(b, "writes ");     p = put_uint(p, da_diag.writes, 1);
    p = put_str(p, "  cmd-ok ");  p = put_uint(p, da_diag.cmd_ok, 1);
    p = put_str(p, "  retry "); p = put_uint(p, da_diag.cmd_retry, 1);
    p = put_str(p, "  blocks "); p = put_uint(p, da_diag.lba_ok, 1);
    p = put_str(p, "  LBA ");   put_hex(p, da_diag.last_lba, 8);
    ui_clear_row(17);
    ui_center(17, b);
    p = b;
    for (i = 0; i < 6; i++) {
        p = put_hex(p, da_diag.last_w[i], 4);
        p = put_str(p, " ");
    }
    p = put_str(p, "  ");
    put_str(p, dast.fw_ver);
    ui_clear_row(18);
    ui_center(18, b);
}

static void diag_static(void)
{
    ui_row_colors(16, C_BG, C_DIM);
    ui_row_colors(17, C_BG, C_DIM);
    ui_row_colors(18, C_BG, C_DIM);
    diag_on = 1;
    diag_draw();
    diag_on = 0;
    show();
}

static int scan(void)
{
    char buf[80], *p;
    int r;

    for (;;) {
        unsigned before_reads=da_diag.reads;
        unsigned before_retries=da_diag.cmd_retry;
        unsigned before_blocks=da_diag.lba_ok;
        last_cache_hit=0;
        if (!force_refresh && cache_lookup(current_directory)) {
            last_cache_hit=1;
            last_reads=last_retries=last_blocks=0;
            cache_hits++;
            break;
        }
        force_refresh=0;
        cache_misses++;
        draw_frame();
        subtitle("Reading USB storage...");
        footer("Please wait...");
        message("Reading USB directory", "(Direct Access mode)",
                C_TEXT);
        ui_row_colors(16, C_BG, C_DIM);
        ui_row_colors(17, C_BG, C_DIM);
        ui_row_colors(18, C_BG, C_DIM);
        show();
        diag_on = 1;
        diag_draw();
        r = da_enter(&dast);
        if (r != DA_OK) {
            hw_drive_off();
            diag_on = 0;
            footer("RETURN / FIRE: retry");
            message("Gotek did not respond in Direct Access mode.",
                    "Check FlashFloppy v3+ and max-cyl=255",
                    C_ERR);
            diag_static();
            wait_fire();
            continue;
        }
        own_slot = dast.current_index;
        n_entries = 0;
        mem_set(slot_seen, 0, sizeof(slot_seen));
        r = fat_scan_directory(current_directory, add_entry);
        hw_drive_off(); /* la tête reste au cylindre 255 */
        diag_on = 0;
        if (r != FAT_OK) {
            footer("RETURN / FIRE: retry");
            message(r == FAT_ERR_NOFS
                    ? "USB storage not recognized (FAT required)."
                    : "USB storage read error.", 0, C_ERR);
            diag_static();
            wait_fire();
            continue;
        }
        sort_entries();
        cache_save(current_directory);
        last_reads=(uint16_t)(da_diag.reads-before_reads);
        last_retries=(uint16_t)(da_diag.cmd_retry-before_retries);
        last_blocks=(uint16_t)(da_diag.lba_ok-before_blocks);
        break;
    }
    {
        p = put_uint(buf, n_entries, 1);
        p = put_str(p, " entries in current folder");
        p = put_str(p, last_cache_hit ? "  CACHE HIT" : "  DISK");
        p = put_str(p, " rd "); p = put_uint(p,last_reads,1);
        p = put_str(p, " blk "); p = put_uint(p,last_blocks,1);
        p = put_str(p, " retry "); put_uint(p,last_retries,1);
        subtitle(buf);
        if (n_entries == 0) {
            footer("LEFT: parent folder   R: rescan");
            message("This folder contains no supported entries.",
                    "Use LEFT to return to parent.", C_TEXT);
        }
        return 0;
    }
}

/* ------------------------------------------------------------------ */
/* Lancement                                                             */

/* v30: read-only on-card HxC V2 inspection. Never writes sectors. */
static uint32_t cfg_cluster, cfg_size;
extern int fat_v40_find_hxc(uint32_t *, uint32_t *, unsigned *, unsigned *);
static unsigned cfg_v40_seen, cfg_v40_matches;
static unsigned cfg_matches;
static int cfg_scan_rc;
static int cfg_fat_error;
static uint32_t cfg_header_lba;
static uint32_t cfg_saved_cluster;
static uint32_t cfg_after_scan, cfg_before_header, cfg_before_bitmap;
static int cfg_header_map_rc, cfg_bitmap_map_rc;
static uint8_t cfg_sector[DA_NR_DATA_SEC * DA_SEC_SZ] __attribute__((aligned(4)));
static uint8_t cfg_bitmap[DA_NR_DATA_SEC * DA_SEC_SZ] __attribute__((aligned(4)));
static uint8_t cfg_record[DA_NR_DATA_SEC * DA_SEC_SZ] __attribute__((aligned(4)));
static unsigned cfg_record_cluster, cfg_record_size, cfg_record_valid;
static unsigned cfg_signature_valid;
static unsigned cfg_header80, cfg_header81, cfg_header82, cfg_header83;
/* 0: missing, 1: valid sample layout, 2: malformed, 3: I/O error */
static int inspect_hxc(unsigned *count, unsigned *map)
{
    uint32_t lba;
    int r;
    cfg_scan_rc=99; cfg_v40_seen=cfg_v40_matches=0;
    cfg_matches=0; cfg_cluster=0; cfg_size=0; cfg_fat_error=0; cfg_header_lba=0; cfg_saved_cluster=0;
    cfg_after_scan=cfg_before_header=cfg_before_bitmap=0;
    cfg_header_map_rc=cfg_bitmap_map_rc=99;
    cfg_record_cluster=cfg_record_size=cfg_record_valid=0;
    cfg_signature_valid=0;
    cfg_header80=cfg_header81=cfg_header82=cfg_header83=0;
    r=da_enter(&dast);
    if (r!=DA_OK) return 11; /* E1 */
    r=fat_v40_find_hxc(&cfg_cluster,&cfg_size,&cfg_v40_seen,&cfg_v40_matches);
    cfg_matches=cfg_v40_matches;
    cfg_scan_rc=r;
    if (r!=FAT_OK) { hw_drive_off(); return 12; } /* E2 */
    cfg_after_scan=cfg_cluster;
    /* Fail closed before any mapping when the callback supplied bad metadata. */
    if (cfg_matches==1 && cfg_cluster<2) { hw_drive_off(); return 17; }
    if (!cfg_matches) { hw_drive_off(); return 0; }
    if (cfg_matches!=1 || cfg_size!=65536u || cfg_cluster<2) { hw_drive_off(); return 2; }
    cfg_saved_cluster=cfg_cluster;
    cfg_before_header=cfg_saved_cluster;
    if (cfg_before_header<2) { hw_drive_off(); return 17; }
    r=fat_file_sector_lba(cfg_saved_cluster,0,&lba);
    cfg_header_map_rc=r;
    if (r!=FAT_OK) { cfg_fat_error=r; hw_drive_off(); return 13; } /* E3 */
    cfg_header_lba=lba;
    if (da_read_lba(lba,cfg_sector)!=DA_OK) { hw_drive_off(); return 14; } /* E4 */
    /* The HxC V2 sample stores its slot count at offset 80. */
    if (cfg_sector[0]!='H' || cfg_sector[1]!='X' || cfg_sector[2]!='C' || cfg_sector[3]!='F' || cfg_sector[4]!='E' || cfg_sector[5]!='C' || cfg_sector[6]!='F' || cfg_sector[7]!='G' || cfg_sector[8]!='V' || cfg_sector[9]!='2') { hw_drive_off(); return 2; }
    cfg_signature_valid=1;
    cfg_header80=cfg_sector[80]; cfg_header81=cfg_sector[81];
    cfg_header82=cfg_sector[82]; cfg_header83=cfg_sector[83];
    *count=cfg_header80 | (cfg_header81<<8);
    cfg_before_bitmap=cfg_saved_cluster;
    if (cfg_before_bitmap<2) { hw_drive_off(); return 17; }
    r=fat_file_sector_lba(cfg_saved_cluster,2,&lba);
    cfg_bitmap_map_rc=r;
    if (r!=FAT_OK) { cfg_fat_error=r; hw_drive_off(); return 15; } /* E5 */
    if (da_read_lba(lba,cfg_bitmap)!=DA_OK) { hw_drive_off(); return 16; } /* E6 */
    *map=cfg_bitmap[0];
    r=fat_file_sector_lba(cfg_saved_cluster,3,&lba);
    if (r!=FAT_OK) { hw_drive_off(); return 15; }
    if (da_read_lba(lba,cfg_record)!=DA_OK) { hw_drive_off(); return 16; }
    /* Slot 1 is record index 1, at byte 64 of configuration sector 3. */
    if (cfg_record[64]=='a' && cfg_record[65]=='d' && cfg_record[66]=='f') {
        cfg_record_valid=1;
        cfg_record_cluster=(unsigned)cfg_record[68] | ((unsigned)cfg_record[69]<<8) | ((unsigned)cfg_record[70]<<16) | ((unsigned)cfg_record[71]<<24);
        cfg_record_size=(unsigned)cfg_record[72] | ((unsigned)cfg_record[73]<<8) | ((unsigned)cfg_record[74]<<16) | ((unsigned)cfg_record[75]<<24);
    }
    hw_drive_off();
    /* Conservative checks of the known HxC V2 samples. */
    if (*count>2 || (*map!=0 && *map!=0x40 && *map!=0x60)) return 2;
    return 1;
}
/* HxC V2 candidate slot record, constructed only in RAM.
 * This is a format preview, not proof of mount compatibility. */
static uint8_t preview_record[64];
static int preview_slot_record(const struct entry *e)
{
    unsigned i;
    if (e->is_dir || e->cluster < 2 || e->file_size == 0) return 0;
    for (i=0;i<64;i++) preview_record[i]=0;
    preview_record[0]='a'; preview_record[1]='d'; preview_record[2]='f';
    preview_record[3]=0;
    for (i=0;i<4;i++) {
        preview_record[4+i]=(uint8_t)(e->cluster >> (i*8));
        preview_record[8+i]=(uint8_t)(e->file_size >> (i*8));
    }
    for (i=0;i<51 && e->raw_name[i];i++)
        preview_record[12+i]=(uint8_t)e->raw_name[i];
    return e->raw_name[i]==0;
}
/* v43: F10 preview only. No configuration writes or slot change. */
static void f10_preview(const struct entry *e)
{
    char b[80], *q;
    unsigned i;
    if (e->is_dir) {
        footer("F10 requires an ADF file   FIRE: return");
        message("Select an ADF, not a folder", 0, C_ERR);
        wait_fire();
        return;
    }
    if (!preview_slot_record(e)) {
        footer("FIRE: return");
        message("Cannot encode selected ADF", "Check cluster and filename length", C_ERR);
        wait_fire();
        return;
    }
    footer("READ ONLY: F10 preview, no mount   FIRE: return");
    message("F10 -> HxC slot 1 (preview)", e->raw_name, C_TEXT);
    q=put_str(b,"Cluster "); q=put_uint(q,(unsigned)e->cluster,1);
    q=put_str(q," bytes "); put_uint(q,(unsigned)e->file_size,1);
    ui_print(2,15,b);
    q=put_str(b,"Path: ");
    for (i=0; folder_path[i] && i<40; i++) *q++=folder_path[i];
    if (i && i<40) *q++='/';
    for (i=0; e->raw_name[i] && i<30; i++) *q++=e->raw_name[i];
    *q=0;
    ui_print_n(2,17,b,76);
    ui_print(2,19,"Candidate 64-byte HxC V2 record in RAM");
    ui_print(2,20,"No config update, no slot select, no reboot");
    show();
    wait_fire();
}
static void launch(const struct entry *e)
{
    int r;
    if (e->is_dir) return;
    if (e->slot == 0xFFFF) {
        char b[80], *q;
        footer("READ ONLY: no image mounted   FIRE: return");
        message("ADF metadata (no mount)", e->raw_name, C_TEXT);
        q=put_str(b,"Cluster "); q=put_uint(q,(unsigned)e->cluster,1);
        q=put_str(q,"  bytes "); put_uint(q,(unsigned)e->file_size,1);
        ui_print(2,15,b);
        ui_print(2,17,"Path (display only):");
        {
            unsigned cfg_count=0, cfg_map=0;
            int cfg_result=inspect_hxc(&cfg_count,&cfg_map);
            char info[80], *q2;
            if (cfg_result==1) {
                q2=put_str(info,"HxC root: count "); q2=put_uint(q2,cfg_count,1);
                q2=put_str(q2,"  map 0x"); put_hex(q2,cfg_map,2);
            } else if (cfg_result==0) put_str(info,"HxC root: config not found");
            else if (cfg_result==2) put_str(info,"HxC root: unsupported/invalid config");
            else if (cfg_result==17) put_str(info,"HxC root: E7 invalid cluster");
            else if (cfg_result>=11 && cfg_result<=16) {
                q2=put_str(info,"HxC root: E");
                q2=put_uint(q2,(unsigned)(cfg_result-10),1);
                if (cfg_result==13 || cfg_result==15) {
                    q2=put_str(q2," FAT ");
                    q2=put_uint(q2,(unsigned)(-cfg_fat_error),1);
                    q2=put_str(q2," cl ");
                    put_uint(q2,(unsigned)cfg_saved_cluster,1);
                }
            } else put_str(info,"HxC root: read error");
                          /* v48: visible rows 14-21, no footer/status overlap. */
              ui_clear_rows(14,21);
              ui_print(2,14,"V49 HxC HEADER CHECK - READ ONLY");
              q2=put_str(info,"Result "); q2=put_uint(q2,(unsigned)cfg_result,1);
              q2=put_str(q2," signature "); put_uint(q2,cfg_signature_valid,1);
              ui_print(2,15,info);
              q2=put_str(info,"Count "); q2=put_uint(q2,cfg_count,1);
              q2=put_str(q2," bitmap 0x"); put_hex(q2,cfg_map,2);
              ui_print(2,16,info);
              q2=put_str(info,"Found "); q2=put_uint(q2,cfg_matches,1);
              q2=put_str(q2," seen "); q2=put_uint(q2,cfg_v40_seen,1);
              q2=put_str(q2," scan+10 "); put_uint(q2,(unsigned)(cfg_scan_rc+10),1);
              ui_print(2,17,info);
              q2=put_str(info,"CFG cluster "); q2=put_uint(q2,(unsigned)cfg_cluster,1);
              q2=put_str(q2," bytes "); put_uint(q2,(unsigned)cfg_size,1);
              ui_print(2,18,info);
              q2=put_str(info,"Slot1 type ");
              if (cfg_record_valid) q2=put_str(q2,"adf");
              else q2=put_str(q2,"empty/other");
              ui_print(2,19,info);
              q2=put_str(info,"Slot1 cluster "); put_uint(q2,cfg_record_cluster,1);
              ui_print(2,20,info);
              q2=put_str(info,"Slot1 bytes "); put_uint(q2,cfg_record_size,1);
              ui_print(2,21,info);
        }
        if (preview_slot_record(e)) {
            ui_print(2,23,"Slot 2 candidate: ADF record in RAM only");
        } else {
            ui_print(2,23,"Slot preview unavailable: filename/metadata limit");
        }
        show();
        wait_fire();
        return;
    }
    footer("Loading...");
    message("Loading:", e->name, C_HEAD_FG);
    r = da_enter(&dast);
    if (r == DA_OK)
        r = da_select_image(e->slot);
    if (r != DA_OK) {
        hw_drive_off();
        footer("RETURN / FIRE: back to menu");
        message("Gotek rejected the image change.",
                e->name, C_ERR);
        wait_fire();
        return;
    }
    da_leave();           /* tête au cylindre 0 : FlashFloppy monte l'image */
    hw_delay_ms(1500);
    footer("If stuck: CTRL + Amiga + Amiga");
    message("Rebooting...", e->name, C_HEAD_FG);
    hw_delay_ms(200);
    hw_reboot();
}

/* ------------------------------------------------------------------ */

int main(void)
{
    da_hook = diag_draw;
    hw_takeover();
    ui_init(bitplane);
    draw_frame();
    show();

    directory_depth=0;
    current_directory=0;
    folder_path_len=0;
    folder_path[0]=0;
    scan();
    sel = top = 0;

    for (;;) {
        int k;
        footer("UP/DOWN select  RETURN open  F10 preview slot 1  R rescan");
        draw_list();
        if (n_entries) update_selection(1);
        else show();
        for (;;) {
            unsigned old = sel;
            hw_wait_frame();
            k = hw_input();
            if (k == KEY_UP && sel > 0)
                sel--;
            else if (k == KEY_DOWN && sel + 1 < n_entries)
                sel++;
            else if (k == KEY_LEFT) {
                if (directory_depth) {
                    current_directory=directory_stack[--directory_depth];
                    path_parent();
                    scan(); sel=top=0; break;
                }
            }
            else if (k == KEY_RIGHT && n_entries)
                sel = (sel + LIST_ROWS < n_entries) ? sel + LIST_ROWS
                                                    : n_entries - 1;
            else if (k == KEY_HOME)
                sel = 0;
            else if (k == KEY_END && n_entries)
                sel = n_entries - 1;
            else if (k == KEY_F10 && n_entries) {
                f10_preview(&entries[order[sel]]);
                draw_frame();
                break;
            }
            else if (k == KEY_FIRE && n_entries) {
                const struct entry *chosen=&entries[order[sel]];
                if (chosen->is_dir) {
                    if (directory_depth < DIR_DEPTH && path_enter(chosen->raw_name)) {
                        directory_stack[directory_depth++]=current_directory;
                        current_directory=chosen->cluster;
                        scan(); sel=top=0;
                    } else {
                        message("Folder nesting/path limit reached.",
                                "Use LEFT to return.", C_ERR);
                        wait_fire();
                    }
                } else {
                    launch(chosen);
                    draw_frame();
                }
                break;
            } else if (k == KEY_RESCAN) {
                force_refresh=1;
                scan();
                sel = top = 0;
                break;
            }
            if (sel != old && n_entries)
                update_selection(0);
        }
    }
    return 0;
}
