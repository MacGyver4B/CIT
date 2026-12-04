/*
 * hddos.c: HD-DOS of the CBM 8061/8062 8" floppy (DOS 901488, "CBM DOS
 * V7.0") and the 8070 hard disk (DOS 3.0 X.03), after the DOS sources
 * (HDDSECT, HDALLOC, HDFREUSED, REBUILD-BAMS) and the VICE emulation that
 * was checked against the real ROMs.
 *
 * Sector numbers carry the surface in bits 6-7, the sector from 0 in bits
 * 0-5.  Links are stored as sector, track; a chain ends with sector $FF and
 * the last byte used; track 0 holds data.
 *
 *   0/1 volume label: [0,1] $FF $FF, [2] 1, [3..18] name, [19,20] id,
 *       [21] DOS volume id, [22,23] directory (S, T), [24,25] first BAM
 *       block (S, T), [26,27] bad sector list (S, T), [28] flags,
 *       [29] number of surfaces
 *   0/2 bad sector list: [2] $40, [3,4] next (S, T), from [6] bad sectors
 *   BAM blocks (from 0/3, chained): [2] 2.., [3,4] next (S, T, $FF $FF at
 *       the end), [5] zone, [6] first and [7] last cylinder, [8] bits per
 *       surface, [9] unused bits, [10] unused bytes, [11,12] LRC of bytes
 *       13-255, from [13] one bit per sector, cylinder by cylinder and
 *       surface by surface, bit 7 first, 1 = free; no free counts
 *
 * The layout of a new disk is that of VICE (the DOS's formatter is lost):
 * volume label, bad sector list, BAM blocks and the first directory block
 * one after the other on track 0, surface 0.
 *
 * SPDX-License-Identifier: MIT (same terms as cc1541, see LICENSE)
 */

#include "cbmimg.h"

#define VOL_NAME   3
#define VOL_ID     19
#define VOL_DIR    22
#define VOL_BAM    24
#define VOL_BSL    26
#define VOL_HEADS  29
#define BAM_NEXT   3
#define BAM_ZONE   5
#define BAM_CYL    6
#define BAM_LCYL   7
#define BAM_NSEC   8
#define BAM_NBY    10
#define BAM_LRC    11
#define BAM_BIT1   13

static bool
hard_disk(image_type type)
{
    return type == IMAGE_D68 || type == IMAGE_D68_1 || type == IMAGE_D68_2 || type == IMAGE_D68_3;
}

/* bytes of bitmap per cylinder and surface: 64 bits floppy, 32 hard disk */
static int
bam_bytes(image_type type)
{
    return hard_disk(type) ? 4 : 8;
}

static int
heads(image_type type)
{
    return fmt(type)->surfaces;
}

static int
per_surface(image_type type, int track)
{
    return num_sectors(type, track) / heads(type);
}

/* cylinders per BAM block, as REBUILD-BAMS fills it */
static int
tracks_per_bam(image_type type)
{
    int per = bam_bytes(type) * heads(type);
    return (240 + per - 1) / per;
}

int
hd_bam_blocks(image_type type)
{
    int tpb = tracks_per_bam(type);
    return (image_num_tracks(type) + 1 + tpb - 1) / tpb;
}

/* the BAM block for a track: follows the chain from the volume label */
static unsigned char *
bam_block(image_type type, const unsigned char *image, int track)
{
    const unsigned char *vol = image + linear_sector(type, 0, 1) * BLOCKSIZE;
    int want = track / tracks_per_bam(type);
    int s = vol[VOL_BAM];
    int t = vol[VOL_BAM + 1];
    for (int i = 0; ; i++) {
        int b = linear_sector(type, t, sector_index(type, t, s));
        if (b < 0) {
            /* broken chain: where a new disk has them */
            b = linear_sector(type, 0, 2 + 1 + want);
            return (unsigned char *)image + b * BLOCKSIZE;
        }
        const unsigned char *p = image + b * BLOCKSIZE;
        if (i == want || (track >= p[BAM_CYL] && track <= p[BAM_LCYL])) {
            return (unsigned char *)p;
        }
        if (p[BAM_NEXT] == 0xff || i > 64) {
            b = linear_sector(type, 0, 2 + 1 + want);
            return (unsigned char *)image + b * BLOCKSIZE;
        }
        s = p[BAM_NEXT];
        t = p[BAM_NEXT + 1];
    }
}

/* byte and mask of the BAM bit of a block (sector = index on the track) */
static unsigned char *
bam_bit(image_type type, const unsigned char *image, int track, int sector, unsigned char *mask, unsigned char **block)
{
    unsigned char *b = bam_block(type, image, track);
    int per = per_surface(type, track);
    int first = track - track % tracks_per_bam(type);
    int idx = ((track - first) * heads(type) + sector / per) * bam_bytes(type) * 8 + sector % per;
    if (BAM_BIT1 + idx / 8 > 255) {
        return NULL;
    }
    *mask = 0x80 >> (idx & 7);
    *block = b;
    return b + BAM_BIT1 + idx / 8;
}

/* LRC as $HDGLRC computes it: 8 bit adds of bytes 13-255; a carry bumps
   the high byte and is added again with the next byte */
static void
update_lrc(unsigned char *b)
{
    unsigned int a = 0, c = 0, h = 0;
    for (int i = BAM_BIT1; i < 256; i++) {
        unsigned int t = a + b[i] + c;
        a = t & 0xff;
        c = t >> 8;
        if (c) {
            h = (h + 1) & 0xff;
        }
    }
    b[BAM_LRC] = a;
    b[BAM_LRC + 1] = h;
}

bool
hd_is_free(image_type type, const unsigned char *image, int track, int sector)
{
    unsigned char mask;
    unsigned char *block;
    const unsigned char *p = bam_bit(type, image, track, sector, &mask, &block);
    return p != NULL && (*p & mask) != 0;
}

void
hd_set(image_type type, unsigned char *image, int track, int sector, bool free)
{
    unsigned char mask;
    unsigned char *block;
    unsigned char *p = bam_bit(type, image, track, sector, &mask, &block);
    if (p == NULL) {
        return;
    }
    if (free) {
        *p |= mask;
    } else {
        *p &= ~mask;
    }
    update_lrc(block);
}

int
hd_track_free(image_type type, const unsigned char *image, int track)
{
    int n = 0;
    for (int s = 0; s < num_sectors(type, track); s++) {
        n += hd_is_free(type, image, track, s) ? 1 : 0;
    }
    return n;
}

/* number of BAM blocks whose LRC does not match their bits */
int
hd_bad_lrc(image_type type, const unsigned char *image)
{
    int tpb = tracks_per_bam(type);
    int bad = 0;
    for (int i = 0; i < hd_bam_blocks(type); i++) {
        unsigned char b[BLOCKSIZE];
        memcpy(b, bam_block(type, image, i * tpb), BLOCKSIZE);
        unsigned char lo = b[BAM_LRC], hi = b[BAM_LRC + 1];
        update_lrc(b);
        bad += (b[BAM_LRC] != lo || b[BAM_LRC + 1] != hi);
    }
    return bad;
}

/* LRC of every BAM block anew (after the bits were changed directly) */
void
hd_fix_lrc(image_type type, unsigned char *image)
{
    int tpb = tracks_per_bam(type);
    for (int i = 0; i < hd_bam_blocks(type); i++) {
        update_lrc(bam_block(type, image, i * tpb));
    }
}

/* volume label, bad sector list and BAM blocks (a new disk's layout) */
bool
hd_is_system_block(image_type type, int track, int sector)
{
    return track == 0 && sector >= 1 && sector <= 2 + hd_bam_blocks(type);
}

/* volume label, empty bad sector list and BAM, the first directory block
   (name and id are set by update_directory) */
void
hd_format(image_type type, unsigned char *image)
{
    int nb = hd_bam_blocks(type);
    int tpb = tracks_per_bam(type);
    int bytes = bam_bytes(type);
    unsigned char *vol = image + linear_sector(type, 0, 1) * BLOCKSIZE;
    vol[0] = 0xff;
    vol[1] = 0xff;
    vol[2] = 1;
    memset(vol + VOL_NAME, 0xa0, FILENAMEMAXSIZE);
    vol[VOL_DIR] = first_dir_sector(type);
    vol[VOL_DIR + 1] = 0;
    vol[VOL_BAM] = 3;
    vol[VOL_BAM + 1] = 0;
    vol[VOL_BSL] = 2;
    vol[VOL_BSL + 1] = 0;
    vol[VOL_HEADS] = heads(type);

    unsigned char *bsl = image + linear_sector(type, 0, 2) * BLOCKSIZE;
    memset(bsl, 0xff, BLOCKSIZE);
    bsl[2] = 0x40;
    bsl[5] = 0;

    for (int i = 0; i < nb; i++) {
        unsigned char *b = image + linear_sector(type, 0, 3 + i) * BLOCKSIZE;
        memset(b, 0, BLOCKSIZE);
        b[0] = 0xff;
        b[1] = 0xff;
        b[2] = 2 + i;
        if (i + 1 < nb) {
            b[BAM_NEXT] = 3 + i + 1;
            b[BAM_NEXT + 1] = 0;
        } else {
            b[BAM_NEXT] = 0xff;
            b[BAM_NEXT + 1] = 0xff;
        }
        b[BAM_ZONE] = i;
        int last = (i + 1) * tpb - 1;
        if (last > (int)image_num_tracks(type)) {
            last = image_num_tracks(type);
        }
        b[BAM_CYL] = i * tpb;
        b[BAM_LCYL] = last;
        b[BAM_NSEC] = bytes * 8;
        b[BAM_NBY] = 256 - BAM_BIT1 - (last - i * tpb + 1) * bytes * heads(type);
        for (int t = i * tpb; t <= last; t++) {
            for (int s = 0; s < num_sectors(type, t); s++) {
                unsigned char mask;
                unsigned char *block;
                unsigned char *p = bam_bit(type, image, t, s, &mask, &block);
                *p |= mask;
            }
        }
        update_lrc(b);
    }
    hd_set(type, image, 0, 1, false);
    hd_set(type, image, 0, 2, false);
    for (int i = 0; i < nb; i++) {
        hd_set(type, image, 0, 3 + i, false);
    }
    unsigned char *dir = image + linear_sector(type, 0, first_dir_sector(type)) * BLOCKSIZE;
    link_set_end(type, dir, 0xff);
    hd_set(type, image, 0, first_dir_sector(type), false);
}

/*
 * Allocation ($HDALLOC), without marking the block:
 *   primary (first block of a file, a directory block): from 0/1 on
 *     surface 0 of track 0 (one sector ahead of 0/0), then the first free
 *     block of the disk in BAM order (cylinder, surface, sector)
 *   next block: ten sectors ahead on the same track and surface (from
 *     the start again past the end), then the rest of that surface, then
 *     the zones (BAM blocks) 1.. by first fit, then zone 0
 */
static int
first_free_from(image_type type, const unsigned char *image, int from_track, int to_track, int *track)
{
    for (int t = from_track; t <= to_track; t++) {
        for (int s = 0; s < num_sectors(type, t); s++) {
            if (hd_is_free(type, image, t, s)) {
                *track = t;
                return s;
            }
        }
    }
    return -1;
}

/* on one surface from sector x (wrapping), -1 = full */
static int
surface_from(image_type type, const unsigned char *image, int track, int head, int x)
{
    int per = per_surface(type, track);
    if (x >= per) {
        x -= per;
    }
    for (int s = x; s < per; s++) {
        if (hd_is_free(type, image, track, head * per + s)) {
            return head * per + s;
        }
    }
    for (int s = 0; s < per; s++) {
        if (hd_is_free(type, image, track, head * per + s)) {
            return head * per + s;
        }
    }
    return -1;
}

bool
hd_first_block(image_type type, const unsigned char *image, int *track, int *sector)
{
    int s = surface_from(type, image, 0, 0, 1);
    if (s >= 0) {
        *track = 0;
        *sector = s;
        return true;
    }
    s = first_free_from(type, image, 0, image_num_tracks(type), track);
    *sector = s;
    return s >= 0;
}

bool
hd_next_block(image_type type, const unsigned char *image, int *track, int *sector)
{
    int t = *track;
    if (t >= 0 && t <= (int)image_num_tracks(type)) {
        int per = per_surface(type, t);
        int s = surface_from(type, image, t, *sector / per, *sector % per + 10);
        if (s >= 0) {
            *sector = s;
            return true;
        }
    }
    int tpb = tracks_per_bam(type);
    int s = first_free_from(type, image, tpb, image_num_tracks(type), track);
    if (s < 0) {
        s = first_free_from(type, image, 0, tpb - 1, track);
    }
    *sector = s;
    return s >= 0;
}

/* the next free block after sector on the same track and surface, -1 if
   that surface is full (for the planned layout) */
int
hd_next_on_track(image_type type, const unsigned char *image, int track, int sector)
{
    int per = per_surface(type, track);
    int s = surface_from(type, image, track, sector / per, sector % per + 10);
    if (s >= 0) {
        return s;
    }
    for (int h = 0; h < heads(type); h++) {
        s = surface_from(type, image, track, h, 0);
        if (s >= 0) {
            return s;
        }
    }
    return -1;
}
