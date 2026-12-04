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

/* image.c: directory tools, header, new entries and validation (the format
   itself is in core/) */

#include "cit.h"

/* the core reads and writes the image in RAM */
unsigned char *
cbm_block(const cbm_img_t *image, unsigned int lba, bool write)
{
    (void)write;
    return (unsigned char *)image + (size_t)lba * BLOCKSIZE;
}

/* the core reports an impossible block this way */
void
cbmimg_fatal(int what, int track, int sector)
{
    if (what == CBMIMG_ILLEGAL_SECTOR) {
        fprintf(stderr, "ERROR: Illegal sector %d for track %d\n", sector, track);
    }
    exit(-1);
}

static const char *error_name[] = {
    "no error", "illegal track", "illegal sector", "loop", "collision", "chained", "chained", "first block broken"
};

/* --dirpos: swaps the directory entry of the file name (PETSCII, padded
   with A0) with the entry at position (1 = first entry, the "*" file);
   only the entries change, not the blocks. Returns false if not possible. */
bool
swap_dir_entries(image_type type, unsigned char *image, const unsigned char *pname, int position)
{
    int entry[MAXNUMFILES];
    int n = 0;
    int found = -1;
    int t = dirtrack(type);
    int s = first_dir_sector(type);
    int blocks = 0;
    while (t != no_track(type) && blocks++ < MAXSECTORS) {
        int b = linear_sector(type, t, s) * BLOCKSIZE;
        for (int k = 0; k < DIRENTRIESPERBLOCK && n < MAXNUMFILES; k++) {
            int e = b + k * DIRENTRYSIZE;
            if (image[e + FILETYPEOFFSET] == 0) {
                continue; /* empty slot, not listed */
            }
            if (found < 0 && memcmp(image + e + FILENAMEOFFSET, pname, FILENAMEMAXSIZE) == 0) {
                found = n;
            }
            entry[n++] = e;
        }
        link_get(type, image + b, &t, &s);
    }
    if (found < 0) {
        fprintf(stderr, "ERROR: --dirpos: file not found in the directory\n");
        return false;
    }
    if (position < 1 || position > n) {
        fprintf(stderr, "ERROR: --dirpos: position %d, the directory has %d entries\n", position, n);
        return false;
    }
    int a = entry[found];
    int b = entry[position - 1];
    for (int i = FILETYPEOFFSET; i < DIRENTRYSIZE; i++) {
        unsigned char c = image[a + i];
        image[a + i] = image[b + i];
        image[b + i] = c;
    }
    return true;
}

/* Moves entry number from (1.., as listed) to position to; the entries in
   between move up or down by one. Only the occupied slots change places,
   empty ones stay where they are. */
bool
move_dir_entry(image_type type, unsigned char *image, int from, int to)
{
    int entry[MAXNUMFILES];
    int n = 0;
    int t = dirtrack(type);
    int s = first_dir_sector(type);
    int blocks = 0;
    while (t != no_track(type) && blocks++ < MAXSECTORS) {
        int b = linear_sector(type, t, s) * BLOCKSIZE;
        for (int k = 0; k < DIRENTRIESPERBLOCK && n < MAXNUMFILES; k++) {
            int e = b + k * DIRENTRYSIZE;
            if (image[e + FILETYPEOFFSET] != 0) {
                entry[n++] = e;
            }
        }
        link_get(type, image + b, &t, &s);
    }
    if (from < 1 || from > n || to < 1 || to > n) {
        fprintf(stderr, "ERROR: --dirmove %d %d: the directory has %d entries\n", from, to, n);
        return false;
    }
    unsigned char moved[DIRENTRYSIZE];
    memcpy(moved, image + entry[from - 1], DIRENTRYSIZE);
    int step = (to > from) ? 1 : -1;
    for (int k = from - 1; k != to - 1; k += step) {
        /* bytes 0 and 1 are the block link in the first slot of a block */
        memcpy(image + entry[k] + FILETYPEOFFSET, image + entry[k + step] + FILETYPEOFFSET, DIRENTRYSIZE - FILETYPEOFFSET);
    }
    memcpy(image + entry[to - 1] + FILETYPEOFFSET, moved + FILETYPEOFFSET, DIRENTRYSIZE - FILETYPEOFFSET);
    return true;
}

/* Updates the directory with the given header, id and BAM message */
void
update_directory(image_type type, unsigned char* image, unsigned char* header, unsigned char* id, unsigned char *bam_message, int shadowdirtrack)
{
    unsigned int bam = linear_sector(type, dirtrack(type), header_sector(type)) * BLOCKSIZE;

    if (type != IMAGE_D81 && !hddos(type)) {
        image[bam + 0x03] = (type == IMAGE_D71) ? 0x80 : 0x00;
    }

    /* Set header and ID */
    unsigned char pheader[FILENAMEMAXSIZE];
    unsigned char pid[5];
    evalhexescape(header, pheader, FILENAMEMAXSIZE, FILENAMEEMPTYCHAR);
    evalhexescape(id, pid, 5, FILENAMEEMPTYCHAR);
    memcpy(image + bam + get_header_offset(type), pheader, FILENAMEMAXSIZE);
    memcpy(image + bam + get_id_offset(type), pid, id_len(type));
    if (hddos(type)) {
        return;
    }
    if (dos30(type)) {
        dos30_set_id(type, image, pid);
    }

    /* Set BAM message */
    if(bam_message != NULL) {
        unsigned char pbam_message[BAMMESSAGEMAXSIZE];
        int bam_message_len = BAMMESSAGEMAXSIZE;
        if(type == IMAGE_D64_EXTENDED_SPEED_DOS) {
            bam_message_len = 0xbf - BAMMESSAGEOFFSET; /* avoid conflict with extended BAM and allow for a 0 at the end*/
        }
        evalhexescape(bam_message, pbam_message, bam_message_len, 0);
        memcpy(image + bam + BAMMESSAGEOFFSET, pbam_message, bam_message_len);
    }

    if (type == IMAGE_D81) {
        unsigned int bam = linear_sector(type, dirtrack(type), 1 /* sector */) * BLOCKSIZE;
        image[bam + 0x04] = id[0];
        image[bam + 0x05] = id[1];

        bam = linear_sector(type, dirtrack(type), 2 /* sector */) * BLOCKSIZE;
        image[bam + 0x04] = id[0];
        image[bam + 0x05] = id[1];
    }

    if (shadowdirtrack > 0) {
        unsigned int shadowbam = linear_sector(type, shadowdirtrack, 0 /* sector */) * BLOCKSIZE;
        memcpy(image + shadowbam, image + bam, BLOCKSIZE);

        image[shadowbam + 0x00] = shadowdirtrack;
    }
}

/* Writes an empty directory and BAM */
void
initialize_directory(image_type type, unsigned char* image, unsigned char* header, unsigned char* id, unsigned char * bam_message, int shadowdirtrack, int usedirtrack)
{
    unsigned int dir = linear_sector(type, dirtrack(type), header_sector(type)) * BLOCKSIZE;

    /* Clear image */
    memset(image, 0, image_size(type));

    if (hddos(type)) {
        hd_format(type, image);
        update_directory(type, image, header, id, bam_message, 0);
        return;
    }

    /* Write initial BAM */
    if (type == IMAGE_D81) {
        image[dir + 0x00] = dirtrack(type);
        image[dir + 0x01] = 3;
        image[dir + 0x02] = 0x44;

        image[dir + 0x14] = FILENAMEEMPTYCHAR;
        image[dir + 0x15] = FILENAMEEMPTYCHAR;

        image[dir + 0x1b] = FILENAMEEMPTYCHAR;
        image[dir + 0x1c] = FILENAMEEMPTYCHAR;

        unsigned int bam = linear_sector(type, dirtrack(type), 1 /* sector */) * BLOCKSIZE;
        image[bam + 0x00] = dirtrack(type);
        image[bam + 0x01] = 2;
        image[bam + 0x02] = 0x44;
        image[bam + 0x03] = 0xbb;
        image[bam + 0x06] = 0xc0;

        bam = linear_sector(type, dirtrack(type), 2 /* sector */) * BLOCKSIZE;
        image[bam + 0x00] = 0;
        image[bam + 0x01] = 255;
        image[bam + 0x02] = 0x44;
        image[bam + 0x03] = 0xbb;
        image[bam + 0x06] = 0xc0;
    } else if (dos30(type)) {
        dos30_format(type, image);
    } else if (type == IMAGE_D80 || type == IMAGE_D82) {
        /* header 39/0 links to the first BAM block */
        image[dir + 0x00] = fmt(type)->bam_block[0].track;
        image[dir + 0x01] = fmt(type)->bam_block[0].sector;
        image[dir + 0x02] = fmt(type)->dos_type;
        image[dir + 0x16] = FILENAMEEMPTYCHAR;
        image[dir + 0x17] = FILENAMEEMPTYCHAR;
        for (int i = 0x1d; i <= 0x20; i++) {
            image[dir + i] = FILENAMEEMPTYCHAR;
        }
        /* BAM blocks: link, 'C', 0, first track, last track + 1;
           the last one links to the first directory block */
        int n = fmt(type)->num_bam_blocks;
        for (int i = 0; i < n; i++) {
            unsigned int bam = linear_sector(type, fmt(type)->bam_block[i].track, fmt(type)->bam_block[i].sector) * BLOCKSIZE;
            image[bam + 0x00] = (i + 1 < n) ? fmt(type)->bam_block[i + 1].track : dirtrack(type);
            image[bam + 0x01] = (i + 1 < n) ? fmt(type)->bam_block[i + 1].sector : first_dir_sector(type);
            image[bam + 0x02] = fmt(type)->dos_type;
            image[bam + 0x04] = i * 50 + 1;
            image[bam + 0x05] = min((i + 1) * 50, (int)image_num_tracks(type)) + 1;
        }
    } else {
        image[dir + 0x00] = dirtrack(type);
        image[dir + 0x01] = 1;
        image[dir + 0x02] = fmt(type)->dos_type ? fmt(type)->dos_type : 0x41;
        image[dir + 0x03] = (type == IMAGE_D71) ? 0x80 : 0x00;

        image[dir + 0xa0] = FILENAMEEMPTYCHAR;
        image[dir + 0xa1] = FILENAMEEMPTYCHAR;

        image[dir + 0xa7] = FILENAMEEMPTYCHAR;
        image[dir + 0xa8] = FILENAMEEMPTYCHAR;
        image[dir + 0xa9] = FILENAMEEMPTYCHAR;
        image[dir + 0xaa] = FILENAMEEMPTYCHAR;
    }

    /* Mark all sectors unused */
    for (int t = first_track(type); t <= (int)image_num_tracks(type); t++) {
        for (int s = 0; s < num_sectors(type, t); s++) {
            mark_sector(type, image, t, s, 1 /* free */);
        }
    }

    /* Reserve space for BAM */
    mark_sector(type, image, dirtrack(type), header_sector(type), 0 /* not free */);
    if (type == IMAGE_D71) {
        mark_sector(type, image, fmt(type)->second_bam_track, 0, 0 /* not free */);
        if(!usedirtrack) {
            for (int s = 1; s < num_sectors(type, fmt(type)->second_bam_track); s++) {
                mark_sector(type, image, fmt(type)->second_bam_track, s, 0 /* not free */);
            }
        }
    } else if (dos30(type)) {
        for (int t = 0; t <= (int)image_num_tracks(type); t++) {
            for (int sec = 0; sec < num_sectors(type, t); sec++) {
                if (dos30_is_system_block(type, t, sec)) {
                    mark_sector(type, image, t, sec, 0 /* not free */);
                }
            }
        }
    } else {
        for (int i = 0; i < fmt(type)->num_bam_blocks; i++) {
            mark_sector(type, image, fmt(type)->bam_block[i].track, fmt(type)->bam_block[i].sector, 0 /* not free */);
        }
    }

    /* first dir block */
    unsigned int dirblock = linear_sector(type, dirtrack(type), first_dir_sector(type)) * BLOCKSIZE;
    link_set_end(type, image + dirblock, 255);
    mark_sector(type, image, dirtrack(type), first_dir_sector(type), 0 /* not free */);

    if (shadowdirtrack > 0) {
        dirblock = linear_sector(type, shadowdirtrack, first_dir_sector(type)) * BLOCKSIZE;
        link_set_end(type, image + dirblock, 255);

        mark_sector(type, image, shadowdirtrack, 0 /* sector */, 0 /* not free */);
        mark_sector(type, image, shadowdirtrack, first_dir_sector(type), 0 /* not free */);
    }

    update_directory(type, image, header, id, bam_message, shadowdirtrack);
}

/* Searches for an existing DIR entry with the given name, returns false if it does not exist */
bool
find_existing_file(image_type type, unsigned char* image, unsigned char* filename, int *index, int *track, int *sector, int *offset)
{
    *track = dirtrack(type);
    *sector = first_dir_sector(type);
    *offset = 0;
    *index = 0;
    bool exists = false;
    char *blockmap = calloc(image_num_blocks(type), sizeof(char));
    if(blockmap == NULL) {
        fprintf(stderr, "ERROR: Memory allocation error\n");
        exit(-1);
    }

    do {
        int b = linear_sector(type, *track, *sector) * BLOCKSIZE + *offset;
        int filetype = image[b + FILETYPEOFFSET];
        if(filetype != 0 && match_filename(filename, image + b + FILENAMEOFFSET)) {
            exists = true;
            break;
        }
        ++(*index);
    } while (next_dir_entry(type, image, track, sector, offset, blockmap));

    free(blockmap);
    return exists;
}

/* Returns an empty DIR slot, allocates a new DIR sector if required */
void
new_dir_slot(image_type type, unsigned char* image, int dir_sector_interleave, int shadowdirtrack, int *index, int *dirtrk, int *dirsector,  int *entry_offset, imagefile files[])
{
    int track = dirtrack(type);
    *dirsector = first_dir_sector(type);
    *entry_offset = 0;
    int lindex = 0;

    char *blockmap = calloc(image_num_blocks(type), sizeof(char));
    if(blockmap == NULL) {
        fprintf(stderr, "ERROR: Memory allocation error\n");
        exit(-1);
    }

    do {
        int b = linear_sector(type, track, *dirsector) * BLOCKSIZE + *entry_offset;
        if (image[b + FILETYPEOFFSET] == FILETYPEDEL) {
            /* Check if the apparently free slot is used by a new filetype 0 file */
            bool used = false;
            for(int f = 0; f < num_files; f++) {
                if(files[f].direntryindex == lindex) {
                    used = true;
                    break;
                }
            }
            if(!used) {
                *index = lindex;
                *dirtrk = track;
                free(blockmap);
                return; /* found an empty slot */
            }
        }
        ++lindex;
    } while (next_dir_entry(type, image, &track, dirsector, entry_offset, blockmap));
    free(blockmap);

    /* allocate new dir block */
    int last_sector = *dirsector;
    int next_sector = -1;
    if (hddos(type)) {
        /* HD-DOS ($NXTDS): a directory block is a primary allocation,
           anywhere on the disk */
        int nt, ns;
        if (!hd_first_block(type, image, &nt, &ns)) {
            fprintf(stderr, "ERROR: Disk full, no block for the directory\n");
            exit(-1);
        }
        int b = linear_sector(type, track, last_sector) * BLOCKSIZE;
        link_set(type, image + b, nt, ns);
        mark_sector(type, image, nt, ns, 0 /* not free */);
        b = linear_sector(type, nt, ns) * BLOCKSIZE;
        memset(image + b, 0, BLOCKSIZE);
        link_set_end(type, image + b, 255);
        *dirtrk = nt;
        *dirsector = ns;
        *entry_offset = 0;
        *index = lindex;
        return;
    }
    if (alloc_mode != ALLOC_CC1541 && dos30(type)) {
        /* NXDRBK of DOS 3.0: NXTDS with increment 3 from the last block */
        int t = dirtrack(type);
        int sec = last_sector;
        if (dos_next_block(type, image, &t, &sec, fmt(type)->dir_interleave) && t == dirtrack(type)) {
            next_sector = sec;
        }
    } else if (alloc_mode != ALLOC_CC1541) {
        /* NXDRBK: like the next block of a file, but only on the directory track */
        int n = num_sectors(type, dirtrack(type));
        int s = last_sector + fmt(type)->dir_interleave;
        if (s > n) {
            s -= n;
            if (s > 0) {
                s--;
            }
        }
        next_sector = dos_getsec(type, image, dirtrack(type), s);
    }
    for (int s = 1; next_sector < 0 && s < num_sectors(type, dirtrack(type)); s++) {
        int sector = (last_sector + s * dir_sector_interleave) % num_sectors(type, dirtrack(type));
        if (is_sector_free(type, image, dirtrack(type), sector, 0, 0)) {
            next_sector = sector;
            break;
        }
    }
    if (next_sector == -1) {
        fprintf(stderr, "ERROR: Dir track full\n");
        exit(-1);
    }
    int b = linear_sector(type, dirtrack(type), last_sector) * BLOCKSIZE;
    link_set(type, image + b, dirtrack(type), next_sector);

    mark_sector(type, image, dirtrack(type), next_sector, 0 /* not free */);
    b = linear_sector(type, dirtrack(type), next_sector) * BLOCKSIZE;
    memset(image + b, 0, BLOCKSIZE);
    link_set_end(type, image + b, 255);
    *dirtrk = dirtrack(type);
    *dirsector = next_sector;
    *entry_offset = 0;

    if (shadowdirtrack > 0) {
        b = linear_sector(type, shadowdirtrack, last_sector) * BLOCKSIZE;
        link_set(type, image + b, shadowdirtrack, next_sector);
        mark_sector(type, image, shadowdirtrack, next_sector, 0 /* not free */);

        b = linear_sector(type, shadowdirtrack, next_sector) * BLOCKSIZE;
        memset(image + b, 0, BLOCKSIZE);
        link_set_end(type, image + b, 255);
    }
    *index = lindex;
}

/* Returns suitable index and offset for given filename (either existing slot when overwriting, first free slot or slot in newly allocated segment) */
bool
find_dir_slot(image_type type, unsigned char* image, unsigned char* filename, int dir_sector_interleave, int shadowdirtrack, int *index, int *dirtrk, int *dirsector,  int *entry_offset, imagefile files[])
{
    if(find_existing_file(type, image, filename, index, dirtrk, dirsector, entry_offset)) {
        return true;
    }
    new_dir_slot(type, image, dir_sector_interleave, shadowdirtrack, index, dirtrk, dirsector, entry_offset, files);
    return false;
}

/* Count number of blocks in file, assumes valid t/s chain */
int
count_blocks(image_type type, unsigned char *image, unsigned int track, int sector)
{
    int num = 0;
    int t = track, s = sector;
    while(t != no_track(type)) {
        int b = linear_sector(type, t, s);
        if(b < 0) {
            break;
        }
        link_get(type, image + b * BLOCKSIZE, &t, &s);
        num++;
    };
    return num;
}

/* Overwrites all blocks that are marked as potentially allocated with the given value */
void
mark_sector_chain(image_type type, unsigned char *image, char* atab, unsigned int track, int sector, unsigned int last_track, int last_sector, int mark)
{
    int t = track, s = sector;
    if (t == no_track(type)) {
        return;
    }
    while(1) {
        int b = linear_sector(type, t, s);
        if (b < 0) {
            return;
        }
        atab[b] = mark;
        if(t == (int)last_track && s == last_sector) {
            break;
        }
        link_get(type, image + b * BLOCKSIZE, &t, &s);
    };
}

/* Validates sector chain starting at track/sector, returns how and in which t/s the chain ends */
int
validate_sector_chain(image_type type, unsigned char* image, char* atab, unsigned int track, int sector, unsigned int *last_track, int *last_sector)
{
    *last_track = track;
    *last_sector = sector;
    if((int)track == no_track(type) || track > image_num_tracks(type)) {
        return FIRST_BROKEN;
    }
    if(linear_sector(type, track, sector) < 0) {
        return FIRST_BROKEN;
    }
    if(atab[linear_sector(type, track, sector)] != UNALLOCATED) {
        return FIRST_BROKEN;
    }
    while (1) {
        atab[linear_sector(type, track, sector)] = POTENTIALLYALLOCATED;
        int block_offset = linear_sector(type, track, sector) * BLOCKSIZE;
        int next_track, next_sector;
        if (!link_get(type, image + block_offset, &next_track, &next_sector)) {
            return VALID; /* end of valid chain */
        }
        if (next_track > (int)image_num_tracks(type)) {
            return ILLEGAL_TRACK;
        }
        if (linear_sector(type, next_track, next_sector) < 0) {
            return ILLEGAL_SECTOR;
        }
        switch(atab[linear_sector(type, next_track, next_sector)]) {
        case POTENTIALLYALLOCATED:
            return LOOP;
        case ALLOCATED:
            return COLLISION;
        case FILESTART:
            return CHAINED;
        case FILESTART_TRUNCATED:
            return CHAINED_TRUNCATED;
        }
        track = next_track;
        sector = next_sector;
        *last_track = track;
        *last_sector = sector;
    }
}

/* Allocates and initialises a table to track block allocation */
void
init_atab(image_type type, unsigned char* image, char* atab)
{
    int dt = dirtrack(type);
    int ds = first_dir_sector(type);
    int offset = 0;
    char *blockmap = calloc(image_num_blocks(type), sizeof(char));
    if(blockmap == NULL) {
        fprintf(stderr, "ERROR: Memory allocation error\n");
        exit(-1);
    }

    do {
        int db = linear_sector(type, dt, ds);
        atab[db] = ALLOCATED;
        int filetype = image[db * BLOCKSIZE + offset + FILETYPEOFFSET] & 0xf;
        if(filetype != FILETYPEDEL) {
            int track, sector;
            ts_get(type, image + db * BLOCKSIZE + offset + FILETRACKOFFSET, &track, &sector);
            unsigned int last_track;
            int last_sector;
            int error = validate_sector_chain(type, image, atab, track, sector, &last_track, &last_sector);
            if(error != VALID) {
                printf("WARNING: file ");
                print_filename(stdout, &image[db * BLOCKSIZE + offset + FILENAMEOFFSET]);
                printf(" seems corrupt (%s)\n", error_name[error]);
            }
            mark_sector_chain(type, image, atab, track, sector, last_track, last_sector, ALLOCATED);
            if (filetype == FILETYPEREL) {
                /* the side sectors belong to the file as well */
                ts_block index[REL_MAX_INDEX_BLOCKS];
                int n = rel_index_blocks(type, image, image + db * BLOCKSIZE + offset, index, REL_MAX_INDEX_BLOCKS);
                for (int i = 0; i < n; i++) {
                    atab[linear_sector(type, index[i].track, index[i].sector)] = ALLOCATED;
                }
                if (n < 0) {
                    printf("WARNING: REL file ");
                    print_filename(stdout, &image[db * BLOCKSIZE + offset + FILENAMEOFFSET]);
                    printf(" has a broken side sector chain\n");
                }
            }
        }
    } while(next_dir_entry(type, image, &dt, &ds, &offset, blockmap));
    free(blockmap);
}

/* Write atab into BAM */
void
write_atab(image_type type, unsigned char* image, char* atab)
{
    for(int t = first_data_track(type); t <= (int)image_num_tracks(type); t++) {
        for(int s = 0; s < num_sectors(type, t); s++) {
            int b = linear_sector(type, t, s);
            int free = (atab[b] == UNALLOCATED);
            if(!free) {
                /* keep allocated BAM entries, only add new ones */
                mark_sector(type, image, t, s, 0);
            }
        }
    }
}

