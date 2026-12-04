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

#include "cbmimg.h"

#define REL_SS_TRACK      0x15  /* directory entry: first index block */
#define REL_SS_SECTOR     0x16
#define REL_RECORD_LENGTH 0x17
#define SS_FIRST_DATA     16    /* side sector: first data block pointer */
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
rel_index_blocks(image_type type, const cbm_img_t *image, const unsigned char *entry, ts_block *blocks, int max)
{
    int t, s;
    ts_get(type, entry + REL_SS_TRACK, &t, &s);
    int n = 0;
    if (!valid_ts(type, t, s)) {
        return -1;
    }
    const unsigned char *b = cbm_block(image, linear_sector(type, t, s), false);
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
        b = cbm_block(image, linear_sector(type, t, s), false);
        link_get(type, b, &t, &s);
    }
    return n;
}

/* Does the index list exactly the data chain, with the record length of
   the directory entry? Returns NULL if so, else a short reason. */
const char *
rel_check_index(image_type type, const cbm_img_t *image, const unsigned char *entry)
{
    ts_block index[REL_MAX_INDEX_BLOCKS];
    int n = rel_index_blocks(type, image, entry, index, REL_MAX_INDEX_BLOCKS);
    if (n < 0) {
        return "broken side sector chain";
    }
    int first_ss = 0;
    if (n > 0 && cbm_block(image, linear_sector(type, index[0].track, index[0].sector), false)[2] == SSS_ID) {
        first_ss = 1;
    }
    if (n == first_ss) {
        return "no side sector";
    }
    int t, s;
    ts_get(type, entry + FILETRACKOFFSET, &t, &s);
    for (int i = first_ss; i < n; i++) {
        const unsigned char *ss = cbm_block(image, linear_sector(type, index[i].track, index[i].sector), false);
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
            const unsigned char *d = cbm_block(image, linear_sector(type, t, s), false);
            link_get(type, d, &t, &s);
        }
    }
    if (t != no_track(type)) {
        return "data blocks missing in the side sectors";
    }
    if (first_ss) {
        /* the super side sector lists the first side sector of every group */
        const unsigned char *sss = cbm_block(image, linear_sector(type, index[0].track, index[0].sector), false);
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
rel_write_index(image_type type, const cbm_img_t *image, unsigned char *entry, const ts_block *db, int data_blocks,
                const ts_block *ss, int nss, ts_block sss, int record_length)
{
    unsigned char fill = hddos(type) ? 0xff : 0;
    for (int j = 0; j < nss; j++) {
        unsigned char *b = cbm_block(image, linear_sector(type, ss[j].track, ss[j].sector), true);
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
        unsigned char *b = cbm_block(image, linear_sector(type, sss.track, sss.sector), true);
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
