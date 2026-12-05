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


/* format.c: format table, geometry, links, BAM and directory walk */

#include "cbmimg.h"

int dir_error = DIR_OK; /* directory has an error */

/* strcasecmp is not in C99 (and not everywhere the core runs) */
static int
cbm_strcasecmp(const char *a, const char *b)
{
    while (*a && tolower((unsigned char)*a) == tolower((unsigned char)*b)) {
        a++;
        b++;
    }
    return tolower((unsigned char)*a) - tolower((unsigned char)*b);
}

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
        .name = "D60", .ext = ".d60", .num_tracks = 152, .sides = 1,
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
    [IMAGE_D70] = {
        .name = "D70", .ext = ".d70", .num_tracks = 255, .sides = 1,
        .zone = {{255, 128}},
        .dir_track = 0, .first_dir_sector = 21, .dir_interleave = 1, .file_interleave = 10,
        .header_offset = 0x03, .id_offset = 0x13, .id_len = 3, .dos_type = 0x01,
        .default_id = "003",
        .track0 = true, .track0_data = true, .link_reversed = true, .header_sector = 1,
        .surfaces = 4, .surface_shift = 6,
        .family = FAM_HD, .free_with_dirtrack = true, .free_with_track0 = true
    },
    [IMAGE_D70_1] = {
        .name = "D70 (1 surface)", .ext = ".d70", .num_tracks = 255, .sides = 1,
        .zone = {{255, 32}},
        .dir_track = 0, .first_dir_sector = 8, .dir_interleave = 1, .file_interleave = 10,
        .header_offset = 0x03, .id_offset = 0x13, .id_len = 3, .dos_type = 0x01,
        .default_id = "003",
        .track0 = true, .track0_data = true, .link_reversed = true, .header_sector = 1,
        .surfaces = 1, .surface_shift = 6,
        .family = FAM_HD, .free_with_dirtrack = true, .free_with_track0 = true
    },
    [IMAGE_D70_2] = {
        .name = "D70 (2 surfaces)", .ext = ".d70", .num_tracks = 255, .sides = 1,
        .zone = {{255, 64}},
        .dir_track = 0, .first_dir_sector = 12, .dir_interleave = 1, .file_interleave = 10,
        .header_offset = 0x03, .id_offset = 0x13, .id_len = 3, .dos_type = 0x01,
        .default_id = "003",
        .track0 = true, .track0_data = true, .link_reversed = true, .header_sector = 1,
        .surfaces = 2, .surface_shift = 6,
        .family = FAM_HD, .free_with_dirtrack = true, .free_with_track0 = true
    },
    [IMAGE_D70_3] = {
        .name = "D70 (3 surfaces)", .ext = ".d70", .num_tracks = 255, .sides = 1,
        .zone = {{255, 96}},
        .dir_track = 0, .first_dir_sector = 16, .dir_interleave = 1, .file_interleave = 10,
        .header_offset = 0x03, .id_offset = 0x13, .id_len = 3, .dos_type = 0x01,
        .default_id = "003",
        .track0 = true, .track0_data = true, .link_reversed = true, .header_sector = 1,
        .surfaces = 3, .surface_shift = 6,
        .family = FAM_HD, .free_with_dirtrack = true, .free_with_track0 = true
    },
    [IMAGE_D8280] = {
        .name = "D83", .ext = ".d83", .num_tracks = 76, .sides = 1,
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

/* --image-type: CBM model numbers (D9060/D9090 with their D) and the image
   types (Stefan, 5.12.2026): d83 = 8280 (.d83), d60 = D9060 (.d60), d70 =
   8070 (.d70, formerly .d68); an 8280 in a .d82 and a D9060 in a .d90 are
   still recognised by their size */
static const struct {
    const char *name;
    image_type type;
    bool d40;
} type_names[] = {
    { "2040", IMAGE_D67, false }, { "3040", IMAGE_D67, false }, { "d67", IMAGE_D67, false },
    { "2031", IMAGE_D64, true }, { "4040", IMAGE_D64, true },
    { "1540", IMAGE_D64, false }, { "1541", IMAGE_D64, false }, { "1570", IMAGE_D64, false },
    { "1571", IMAGE_D71, false }, { "1581", IMAGE_D81, false }, { "8050", IMAGE_D80, false },
    { "8250", IMAGE_D82, false }, { "1001", IMAGE_D82, false }, { "sfd1001", IMAGE_D82, false },
    { "8280", IMAGE_D8280, false }, { "8061", IMAGE_D61, false }, { "8062", IMAGE_D62, false },
    { "8070", IMAGE_D70, false }, { "d61", IMAGE_D61, false }, { "d62", IMAGE_D62, false },
    { "d70", IMAGE_D70, false }, { "d83", IMAGE_D8280, false },
    { "d9060", IMAGE_D60, false }, { "d9090", IMAGE_D90, false },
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
        if (cbm_strcasecmp(name, type_names[i].name) == 0) {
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
        { ".d82", IMAGE_D82 }, { ".d83", IMAGE_D8280 }, { ".d90", IMAGE_D90 },
        { ".d60", IMAGE_D60 }, { ".d67", IMAGE_D67 },
        { ".d61", IMAGE_D61 }, { ".d62", IMAGE_D62 }, { ".d70", IMAGE_D70 },
        /* LEGACY (name before 5.12.2026), only read, never written: see
           image_ext_legacy() */
        { ".d68", IMAGE_D70 },
    };
    for (size_t i = 0; i < sizeof exts / sizeof exts[0]; i++) {
        if (cbm_strcasecmp(ext, exts[i].ext) == 0) {
            return exts[i].type;
        }
    }
    return -1;
}

/* LEGACY extensions: the current extension for an old one, NULL if the
   extension is current. .d68 (8070) is .d70. (A D9060 in a .d90 or an 8280
   in a .d82 is recognised by its size, see image_family().) */
const char *
image_ext_legacy(const char *path)
{
    size_t l = strlen(path);
    if (l >= 4 && cbm_strcasecmp(path + l - 4, ".d68") == 0) {
        return ".d70";
    }
    return NULL;
}

/* Formats that share a file name extension in older images (VICE before
   5.12.2026): an existing .d90 can be a D9060, a .d82 an 8280 (and the
   other way round); the size decides. Returns the family, the type itself
   for all others. */
image_type
image_family(image_type type)
{
    switch (type) {
    case IMAGE_D60:
        return IMAGE_D90;
    case IMAGE_D8280:
        return IMAGE_D82;
    default:
        return type;
    }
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
bam_track_free(image_type type, const cbm_img_t *image, int track)
{
    int count, bitmap, bit;
    if (dos30(type)) {
        return dos30_track_free(type, image, track);
    }
    if (hddos(type)) {
        return hd_track_free(type, image, track);
    }
    bam_entry(type, track, 0, &count, &bitmap, &bit);
    return *cbm_byte(image, count, false);
}

/* sets the BAM bit of a block, leaves the free counts alone (see bam_recount) */
void
bam_bit_set(image_type type, const cbm_img_t *image, int track, int sector, bool free)
{
    if (hddos(type)) {
        hd_set(type, image, track, sector, free);
        return;
    }
    int count, bitmap, bit;
    bam_entry(type, track, sector, &count, &bitmap, &bit);
    if (free) {
        *cbm_byte(image, bitmap + (bit >> 3), true) |= 1 << (bit & 7);
    } else {
        *cbm_byte(image, bitmap + (bit >> 3), true) &= ~(1 << (bit & 7));
    }
}

/* the free counts of a track from its bits; true if one changed (HD-DOS
   has no counts) */
bool
bam_recount(image_type type, const cbm_img_t *image, int track)
{
    if (hddos(type)) {
        return false;
    }
    int before = bam_track_free(type, image, track);
    int count, bitmap, bit;
    for (int s = 0; s < num_sectors(type, track); s++) {
        bam_entry(type, track, s, &count, &bitmap, &bit);
        *cbm_byte(image, count, true) = 0;
    }
    for (int s = 0; s < num_sectors(type, track); s++) {
        bam_entry(type, track, s, &count, &bitmap, &bit);
        if ((*cbm_byte(image, bitmap + (bit >> 3), false) >> (bit & 7)) & 1) {
            (*cbm_byte(image, count, true))++;
        }
    }
    return bam_track_free(type, image, track) != before;
}

/* Checks if a given sector is marked as free in the BAM and also not used by directory */
int
is_sector_free(image_type type, const cbm_img_t *image, int track, int sector, int numdirblocks, int dir_sector_interleave)
{
    const unsigned char* bitmap;

    if (sector < 0) {
        cbmimg_fatal(CBMIMG_ILLEGAL_SECTOR, track, sector);
        return 0;
    }

    int count_offset, bitmap_offset, bitnr;
    bool free_in_bam;
    if (hddos(type)) {
        free_in_bam = hd_is_free(type, image, track, sector);
    } else {
        bam_entry(type, track, sector, &count_offset, &bitmap_offset, &bitnr);
        bitmap = cbm_byte(image, bitmap_offset, false);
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
mark_sector(image_type type, const cbm_img_t *image, int track, int sector, int free)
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
        unsigned char* count = cbm_byte(image, count_offset, true);
        unsigned char* bitmap = cbm_byte(image, bitmap_offset, true);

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


/* Sets image offset to the next DIR entry, returns false when the DIR end was reached */
bool
next_dir_entry(image_type type, const cbm_img_t *image, int *track, int *sector, int *offset, char *blockmap)
{
    int b = linear_sector(type, *track, *sector); /* assuming here that the given t/s is valid */
    blockmap[b] = 1;
    if (*offset % BLOCKSIZE == 7 * DIRENTRYSIZE) {
        /* last entry in sector */
        int next_track, next_sector;
        if (!link_get(type, cbm_block(image, b, false), &next_track, &next_sector)) {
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

