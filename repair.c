/*
 * repair.c - the structural part of --repair
 *
 * Runs before the BAM is made anew (tool_repair) and brings the chains in
 * order, following the concept shared with the V command of NODISKEMU-pico
 * (docufolder nodiskemu/validate-repair.md):
 *
 * - a bad link, a loop or a chain that runs into blocks already used is
 *   cut: the last good block gets the link 0/$FF, the block count of the
 *   entry is corrected; the entry that comes first in the directory keeps
 *   shared blocks. An entry whose first block is impossible stays as DEL
 *   on the header (a hint that something was there).
 * - a loop or a bad link in the directory ends the directory there.
 * - an unclosed file (*) is closed if its chain is complete, every block is
 *   allocated in the old BAM and no closed file has the same name (an
 *   interrupted @: replace); otherwise it is deleted.
 * - REL files: with one good chain the other one is rebuilt (side sectors
 *   from the data chain, or the data chain from the side sectors); with
 *   both broken the data become USR (record length kept in the entry),
 *   the side sectors DEL under the same name, and data blocks the side
 *   sectors still list beyond the cut a numbered USR NAME.2.
 * - --forensic: chains of blocks that are allocated in the BAM but belong
 *   to no entry are kept as DEL entries LOST.1, LOST.2 ...
 *
 * Directory art is left alone: entries without blocks (0/0, handled by
 * tool_repair), entries pointing into the directory or the header, and
 * entries sharing the first block of another entry.
 *
 * SPDX-License-Identifier: MIT (same terms as cc1541, see LICENSE)
 */

#include "cit.h"

#define REL_SS_TRACK      0x15
#define REL_SS_SECTOR     0x16
#define SSS_ID            0xfe
#define SS_FIRST_DATA     16
#define SS_DATA_BLOCKS    120

bool repair_forensic = false;

static image_type T;
static unsigned char *I;
static int *owner;          /* entry number (1..), 0 = none, -1 = system/directory */
static int nb;
static int changes;

static int
blk(int t, int s)
{
    if (t == no_track(T)) {
        return -1;
    }
    return linear_sector(T, t, s);
}

/* the block the link of d points to, -1 at the end or for a bad link */
static int
next_blk(const unsigned char *d)
{
    int t, s;
    if (!link_get(T, d, &t, &s)) {
        return -1;
    }
    return linear_sector(T, t, s);
}

/* the start block of a directory entry or a pair in an index block */
static void
pair(const unsigned char *p, int *t, int *s)
{
    ts_get(T, p, t, s);
}

static unsigned char *
block(int t, int s)
{
    return I + linear_sector(T, t, s) * BLOCKSIZE;
}

static void
say(const unsigned char *e, int number, const char *what)
{
    char name[3 * FILENAMEMAXSIZE + 1];
    petscii2ascii((unsigned char *)e + FILENAMEOFFSET, name, FILENAMEMAXSIZE, false);
    printf("  entry %d \"%s\": %s\n", number, name, what);
    changes++;
}

/* walk a chain without changing anything: number of blocks until the
   first problem; *clean if it ends with track 0 and every block is valid,
   not used by anybody yet and (old_bam) allocated in the BAM */
static int
probe(int t, int s, bool old_bam, bool *clean)
{
    char *seen = calloc(nb, 1);
    int n = 0;
    *clean = false;
    while (t != no_track(T)) {
        int b = blk(t, s);
        if (b < 0 || seen[b] || owner[b] != 0 || (old_bam && is_sector_free(T, I, t, s, 0, 0))) {
            free(seen);
            return n;
        }
        seen[b] = 1;
        n++;
        link_get(T, I + b * BLOCKSIZE, &t, &s);
    }
    free(seen);
    *clean = true;
    return n;
}

/* take a chain for entry number: cut before a bad or used block. Returns
   the number of blocks taken (0 if the first block is not available),
   *cut set if the chain had to be cut */
static int
take(int t, int s, int number, bool *cut)
{
    int n = 0;
    *cut = false;
    int b = blk(t, s);
    if (b < 0 || owner[b] != 0) {
        return 0;
    }
    while (1) {
        owner[b] = number;
        n++;
        unsigned char *d = I + b * BLOCKSIZE;
        if (link_is_end(T, d)) {
            return n;
        }
        int nbk = next_blk(d);
        if (nbk < 0 || owner[nbk] != 0) {
            link_set_end(T, d, 0xff);
            *cut = true;
            return n;
        }
        b = nbk;
    }
}

/* give the blocks of a chain back (an unclosed file that is deleted after all) */
static void
untake(int t, int s, int number)
{
    int b = blk(t, s);
    while (b >= 0 && owner[b] == number) {
        owner[b] = 0;
        b = next_blk(I + b * BLOCKSIZE);
    }
}

static void
set_blocks(unsigned char *e, int n)
{
    e[FILEBLOCKSLOOFFSET] = n & 0xff;
    e[FILEBLOCKSHIOFFSET] = n >> 8;
}

/* a free block for new data, not on the directory track: the first one
   from track 1 on (good enough for repairs) */
static int
free_block(int *t, int *s, bool dirtrack_ok)
{
    for (int tt = first_track(T); tt <= (int)image_num_tracks(T); tt++) {
        if (!dirtrack_ok && (int)tt == dirtrack(T)) {
            continue;
        }
        for (int ss = 0; ss < num_sectors(T, tt); ss++) {
            int b = linear_sector(T, tt, ss);
            if (owner[b] == 0 && !is_system_block(T, tt, ss) && (tt != 0)) {
                *t = tt;
                *s = ss;
                return b;
            }
        }
    }
    return -1;
}

/* the directory blocks in chain order (after the directory was repaired) */
static int
dir_blocks(ts_block *list, int max)
{
    int n = 0;
    int t = dirtrack(T);
    int s = first_dir_sector(T);
    while (t != no_track(T) && n < max) {
        list[n].track = t;
        list[n].sector = s;
        n++;
        link_get(T, block(t, s), &t, &s);
    }
    return n;
}

static bool
name_exists(const unsigned char *name)
{
    ts_block dl[256];
    int nd = dir_blocks(dl, 256);
    for (int i = 0; i < nd; i++) {
        unsigned char *d = block(dl[i].track, dl[i].sector);
        for (int k = 0; k < DIRENTRIESPERBLOCK; k++) {
            unsigned char *e = d + k * DIRENTRYSIZE;
            if (e[FILETYPEOFFSET] != 0 && memcmp(e + FILENAMEOFFSET, name, FILENAMEMAXSIZE) == 0) {
                return true;
            }
        }
    }
    return false;
}

/* a new closed directory entry; a new directory block if the directory is
   full. Returns false if there is no room. */
static bool
add_entry(const unsigned char *name, int type, int t, int s, int blocks, int number)
{
    ts_block dl[256];
    int nd = dir_blocks(dl, 256);
    unsigned char *e = NULL;
    for (int i = 0; i < nd && e == NULL; i++) {
        unsigned char *d = block(dl[i].track, dl[i].sector);
        for (int k = 0; k < DIRENTRIESPERBLOCK; k++) {
            if (d[k * DIRENTRYSIZE + FILETYPEOFFSET] == 0) {
                e = d + k * DIRENTRYSIZE;
                break;
            }
        }
    }
    if (e == NULL) {
        /* a new directory block on the directory track */
        int nt = -1;
        int ns = 0;
        int t0 = dirtrack(T);
        for (int ss = 0; ss < num_sectors(T, t0); ss++) {
            int b = linear_sector(T, t0, ss);
            if (owner[b] == 0 && !is_system_block(T, t0, ss)) {
                nt = t0;
                ns = ss;
                break;
            }
        }
        if (nt < 0) {
            printf("  no room in the directory for a new entry\n");
            return false;
        }
        unsigned char *last = block(dl[nd - 1].track, dl[nd - 1].sector);
        link_set(T, last, nt, ns);
        unsigned char *d = block(nt, ns);
        memset(d, 0, BLOCKSIZE);
        link_set_end(T, d, 0xff);
        owner[linear_sector(T, nt, ns)] = -1;
        e = d;
    }
    unsigned char link0 = e[0];
    unsigned char link1 = e[1];
    memset(e, 0, DIRENTRYSIZE);
    e[0] = link0;                   /* the first entry holds the block link */
    e[1] = link1;
    e[FILETYPEOFFSET] = 0x80 | type;
    ts_set(T, e + FILETRACKOFFSET, t, s);
    memcpy(e + FILENAMEOFFSET, name, FILENAMEMAXSIZE);
    set_blocks(e, blocks);
    (void)number;
    return true;
}

/* NAME.2, NAME.3 ... (the end overwritten if the name is too long) */
static void
numbered_name(const unsigned char *base, int n, unsigned char *out)
{
    unsigned char suffix[8];
    int ls = snprintf((char *)suffix, sizeof suffix, ".%d", n);
    int len = 0;
    while (len < FILENAMEMAXSIZE && base[len] != 0xa0) {
        len++;
    }
    if (len + ls > FILENAMEMAXSIZE) {
        len = FILENAMEMAXSIZE - ls;
    }
    memset(out, 0xa0, FILENAMEMAXSIZE);
    memcpy(out, base, len);
    memcpy(out + len, suffix, ls);
}

/* ---------------------------------------------------------------------- */
/*  REL files                                                             */
/* ---------------------------------------------------------------------- */

typedef struct {
    unsigned char *entry;
    int number;
    ts_block *data;           /* the data blocks */
    int ndata;
    int old_track;            /* the old index chain, reused where possible */
    int old_sector;
} rel_rebuild;

static rel_rebuild rebuilds[MAXNUMFILES];
static int nrebuilds;

/* data blocks as the side sectors list them; -1 if the index is unreadable */
static int
index_data(const unsigned char *e, ts_block *data, int max)
{
    ts_block index[REL_MAX_INDEX_BLOCKS];
    int ni = rel_index_blocks(T, I, e, index, REL_MAX_INDEX_BLOCKS);
    if (ni <= 0) {
        return -1;
    }
    int first = (block(index[0].track, index[0].sector)[2] == SSS_ID) ? 1 : 0;
    int n = 0;
    for (int i = first; i < ni; i++) {
        unsigned char *ss = block(index[i].track, index[i].sector);
        int last = link_is_end(T, ss) ? link_last(T, ss) : 255;
        for (int p = SS_FIRST_DATA; p + 1 <= last && n < max; p += 2) {
            int dt, ds;
            pair(ss + p, &dt, &ds);
            if (dt == no_track(T)) {
                break;
            }
            data[n].track = dt;
            data[n].sector = ds;
            n++;
        }
    }
    return n;
}

/* is the index sound on its own (not looking at the data chain): side
   sector chain readable, numbers and record length right, the listed data
   blocks possible and distinct */
static bool
index_sane(const unsigned char *e, int *ndata)
{
    ts_block index[REL_MAX_INDEX_BLOCKS];
    int ni = rel_index_blocks(T, I, e, index, REL_MAX_INDEX_BLOCKS);
    if (ni <= 0) {
        return false;
    }
    int first = (block(index[0].track, index[0].sector)[2] == SSS_ID) ? 1 : 0;
    if (ni == first) {
        return false;
    }
    char *seen = calloc(nb, 1);
    int n = 0;
    bool ok = true;
    for (int i = first; i < ni && ok; i++) {
        unsigned char *ss = block(index[i].track, index[i].sector);
        if (ss[3] != e[0x17] || ss[2] != (i - first) % 6) {
            ok = false;
            break;
        }
        int last = link_is_end(T, ss) ? link_last(T, ss) : 255;
        for (int p = SS_FIRST_DATA; p + 1 <= last; p += 2) {
            int dt, ds;
            pair(ss + p, &dt, &ds);
            int b = blk(dt, ds);
            if (b < 0 || seen[b] || owner[b] != 0) {
                ok = false;
                break;
            }
            seen[b] = 1;
            n++;
        }
        /* all but the last side sector are full */
        if (!link_is_end(T, ss) && n != (i - first + 1) * SS_DATA_BLOCKS) {
            ok = false;
        }
    }
    free(seen);
    *ndata = n;
    return ok && n > 0;
}

static void
repair_rel(unsigned char *e, int number)
{
    int t, s;
    pair(e + FILETRACKOFFSET, &t, &s);
    bool data_ok;
    int n = probe(t, s, false, &data_ok);
    const char *r = rel_check_index(T, I, e);
    bool index_ok = (r == NULL);
    ts_block index[REL_MAX_INDEX_BLOCKS];
    int ni = rel_index_blocks(T, I, e, index, REL_MAX_INDEX_BLOCKS);
    if (index_ok) {
        for (int i = 0; i < ni; i++) {
            if (owner[linear_sector(T, index[i].track, index[i].sector)] != 0) {
                index_ok = false;
            }
        }
    }
    bool cut;

    if (data_ok && index_ok) {
        take(t, s, number, &cut);
        for (int i = 0; i < ni; i++) {
            owner[linear_sector(T, index[i].track, index[i].sector)] = number;
        }
        return;
    }

    if (data_ok) {
        /* side sectors from the data chain, written once every block is known */
        rel_rebuild *rb = &rebuilds[nrebuilds++];
        rb->entry = e;
        rb->number = number;
        rb->ndata = n;
        pair(e + REL_SS_TRACK, &rb->old_track, &rb->old_sector);
        rb->data = malloc(sizeof(ts_block) * (n ? n : 1));
        take(t, s, number, &cut);
        int ct = t;
        int cs = s;
        for (int k = 0; k < n; k++) {
            rb->data[k].track = ct;
            rb->data[k].sector = cs;
            link_get(T, block(ct, cs), &ct, &cs);
        }
        return;
    }

    /* data chain broken: can the side sectors relink it? */
    int maxd = nb;
    ts_block *listed = malloc(sizeof(ts_block) * maxd);
    int nsane;
    bool relink = index_sane(e, &nsane);
    int nl = relink ? index_data(e, listed, maxd) : -1;
    relink = relink && nl == nsane;
    if (relink) {
        /* the index blocks must be free for this entry as well */
        for (int i = 0; i < ni; i++) {
            if (owner[linear_sector(T, index[i].track, index[i].sector)] != 0) {
                relink = false;
            }
        }
    }
    if (relink) {
        for (int k = 0; k < nl; k++) {
            unsigned char *d = block(listed[k].track, listed[k].sector);
            if (k + 1 < nl) {
                link_set(T, d, listed[k + 1].track, listed[k + 1].sector);
            } else if (!link_is_end(T, d)) {
                link_set_end(T, d, 0xff);
            }
            owner[linear_sector(T, listed[k].track, listed[k].sector)] = number;
        }
        for (int i = 0; i < ni; i++) {
            owner[linear_sector(T, index[i].track, index[i].sector)] = number;
        }
        ts_set(T, e + FILETRACKOFFSET, listed[0].track, listed[0].sector);
        say(e, number, "REL data chain linked anew from the side sectors");
        free(listed);
        return;
    }

    /* both broken: the data as USR, the side sectors as DEL of the same name */
    nl = index_data(e, listed, maxd);           /* what the index still lists */
    int sst, sss;
    pair(e + REL_SS_TRACK, &sst, &sss);
    int taken = take(t, s, number, &cut);
    unsigned char name[FILENAMEMAXSIZE];
    memcpy(name, e + FILENAMEOFFSET, FILENAMEMAXSIZE);
    if (taken == 0) {
        e[FILETYPEOFFSET] = 0x80 | FILETYPEDEL;
        ts_set(T, e + FILETRACKOFFSET, dirtrack(T), header_sector(T));
        set_blocks(e, 0);
    } else {
        e[FILETYPEOFFSET] = (e[FILETYPEOFFSET] & 0xf8) | FILETYPEUSR;
        set_blocks(e, taken);
    }
    e[REL_SS_TRACK] = 0;            /* no index any more */
    e[REL_SS_SECTOR] = 0;
    say(e, number, "REL with both chains broken: data kept as USR, side sectors as DEL of the same name");
    bool icut;
    int icount = take(sst, sss, number, &icut);
    if (icount > 0) {
        add_entry(name, FILETYPEDEL, sst, sss, icount, number);
    }
    /* data blocks the index lists beyond what was taken: NAME.2 */
    if (nl > 0) {
        int first = -1;
        int prev = -1;
        int cnt = 0;
        for (int k = 0; k < nl; k++) {
            int b = blk(listed[k].track, listed[k].sector);
            if (b < 0 || owner[b] != 0) {
                continue;
            }
            owner[b] = number;
            if (prev >= 0) {
                link_set(T, I + prev * BLOCKSIZE, listed[k].track, listed[k].sector);
            } else {
                first = k;
            }
            prev = b;
            cnt++;
        }
        if (prev >= 0) {
            if (!link_is_end(T, I + prev * BLOCKSIZE)) {
                link_set_end(T, I + prev * BLOCKSIZE, 0xff);
            }
            unsigned char nn[FILENAMEMAXSIZE];
            int k = 2;
            do {
                numbered_name(name, k++, nn);
            } while (name_exists(nn));
            add_entry(nn, FILETYPEUSR, listed[first].track, listed[first].sector, cnt, number);
        }
    }
    free(listed);
}

/* side sectors for a REL file whose data chain is good */
static void
rel_rebuild_index(rel_rebuild *rb)
{
    unsigned char *e = rb->entry;
    int nss = (rb->ndata + SS_DATA_BLOCKS - 1) / SS_DATA_BLOCKS;
    if (nss == 0) {
        nss = 1;
    }
    bool super = rel_has_super_side_sector(T);
    ts_block ss[126 * 6];
    ts_block sss = { 0, 0 };
    /* the old index blocks first, where they are still free */
    ts_block old[REL_MAX_INDEX_BLOCKS];
    int nold = 0;
    int ot = rb->old_track;
    int os = rb->old_sector;
    while (ot != no_track(T) && nold < REL_MAX_INDEX_BLOCKS) {
        int b = blk(ot, os);
        if (b < 0 || owner[b] != 0) {
            break;
        }
        old[nold].track = ot;
        old[nold].sector = os;
        nold++;
        owner[b] = -3;                  /* reserved while walking */
        link_get(T, I + b * BLOCKSIZE, &ot, &os);
    }
    for (int k = 0; k < nold; k++) {
        owner[linear_sector(T, old[k].track, old[k].sector)] = 0;
    }
    int useold = 0;
    for (int j = 0; j < nss + (super ? 1 : 0); j++) {
        int t;
        int s;
        if (useold < nold) {
            t = old[useold].track;
            s = old[useold].sector;
            useold++;
        } else if (free_block(&t, &s, false) < 0) {
            say(e, rb->number, "REL side sectors: disk full, not rebuilt");
            return;
        }
        owner[linear_sector(T, t, s)] = rb->number;
        if (super && j == 0) {
            sss.track = t;
            sss.sector = s;
        } else {
            ss[j - (super ? 1 : 0)].track = t;
            ss[j - (super ? 1 : 0)].sector = s;
        }
    }
    int reclen = e[0x17];
    for (int j = 0; j < nss; j++) {
        unsigned char *b = block(ss[j].track, ss[j].sector);
        memset(b, 0, BLOCKSIZE);
        int first = j * SS_DATA_BLOCKS;
        int count = rb->ndata - first;
        if (count > SS_DATA_BLOCKS) {
            count = SS_DATA_BLOCKS;
        }
        if (j + 1 < nss) {
            link_set(T, b, ss[j + 1].track, ss[j + 1].sector);
        } else {
            link_set_end(T, b, SS_FIRST_DATA + 2 * count - 1);
        }
        b[2] = j % 6;
        b[3] = reclen;
        int group = j / 6;
        for (int g = 0; g < 6 && group * 6 + g < nss; g++) {
            ts_set(T, b + 4 + 2 * g, ss[group * 6 + g].track, ss[group * 6 + g].sector);
        }
        for (int k = 0; k < count; k++) {
            ts_set(T, b + SS_FIRST_DATA + 2 * k, rb->data[first + k].track, rb->data[first + k].sector);
        }
    }
    if (super) {
        unsigned char *b = block(sss.track, sss.sector);
        memset(b, 0, BLOCKSIZE);
        link_set(T, b, ss[0].track, ss[0].sector);
        b[2] = SSS_ID;
        for (int g = 0; g * 6 < nss; g++) {
            ts_set(T, b + 3 + 2 * g, ss[g * 6].track, ss[g * 6].sector);
        }
        ts_set(T, e + REL_SS_TRACK, sss.track, sss.sector);
    } else {
        ts_set(T, e + REL_SS_TRACK, ss[0].track, ss[0].sector);
    }
    set_blocks(e, rb->ndata + nss + (super ? 1 : 0));
    say(e, rb->number, "REL side sectors built anew from the data chain");
}

/* ---------------------------------------------------------------------- */

static void
forensic_lost(void)
{
    char *pointed = calloc(nb, 1);
    char *lost = calloc(nb, 1);
    for (int t = first_data_track(T); t <= (int)image_num_tracks(T); t++) {
        for (int s = 0; s < num_sectors(T, t); s++) {
            int b = linear_sector(T, t, s);
            if (owner[b] == 0 && !is_system_block(T, t, s) && !is_sector_free(T, I, t, s, 0, 0)
                && !(fmt(T)->second_bam_track && (int)t == fmt(T)->second_bam_track)) {
                lost[b] = 1;
            }
        }
    }
    for (int t = first_data_track(T); t <= (int)image_num_tracks(T); t++) {
        for (int s = 0; s < num_sectors(T, t); s++) {
            int b = linear_sector(T, t, s);
            if (lost[b]) {
                int nbk = next_blk(I + b * BLOCKSIZE);
                if (nbk >= 0 && lost[nbk]) {
                    pointed[nbk] = 1;
                }
            }
        }
    }
    int n = 1;
    for (int pass = 0; pass < 2; pass++) {             /* chain starts first, then loops */
        for (int t = first_data_track(T); t <= (int)image_num_tracks(T); t++) {
            for (int s = 0; s < num_sectors(T, t); s++) {
                int b = linear_sector(T, t, s);
                if (!lost[b] || owner[b] != 0 || (pass == 0 && pointed[b])) {
                    continue;
                }
                bool cut;
                int count = 0;
                int ct = t;
                int cs = s;
                /* take only lost blocks */
                int cb = b;
                while (cb >= 0 && lost[cb] && owner[cb] == 0) {
                    owner[cb] = -2;
                    count++;
                    unsigned char *d = I + cb * BLOCKSIZE;
                    int nbk = next_blk(d);
                    if (!link_is_end(T, d) && (nbk < 0 || !lost[nbk] || owner[nbk] != 0)) {
                        link_set_end(T, d, 0xff);
                        break;
                    }
                    cb = nbk;
                }
                (void)cut;
                unsigned char name[FILENAMEMAXSIZE];
                do {
                    char a[17];
                    snprintf(a, sizeof a, "lost.%d", n++);
                    memset(name, 0xa0, FILENAMEMAXSIZE);
                    for (int k = 0; a[k]; k++) {
                        name[k] = a2p(a[k]);
                    }
                } while (name_exists(name));
                if (add_entry(name, FILETYPEDEL, ct, cs, count, 0)) {
                    printf("  %d lost block%s from %s kept as DEL \"lost.%d\"\n", count, count == 1 ? "" : "s", ts_name(T, ct, cs), n - 1);
                    changes++;
                }
            }
        }
    }
    free(pointed);
    free(lost);
}

/* returns the number of changes */
int
repair_structure(image_type type, unsigned char *image)
{
    T = type;
    I = image;
    nb = image_num_blocks(type);
    owner = calloc(nb, sizeof(int));
    changes = 0;
    nrebuilds = 0;
    if (owner == NULL) {
        fprintf(stderr, "ERROR: Memory allocation error\n");
        exit(-1);
    }
    for (int t = first_track(type); t <= (int)image_num_tracks(type); t++) {
        for (int s = 0; s < num_sectors(type, t); s++) {
            if (is_system_block(type, t, s)) {
                owner[linear_sector(type, t, s)] = -1;
            }
        }
    }
    if (fmt(type)->second_bam_track) {
        for (int s = 0; s < num_sectors(type, fmt(type)->second_bam_track); s++) {
            owner[linear_sector(type, fmt(type)->second_bam_track, s)] = -1;
        }
    }

    /* the directory chain: ends at a loop or a bad link */
    int dt = dirtrack(type);
    int ds = first_dir_sector(type);
    char *seen = calloc(nb, 1);
    while (dt != no_track(type)) {
        int b = linear_sector(type, dt, ds);
        seen[b] = 1;
        owner[b] = -1;
        unsigned char *d = image + b * BLOCKSIZE;
        if (link_is_end(type, d)) {
            break;
        }
        int nt, ns;
        link_get(type, d, &nt, &ns);
        int nbk = next_blk(d);
        if (nbk < 0 || seen[nbk]) {
            printf("  directory: %s at %d/%d, it ends at %s\n", nbk < 0 ? "bad link" : "loop",
                   d[TRACKLINKOFFSET], d[SECTORLINKOFFSET], ts_name(type, dt, ds));
            link_set_end(type, d, 0xff);
            changes++;
            break;
        }
        dt = nt;
        ds = ns;
    }
    free(seen);

    ts_block dl[256];
    int nd = dir_blocks(dl, 256);

    /* pass 1, old BAM: unclosed files are closed or deleted */
    char *close = calloc(nd * DIRENTRIESPERBLOCK, 1);
    int number = 0;
    for (int i = 0; i < nd; i++) {
        for (int k = 0; k < DIRENTRIESPERBLOCK; k++) {
            unsigned char *e = block(dl[i].track, dl[i].sector) + k * DIRENTRYSIZE;
            int ft = e[FILETYPEOFFSET];
            if (ft == 0) {
                continue;
            }
            number++;
            if (ft & 0x80) {
                continue;
            }
            bool clean = false;
            int et, es;
            pair(e + FILETRACKOFFSET, &et, &es);
            if (et != no_track(type)) {
                probe(et, es, true, &clean);
                if (clean && (ft & 7) == FILETYPEREL) {
                    clean = rel_check_index(type, image, e) == NULL;
                }
            }
            bool twin = false;
            for (int i2 = 0; i2 < nd && !twin; i2++) {
                for (int k2 = 0; k2 < DIRENTRIESPERBLOCK; k2++) {
                    unsigned char *e2 = block(dl[i2].track, dl[i2].sector) + k2 * DIRENTRYSIZE;
                    if (e2 != e && (e2[FILETYPEOFFSET] & 0x80)
                        && memcmp(e2 + FILENAMEOFFSET, e + FILENAMEOFFSET, FILENAMEMAXSIZE) == 0) {
                        twin = true;
                        break;
                    }
                }
            }
            if (clean && !twin) {
                close[i * DIRENTRIESPERBLOCK + k] = 1;
            } else {
                say(e, number, twin ? "unclosed, a closed file has the same name (interrupted @: replace): deleted"
                                    : "unclosed and incomplete: deleted");
                e[FILETYPEOFFSET] = 0;
            }
        }
    }

    /* pass 2: the chains, in directory order */
    number = 0;
    for (int i = 0; i < nd; i++) {
        for (int k = 0; k < DIRENTRIESPERBLOCK; k++) {
            unsigned char *e = block(dl[i].track, dl[i].sector) + k * DIRENTRYSIZE;
            int ft = e[FILETYPEOFFSET];
            if (ft == 0) {
                continue;
            }
            number++;
            int t, s;
            pair(e + FILETRACKOFFSET, &t, &s);
            if ((ft & 7) == FILETYPECBM && type == IMAGE_D81 && (ft & 0x80)) {
                int count = e[FILEBLOCKSLOOFFSET] | (e[FILEBLOCKSHIOFFSET] << 8);
                for (int c = 0; c < count; c++) {
                    int b = blk(t, s);
                    if (b < 0 || owner[b] != 0) {
                        break;
                    }
                    owner[b] = number;
                    if (++s == num_sectors(type, t)) {
                        s = 0;
                        t++;
                    }
                }
                continue;
            }
            if (t == no_track(type) || is_transwarp_file(image, (int)(e - image))) {
                continue;
            }
            int first = blk(t, s);
            bool closing = close[i * DIRENTRIESPERBLOCK + k];
            if (first >= 0 && owner[first] != 0) {
                if (closing) {
                    say(e, number, "unclosed and shares blocks with another file: deleted");
                    e[FILETYPEOFFSET] = 0;
                    set_blocks(e, 0);
                }
                continue;                      /* directory art */
            }
            if ((ft & 7) == FILETYPEREL && (ft & 0x80)) {
                repair_rel(e, number);
                continue;
            }
            if (first < 0) {
                say(e, number, "first block impossible: kept as DEL on the header");
                e[FILETYPEOFFSET] = 0x80 | FILETYPEDEL;
                ts_set(type, e + FILETRACKOFFSET, dirtrack(type), header_sector(type));
                set_blocks(e, 0);
                continue;
            }
            bool cut;
            int n = take(t, s, number, &cut);
            if (closing) {
                if (cut) {
                    untake(t, s, number);
                    say(e, number, "unclosed and shares blocks with another file: deleted");
                    e[FILETYPEOFFSET] = 0;
                    set_blocks(e, 0);
                } else {
                    char what[64];
                    snprintf(what, sizeof what, "unclosed but complete: closed with %d blocks", n);
                    e[FILETYPEOFFSET] |= 0x80;
                    set_blocks(e, n);
                    say(e, number, what);
                }
                continue;
            }
            if (cut) {
                char what[80];
                snprintf(what, sizeof what, "chain cut after %d blocks (bad link, loop or blocks of another file)", n);
                set_blocks(e, n);
                say(e, number, what);
            }
        }
    }
    free(close);

    for (int r = 0; r < nrebuilds; r++) {
        rel_rebuild_index(&rebuilds[r]);
        free(rebuilds[r].data);
    }
    if (repair_forensic) {
        forensic_lost();
    }
    free(owner);
    return changes;
}
