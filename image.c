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

/* image.c: format table, geometry, BAM, directory and validation */

#include "cit.h"

static const char *error_name[] = {
    "no error", "illegal track", "illegal sector", "loop", "collision", "chained", "chained", "first block broken"
};

static const format_t formats[] = {
    [IMAGE_D64] = {
        .name = "D64", .ext = ".d64", .num_tracks = 35, .sides = 1,
        .zone = {{17, 21}, {24, 19}, {30, 18}, {35, 17}},
        .dir_track = 18, .first_dir_sector = 1, .dir_interleave = 3, .file_interleave = 10,
        .header_offset = 0x90, .id_offset = 0xa2, .dos_type = 'A',
        .default_id = "00#a02a"
    },
    [IMAGE_D64_EXTENDED_SPEED_DOS] = {
        .name = "D64 (40 tracks, SpeedDOS BAM)", .ext = ".d64", .num_tracks = 40, .sides = 1,
        .zone = {{17, 21}, {24, 19}, {30, 18}, {40, 17}},
        .dir_track = 18, .first_dir_sector = 1, .dir_interleave = 3, .file_interleave = 10,
        .header_offset = 0x90, .id_offset = 0xa2, .dos_type = 0,
        .default_id = "00#a02a"
    },
    [IMAGE_D64_EXTENDED_DOLPHIN_DOS] = {
        .name = "D64 (40 tracks, DolphinDOS BAM)", .ext = ".d64", .num_tracks = 40, .sides = 1,
        .zone = {{17, 21}, {24, 19}, {30, 18}, {40, 17}},
        .dir_track = 18, .first_dir_sector = 1, .dir_interleave = 3, .file_interleave = 10,
        .header_offset = 0x90, .id_offset = 0xa2, .dos_type = 0,
        .default_id = "00#a02a"
    },
    [IMAGE_D71] = {
        .name = "D71", .ext = ".d71", .num_tracks = 70, .sides = 2,
        .zone = {{17, 21}, {24, 19}, {30, 18}, {35, 17}, {52, 21}, {59, 19}, {65, 18}, {70, 17}},
        .dir_track = 18, .first_dir_sector = 1, .dir_interleave = 3, .file_interleave = 6,
        .header_offset = 0x90, .id_offset = 0xa2, .dos_type = 'A',
        .second_bam_track = 53, .num_bam_blocks = 1, .bam_block = {{53, 0}},
        .default_id = "00#a02a"
    },
    [IMAGE_D81] = {
        .name = "D81", .ext = ".d81", .num_tracks = 80, .sides = 1,
        .zone = {{80, 40}},
        .dir_track = 40, .first_dir_sector = 3, .dir_interleave = 1, .file_interleave = 1,
        .header_offset = 0x04, .id_offset = 0x16, .dos_type = 'D',
        .num_bam_blocks = 2, .bam_block = {{40, 1}, {40, 2}},
        .default_id = "00#a03d"
    },
    /* 8050 and 8250/SFD-1001 (DOS 2.7): header 39/0, BAM on track 38 (one
       block per 50 tracks), directory from 39/1 with interleave 3 */
    [IMAGE_D80] = {
        .name = "D80", .ext = ".d80", .num_tracks = 77, .sides = 1,
        .zone = {{39, 29}, {53, 27}, {64, 25}, {77, 23}},
        .dir_track = 39, .first_dir_sector = 1, .dir_interleave = 3, .file_interleave = 5,
        .header_offset = 0x06, .id_offset = 0x18, .dos_type = 'C',
        .num_bam_blocks = 2, .bam_block = {{38, 0}, {38, 3}},
        .default_id = "00#a02c"
    },
    [IMAGE_D82] = {
        .name = "D82", .ext = ".d82", .num_tracks = 154, .sides = 2,
        .zone = {{39, 29}, {53, 27}, {64, 25}, {77, 23}, {116, 29}, {130, 27}, {141, 25}, {154, 23}},
        .dir_track = 39, .first_dir_sector = 1, .dir_interleave = 3, .file_interleave = 5,
        .header_offset = 0x06, .id_offset = 0x18, .dos_type = 'C',
        .num_bam_blocks = 4, .bam_block = {{38, 0}, {38, 3}, {38, 6}, {38, 9}},
        .default_id = "00#a02c"
    },
    /* D9060/D9090 (DOS 3.0): 153 cylinders (track 0-152) x heads x 32 sectors.
       0/0: [4,5] directory, [6,7] header, [8,9] BAM, [10,11] id; 0/1: bad
       sector list. Header 76/20, directory from 76/10. BAM: a chain of blocks
       on track 1, 9, 17 ... (D9090) or 1, 13, 25 ... (D9060), sector 0, each
       for 8 (12) tracks: [0,1] next, [2,3] previous ($FF $FF at the ends),
       [4] first track, [5] last track + 1, from 16 five bytes per track and
       head (free count, 32 bits). Same as VICE and as the N command of the
       DOS (which fills free blocks with $AA $55). */
    [IMAGE_D60] = {
        .name = "D60", .ext = ".d90", .num_tracks = 152, .sides = 1,
        .zone = {{152, 128}},
        .dir_track = 76, .first_dir_sector = 10, .dir_interleave = 3, .file_interleave = 10,
        .header_offset = 0x06, .id_offset = 0x18, .dos_type = 0,
        .default_id = "00#a03a",
        .track0 = true, .header_sector = 20,
        .surfaces = 4, .surface_shift = 5,
        .family = FAM_DOS30, .bam_tracks = 12, .bam_offset = 16,
        .dir_last_resort = true, .free_with_dirtrack = true
    },
    [IMAGE_D90] = {
        .name = "D90", .ext = ".d90", .num_tracks = 152, .sides = 1,
        .zone = {{152, 192}},
        .dir_track = 76, .first_dir_sector = 10, .dir_interleave = 3, .file_interleave = 10,
        .header_offset = 0x06, .id_offset = 0x18, .dos_type = 0,
        .default_id = "00#a03a",
        .track0 = true, .header_sector = 20,
        .surfaces = 6, .surface_shift = 5,
        .family = FAM_DOS30, .bam_tracks = 8, .bam_offset = 16,
        .dir_last_resort = true, .free_with_dirtrack = true
    },
    /* 8280 (DOS 3.0 of ROMs 300542/300543): tracks 0-76, two sides of 26
       sectors numbered 1-26 with the side in bits 5-7. Pointer block 0/1,
       bad sector list 0/2, header 38/20, directory from 38/10, BAM blocks
       on 1/1, 26/1, 51/1, 76/1 for 25 tracks each. The first block of a
       file alternately on 39 and 37 from sector 11; the directory track is
       never used for files. Sectors below are indices (sector - 1 on side
       0): header 19 = 38/20, directory 9 = 38/10. */
    /* 2040/3040 (DOS 1): like the 4040, but 20 sectors on tracks 18-24,
       format byte $01 and two blanks instead of the DOS version behind
       the id (N command at $F966); NXTDS gives up after 2 passes; no REL
       files */
    [IMAGE_D67] = {
        .name = "D67", .ext = ".d67", .num_tracks = 35, .sides = 1,
        .zone = {{17, 21}, {24, 20}, {30, 18}, {35, 17}},
        .dir_track = 18, .first_dir_sector = 1, .dir_interleave = 3, .file_interleave = 10,
        .header_offset = 0x90, .id_offset = 0xa2, .dos_type = 0x01,
        .default_id = "00  #a0",
        .dos_passes = 2, .no_rel = true
    },
    /* HD-DOS (DOS 901488 of the 8061/8062, X.03 of the 8070): sector
       numbers from 0 with the surface in bits 6-7, zones of 50 to 29
       sectors on the 8" floppy, 32 sectors on the hard disk; links are
       sector, track with sector $FF as end mark, track 0 holds data.
       Volume label 0/1, bad sector list 0/2, BAM blocks from 0/3, the
       first directory block behind them (the layout VICE formats, the
       DOS finds everything through the volume label). The "header" is the
       volume label: name at 3, id at 19, DOS volume id at 21. */
    [IMAGE_D61] = {
        .name = "D61", .ext = ".d61", .num_tracks = 76, .sides = 1,
        .zone = {{7, 50}, {14, 49}, {19, 47}, {25, 45}, {29, 44}, {34, 42}, {38, 41}, {43, 40}, {46, 38}, {50, 37}, {53, 36}, {57, 35}, {60, 34}, {65, 33}, {68, 32}, {70, 31}, {73, 30}, {75, 30}, {76, 29}},
        .dir_track = 0, .first_dir_sector = 6, .dir_interleave = 1, .file_interleave = 10,
        .header_offset = 0x03, .id_offset = 0x13, .id_len = 3, .dos_type = 0x01,
        .default_id = "007",
        .track0 = true, .track0_data = true, .link_reversed = true, .header_sector = 1,
        .surfaces = 1, .surface_shift = 6,
        .family = FAM_HD, .free_with_dirtrack = true, .free_with_track0 = true
    },
    [IMAGE_D62] = {
        .name = "D62", .ext = ".d62", .num_tracks = 76, .sides = 1,
        .zone = {{7, 100}, {14, 98}, {19, 94}, {25, 90}, {29, 88}, {34, 84}, {38, 82}, {43, 80}, {46, 76}, {50, 74}, {53, 72}, {57, 70}, {60, 68}, {65, 66}, {68, 64}, {70, 62}, {73, 60}, {75, 60}, {76, 58}},
        .dir_track = 0, .first_dir_sector = 9, .dir_interleave = 1, .file_interleave = 10,
        .header_offset = 0x03, .id_offset = 0x13, .id_len = 3, .dos_type = 0x01,
        .default_id = "007",
        .track0 = true, .track0_data = true, .link_reversed = true, .header_sector = 1,
        .surfaces = 2, .surface_shift = 6,
        .family = FAM_HD, .free_with_dirtrack = true, .free_with_track0 = true
    },
    [IMAGE_D68] = {
        .name = "D68", .ext = ".d68", .num_tracks = 255, .sides = 1,
        .zone = {{255, 128}},
        .dir_track = 0, .first_dir_sector = 21, .dir_interleave = 1, .file_interleave = 10,
        .header_offset = 0x03, .id_offset = 0x13, .id_len = 3, .dos_type = 0x01,
        .default_id = "003",
        .track0 = true, .track0_data = true, .link_reversed = true, .header_sector = 1,
        .surfaces = 4, .surface_shift = 6,
        .family = FAM_HD, .free_with_dirtrack = true, .free_with_track0 = true
    },
    [IMAGE_D68_1] = {
        .name = "D68 (1 surface)", .ext = ".d68", .num_tracks = 255, .sides = 1,
        .zone = {{255, 32}},
        .dir_track = 0, .first_dir_sector = 8, .dir_interleave = 1, .file_interleave = 10,
        .header_offset = 0x03, .id_offset = 0x13, .id_len = 3, .dos_type = 0x01,
        .default_id = "003",
        .track0 = true, .track0_data = true, .link_reversed = true, .header_sector = 1,
        .surfaces = 1, .surface_shift = 6,
        .family = FAM_HD, .free_with_dirtrack = true, .free_with_track0 = true
    },
    [IMAGE_D68_2] = {
        .name = "D68 (2 surfaces)", .ext = ".d68", .num_tracks = 255, .sides = 1,
        .zone = {{255, 64}},
        .dir_track = 0, .first_dir_sector = 12, .dir_interleave = 1, .file_interleave = 10,
        .header_offset = 0x03, .id_offset = 0x13, .id_len = 3, .dos_type = 0x01,
        .default_id = "003",
        .track0 = true, .track0_data = true, .link_reversed = true, .header_sector = 1,
        .surfaces = 2, .surface_shift = 6,
        .family = FAM_HD, .free_with_dirtrack = true, .free_with_track0 = true
    },
    [IMAGE_D68_3] = {
        .name = "D68 (3 surfaces)", .ext = ".d68", .num_tracks = 255, .sides = 1,
        .zone = {{255, 96}},
        .dir_track = 0, .first_dir_sector = 16, .dir_interleave = 1, .file_interleave = 10,
        .header_offset = 0x03, .id_offset = 0x13, .id_len = 3, .dos_type = 0x01,
        .default_id = "003",
        .track0 = true, .track0_data = true, .link_reversed = true, .header_sector = 1,
        .surfaces = 3, .surface_shift = 6,
        .family = FAM_HD, .free_with_dirtrack = true, .free_with_track0 = true
    },
    [IMAGE_D8280] = {
        .name = "D82 (8280)", .ext = ".d82", .num_tracks = 76, .sides = 1,
        .zone = {{76, 52}},
        .dir_track = 38, .first_dir_sector = 9, .dir_interleave = 3, .file_interleave = 10,
        .header_offset = 0x06, .id_offset = 0x18, .dos_type = 0,
        .default_id = "00#a03a",
        .track0 = true, .header_sector = 19,
        .surfaces = 2, .surface_shift = 5, .sector_base = 1,
        .family = FAM_DOS30, .bam_tracks = 25, .bam_offset = 6,
        .free_with_track0 = true
    },
};

/* --image-type: CBM model numbers (D9060/D9090 with their D), and the
   earlier names of -D */
static const struct {
    const char *name;
    image_type type;
    bool d40;
} type_names[] = {
    { "2040", IMAGE_D67, false }, { "3040", IMAGE_D67, false }, { "d67", IMAGE_D67, false },
    { "2031", IMAGE_D64, true }, { "4040", IMAGE_D64, true },
    { "1540", IMAGE_D64, false }, { "1541", IMAGE_D64, false }, { "1570", IMAGE_D71, false },
    { "1571", IMAGE_D71, false }, { "1581", IMAGE_D81, false }, { "8050", IMAGE_D80, false },
    { "8250", IMAGE_D82, false }, { "1001", IMAGE_D82, false }, { "sfd1001", IMAGE_D82, false },
    { "8280", IMAGE_D8280, false }, { "8061", IMAGE_D61, false }, { "8062", IMAGE_D62, false },
    { "8070", IMAGE_D68, false }, { "d61", IMAGE_D61, false }, { "d62", IMAGE_D62, false },
    { "d68", IMAGE_D68, false }, { "d9060", IMAGE_D60, false }, { "d9090", IMAGE_D90, false },
    { "9060", IMAGE_D60, false }, { "9090", IMAGE_D90, false },
    { "d40", IMAGE_D64, true }, { "d41", IMAGE_D64, false }, { "d64", IMAGE_D64, false },
    { "d71", IMAGE_D71, false }, { "d81", IMAGE_D81, false }, { "d80", IMAGE_D80, false },
    { "d82", IMAGE_D82, false }, { "d60", IMAGE_D60, false }, { "d90", IMAGE_D90, false },
};

/* image type of a name given to --image-type, -1 = unknown */
int
image_type_by_name(const char *name, bool *d40)
{
    for (size_t i = 0; i < sizeof type_names / sizeof type_names[0]; i++) {
        if (strcasecmp(name, type_names[i].name) == 0) {
            *d40 = type_names[i].d40;
            return type_names[i].type;
        }
    }
    return -1;
}

/* the model numbers for messages */
const char *
image_type_names(void)
{
    return "2040, 3040, 2031, 4040, 1541, 1571, 1581, 8050, 8250, 1001, 8280, 8061, 8062, 8070, D9060, D9090";
}

/* image type of a file name extension, -1 = none (.d90 is a D9090, .d82 an
   8250: the size of an existing image decides, see cit.c) */
int
image_type_by_ext(const char *path)
{
    size_t l = strlen(path);
    if (l < 4) {
        return -1;
    }
    const char *ext = path + l - 4;
    static const struct {
        const char *ext;
        image_type type;
    } exts[] = {
        { ".d64", IMAGE_D64 }, { ".d71", IMAGE_D71 }, { ".d81", IMAGE_D81 }, { ".d80", IMAGE_D80 },
        { ".d82", IMAGE_D82 }, { ".d90", IMAGE_D90 }, { ".d60", IMAGE_D60 }, { ".d67", IMAGE_D67 },
        { ".d61", IMAGE_D61 }, { ".d62", IMAGE_D62 }, { ".d68", IMAGE_D68 },
    };
    for (size_t i = 0; i < sizeof exts / sizeof exts[0]; i++) {
        if (strcasecmp(ext, exts[i].ext) == 0) {
            return exts[i].type;
        }
    }
    return -1;
}

bool
image_ext_known(const char *path)
{
    return image_type_by_ext(path) >= 0;
}


const format_t *
fmt(image_type type)
{
    return &formats[type];
}

/* Returns the number of tracks in an image */
unsigned int
image_num_tracks(image_type type)
{
    return fmt(type)->num_tracks;
}

/* the first track of the image (0 if track 0 is part of it) */
int
first_track(image_type type)
{
    return fmt(type)->track0 ? 0 : 1;
}

/* the first track that can hold file data */
int
first_data_track(image_type type)
{
    return fmt(type)->track0_data ? 0 : 1;
}

/* Returns the number of sectors for a given track */
int
num_sectors(image_type type, int track)
{
    const format_t *f = fmt(type);
    for (int z = 0; z < MAXZONES && f->zone[z].last_track; z++) {
        if (track <= f->zone[z].last_track) {
            return f->zone[z].sectors;
        }
    }
    return 0;
}

/* Returns the highest number of sectors on any track */
int
max_sectors(image_type type)
{
    int max = 0;
    for (int z = 0; z < MAXZONES && fmt(type)->zone[z].last_track; z++) {
        if (fmt(type)->zone[z].sectors > max) {
            max = fmt(type)->zone[z].sectors;
        }
    }
    return max;
}

/* Returns the number of blocks in an image */
unsigned int
image_num_blocks(image_type type)
{
    int num_blocks = 0;
    for (int t = first_track(type); t <= (int)image_num_tracks(type); t++) {
        num_blocks += num_sectors(type, t);
    }
    return num_blocks;
}

/* Returns the size of an image in bytes (without error table) */
unsigned int
image_size(image_type type)
{
    return image_num_blocks(type) * BLOCKSIZE;
}

/* Returns the directory track of an image */
int
dirtrack(image_type type)
{
    return fmt(type)->dir_track;
}

/* Returns the number of tracks on one side (D71: 35) */
int
side_tracks(image_type type)
{
    return fmt(type)->num_tracks / fmt(type)->sides;
}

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

/* Header (dir_track/0) or BAM block: not part of any file */
bool
is_system_block(image_type type, int track, int sector)
{
    if (track == dirtrack(type) && sector == header_sector(type)) {
        return true;
    }
    for (int i = 0; i < fmt(type)->num_bam_blocks; i++) {
        if (track == fmt(type)->bam_block[i].track && sector == fmt(type)->bam_block[i].sector) {
            return true;
        }
    }
    if (dos30(type)) {
        return dos30_is_system_block(type, track, sector);
    }
    if (hddos(type)) {
        return hd_is_system_block(type, track, sector);
    }
    return false;
}

/* Returns the first directory sector on the directory track */
int
first_dir_sector(image_type type)
{
    return fmt(type)->first_dir_sector;
}

/* Calculates the overall sector index from a given track and sector, returns -1 for invalid track/sector */
int
linear_sector(image_type type, int track, int sector)
{
    int first = first_track(type);
    if ((track < first) || (track > (int)image_num_tracks(type))) {
        return -1;
    }

    int numsectors = num_sectors(type, track);
    if ((sector < 0) || (sector >= numsectors)) {
        return -1;
    }

    /* blocks before each track, computed once per type */
    static int before[IMAGE_NUM_TYPES][MAXTRACKS + 1];
    static bool known[IMAGE_NUM_TYPES];
    if (!known[type]) {
        int n = 0;
        for (int i = first; i <= (int)image_num_tracks(type); i++) {
            before[type][i] = n;
            n += num_sectors(type, i);
        }
        known[type] = true;
    }
    return before[type][track] + sector;
}

/*
 * Block links and block addresses on disk.
 *
 * Inside cit a sector is always the index of the block on its track
 * (0 .. num_sectors - 1), so that the image offset is linear_sector().
 * What the DOS stores can differ: a link is track, sector with track 0 as
 * end mark on most drives; the sector number on disk may carry a head or
 * side in its upper bits.  Every link and every block address read from or
 * written to a block goes through these functions.
 */

/* an index that stands for an impossible sector number (see sector_index) */
#define BAD_SECTOR 0x1000

/* sector number as the DOS stores it, from the index on the track */
int
sector_code(image_type type, int track, int sector)
{
    const format_t *f = fmt(type);
    if (sector >= BAD_SECTOR) {
        return sector - BAD_SECTOR;
    }
    if (f->surfaces <= 1 && f->sector_base == 0) {
        return sector;
    }
    int per = num_sectors(type, track) / (f->surfaces ? f->surfaces : 1);
    if (per <= 0) {
        return sector;
    }
    return ((sector / per) << f->surface_shift) | (sector % per + f->sector_base);
}

/* index on the track from the sector number the DOS stores; an impossible
   number gives a value beyond every track (BAD_SECTOR + number) */
int
sector_index(image_type type, int track, int code)
{
    const format_t *f = fmt(type);
    if (f->surfaces <= 1 && f->sector_base == 0) {
        return code;
    }
    int n = num_sectors(type, track);
    int per = n / (f->surfaces ? f->surfaces : 1);
    int surface = f->surface_shift ? code >> f->surface_shift : 0;
    int s = (f->surface_shift ? code & ((1 << f->surface_shift) - 1) : code) - f->sector_base;
    if (per <= 0 || surface >= f->surfaces || s < 0 || s >= per) {
        return BAD_SECTOR + code;
    }
    return surface * per + s;
}

/* track number meaning "no block" (end of a chain, empty entry): 0, or a
   value beyond every track where track 0 holds data */
int
no_track(image_type type)
{
    return fmt(type)->link_reversed ? 0x100 : 0;
}

/* the link of a block: true and the next block, or false at the end of a
   chain with *sector = the last byte used */
bool
link_get(image_type type, const unsigned char *block, int *track, int *sector)
{
    if (link_is_end(type, block)) {
        *track = no_track(type);
        *sector = block[SECTORLINKOFFSET];
        return false;
    }
    if (fmt(type)->link_reversed) {
        *track = block[1];
        *sector = sector_index(type, *track, block[0]);
        return true;
    }
    *track = block[TRACKLINKOFFSET];
    *sector = sector_index(type, *track, block[SECTORLINKOFFSET]);
    return true;
}

bool
link_is_end(image_type type, const unsigned char *block)
{
    if (fmt(type)->link_reversed) {
        return block[0] == 0xff;
    }
    return block[TRACKLINKOFFSET] == 0;
}

/* last byte used in the block at the end of a chain, else 0 */
int
link_last(image_type type, const unsigned char *block)
{
    return link_is_end(type, block) ? block[SECTORLINKOFFSET] : 0;
}

void
link_set(image_type type, unsigned char *block, int track, int sector)
{
    if (fmt(type)->link_reversed) {
        block[0] = sector_code(type, track, sector);
        block[1] = track;
        return;
    }
    block[TRACKLINKOFFSET] = track;
    block[SECTORLINKOFFSET] = sector_code(type, track, sector);
}

void
link_set_end(image_type type, unsigned char *block, int last)
{
    block[0] = fmt(type)->link_reversed ? 0xff : 0;
    block[1] = last;
}

/* a block address (track, sector) stored in a directory entry, a side
   sector or a pointer block; track 0 sector 0 is "none" where track 0 holds
   no data */
void
ts_get(image_type type, const unsigned char *p, int *track, int *sector)
{
    *track = p[0];
    *sector = sector_index(type, *track, p[1]);
    if (*track == 0 && !fmt(type)->track0_data) {
        *track = no_track(type);
        *sector = p[1];
    }
}

void
ts_set(image_type type, unsigned char *p, int track, int sector)
{
    if (track == no_track(type)) {
        p[0] = 0;
        p[1] = 0;
        return;
    }
    p[0] = track;
    p[1] = sector_code(type, track, sector);
}

/* a block that can hold file data or an index block: on the image and not
   on track 0 (DOS 3.0 keeps only system blocks there) */
bool
block_valid(image_type type, int track, int sector)
{
    return track >= first_data_track(type) && linear_sector(type, track, sector) >= 0;
}

/* the block of a track/sector as the user writes it (--block 38/20):
   the DOS number; an impossible one gives -1 */
int
user_block(image_type type, int track, int code)
{
    return linear_sector(type, track, sector_index(type, track, code));
}

/* track/sector for messages, with the sector number of the DOS */
const char *
ts_name(image_type type, int track, int sector)
{
    static char buf[4][16];
    static int n;
    char *b = buf[n++ & 3];
    snprintf(b, sizeof buf[0], "%d/%d", track, sector_code(type, track, sector));
    return b;
}

/*
 * BAM entry of a track: offset of the number of free sectors and offset of
 * the bitmap (bit set = sector free, sector 0 = bit 0 of the first byte).
 *
 *   D64 (1541/2031/4040)  18/0, 4 bytes per track from offset 4
 *   D64 40 tracks         tracks 36-40 in 18/0 from $c0 (SpeedDOS) or $ac (DolphinDOS)
 *   D71 (1571)            side 2: counters in 18/0 from $dd, bitmaps (3 bytes) in 53/0
 *   D81 (1581)            40/1 (tracks 1-40) and 40/2 (41-80), 6 bytes per track from $10
 *   D80/D82 (8050/8250)   track 38, sectors 0, 3, 6, 9 for 50 tracks each,
 *                         5 bytes per track from offset 6
 */
/* sector of the header on the directory track */
int
header_sector(image_type type)
{
    return fmt(type)->header_sector;
}

bool
dos30(image_type type)
{
    return fmt(type)->family == FAM_DOS30;
}

bool
hddos(image_type type)
{
    return fmt(type)->family == FAM_HD;
}

/* the 5 characters behind the disk name in the directory listing, from
   the header block (HD-DOS: id, blank, DOS volume id, as NEWDIR shows it) */
void
shown_id(image_type type, const unsigned char *header, unsigned char *out)
{
    const unsigned char *id = header + fmt(type)->id_offset;
    if (hddos(type)) {
        out[0] = id[0];
        out[1] = id[1];
        out[2] = FILENAMEEMPTYCHAR;
        out[3] = id[2];
        out[4] = FILENAMEEMPTYCHAR;
        return;
    }
    memcpy(out, id, 5);
}

/* bytes of the disk id field */
int
id_len(image_type type)
{
    return fmt(type)->id_len ? fmt(type)->id_len : 5;
}

void
bam_entry(image_type type, int track, int sector, int *count, int *bitmap, int *bit)
{
    int bam;

    *bit = sector;
    if (dos30(type)) {
        dos30_bam_entry(type, track, sector, count, bitmap, bit);
        return;
    }

    switch (type) {
    case IMAGE_D81:
        bam = linear_sector(type, dirtrack(type), (track <= 40) ? 1 : 2) * BLOCKSIZE;
        *count = bam + 0x10 + ((track - 1) % 40) * 6;
        *bitmap = *count + 1;
        return;

    case IMAGE_D80:
    case IMAGE_D82:
        bam = linear_sector(type, 38, 3 * ((track - 1) / 50)) * BLOCKSIZE;
        *count = bam + 6 + ((track - 1) % 50) * 5;
        *bitmap = *count + 1;
        return;

    case IMAGE_D71:
        if (track > side_tracks(type)) {
            bam = linear_sector(type, dirtrack(type), 0) * BLOCKSIZE;
            *count = bam + 0xdd + track - side_tracks(type) - 1;
            *bitmap = linear_sector(type, fmt(type)->second_bam_track, 0) * BLOCKSIZE
                      + (track - side_tracks(type) - 1) * 3;
            return;
        }
        break;

    case IMAGE_D64_EXTENDED_SPEED_DOS:
    case IMAGE_D64_EXTENDED_DOLPHIN_DOS:
        if (track > D64NUMTRACKS) {
            bam = linear_sector(type, dirtrack(type), 0) * BLOCKSIZE
                  + ((type == IMAGE_D64_EXTENDED_SPEED_DOS) ? BAM_OFFSET_SPEED_DOS : BAM_OFFSET_DOLPHIN_DOS);
            *count = bam + (track - D64NUMTRACKS - 1) * 4;
            *bitmap = *count + 1;
            return;
        }
        break;

    default:
        break;
    }
    bam = linear_sector(type, dirtrack(type), 0) * BLOCKSIZE;
    *count = bam + track * 4;
    *bitmap = *count + 1;
}

/* free blocks of a track according to the BAM counters (all heads) */
int
bam_track_free(image_type type, const unsigned char *image, int track)
{
    int count, bitmap, bit;
    if (dos30(type)) {
        return dos30_track_free(type, image, track);
    }
    if (hddos(type)) {
        return hd_track_free(type, image, track);
    }
    bam_entry(type, track, 0, &count, &bitmap, &bit);
    return image[count];
}

/* sets the BAM bit of a block, leaves the free counts alone (see bam_recount) */
void
bam_bit_set(image_type type, unsigned char *image, int track, int sector, bool free)
{
    if (hddos(type)) {
        hd_set(type, image, track, sector, free);
        return;
    }
    int count, bitmap, bit;
    bam_entry(type, track, sector, &count, &bitmap, &bit);
    if (free) {
        image[bitmap + (bit >> 3)] |= 1 << (bit & 7);
    } else {
        image[bitmap + (bit >> 3)] &= ~(1 << (bit & 7));
    }
}

/* the free counts of a track from its bits; true if one changed (HD-DOS
   has no counts) */
bool
bam_recount(image_type type, unsigned char *image, int track)
{
    if (hddos(type)) {
        return false;
    }
    int before = bam_track_free(type, image, track);
    int count, bitmap, bit;
    for (int s = 0; s < num_sectors(type, track); s++) {
        bam_entry(type, track, s, &count, &bitmap, &bit);
        image[count] = 0;
    }
    for (int s = 0; s < num_sectors(type, track); s++) {
        bam_entry(type, track, s, &count, &bitmap, &bit);
        if ((image[bitmap + (bit >> 3)] >> (bit & 7)) & 1) {
            image[count]++;
        }
    }
    return bam_track_free(type, image, track) != before;
}

/* Checks if a given sector is marked as free in the BAM and also not used by directory */
int
is_sector_free(image_type type, const unsigned char* image, int track, int sector, int numdirblocks, int dir_sector_interleave)
{
    const unsigned char* bitmap;

    if (sector < 0) {
        fprintf(stderr, "ERROR: Illegal sector %d for track %d\n", sector, track);

        exit(-1);
    }

    int count_offset, bitmap_offset, bitnr;
    bool free_in_bam;
    if (hddos(type)) {
        free_in_bam = hd_is_free(type, image, track, sector);
    } else {
        bam_entry(type, track, sector, &count_offset, &bitmap_offset, &bitnr);
        bitmap = image + bitmap_offset;
        free_in_bam = (bitmap[bitnr >> 3] & (1 << (bitnr & 7))) != 0;
    }

    int is_not_dir_block = 1;
    if ((track == dirtrack(type)) && (numdirblocks > 0)) {
        int dirsector = 0;
        int s = 2;
        for (int i = 0; is_not_dir_block && (i < numdirblocks); i++) {
            switch (i) {
            case 0:
                dirsector = 0;
                break;

            case 1:
                dirsector = 1;
                break;

            default:
                dirsector += dir_sector_interleave;
                if (dirsector >= num_sectors(type, track)) {
                    dirsector = s;
                    s++;
                }
                break;
            }
            is_not_dir_block = (sector != dirsector);
        }
    }

    return is_not_dir_block && free_in_bam;
}

/* Marks given sector in BAM */
void
mark_sector(image_type type, unsigned char* image, int track, int sector, int free)
{
    if (hddos(type)) {
        if (free != is_sector_free(type, image, track, sector, 0, 0)) {
            hd_set(type, image, track, sector, free);
        }
        return;
    }
    if (free != is_sector_free(type, image, track, sector, 0, 0)) {
        int count_offset, bitmap_offset, bitnr;
        bam_entry(type, track, sector, &count_offset, &bitmap_offset, &bitnr);
        unsigned char* count = image + count_offset;
        unsigned char* bitmap = image + bitmap_offset;

        /* update number of free sectors on track */
        if (free) {
            ++*count;
        } else {
            --*count;
        }

        /* update bitmap */
        int byte = bitnr >> 3;
        int bit = bitnr & 7;

        if (free) {
            bitmap[byte] |= 1 << bit;
        } else {
            bitmap[byte] &= ~(1 << bit);
        }
    }
}

/* Returns offset for header on directory track */
int
get_header_offset(image_type type)
{
    return fmt(type)->header_offset;
}

/* Returns offset for id on directory track */
int
get_id_offset(image_type type)
{
    return fmt(type)->id_offset;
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

/* Sets image offset to the next DIR entry, returns false when the DIR end was reached */
bool
next_dir_entry(image_type type, const unsigned char* image, int *track, int *sector, int *offset, char *blockmap)
{
    int b = linear_sector(type, *track, *sector); /* assuming here that the given t/s is valid */
    blockmap[b] = 1;
    if (*offset % BLOCKSIZE == 7 * DIRENTRYSIZE) {
        /* last entry in sector */
        int next_track, next_sector;
        if (!link_get(type, image + b * BLOCKSIZE, &next_track, &next_sector)) {
            /* this was the last DIR sector */
            return false;
        }
        b = linear_sector(type, next_track, next_sector);
        if(b < 0) {
            dir_error = DIR_ILLEGAL_TS;
            return false;
        }
        if(blockmap[b]) {
            dir_error = DIR_CYCLIC_TS;
            return false;
        }
        *track = next_track;
        *sector = next_sector;
        *offset = 0;
    } else {
        *offset += DIRENTRYSIZE;
    }
    return true;
}

/* Compare filenames with wildcards */
bool
match_filename(const unsigned char *pattern, const unsigned char *filename)
{
    for(int c = 0; c < FILENAMEMAXSIZE; c++) {
        if(pattern[c] == 42) { /* PETSCII * */
            return true;
        }
        if((pattern[c] != 63) && (pattern[c] != filename[c])) { /* PETSCII ? or same character */
            return false;
        }
    }
    return true;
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

