/*
 * main.c: Amiga ADF Browser v1.5, for a Gotek running FlashFloppy.
 *
 * How it works:
 *  1. reads the folders of the USB stick through Direct Access mode;
 *  2. lists the subfolders and ADF images of the current folder;
 *  3. F1 marks up to five images, numbered in the order they were chosen;
 *  4. on F10 or FIRE, puts the marked images in slots 1 to 5 of HXCSDFE.CFG
 *     (or, with none marked, the highlighted one in slot 1) with
 *     FlashFloppy's original code (ff_bridge.c), returns the head to
 *     cylinder 0 (the Gotek mounts slot 1), then warm-reboots the Amiga:
 *     Kickstart stays in memory (WCS) and the disk starts.
 *
 * Based on Gotek Menu for Amiga 1000 by OlivierS. (MIT licence). Everyone's
 * work is listed in credits() below and in LICENSES/.
 */
#include "common.h"
#include "hw.h"
#include "da.h"
#include "fat.h"
#include "ff_bridge.h"
#include "ui.h"

#define NAME_MAX    66

struct entry {
    uint32_t cluster;
    uint32_t file_size;
    uint32_t key;                 /* start of the name, see sort_key() */
    uint32_t name;                /* offset of the name, see name_of() */
    uint16_t slot;
    uint8_t is_dir;
    uint8_t disk;                 /* see hidden_disk_number() */
};

/*
 * Folder listings live in one block: the largest one the Amiga has free at
 * start. Names take only their real length, so the number of items per folder
 * depends on memory alone. Listings that were read stay there, one after
 * another, until their space is needed. Each one holds:
 *   names | records (item 0 is the last one) | order
 * While a folder is read, its records grow down from the end of the block.
 */
#define MAX_LISTINGS 8
struct listing {
    uint32_t cluster;
    uint32_t age;                 /* 0: not in use */
    uint32_t size;                /* bytes, a multiple of 4 */
    char *names;
    struct entry *rec_end;
    unsigned count, skipped;
};
static struct listing listings[MAX_LISTINGS];
static char         *pool, *pool_end;
static uint32_t      pool_used;

/* The folder on screen, or the one being read */
static char         *names;
static uint32_t      names_len;
static struct entry *rec_end;
static uint16_t     *order;
static unsigned      n_entries;
static unsigned      n_skipped;   /* left out because the memory was full */

static struct entry *item(unsigned i)
{
    return rec_end - 1 - i;
}
static const char *name_of(const struct entry *e)
{
    return names + e->name;
}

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
/* Full path is reconstructed from folder_path and name on selection. */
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
static uint32_t listing_clock;
static int force_refresh;

static void move_down(void *to, const void *from, const void *end)
{
    uint32_t *d = to;
    const uint32_t *s = from;
    while (s < (const uint32_t *)end)
        *d++ = *s++;
}

/* Removes a listing and closes the gap. */
static void drop_listing(struct listing *l)
{
    struct listing *o;
    char *at = l->names;
    uint32_t size = l->size;
    move_down(at, at + size, names + ((names_len + 3) & ~(uint32_t)3));
    for (o = listings; o < listings + MAX_LISTINGS; o++)
        if (o->age && o->names > at) {
            o->names -= size;
            o->rec_end = (struct entry *)((char *)o->rec_end - size);
        }
    l->age = 0;
    names -= size;
    pool_used -= size;
}

/* Starts an empty listing after the ones that are kept. */
static void listing_start(void)
{
    struct listing *l, *old = listings;
    names = pool + pool_used;
    names_len = 0;
    for (l = listings; l < listings + MAX_LISTINGS; l++) {
        if (l->age && force_refresh)
            drop_listing(l);          /* the stick may have been changed */
        if (l->age < old->age)
            old = l;
    }
    if (old->age)
        drop_listing(old);
    force_refresh = 0;
    rec_end = (struct entry *)pool_end;
    n_entries = n_skipped = 0;
}

/* Makes room for one more item, and for sorting. The largest kept listing goes
 * first, so the small parent folders stay. 0 if the memory is full. */
static int listing_room(void)
{
    while (n_entries >= 0xFFFF
           || names + names_len + NAME_MAX + 5 + ((n_entries + 1) << 2)
              > (char *)item(n_entries)) {
        struct listing *l, *big = 0;
        for (l = listings; l < listings + MAX_LISTINGS; l++)
            if (l->age && (!big || l->size > big->size))
                big = l;
        if (!big || n_entries >= 0xFFFF)
            return 0;
        drop_listing(big);
    }
    return 1;
}

static void sort_entries(void);

/* Everything was read: closes the gap before the records, sorts and keeps. */
static void listing_finish(void)
{
    struct listing *l = listings;
    char *to = names + ((names_len + 3) & ~(uint32_t)3);
    move_down(to, rec_end - n_entries, rec_end);
    rec_end = (struct entry *)to + n_entries;
    order = (uint16_t *)rec_end;
    sort_entries();
    while (l->age)
        l++;
    l->cluster = current_directory;
    l->age = ++listing_clock;
    l->names = names;
    l->rec_end = rec_end;
    l->count = n_entries;
    l->skipped = n_skipped;
    l->size = (uint32_t)((char *)(order + ((n_entries + 1) & ~1u)) - names);
    pool_used += l->size;
}

/* Shows a listing that was kept. */
static int listing_lookup(uint32_t cluster)
{
    struct listing *l;
    for (l = listings; l < listings + MAX_LISTINGS; l++)
        if (l->age && l->cluster == cluster) {
            l->age = ++listing_clock;
            names = l->names;
            rec_end = l->rec_end;
            order = (uint16_t *)rec_end;
            n_entries = l->count;
            n_skipped = l->skipped;
            return 1;
        }
    return 0;
}

/* Colours */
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
#define C_SUB_FG  0xACF
#define C_WARN    0xFF0

/* Layout */
#define ROW_TITLE   0
#define ROW_SUB     1
#define ROW_SEP1    2
#define ROW_LIST0   3
#define LIST_ROWS   19
#define ROW_SEP2    22
#define ROW_FOOT    23
#define ROW_STATUS  24

/* ------------------------------------------------------------------ */
/* Small text helpers                                                    */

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
        while (r >= 10) { /* division by 10 without libgcc */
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
/* File list                                                             */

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
            if (j == 0) { /* .adf: multiple of 11*2*512 (like FlashFloppy) */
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

static uint8_t fold[256];         /* lower(), as a table */

static int is_digit(char c)
{
    return c >= '0' && c <= '9';
}

/* The first four characters as one number, in lower case, to decide most
 * comparisons at once. It stops at a digit, as numbers compare as a whole. */
static uint32_t sort_key(const char *s)
{
    uint32_t k = 0;
    int i, stop = 0;
    for (i = 0; i < 4; i++) {
        k <<= 8;
        if (stop || !*s)
            stop = 1;
        else if (is_digit(*s)) {
            k |= '0';
            stop = 1;
        } else
            k |= fold[(uint8_t)*s++];
    }
    return k;
}

/* Counts on the screen while a folder is read. */
static void show_progress(void)
{
    char b[24] __attribute__((aligned(4)));
    unsigned n = n_entries + n_skipped;
    if (n & 63)
        return;
    put_str(put_uint(b, n, 1), " items");
    ui_clear_row(13);
    ui_center(13, b);
}

/* For names too long for the list: the number after the last "disk" (or
 * "disc"), else 0. Keeps the disks of such a set in order. */
static uint8_t hidden_disk_number(const char *s)
{
    unsigned n = 0;
    if (str_len(s) <= NAME_MAX)
        return 0;
    for (; *s; s++) {
        const char *q = s + 4;
        if (fold[(uint8_t)s[0]] != 'd' || fold[(uint8_t)s[1]] != 'i'
            || fold[(uint8_t)s[2]] != 's'
            || (fold[(uint8_t)s[3]] != 'k' && fold[(uint8_t)s[3]] != 'c'))
            continue;
        while (*q == ' ' || *q == '_')
            q++;
        for (n = 0; is_digit(*q) && n < 25; q++)
            n = n * 10 + (unsigned)(*q - '0');
    }
    return (uint8_t)n;
}

/* Adds one directory entry: folders and ADFs only. Indexed names (DSKAnnnn)
 * show their number; the number has no effect on the launch. */
static void add_entry(const char *fname, uint32_t size, uint8_t attr, uint32_t cluster)
{
    const char *q, *ext = 0;
    struct entry *e;
    char *nm;
    unsigned idx = 0, i, n = 0;
    int indexed = 1;
    if (attr & FAT_ATTR_DIR) {
        if ((fname[0]=='.' && (fname[1]==0 ||
             (fname[1]=='.' && fname[2]==0))) || cluster<2) return;
        if (!listing_room()) { n_skipped++; return; }
        e=item(n_entries++);
        nm=names+names_len;
        e->name=names_len;
        e->slot=0xFFFF;
        e->cluster=cluster;
        e->file_size=0;
        e->is_dir=1;
        e->disk=0;
        for (i=0;fname[i] && i<NAME_MAX;i++) nm[i]=fname[i];
        nm[i]=0;
        names_len+=i+1;
        e->key=sort_key(nm);
        show_progress();
        return;
    }
    if (size == 0) return;
    for (q = fname; *q; q++) if (*q == '.') ext = q;
    if (!ext || !ext_is_image(ext + 1, size)) return;
    /* Only ADFs in this first prototype; other formats are not shown. */
    if (lower((unsigned char)ext[1]) != 'a' ||
        lower((unsigned char)ext[2]) != 'd' ||
        lower((unsigned char)ext[3]) != 'f' || ext[4]) return;
    if (!listing_room()) { n_skipped++; show_progress(); return; }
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
    e = item(n_entries++);
    nm = names + names_len;
    e->name = names_len;
    e->slot = indexed ? (uint16_t)idx : 0xFFFF;
    e->cluster=cluster;
    e->file_size=size;
    e->is_dir=0;
    e->disk=hidden_disk_number(fname);
    q = indexed ? fname + 8 : fname;
    while (*q == '_' || *q == '-' || *q == ' ' || *q == '.') q++;
    while (q < ext && n < NAME_MAX) {
        char c = *q++;
        nm[n++] = (c == '_') ? ' ' : c;
    }
    while (n && nm[n-1] == ' ') n--;
    nm[n] = 0;
    if (!n) n = (unsigned)(put_str(nm, "(unnamed)") - nm);
    names_len += n + 1;
    e->key = sort_key(nm);
    show_progress();
}
/* Order by name: capitals do not matter, and numbers count as numbers, so
 * "Disk 2" comes before "Disk 10". */
static int compare_names(const char *a, const char *b)
{
    for (;;) {
        char c = *a, d = *b;
        if (is_digit(c) && is_digit(d)) {
            int diff = 0;
            while (*a == '0') a++;
            while (*b == '0') b++;
            while (is_digit(*a) && is_digit(*b)) {
                if (!diff)
                    diff = *a - *b;
                a++;
                b++;
            }
            if (is_digit(*a)) return 1;
            if (is_digit(*b)) return -1;
            if (diff) return diff;
            continue;
        }
        if (c != d) {
            int diff = (int)fold[(uint8_t)c] - (int)fold[(uint8_t)d];
            if (diff) return diff;
        }
        if (!c)
            return 0;
        a++;
        b++;
    }
}

/* Folders first, then numbered images (DSKAnnnn), then the rest by name. */
static int compare_entries(const struct entry *a, const struct entry *b)
{
    int r;
    if (a->is_dir != b->is_dir)
        return a->is_dir ? -1 : 1;
    if (a->slot != b->slot)
        return a->slot < b->slot ? -1 : 1;
    if (a->key != b->key)
        return a->key < b->key ? -1 : 1;
    r = compare_names(name_of(a), name_of(b));
    return r ? r : (int)a->disk - (int)b->disk;
}

/* Merge sort: about 35000 comparisons for 3200 entries, where a simple
 * insertion sort could need 5 million. Equal entries keep their order. */
static void sort_entries(void)
{
    uint16_t *tmp = order + n_entries;   /* listing_room() left space */
    unsigned i, w;
    for (i = 0; i < n_entries; i++)
        order[i] = (uint16_t)i;
    for (w = 1; w < n_entries; w <<= 1) {
        unsigned lo;
        for (lo = 0; lo + w < n_entries; lo += w << 1) {
            unsigned mid = lo + w, hi = mid + w, a, b, k = lo;
            if (hi > n_entries)
                hi = n_entries;
            if (compare_entries(item(order[mid - 1]), item(order[mid])) <= 0)
                continue;                   /* already in order */
            for (i = lo; i < mid; i++)
                tmp[i] = order[i];
            a = lo;
            b = mid;
            while (a < mid && b < hi)
                order[k++] = compare_entries(item(tmp[a]), item(order[b])) <= 0
                             ? tmp[a++] : order[b++];
            while (a < mid)
                order[k++] = tmp[a++];
        }
    }
}

/* ------------------------------------------------------------------ */
/* Screen                                                                */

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
    ui_row_colors(ROW_SUB, C_HEAD_BG, C_SUB_FG);
    ui_print(2, ROW_TITLE, "\x82  Amiga ADF Browser v1.5 / Brought to you in 2026 by "
                           "-=< TurbidVisions >=-");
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

/* Message centred in the list area (2 lines). */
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
/* List                                                                  */

static unsigned sel, top;

/* Images marked with F1, in slot order. They stay marked in other folders. */
struct mark {
    struct ff_disk disk;
    char name[NAME_MAX + 1] __attribute__((aligned(4)));
};
static struct mark marks[FF_MAX_DISKS];
static unsigned    n_marks;

/* The slot an entry is marked for (1 to 5), or 0. */
static unsigned mark_of(const struct entry *e)
{
    unsigned i;
    if (!e->is_dir)
        for (i = 0; i < n_marks; i++)
            if (marks[i].disk.cluster == e->cluster)
                return i + 1;
    return 0;
}

static void set_mark(struct mark *m, const struct entry *e)
{
    m->disk.dir_cluster = current_directory;
    m->disk.cluster = e->cluster;
    m->disk.size = e->file_size;
    put_str(m->name, name_of(e));
}

/* F1: marks an image, or removes its mark and closes the gap. Returns a
 * message if it could not. */
static const char *toggle_mark(const struct entry *e)
{
    unsigned n = mark_of(e);
    if (e->is_dir)
        return "F1 marks disks, not folders.";
    if (n) {
        for (; n < n_marks; n++)
            marks[n - 1] = marks[n];
        n_marks--;
    } else if (n_marks == FF_MAX_DISKS) {
        return "5 disks are already marked. F1 on a marked disk removes it.";
    } else {
        set_mark(&marks[n_marks++], e);
    }
    return 0;
}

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
            const struct entry *e = item(order[k]);
            if (e->is_dir) put_str(buf, "DIR");
            else if (e->slot == 0xFFFF) put_str(buf, "---");
              else put_uint(buf, e->slot, 3);
            ui_print(4, row, buf);
            if (mark_of(e))
                ui_mark(8, row, (unsigned char)('0' + mark_of(e)));
            ui_print_n(10, row, name_of(e), NAME_MAX);
        }
    }
    if (top > 0)
        ui_putc(UI_COLS - 2, ROW_LIST0, 0x80);
    if (top + LIST_ROWS < n_entries)
        ui_putc(UI_COLS - 2, ROW_LIST0 + LIST_ROWS - 1, 0x81);
}

/* PgUp/PgDn: moves the list by one full screen. The bar keeps its place, and
 * goes to the first or last entry when there is no full screen left. */
static void page(int down)
{
    unsigned last_top = n_entries > LIST_ROWS ? n_entries - LIST_ROWS : 0;
    if (down) {
        sel = sel + LIST_ROWS < n_entries ? sel + LIST_ROWS : n_entries - 1;
        top = top + LIST_ROWS < last_top ? top + LIST_ROWS : last_top;
    } else {
        sel = sel > LIST_ROWS ? sel - LIST_ROWS : 0;
        top = top > LIST_ROWS ? top - LIST_ROWS : 0;
    }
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
    if (n_marks) {
        p = put_str(p, n_marks == 1 ? "   F10: load the marked disk in slot 1"
                                    : "   F10: load the marked disks in slots 1-");
        if (n_marks > 1)
            put_uint(p, n_marks, 1);
    } else {
        put_str(p, item(order[sel])->is_dir ? "   folder: RETURN to open"
                                              : "   F10/FIRE: load in slot 1");
    }
    status_line(buf);
    show();
}

/* ------------------------------------------------------------------ */
/* Reading the USB stick                                                 */

/* The line under the title, with a warning if the folder has too many items. */
static void show_count(void)
{
    char buf[80] __attribute__((aligned(4))), *p;
    p = put_uint(buf, n_entries, 1);
    if (n_skipped) {
        p = put_str(p, " of ");
        p = put_uint(p, n_entries + n_skipped, 1);
        put_str(p, " entries shown (memory full). Split this folder to see the rest.");
    } else {
        put_str(p, n_entries == 1 ? " entry in current folder"
                                  : " entries in current folder");
    }
    ui_row_colors(ROW_SUB, C_HEAD_BG, n_skipped ? C_WARN : C_SUB_FG);
    subtitle(buf);
}

static int scan(void)
{
    int r;

    for (;;) {
        if (!force_refresh && listing_lookup(current_directory))
            break;
        draw_frame();
        subtitle("Reading USB storage...");
        footer("Please wait...");
        message("Reading USB directory", 0, C_TEXT);
        r = da_enter(&dast);
        if (r != DA_OK) {
            hw_drive_off();
            footer("RETURN / FIRE: retry");
            message("Gotek did not respond in Direct Access mode.",
                    "Check FlashFloppy v3+ and max-cyl=255",
                    C_ERR);
            wait_fire();
            continue;
        }
        own_slot = dast.current_index;
        listing_start();
        mem_set(slot_seen, 0, sizeof(slot_seen));
        r = fat_scan_directory(current_directory, add_entry);
        hw_drive_off(); /* the head stays at cylinder 255 */
        if (r != FAT_OK) {
            footer("RETURN / FIRE: retry");
            message(r == FAT_ERR_NOFS
                    ? "USB storage not recognized (FAT required)."
                    : "USB storage read error.", 0, C_ERR);
            wait_fire();
            continue;
        }
        listing_finish();
        break;
    }
    {
        show_count();
        return 0;
    }
}

/* ------------------------------------------------------------------ */
/* Launch                                                                */

/* Reboots only if the config was written and then read back identical. */
/* F10 and FIRE: loads the marked images or, with none marked, this one. */
static void launch(const struct entry *e)
{
    static struct mark one;
    static struct ff_disk disk[FF_MAX_DISKS];
    const struct mark *m = marks;
    unsigned n = n_marks, i;
    char b[80] __attribute__((aligned(4))), *q;
    int r;
    if (!n) {
        if (e->is_dir) {
            footer("F10 requires an ADF file   FIRE: return");
            message("Select an ADF, not a folder", 0, C_ERR);
            wait_fire();
            return;
        }
        set_mark(&one, e);
        m = &one;
        n = 1;
    }
    for (i = 0; i < n; i++)
        disk[i] = m[i].disk;
    if (n == 1) {
        footer("Saving slot 1. Do not switch off.");
        message("Loading:", m[0].name, C_HEAD_FG);
    } else {
        q = put_str(b, "Saving slots 1-");
        q = put_uint(q, n, 1);
        put_str(q, ". Do not switch off.");
        footer(b);
        message("Loading:", 0, C_HEAD_FG);
        for (i = 0; i < n; i++) {
            q = put_uint(b, i + 1, 1);
            q = put_str(q, "  ");
            put_str(q, m[i].name);
            ui_print(5, 13 + (int)i, b);
        }
        show();
    }
    r = ff_launch(disk, n);
    if (r != 0) {
        hw_drive_off();
        footer("RETURN / FIRE: back to menu");
        message(ff_error_text(r), ff_writes_sent
                ? "The slots may be partly saved. Check HXCSDFE.CFG before use."
                : "Nothing was written.", C_ERR);
        q = put_str(b, "Error ");
        q = put_uint(q, (unsigned)-r, 1);
        q = put_str(q, "  sectors sent ");
        put_uint(q, ff_writes_sent, 1);
        ui_center(15, b);
        if (ff_missing_disk)
            ui_center(17, m[ff_missing_disk - 1].name);
        show();
        wait_fire();
        return;
    }
    da_leave();           /* head at cylinder 0: FlashFloppy mounts the image */
    footer("If stuck: CTRL + Amiga + Amiga");
    message("Rebooting...", m[0].name, C_HEAD_FG);
    hw_delay_ms(300);     /* the original selector does not wait here at all */
    hw_reboot();
}

/* ------------------------------------------------------------------ */

/* F5: who wrote the code this program is built from. */
static void credits(void)
{
    static const struct {
        uint8_t row, name;            /* name: 1 = shown in the title colour */
        const char *text;
    } lines[] = {
        {  3, 1, "Gotek Menu for Amiga 1000        OlivierS. (sohappy), France" },
        {  4, 0, "The menu this browser grew from. MIT licence." },
        {  5, 0, "github.com/sohappy/Gotek-Menu-for-Amiga-1000" },
        {  7, 1, "FlashFloppy and its selector     Keir Fraser" },
        {  8, 0, "The Gotek firmware, and the code that saves the slots." },
        {  9, 0, "github.com/keirf/flashfloppy" },
        { 11, 1, "HxC Floppy Emulator selector     Jean-Francois DEL NERO (HxC2001)" },
        { 12, 0, "The original of the FlashFloppy selector. GPL v2 or later." },
        { 13, 0, "hxc2001.com" },
        { 15, 1, "FAT16/32 File IO Library         Ultra-Embedded.com" },
        { 16, 0, "Finds the files for the saved slots." },
        { 18, 1, "8x8 font                         Daniel Hepper" },
        { 19, 0, "Public domain." },
        { 21, 1, "Thank you for sharing your work!" },
    };
    unsigned i;
    int k;
    draw_frame();
    subtitle("Credits");
    footer("F5 / RETURN / FIRE: back to the list");
    for (i = 0; i < sizeof(lines) / sizeof(lines[0]); i++) {
        ui_row_colors(lines[i].row, C_BG, lines[i].name ? C_HEAD_FG : C_TEXT);
        ui_print(lines[i].name ? 4 : 6, lines[i].row, lines[i].text);
    }
    show();
    do {
        hw_wait_frame();
        k = hw_input();
    } while (k != KEY_F5 && k != KEY_FIRE);
}

int main(void)
{
    uint32_t size;
    unsigned i;
    pool = exec_grab(&size);          /* the last use of the system */
    pool_end = pool + size;
    for (i = 0; i < 256; i++)
        fold[i] = lower((unsigned char)i);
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
        footer("RETURN open  F1 mark  F10/FIRE load  PGUP/PGDN page  R rescan  F5 credits");
        draw_list();
        if (n_entries)
            update_selection(1);
        else {
            footer("LEFT parent folder   R rescan   F5 credits");
            status_line("");
            message(n_skipped ? "Not enough memory to list this folder."
                              : "This folder contains no supported entries.",
                    "Use LEFT to return to parent.", C_TEXT);
        }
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
            else if ((k == KEY_PGUP || k == KEY_PGDN) && n_entries) {
                page(k == KEY_PGDN);
                update_selection(1);
                continue;
            }
            else if (k == KEY_HOME)
                sel = 0;
            else if (k == KEY_END && n_entries)
                sel = n_entries - 1;
            else if (k == KEY_F1 && n_entries) {
                const char *why = toggle_mark(item(order[sel]));
                update_selection(1);
                if (why) {
                    status_line(why);
                    show();
                }
            }
            else if (k == KEY_F5) {
                credits();
                draw_frame();
                show_count();
                break;
            }
            else if (k == KEY_F10 && (n_entries || n_marks)) {
                launch(item(order[sel]));
                draw_frame();
                show_count();
                break;
            }
            else if (k == KEY_FIRE && n_entries) {
                const struct entry *chosen=item(order[sel]);
                if (chosen->is_dir) {
                    if (directory_depth < DIR_DEPTH && path_enter(name_of(chosen))) {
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
                    show_count();
                }
                break;
            } else if (k == KEY_RESCAN) {
                force_refresh=1;
                n_marks = 0;          /* the stick may have been changed */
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
