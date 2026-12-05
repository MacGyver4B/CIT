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

/* cit.c: command line, writing and listing files */

#include "cit.h"

static const char *filetypename_uc[] = {
    "DEL", "SEQ", "PRG", "USR", "REL", "CBM", "???", "???",
    "???", "???", "???", "???", "???", "???", "???", "???"
};

static const char *filetypename_lc[] = {
    "del", "seq", "prg", "usr", "rel", "cbm", "???", "???",
    "???", "???", "???", "???", "???", "???", "???", "???"
};

static const char *dir_error_string[] = {
    "no error", "illegal track or sector in directory sector chain", "cycle in directory sector chain"
};

int quiet           = 0;      /* global quiet flag */
int verbose         = 0;      /* global verbose flag */
int num_files       = 0;      /* number of files to be written provided by the user */
int max_hash_length = 16;     /* number of bytes of the filenames to calculate the hash over */
int unicode         = 0;      /* which unicode mapping to use: 0 = none, 1 = upper case, 2 = lower case */
int modified        = 0;      /* image needs to be written */


/* Prints the command line help */
static void
usage(void)
{
    printf("\n*** This is CIT (Commodore Image Tools) version " VERSION " built on " __DATE__ " ***\n");
    printf("*** based on cc1541 4.2 by JackAsser, Krill, Claus and Bjoern Esser ***\n\n");
    printf("Usage: cit [options] image.[d64|d67|d71|d81|d80|d82|d83|d90|d60|d61|d62|d70]\n\n");
    printf("Disk Related:\n");
    printf("============\n");
    printf("-n diskname   Disk name, default='cit'.\n");
    printf("-i id         Disk ID, default='00 2a'.\n");
    printf("-D type       Image type (--image-type), the model number of the drive;\n");
    printf("              overrides the file name extension, a new file name without\n");
    printf("              extension gets that of the drive:\n");
    printf("              2040, 3040   D67 (DOS 1)\n");
    printf("              2031, 4040   D64 without Transwarp, 35 tracks (also d40)\n");
    printf("              1541         D64 (also d41, d64; default for .d64)\n");
    printf("              1571 D71, 1581 D81, 8050 D80, 8250 and 1001 D82\n");
    printf("              8280         D83 (also d83; DOS 3.0, 2 x 26 sectors)\n");
    printf("              8061, 8062   D61, D62 (HD-DOS 8\" floppy)\n");
    printf("              8070         D70 (also d70; HD-DOS hard disk, 4 surfaces;\n");
    printf("                           .d68 files are still read)\n");
    printf("              D9060 D60, D9090 D90 (also d60, d90)\n");
    printf("              .d70 (1-4 surfaces) stands for more than one: an existing\n");
    printf("              image tells by its size. Older images: a D9060 in a .d90,\n");
    printf("              an 8280 in a .d82 and .d68 files are still read.\n");
    printf("--convert src Copy all files of an image or a folder; the source is only read.\n");
    printf("              image -> new image: laid out anew (also another format),\n");
    printf("                       disk name and id of the source unless -n/-i\n");
    printf("              image -> existing image: files are added\n");
    printf("              image -> folder: x00 files (P00/S00/U00/R00), numbered\n");
    printf("                       in directory order\n");
    printf("              folder -> image: x00 files with their name and type,\n");
    printf("                       other files as PRG, in file name order\n");
    printf("              A new target is a folder unless it has an image extension\n");
    printf("              or -D is given. Not copied (with a warning): REL files into\n");
    printf("              images, GEOS files, used blocks of no file, error tables.\n");
    printf("--layout name Blocks of the files matching name in chain order (wildcards\n");
    printf("              as -X); REL files with super side sector and side sectors.\n");
    printf("--block t/s   Hex dump of block t/s.\n");
    printf("--poke t/s:offset=value[,value...]  Set bytes of block t/s. Numbers are\n");
    printf("              decimal, or hex with 0x or $ in front. Several --block and\n");
    printf("              --poke are done in the order given.\n");
    printf("--json        The image as JSON: format, header, blocks free, every entry\n");
    printf("              (type, size, crc32, blocks), free blocks per track.\n");
    printf("--check       Report everything that is wrong: problems (data at risk),\n");
    printf("              repairable things, notes. Exit code 0 clean, 1 repairable,\n");
    printf("              2 problems. -V is the same check.\n");
    printf("--8070-system Write the system files ASTERISK (loader for LOAD\"*\") and COPY\n");
    printf("              (overlay the COPY of the 8070 loads) into the first two directory\n");
    printf("              slots of an existing D70; a new D70 always gets them.\n");
    printf("--repair      Repair like a VALIDATE of the drive: bad links, loops and\n");
    printf("              cross-linked chains are cut (0/$FF), unclosed files closed if\n");
    printf("              complete (else deleted), REL files rebuilt from their good\n");
    printf("              chain (both broken: data USR, side sectors DEL), then the BAM\n");
    printf("              made anew (also entries at 0/0, separators on D80/D82, header\n");
    printf("              bytes). The same rules as V of NODISKEMU-pico.\n");
    printf("--forensic    --repair, and chains of blocks allocated in the BAM but used\n");
    printf("              by no file are kept as DEL entries lost.1, lost.2 ...\n");
    printf("--diff other  Compare with another image: header, directory, file contents\n");
    printf("              and layout, BAM, used blocks (free blocks and the buffer rest\n");
    printf("              behind a file end are ignored). Exit code 1 if they differ.\n");
    printf("--sums        Checksums of every file (REL: the data): CRC32, CRC-16 (XMODEM,\n");
    printf("              CCITT-FALSE, ARC), XOR, CBM ROM sum, sums, MD5, SHA-1. \"cit --sums\n");
    printf("              file...\" takes any files (PRG, ROM dumps); images also list\n");
    printf("              their files.\n");
    printf("              The tools only read the image (--poke changes it); without\n");
    printf("              anything else to do, cit stops after them.\n");
    printf("--config file Settings file instead of cit.ini (next to the program, or\n");
    printf("              %%APPDATA%%\\cit, ~/.config/cit): basic.tokens, osfmount,\n");
    printf("              sd.letter, alloc.*, disk.name, text.*, csv.sep, seq.*,\n");
    printf("              rel.00; the command line wins.\n");
    printf("--rename n name  New name for entry n (number as in --json); #xx for\n");
    printf("              any PETSCII byte, as with -f. Done first, before --dirmove\n");
    printf("              and --delete, so n is the number of the image as it was.\n");
    printf("--dirmove n m Move entry n to position m, the entries in between move\n");
    printf("              up or down; several are done in the order given, each on\n");
    printf("              the directory as the one before left it.\n");
    printf("--dirpos name n  Swap the directory entry of name with entry n (1: the \"*\"\n");
    printf("              file); for new files with --alloc auto, n = 1 also places\n");
    printf("              the file next to the directory track.\n");
    printf("--alloc mode  Block allocation:\n");
    printf("              cc1541  from track 1 upwards (default for D41 and with\n");
    printf("                      Transwarp or the placement options below)\n");
    printf("              dos     as the drive: from the directory track outwards\n");
    printf("              auto    first file next to the directory track, large files\n");
    printf("                      on whole tracks from the outside, small files into\n");
    printf("                      the best fitting gap; dos and auto use the sector\n");
    printf("                      increment of the drive's DOS\n");
    printf("              Other default: dos to add to an existing image, auto for\n");
    printf("              a new one.\n");
    printf("-4            Use tracks 35-40 with SPEED DOS BAM formatting.\n");
    printf("-5            Use tracks 35-40 with DOLPHIN DOS BAM formatting.\n");
    printf("-d track      Maintain a shadow directory (copy of the actual directory without\n");
    printf("              a valid BAM).\n");
    printf("-g filename   Write additional g64 output file with given name.\n");
    printf("-H message    Hidden BAM message. Only for D64 (up to 85 chars) or SPEED DOS\n");
    printf("              (up to 20 chars).\n");
    printf("-p t,s,o,file Write binary patch from file to track t, sector s, offset o.\n");
    printf("-V            Validate: alone the same as --check (report, exit code 0/1/2);\n");
    printf("              with changes (-w, --delete ...) the report, and nothing is\n");
    printf("              written unless --check finds nothing.\n\n");
    printf("File Related:\n");
    printf("============\n");
    printf("-w localname  Write local file to disk, if filename is not set then the\n");
    printf("              local name is used. After file written, the filename is unset.\n");
    printf("-f filename   Use filename as name when writing next file, use prefix # to\n");
    printf("              include arbitrary PETSCII characters (e.g. -f \"start#a0,8,1\").\n");
    printf("-T filetype   Filetype for next file, allowed parameters are PRG, SEQ, USR, REL\n");
    printf("              and DEL, or a decimal number between 0 and 255. Default is PRG.\n");
    printf("-P            Set write protect flag for next file.\n");
    printf("-O            Set open flag for next file.\n");
    printf("-B numblocks  Write the given value as file size in blocks to the directory for\n");
    printf("              the next file. Not applicable for Transwarp files.\n");
    printf("-L            Add dir entry without writing file, requires a filename given\n");
    printf("              with -f. A closed entry points to the header (a VALIDATE of\n");
    printf("              the drive stops at 0/0), an open one (-O) to 0/0; on D80/D82\n");
    printf("              (DOS 2.7) a closed one gets a block of its own, shown as 1.\n");
    printf("              Separator line: -f with the name, -T DEL -L (-N for another).\n");
    printf("-l filename   Write loop file (an additional dir entry) to existing file to\n");
    printf("              disk. Wildcards * and ? are supported. Set filename with -f.\n");
    printf("-N            Force creation of a new directory entry, even if a file with the\n");
    printf("              same name exists already.\n");
    printf("-o            Do not overwrite if file with same name exists already.\n");
    printf("--delete name Delete files as the drive does (wildcards as -X): the entry\n");
    printf("              is scratched, its blocks freed, the data stays (-R can bring\n");
    printf("              it back). Blocks shared with other entries stay used.\n");
    printf("--delete-entry n  The same for entry n (number as in --json, --check).\n");
    printf("-X filename   Extract file from disk image. Wildcards * and ? are supported.\n");
    printf("-XA filename  Extract with conversion: BASIC as listing (see --basic), SEQ as\n");
    printf("              text, REL as CSV; only where the way back gives the same\n");
    printf("              bytes, else as -X. -w and --convert take these files back\n");
    printf("              (-T before -w switches that off).\n");
    printf("--seq mode    SEQ for -XA: auto (default), raw, ascii, utf8.\n");
    printf("--seq-00 x    $00 in SEQ text: eol (line end instead of CR) or a text\n");
    printf("              like \"|\" or \"{EOR}\" (default {0x00}).\n");
    printf("--rel-00 x    $00 in REL records: sep (field separator instead of CR) or\n");
    printf("              a text.\n");
    printf("--csv-sep c   CSV separator, default ; (or tab).\n");
    printf("--charset cs  lower (default) or upper character set for text.\n");
    printf("--crlf --lf --cr  Line end of text (default: that of the system).\n\n");
    printf("Track/Sector Control:\n");
    printf("====================\n");
    printf("-S value      Default sector interleave, default=10. Not applicable for D81.\n");
    printf("-s value      Next file sector interleave, valid after each file.\n");
    printf("              The interleave value falls back to the default value set by -S\n");
    printf("              after the first sector of the next file. Not applicable for D81\n");
    printf("              or Transwarp files.\n");
    printf("-e            Start next file on an empty track (default start sector is\n");
    printf("              current sector plus interleave).\n");
    printf("-E            Try to fit file on a single track.\n");
    printf("-r track      Restrict next file blocks to the specified track or higher.\n");
    printf("-b sector     Set next file beginning sector to the specified value.\n");
    printf("              Not applicable for D81 or Transwarp files.\n");
    printf("-F value      Next file first sector on a new track (default=0).\n");
    printf("              Any negative value assumes aligned tracks and uses current\n");
    printf("              sector + interleave - value. After each file, the value falls\n");
    printf("              back to the default. Not applicable for D81.\n");
    printf("-t            Use directory track to also store files (makes -x useless)\n");
    printf("              (default no).\n");
    printf("-u numblocks  When using -t, amount of dir blocks to leave free (default=2).\n");
    printf("-x            Don't split files over directory track hole (default split files).\n");
    printf("-c            Save next file cluster-optimized (d71 only).\n\n");
    printf("Fastloader Specific:\n");
    printf("===================\n");
    printf("-M numchars   Hash computation maximum filename length, this must\n");
    printf("              match loader option FILENAME_MAXLENGTH in Krill's loader.\n");
    printf("              Default is 16.\n");
    printf("-m            Ignore filename hash collisions, without this switch a collision\n");
    printf("              results in an error.\n");
    printf("-W localname  Like -w, but encode file in Transwarp format.\n");
    printf("              Provide Transwarp bootfile as last file using\n");
    printf("              \"-f 'transwarp vX.YZ' -w 'transwarp vX.YZ.prg'\"\n");
    printf("-A value      Select allocation strategy for Transwarp files (default 1).\n");
    printf("              0: allocate in the order given on the commandline.\n");
    printf("              1: save disk space by reordering transwarp files.\n");
    printf("-K key        Set an encryption key for Transwarp files, a string of up to 29\n");
    printf("              characters.\n\n");
    printf("BASIC (on its own, not with an image):\n");
    printf("=====================================\n");
    printf("--basic list prog.prg [version]      Listing of a BASIC program.\n");
    printf("--basic crunch prog.bas out.prg [load address hex] [version]\n");
    printf("                                     Listing back to a program.\n");
    printf("--basic versions                     The known BASIC versions.\n\n");
    printf("FAT images of SD cards and USB sticks (on their own):\n");
    printf("====================================================\n");
    printf("--sd-new image size [label]   New image, size e.g. 64M, 2G (up to 32G).\n");
    printf("--sd-info image / --sd-dir image [folder]\n");
    printf("--sd-put image [--to folder] file|folder...\n");
    printf("--sd-get image [--to folder] [--clean [--yes] [--force]] path...\n");
    printf("--sd-del image path... / --sd-mkdir image folder...\n");
    printf("--sd-mount image [X:] / --sd-unmount X:   (Windows, OSFMount)\n");
    printf("--sd-list / --sd-read drive image / --sd-write image drive [--yes]\n");
    printf("                              Real cards and sticks (removable only).\n\n");
    printf("Miscellaneous:\n");
    printf("=============\n");
    printf("-h            Print this command line help.\n");
    printf("Long names:   --help -h, --write -w, --extract -X, --export -XA,\n");
    printf("              --file-name -f, --type -T, --disk-name -n, --disk-id -i,\n");
    printf("              --image-type -D, --validate -V, --verbose -v, --quiet -q,\n");
    printf("              --restore -R\n");
    printf("-v            Be verbose.\n");
    printf("-q            Be quiet.\n");
    printf("-U mapping    Print PETSCII as Unicode (requires Unicode 13.0 font, e.g.\n");
    printf("              UNSCII). Use mapping 0 for ASCII output, 1 for upper case, 2 for\n");
    printf("              lower case, default is 0.\n");
    printf("-R level      Try to restore deleted and formatted files.\n");
    printf("              level 0: Only restore dir entries without touching any t/s links.\n");
    printf("              level 1: Fix dir entries for files with valid t/s chains.\n");
    printf("              level 2: Also add wild sector chains with valid t/s chains.\n");
    printf("              level 3: Also fix dir entries with invalid t/s chains.\n");
    printf("              level 4: Also add and fix wild invalid t/s chains.\n");
    printf("              level 5: Also add reasonable wild single blocks.\n");
    printf("-a            Print command line options that would create the same directory as\n");
    printf("              the one in the given image (for directory art import).\n");
    printf("\n");
    printf("Project page: https://github.com/MacGyver4B/CIT\n");
    printf("\n");

    exit(-1);
}

/* Returns a pointer to the filename in a path */
static const unsigned char*
basename(const unsigned char* path)
{
    const unsigned char* name;
    (name = (unsigned char*)strrchr((char *)path, FILESEPARATOR)) ? ++name : (name = path);
    return name;
}

/* Deletes a file from disk and BAM, but leaves the directory entry */
static void
wipe_file(image_type type, unsigned char* image, imagefile* file)
{
    int b = linear_sector(type, file->direntrytrack, file->direntrysector) * BLOCKSIZE + file->direntryoffset;

    if (is_transwarp_file(image, b)) {
        int start_track;
        int end_track;
        int low_track;
        int high_track;
        int filesize = transwarp_stat(type, image, b, &start_track, &end_track, &low_track, &high_track);
        if (filesize <= 0) {
            fprintf(stderr, "ERROR: Cannot overwrite Transwarp file ");
            print_filename(stderr, file->pfilename);
            fprintf(stderr, "\n");

            exit(-1);
        }

        for (int track = low_track; track <= high_track; ++track) {
            for (int sector = 0; sector < num_sectors(type, track); ++sector) {
                int block_offset = linear_sector(type, track, sector) * BLOCKSIZE;
                memset(image + block_offset, 0, BLOCKSIZE);
                mark_sector(type, image, track, sector, 1 /* free */);
            }
        }

        return;
    }

    if (fmt(type)->family == FAM_CBM && image[b + FILESECTOROFFSET] >= 0x80) {
        return; /* loop file (cc1541) */
    }
    int track, sector;
    ts_get(type, image + b + FILETRACKOFFSET, &track, &sector);

    if ((image[b + FILETYPEOFFSET] & 7) == FILETYPEREL) {
        /* a REL file: its index (side sectors) goes with it */
        ts_block index[REL_MAX_INDEX_BLOCKS];
        int n = rel_index_blocks(type, image, image + b, index, REL_MAX_INDEX_BLOCKS);
        for (int i = 0; i < n; i++) {
            memset(image + linear_sector(type, index[i].track, index[i].sector) * BLOCKSIZE, 0, BLOCKSIZE);
            mark_sector(type, image, index[i].track, index[i].sector, 1 /* free */);
        }
        image[b + 0x15] = 0;
        image[b + 0x16] = 0;
        image[b + 0x17] = 0;
    }

    while (track != no_track(type)) {
        int lb = linear_sector(type, track, sector);
        if (lb < 0) {
            break;
        }
        int block_offset = lb * BLOCKSIZE;
        int next_track, next_sector;
        link_get(type, image + block_offset, &next_track, &next_sector);
        memset(image + block_offset, 0, BLOCKSIZE); /* this also fixes any cyclic t/s chain */
        mark_sector(type, image, track, sector, 1 /* free */);
        track = next_track;
        sector = next_sector;
    }
}

/* Adds the specified new entries to the directory */
static void
create_dir_entries(image_type type, unsigned char* image, imagefile* files, int num_files, int dir_sector_interleave, unsigned int shadowdirtrack, int nooverwrite)
{
    /* this does not check for uniqueness of filenames */

    int num_overwritten_files = 0;

    if (verbose && num_files > 0) {
        printf("\nCreating dir entries:\n");
    }

    for (int i = 0; i < num_files; i++) {
        /* find or create slot */
        imagefile *file = files + i;

        if (verbose) {
            printf("  ");
            print_dirfilename(file->pfilename);
        }

        if(file->force_new) {
            new_dir_slot(type, image, dir_sector_interleave, shadowdirtrack, &file->direntryindex, &file->direntrytrack, &file->direntrysector, &file->direntryoffset, files);
        } else if (find_dir_slot(type, image, file->pfilename, dir_sector_interleave, shadowdirtrack, &file->direntryindex, &file->direntrytrack, &file->direntrysector, &file->direntryoffset, files)) {
            if (nooverwrite) {
                fprintf(stderr, "ERROR: Filename exists on disk image already and -o was set\n");
                exit(-1);
            }

            wipe_file(type, image, file);
            num_overwritten_files++;
        }

        int file_entry_offset = linear_sector(type, file->direntrytrack, file->direntrysector) * BLOCKSIZE + file->direntryoffset;
        image[file_entry_offset + FILETYPEOFFSET] = file->filetype & 0xff;
        if (verbose && (file->filetype & FILETYPETRANSWARPMASK)) {
            printf(" [Transwarp]");
        }
        memcpy(image + file_entry_offset + FILENAMEOFFSET, file->pfilename, FILENAMEMAXSIZE);

        if (is_transwarp_bootfile(image, file_entry_offset)) {
            if (file->filetype & FILETYPETRANSWARPMASK) {
                if (verbose) {
                    printf("\n");
                }

                fprintf(stderr, "ERROR: Attempt to write Transwarp bootfile as Transwarp file\n");

                exit(-1);
            }

            file->transwarp_boot = true;
            if (verbose) {
                printf(" [Transwarp bootfile]");
            }

            if (i != 0) {
                // allocate Transwarp bootfile first
                if (files[0].transwarp_boot) {
                    if (verbose) {
                        printf("\n");
                    }

                    fprintf(stderr, "ERROR: Multiple Transwarp bootfiles\n");
                    exit(-1);
                }

                imagefile transwarp_bootfile = *file;
                for (int j = i; j > 0; --j) {
                    files[j] = files[j - 1];
                }
                files[0] = transwarp_bootfile;
                file = files;
            }
        }

        if (shadowdirtrack > 0) {
            file_entry_offset = linear_sector(type, shadowdirtrack, file->direntrysector) * BLOCKSIZE + file->direntryoffset;
            image[file_entry_offset + FILETYPEOFFSET] = file->filetype;
            memcpy(image + file_entry_offset + FILENAMEOFFSET, file->pfilename, FILENAMEMAXSIZE);
        }

        if (verbose) {
            printf("\n");
        }
    }

    if (!quiet && (num_overwritten_files > 0)) {
        printf("%d out of %d files exist and will be overwritten\n", num_overwritten_files, num_files);
    }
}

/* Prints the allocated tracks and sectors for every file */
static void
print_file_allocation(image_type type, const unsigned char* image, imagefile* files, int num_files)
{
    if (num_files <= 0) {
        imagefile existing_files[144];
        memset(existing_files, 0, sizeof existing_files);

        int t = dirtrack(type);
        int s = first_dir_sector(type);
        int o = 0;
        char *blockmap = calloc(image_num_blocks(type), sizeof(char));
        if(blockmap == NULL) {
            fprintf(stderr, "ERROR: Memory allocation error\n");
            exit(-1);
        }

        do {
            int b = linear_sector(type, t, s) * BLOCKSIZE + o;
            int filetype = image[b + FILETYPEOFFSET] & 0xf;
            switch (filetype) {
            case FILETYPEPRG: {
                int track, sector;
                ts_get(type, image + b + FILETRACKOFFSET, &track, &sector);
                int numsectors = image[b + FILEBLOCKSLOOFFSET] + 256 * image[b + FILEBLOCKSHIOFFSET];
                const unsigned char *filename = image + b + FILENAMEOFFSET;
                b = linear_sector(type, track, sector);
                if (b >= 0) {
                    memcpy(existing_files[num_files].pfilename, filename, FILENAMEMAXSIZE);
                    existing_files[num_files].track = track;
                    existing_files[num_files].sector = sector;
                    existing_files[num_files].direntryindex = num_files;
                    existing_files[num_files].direntrytrack = t;
                    existing_files[num_files].direntrysector = s;
                    existing_files[num_files].direntryoffset = o;
                    existing_files[num_files].nrSectors = numsectors;

                    if (is_transwarp_file(image, b)) {
                        existing_files[num_files].filetype = filetype | FILETYPETRANSWARPMASK;
                        existing_files[num_files].sectorInterleave = 1;

                        int start_track;
                        int end_track;
                        int low_track;
                        int high_track;
                        int filesize = transwarp_stat(type, image, b, &start_track, &end_track, &low_track, &high_track);

                        existing_files[num_files].size = filesize;

                        existing_files[num_files].track = start_track;
                        existing_files[num_files].last_track = end_track;

                        ++num_files;

                        break;
                    }

                    while (true) {
                        b = linear_sector(type, track, sector);
                        if(b < 0) {
                            break; /* TODO: print info about illegal t/s */
                        }
                        int offset = b * BLOCKSIZE;
                        int next_track, next_sector;
                        link_get(type, image + offset, &next_track, &next_sector);
                        if ((track == no_track(type)) || (next_track == no_track(type))) {
                            break;
                        }
                        if ((track == next_track) && (next_sector > sector)) {
                            existing_files[num_files].sectorInterleave = next_sector - sector;
                            break;
                        }
                        track = next_track;
                        sector = next_sector;
                    }

                    ++num_files;

                    break;
                }
            }

            default:
                break;
            }
        } while (next_dir_entry(type, image, &t, &s, &o, blockmap));
        free(blockmap);
        files = existing_files;
    }

    if(num_files > 0) {
        printf("\nFile allocation:\n");
    }

    for (int i = 0; i < num_files; i++) {
        printf("%02d/%02d %3d (0x%02x 0x%02x:0x%02x) ", files[i].track, files[i].sector, files[i].nrSectors & 0xffff,
               files[i].direntryindex, files[i].direntrysector, files[i].direntryoffset);
        if (files[i].alocalname) {
            printf("\"%s\" => ", files[i].alocalname);
        }
        print_filename(stdout, files[i].pfilename);
        printf(" (SL: %d)", files[i].sectorInterleave);

        if (files[i].loop_file && (files[i].sectorInterleave != 0)) {

            continue;
        }

        if (files[i].filetype & FILETYPETRANSWARPMASK) {
            int transwarp_blocks;
            int nonredundant_blocks;
            int redundant_blocks;
            int nonredundant_blocks_on_last_track;
            int spare_bytes = transwarp_size(type, files[i].track, files[i].last_track, files[i].size, &transwarp_blocks, &nonredundant_blocks, &redundant_blocks, &nonredundant_blocks_on_last_track);

            int num_blocks = 0;
            int filesize = files[i].size + 2;
            while (filesize > 0) {
                ++num_blocks;
                filesize -= 254;
            }

            printf("\n          Transwarp: %d total/%d actual (%d standard) blocks, tracks %d-%d, %d used and %d redundant block%s on last track, 0x%x spare bytes in last block, size 0x%x\n",
                   transwarp_blocks, nonredundant_blocks, num_blocks,
                   (files[i].track < files[i].last_track) ? files[i].track : files[i].last_track,
                   (files[i].track >= files[i].last_track) ? files[i].track : files[i].last_track,
                   nonredundant_blocks_on_last_track, redundant_blocks, (redundant_blocks == 1) ? "" : "s",
                   spare_bytes, files[i].size);

            continue;
        }

        int track = files[i].track;
        int sector = files[i].sector;

        bool firsttrack = true;
        int firstsector = sector;
        bool fileblocks[MAXSECTORS];
        memset(fileblocks, 0, sizeof fileblocks);
        fileblocks[sector] = true;

        int j = 0;
        while (track != no_track(type)) {
            if (j == 0) {
                printf("\n          ");
            }
            printf("%02d/%02d", track, sector_code(type, track, sector));
            int b = linear_sector(type, track, sector);
            if(b < 0) {
                break; /* TODO: print info about illegal t/s link? */
            }
            int offset = b * BLOCKSIZE;
            int next_track, next_sector;
            link_get(type, image + offset, &next_track, &next_sector);
            bool more = next_track != no_track(type);
            if ((track != next_track) && more) {
                /* track change */
                if (next_sector != 0) {
                    /* interleave violation */
                    printf("!-");
                } else {
                    printf(" -");
                }
            } else if ((next_sector < sector) && more) {
                /* sector wrap */
                int expected_next_sector = ((sector + abs(files[i].sectorInterleave)) % num_sectors(type, track));
                bool on_nonempty_firsttrack = (expected_next_sector < next_sector) && firsttrack && (firstsector != 0);
                if ((expected_next_sector != next_sector) && (!on_nonempty_firsttrack)) {
                    while ((expected_next_sector < next_sector) && fileblocks[expected_next_sector]) {
                        ++expected_next_sector;
                    }
                    if (expected_next_sector != next_sector) {
                        /* interleave violation */
                        printf("!.");
                    } else {
                        printf(" .");
                    }
                } else {
                    printf(" .");
                }
            } else if (((next_sector - sector) != abs(files[i].sectorInterleave)) && more) {
                /* interleave violation */
                printf(" !");
            } else {
                printf("  ");
            }

            if (track != next_track) {
                memset(fileblocks, 0, sizeof fileblocks);
                firsttrack = false;
            }
            track = next_track;
            sector = next_sector;
            if (more && sector < MAXSECTORS) {
                fileblocks[sector] = true;
            }

            j++;
            if (j == 10) {
                j = 0;
            }
        }
        printf("\n");
    }
    printf("\n");
}


static void
assign_blocktags(image_type type, const unsigned char *image, int(*blocktags)[MAXSECTORS])
{
    char c = '@';

    char *blockmap = calloc(image_num_blocks(type), sizeof(char));
    if(blockmap == NULL) {
        fprintf(stderr, "ERROR: Memory allocation error\n");
        exit(-1);
    }
    int ds = first_dir_sector(type);
    int dt = dirtrack(type);
    int offset = 0;
    do {
        int dirblock = linear_sector(type, dt, ds) * BLOCKSIZE + offset;
        int filetype = image[dirblock + FILETYPEOFFSET] & 0xf;
        if (filetype != 0) {
            int filetrack, filesector;
            ts_get(type, image + dirblock + FILETRACKOFFSET, &filetrack, &filesector);

            if (is_transwarp_file(image, dirblock)) {
                int start_track;
                int end_track;
                int low_track;
                int high_track;
                int filesize = transwarp_stat(type, image, dirblock, &start_track, &end_track, &low_track, &high_track);
                if (filesize <= 0) {
                    continue;
                }

                int transwarp_blocks;
                int nonredundant_blocks;
                int redundant_blocks;
                int nonredundant_blocks_on_last_track;
                transwarp_size(type, start_track, end_track, filesize, &transwarp_blocks, &nonredundant_blocks, &redundant_blocks, &nonredundant_blocks_on_last_track);

                for (int track = low_track; track <= high_track; ++track) {
                    for (int sector = 0; sector < MAXSECTORS; ++sector) {
                        blocktags[track][sector] = c + (((track == end_track) && (sector >= nonredundant_blocks_on_last_track)) ? 256 : 0);
                    }
                }
            } else {
                bool new_track = true;
                while (filetrack != no_track(type)) {
                    int b = linear_sector(type, filetrack, filesector);
                    if(b < 0) {
                        break;
                    }
                    int block_offset = b * BLOCKSIZE;
                    int next_track, next_sector;
                    link_get(type, image + block_offset, &next_track, &next_sector);

                    blocktags[filetrack][filesector] = c + (new_track ? 256 : 0);
                    new_track = (filetrack != next_track);

                    filetrack = next_track;
                    filesector = next_sector;
                }
            }

            switch (c) {
            default:
                ++c;
                break;
            case 'Z':
                c = '0';
                break;
            case '9':
                c = 'a';
                break;
            case 'z':
                c = '@';
                break;
            }
        }

    } while (next_dir_entry(type, image, &dt, &ds, &offset, blockmap));
    free(blockmap);
}

/* Returns true if the file starting on the given filetrack and filesector uses the given track */
static bool
fileontrack(image_type type, const unsigned char *image, int track, int filetrack, int filesector)
{
    while (filetrack != no_track(type)) {
        if (filetrack == track) {
            return true;
        }

        int b = linear_sector(type, filetrack, filesector);
        if(b < 0) {
            return false;
        }
        link_get(type, image + b * BLOCKSIZE, &filetrack, &filesector);
    }

    return false;
}

/* Prints all filenames of files that use the given track */
static void
print_track_usage(image_type type, const unsigned char *image, int(*blocktags)[MAXSECTORS], int track)
{

    char *blockmap = calloc(image_num_blocks(type), sizeof(char));
    if(blockmap == NULL) {
        fprintf(stderr, "ERROR: Memory allocation error\n");
        exit(-1);
    }
    int ds = first_dir_sector(type);
    int dt = dirtrack(type);
    int offset = 0;
    do {
        int dirblock = linear_sector(type, dt, ds) * BLOCKSIZE + offset;
        int filetype = image[dirblock + FILETYPEOFFSET] & 0xf;
        if (filetype != 0) {
            int filetrack, filesector;
            ts_get(type, image + dirblock + FILETRACKOFFSET, &filetrack, &filesector);
            bool ontrack = (type == IMAGE_D71) ? fileontrack(type, image, track, (filetrack > side_tracks(type)) ? filetrack - side_tracks(type) : filetrack + side_tracks(type), filesector) : false;

            if (is_transwarp_file(image, dirblock)) {
                int start_track;
                int end_track;
                int low_track;
                int high_track;
                int filesize = transwarp_stat(type, image, dirblock, &start_track, &end_track, &low_track, &high_track);
                if (filesize <= 0) {
                    continue;
                }

                ontrack = (low_track <= track) && (track <= high_track);
                if (ontrack == false) {
                    continue;
                }

                filetrack = start_track;
            }

            if (ontrack || fileontrack(type, image, track, filetrack, filesector)) {
                unsigned char *filename = (unsigned char *) image + dirblock + FILENAMEOFFSET;
                if (track == filetrack) {
                    reverse_print_on();
                }
                printf("%c", blocktags[filetrack][filesector]);
                if (track == filetrack) {
                    reverse_print_off();
                }
                printf(": ");
                print_filename(stdout, filename);
                printf(" ");
            }
        }
    } while (next_dir_entry(type, image, &dt, &ds, &offset, blockmap));
    free(blockmap);
}

/* Prints the BAM allocation map and returns the number of free blocks */
int
check_bam(image_type type, const unsigned char* image)
{
    int sectorsFree = 0;
    int sectorsFreeOnDirTrack = 0;
    int sectorsOccupied = 0;
    int sectorsOccupiedOnDirTrack = 0;

    static int blocktags[MAXTRACKS][MAXSECTORS]; /* 197 KB, not on the stack */

    if (verbose) {
        memset(blocktags, 0, sizeof blocktags);
        assign_blocktags(type, image, blocktags);

        printf("Block allocation:\n");
    }

    int max_track = image_num_tracks(type) / fmt(type)->sides; /* D71: both sides per line */
    for (int t = fmt(type)->free_with_track0 ? 0 : 1; t <= max_track; t++) {

        if (verbose) {
            printf("  %2d: ", t);
        }
        for (int s = 0; s < num_sectors(type, t); s++) {
            if (is_sector_free(type, image, t, s, 0, 0)) {
                if (verbose) {
                    printf(".");
                }
                /* the floppy DOS does not count the free blocks of the
                   directory track, DOS 3.0 (hard disks) does */
                if (t != dirtrack(type) || fmt(type)->free_with_dirtrack) {
                    sectorsFree++;
                } else {
                    sectorsFreeOnDirTrack++;
                }
            } else {
                if (verbose) {
                    int blocktag = blocktags[t][s];
                    if (blocktag == 0) {
                        blocktag = '#';
                    }
                    if (blocktag >= 256) {
                        reverse_print_on();
                    }
                    printf("%c", blocktag);
                    if (blocktag >= 256) {
                        reverse_print_off();
                    }
                }
                if (t != dirtrack(type)) {
                    sectorsOccupied++;
                } else {
                    sectorsOccupiedOnDirTrack++;
                }
            }
        }

        if (fmt(type)->sides == 2) {
            for (int i = num_sectors(type, t); i < max_sectors(type) + 2; i++) {
                if (verbose) {
                    printf(" ");
                }
            }
            int t2 = t + side_tracks(type);

            if (verbose) {
                printf("%2d: ", t2);
            }
            for (int s = 0; s < num_sectors(type, t2); s++) {
                if (is_sector_free(type, image, t2, s, 0, 0)) {
                    if (verbose) {
                        printf(".");
                    }
                    if (t2 != dirtrack(type)) {
                        sectorsFree++;
                    } else {
                        /* track 53 is usually empty except the extra BAM block */
                        sectorsFreeOnDirTrack++;
                    }
                } else {
                    if (verbose) {
                        printf("#");
                    }
                    sectorsOccupied++;
                }
            }
        }

        for (int i = max_sectors(type) + 2 - num_sectors(type, t); i > 0; --i) {
            if (verbose) {
                printf(" ");
            }
        }
        if (verbose) {
            print_track_usage(type, image, blocktags, t);
            printf("\n");
        }
    }
    if (verbose) {
        printf("%3d/%3d blocks free (%d/%d including dir track)\n", sectorsFree, sectorsFree + sectorsOccupied,
               sectorsFree + sectorsFreeOnDirTrack, sectorsFree + sectorsFreeOnDirTrack + sectorsOccupied + sectorsOccupiedOnDirTrack);
    }

    return sectorsFree;
}

/* Prints the filetype like the C64 when listing the directory */
static void
print_filetype(int filetype)
{
    if ((filetype & 0x80) == 0) {
        printf("*");
    } else {
        printf(" ");
    }
    if(unicode == 1) {
        printf("%s", filetypename_uc[filetype & 0xf]);
    } else {
        printf("%s", filetypename_lc[filetype & 0xf]);
    }
    if ((filetype & 0x40) != 0) {
        printf("<");
    } else {
        printf(" ");
    }
}

/* Prints the directory like the C64 when listing the directory */
static void
print_directory(image_type type, unsigned char* image, int blocks_free)
{
    unsigned char* bam = image + linear_sector(type, dirtrack(type), header_sector(type)) * BLOCKSIZE;
    char *blockmap = calloc(image_num_blocks(type), sizeof(char));
    if(blockmap == NULL) {
        fprintf(stderr, "ERROR: Memory allocation error\n");
        exit(-1);
    }

    printf("\n0 ");
    reverse_print_on();
    printf("\"");
    print_petscii(bam + get_header_offset(type), 16);
    printf("\" ");
    unsigned char sid[5];
    shown_id(type, bam, sid);
    print_petscii(sid, 5);
    reverse_print_off();

    if (verbose) {
        printf("   fn hash  ASCII");
    }
    printf("\n");

    int ds = first_dir_sector(type);
    int dt = dirtrack(type);
    int offset = 0;
    do {
        int dirblock = linear_sector(type, dt, ds) * BLOCKSIZE + offset;
        int filetype = image[dirblock + FILETYPEOFFSET];
        int blocks = image[dirblock + FILEBLOCKSLOOFFSET] + 256 * image[dirblock + FILEBLOCKSHIOFFSET];

        if (filetype != FILETYPEDEL) {
            unsigned char* filename = (unsigned char*)image + dirblock + FILENAMEOFFSET;
            printf("%-3d  ", blocks);
            print_dirfilename(filename);
            print_filetype(filetype);
            if (verbose) {
                printf(" [$%04x]  \"", filenamehash(filename));
                print_filename_with_escapes(filename, FILENAMEMAXSIZE);
                printf("\"");
            }
            printf("\n");
        }
    } while (next_dir_entry(type, image, &dt, &ds, &offset, blockmap));
    free(blockmap);
    if(unicode == 1) {
        printf("%d BLOCKS FREE.\n", blocks_free);
    } else {
        printf("%d blocks free.\n", blocks_free);
    }

    /* detect and print bam message */
    if((type == IMAGE_D64 || type == IMAGE_D64_EXTENDED_SPEED_DOS) && bam[BAMMESSAGEOFFSET] != 0) {
        printf("\nBAM message: \"");
        /* only checking the first byte and hoping for the best... */
        int b = BAMMESSAGEOFFSET;
        unsigned char c;
        while(b < 256 && ((c = bam[b]) != 0)) {
            putp(c, stdout);
            b++;
        }
        printf("\"\n");
    }
}
/* Write files to disk */
static void
write_files(image_type type, unsigned char *image, imagefile *files, int num_files, int usedirtrack, int dirtracksplit, int shadowdirtrack, int numdirblocks, int dir_sector_interleave, int allocation_strategy, const unsigned char *dirpos_first)
{
    unsigned char sector = 0;
    int bytes_to_write = 0;
    int lastTrack = 1;
    int lastSector = sector;
    int lastOffset = linear_sector(type, lastTrack, lastSector) * BLOCKSIZE;
    int lastMinTrack = 1;
    bool transwarp_bootfile_fits_on_dir_track = false;
    int *allocation_order = NULL;

    /* DOS 2.7 (8050, 8250, SFD-1001): its VALIDATE stops with 65 NO BLOCK
       when a block is marked a second time, so an entry without a file
       cannot point into the header chain as on the other drives (VALIDATE
       marks that chain itself at the end); it gets a block of its own,
       shown as 1 block (tested with the drives in VICE) */
    static unsigned char empty_block_data[1] = { 0 };
    if (type == IMAGE_D80 || type == IMAGE_D82) {
        for (int i = 0; i < num_files; i++) {
            if (files[i].loop_file) {
                fprintf(stderr, "WARNING: Loop file: the VALIDATE of the 8050/8250 stops at blocks shared by two entries (65 NO BLOCK)\n");
            }
            if (files[i].no_file && (files[i].filetype & 0x80)) {
                files[i].no_file = false;
                files[i].has_data = true;
                files[i].data = empty_block_data;
                files[i].data_size = 1;
                if (files[i].nrSectorsShown <= 0) {
                    files[i].nrSectorsShown = 1;
                }
            }
        }
    }

    if (num_files > 0) {
        /* make sure the first file already takes first sector per track into account */
        sector = (type == IMAGE_D81) ? 0 : files[0].first_sector_new_track;
        /* indirection to allow arbitrary disk allocation order */
        allocation_order = calloc(num_files, sizeof(int));
        if(allocation_order == NULL) {
            fprintf(stderr, "ERROR: Memory allocation error\n");
            exit(-1);
        }
        for(int i = 0; i < num_files; i++) {
            allocation_order[i] = i;
        }
        if(allocation_strategy != 0) {
            optimize_transwarp_allocation(type, image, files, num_files, allocation_order);
        }
    }

    int transwarp_version = 100;

    for (int i = 0; i < num_files; i++) {
        imagefile *file = files + allocation_order[i];
        if (file->transwarp_boot) {
            int fileSize = 0;

            struct stat st;
            if (stat((char*)file->alocalname, &st) == 0) {
                fileSize = (int)st.st_size;
            }

            int version_major;
            int version_minor;
            if (sscanf((char *) basename(file->alocalname), "transwarp v%d.%d", &version_major, &version_minor) == 2) {
                transwarp_version = (version_major * 100) + version_minor;
            }

            int num_blocks = (fileSize / 254) + ((fileSize % 254 == 0) ? 0 : 1);
            transwarp_bootfile_fits_on_dir_track = (num_blocks <= 17);

            break;
        }
    }

    ts_block **plan = NULL;
    if (alloc_mode == ALLOC_AUTO) {
        int *num_blocks = calloc(num_files > 0 ? (size_t)num_files : 1, sizeof(int));
        if (num_blocks == NULL) {
            fprintf(stderr, "ERROR: Memory allocation error\n");
            exit(-1);
        }
        for (int i = 0; i < num_files; i++) {
            struct stat st;
            long size = -1;
            if (files[i].has_data) {
                size = files[i].data_size;
            } else if (!files[i].no_file && !files[i].loop_file && stat((const char *)files[i].alocalname, &st) == 0) {
                size = st.st_size;
            }
            if (size >= 0) {
                num_blocks[i] = (int)((size + BLOCKSIZE - BLOCKOVERHEAD - 1) / (BLOCKSIZE - BLOCKOVERHEAD));
                if ((files[i].filetype & 7) == FILETYPEREL) {
                    /* REL: data and index are planned as one stream */
                    if (num_blocks[i] == 0) {
                        num_blocks[i] = 1;
                    }
                    num_blocks[i] += rel_index_count(type, num_blocks[i]);
                }
            }
        }
        /* the "*" file: first directory entry of the image, or the file that
           --dirpos puts in the first place */
        int star_file = -1;
        for (int i = 0; i < num_files; i++) {
            if (dirpos_first != NULL ? memcmp(files[i].pfilename, dirpos_first, FILENAMEMAXSIZE) == 0
                                     : files[i].direntryindex == 0) {
                star_file = i;
                break;
            }
        }
        plan = auto_plan(type, image, files, num_files, num_blocks, star_file);
        free(num_blocks);
    }

    for (int i = 0; i < num_files; i++) {
        imagefile *file = files + allocation_order[i];
        unsigned char track = 1; /* reset start search track for every file, as Transwarp and -r might leave free blocks below */

        if (type == IMAGE_D81) {
            file->sectorInterleave = 1; /* caught in command line parsing anyway, but does not hurt */
        }

        int file_usedirtrack = usedirtrack;
        int file_numdirblocks = numdirblocks;

        if (file->no_file) {
            if (file->nrSectorsShown == -1) {
                file->nrSectorsShown = file->nrSectors;
            }
            /* a closed entry points to the header: the VALIDATE of the
               drive follows every closed entry and stops at 0/0 with 66
               ILLEGAL TRACK OR SECTOR; from the header the chain runs
               only through BAM and directory (cc1541 wrote 0/0) */
            if (file->filetype & 0x80) {
                file->track = dirtrack(type);
                file->sector = header_sector(type);
            } else {
                file->track = 0;
                file->sector = 0;
            }
            int entryOffset = linear_sector(type, file->direntrytrack, file->direntrysector) * BLOCKSIZE + file->direntryoffset;
            ts_set(type, image + entryOffset + FILETRACKOFFSET, file->track, file->sector);
            image[entryOffset + FILEBLOCKSLOOFFSET] = file->nrSectorsShown & 255;
            image[entryOffset + FILEBLOCKSHIOFFSET] = file->nrSectorsShown >> 8;
            if (shadowdirtrack > 0) {
                entryOffset = linear_sector(type, shadowdirtrack, file->direntrysector) * BLOCKSIZE + file->direntryoffset;
                ts_set(type, image + entryOffset + FILETRACKOFFSET, file->track, file->sector);
                image[entryOffset + FILEBLOCKSLOOFFSET] = file->nrSectors & 255;
                image[entryOffset + FILEBLOCKSHIOFFSET] = file->nrSectors >> 8;
            }
        } else if (!file->loop_file) { /* loop files are handled later */

            int fileSize = 0;

            struct stat st;
            if (file->has_data) {
                fileSize = file->data_size;
            } else if (stat((char*)file->alocalname, &st) == 0) {
                fileSize = (int)st.st_size;
            }

            if (file->transwarp_boot) {
                file_usedirtrack = true;
                file_numdirblocks = transwarp_bootfile_fits_on_dir_track ? 2 : 4;
                file->sectorInterleave = -4;
                file->start_sector = 10;
                file->start_sector_set = true;
                file->first_sector_new_track = 10;
                track = DIRTRACK_D41_D71;
            }

            unsigned char* filedata = (unsigned char*)calloc(fileSize + ((file->filetype & FILETYPETRANSWARPMASK) ? (21 * TRANSWARPBLOCKSIZE) : 0), sizeof(unsigned char));
            if (filedata == NULL) {
                fprintf(stderr, "ERROR: Memory allocation error\n");

                exit(-1);
            }
            if (file->has_data) {
                memcpy(filedata, file->data, fileSize);
            } else {
                FILE* f = fopen((char*)file->alocalname, "rb");
                if (f == NULL) {
                    fprintf(stderr, "ERROR: Could not open file \"%s\" for reading\n", file->alocalname);

                    exit(-1);
                }
                if (fread(filedata, fileSize, 1, f) != 1) {
                    fprintf(stderr, "ERROR: Unexpected filesize when reading %s\n", file->alocalname);
                    exit(-1);
                }
                fclose(f);
            }

            if ((file->filetype & 7) == FILETYPEREL && !(file->filetype & FILETYPETRANSWARPMASK)) {
                /* REL: data and a new index (side sectors) in one go */
                if (fmt(type)->no_rel) {
                    fprintf(stderr, "ERROR: REL file %s: the DOS of a %s image has no REL files\n", file->alocalname, fmt(type)->name);
                    exit(-1);
                }
                if (file->record_length < 1 || file->record_length > 254) {
                    fprintf(stderr, "ERROR: REL file %s needs a record length (1-254)\n", file->alocalname);
                    exit(-1);
                }
                int entryOffset = linear_sector(type, file->direntrytrack, file->direntrysector) * BLOCKSIZE + file->direntryoffset;
                int blocks = rel_write(type, image, image + entryOffset, filedata, fileSize, file->record_length,
                                       (plan != NULL) ? plan[file - files] : NULL);
                file->nrSectors = blocks;
                int shown = (file->nrSectorsShown == -1) ? blocks : file->nrSectorsShown;
                image[entryOffset + FILEBLOCKSLOOFFSET] = shown & 255;
                image[entryOffset + FILEBLOCKSHIOFFSET] = shown >> 8;
                free(filedata);
                continue;
            }

            if ((!(file->filetype & FILETYPETRANSWARPMASK))
                    && (file->min_track > 0)) {
                int minTrack = file->min_track;
                if (lastMinTrack != minTrack) {
                    lastMinTrack = minTrack;
                    track = minTrack;
                    /* note that track may be smaller than lastTrack now */
                    if (track > image_num_tracks(type)) {
                        fprintf(stderr, "ERROR: Invalid minimum track %u for file %s (", track, file->alocalname);
                        print_filename(stderr, file->pfilename);
                        fprintf(stderr, ") specified\n");

                        exit(-1);
                    }
                    while ((!file_usedirtrack)
                            && ((track == dirtrack(type))
                                || (track == shadowdirtrack)
                                || (track == fmt(type)->second_bam_track))) { /* .d71 track 53 is usually empty except the extra BAM block */
                        ++track; /* skip dir track */
                    }
                    if (abs(((int) track) - lastTrack) > 1) {
                        /* previous file's last track and this file's beginning track have tracks in between */
                        sector = (type == IMAGE_D81) ? 0 : file->first_sector_new_track;
                    }
                }
            } else {
                lastMinTrack = 0;
            }

            if (file->start_sector_set) {
                sector = file->start_sector;
            }

            if ((!(file->filetype & FILETYPETRANSWARPMASK))
                    && (file->save_to_empty_track || file->fit_on_single_track)) {

                /* find first empty track */
                int found = 0;
                while (!found) {
                    for (int s = 0; s < num_sectors(type, track); s++) {
                        if (is_sector_free(type, image, track, s, file_usedirtrack ? file_numdirblocks : 0, dir_sector_interleave)) {
                            if (s == (num_sectors(type, track) - 1)) {
                                found = 1;
                                /* In first pass, use sector as left by previous file (or as set by -b) to reach first file block quickly. */
                                /* Claus: according to Krill, on real HW tracks are not aligned anyway, so it does not make a difference. */
                                /* Emulators tend to reset the disk angle on track changes, so this should rather be 3. */
                                if (sector >= num_sectors(type, track)) {
                                    if (file->start_sector_set) {
                                        fprintf(stderr, "ERROR: Invalid beginning sector %u on track %u for file %s (", sector, track, file->alocalname);
                                        print_filename(stderr, file->pfilename);
                                        fprintf(stderr, ") specified\n");

                                        exit(-1);
                                    }

                                    sector %= num_sectors(type, track);
                                }
                            }
                        } else {
                            int prev_track = track;
                            if (file->cluster_optimized) {
                                if (track > side_tracks(type)) {
                                    int next_track = track - side_tracks(type) + 1; /* to next track on first side */
                                    if (next_track < side_tracks(type)) {
                                        track = next_track;
                                    } else {
                                        ++track; /* disk full */
                                    }
                                } else {
                                    track += side_tracks(type); /* to same track on second side */
                                }
                            } else {
                                ++track;
                            }
                            while ((!file_usedirtrack)
                                    && ((track == dirtrack(type))
                                        || (track == shadowdirtrack)
                                        || (track == fmt(type)->second_bam_track))) { /* .d71 track 53 is usually empty except the extra BAM block */
                                ++track; /* skip dir track */
                            }
                            if (file->fit_on_single_track) {
                                int file_size = fileSize;
                                int first_sector = -1;
                                for (int s = 0; s < num_sectors(type, prev_track); s++) {
                                    if (is_sector_free(type, image, prev_track, s, file_usedirtrack ? file_numdirblocks : 0, dir_sector_interleave)) {
                                        if (first_sector < 0) {
                                            first_sector = s;
                                        }
                                        file_size -= BLOCKSIZE + BLOCKOVERHEAD;
                                        if (file_size <= 0) {
                                            found = 1;
                                            track = prev_track;
                                            sector = first_sector;
                                            break;
                                        }
                                    }
                                }
                            }

                            if (track > image_num_tracks(type)) {
                                fprintf(stderr, "ERROR: Disk full, file %s (", file->alocalname);
                                print_filename(stderr, file->pfilename);
                                fprintf(stderr, ")\n");

                                exit(-1);
                            }
                            break;
                        }
                    } /* for each sector on track */

                    if ((track == (lastTrack + 2))
                            && !file->start_sector_set) {
                        /* previous file's last track and this file's beginning track have tracks in between now */
                        sector = 0;
                    }
                } /* while not found */
            }

            if (file->start_sector_set) {
                if (sector != file->start_sector) {
                    fprintf(stderr, "ERROR: Specified beginning sector of file %s (", file->alocalname);
                    print_filename(stderr, file->pfilename);
                    fprintf(stderr, ") not free on track %u\n", track);

                    exit(-1);
                }
            }

            /* found start track, now save file */
            if (type == IMAGE_D81) {
                sector = 0;
            }

            int byteOffset = 0;
            int bytesLeft = fileSize;

            unsigned long long key0 = 0;
            if (file->filetype & FILETYPETRANSWARPMASK) {
                key0 = write_transwarp_file(type, image, file, filedata, &fileSize, transwarp_version, transwarp_bootfile_fits_on_dir_track);

                bytesLeft = 0;
            }

            while (bytesLeft > 0) {
                /* Find free track & sector, starting from current T/S forward one revolution, then the next track etc... skip dirtrack (unless -t is active) */
                /* If the file didn't fit before dirtrack then restart on dirtrack + 1 and try again (unless -t is active). */
                /* If the file didn't fit before track 36/41/71 then the disk is full. */

                int blockfound = 0;
                int findSector = 0;

                if (alloc_mode == ALLOC_AUTO) {
                    ts_block b = plan[file - files][file->nrSectors];
                    track = b.track;
                    findSector = b.sector;
                    blockfound = 1;
                } else if (alloc_mode == ALLOC_DOS) {
                    int t = track;
                    int sec = sector;
                    bool ok = (bytesLeft == fileSize) ? dos_first_block(type, image, &t, &sec)
                                                      : dos_next_block(type, image, &t, &sec, fmt(type)->file_interleave);
                    if (!ok) {
                        fprintf(stderr, "ERROR: Disk full, file %s (", file->alocalname);
                        print_filename(stderr, file->pfilename);
                        fprintf(stderr, ")\n");
                        free(filedata);
                        exit(-1);
                    }
                    track = t;
                    findSector = sec;
                    blockfound = 1;
                }

                while (!blockfound) {
                    /* find spare block on the current track */
                    for (int s = sector; s < sector + num_sectors(type, track); s++) {
                        findSector = s % num_sectors(type, track);

                        if (is_sector_free(type, image, track, findSector, file_usedirtrack ? file_numdirblocks : 0, dir_sector_interleave)) {
                            blockfound = 1;
                            break;
                        }
                    }

                    if (!blockfound) {
                        /* find next track, use some magic to make up for track seek delay */
                        int seek_delay = 1;
                        if (file->cluster_optimized) {
                            if (track > side_tracks(type)) {
                                track = track - side_tracks(type) + 1;
                            } else {
                                track += side_tracks(type);
                                seek_delay = 0; /* switching to the other side, no head movement */
                            }
                        } else {
                            ++track;
                        }
                        if (type == IMAGE_D81) {
                            sector = 0;
                        } else if (file->first_sector_new_track < 0) {
                            sector -= file->first_sector_new_track;
                        } else if ((file->sectorInterleave < 0)
                                   && !file->transwarp_boot) {
                            sector += seek_delay;
                        } else {
                            sector = file->first_sector_new_track;
                        }
                        if (track <= image_num_tracks(type)) { /* else: disk full, reported below */
                            sector %= num_sectors(type, track);
                        }
                        findSector = sector;

                        while ((!file_usedirtrack)
                                && ((track == dirtrack(type))
                                    || (track == shadowdirtrack)
                                    || (track == fmt(type)->second_bam_track))) { /* .d71 track 53 is usually empty except the extra BAM block */
                            /* Delete old fragments and restart file */
                            if (!dirtracksplit) {
                                if (file->nrSectors > 0) {
                                    int deltrack = file->track;
                                    int delsector = file->sector;
                                    while (deltrack != no_track(type)) {
                                        int b = linear_sector(type, deltrack, delsector);
                                        if(b < 0) {
                                            break;
                                        }
                                        int offset = b * BLOCKSIZE;
                                        mark_sector(type, image, deltrack, delsector, 1 /* free */);
                                        link_get(type, image + offset, &deltrack, &delsector);
                                        memset(image + offset, 0, BLOCKSIZE);
                                    }
                                }

                                bytesLeft = fileSize;
                                byteOffset = 0;
                                file->nrSectors = 0;
                            }
                            ++track;
                        }

                        if (track > image_num_tracks(type)) {
                            if (verbose) {
                                print_file_allocation(type, image, files, num_files);
                                check_bam(type, image);
                            }

                            fprintf(stderr, "ERROR: Disk full, file %s (", file->alocalname);
                            print_filename(stderr, file->pfilename);
                            fprintf(stderr, ")\n");
                            free(filedata);

                            exit(-1);
                        }
                    }
                } /* while not block found */

                sector = findSector;
                int offset = linear_sector(type, track, sector) * BLOCKSIZE;

                if (bytesLeft == fileSize) {
                    file->track = track;
                    file->sector = sector;
                    lastTrack = track;
                    lastSector = sector;
                    lastOffset = offset;
                } else {
                    link_set(type, image + lastOffset, track, sector);
                }

                /* write sector */
                bytes_to_write = min(BLOCKSIZE - BLOCKOVERHEAD, bytesLeft);
                memset(image + offset + 2, 0, 254);
                memcpy(image + offset + 2, filedata + byteOffset, bytes_to_write);

                bytesLeft -= bytes_to_write;
                byteOffset += bytes_to_write;

                lastTrack = track;
                lastSector = sector;
                lastOffset = offset;

                mark_sector(type, image, track, sector, 0 /* not free */);

                if (num_sectors(type, track) <= abs(file->sectorInterleave)) {
                    fprintf(stderr, "ERROR: Invalid interleave %d on track %u (%d sectors), file %s (", file->sectorInterleave, track, num_sectors(type, track), file->alocalname);
                    print_filename(stderr, file->pfilename);
                    fprintf(stderr, ")\n");

                    exit(-1);
                }

                if (alloc_mode == ALLOC_CC1541) { /* dos and auto choose every sector themselves */
                    sector += abs(file->sectorInterleave);
                    sector %= num_sectors(type, track);
                }

                file->nrSectors++;
            } /* while bytes left */

            if (!(file->filetype & FILETYPETRANSWARPMASK)) {
                link_set_end(type, image + lastOffset, bytes_to_write + 1);
            }

            /* update directory entry */
            int entryOffset = linear_sector(type, file->direntrytrack, file->direntrysector) * BLOCKSIZE + file->direntryoffset;
            ts_set(type, image + entryOffset + FILETRACKOFFSET, file->track, file->sector);

            if (file->filetype & FILETYPETRANSWARPMASK) {
                image[entryOffset + FILETRACKOFFSET] = 0;
                image[entryOffset + FILESECTOROFFSET] = 0;

                image[entryOffset + TRANSWARPSIGNATROFFSLO] = TRANSWARPSIGNATURELO;
                image[entryOffset + TRANSWARPSIGNATROFFSHI] = TRANSWARPSIGNATUREHI;

                image[entryOffset + TRANSWARPTRACKOFFSET] = file->track;

                image[entryOffset + FILEBLOCKSLOOFFSET] = file->nrSectors;
                image[entryOffset + FILEBLOCKSHIOFFSET] = (file->nrSectors >> 8);
                if (image[entryOffset + FILEBLOCKSHIOFFSET] > 0) {
                    fprintf(stderr, "ERROR: Transwarp file \"%s\" is %d > 255 blocks big\n", file->alocalname, file->nrSectors);

                    exit(-8);
                }

                int loadaddress = (filedata[1] << 8) | filedata[0];
                image[entryOffset + LOADADDRESSLOOFFSET] = loadaddress;
                image[entryOffset + LOADADDRESSHIOFFSET] = (loadaddress >> 8);
                int endaddress = loadaddress + fileSize - 2;
                image[entryOffset + ENDADDRESSLOOFFSET] = endaddress;
                image[entryOffset + ENDADDRESSHIOFFSET] = (endaddress >> 8);

                unsigned char file_checksum = 0xff;
                for (int i = 2; i < fileSize; ++i) {
                    file_checksum ^= filedata[i];
                    file_checksum = crc8(file_checksum);
                }
                image[entryOffset + FILECHECKSUMOFFSET] = file_checksum;

                image[entryOffset + DIRDATACHECKSUMOFFSET] = 0;
                image[entryOffset + DIRDATACHECKSUMOFFSET] = (0x0100 - transwarp_dirdata_checksum(image, entryOffset));
                unsigned char dirdata_checksum = transwarp_dirdata_checksum(image, entryOffset);
                if (dirdata_checksum != 0) {
                    if (dirdata_checksum == 1) {
                        --image[entryOffset + DIRDATACHECKSUMOFFSET];
                    }
                    dirdata_checksum = transwarp_dirdata_checksum(image, entryOffset);
                    if (dirdata_checksum != 0) {
                        fprintf(stderr, "ERROR: Encoding error with \"%s\", 0x%x\n", file->alocalname, dirdata_checksum);

                        exit(-9);
                    }
                }

                if (file->have_key != 0) {
                    for (int offset = DIRDATACHECKSUMOFFSET; offset <= FILEBLOCKSLOOFFSET; ++offset) {
                        image[entryOffset + offset] ^= key0;
                        key0 >>= 8;
                    }

                    file->nrSectors = image[entryOffset + FILEBLOCKSLOOFFSET];
                }
            }

            if (file->nrSectorsShown < 0) {
                file->nrSectorsShown = file->nrSectors;
            }
            image[entryOffset + FILEBLOCKSLOOFFSET] = file->nrSectorsShown & 255;
            image[entryOffset + FILEBLOCKSHIOFFSET] = file->nrSectorsShown >> 8;

            if (shadowdirtrack > 0) {
                entryOffset = linear_sector(type, shadowdirtrack, file->direntrysector) * BLOCKSIZE + file->direntryoffset;
                ts_set(type, image + entryOffset + FILETRACKOFFSET, file->track, file->sector);

                image[entryOffset + FILEBLOCKSLOOFFSET] = file->nrSectors & 255;
                image[entryOffset + FILEBLOCKSHIOFFSET] = file->nrSectors >> 8;
            }

            free(filedata);
        }
    } /* for each file */

    /* Set track/sector of Transwarp file entries to Transwarp bootfile */
    int transwarp_boot_track = 0;
    int transwarp_boot_sector = 0;
    char *blockmap = calloc(image_num_blocks(type), sizeof(char));
    if(blockmap == NULL) {
        fprintf(stderr, "ERROR: Memory allocation error\n");
        exit(-1);
    }

    for (int i = 0; i < num_files; i++) {
        imagefile *file = files + allocation_order[i];
        if (file->filetype & FILETYPETRANSWARPMASK) {
            if (transwarp_boot_track == 0) {
                /* find Transwarp bootfile */

                int t = dirtrack(type);
                int s = first_dir_sector(type);
                int o = 0;

                do {
                    int b = linear_sector(type, t, s) * BLOCKSIZE + o;
                    int filetype = image[b + FILETYPEOFFSET] & 0xf;
                    if (filetype == FILETYPEDEL) {
                        continue;
                    }

                    if (is_transwarp_file(image, b)) {
                        continue;
                    }

                    if (!is_transwarp_bootfile(image, b)) {
                        continue;
                    }

                    int filetrack = image[b + FILETRACKOFFSET];
                    int filesector = image[b + FILESECTOROFFSET];
                    if (filetrack == 0) {
                        continue;
                    }

                    if (verbose) {
                        printf("\nTranswarp bootfile at T%d/S%d\n", filetrack, filesector);
                    }

                    transwarp_boot_track = filetrack;
                    transwarp_boot_sector = filesector;

                    break;
                } while (next_dir_entry(type, image, &t, &s, &o, blockmap));
            }

            if (transwarp_boot_track == 0) {
                fprintf(stderr, "ERROR: No Transwarp bootfile provided\n");

                exit(-10);
            }

            int b = linear_sector(type, file->direntrytrack, file->direntrysector) * BLOCKSIZE + file->direntryoffset;
            image[b + FILETRACKOFFSET] = transwarp_boot_track;
            image[b + FILESECTOROFFSET] = transwarp_boot_sector;
        }
    }
    free(blockmap);

    /* update loop files */
    for (int i = 0; i < num_files; i++) {
        imagefile *file = files + allocation_order[i];
        if (((file->filetype & 0xf) != FILETYPEDEL) && file->loop_file) {
            int track, sector, offset;
            int index;
            bool found = false;
            int b = 0;
            if (file->loop_target > 0) {
                /* points to a file written in this run (--convert): its own entry */
                imagefile *target = files + file->loop_target - 1;
                b = linear_sector(type, target->direntrytrack, target->direntrysector) * BLOCKSIZE + target->direntryoffset;
                found = true;
            } else if (find_existing_file(type, image, file->plocalname, &index, &track, &sector, &offset)) {
                b = linear_sector(type, track, sector) * BLOCKSIZE + offset;
                found = true;
            }
            if (found) {
                /* read track/sector and nrSectors from disk image */
                ts_get(type, image + b + FILETRACKOFFSET, &file->track, &file->sector);
                file->nrSectors = image[b + FILEBLOCKSLOOFFSET] + (image[b + FILEBLOCKSHIOFFSET] << 8);

                /* update directory entry */
                b = linear_sector(type, file->direntrytrack, file->direntrysector) * BLOCKSIZE + file->direntryoffset;
                ts_set(type, image + b + FILETRACKOFFSET, file->track, file->sector);

                if (file->nrSectorsShown == -1) {
                    file->nrSectorsShown = file->nrSectors;
                }
                image[b + FILEBLOCKSLOOFFSET] = file->nrSectorsShown & 255;
                image[b + FILEBLOCKSHIOFFSET] = file->nrSectorsShown >> 8;

                if (shadowdirtrack > 0) {
                    b = linear_sector(type, shadowdirtrack, file->direntrysector) * BLOCKSIZE + file->direntryoffset;
                    ts_set(type, image + b + FILETRACKOFFSET, file->track, file->sector);

                    image[b + FILEBLOCKSLOOFFSET] = file->nrSectors & 255;
                    image[b + FILEBLOCKSHIOFFSET] = file->nrSectors >> 8;
                }

                for (int j = 0; j < num_files; j++) {
                    imagefile *other_file = files + allocation_order[j];
                    if ((i != j)
                            && (file->track == other_file->track)
                            && (file->sector == other_file->sector)) {
                        file->sectorInterleave = other_file->sectorInterleave;

                        break;
                    }
                }

                continue;
            } else {
                fprintf(stderr, "ERROR: Loop source file '%s' (%d) not found\n", file->alocalname, i + 1);
                exit(-1);
            }
        }
    }
    if (plan != NULL) {
        for (int i = 0; i < num_files; i++) {
            free(plan[i]);
        }
        free(plan);
    }
    free(allocation_order);
}

/* Prints a command line to create dir art like the given image */
static void
convert_to_commandline(image_type type, unsigned char* image)
{
    char *blockmap = calloc(image_num_blocks(type), sizeof(char));
    if(blockmap == NULL) {
        fprintf(stderr, "ERROR: Memory allocation error\n");
        exit(-1);
    }
    printf("\nCommandline to create directory art: -n \"");
    unsigned int bam = linear_sector(type, dirtrack(type), header_sector(type)) * BLOCKSIZE;
    print_filename_with_escapes(image + bam + get_header_offset(type), FILENAMEMAXSIZE);
    printf("\" -i \"");
    print_filename_with_escapes(image + bam + get_id_offset(type), id_len(type));
    printf("\" ");

    int ds = first_dir_sector(type);
    int dt = dirtrack(type);
    int offset = 0;
    do {
        int dirblock = linear_sector(type, dt, ds) * BLOCKSIZE + offset;
        int filetype = image[dirblock + FILETYPEOFFSET];
        if (filetype) {
            if(filetype != 0x82) {
                printf("-T %d ", filetype);
            }
            int size = image[dirblock + FILEBLOCKSLOOFFSET] + 256 * image[dirblock + FILEBLOCKSHIOFFSET];
            if(size != 0) {
                printf("-B %d ", size);
            }
            unsigned char *filename = (unsigned char *) image + dirblock + FILENAMEOFFSET;
            printf("-N -f \"");
            print_filename_with_escapes(filename, FILENAMEMAXSIZE);
            printf("\" -L ");
        }
    } while (next_dir_entry(type, image, &dt, &ds, &offset, blockmap));
    free(blockmap);
    printf("\n\n");
}

/* Apply list of binary patches to image */
static void
apply_patches(image_type type, unsigned char* image, patch patches[], int num_patches)
{
    for(int p = 0; p < num_patches; p++) {
        unsigned int t = patches[p].track;
        int s = patches[p].sector;
        int o = patches[p].offset;
        const char *n = patches[p].filename;
        if(t < 1 || t >= image_num_tracks(type)) {
            fprintf(stderr, "ERROR: Illegal track for -p\n");
            exit(-1);
        }
        if(s < 0 || s >= num_sectors(type, t)) {
            fprintf(stderr, "ERROR: Illegal sector for -p\n");
            exit(-1);
        }
        if(o < 0 || o > 255) {
            fprintf(stderr, "ERROR: Illegal offset for -p\n");
            exit(-1);
        }
        int pos = linear_sector(type, t, s) * BLOCKSIZE + o;
        int maxread = image_size(type) - pos;
        FILE* f = fopen(n, "rb");
        if (f == NULL) {
            fprintf(stderr, "ERROR: Could not open patch file \"%s\" for reading\n", n);
            exit(-1);
        }
        int numread = fread(image + pos, 1, maxread, f);
        if(!feof(f)) {
            fprintf(stderr, "ERROR: Patch file \"%s\" overflows disk\n", n);
            exit(-1);
        }
        fclose(f);
        while(numread + o > 0)  {
            mark_sector(type, image, t, s++, 0);
            if(s >= num_sectors(type, t)) {
                s = 0;
                t++;
            }
            numread -= BLOCKSIZE;
        }
    }
}

/* Extract files according to patterns */
int
main(int argc, char* argv[])
{
    imagefile files[MAXNUMFILES];
    memset(files, 0, sizeof files);
    patch patches[MAXNUMPATCHES];
    memset(patches, 0, sizeof patches);
    int num_patches = 0;
    char *extractions[MAXNUMEXTRACTIONS];
    bool extract_converted[MAXNUMEXTRACTIONS];  /* -XA */
    memset(extractions, 0, sizeof extractions);
    int num_extractions = 0;
    image_type type = IMAGE_D64;
    char* imagepath = NULL;
    char* filename_g64 = NULL;

    /* long names of the short options from cc1541 */
    static const char *const aliases[][2] = {
        { "--help", "-h" },          { "--write", "-w" },
        { "--extract", "-X" },       { "--export", "-XA" },
        { "--file-name", "-f" },     { "--type", "-T" },
        { "--disk-name", "-n" },     { "--disk-id", "-i" },
        { "--image-type", "-D" },    { "--validate", "-V" },
        { "--verbose", "-v" },       { "--quiet", "-q" },
        { "--restore", "-R" },
    };
    for (int a = 1; a < argc; a++) {
        for (size_t k = 0; k < sizeof aliases / sizeof aliases[0]; k++) {
            if (strcmp(argv[a], aliases[k][0]) == 0) {
                argv[a] = (char *)aliases[k][1];
                break;
            }
        }
    }

    /* cit --basic ...: BASIC listings (token.c) */
    if (argc >= 2 && strcmp(argv[1], "--basic") == 0) {
        return basic_main(argc, argv);
    }

    /* cit --sd-...: images of SD cards and USB sticks */
    if (argc >= 2 && strncmp(argv[1], "--sd-", 5) == 0) {
        return sd_main(argc, argv);
    }

    /* cit --sums file...: only checksums, of images or any other files */
    if (argc >= 3) {
        bool only_files = true;
        int sums_at = -1;
        for (int j = 1; j < argc; j++) {
            if (strcmp(argv[j], "--sums") == 0 && sums_at < 0) {
                sums_at = j;
            } else if (argv[j][0] == '-') {
                only_files = false;
            }
        }
        if (sums_at > 0 && only_files) {
            char *paths[MAXNUMFILES];
            int n = 0;
            for (int j = 1; j < argc && n < MAXNUMFILES; j++) {
                if (j != sums_at) {
                    paths[n++] = argv[j];
                }
            }
            return tool_sums_files(n, paths);
        }
    }
    /* cit.ini first, so that the command line wins */
    const char *config_path = NULL;
    for (int k = 1; k + 1 < argc; k++) {
        if (strcmp(argv[k], "--config") == 0) {
            config_path = argv[k + 1];
        }
    }
    load_config(argv[0], config_path);
    text_options_init();

    unsigned char* header  = (unsigned char*)(config.disk_name != NULL ? config.disk_name : "cit");
    unsigned char* id      = (unsigned char*)"00#a02a";
    unsigned char* bam_message = NULL;
    int dirtracksplit = 1;
    int usedirtrack = 0;
    unsigned int shadowdirtrack = 0;

    int default_first_sector_new_track = 0;
    int first_sector_new_track = 0;
    int defaultSectorInterleave = 10;
    int sectorInterleave = 0;
    int dir_sector_interleave = 3;
    int numdirblocks = 2;
    int nrSectorsShown = -1;
    unsigned char* filename = NULL;
    int set_header = 0;
    int nooverwrite = 0;
    int dovalidate = 0;
    int restore_level = -1;
    int ignore_collision = 0;
    int filetype = 0x82; /* default is closed PRG */
    bool filetype_set = false;
    bool print_art_commandline = false;
    int allocation_strategy = 1;

    /* flags to detect illegal settings */
    int transwarp_set = 0;
    int format_choice = -1;           /* -D: image type, -1 = from the file name */
    bool alloc_explicit = false;      /* --alloc given */
    const char *convert_path = NULL;     /* --convert: source image or folder */
    bool name_set = false;            /* -n given */
    bool tool_only = false;           /* only looking into the image (tools.c) */
    bool do_sums = false;             /* --sums */
    const char *layout_pattern = NULL; /* --layout */
    const char *diff_path = NULL;     /* --diff */
    bool do_check = false;            /* --check */
    bool do_repair = false;           /* --repair */
    bool hd_system = false;           /* --8070-system */
    bool new_image = false;
    char *deletions[MAXNUMFILES];     /* --delete */
    int num_deletions = 0;
    int delete_numbers[MAXNUMFILES];  /* --delete-entry */
    int num_delete_numbers = 0;
    int rename_numbers[MAXNUMFILES];  /* --rename */
    char *rename_names[MAXNUMFILES];
    int num_renames = 0;
    int dirmoves[MAXNUMFILES][2];     /* --dirmove */
    int num_dirmoves = 0;
    bool do_json = false;             /* --json */
    const char *tool_args[MAXNUMFILES]; /* --block and --poke in their order */
    bool tool_is_poke[MAXNUMFILES];
    int num_tool_args = 0;
    unsigned char dirpos_name[FILENAMEMAXSIZE];
    int dirpos = 0;                   /* --dirpos: position, 0 = none */
    bool d40 = false;                 /* -D d40: only what DOS 2.x (2031/4040) can read */
    bool id_set = false;
    int sector_interleave_set = 0;
    int default_sector_interleave_set = 0;
    int file_start_sector_set = 0;
    int new_track_start_sector_set = 0;
    int cluster_optimized = 0;

    int retval = 0;

    int i, j;

    if (argc == 1 || strcmp(argv[argc-1], "-h") == 0) {
        usage();
    }

    /* read environment variable for unicode printout */
    char *unicode_env = getenv("CC1541UNICODE");
    if(unicode_env != NULL) {
        unicode = atoi(unicode_env);
        if(unicode < 0 || unicode > 2) {
            unicode = 0;
        }
    }

    for (j = 1; j < argc - 1; j++) {
        if (strcmp(argv[j], "-n") == 0) {
            if (argc < j + 2) {
                fprintf(stderr, "ERROR: Error parsing argument for -n\n");
                return -1;
            }
            header = (unsigned char*)argv[++j];
            name_set = true;
            set_header = 1;
            modified = 1;
        } else if (strcmp(argv[j], "-i") == 0) {
            if (argc < j + 2) {
                fprintf(stderr, "ERROR: Error parsing argument for -i\n");
                return -1;
            }
            id = (unsigned char*)argv[++j];
            id_set = true;
            set_header = 1;
            modified = 1;
        } else if (strcmp(argv[j], "-H") == 0) {
            if (argc < j + 2) {
                fprintf(stderr, "ERROR: Error parsing argument for -H\n");
                return -1;
            }
            bam_message = (unsigned char*)argv[++j];
            set_header = 1;
            modified = 1;
        } else if (strcmp(argv[j], "-M") == 0) {
            if ((argc < j + 2) || !sscanf(argv[++j], "%d", &max_hash_length)) {
                fprintf(stderr, "ERROR: Error parsing argument for -M\n");
                return -1;
            }
            if ((max_hash_length < 1) || (max_hash_length > FILENAMEMAXSIZE)) {
                fprintf(stderr, "ERROR: Hash computation maximum filename length %d specified\n", max_hash_length);
                return -1;
            }
        } else if (strcmp(argv[j], "-m") == 0) {
            ignore_collision = 1;
        } else if (strcmp(argv[j], "-F") == 0) {
            if ((argc < j + 2) || !sscanf(argv[++j], "%d", &first_sector_new_track)) {
                fprintf(stderr, "ERROR: Error parsing argument for -F\n");
                return -1;
            }
            new_track_start_sector_set = 1;
        } else if (strcmp(argv[j], "-S") == 0) {
            if ((argc < j + 2) || !sscanf(argv[++j], "%d", &defaultSectorInterleave)) {
                fprintf(stderr, "ERROR: Error parsing argument for -S\n");
                return -1;
            }
            if(defaultSectorInterleave < 1 || defaultSectorInterleave > 21) {
                fprintf(stderr, "ERROR: Illegal value for -S\n");
                return -1;
            }
            default_sector_interleave_set = 1;
        } else if (strcmp(argv[j], "-s") == 0) {
            if ((argc < j + 2) || !sscanf(argv[++j], "%d", &sectorInterleave)) {
                fprintf(stderr, "ERROR: Error parsing argument for -s\n");
                return -1;
            }
            if(sectorInterleave < 1 || sectorInterleave > 21) {
                fprintf(stderr, "ERROR: Illegal value for -s\n");
                return -1;
            }
            sector_interleave_set = 1;
        } else if (strcmp(argv[j], "-f") == 0) {
            if (argc < j + 2) {
                fprintf(stderr, "ERROR: Error parsing argument for -f\n");
                return -1;
            }
            filename = (unsigned char*)argv[++j];
        } else if (strcmp(argv[j], "-A") == 0) {
            if ((argc < j + 2) || !sscanf(argv[++j], "%d", &allocation_strategy)) {
                fprintf(stderr, "ERROR: Error parsing argument for -A\n");
                return -1;
            }
            if(allocation_strategy < 0 || allocation_strategy > 1) {
                fprintf(stderr, "ERROR: Illegal value for -A\n");
                return -1;
            }
        } else if (strcmp(argv[j], "-e") == 0) {
            files[num_files].save_to_empty_track = true;
        } else if (strcmp(argv[j], "-E") == 0) {
            files[num_files].fit_on_single_track = true;
        } else if (strcmp(argv[j], "-r") == 0) {
            if ((argc < j + 2) || !sscanf(argv[++j], "%d", &i)) {
                fprintf(stderr, "ERROR: Error parsing argument for -r\n");
                return -1;
            }
            if ((i < 1) || (i > MAXTRACKS)) {
                fprintf(stderr, "ERROR: Invalid minimum track %d specified\n",  i);
                return -1;
            }
            files[num_files].min_track = i;
        } else if (strcmp(argv[j], "-b") == 0) {
            if ((argc < j + 2) || !sscanf(argv[++j], "%d", &i)) {
                fprintf(stderr, "ERROR: Error parsing argument for -b\n");
                return -1;
            }
            if ((i < 0) || (i >= MAXSECTORS)) { /* checked against the image type later */
                fprintf(stderr, "ERROR: Invalid beginning sector %d specified\n", i);
                return -1;
            }
            files[num_files].start_sector = i;
            files[num_files].start_sector_set = true;
            file_start_sector_set = 1;
        } else if (strcmp(argv[j], "-c") == 0) {
            files[num_files].cluster_optimized = true;
            cluster_optimized = 1;
        } else if (strcmp(argv[j], "-o") == 0) {
            nooverwrite = 1;
        } else if (strcmp(argv[j], "-V") == 0) {
            dovalidate = 1;
        } else if (strcmp(argv[j], "-T") == 0) {
            if (argc < j + 2) {
                fprintf(stderr, "ERROR: Error parsing argument for -T\n");
                return -1;
            }
            if (strcmp(argv[j + 1], "DEL") == 0) {
                filetype = (filetype & 0xf0) | FILETYPEDEL;
            } else if (strcmp(argv[j + 1], "SEQ") == 0) {
                filetype = (filetype & 0xf0) | FILETYPESEQ;
            } else if (strcmp(argv[j + 1], "PRG") == 0) {
                filetype = (filetype & 0xf0) | FILETYPEPRG;
            } else if (strcmp(argv[j + 1], "USR") == 0) {
                filetype = (filetype & 0xf0) | FILETYPEUSR;
            } else if (strcmp(argv[j + 1], "REL") == 0) {
                filetype = (filetype & 0xf0) | FILETYPEREL;
            } else {
                char* dummy;
                filetype = strtol(argv[j + 1], &dummy, 10);
                if(dummy == argv[j + 1] || *dummy != 0 || filetype < 0 || filetype > 255) {
                    fprintf(stderr, "ERROR: Error parsing argument for -T\n");
                    return -1;
                }
            }
            filetype_set = true;
            j++;
        } else if (strcmp(argv[j], "-O") == 0) {
            filetype &= 0x7f;
        } else if (strcmp(argv[j], "-P") == 0) {
            filetype |= 0x40;
        } else if (strcmp(argv[j], "-N") == 0) {
            files[num_files].force_new = 1;
            ignore_collision = 1;
        } else if (strcmp(argv[j], "-K") == 0) {
            if (argc < j + 2) {
                fprintf(stderr, "ERROR: Error parsing argument for -K\n");
                return -1;
            }
            evalhexescape((unsigned char *) argv[++j], files[num_files].key, TRANSWARPKEYSIZE, 0);
            files[num_files].have_key = true;
        } else if ((strcmp(argv[j], "-w") == 0)
                   || (strcmp(argv[j], "-W") == 0)) {
            if (argc < j + 2) {
                fprintf(stderr, "ERROR: Error parsing argument for %s\n", argv[j]);
                return -1;
            }
            files[num_files].alocalname = (unsigned char*)argv[j + 1];
            if (filename == NULL) {
                ascii2petscii(basename(files[num_files].alocalname), files[num_files].pfilename, FILENAMEMAXSIZE); /* do not eval escapes when converting the filename, as the local filename could contain the escape char */
            } else {
                evalhexescape(filename, files[num_files].pfilename, FILENAMEMAXSIZE, FILENAMEEMPTYCHAR);
            }
            files[num_files].sectorInterleave = sectorInterleave ? sectorInterleave : defaultSectorInterleave;
            files[num_files].first_sector_new_track = first_sector_new_track;
            files[num_files].nrSectorsShown = nrSectorsShown;
            files[num_files].filetype = filetype;
            files[num_files].direntryindex = -1;
            files[num_files].convert_by_name = !filetype_set && strcmp(argv[j], "-w") == 0;
            files[num_files].name_from_local = (filename == NULL);

            if (strcmp(argv[j], "-W") == 0) {
                if(nrSectorsShown != -1) {
                    fprintf(stderr, "ERROR: -B cannot be used for Transwarp files\n");
                    return -1;
                }
                if(file_start_sector_set) {
                    fprintf(stderr, "ERROR: -b cannot be used for Transwarp files\n");
                    return -1;
                }
                if(sector_interleave_set) {
                    fprintf(stderr, "ERROR: -s cannot be used for Transwarp files\n");
                    return -1;
                }
                transwarp_set = true;
                if(!filetype_set && files[num_files].have_key) {
                    files[num_files].filetype = (filetype & 0xf0) | FILETYPEUSR | FILETYPETRANSWARPMASK;
                } else {
                    files[num_files].filetype = filetype | FILETYPETRANSWARPMASK;
                }
                files[num_files].sectorInterleave = 1;
            }

            first_sector_new_track = default_first_sector_new_track;
            filename = NULL;
            sectorInterleave = 0;
            nrSectorsShown = -1;
            filetype = 0x82;
            filetype_set = false;
            num_files++;
            modified = 1;
            j++;
        } else if (strcmp(argv[j], "-l") == 0) {
            if (argc < j + 2) {
                fprintf(stderr, "ERROR: Error parsing argument for -l\n");
                return -1;
            }
            files[num_files].alocalname = (unsigned char*)argv[j + 1];
            evalhexescape(files[num_files].alocalname, files[num_files].plocalname, FILENAMEMAXSIZE, FILENAMEEMPTYCHAR);
            if (filename == NULL) {
                fprintf(stderr, "ERROR: Loop files require a filename set with -f\n");
                return -1;
            }
            evalhexescape(filename, files[num_files].pfilename, FILENAMEMAXSIZE, FILENAMEEMPTYCHAR);
            if(memcmp(files[num_files].pfilename, files[num_files].plocalname, FILENAMEMAXSIZE) == 0 && !files[num_files].force_new) {
                fprintf(stderr, "ERROR: Loop file cannot have the same name as the file they refer to, unless with -N\n");
                return -1;
            }
            files[num_files].loop_file = true;
            files[num_files].sectorInterleave = 0;
            files[num_files].first_sector_new_track = first_sector_new_track;
            first_sector_new_track = default_first_sector_new_track;
            files[num_files].nrSectorsShown = nrSectorsShown;
            files[num_files].filetype = filetype;
            files[num_files].direntryindex = -1;
            filename = NULL;
            sectorInterleave = 0;
            nrSectorsShown = -1;
            filetype = 0x82;
            filetype_set = false;
            num_files++;
            modified = 1;
            j++;
        } else if (strcmp(argv[j], "-L") == 0) {
            if (filename == NULL) {
                fprintf(stderr, "ERROR: Writing no file using -L requires disk filename set with -f\n");
                return -1;
            }
            evalhexescape(filename, files[num_files].pfilename, FILENAMEMAXSIZE, FILENAMEEMPTYCHAR);
            files[num_files].nrSectorsShown = nrSectorsShown;
            files[num_files].filetype = filetype;
            files[num_files].direntryindex = -1;
            files[num_files].no_file = true;

            first_sector_new_track = default_first_sector_new_track;
            filename = NULL;
            sectorInterleave = 0;
            nrSectorsShown = -1;
            filetype = 0x82;
            filetype_set = false;
            num_files++;
            modified = 1;
        } else if (strcmp(argv[j], "-x") == 0) {
            dirtracksplit = 0;
        } else if (strcmp(argv[j], "-t") == 0) {
            usedirtrack = 1;
        } else if (strcmp(argv[j], "-d") == 0) {
            if ((argc < j + 2) || !sscanf(argv[++j], "%u", &shadowdirtrack)) {
                fprintf(stderr, "ERROR: Error parsing argument for -d\n");
                return -1;
            }
            modified = 1;
        } else if (strcmp(argv[j], "-u") == 0) {
            if ((argc < j + 2) || !sscanf(argv[++j], "%d", &numdirblocks)) {
                fprintf(stderr, "ERROR: Error parsing argument for -u\n");
                return -1;
            }
        } else if (strcmp(argv[j], "-B") == 0) {
            if ((argc < j + 2) || !sscanf(argv[++j], "%d", &nrSectorsShown)) {
                fprintf(stderr, "ERROR: Error parsing argument for -B\n");
                return -1;
            }
            if (nrSectorsShown < 0 || nrSectorsShown > 65535) {
                fprintf(stderr, "ERROR: Argument must be between 0 and 65535 for -B\n");
                return -1;
            }
        } else if (strcmp(argv[j], "--layout") == 0) {
            if (argc < j + 2) {
                fprintf(stderr, "ERROR: Error parsing argument for --layout\n");
                return -1;
            }
            layout_pattern = argv[++j];
            tool_only = true;
        } else if (strcmp(argv[j], "--block") == 0 || strcmp(argv[j], "--poke") == 0) {
            if (argc < j + 2 || num_tool_args >= MAXNUMFILES) {
                fprintf(stderr, "ERROR: Error parsing argument for %s\n", argv[j]);
                return -1;
            }
            tool_is_poke[num_tool_args] = (strcmp(argv[j], "--poke") == 0);
            if (tool_is_poke[num_tool_args]) {
                modified = 1;
            }
            tool_args[num_tool_args++] = argv[++j];
            tool_only = true;
        } else if (strcmp(argv[j], "--json") == 0) {
            do_json = true;
            tool_only = true;
        } else if (strcmp(argv[j], "--check") == 0) {
            do_check = true;
            tool_only = true;
        } else if (strcmp(argv[j], "--delete") == 0) {
            if (argc < j + 2 || num_deletions >= MAXNUMFILES) {
                fprintf(stderr, "ERROR: Error parsing argument for --delete\n");
                return -1;
            }
            deletions[num_deletions++] = argv[++j];
            modified = 1;
        } else if (strcmp(argv[j], "--rename") == 0) {
            char *end;
            long n = (argc >= j + 3) ? strtol(argv[j + 1], &end, 10) : 0;
            if (argc < j + 3 || *end != 0 || n < 1 || num_renames >= MAXNUMFILES) {
                fprintf(stderr, "ERROR: Error parsing arguments for --rename\n");
                return -1;
            }
            rename_numbers[num_renames] = (int)n;
            rename_names[num_renames] = argv[j + 2];
            num_renames++;
            j += 2;
            modified = 1;
        } else if (strcmp(argv[j], "--dirmove") == 0) {
            char *end1, *end2;
            long from = (argc >= j + 3) ? strtol(argv[j + 1], &end1, 10) : 0;
            long to = (argc >= j + 3) ? strtol(argv[j + 2], &end2, 10) : 0;
            if (argc < j + 3 || *end1 != 0 || *end2 != 0 || from < 1 || to < 1 || num_dirmoves >= MAXNUMFILES) {
                fprintf(stderr, "ERROR: Error parsing arguments for --dirmove\n");
                return -1;
            }
            dirmoves[num_dirmoves][0] = (int)from;
            dirmoves[num_dirmoves][1] = (int)to;
            num_dirmoves++;
            j += 2;
            modified = 1;
        } else if (strcmp(argv[j], "--delete-entry") == 0) {
            char *end;
            long n = (argc >= j + 2) ? strtol(argv[j + 1], &end, 10) : 0;
            if (argc < j + 2 || *end != 0 || n < 1 || num_delete_numbers >= MAXNUMFILES) {
                fprintf(stderr, "ERROR: Error parsing argument for --delete-entry\n");
                return -1;
            }
            delete_numbers[num_delete_numbers++] = (int)n;
            j++;
            modified = 1;
        } else if (strcmp(argv[j], "--8070-system") == 0) {
            hd_system = true;
            modified = 1;
        } else if (strcmp(argv[j], "--repair") == 0) {
            do_repair = true;
        } else if (strcmp(argv[j], "--forensic") == 0) {
            do_repair = true;
            repair_forensic = true;
            tool_only = true;
        } else if (strcmp(argv[j], "--diff") == 0) {
            if (argc < j + 2) {
                fprintf(stderr, "ERROR: Error parsing argument for --diff\n");
                return -1;
            }
            diff_path = argv[++j];
            tool_only = true;
        } else if (strcmp(argv[j], "--sums") == 0) {
            do_sums = true;
            tool_only = true;
        } else if (strcmp(argv[j], "--config") == 0) {
            j++; /* read before the other options */
        } else if (strcmp(argv[j], "--dirpos") == 0) {
            if (argc < j + 3 || sscanf(argv[j + 2], "%d", &dirpos) != 1 || dirpos < 1) {
                fprintf(stderr, "ERROR: Error parsing arguments for --dirpos (name position)\n");
                return -1;
            }
            evalhexescape((unsigned char *)argv[j + 1], dirpos_name, FILENAMEMAXSIZE, FILENAMEEMPTYCHAR);
            j += 2;
            modified = 1;
        } else if (strcmp(argv[j], "--convert") == 0) {
            if (argc < j + 2) {
                fprintf(stderr, "ERROR: Error parsing argument for --convert\n");
                return -1;
            }
            convert_path = argv[++j];
            modified = 1;
        } else if (strcmp(argv[j], "--alloc") == 0) {
            if (argc < j + 2) {
                fprintf(stderr, "ERROR: Error parsing argument for --alloc\n");
                return -1;
            }
            const char *m = argv[++j];
            alloc_explicit = true;
            if (strcasecmp(m, "dos") == 0) {
                alloc_mode = ALLOC_DOS;
            } else if (strcasecmp(m, "auto") == 0) {
                alloc_mode = ALLOC_AUTO;
            } else if (strcasecmp(m, "cc1541") == 0) {
                alloc_mode = ALLOC_CC1541;
            } else {
                fprintf(stderr, "ERROR: Unknown allocation strategy %s for --alloc\n", m);
                return -1;
            }
        } else if (strcmp(argv[j], "-D") == 0) {
            if (argc < j + 2) {
                fprintf(stderr, "ERROR: Error parsing argument for -D\n");
                return -1;
            }
            const char *f = argv[++j];
            bool is_d40 = false;
            int t = image_type_by_name(f, &is_d40);
            if (t < 0) {
                fprintf(stderr, "ERROR: Unknown image type %s for --image-type (-D): %s\n", f, image_type_names());
                return -1;
            }
            format_choice = t;
            d40 = is_d40;
        } else if (strcmp(argv[j], "-4") == 0) {
            type = IMAGE_D64_EXTENDED_SPEED_DOS;
            modified = 1;
        } else if (strcmp(argv[j], "-R") == 0) {
            if ((argc < j + 2) || !sscanf(argv[++j], "%d", &restore_level)) {
                fprintf(stderr, "ERROR: Error parsing argument for -R\n");
                return -1;
            }
            if(restore_level < 0 || restore_level > 5) {
                fprintf(stderr, "ERROR: Argument must be between 0 and 5 for -R\n");
                return -1;
            }
        } else if (strcmp(argv[j], "-5") == 0) {
            type = IMAGE_D64_EXTENDED_DOLPHIN_DOS;
            modified = 1;
        } else if (strcmp(argv[j], "-a") == 0) {
            print_art_commandline = true;
        } else if(strcmp(argv[j], "-g") == 0) {
            if (argc < j + 2) {
                fprintf(stderr, "ERROR: Error parsing argument for -g\n");
                return -1;
            }
            filename_g64 = argv[++j];
        } else if (strcmp(argv[j], "-U") == 0) {
            if ((argc < j + 2) || !sscanf(argv[++j], "%d", &unicode)) {
                fprintf(stderr, "ERROR: Error parsing argument for -U\n");
                return -1;
            }
            if(unicode < 0 || unicode > 2) {
                fprintf(stderr, "ERROR: Argument must be between 0 and 2 for -U\n");
                return -1;
            }
        } else if (strcmp(argv[j], "-p") == 0) {
            if(num_patches >= MAXNUMPATCHES) {
                fprintf(stderr, "ERROR: Too many patches, maximum supported number is %d\n", MAXNUMPATCHES);
                return -1;
            }
            if (argc < j + 2) {
                fprintf(stderr, "ERROR: Error parsing argument for -p\n");
                return -1;
            }
            int numparsed;
            if((sscanf(argv[j + 1], "%d,%d,%d%n", &(patches[num_patches].track), &(patches[num_patches].sector), &(patches[num_patches].offset), &numparsed) != 3)
                    || (argv[j + 1][numparsed] != ',')) {
                fprintf(stderr, "ERROR: Error parsing arguments for -p\n");
                return -1;
            }
            patches[num_patches++].filename = argv[j + 1] + numparsed + 1;
            modified = 1;
            j++;
        } else if (strcmp(argv[j], "-X") == 0 || strcmp(argv[j], "-XA") == 0) {
            if(num_extractions >= MAXNUMEXTRACTIONS) {
                fprintf(stderr, "ERROR: Too many file extraction patterns, maximum supported number is %d\n", MAXNUMPATCHES);
                return -1;
            }
            if (argc < j + 2) {
                fprintf(stderr, "ERROR: Error parsing argument for -X\n");
                return -1;
            }
            extract_converted[num_extractions] = strcmp(argv[j], "-XA") == 0;
            extractions[num_extractions++] = argv[j + 1];
            j++;
        } else if (strcmp(argv[j], "--crlf") == 0) {
            textopt.eol = EOL_CRLF;
        } else if (strcmp(argv[j], "--lf") == 0) {
            textopt.eol = EOL_LF;
        } else if (strcmp(argv[j], "--cr") == 0) {
            textopt.eol = EOL_CR;
        } else if (strcmp(argv[j], "--charset") == 0 && j + 1 < argc
                   && (strcmp(argv[j + 1], "lower") == 0 || strcmp(argv[j + 1], "upper") == 0)) {
            textopt.upper = strcmp(argv[++j], "upper") == 0;
        } else if (strcmp(argv[j], "--seq") == 0 && j + 1 < argc) {
            const char *m = argv[++j];
            textopt.seq_mode = !strcmp(m, "raw") ? SEQ_RAW : !strcmp(m, "ascii") ? SEQ_ASCII
                               : !strcmp(m, "utf8") ? SEQ_UTF8 : !strcmp(m, "auto") ? SEQ_AUTO : -1;
            if (textopt.seq_mode < 0) {
                fprintf(stderr, "ERROR: --seq takes raw, ascii, utf8 or auto\n");
                return -1;
            }
        } else if (strcmp(argv[j], "--seq-00") == 0 && j + 1 < argc) {
            textopt.seq00 = argv[++j];
        } else if (strcmp(argv[j], "--rel-00") == 0 && j + 1 < argc) {
            textopt.rel00 = argv[++j];
        } else if (strcmp(argv[j], "--csv-sep") == 0 && j + 1 < argc) {
            textopt.csv_sep = sep_from_name(argv[++j]);
            if (textopt.csv_sep == 0) {
                fprintf(stderr, "ERROR: --csv-sep takes one character or tab\n");
                return -1;
            }
        } else if (strcmp(argv[j], "-q") == 0) {
            quiet = 1;
        } else if (strcmp(argv[j], "-v") == 0) {
            verbose = 1;
        } else if (strcmp(argv[j], "-h") == 0) {
            usage();
        } else {
            fprintf(stderr, "ERROR: Error parsing command line at \"%s\"\n", argv[j]);
            printf("Use -h for help.\n");
            return -1;
        }
    }
    if (j >= argc) {
        fprintf(stderr, "ERROR: No image file provided, or misparsed last option\n");
        return -1;
    }
    imagepath = argv[argc-1];
    if (imagepath[0] == '-' && imagepath[1] != 0) {
        fprintf(stderr, "ERROR: Unknown option \"%s\", or no image given\n", imagepath);
        printf("Use -h for help.\n");
        return -1;
    }
    {
        /* --image-type and a new file name without extension: the
           extension of the type (a folder as --convert target stays one) */
        struct stat st;
        const char *base = strrchr(imagepath, '/');
        const char *base2 = strrchr(imagepath, '\\');
        base = (base2 > base) ? base2 : base;
        base = base ? base + 1 : imagepath;
        size_t l = strlen(imagepath);
        bool slash = l > 0 && (imagepath[l - 1] == '/' || imagepath[l - 1] == '\\');
        if (format_choice >= 0 && stat(imagepath, &st) != 0 && strchr(base, '.') == NULL && *base && !slash) {
            const char *ext = fmt((image_type)format_choice)->ext;
            char *p = malloc(l + strlen(ext) + 1);
            if (p == NULL) {
                fprintf(stderr, "ERROR: Memory allocation error\n");
                return -1;
            }
            snprintf(p, l + strlen(ext) + 1, "%s%s", imagepath, ext);
            imagepath = p;
        }
    }
    if (dovalidate && !modified && num_files == 0 && num_patches == 0) {
        /* -V with nothing to write is --check */
        dovalidate = 0;
        do_check = true;
        tool_only = true;
    }
    if (check_zero_text(textopt.seq00, "--seq-00") != 0 || check_zero_text(textopt.rel00, "--rel-00") != 0) {
        return -1;
    }
    /* -w name.txt/.csv/.bas, name[rsNN].rel: converted like --convert does
       it for a folder, unless -T gave the type */
    if (convert_written_files(files, num_files) != 0) {
        return -1;
    }

    bool extended = (type == IMAGE_D64_EXTENDED_SPEED_DOS) || (type == IMAGE_D64_EXTENDED_DOLPHIN_DOS);
    if (format_choice >= 0) {
        if (extended && (format_choice != IMAGE_D64 || d40)) {
            fprintf(stderr, "ERROR: -4 and -5 are only supported for D41 (1541) images\n");
            return -1;
        }
        if (!extended) {
            type = format_choice;
        }
    } else if (strlen(imagepath) >= 4) {
        const char *ext = imagepath + strlen(imagepath) - 4;
        int t = image_type_by_ext(imagepath);
        const char *now = image_ext_legacy(imagepath);
        if (now != NULL) {
            fprintf(stderr, "Note: %s is the old name, the image type is %s now\n", ext, now);
        }
        if (t == IMAGE_D64) {
            t = -1;     /* the default, -4/-5 may have changed it */
        }
        if (t >= 0) {
            if (extended) {
                fprintf(stderr, "ERROR: Extended %s images are not supported\n", ext);
                return -1;
            }
            type = t;
        }
    }
    /* older images (VICE before 5.12.2026): a D9060 in a .d90, an 8280 in
       a .d82; an existing image tells by its size (image_family) */
    {
        struct stat st;
        if (type != IMAGE_D64 && stat(imagepath, &st) == 0 && (long)st.st_size != (long)image_size(type)) {
            for (int k = 0; k < IMAGE_NUM_TYPES; k++) {
                if (image_family((image_type)k) == image_family(type)
                    && (long)st.st_size == (long)image_size((image_type)k)) {
                    type = (image_type)k;
                    if (image_type_by_ext(imagepath) >= 0 && image_type_by_ext(imagepath) != (int)type) {
                        fprintf(stderr, "Note: %s image in %s, the extension for it is %s now\n",
                                fmt(type)->name, imagepath + strlen(imagepath) - 4, fmt(type)->ext);
                    }
                    break;
                }
            }
        }
    }
    if (dos30(type)) {
        if (usedirtrack || shadowdirtrack) {
            fprintf(stderr, "ERROR: -t and -d are not supported for DOS 3.0 images (D9060, D9090, 8280)\n");
            return -1;
        }
    }
    dir_sector_interleave = fmt(type)->dir_interleave;

    if (convert_path != NULL) {
        /* Target folder or image? An existing path tells itself; for a new one:
           -D or a known image extension means image, anything else a folder. */
        struct stat st;
        bool target_exists = (stat(imagepath, &st) == 0);
        bool target_folder;
        if (target_exists) {
            target_folder = S_ISDIR(st.st_mode);
        } else {
            size_t l = strlen(imagepath);
            const char *ext = (l >= 4) ? imagepath + l - 4 : "";
            bool image_ext = strcasecmp(ext, ".d64") == 0 || strcasecmp(ext, ".d71") == 0
                             || strcasecmp(ext, ".d81") == 0 || strcasecmp(ext, ".d80") == 0
                             || strcasecmp(ext, ".d82") == 0 || strcasecmp(ext, ".d90") == 0
                             || strcasecmp(ext, ".d60") == 0;
            bool slash = l > 0 && (imagepath[l - 1] == '/' || imagepath[l - 1] == '\\');
            target_folder = slash || (format_choice < 0 && !image_ext);
        }
        struct stat sst;
        if (stat(convert_path, &sst) != 0) {
            fprintf(stderr, "ERROR: Source %s not found\n", convert_path);
            return -1;
        }
        if (target_exists && same_file(convert_path, imagepath)) {
            fprintf(stderr, "ERROR: Source and target are the same, --convert always writes a copy\n");
            return -1;
        }
        if (S_ISDIR(sst.st_mode)) {
            if (target_folder) {
                fprintf(stderr, "ERROR: Copying a folder into a folder is not what cit is for\n");
                return -1;
            }
            if (add_files_from_folder(convert_path, files, &num_files, defaultSectorInterleave, default_first_sector_new_track) < 0) {
                return -1;
            }
        } else {
            image_type stype;
            unsigned char *simage;
            if (load_source_image(convert_path, &stype, &simage) < 0) {
                return -1;
            }
            if (target_folder) {
                if (num_files > 0) {
                    fprintf(stderr, "ERROR: -w and -f only work with a target image\n");
                    return -1;
                }
                int r = unpack_to_folder(stype, simage, imagepath);
                free(simage);
                return (r < 0) ? -1 : 0;
            }
            if (!target_exists) {
                /* new image: disk name and id of the source, unless -n/-i */
                static char sheader[3 * FILENAMEMAXSIZE + 1];
                char sid[3 * 2 + 1];
                source_header(stype, simage, sheader, sid);
                if (!name_set) {
                    header = (unsigned char *)sheader;
                }
                if (!id_set) {
                    static char full[64];
                    snprintf(full, sizeof full, "%s%s", sid, fmt(type)->default_id + 2);
                    id = (unsigned char *)full;
                    id_set = true;
                }
                set_header = 1;
            }
            add_files_from_image(stype, simage, files, &num_files, defaultSectorInterleave, default_first_sector_new_track, !target_exists);
            free(simage); /* the files have their own copies of the data */
        }
    }
    /* The 5 byte id field is "id A0 dos-version". Only the C64 D64 (D41,
       also with -4/-5) keeps cc1541's free 5 byte id; for all other formats
       -i sets the 2 id characters and the rest comes from the format. */
    bool free_id = (type == IMAGE_D64 && !d40) || extended;
    static char full_id[64];
    if (!id_set) {
        id = (unsigned char*)fmt(type)->default_id;
    } else if (!free_id) {
        /* take the first 2 id characters (hex escapes count as one), pad with A0 */
        const char *p = (const char *)id;
        int n = 0;
        full_id[0] = 0;
        for (int k = 0; k < 2; k++) {
            int len = 0;
            if (p[n] == '#' && isxdigit((unsigned char)p[n + 1]) && isxdigit((unsigned char)p[n + 2])) {
                len = 3;
            } else if (p[n]) {
                len = 1;
            }
            if (len) {
                strncat(full_id, p + n, len);
                n += len;
            } else {
                strcat(full_id, "#a0");
            }
        }
        strcat(full_id, fmt(type)->default_id + 2);
        id = (unsigned char*)full_id;
    }
    for (int k = 0; k < num_files; k++) {
        if (files[k].start_sector_set && files[k].start_sector >= max_sectors(type)) {
            fprintf(stderr, "ERROR: Invalid beginning sector %d specified\n", files[k].start_sector);
            return -1;
        }
    }
    bool cc1541_options = transwarp_set || usedirtrack || shadowdirtrack || !dirtracksplit;
    for (int k = 0; k < num_files; k++) {
        cc1541_options |= files[k].start_sector_set || files[k].save_to_empty_track || files[k].fit_on_single_track
                          || files[k].min_track > 0 || files[k].cluster_optimized;
    }
    if (!alloc_explicit) {
        /* Default strategy:
           - D41 (C64 D64, also -4/-5) and any cc1541 placement option: cc1541
           - existing image (edit): dos, so new files go where the drive would put them
           - new image: auto */
        struct stat st;
        if ((type == IMAGE_D64 && !d40) || extended || cc1541_options) {
            alloc_mode = ALLOC_CC1541;
        } else if (stat(imagepath, &st) == 0) {
            alloc_mode = (config.alloc_existing >= 0) ? (alloc_mode_t)config.alloc_existing : ALLOC_DOS;
        } else {
            alloc_mode = (config.alloc_new >= 0) ? (alloc_mode_t)config.alloc_new : ALLOC_AUTO;
        }
    }
    if (alloc_mode != ALLOC_CC1541) {
        /* Transwarp, -t and -d change the structure of the disk; they need the
           cc1541 strategy, which replaces the chosen one */
        if (transwarp_set || usedirtrack || shadowdirtrack) {
            fprintf(stderr, "WARNING: Transwarp, -t and -d need --alloc cc1541, using it instead of %s\n",
                    (alloc_mode == ALLOC_DOS) ? "dos" : "auto");
            alloc_mode = ALLOC_CC1541;
        }
    }
    if (alloc_mode != ALLOC_CC1541) {
        /* the cc1541 placement options have no meaning for dos and auto: ignored */
        bool ignored = !dirtracksplit;
        for (int k = 0; k < num_files; k++) {
            ignored |= files[k].start_sector_set || files[k].save_to_empty_track || files[k].fit_on_single_track
                       || files[k].min_track > 0 || files[k].cluster_optimized;
            files[k].start_sector_set = false;
            files[k].save_to_empty_track = false;
            files[k].fit_on_single_track = false;
            files[k].min_track = 0;
            files[k].cluster_optimized = false;
        }
        dirtracksplit = 1;
        if (ignored) {
            fprintf(stderr, "WARNING: -b, -e, -E, -r, -c and -x are ignored with --alloc %s\n",
                    (alloc_mode == ALLOC_DOS) ? "dos" : "auto");
        }
    }
    if (d40 && transwarp_set) {
        fprintf(stderr, "ERROR: Transwarp is not supported for D40 (2031/4040) images\n");
        return -1;
    }

    if(type != IMAGE_D71 && cluster_optimized) {
        fprintf(stderr, "ERROR: -c switch is only supported for D71 images\n");
        return -1;
    }

    if(bam_message != NULL && type != IMAGE_D64 && type != IMAGE_D64_EXTENDED_SPEED_DOS) {
        fprintf(stderr, "ERROR: Bam message only supported for D64 and SPEED DOS images\n");
        return -1;
    }

    if(shadowdirtrack > image_num_tracks(type) || (shadowdirtrack && (int)shadowdirtrack == dirtrack(type)) || (fmt(type)->second_bam_track && (int)shadowdirtrack == fmt(type)->second_bam_track)) {
        fprintf(stderr, "ERROR: Invalid shadow directory track\n");
        return -1;
    }

    if(!transwarp_set) {
        allocation_strategy = 0;
    }

    if (type != IMAGE_D64) {
        if (transwarp_set
                && (type != IMAGE_D64_EXTENDED_SPEED_DOS)
                && (type != IMAGE_D64_EXTENDED_DOLPHIN_DOS)) {
            fprintf(stderr, "ERROR: Transwarp encoding is not supported for non-D64 images\n");
            return -1;
        }

        if (filename_g64 != NULL) {
            fprintf(stderr, "ERROR: G64 output is only supported for non-extended D64 images\n");
            return -1;
        }
    }

    /* Check for unsupported settings for D81 */
    if (type == IMAGE_D81) {
        if (default_sector_interleave_set) {
            fprintf(stderr, "ERROR: -S is not supported for D81 images\n");
            return -1;
        }
        if (sector_interleave_set) {
            fprintf(stderr, "ERROR: -s is not supported for D81 images\n");
            return -1;
        }
        if (new_track_start_sector_set) {
            fprintf(stderr, "ERROR: -F is not supported for D81 images\n");
            return -1;
        }
        if (file_start_sector_set) {
            fprintf(stderr, "ERROR: -b is not supported for D81 images\n");
            return -1;
        }
    }

    /* Change locale from C to default to allow unicode printouts */
    if(unicode != 0) {
        setlocale(LC_ALL, "");
    }

    /* quiet has precedence over verbose */
    if(quiet) {
        verbose = 0;
    }

    /* open image */
    unsigned int imagesize = image_size(type);
    unsigned char* image = (unsigned char*)calloc(imagesize, sizeof(unsigned char));
    if (image == NULL) {
        fprintf(stderr, "ERROR: Memory allocation error\n");
        return -1;
    }
    FILE* f = fopen(imagepath, "rb");
    if (f == NULL) {
        modified = 1;
        new_image = true;
        if (!quiet) {
            printf("Adding %d files to new image %s\n", num_files, basename((unsigned char*)imagepath));
        }
        initialize_directory(type, image, header, id, bam_message, shadowdirtrack, usedirtrack);
    } else {
        if (!quiet && !(tool_only && num_files == 0)) {
            printf("Adding %d files to existing image %s\n", num_files, basename((unsigned char*)imagepath));
        }
        size_t read_size = fread(image, 1, imagesize, f);
        fclose(f);
        if (read_size != imagesize) {
            if (((type == IMAGE_D64_EXTENDED_SPEED_DOS) || (type == IMAGE_D64_EXTENDED_DOLPHIN_DOS)) && (read_size == D64SIZE)) {
                /* Clear extra tracks */
                memset(image + image_size(IMAGE_D64), 0, image_size(type) - image_size(IMAGE_D64));

                /* Mark all extra sectors unused */
                for (unsigned int t = D64NUMTRACKS + 1; t <= image_num_tracks(type); t++) {
                    for (int s = 0; s < num_sectors(type, t); s++) {
                        mark_sector(type, image, t, s, 1 /* free */);
                    }
                }
            } else {
                fprintf(stderr, "ERROR: Wrong filesize: expected to read %u bytes, but read %u bytes\n", imagesize, (unsigned int) read_size);
                return -1;
            }
        }
        if (do_repair) {
            int c = tool_repair(type, image);
            if (c == 2) {
                free(image);
                return 2;
            }
            if (c == 0) {
                modified = 1;
            }
        }
        if (dovalidate) {
            /* -V: the report of --check; alone it is --check, with changes
               nothing is written unless the image is clean */
            int c = tool_check(type, image);
            if (!modified && num_files == 0 && num_patches == 0 && num_renames == 0 && num_dirmoves == 0
                && num_deletions == 0 && num_delete_numbers == 0) {
                free(image);
                return c;
            }
            if (c != 0) {
                fprintf(stderr, "ERROR: -V: the image is not clean (see above), nothing is written%s\n",
                        c == 1 ? "; cit --repair helps" : "");
                free(image);
                return c;
            }
        }
        for (int k = 0; k < num_renames; k++) {
            if (!tool_rename(type, image, rename_numbers[k], rename_names[k])) {
                free(image);
                return -1;
            }
        }
        for (int k = 0; k < num_dirmoves; k++) {
            if (!move_dir_entry(type, image, dirmoves[k][0], dirmoves[k][1])) {
                free(image);
                return -1;
            }
        }
        if (num_deletions > 0 || num_delete_numbers > 0) {
            int d = tool_delete(type, image, deletions, num_deletions, delete_numbers, num_delete_numbers);
            if (d < 0) {
                free(image);
                return -1;
            }
            if (d == 0) {
                fprintf(stderr, "ERROR: --delete: no file matches\n");
                free(image);
                return -1;
            }
        }
        if (restore_level >= 0) {
            restore(type, image, restore_level, files);
        }
        if (set_header) {
            update_directory(type, image, header, id, bam_message, shadowdirtrack);
        }
    }

    /* a new 8070 hard disk gets the system files ASTERISK and COPY, an
       existing one with --8070-system */
    bool place_hd_system = hd8070(type) && (new_image || hd_system);
    int num_sys = 0;
    if (place_hd_system) {
        int n = hd8070_add_system_files(type, image, new_image, files, num_files,
                                        defaultSectorInterleave, default_first_sector_new_track);
        num_sys = n - num_files;
        num_files = n;
    } else if (hd_system) {
        fprintf(stderr, "ERROR: --8070-system: the image is no 8070 hard disk (D70)\n");
        free(image);
        return -1;
    }

    /* Print command line before adding anything to the image */
    if(print_art_commandline) {
        convert_to_commandline(type, image);
    }

    /* Extract files */
    extract_files(type, image, extractions, extract_converted, num_extractions);

    /* Looking into the image */
    if (do_sums) {
        tool_sums(type, image);
    }
    if (layout_pattern != NULL) {
        tool_layout(type, image, layout_pattern);
    }
    if (do_json) {
        tool_json(type, image);
    }
    if (do_check) {
        int c = tool_check(type, image);
        retval = (c > retval) ? c : retval;
    }
    if (diff_path != NULL) {
        int d = tool_diff(type, image, diff_path);
        retval = (d < 0) ? -1 : (d > 0) ? 1 : retval;
    }
    for (int k = 0; k < num_tool_args; k++) {
        bool ok = tool_is_poke[k] ? tool_poke(type, image, tool_args[k]) : tool_block(type, image, tool_args[k]);
        if (!ok) {
            free(image);
            return -1;
        }
    }
    if (tool_only && !modified && num_files == 0 && num_patches == 0) {
        free(image);
        return retval;
    }

    /* Apply patches */
    apply_patches(type, image, patches, num_patches);

    /* the system files of the 8070 first, where the DOS (and VICE's c1541)
       puts them */
    if (num_sys > 0) {
        alloc_mode_t saved = alloc_mode;
        alloc_mode = ALLOC_DOS;
        for (int i = 0; i < num_sys; i++) {
            create_dir_entries(type, image, files + i, 1, dir_sector_interleave, shadowdirtrack, nooverwrite);
            write_files(type, image, files + i, 1, usedirtrack, dirtracksplit, shadowdirtrack, numdirblocks, dir_sector_interleave, allocation_strategy, NULL);
        }
        alloc_mode = saved;
    }
    {
    imagefile *ufiles = files + num_sys;   /* the files of the user */
    int unum = num_files - num_sys;

    bool any_loop = false;
    for (int i = 0; i < unum; i++) {
        any_loop |= ufiles[i].loop_file;
    }
    if (hddos(type) && alloc_mode == ALLOC_DOS && !any_loop) {
        /* HD-DOS takes a new directory block from the same allocation as
           the data, when the file that needs it is opened: one file after
           the other, directory entry first */
        int all = unum;
        for (int i = 0; i < all; i++) {
            unum = 1;
            create_dir_entries(type, image, ufiles + i, 1, dir_sector_interleave, shadowdirtrack, nooverwrite);
            write_files(type, image, ufiles + i, 1, usedirtrack, dirtracksplit, shadowdirtrack, numdirblocks, dir_sector_interleave, allocation_strategy, NULL);
        }
        unum = all;
    } else {
        /* Create directory entries */
        create_dir_entries(type, image, ufiles, unum, dir_sector_interleave, shadowdirtrack, nooverwrite);

        /* Write files and mark sectors in BAM */
        write_files(type, image, ufiles, unum, usedirtrack, dirtracksplit, shadowdirtrack, numdirblocks, dir_sector_interleave, allocation_strategy,
                    (dirpos == 1) ? dirpos_name : NULL);
    }

    if (dirpos > 0 && !swap_dir_entries(type, image, dirpos_name, dirpos)) {
        return -1;
    }
    }
    if (place_hd_system && !hd8070_place_system_files(type, image) && hd_system) {
        retval = 1;
    }

    /* Print allocation info */
    if (verbose) {
        print_file_allocation(type, image, files, num_files);
    }
    int blocks_free = check_bam(type, image);

    /* Print directory */
    if (!quiet) {
        print_directory(type, image, blocks_free);
    }

    /* Show directory issues if present */
    if(dir_error != DIR_OK) {
        fprintf(stdout, "WARNING: %s\n", dir_error_string[dir_error]);
    }

    /* Save image */
    if(modified) {
        f = fopen(imagepath, "wb");
        if (f == NULL || fwrite(image, imagesize, 1, f) != 1) {
            fprintf(stderr, "ERROR: Failed to write %s\n", imagepath);
            retval = -1;
        }
        if (f != NULL) {
            fclose(f);
        }
    }

    /* Save optional g64 image */
    if (filename_g64 != NULL) {
        /* retval might be set to -1 already.  Thus we need to take its
        previous state and OR it with the following return value. */
        retval |= generate_uniformat_g64(image, filename_g64);
    }

    /* Krill's loader runs on the 1541 only: the check is for D41 images */
    if (!ignore_collision && ((type == IMAGE_D64 && !d40) || extended) && check_hashes(type, image)) {
        fprintf(stderr, "\nERROR: Filename hash collision detected; image is not compatible with Krill's loader. Use -m to ignore this error.\n");
        retval = -1;
    }

    free(image);
    for (int k = 0; k < num_files; k++) {
        free(files[k].data_alloc);
        free(files[k].name_alloc);
    }

    return retval;
}
