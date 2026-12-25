/*
 * fat.c: walks directories (FAT12/FAT16/FAT32, with an MBR or "superfloppy"),
 * with long names (VFAT). FlashFloppy does not support exFAT.
 * Sectors are read 8 at a time through the Direct Access protocol.
 */
#include "fat.h"
#include "da.h"

#define BLK_SECS  DA_NR_DATA_SEC
#define BLK_BYTES (BLK_SECS * 512)

static uint8_t  dirblk[BLK_BYTES];
static uint32_t dir_tag;
static int      dir_ok;
static uint8_t  fatblk[BLK_BYTES];
static uint32_t fat_tag;
static int      fat_ok;

static char     lfn[256];
static char     name[256];
static fat_meta_cb meta_callback;
/* v40 read-only exact lookup. All state resides in fat.c. */
static uint32_t v40_cluster, v40_size;
static unsigned v40_seen, v40_matches;
static void v40_entry(const char *nm, uint32_t sz, uint8_t attr, uint32_t cl)
{
    static const char target[]="HXCSDFE.CFG";
    unsigned i=0;
    v40_seen++;
    if (attr & FAT_ATTR_DIR) return;
    while (target[i] && nm[i]) {
        unsigned char a=(unsigned char)target[i], b=(unsigned char)nm[i];
        if (a>='A' && a<='Z') a=(unsigned char)(a+32);
        if (b>='A' && b<='Z') b=(unsigned char)(b+32);
        if (a!=b) return;
        i++;
    }
    if (!target[i] && !nm[i]) {
        v40_matches++;
        v40_cluster=cl;
        v40_size=sz;
    }
}
int fat_v40_find_hxc(uint32_t *cluster, uint32_t *size, unsigned *seen, unsigned *matches)
{
    int rc;
    v40_cluster=v40_size=0;
    v40_seen=v40_matches=0;
    rc=fat_scan_root_meta(v40_entry);
    if (cluster) *cluster=v40_cluster;
    if (size) *size=v40_size;
    if (seen) *seen=v40_seen;
    if (matches) *matches=v40_matches;
    return rc;
}


/* v41: read-only root callback probe, isolated from HxC mapping. */
static unsigned v41_entered, v41_calls, v41_matches, v41_first_attr;
static uint32_t v41_first_cluster;
static char v41_first_name[32];
static void v41_entry(const char *nm, uint32_t sz, uint8_t attr, uint32_t cl)
{
    unsigned i=0, same=1;
    static const char target[]="HXCSDFE.CFG";
    (void)sz;
    v41_calls++;
    if (v41_calls==1) {
        for (i=0;i<31 && nm[i];i++) v41_first_name[i]=nm[i];
        v41_first_name[i]=0;
        v41_first_attr=attr;
        v41_first_cluster=cl;
    }
    if (attr & FAT_ATTR_DIR) return;
    for (i=0;target[i] || nm[i];i++) {
        unsigned char a=(unsigned char)target[i], b=(unsigned char)nm[i];
        if (a>='A' && a<='Z') a=(unsigned char)(a+32);
        if (b>='A' && b<='Z') b=(unsigned char)(b+32);
        if (a!=b) {same=0;break;}
    }
    if (same) v41_matches++;
}
int fat_v41_probe(unsigned *entered, unsigned *calls, unsigned *matches,
                  char *first, unsigned *attr, uint32_t *cluster)
{
    unsigned i;
    int rc;
    v41_entered=1; v41_calls=0; v41_matches=0;
    v41_first_attr=0; v41_first_cluster=0; v41_first_name[0]=0;
    rc=fat_scan_root_meta(v41_entry);
    if (entered) *entered=v41_entered;
    if (calls) *calls=v41_calls;
    if (matches) *matches=v41_matches;
    if (attr) *attr=v41_first_attr;
    if (cluster) *cluster=v41_first_cluster;
    if (first) {
        for (i=0;i<31 && v41_first_name[i];i++) first[i]=v41_first_name[i];
        first[i]=0;
    }
    return rc;
}
static const uint8_t *get_sec(uint32_t lba, uint8_t *blk, uint32_t *tag,
                              int *ok)
{
    uint32_t base = lba & ~(uint32_t)(BLK_SECS - 1);
    if (!*ok || *tag != base) {
        *ok = 0;
        if (da_read_lba(base, blk) != DA_OK)
            return NULL;
        *tag = base;
        *ok = 1;
    }
    return blk + ((lba - base) << 9);
}

#define DIRSEC(l) get_sec((l), dirblk, &dir_tag, &dir_ok)
#define FATSEC(l) get_sec((l), fatblk, &fat_tag, &fat_ok)

static int is_vbr(const uint8_t *s)
{
    uint8_t spc = s[13];
    if (s[0] != 0xEB && s[0] != 0xE9 && s[0] != 0xE8)
        return 0;
    if (le16(s + 11) != 512)
        return 0;
    if (spc == 0 || (spc & (spc - 1)))
        return 0;
    if (s[16] < 1 || s[16] > 2)
        return 0;
    return le16(s + 14) != 0;
}

static unsigned log2u(unsigned v)
{
    unsigned n = 0;
    while (v > 1) {
        v >>= 1;
        n++;
    }
    return n;
}

/* Volume parameters */
static int      fat_type;      /* 12, 16, 32 */
static uint32_t fat_start, root_start, root_secs, data_start, root_clus;
static unsigned spc_shift, spc;

static uint32_t next_cluster(uint32_t cl)
{
    const uint8_t *s;
    uint32_t off;
    if (fat_type == 32) {
        off = cl << 2;
        s = FATSEC(fat_start + (off >> 9));
        if (!s)
            return 0xFFFFFFFF;
        return le32(s + (off & 511)) & 0x0FFFFFFF;
    } else { /* FAT16 (the FAT12/16 root is never chained) */
        off = cl << 1;
        s = FATSEC(fat_start + (off >> 9));
        if (!s)
            return 0xFFFFFFFF;
        return le16(s + (off & 511));
    }
}

/* Long name state */
static int     lfn_expect;    /* next expected ordinal (0 = complete) */
static uint8_t lfn_chk;
static int     lfn_valid;

static const uint8_t lfn_off[13] __attribute__((aligned(4))) = { 1, 3, 5, 7, 9, 14, 16, 18, 20, 22, 24,
                                     28, 30 };

/* 0 = continue, 1 = end of directory */
static int do_sector(const uint8_t *s, fat_cb cb)
{
    unsigned e;
    for (e = 0; e < 16; e++, s += 32) {
        uint8_t attr = s[11];
        if (s[0] == 0x00)
            return 1;
        if (s[0] == 0xE5) {
            lfn_valid = 0;
            continue;
        }
        if ((attr & 0x3F) == 0x0F) {
            unsigned ord = s[0] & 0x1F, k, pos;
            if (s[0] & 0x40) {
                lfn_valid = (ord >= 1 && ord <= 19);
                lfn_expect = (int)ord;
                lfn_chk = s[13];
                if (lfn_valid)          /* the end, if the last part is full */
                    lfn[ord * 13 < 255 ? ord * 13 : 255] = 0;
            }
            if (!lfn_valid || (int)ord != lfn_expect || s[13] != lfn_chk) {
                lfn_valid = 0;
                continue;
            }
            pos = (ord - 1) * 13;
            for (k = 0; k < 13 && pos + k < 255; k++) {
                const uint8_t *u = s + lfn_off[k];
                uint8_t c = u[0];
                if (u[1])
                    c = (c == 0xFF && u[1] == 0xFF) ? 0 : '?';
                lfn[pos + k] = (char)c;
            }
            lfn_expect--;
            continue;
        }
        if (attr & 0x08) { /* volume label */
            lfn_valid = 0;
            continue;
        }
        {
            uint8_t sum = 0;
            unsigned i, n = 0;
            for (i = 0; i < 11; i++)
                sum = (uint8_t)(((sum & 1) << 7) + (sum >> 1) + s[i]);
            if (lfn_valid && lfn_expect == 0 && sum == lfn_chk && lfn[0]) {
                for (i = 0; i < 255 && lfn[i]; i++)
                    name[i] = lfn[i];
                n = i;
            } else {
                for (i = 0; i < 8 && s[i] != ' '; i++)
                    name[n++] = (char)((i == 0 && s[0] == 0x05) ? 0xE5 : s[i]);
                if (s[8] != ' ') {
                    name[n++] = '.';
                    for (i = 8; i < 11 && s[i] != ' '; i++)
                        name[n++] = (char)s[i];
                }
            }
            name[n] = 0;
            lfn_valid = 0;
            if (meta_callback)
                meta_callback(name, le32(s + 28), attr,
                              ((uint32_t)le16(s + 20) << 16) | le16(s + 26));
            else if (cb)
                cb(name, le32(s + 28), attr);
        }
    }
    return 0;
}

int fat_scan_root_meta(fat_meta_cb cb)
{
    int r;
    meta_callback = cb;
    r = fat_scan_root(NULL);
    meta_callback = NULL;
    return r;
}

static int mount_only;        /* only read the volume parameters */

int fat_scan_root(fat_cb cb)
{
    const uint8_t *s;
    uint8_t ptab[64] __attribute__((aligned(4)));
    uint32_t vol = 0, totsec, fatsz, rsvd, nfats, rootents, clusters;
    unsigned i;

    dir_ok = fat_ok = 0;
    lfn_valid = 0;

    s = DIRSEC(0);
    if (!s)
        return FAT_ERR_IO;
    if (s[510] != 0x55 || s[511] != 0xAA)
        return FAT_ERR_NOFS;
    if (!is_vbr(s)) {
        int found = 0;
        mem_cpy(ptab, s + 446, 64);
        for (i = 0; i < 4 && !found; i++) {
            const uint8_t *pe = ptab + 16 * i;
            uint32_t start = le32(pe + 8);
            if (pe[4] == 0 || start == 0)
                continue;
            s = DIRSEC(start);
            if (!s)
                return FAT_ERR_IO;
            if (is_vbr(s)) {
                vol = start;
                found = 1;
            }
        }
        if (!found)
            return FAT_ERR_NOFS;
    }
    /* s points to the volume's boot sector */
    spc = s[13];
    spc_shift = log2u(spc);
    rsvd = le16(s + 14);
    nfats = s[16];
    rootents = le16(s + 17);
    totsec = le16(s + 19) ? le16(s + 19) : le32(s + 32);
    fatsz = le16(s + 22) ? le16(s + 22) : le32(s + 36);
    root_clus = le32(s + 44);

    root_secs = (rootents * 32 + 511) >> 9;
    fat_start = vol + rsvd;
    root_start = fat_start + fatsz;
    if (nfats == 2)
        root_start += fatsz;
    data_start = root_start + root_secs;
    clusters = (totsec - (data_start - vol)) >> spc_shift;
    fat_type = (clusters < 4085) ? 12 : (clusters < 65525) ? 16 : 32;
    if (fat_type == 32 && (root_secs != 0 || le16(s + 22) != 0))
        return FAT_ERR_NOFS;
    if (mount_only)
        return FAT_OK;

    if (fat_type != 32) {
        for (i = 0; i < root_secs; i++) {
            s = DIRSEC(root_start + i);
            if (!s)
                return FAT_ERR_IO;
            if (do_sector(s, cb))
                break;
        }
    } else {
        uint32_t cl = root_clus;
        unsigned guard = 0;
        while (cl >= 2 && cl < 0x0FFFFFF8 && guard++ < 4096) {
            for (i = 0; i < spc; i++) {
                s = DIRSEC(data_start + ((cl - 2) << spc_shift) + i);
                if (!s)
                    return FAT_ERR_IO;
                if (do_sector(s, cb))
                    return FAT_OK;
            }
            cl = next_cluster(cl);
            if (cl == 0xFFFFFFFF)
                return FAT_ERR_IO;
        }
    }
    return FAT_OK;
}

/* Breadth-first, bounded directory traversal. All buffers are static to
 * avoid deep recursion on a 68000 stack. No writes are performed. */
#define TREE_QUEUE 64
#define TREE_PATH 256
struct tree_dir { uint32_t cluster; char path[TREE_PATH]; };
static struct tree_dir tree_dirs[TREE_QUEUE];
static unsigned tree_head, tree_tail;
static int tree_error;
static fat_tree_cb tree_user_cb;
static char tree_prefix[TREE_PATH];

static void tree_entry(const char *entry, uint32_t size,
                       uint8_t attr, uint32_t cluster)
{
    char path[TREE_PATH];
    unsigned i=0, j=0;
    if (entry[0]=='.' && (entry[1]==0 ||
        (entry[1]=='.' && entry[2]==0))) return;
    while (tree_prefix[i] && i < TREE_PATH-1) {
        path[i]=tree_prefix[i]; ++i;
    }
    if (i && i<TREE_PATH-1) path[i++]='/';
    while (entry[j] && i<TREE_PATH-1) path[i++]=entry[j++];
    if (entry[j]) { tree_error=FAT_ERR_LIMIT; return; }
    path[i]=0;
    if (attr & FAT_ATTR_DIR) {
        if (cluster < 2 || tree_tail>=TREE_QUEUE) {
            tree_error=FAT_ERR_LIMIT; return;
        }
        tree_dirs[tree_tail].cluster=cluster;
        mem_cpy(tree_dirs[tree_tail].path,path,i+1);
        tree_tail++;
    } else if (tree_user_cb) {
        tree_user_cb(path,size,attr,cluster);
    }
}

int fat_scan_tree(fat_tree_cb cb)
{
    int r;
    tree_head=tree_tail=0;
    tree_error=0;
    tree_user_cb=cb;
    tree_prefix[0]=0;
    r=fat_scan_root_meta(tree_entry);
    if (r != FAT_OK) return r;
    if (tree_error) return tree_error;
    if (fat_type == 12 && tree_tail) return FAT_ERR_NOFS;
    meta_callback=tree_entry;
    while (tree_head < tree_tail && !tree_error) {
        uint32_t cl=tree_dirs[tree_head].cluster;
        unsigned guard=0, i, j=0;
        const uint8_t *sec;
        while (tree_dirs[tree_head].path[j] && j<TREE_PATH-1) {
            tree_prefix[j]=tree_dirs[tree_head].path[j]; j++;
        }
        tree_prefix[j]=0;
        tree_head++;
        lfn_valid=0;
        while (cl>=2 && cl < (fat_type==32 ? 0x0FFFFFF8u : 0xFFF8u)
               && guard++<4096 && !tree_error) {
            int end=0;
            for (i=0;i<spc;i++) {
                sec=DIRSEC(data_start+((cl-2)<<spc_shift)+i);
                if (!sec) { meta_callback=NULL; return FAT_ERR_IO; }
                if (do_sector(sec,NULL)) { end=1; break; }
                if (tree_error) break;
            }
            if (end) break;
            cl=next_cluster(cl);
            if (cl==0xFFFFFFFFu) { meta_callback=NULL; return FAT_ERR_IO; }
        }
        if (guard>=4096) tree_error=FAT_ERR_LIMIT;
    }
    meta_callback=NULL;
    return tree_error ? tree_error : FAT_OK;
}

/* On-demand scan: no queue, no recursion, no child directory reads. */
static int in_chain(uint32_t cl)
{
    return cl >= 2 && cl < (fat_type == 32 ? 0x0FFFFFF8u : 0xFFF8u);
}

/* Lists a cluster chain. Reads one block ahead: see da_prefetch(). */
static int scan_chain(uint32_t cl)
{
    unsigned guard = 0, i;
    int r = FAT_OK;
    lfn_valid = 0;
    while (in_chain(cl)) {
        uint32_t lba = data_start + ((cl - 2) << spc_shift);
        uint32_t end = lba + spc, next = 0;
        if (guard++ >= 4096)
            return FAT_ERR_LIMIT;
        for (i = 0; i < spc; i++, lba++) {
            const uint8_t *sec = DIRSEC(lba);
            if (!sec)
                return FAT_ERR_IO;
            /* A new block, and the directory goes on after it */
            if ((i == 0 || !(lba & (BLK_SECS - 1))) && dirblk[BLK_BYTES - 32]) {
                uint32_t want = dir_tag + BLK_SECS;
                if (want >= end) {
                    next = next_cluster(cl);
                    want = in_chain(next)
                        ? (data_start + ((next - 2) << spc_shift))
                          & ~(uint32_t)(BLK_SECS - 1)
                        : dir_tag;
                }
                if (want != dir_tag)
                    da_prefetch(want);
            }
            if (do_sector(sec, NULL))
                goto out;
        }
        cl = next ? next : next_cluster(cl);
        if (cl == 0xFFFFFFFFu) {
            r = FAT_ERR_IO;
            break;
        }
    }
out:
    da_prefetch_cancel();
    return r;
}

int fat_scan_directory(uint32_t directory_cluster, fat_meta_cb cb)
{
    int r;
    unsigned i;
    /* Read the volume parameters again, but not the root folder. */
    mount_only = 1;
    r = fat_scan_root(NULL);
    mount_only = 0;
    if (r != FAT_OK)
        return r;
    if (directory_cluster == 0 && fat_type == 32)
        directory_cluster = root_clus;
    if (directory_cluster && (fat_type == 12 || directory_cluster < 2))
        return FAT_ERR_NOFS;
    meta_callback = cb;
    if (directory_cluster)
        r = scan_chain(directory_cluster);
    else
        for (i = 0; i < root_secs; i++) {
            const uint8_t *sec = DIRSEC(root_start + i);
            if (!sec)
                r = FAT_ERR_IO;
            if (!sec || do_sector(sec, NULL))
                break;
        }
    meta_callback = NULL;
    return r;
}

/* Resolve a file-relative sector through the FAT cluster chain. This does
 * not write, allocate, or alter the FAT. The caller must check file size. */
int fat_file_sector_lba(uint32_t first_cluster, uint32_t sector_index,
                        uint32_t *absolute_lba)
{
    uint32_t cl=first_cluster, steps, i;
    if (!absolute_lba || first_cluster<2) return FAT_ERR_NOFS;
    /* Geometry was initialized by the caller's successful root scan.
     * Do not rescan the root and disturb active FAT state. */
    if (spc==0 || spc_shift>7 || (fat_type!=16 && fat_type!=32))
        return FAT_ERR_NOFS;
    steps=sector_index >> spc_shift;
    if (steps>=4096) return FAT_ERR_LIMIT;
    for (i=0;i<steps;i++) {
        cl=next_cluster(cl);
        if (cl==0xffffffffu) return FAT_ERR_IO;
        if (cl<2 || cl >= (fat_type==32 ? 0x0ffffff8u : 0xfff8u))
            return FAT_ERR_LIMIT;
    }
    *absolute_lba=data_start+((cl-2)<<spc_shift)+(sector_index & (spc-1));
    return FAT_OK;
}
