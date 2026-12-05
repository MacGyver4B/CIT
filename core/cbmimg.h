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


/* cbmimg.h: the CBM image formats - geometry, links, BAM, allocation,
   REL index and the directory walk. Shared by CIT and the petSD2 firmware;
   no I/O of its own. */

#ifndef CBMIMG_H
#define CBMIMG_H

#include <ctype.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/*
 * Block access. The core never touches an image directly but asks for a
 * block of 256 bytes by its linear number (lba); write = true if it will
 * change the block. A user of the core keeps at least CBMIMG_MIN_BLOCKS
 * blocks valid at a time: no core function holds more pointers at once.
 *
 * CIT has the whole image in RAM: cbm_img_t is unsigned char and a block
 * is image + lba * 256. Another user (the petSD2 firmware) defines
 * CBMIMG_HANDLE as its own type before including this header and
 * provides cbm_block() itself.
 */
#ifdef CBMIMG_HANDLE
typedef CBMIMG_HANDLE cbm_img_t;
#else
typedef unsigned char cbm_img_t;
#endif
#define CBMIMG_MIN_BLOCKS 4
unsigned char *cbm_block(const cbm_img_t *image, unsigned int lba, bool write);

/* a byte at an offset in the image */
static inline unsigned char *
cbm_byte(const cbm_img_t *image, unsigned long offset, bool write)
{
    return cbm_block(image, (unsigned int)(offset >> 8), write) + (offset & 0xff);
}

#define DIRENTRIESPERBLOCK     8
#define MAXTRACKS              257  /* most tracks of any image, track 0 included (D70: 0-255) */
#define MAXSECTORS             192  /* most sectors per track (D90: 6 heads x 32) */
#define DIRTRACK_D41_D71       18
#define MAXNUMFILES            296  /* files per call (D81 directory: 37 sectors x 8) */
#define DIRENTRYSIZE           32
#define BLOCKSIZE              256
#define BLOCKOVERHEAD          2
#define TRACKLINKOFFSET        0
#define SECTORLINKOFFSET       1
#define FILETYPEOFFSET         2
#define FILETYPEDEL            0
#define FILETYPESEQ            1
#define FILETYPEPRG            2
#define FILETYPEUSR            3
#define FILETYPEREL            4
#define FILETYPECBM            5   /* 1581 partition */
#define FILETYPETRANSWARPMASK  0x100
#define FILETRACKOFFSET        3
#define FILESECTOROFFSET       4
#define FILENAMEOFFSET         5
#define FILENAMEMAXSIZE        16
#define FILENAMEEMPTYCHAR      (' ' | 0x80)
#define BAMMESSAGEOFFSET       0xab
#define BAMMESSAGEMAXSIZE      0x100-BAMMESSAGEOFFSET
#define TRANSWARPSIGNATROFFSLO 21
#define TRANSWARPSIGNATURELO   'T'
#define TRANSWARPSIGNATROFFSHI 22
#define TRANSWARPSIGNATUREHI   'W'
#define DIRDATACHECKSUMOFFSET  23
#define TRANSWARPTRACKOFFSET   24
#define FILECHECKSUMOFFSET     25
#define LOADADDRESSLOOFFSET    26
#define LOADADDRESSHIOFFSET    27
#define ENDADDRESSLOOFFSET     28
#define ENDADDRESSHIOFFSET     29
#define FILEBLOCKSLOOFFSET     30
#define FILEBLOCKSHIOFFSET     31
#define D64NUMBLOCKS           (664 + 19)
#define D64SIZE                (D64NUMBLOCKS * BLOCKSIZE)
#define D64NUMTRACKS           35
#define BAM_OFFSET_SPEED_DOS   0xc0
#define BAM_OFFSET_DOLPHIN_DOS 0xac
#define DIRSLOTEXISTS          0
#define DIRSLOTFOUND           1
#define DIRSLOTNOTFOUND        2
/* error codes for directory */
#define DIR_OK                 0
#define DIR_ILLEGAL_TS         1
#define DIR_CYCLIC_TS          2
typedef enum {
    IMAGE_D64,
    IMAGE_D64_EXTENDED_SPEED_DOS,
    IMAGE_D64_EXTENDED_DOLPHIN_DOS,
    IMAGE_D71,
    IMAGE_D81,
    IMAGE_D80,
    IMAGE_D82,
    IMAGE_D60,                  /* D9060 hard disk (DOS 3.0), 4 heads */
    IMAGE_D90,                  /* D9090 hard disk (DOS 3.0), 6 heads */
    IMAGE_D8280,                /* 8280 8" floppy (DOS 3.0), 2 sides */
    IMAGE_D67,                  /* 2040/3040 (DOS 1) */
    IMAGE_D61,                  /* 8061 8" floppy (HD-DOS), 1 side */
    IMAGE_D62,                  /* 8062 8" floppy (HD-DOS), 2 sides */
    IMAGE_D70,                  /* 8070 hard disk (HD-DOS), 4 surfaces */
    IMAGE_D70_1,                /* 8070 disk images with 1-3 surfaces */
    IMAGE_D70_2,
    IMAGE_D70_3,
    IMAGE_NUM_TYPES
} image_type;


/*
 * Format table: everything that describes the geometry and the layout of an
 * image type lives here. Code that needs such a value asks the table instead
 * of testing the image type.
 *
 * zone[]: sectors per track, valid up to and including last_track. Tracks
 * count from 1. The zones of a double sided image cover both sides.
 */
#define MAXZONES 20

/* the DOS family of a format: what its BAM, header and allocation look like */
typedef enum {
    FAM_CBM,                    /* DOS 1 and 2.x, 1571, 1581: header and BAM on the directory track */
    FAM_DOS30,                  /* DOS 3.0: D9060/D9090, 8280; pointer block and bad sector list on track 0 */
    FAM_HD                      /* HD-DOS: 8061/8062, 8070; volume label on track 0 */
} dos_family;

typedef struct {
    const char *name;           /* image type as shown to the user */
    const char *ext;            /* file name extension of a new image */
    dos_family family;
    int num_tracks;             /* tracks of the whole image (both sides) */
    int sides;                  /* 2: second side starts at num_tracks/2+1 */
    struct {
        int last_track;
        int sectors;
    } zone[MAXZONES];
    int dir_track;              /* track with header, BAM and directory */
    int first_dir_sector;       /* first directory sector on dir_track */
    int dir_interleave;         /* default interleave of directory sectors */
    int header_offset;          /* disk name in the header sector */
    int id_offset;              /* disk id (5 bytes incl. dos type) */
    int id_len;                 /* bytes of the id field, 0 = 5 (HD-DOS: id and DOS volume id, 3) */
    unsigned char dos_type;     /* format byte at offset 2, 0 = not checked */
    int second_bam_track;       /* 1571: BAM of the second side (track 53), 0 = none */
    int file_interleave;        /* DOS sector increment for files (SECINC) */
    int num_bam_blocks;         /* BAM blocks besides the header (dir_track/0) */
    struct {
        int track;
        int sector;
    } bam_block[4];
    const char *default_id;     /* disk id incl. DOS version, hex escapes allowed */
    /* hard disks (DOS 3.0): track 0 is part of the image (0/0 points to
       directory, header and BAM, 0/1 lists the bad sectors); a sector number
       is head * 32 + sector of the head, the BAM has an entry per head */
    bool track0;
    int header_sector;          /* header on dir_track/header_sector */
    /* DOS 3.0: BAM blocks of bam_tracks tracks each (track 0 included), on
       the second track of their range, entries (count + 32 bits per track
       and surface) from bam_offset; the directory track is the last
       resort for files (D9060/D9090, not the 8280); blocks free count the
       directory track (D9060/D9090) */
    int bam_tracks;
    int bam_offset;
    bool dir_last_resort;
    bool free_with_dirtrack;
    bool free_with_track0;      /* blocks free count track 0 (8280) */
    int dos_passes;             /* passes of NXTDS over the disk, 0 = 3 (DOS 1: 2) */
    bool no_rel;                /* the DOS has no REL files (DOS 1) */
    /* sector numbers on disk: surfaces (heads or sides) counted in the
       sector number, the surface in the bits from surface_shift up, the
       sectors of a surface from sector_base; 0/0/0 = the index itself.
       The sectors of a track (zone[]) are those of all surfaces. */
    int surfaces;
    int surface_shift;
    int sector_base;
    bool link_reversed;         /* links stored as sector, track; end: sector $FF */
    bool track0_data;           /* track 0 holds file data besides the system blocks */
} format_t;
extern int dir_error;
/* image.c: format table, geometry, BAM, directory and validation */
const format_t * fmt(image_type type);
int image_type_by_name(const char *name, bool *d40);
const char *image_type_names(void);
bool image_ext_known(const char *path);
int image_type_by_ext(const char *path);
const char *image_ext_legacy(const char *path);   /* LEGACY .d68 */
image_type image_family(image_type type);         /* D60 -> D90, D8280 -> D82 */
unsigned int image_num_tracks(image_type type);
int first_track(image_type type);
int first_data_track(image_type type);
int num_sectors(image_type type, int track);
int max_sectors(image_type type);
unsigned int image_num_blocks(image_type type);
unsigned int image_size(image_type type);
int dirtrack(image_type type);
int first_dir_sector(image_type type);
int side_tracks(image_type type);
typedef struct {
    unsigned char track;
    unsigned char sector;
} ts_block;
int dos_free_blocks(image_type type, const cbm_img_t *image, int track);
int dos_getsec(image_type type, const cbm_img_t *image, int track, int start);
/* rel.c: REL files (data + side sector index) */
#define REL_MAX_INDEX_BLOCKS (1 + 126 * 6)   /* super side sector + side sectors */
bool rel_has_super_side_sector(image_type type);
int rel_index_blocks(image_type type, const cbm_img_t *image, const unsigned char *entry, ts_block *blocks, int max);
const char *rel_check_index(image_type type, const cbm_img_t *image, const unsigned char *entry);
int rel_index_count(image_type type, int data_blocks);
bool rel_pair_get(image_type type, const unsigned char *p, int *track, int *sector);
void rel_write_index(image_type type, const cbm_img_t *image, unsigned char *entry, const ts_block *db, int data_blocks,
                     const ts_block *ss, int nss, ts_block sss, int record_length);
bool dos_first_block(image_type type, const cbm_img_t *image, int *track, int *sector);
bool dos_next_block(image_type type, const cbm_img_t *image, int *track, int *sector, int increment);
bool is_system_block(image_type type, int track, int sector);
void bam_entry(image_type type, int track, int sector, int *count, int *bitmap, int *bit);
int bam_track_free(image_type type, const cbm_img_t *image, int track);
void bam_bit_set(image_type type, const cbm_img_t *image, int track, int sector, bool free);
bool bam_recount(image_type type, const cbm_img_t *image, int track);
int header_sector(image_type type);
bool dos30(image_type type);

int id_len(image_type type);
void shown_id(image_type type, const unsigned char *header, unsigned char *out);
bool hddos(image_type type);
/* hddos.c: HD-DOS (8061/8062, 8070) */
int hd_bam_blocks(image_type type);
bool hd_is_free(image_type type, const cbm_img_t *image, int track, int sector);
void hd_set(image_type type, const cbm_img_t *image, int track, int sector, bool free);
int hd_track_free(image_type type, const cbm_img_t *image, int track);
bool hd_is_system_block(image_type type, int track, int sector);
void hd_format(image_type type, const cbm_img_t *image);
bool hd_first_block(image_type type, const cbm_img_t *image, int *track, int *sector);
bool hd_next_block(image_type type, const cbm_img_t *image, int *track, int *sector);
int hd_next_on_track(image_type type, const cbm_img_t *image, int track, int sector);
void hd_fix_lrc(image_type type, const cbm_img_t *image);
int hd_bad_lrc(image_type type, const cbm_img_t *image);

/* dos30.c: DOS 3.0 (D9060/D9090, 8280) */
int dos30_bam_blocks(image_type type);
void dos30_bam_block(image_type type, int i, int *track, int *sector, int *low, int *high);
void dos30_bam_entry(image_type type, int track, int sector, int *count, int *bitmap, int *bit);
int dos30_track_free(image_type type, const cbm_img_t *image, int track);
bool dos30_is_system_block(image_type type, int track, int sector);
void dos30_format(image_type type, const cbm_img_t *image);
void dos30_set_id(image_type type, const cbm_img_t *image, const unsigned char *id);
bool dos30_first_block(image_type type, const cbm_img_t *image, int *track, int *sector);
bool dos30_next_block(image_type type, const cbm_img_t *image, int *track, int *sector, int increment);
int dos30_next_on_track(image_type type, const cbm_img_t *image, int track, int sector, int increment);
int linear_sector(image_type type, int track, int sector);
int sector_code(image_type type, int track, int sector);
int sector_index(image_type type, int track, int code);
int no_track(image_type type);
bool link_get(image_type type, const unsigned char *block, int *track, int *sector);
bool link_is_end(image_type type, const unsigned char *block);
int link_last(image_type type, const unsigned char *block);
void link_set(image_type type, unsigned char *block, int track, int sector);
void link_set_end(image_type type, unsigned char *block, int last);
void ts_get(image_type type, const unsigned char *p, int *track, int *sector);
void ts_set(image_type type, unsigned char *p, int track, int sector);
int user_block(image_type type, int track, int code);
bool block_valid(image_type type, int track, int sector);
const char *ts_name(image_type type, int track, int sector);
int is_sector_free(image_type type, const cbm_img_t *image, int track, int sector, int numdirblocks, int dir_sector_interleave);
void mark_sector(image_type type, const cbm_img_t *image, int track, int sector, int free);
int get_header_offset(image_type type);
int get_id_offset(image_type type);
bool next_dir_entry(image_type type, const cbm_img_t *image, int *track, int *sector, int *offset, char *blockmap);
bool match_filename(const unsigned char *pattern, const unsigned char *filename);

#define SS_PER_GROUP      6     /* REL: side sectors per group */
#define SS_DATA_BLOCKS    120   /* REL: data blocks per side sector */

/* errors the core cannot handle itself; the user of the core provides
   cbmimg_fatal() (CIT: message and exit, firmware: DOS error) */
#define CBMIMG_ILLEGAL_SECTOR 1
void cbmimg_fatal(int what, int track, int sector);

#endif /* CBMIMG_H */
