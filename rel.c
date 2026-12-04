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
