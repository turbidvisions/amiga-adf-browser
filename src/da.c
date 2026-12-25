/*
 * da.c: "Direct Access" conversation with FlashFloppy, Amiga side.
 *
 * Reading: the DA track is read as raw MFM (sync 0x4489) and the IBM format
 * sectors (IDAM 0xFE / DAM 0xFB) are decoded here while the disk DMA is still
 * running. The read stops as soon as everything wanted has arrived.
 * Writing: a "Named Sector" is sent (mark 0x01 + sector number), a format
 * FlashFloppy accepts anywhere on the track, without an index pulse.
 */
#include "da.h"
#include "hw.h"

#define TRACK_WORDS  13000          /* ~2.1 turns of the DA track (6260 words each) */
#define WBUF_WORDS   (40 + 12 + 3 + 2 + 514 + 300)
#define SYNC         0x4489
#define ALL_DATA     0x1fe          /* sectors 1..8 */

static uint16_t trackbuf[TRACK_WORDS];
static uint16_t wbuf[WBUF_WORDS];
static uint8_t  secbuf[DA_SEC_SZ];
static uint16_t crc_tab[256];
static struct {                      /* the order mfm.S expects */
    uint8_t hi[256], lo[256];        /* data bits of half an MFM word */
    uint8_t crc_hi[256], crc_lo[256];
} dec;
uint16_t mfm_sector(const uint16_t *mfm, uint8_t *dst, const void *tab,
                    uint16_t crc);
static uint16_t enc_tab[256];        /* MFM word of a byte that follows a 0 bit */
static int      tables_ready;
static int      cur_cyl = -1;
static int      known_cnt = -1;      /* last cmd_cnt seen (-1 = unknown) */
static struct da_status last_st;     /* last status sector seen */
static int      last_st_ok;          /* and no command sent since */

static const char da_sig[8] __attribute__((aligned(4))) = { 'H','x','C','F','E','D','A',0 };

/* ------------------------------------------------------------------ */
/* CRC-CCITT and MFM decoding                                           */

static void init_tables(void)
{
    unsigned i, j;
    for (i = 0; i < 256; i++) {
        uint16_t c = (uint16_t)(i << 8);
        for (j = 0; j < 8; j++)
            c = (c & 0x8000) ? (uint16_t)((c << 1) ^ 0x1021) : (uint16_t)(c << 1);
        crc_tab[i] = c;
        dec.crc_hi[i] = (uint8_t)(c >> 8);
        dec.crc_lo[i] = (uint8_t)c;
        /* one MFM byte = 4 (clock, data) pairs -> 4 data bits */
        dec.lo[i] = (uint8_t)((((i >> 6) & 1) << 3) | (((i >> 4) & 1) << 2)
                              | (((i >> 2) & 1) << 1) | (i & 1));
        dec.hi[i] = (uint8_t)(dec.lo[i] << 4);
        for (c = 0, j = 0x100; j >>= 1; )
            c = (uint16_t)((c << 2) | ((i & j) ? 1 : (i & (j << 1)) ? 0 : 2));
        enc_tab[i] = c;
    }
    tables_ready = 1;
}

uint16_t crc16_ccitt(const uint8_t *p, unsigned n, uint16_t crc)
{
    if (!tables_ready)
        init_tables();
    while (n--)
        crc = (uint16_t)((crc << 8) ^ crc_tab[(uint8_t)((crc >> 8) ^ *p++)]);
    return crc;
}

static uint8_t mfm_decode(uint16_t w)
{
    return (uint8_t)(dec.hi[w >> 8] | dec.lo[w & 0xff]);
}

/* ------------------------------------------------------------------ */
/* MFM encoding for writes                                              */

static unsigned enc_pos;
static unsigned enc_prev;    /* last data bit sent */

static void enc_byte(uint8_t b)
{
    uint16_t w = enc_tab[b];
    if (enc_prev)
        w &= 0x7fff;                /* no clock bit after a 1 */
    enc_prev = b & 1;
    wbuf[enc_pos++] = w;
}

/* The same byte n times */
static void enc_run(uint8_t b, unsigned n)
{
    uint16_t *p, w;
    enc_byte(b);
    enc_byte(b);
    p = &wbuf[enc_pos];
    w = p[-1];
    enc_pos += n - 2;
    for (n -= 2; n; n--)
        *p++ = w;
}

static void enc_raw(uint16_t w)
{
    wbuf[enc_pos++] = w;
    enc_prev = w & 1;
}

#define CMD_BYTES 17                 /* the rest of a command sector is 0 */

/* Writes the command sector (sector 0) to the DA track. */
static int send_sector0(const uint8_t *data)
{
    static const uint8_t hdr[5] __attribute__((aligned(4))) = { 0xa1, 0xa1, 0xa1, 0x01, 0x00 };
    uint16_t crc;
    unsigned i;

    crc = crc16_ccitt(hdr, 5, 0xffff);
    crc = crc16_ccitt(data, DA_SEC_SZ, crc);

    enc_pos = 0;
    enc_prev = 0;
    enc_run(0x4e, 40);
    enc_run(0x00, 12);
    for (i = 0; i < 3; i++)  enc_raw(SYNC);
    enc_byte(0x01);                 /* FlashFloppy "Named Sector" */
    enc_byte(0);                    /* sector 0 = command */
    for (i = 0; i < CMD_BYTES; i++) enc_byte(data[i]);
    enc_run(0x00, DA_SEC_SZ - CMD_BYTES);
    enc_byte((uint8_t)(crc >> 8));
    enc_byte((uint8_t)crc);
    /* End of track: FlashFloppy needs more than 128 words after the data. */
    enc_run(0x4e, 300);

    last_st_ok = 0;
    return hw_write_raw(wbuf, enc_pos);
}

/* ------------------------------------------------------------------ */
/* Decoding the DA track while it is being read                         */

struct parse {
    /* in */
    int       want_data;    /* also read sectors 1..8 */
    uint32_t  lba;          /* ... of this window */
    uint8_t  *dst;
    int       want_cmd;     /* only accept this cmd_cnt (-1 = any) */
    int       want_wr;      /* only accept this write_cnt (-1 = any) */
    int       early;        /* the read started right after the command: see
                             * da_prefetch() */
    /* out */
    int       st_valid;
    struct da_status st;
    int       armed;
    uint16_t  got;
};

static void parse_init(struct parse *p)
{
    mem_set(p, 0, sizeof(*p));
    p->want_cmd = p->want_wr = -1;
}

static unsigned avail;      /* words of trackbuf already read */

/* Waits until n words are there. 0 if the read ends before that. */
static int need(unsigned n)
{
    while (avail < n) {
        unsigned a = hw_read_wait(avail);
        if (a == avail)
            return 0;
        avail = a;
    }
    return 1;
}

/* Decodes a data field (512 bytes + CRC) to dst; 1 if the CRC is right. */
static int decode_dam(const uint16_t *w, uint8_t *dst)
{
    /* 0xe295: CRC of A1 A1 A1 FB */
    uint16_t crc = mfm_sector(w, dst, &dec, 0xe295);
    w += DA_SEC_SZ;
    return crc == (uint16_t)((mfm_decode(w[0]) << 8) | mfm_decode(w[1]));
}

static void fill_status(struct da_status *st, const uint8_t *s)
{
    unsigned i;
    for (i = 0; i < 12; i++)
        st->fw_ver[i] = (char)s[8 + i];
    st->fw_ver[12] = 0;
    st->lba_base = le32(s + 20);
    st->cmd_cnt = s[24];
    st->write_cnt = s[26];
    st->last_cmd_status = s[27];
    st->nr_sec = s[33];
    st->current_index = le16(s + 34);
}

static int sig_ok(const uint8_t *s)
{
    unsigned i;
    for (i = 0; i < 8; i++)
        if (s[i] != (uint8_t)da_sig[i])
            return 0;
    return 1;
}

/* Returns 1 as soon as everything wanted has been read. Data sectors count
 * only after a status sector that shows the right window and counters, or
 * with p->early, before or after it. */
static int parse_track(struct parse *p)
{
    const uint16_t *w = trackbuf;
    unsigned i = 0;
    int cur = -1, sure = 0;

    p->armed = p->early;
    for (;;) {
        uint8_t mark;
        if (i >= avail && !need(i + 1))
            return 0;
        if (w[i] != SYNC) {
            i++;
            continue;
        }
        do {
            i++;
            if (!need(i + 1))
                return 0;
        } while (w[i] == SYNC);
        mark = mfm_decode(w[i++]);
        if (mark == 0xfe) {
            uint8_t idam[10] __attribute__((aligned(4))) = { 0xa1, 0xa1, 0xa1, 0xfe };
            unsigned k;
            if (!need(i + 6))
                return 0;
            for (k = 0; k < 6; k++)
                idam[4 + k] = mfm_decode(w[i + k]);
            i += 6;
            cur = (crc16_ccitt(idam, 10, 0xffff) == 0) ? idam[6] : -1;
        } else if (mark == 0xfb) {
            int s = cur;
            cur = -1;
            if (s < 0)
                continue;
            if (s != 0 && !(p->want_data && p->armed && s <= DA_NR_DATA_SEC
                            && !(p->got & (1u << s))))
                continue;
            if (!need(i + DA_SEC_SZ + 2))
                return 0;
            if (s == 0) {
                if (decode_dam(&w[i], secbuf) && sig_ok(secbuf)) {
                    int ok;
                    fill_status(&p->st, secbuf);
                    p->st_valid = 1;
                    known_cnt = p->st.cmd_cnt;
                    last_st = p->st;
                    last_st_ok = 1;
                    ok = (p->want_cmd < 0 || p->st.cmd_cnt == p->want_cmd)
                      && (p->want_wr < 0 || p->st.write_cnt == p->want_wr);
                    if (!p->want_data) {
                        if (ok)
                            return 1;
                    } else {
                        p->armed = ok && p->st.lba_base == p->lba;
                        if (!p->early || !p->armed) {
                            p->got = 0;
                            p->early = 0;
                        }
                        sure = p->armed;
                        if (sure && p->got == ALL_DATA)
                            return 1;
                    }
                }
            } else if (decode_dam(&w[i], p->dst + (unsigned)(s - 1) * DA_SEC_SZ)) {
                p->got |= (uint16_t)(1u << s);
                if (sure && p->got == ALL_DATA)
                    return 1;
            }
            i += DA_SEC_SZ + 2;
        } else {
            cur = -1;
        }
    }
}

static void read_begin(void)
{
    avail = 0;
    hw_read_start(trackbuf, TRACK_WORDS);
}

static int read_end(struct parse *p)
{
    int r;
    p->st_valid = 0;
    p->got = 0;
    r = parse_track(p);
    hw_read_stop();
    return r;
}

static int read_parse(struct parse *p)
{
    read_begin();
    return read_end(p);
}

/* ------------------------------------------------------------------ */
/* Head positioning                                                     */

static void seek(int cyl)
{
    if (cur_cyl < 0 || cyl == 0) {
        /* Recalibrate: step out until the TRACK0 signal. */
        int n = 0;
        while (!hw_track0() && n++ < 300)
            hw_step(0);
        cur_cyl = 0;
    }
    while (cur_cyl < cyl) {
        hw_step(1);
        cur_cyl++;
    }
    while (cur_cyl > cyl) {
        hw_step(0);
        cur_cyl--;
    }
    hw_settle();
}

/* ------------------------------------------------------------------ */
/* API                                                                   */

int da_status(struct da_status *st)
{
    struct parse p;
    int tries;
    for (tries = 0; tries < 4; tries++) {
        parse_init(&p);
        read_parse(&p);
        if (p.st_valid) {
            if (st)
                *st = p.st;
            return DA_OK;
        }
        hw_delay_ms(20);
    }
    return DA_ERR_NOSIG;
}

int da_enter(struct da_status *st)
{
    int tries;
    if (!tables_ready)
        init_tables();
    hw_drive_on();
    known_cnt = -1;
    last_st_ok = 0;
    if (cur_cyl != DA_CYL)
        seek(DA_CYL);
    for (tries = 0; tries < 3; tries++) {
        if (da_status(st) == DA_OK)
            return DA_OK;
        /* Full retry: recalibrate, then cylinder 255 again. */
        cur_cyl = -1;
        seek(DA_CYL);
    }
    return DA_ERR_NOSIG;
}

void da_leave(void)
{
    seek(0);
    hw_drive_off();
    cur_cyl = 0;
}

static void make_command(uint8_t *sec, uint8_t cmd, const uint8_t *param,
                         unsigned plen)
{
    unsigned i;
    mem_set(sec, 0, DA_SEC_SZ);
    for (i = 0; i < 8; i++)
        sec[i] = (uint8_t)da_sig[i];
    sec[8] = cmd;
    for (i = 0; i < plen && i < 8; i++)
        sec[9 + i] = param[i];
}

/* Sends a command and waits until it is accepted (cmd_cnt + 1). */
static int do_command(uint8_t cmd, const uint8_t *param, unsigned plen,
                      struct parse *p)
{
    uint8_t sec[DA_SEC_SZ] __attribute__((aligned(4)));
    int attempt, r;

    if (known_cnt < 0 && da_status(NULL) != DA_OK)
        return DA_ERR_NOSIG;

    make_command(sec, cmd, param, plen);

    for (attempt = 0; attempt < 3; attempt++) {
        uint8_t expect = (uint8_t)(known_cnt + 1);
        p->want_cmd = expect;
        send_sector0(sec);
        for (r = 0; r < 3; r++) {
            int done = read_parse(p);
            if (p->st_valid && p->st.cmd_cnt == expect) {
                if (p->st.last_cmd_status != 0)
                    return DA_ERR_CMD;
                if (!p->want_data || done)
                    return DA_OK;
                /* command accepted, data not complete yet */
                for (; r < 4; r++)
                    if (read_parse(p))
                        return DA_OK;
                return DA_ERR_READ;
            }
            if (p->st_valid && p->st.cmd_cnt != (uint8_t)(expect - 1))
                break; /* unexpected counter: send again */
        }
        if (known_cnt < 0 && da_status(NULL) != DA_OK)
            return DA_ERR_NOSIG;
    }
    return DA_ERR_NOSIG;
}

int da_command(uint8_t cmd, const uint8_t *param, unsigned plen,
               struct da_status *st)
{
    struct parse p;
    int r;
    parse_init(&p);
    r = do_command(cmd, param, plen, &p);
    if (st && p.st_valid)
        *st = p.st;
    return r;
}

static void window_param(uint8_t *prm, uint32_t lba)
{
    prm[0] = (uint8_t)lba;
    prm[1] = (uint8_t)(lba >> 8);
    prm[2] = (uint8_t)(lba >> 16);
    prm[3] = (uint8_t)(lba >> 24);
    prm[4] = 0;
    prm[5] = DA_NR_DATA_SEC;
}

/*
 * Reading ahead, for folders. da_prefetch() asks for a window and starts the
 * read; the disk DMA then fills trackbuf while the caller works on the block
 * before it. FlashFloppy sends nothing while it handles a command, and then
 * starts afresh with the new window (floppy_handle() and da_setup_track() in
 * its source). So sectors that arrive before the status sector are good too,
 * provided that the status sector then shows the command was accepted. This
 * saves waiting for sector 0 first, which takes most of a turn.
 */
static int      ahead;              /* a read is running */
static uint32_t ahead_lba;
static uint8_t  ahead_cnt;          /* cmd_cnt once the command is accepted */

void da_prefetch(uint32_t lba)
{
    uint8_t sec[DA_SEC_SZ] __attribute__((aligned(4)));
    uint8_t prm[6] __attribute__((aligned(4)));
    if (known_cnt < 0)
        return;
    window_param(prm, lba);
    make_command(sec, DA_CMD_SET_LBA, prm, 6);
    ahead_cnt = (uint8_t)(known_cnt + 1);
    ahead_lba = lba;
    ahead = 1;
    known_cnt = -1;                 /* unknown until a status sector is read */
    send_sector0(sec);
    read_begin();
}

void da_prefetch_cancel(void)
{
    if (ahead)
        hw_read_stop();
    ahead = 0;
}

/* The end of a read started by da_prefetch(). */
static int fetch_ahead(uint8_t *dst)
{
    struct parse p;
    ahead = 0;
    parse_init(&p);
    p.want_data = 1;
    p.early = 1;
    p.lba = ahead_lba;
    p.dst = dst;
    p.want_cmd = ahead_cnt;
    return read_end(&p) && p.st.last_cmd_status == 0;
}

/* Reads a window from the stick, never from the cache. */
static int fetch(uint32_t lba, uint8_t *dst)
{
    struct parse p;
    uint8_t prm[6] __attribute__((aligned(4)));
    int tries, r = DA_ERR_READ;

    if (ahead) {
        if (ahead_lba != lba)
            da_prefetch_cancel();
        else if (fetch_ahead(dst))
            return DA_OK;
    }
    window_param(prm, lba);
    for (tries = 0; tries < 3; tries++) {
        parse_init(&p);
        p.want_data = 1;
        p.lba = lba;
        p.dst = dst;
        r = do_command(DA_CMD_SET_LBA, prm, 6, &p);
        if (r == DA_OK)
            return DA_OK;
    }
    return r;
}

/* ------------------------------------------------------------------ */
/* Block cache (launch only)                                            */

#define CACHE_BLOCKS 6
static struct block {
    uint32_t base;
    unsigned used;              /* for replacing the least recently used */
    unsigned serial;            /* writes sent before this was read */
    int      valid;
    uint8_t  data[DA_BLOCK_SZ] __attribute__((aligned(4)));
} blocks[CACHE_BLOCKS];
static int      cache_on;
static unsigned use_clock, write_serial;
static int      wr_expect;      /* write_cnt after the sector being written */

void da_cache_start(void)
{
    unsigned i;
    for (i = 0; i < CACHE_BLOCKS; i++) {
        blocks[i].valid = 0;
        blocks[i].used = 0;
    }
    use_clock = write_serial = 0;
    cache_on = 1;
}

void da_cache_stop(void)
{
    cache_on = 0;
}

/* The entry holding base, or else the one to replace (then not valid). */
static struct block *find_block(uint32_t base)
{
    struct block *b, *old = blocks;
    for (b = blocks; b < blocks + CACHE_BLOCKS; b++) {
        if (b->valid && b->base == base)
            break;
        if (b->used < old->used)
            old = b;
    }
    if (b == blocks + CACHE_BLOCKS) {
        b = old;
        b->valid = 0;
        b->base = base;
    }
    b->used = ++use_clock;
    return b;
}

const uint8_t *da_block(uint32_t base, int fresh)
{
    struct block *b = find_block(base);
    if (!b->valid || (fresh && b->serial != write_serial)) {
        b->valid = 0;
        if (fetch(base, b->data) != DA_OK)
            return NULL;
        b->serial = write_serial;
        b->valid = 1;
    }
    return b->data;
}

int da_read_lba(uint32_t lba, uint8_t *dst)
{
    const uint8_t *p;
    if (!cache_on || (lba & (DA_NR_DATA_SEC - 1)))
        return fetch(lba, dst);
    p = da_block(lba, 0);
    if (!p)
        return DA_ERR_READ;
    mem_cpy(dst, p, DA_BLOCK_SZ);
    return DA_OK;
}

/* ------------------------------------------------------------------ */
/* Writing one data sector                                              */

int da_window_ready(uint32_t base)
{
    return last_st_ok && last_st.lba_base == base
        && last_st.nr_sec == DA_NR_DATA_SEC;
}

void da_write_begin(uint32_t base)
{
    find_block(base)->valid = 0;
    write_serial++;
    wr_expect = (uint8_t)(last_st.write_cnt + 1);
    last_st_ok = 0;
}

const uint8_t *da_write_readback(uint32_t base)
{
    struct block *b = find_block(base);
    struct parse p;
    int tries;
    b->valid = 0;
    for (tries = 0; tries < 3; tries++) {
        parse_init(&p);
        p.want_data = 1;
        p.lba = base;
        p.dst = b->data;
        p.want_wr = wr_expect;
        if (read_parse(&p)) {
            b->serial = write_serial;
            b->valid = 1;
            return b->data;
        }
    }
    return NULL;
}
