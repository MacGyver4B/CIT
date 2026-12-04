/*
 * rel.c - REL files as one unit of data and index
 *
 * A REL file has two chains: the data blocks, linked like any other file,
 * and its index. The index is a chain of side sectors, each listing up to
 * 120 data blocks in order; the 8250 and the 1581 put a super side sector
 * in front that lists the first side sector of every group of 6. The
 * directory entry points to the first block of the index ($15/$16) and
 * holds the record length ($17).
 *
 *   super side sector  [0,1] first side sector, [2] $FE,
 *                      [3..] first side sector of group 0, 1, ...
 *   side sector        [0,1] next side sector (last: 0, last used byte),
 *                      [2] number in its group (0-5), [3] record length,
 *                      [4..15] the 6 side sectors of its group,
 *                      [16..255] the data blocks, 120 at most
 *
 * The index only holds block addresses, so it is valid for exactly one
 * layout of the data: it is never copied or unpacked, but built anew
 * whenever the data are written.
 *
 * SPDX-License-Identifier: MIT (same terms as cc1541, see LICENSE)
 */

#include "cit.h"

#define REL_SS_TRACK      0x15  /* directory entry: first index block */
#define REL_SS_SECTOR     0x16
#define REL_RECORD_LENGTH 0x17
#define SS_FIRST_DATA     16    /* side sector: first data block pointer */
#define SS_PER_GROUP      6
#define SS_DATA_BLOCKS    120
#define SSS_ID            0xfe

bool
rel_has_super_side_sector(image_type type)
{
    return type == IMAGE_D82 || type == IMAGE_D81 || dos30(type);
}

static bool
valid_ts(image_type type, int t, int s)
{
    return block_valid(type, t, s);
}

/*
 * The index on HD-DOS (DOS_8060_REC: OPNWCH, NEWSS, ADDREL; the DOS clears
 * the buffers to $FF): the block pointers of a side sector (group table
 * and data blocks) are track, sector with $FF $FF for none; the super side
 * sector links to the first side sector as sector, track and lists the
 * groups from byte 3 as sector, track with $FF for none.  The other DOSes
 * use track, sector everywhere and 0 for none.
 */

/* a block pointer of a side sector; false if empty */
bool
rel_pair_get(image_type type, const unsigned char *p, int *track, int *sector)
{
    if (hddos(type) ? (p[0] == 0xff && p[1] == 0xff) : p[0] == 0) {
        return false;
    }
    *track = p[0];
    *sector = sector_index(type, *track, p[1]);
    return true;
}

/* a group of the super side sector */
static void
sss_pair_get(image_type type, const unsigned char *p, int *track, int *sector)
{
    if (hddos(type)) {
        *track = (p[0] == 0xff) ? no_track(type) : p[1];
        *sector = sector_index(type, p[1], p[0]);
        return;
    }
    ts_get(type, p, track, sector);
}

static void
sss_pair_set(image_type type, unsigned char *p, int track, int sector)
{
    if (hddos(type)) {
        p[0] = sector_code(type, track, sector);
        p[1] = track;
        return;
    }
    ts_set(type, p, track, sector);
}

/* index blocks of the REL file whose directory entry is at entry (offset 0
   = the 2 link bytes of the directory block for the first entry, like
   everywhere in cit): super side sector first, then the side sectors in
   chain order. Returns their number, -1 if the index is broken. */
int
rel_index_blocks(image_type type, const unsigned char *image, const unsigned char *entry, ts_block *blocks, int max)
{
    int t, s;
    ts_get(type, entry + REL_SS_TRACK, &t, &s);
    int n = 0;
    if (!valid_ts(type, t, s)) {
        return -1;
    }
    const unsigned char *b = image + linear_sector(type, t, s) * BLOCKSIZE;
    if (b[2] == SSS_ID) {
        blocks[n].track = t;
        blocks[n].sector = s;
        n++;
        link_get(type, b, &t, &s);
    }
    while (t != no_track(type)) {
        if (!valid_ts(type, t, s) || n >= max) {
            return -1;
        }
        for (int i = 0; i < n; i++) {
            if (blocks[i].track == t && blocks[i].sector == s) {
                return -1; /* loop */
            }
        }
        blocks[n].track = t;
        blocks[n].sector = s;
        n++;
        b = image + linear_sector(type, t, s) * BLOCKSIZE;
        link_get(type, b, &t, &s);
    }
    return n;
}

/* Does the index list exactly the data chain, with the record length of
   the directory entry? Returns NULL if so, else a short reason. */
const char *
rel_check_index(image_type type, const unsigned char *image, const unsigned char *entry)
{
    ts_block index[REL_MAX_INDEX_BLOCKS];
    int n = rel_index_blocks(type, image, entry, index, REL_MAX_INDEX_BLOCKS);
    if (n < 0) {
        return "broken side sector chain";
    }
    int first_ss = 0;
    if (n > 0 && image[linear_sector(type, index[0].track, index[0].sector) * BLOCKSIZE + 2] == SSS_ID) {
        first_ss = 1;
    }
    if (n == first_ss) {
        return "no side sector";
    }
    int t, s;
    ts_get(type, entry + FILETRACKOFFSET, &t, &s);
    for (int i = first_ss; i < n; i++) {
        const unsigned char *ss = image + linear_sector(type, index[i].track, index[i].sector) * BLOCKSIZE;
        if (ss[3] != entry[REL_RECORD_LENGTH]) {
            return "record length in side sector differs";
        }
        if (ss[2] != (i - first_ss) % SS_PER_GROUP) {
            return "side sector number wrong";
        }
        int last = link_is_end(type, ss) ? link_last(type, ss) : 255;
        for (int p = SS_FIRST_DATA; p + 1 <= last; p += 2) {
            int lt = no_track(type), ls = 0;
            rel_pair_get(type, ss + p, &lt, &ls);
            if (lt != t || ls != s) {
                return "side sector does not match the data blocks";
            }
            if (!valid_ts(type, t, s)) {
                return "broken data chain";
            }
            const unsigned char *d = image + linear_sector(type, t, s) * BLOCKSIZE;
            link_get(type, d, &t, &s);
        }
    }
    if (t != no_track(type)) {
        return "data blocks missing in the side sectors";
    }
    if (first_ss) {
        /* the super side sector lists the first side sector of every group */
        const unsigned char *sss = image + linear_sector(type, index[0].track, index[0].sector) * BLOCKSIZE;
        int lt, ls;
        if (!link_get(type, sss, &lt, &ls) || lt != index[1].track || ls != index[1].sector) {
            return "super side sector does not link to the first side sector";
        }
        for (int g = 0; first_ss + g * SS_PER_GROUP < n; g++) {
            const ts_block *ss = &index[first_ss + g * SS_PER_GROUP];
            sss_pair_get(type, sss + 3 + 2 * g, &lt, &ls);
            if (lt != ss->track || ls != ss->sector) {
                return "super side sector does not match the side sector groups";
            }
        }
    }
    return NULL;
}

/* side sectors and super side sector for the data blocks db, and the
   directory entry (first data block, index, record length) */
void
rel_write_index(image_type type, unsigned char *image, unsigned char *entry, const ts_block *db, int data_blocks,
                const ts_block *ss, int nss, ts_block sss, int record_length)
{
    unsigned char fill = hddos(type) ? 0xff : 0;
    for (int j = 0; j < nss; j++) {
        unsigned char *b = image + linear_sector(type, ss[j].track, ss[j].sector) * BLOCKSIZE;
        memset(b, 0, BLOCKSIZE);
        memset(b + 4, fill, BLOCKSIZE - 4);
        int first = j * SS_DATA_BLOCKS;
        int count = data_blocks - first;
        if (count > SS_DATA_BLOCKS) {
            count = SS_DATA_BLOCKS;
        }
        if (j + 1 < nss) {
            link_set(type, b, ss[j + 1].track, ss[j + 1].sector);
        } else {
            link_set_end(type, b, SS_FIRST_DATA + 2 * count - 1);
        }
        b[2] = j % SS_PER_GROUP;
        b[3] = record_length;
        int group = j / SS_PER_GROUP;
        for (int g = 0; g < SS_PER_GROUP && group * SS_PER_GROUP + g < nss; g++) {
            ts_set(type, b + 4 + 2 * g, ss[group * SS_PER_GROUP + g].track, ss[group * SS_PER_GROUP + g].sector);
        }
        for (int k = 0; k < count; k++) {
            ts_set(type, b + SS_FIRST_DATA + 2 * k, db[first + k].track, db[first + k].sector);
        }
    }
    if (rel_has_super_side_sector(type)) {
        unsigned char *b = image + linear_sector(type, sss.track, sss.sector) * BLOCKSIZE;
        memset(b, fill, BLOCKSIZE);
        link_set(type, b, ss[0].track, ss[0].sector);
        b[2] = SSS_ID;
        for (int g = 0; g * SS_PER_GROUP < nss; g++) {
            sss_pair_set(type, b + 3 + 2 * g, ss[g * SS_PER_GROUP].track, ss[g * SS_PER_GROUP].sector);
        }
        ts_set(type, entry + REL_SS_TRACK, sss.track, sss.sector);
    } else {
        ts_set(type, entry + REL_SS_TRACK, ss[0].track, ss[0].sector);
    }
    ts_set(type, entry + FILETRACKOFFSET, db[0].track, db[0].sector);
    entry[REL_RECORD_LENGTH] = record_length;
}

/* number of index blocks (side sectors and super side sector) for n data blocks */
int
rel_index_count(image_type type, int data_blocks)
{
    int ss = (data_blocks + SS_DATA_BLOCKS - 1) / SS_DATA_BLOCKS;
    if (ss == 0) {
        ss = 1;
    }
    return ss + (rel_has_super_side_sector(type) ? 1 : 0);
}

/*
 * Order of the blocks of a REL file as the drive writes it when the file is
 * expanded in one go (position to the last record and write), read from
 * images written by the 8050 and 8250 DOS in VICE:
 *   data 1 as the first block of any file; side sector 0 and then the super
 *   side sector as the next blocks after data 1; every further data block
 *   the next block after the previous one; side sector j (j >= 1) after data
 *   120 * j + 2 is taken, as the next block after data 120 * j + 1.
 * The blocks are marked as used in the BAM. Returns false if the disk is full.
 */
static bool
rel_allocate_dos(image_type type, unsigned char *image, int data_blocks, ts_block *data, ts_block *ss, ts_block *sss)
{
    int inc = fmt(type)->file_interleave;
    int t;
    int s;
    if (!dos_first_block(type, image, &t, &s)) {
        return false;
    }
    data[0].track = t;
    data[0].sector = s;
    mark_sector(type, image, t, s, 0);

    int nss = rel_index_count(type, data_blocks) - (rel_has_super_side_sector(type) ? 1 : 0);
    int ss_done = 0;
    int nt = t;
    int ns = s;
    if (!dos_next_block(type, image, &nt, &ns, inc)) {
        return false;
    }
    ss[ss_done].track = nt;
    ss[ss_done].sector = ns;
    ss_done++;
    mark_sector(type, image, nt, ns, 0);
    if (rel_has_super_side_sector(type)) {
        nt = t;
        ns = s;
        if (!dos_next_block(type, image, &nt, &ns, inc)) {
            return false;
        }
        sss->track = nt;
        sss->sector = ns;
        mark_sector(type, image, nt, ns, 0);
    }
    for (int k = 1; k < data_blocks; k++) {
        nt = data[k - 1].track;
        ns = data[k - 1].sector;
        if (!dos_next_block(type, image, &nt, &ns, inc)) {
            return false;
        }
        data[k].track = nt;
        data[k].sector = ns;
        mark_sector(type, image, nt, ns, 0);
        /* side sector j once data 120 * j + 2 is taken (k is 0-based) */
        if (k >= 2 && (k - 1) % SS_DATA_BLOCKS == 0 && ss_done < nss) {
            nt = data[k - 1].track;
            ns = data[k - 1].sector;
            if (!dos_next_block(type, image, &nt, &ns, inc)) {
                return false;
            }
            ss[ss_done].track = nt;
            ss[ss_done].sector = ns;
            ss_done++;
            mark_sector(type, image, nt, ns, 0);
        }
    }
    /* a file that ends with data 120 * j + 1 still needs side sector j */
    while (ss_done < nss) {
        nt = data[data_blocks - 1].track;
        ns = data[data_blocks - 1].sector;
        if (!dos_next_block(type, image, &nt, &ns, inc)) {
            return false;
        }
        ss[ss_done].track = nt;
        ss[ss_done].sector = ns;
        ss_done++;
        mark_sector(type, image, nt, ns, 0);
    }
    return true;
}

/* auto: the planned blocks are one stream:
   [super side sector] side sector 0, data 1-120, side sector 1, data 121-240 ... */
static void
rel_split_plan(image_type type, const ts_block *plan, int data_blocks, ts_block *data, ts_block *ss, ts_block *sss)
{
    int p = 0;
    if (rel_has_super_side_sector(type)) {
        *sss = plan[p++];
    }
    int d = 0;
    int j = 0;
    while (d < data_blocks || j == 0) {
        ss[j++] = plan[p++];
        for (int k = 0; k < SS_DATA_BLOCKS && d < data_blocks; k++) {
            data[d++] = plan[p++];
        }
    }
}

/*
 * Writes a REL file: data blocks and a new index. plan: blocks planned by
 * auto (data and index blocks, see rel_split_plan), NULL for the DOS order.
 * Fills in the directory entry at entry. Returns the number of blocks.
 */
int
rel_write(image_type type, unsigned char *image, unsigned char *entry, const unsigned char *data, int size,
          int record_length, const ts_block *plan_in)
{
    int data_blocks = (size + BLOCKSIZE - BLOCKOVERHEAD - 1) / (BLOCKSIZE - BLOCKOVERHEAD);
    if (data_blocks == 0) {
        data_blocks = 1;
    }
    int nss = rel_index_count(type, data_blocks) - (rel_has_super_side_sector(type) ? 1 : 0);
    if (nss > (hddos(type) ? 91 : 126) * SS_PER_GROUP || (!rel_has_super_side_sector(type) && nss > SS_PER_GROUP)) {
        fprintf(stderr, "ERROR: REL file too large for this format (%d blocks)\n", data_blocks);
        exit(-1);
    }
    ts_block *db = malloc(sizeof(ts_block) * data_blocks);
    ts_block *ss = malloc(sizeof(ts_block) * nss);
    ts_block sss = { 0, 0 };
    if (db == NULL || ss == NULL) {
        fprintf(stderr, "ERROR: Memory allocation error\n");
        exit(-1);
    }
    /* HD-DOS keeps REL blocks track + 1 in a byte: on an 8070 disk the
       last cylinder (255) cannot hold them */
    int top = image_num_tracks(type);
    bool keep_top = hddos(type) && top == 255;
    const ts_block *plan = plan_in;
    if (plan != NULL && keep_top) {
        for (int i = 0; i < data_blocks + rel_index_count(type, data_blocks); i++) {
            if (plan[i].track == top) {
                plan = NULL;
                break;
            }
        }
    }
    unsigned char held[MAXSECTORS];
    int nheld = 0;
    if (plan == NULL && keep_top) {
        for (int s = 0; s < num_sectors(type, top); s++) {
            if (is_sector_free(type, image, top, s, 0, 0)) {
                mark_sector(type, image, top, s, 0);
                held[nheld++] = s;
            }
        }
    }
    if (plan != NULL) {
        rel_split_plan(type, plan, data_blocks, db, ss, &sss);
        for (int i = 0; i < data_blocks; i++) {
            mark_sector(type, image, db[i].track, db[i].sector, 0);
        }
        for (int i = 0; i < nss; i++) {
            mark_sector(type, image, ss[i].track, ss[i].sector, 0);
        }
        if (rel_has_super_side_sector(type)) {
            mark_sector(type, image, sss.track, sss.sector, 0);
        }
    } else if (!rel_allocate_dos(type, image, data_blocks, db, ss, &sss)) {
        fprintf(stderr, "ERROR: Disk full, REL file (%d blocks)\n", data_blocks + rel_index_count(type, data_blocks));
        exit(-1);
    }
    for (int i = 0; i < nheld; i++) {
        mark_sector(type, image, top, held[i], 1);
    }

    /* data blocks */
    for (int i = 0; i < data_blocks; i++) {
        unsigned char *b = image + linear_sector(type, db[i].track, db[i].sector) * BLOCKSIZE;
        int n = size - i * (BLOCKSIZE - BLOCKOVERHEAD);
        if (n > BLOCKSIZE - BLOCKOVERHEAD) {
            n = BLOCKSIZE - BLOCKOVERHEAD;
        }
        if (n < 0) {
            n = 0;
        }
        memset(b, 0, BLOCKSIZE);
        memcpy(b + 2, data + i * (BLOCKSIZE - BLOCKOVERHEAD), n);
        if (i + 1 < data_blocks) {
            link_set(type, b, db[i + 1].track, db[i + 1].sector);
        } else {
            link_set_end(type, b, n + 1);
            /* the drive starts the next (empty) record behind the last one
               with $FF, seen with every DOS from 1541 to 8250 */
            if (n + 2 < BLOCKSIZE) {
                b[n + 2] = 0xff;
            }
        }
    }

    rel_write_index(type, image, entry, db, data_blocks, ss, nss, sss, record_length);
    int blocks = data_blocks + rel_index_count(type, data_blocks);
    free(db);
    free(ss);
    return blocks;
}
