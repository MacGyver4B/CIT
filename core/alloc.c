/*******************************************************************************
* Copyright (c) 2008-2024 JackAsser, Krill, Claus, Björn Esser
*
* Permission is hereby granted, free of charge, to any person obtaining a copy
* of this software and associated documentation files (the "Software"), to deal
* in the Software without restriction, including without limitation the rights
* to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
* copies of the Software, and to permit persons to whom the Software is
* furnished to do so, subject to the following conditions:
*
* The above copyright notice and this permission notice shall be included in
* all copies or substantial portions of the Software.
*
* THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
* IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
* FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
* AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
* LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
* OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
* SOFTWARE.
*******************************************************************************/


/* alloc.c: block allocation as the Commodore DOS does it */

#include "cbmimg.h"

/*
 * Block allocation as the Commodore DOS does it (INTTS/NXTTS in tstfnd of
 * DOS 2.1/2.6/2.7, 1571 and 1581, all the same apart from the parameters):
 *
 * First block of a file: the track nearest to the directory track with free
 * blocks, alternately below and above (dir-1, dir+1, dir-2, ...); on it the
 * first free sector from 0.
 * Next block: if the track still has free blocks, sector + increment; past
 * the end of the track the number of sectors and 1 more are subtracted; from
 * there the next free sector upwards, else from 0. A full track moves the
 * file one track further away from the directory track (the sector number is
 * kept); at the edge of the disk it continues next to the directory track on
 * the other side with sector 0. Double sided drives (1571, 8250) count the
 * tracks of both sides as one row 1..max.
 *
 * Not reproduced on purpose: when a file fills its last block exactly, the
 * 1541/4040 DOS allocates one more block and does not free it on close (a
 * lost block that only a validate frees again). cit writes the clean result.
 */
int
dos_free_blocks(image_type type, const unsigned char *image, int track)
{
    if ((track == dirtrack(type) && !hddos(type)) || track == fmt(type)->second_bam_track) {
        return 0;
    }
    return bam_track_free(type, image, track);
}

/* first free sector from start upwards, then from 0 (GETSEC) */
int
dos_getsec(image_type type, const unsigned char *image, int track, int start)
{
    for (int s = start; s < num_sectors(type, track); s++) {
        if (is_sector_free(type, image, track, s, 0, 0)) {
            return s;
        }
    }
    for (int s = 0; s < num_sectors(type, track); s++) {
        if (is_sector_free(type, image, track, s, 0, 0)) {
            return s;
        }
    }
    return -1;
}

bool
dos_first_block(image_type type, const unsigned char *image, int *track, int *sector)
{
    if (dos30(type)) {
        return dos30_first_block(type, image, track, sector);
    }
    if (hddos(type)) {
        return hd_first_block(type, image, track, sector);
    }

    int dt = dirtrack(type);
    for (int r = 1; ; r++) {
        int t = dt - r;
        if (t > 0 && dos_free_blocks(type, image, t) > 0) {
            *track = t;
            break;
        }
        t = dt + r;
        if (t > (int)image_num_tracks(type)) {
            return false;
        }
        if (dos_free_blocks(type, image, t) > 0) {
            *track = t;
            break;
        }
    }
    *sector = dos_getsec(type, image, *track, 0);
    return *sector >= 0;
}

bool
dos_next_block(image_type type, const unsigned char *image, int *track, int *sector, int increment)
{
    if (dos30(type)) {
        return dos30_next_block(type, image, track, sector, increment);
    }
    if (hddos(type)) {
        return hd_next_block(type, image, track, sector);
    }
    int dt = dirtrack(type);
    int t = *track;
    int s = *sector;
    int passes = fmt(type)->dos_passes ? fmt(type)->dos_passes : 3;
    while (dos_free_blocks(type, image, t) == 0) {
        if (t == dt) {
            return false;
        }
        if (t < dt) {
            if (--t == 0) {
                t = dt + 1;
                s = 0;
                if (--passes == 0) {
                    return false;
                }
            }
        } else {
            if (++t > (int)image_num_tracks(type)) {
                t = dt - 1;
                s = 0;
                if (--passes == 0) {
                    return false;
                }
            }
        }
    }
    s += increment;
    int n = num_sectors(type, t);
    if (s > n) {
        s -= n;
        if (s > 0) {
            s--;
        }
    }
    *track = t;
    *sector = dos_getsec(type, image, t, s);
    return *sector >= 0;
}
