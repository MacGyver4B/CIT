/*
 * dos30.c: DOS 3.0 of the D9060/D9090 hard disks and the 8280 8" floppy
 *
 * Track 0 is part of the disk: its first block points to directory, header
 * and BAM and holds the disk id, the second one is the list of bad sectors.
 * A sector number carries the surface (head or side) in its upper bits:
 * head * 32 + sector on the hard disks, side * 32 + sector (1-26) on the
 * 8280.  The BAM is a chain of blocks, each for a range of tracks, with a
 * count and 32 bits per track and surface; bit n stands for sector n of
 * the surface (on the 8280 bit 0 and bits 27-31 never exist).
 *
 *   pointer block (0/0 hard disk, 0/1 8280):
 *     [0,1] link to the bad sector list, [2,3] 0 $FF, [4,5] directory,
 *     [6,7] header, [8,9] first BAM block, [10,11] id
 *   BAM block: [0,1] next, [2,3] previous ($FF $FF at the ends), [4] first
 *     track, [5] last track + 1, entries from bam_offset (16 / 6)
 *
 * Checked against VICE (D9060/D9090: also the N command of the real DOS;
 * 8280: the drive's DOS in the true drive emulation).
 *
 * SPDX-License-Identifier: MIT (same terms as cc1541, see LICENSE)
 */

#include "cbmimg.h"

/* sectors of one surface on a track and the first sector number */
static int
per_surface(image_type type, int track)
{
    return num_sectors(type, track) / fmt(type)->surfaces;
}

int
dos30_bam_blocks(image_type type)
{
    int tracks = image_num_tracks(type) + 1;
    return (tracks + fmt(type)->bam_tracks - 1) / fmt(type)->bam_tracks;
}

/* BAM block i: on the second track of its range, the first block of the
   track (the first track when that is the last one) */
void
dos30_bam_block(image_type type, int i, int *track, int *sector, int *low, int *high)
{
    int tpb = fmt(type)->bam_tracks;
    *low = i * tpb;
    *high = *low + tpb;
    if (*high > (int)image_num_tracks(type) + 1) {
        *high = image_num_tracks(type) + 1;
    }
    *track = *low + 1;
    if (*track > (int)image_num_tracks(type)) {
        *track = *low;
    }
    *sector = 0;
}

void
dos30_bam_entry(image_type type, int track, int sector, int *count, int *bitmap, int *bit)
{
    int t, s, low, high;
    dos30_bam_block(type, track / fmt(type)->bam_tracks, &t, &s, &low, &high);
    int bam = linear_sector(type, t, s) * BLOCKSIZE;
    int per = per_surface(type, track);
    *count = bam + fmt(type)->bam_offset + ((track - low) * fmt(type)->surfaces + sector / per) * 5;
    *bitmap = *count + 1;
    *bit = sector % per + fmt(type)->sector_base;
}

int
dos30_track_free(image_type type, const cbm_img_t *image, int track)
{
    int n = 0;
    int per = per_surface(type, track);
    for (int h = 0; h < fmt(type)->surfaces; h++) {
        int count, bitmap, bit;
        dos30_bam_entry(type, track, h * per, &count, &bitmap, &bit);
        n += *cbm_byte(image, count, false);
    }
    return n;
}

/* pointer block, bad sector list and BAM blocks */
bool
dos30_is_system_block(image_type type, int track, int sector)
{
    if (track == 0 && sector <= 1) {
        return true;
    }
    for (int i = 0; i < dos30_bam_blocks(type); i++) {
        int t, s, low, high;
        dos30_bam_block(type, i, &t, &s, &low, &high);
        if (track == t && sector == s) {
            return true;
        }
    }
    return false;
}

/* pointer block, empty bad sector list, header link and BAM chain; the
   BAM entries are filled by the caller */
void
dos30_format(image_type type, const cbm_img_t *image)
{
    unsigned char *z = cbm_block(image, linear_sector(type, 0, 0), true);
    unsigned char *dir = cbm_block(image, linear_sector(type, dirtrack(type), header_sector(type)), true);
    int bt, bs, low, high;
    dos30_bam_block(type, 0, &bt, &bs, &low, &high);
    link_set(type, z, 0, 1);
    z[2] = 0;
    z[3] = 0xff;
    ts_set(type, z + 4, dirtrack(type), first_dir_sector(type));
    ts_set(type, z + 6, dirtrack(type), header_sector(type));
    ts_set(type, z + 8, bt, bs);
    memset(cbm_block(image, linear_sector(type, 0, 1), true), 0xff, BLOCKSIZE);
    link_set(type, dir, dirtrack(type), first_dir_sector(type));
    dir[0x16] = FILENAMEEMPTYCHAR;
    dir[0x17] = FILENAMEEMPTYCHAR;
    for (int i = 0x1d; i <= 0x20; i++) {
        dir[i] = FILENAMEEMPTYCHAR;
    }
    int n = dos30_bam_blocks(type);
    for (int i = 0; i < n; i++) {
        int t, sec;
        dos30_bam_block(type, i, &t, &sec, &low, &high);
        unsigned char *bam = cbm_block(image, linear_sector(type, t, sec), true);
        int l2, h2;
        if (i + 1 < n) {
            int nt, ns;
            dos30_bam_block(type, i + 1, &nt, &ns, &l2, &h2);
            ts_set(type, bam, nt, ns);
        } else {
            bam[0] = bam[1] = 0xff;
        }
        if (i > 0) {
            int pt, ps;
            dos30_bam_block(type, i - 1, &pt, &ps, &l2, &h2);
            ts_set(type, bam + 2, pt, ps);
        } else {
            bam[2] = bam[3] = 0xff;
        }
        bam[4] = low;
        bam[5] = high;
    }
}

/* the disk id is kept in the pointer block as well */
void
dos30_set_id(image_type type, const cbm_img_t *image, const unsigned char *id)
{
    unsigned char *z = cbm_block(image, linear_sector(type, 0, 0), true);
    z[10] = id[0];
    z[11] = id[1];
}

/*
 * Allocation (tstfnd of DOS 3.0; the 8280 the same with sectors 1-26):
 *   NXTDS: if the current surface of the track has free blocks, FNDNXT on
 *          it; else the next surfaces of the same track (in a circle); when
 *          all are full, one track further away from the directory track
 *          (the sector is kept; up from the directory track itself), at the
 *          edge the other side next to the directory track with the first
 *          sector. After 3 passes the D9060/D9090 take the directory track
 *          as last resort, the 8280 reports 72 DISK FULL.
 *   FNDNXT: sector + increment; from (first sector + sectors) on, that many
 *          and (unless that gives 0) 1 more are subtracted; the next free
 *          sector of the surface from there, else from the first one.
 *   INTTS: the first block of every file alternately on directory track
 *          + 1 and - 1 (INTFLG is flipped on each call), first sector of
 *          surface 0, then NXTDS.
 * Sectors here are DOS numbers within a surface (base .. base + per - 1).
 */
static bool
is_free(image_type type, const cbm_img_t *image, int track, int head, int s)
{
    return is_sector_free(type, image, track, head * per_surface(type, track) + s - fmt(type)->sector_base, 0, 0);
}

static int
head_free(image_type type, const cbm_img_t *image, int track, int head)
{
    int n = 0;
    int base = fmt(type)->sector_base;
    for (int s = base; s < base + per_surface(type, track); s++) {
        n += is_free(type, image, track, head, s) ? 1 : 0;
    }
    return n;
}

/* GETSEC on one surface: first free sector from start, else from the first
   one; returns the index on the track, -1 = none */
static int
getsec(image_type type, const cbm_img_t *image, int track, int head, int start)
{
    int base = fmt(type)->sector_base;
    int end = base + per_surface(type, track);
    for (int s = (start < base ? base : start); s < end; s++) {
        if (is_free(type, image, track, head, s)) {
            return head * per_surface(type, track) + s - base;
        }
    }
    for (int s = base; s < end; s++) {
        if (is_free(type, image, track, head, s)) {
            return head * per_surface(type, track) + s - base;
        }
    }
    return -1;
}

static int
fndnxt(image_type type, const cbm_img_t *image, int track, int head, int s, int increment)
{
    int limit = fmt(type)->sector_base + per_surface(type, track);
    s += increment;
    if (s >= limit) {
        s -= limit;
        if (s != 0) {
            s--;
        }
    }
    return getsec(type, image, track, head, s);
}

static bool
nxtds(image_type type, const cbm_img_t *image, int *track, int *sector, int increment)
{
    int dt = dirtrack(type);
    int maxtrk = image_num_tracks(type) + 1;
    int heads = fmt(type)->surfaces;
    int base = fmt(type)->sector_base;
    int t = *track;
    int per = per_surface(type, t);
    int head = *sector / per;
    int sec = *sector % per + base;
    int tmphed = head;
    int passes = 3;
    for (;;) {
        if (head_free(type, image, t, head) > 0) {
            *track = t;
            *sector = fndnxt(type, image, t, head, sec, increment);
            return *sector >= 0;
        }
        head = (head + 1) % heads;
        if (head != tmphed) {
            continue;
        }
        if (t >= dt) {
            if (++t == maxtrk) {
                t = dt - 1;
                sec = base;
                if (--passes == 0) {
                    break;
                }
            }
        } else {
            if (--t == 0) {
                t = dt + 1;
                sec = base;
                if (--passes == 0) {
                    break;
                }
            }
        }
    }
    if (!fmt(type)->dir_last_resort) {
        return false;
    }
    /* NXTERR: the directory track */
    for (head = 0; head < heads; head++) {
        if (head_free(type, image, dt, head) > 0) {
            *track = dt;
            *sector = fndnxt(type, image, dt, head, sec, increment);
            return *sector >= 0;
        }
    }
    return false;
}

static int intflg = 0;

bool
dos30_first_block(image_type type, const cbm_img_t *image, int *track, int *sector)
{
    intflg ^= 0xff;
    *track = dirtrack(type) + (intflg ? 1 : -1);
    *sector = 0;
    return nxtds(type, image, track, sector, fmt(type)->file_interleave);
}

bool
dos30_next_block(image_type type, const cbm_img_t *image, int *track, int *sector, int increment)
{
    return nxtds(type, image, track, sector, increment);
}

/* the next free sector after sector on the same track (surfaces in a
   circle), -1 if the track is full */
int
dos30_next_on_track(image_type type, const cbm_img_t *image, int track, int sector, int increment)
{
    int per = per_surface(type, track);
    int head = sector / per;
    for (int i = 0; i < fmt(type)->surfaces; i++) {
        int h = (head + i) % fmt(type)->surfaces;
        if (head_free(type, image, track, h) > 0) {
            return fndnxt(type, image, track, h, sector % per + fmt(type)->sector_base, increment);
        }
    }
    return -1;
}
