/*
 * tools.c - looking into images (for tests and repairs)
 *
 *   --sums      checksums of every file in an image, or of any other file
 *
 * These only read the image; when nothing else is asked for, cit stops
 * after them without listing or writing the image.
 *
 * SPDX-License-Identifier: MIT (same terms as cc1541, see LICENSE)
 */

#include "cit.h"

/* CRC-32 as zip, PNG and the crc32 tools use it (polynomial $EDB88320) */
unsigned long
crc32_of(const unsigned char *data, int size)
{
    unsigned long crc = 0xffffffffUL;
    for (int i = 0; i < size; i++) {
        crc ^= data[i];
        for (int k = 0; k < 8; k++) {
            crc = (crc >> 1) ^ (0xedb88320UL & (0UL - (crc & 1)));
        }
    }
    return crc ^ 0xffffffffUL;
}

/* CRC-16 with polynomial $1021: start 0 is XMODEM, start $FFFF is
   CCITT-FALSE (often just called CRC16 CCITT) */
static unsigned int
crc16_1021(const unsigned char *data, long size, unsigned int crc)
{
    for (long i = 0; i < size; i++) {
        crc ^= (unsigned int)data[i] << 8;
        for (int k = 0; k < 8; k++) {
            crc = (crc & 0x8000) ? ((crc << 1) ^ 0x1021) : (crc << 1);
        }
        crc &= 0xffff;
    }
    return crc;
}

/* CRC-16/ARC (polynomial $8005 reflected, start 0), as ARC and LHA */
static unsigned int
crc16_arc(const unsigned char *data, long size)
{
    unsigned int crc = 0;
    for (long i = 0; i < size; i++) {
        crc ^= data[i];
        for (int k = 0; k < 8; k++) {
            crc = (crc & 1) ? ((crc >> 1) ^ 0xa001) : (crc >> 1);
        }
    }
    return crc;
}

/* MD5 (RFC 1321) */
static uint32_t
rol32(uint32_t x, int n)
{
    return (x << n) | (x >> (32 - n));
}

static void
md5_of(const unsigned char *data, long size, unsigned char out[16])
{
    static const int r[64] = {
        7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22,
        5, 9, 14, 20, 5, 9, 14, 20, 5, 9, 14, 20, 5, 9, 14, 20,
        4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23,
        6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21
    };
    static const uint32_t k[64] = {
        0xd76aa478, 0xe8c7b756, 0x242070db, 0xc1bdceee,
        0xf57c0faf, 0x4787c62a, 0xa8304613, 0xfd469501,
        0x698098d8, 0x8b44f7af, 0xffff5bb1, 0x895cd7be,
        0x6b901122, 0xfd987193, 0xa679438e, 0x49b40821,
        0xf61e2562, 0xc040b340, 0x265e5a51, 0xe9b6c7aa,
        0xd62f105d, 0x02441453, 0xd8a1e681, 0xe7d3fbc8,
        0x21e1cde6, 0xc33707d6, 0xf4d50d87, 0x455a14ed,
        0xa9e3e905, 0xfcefa3f8, 0x676f02d9, 0x8d2a4c8a,
        0xfffa3942, 0x8771f681, 0x6d9d6122, 0xfde5380c,
        0xa4beea44, 0x4bdecfa9, 0xf6bb4b60, 0xbebfbc70,
        0x289b7ec6, 0xeaa127fa, 0xd4ef3085, 0x04881d05,
        0xd9d4d039, 0xe6db99e5, 0x1fa27cf8, 0xc4ac5665,
        0xf4292244, 0x432aff97, 0xab9423a7, 0xfc93a039,
        0x655b59c3, 0x8f0ccc92, 0xffeff47d, 0x85845dd1,
        0x6fa87e4f, 0xfe2ce6e0, 0xa3014314, 0x4e0811a1,
        0xf7537e82, 0xbd3af235, 0x2ad7d2bb, 0xeb86d391
    };
    uint32_t h[4] = { 0x67452301, 0xefcdab89, 0x98badcfe, 0x10325476 };
    long blocks = (size + 8) / 64 + 1;
    for (long b = 0; b < blocks; b++) {
        unsigned char chunk[64];
        for (int i = 0; i < 64; i++) {
            long p = b * 64 + i;
            if (p < size) {
                chunk[i] = data[p];
            } else if (p == size) {
                chunk[i] = 0x80;
            } else if (p >= blocks * 64 - 8) {
                int byte = (int)(p - (blocks * 64 - 8));
                chunk[i] = (unsigned char)(((uint64_t)size * 8) >> (8 * byte));
            } else {
                chunk[i] = 0;
            }
        }
        uint32_t w[16];
        for (int i = 0; i < 16; i++) {
            w[i] = (uint32_t)chunk[4 * i] | ((uint32_t)chunk[4 * i + 1] << 8)
                   | ((uint32_t)chunk[4 * i + 2] << 16) | ((uint32_t)chunk[4 * i + 3] << 24);
        }
        uint32_t a = h[0], bb = h[1], c = h[2], d = h[3];
        for (int i = 0; i < 64; i++) {
            uint32_t f;
            int g;
            if (i < 16) {
                f = (bb & c) | (~bb & d);
                g = i;
            } else if (i < 32) {
                f = (d & bb) | (~d & c);
                g = (5 * i + 1) % 16;
            } else if (i < 48) {
                f = bb ^ c ^ d;
                g = (3 * i + 5) % 16;
            } else {
                f = c ^ (bb | ~d);
                g = (7 * i) % 16;
            }
            uint32_t t = d;
            d = c;
            c = bb;
            bb = bb + rol32(a + f + k[i] + w[g], r[i]);
            a = t;
        }
        h[0] += a;
        h[1] += bb;
        h[2] += c;
        h[3] += d;
    }
    for (int i = 0; i < 16; i++) {
        out[i] = (unsigned char)(h[i / 4] >> (8 * (i % 4)));
    }
}

/* SHA-1 (FIPS 180) */
static void
sha1_of(const unsigned char *data, long size, unsigned char out[20])
{
    uint32_t h[5] = { 0x67452301, 0xefcdab89, 0x98badcfe, 0x10325476, 0xc3d2e1f0 };
    long blocks = (size + 8) / 64 + 1;
    for (long b = 0; b < blocks; b++) {
        unsigned char chunk[64];
        for (int i = 0; i < 64; i++) {
            long p = b * 64 + i;
            if (p < size) {
                chunk[i] = data[p];
            } else if (p == size) {
                chunk[i] = 0x80;
            } else if (p >= blocks * 64 - 8) {
                int byte = 7 - (int)(p - (blocks * 64 - 8));
                chunk[i] = (unsigned char)(((uint64_t)size * 8) >> (8 * byte));
            } else {
                chunk[i] = 0;
            }
        }
        uint32_t w[80];
        for (int i = 0; i < 16; i++) {
            w[i] = ((uint32_t)chunk[4 * i] << 24) | ((uint32_t)chunk[4 * i + 1] << 16)
                   | ((uint32_t)chunk[4 * i + 2] << 8) | (uint32_t)chunk[4 * i + 3];
        }
        for (int i = 16; i < 80; i++) {
            w[i] = rol32(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
        }
        uint32_t a = h[0], bb = h[1], c = h[2], d = h[3], e = h[4];
        for (int i = 0; i < 80; i++) {
            uint32_t f, k;
            if (i < 20) {
                f = (bb & c) | (~bb & d);
                k = 0x5a827999;
            } else if (i < 40) {
                f = bb ^ c ^ d;
                k = 0x6ed9eba1;
            } else if (i < 60) {
                f = (bb & c) | (bb & d) | (c & d);
                k = 0x8f1bbcdc;
            } else {
                f = bb ^ c ^ d;
                k = 0xca62c1d6;
            }
            uint32_t t = rol32(a, 5) + f + e + k + w[i];
            e = d;
            d = c;
            c = rol32(bb, 30);
            bb = a;
            a = t;
        }
        h[0] += a;
        h[1] += bb;
        h[2] += c;
        h[3] += d;
        h[4] += e;
    }
    for (int i = 0; i < 20; i++) {
        out[i] = (unsigned char)(h[i / 4] >> (24 - 8 * (i % 4)));
    }
}

/* all checksums of a file. cbm is the sum the CBM ROMs check: every byte
   added with the carry of the addition before (ADC without CLC), the last
   carry added at the end; a ROM of 2, 4 or 8 KB gives the high byte of
   its start address ($E0 for a ROM at $E000) */
void
sums_of(const unsigned char *data, long size, file_sums *s)
{
    s->crc32 = crc32_of(data, (int)size);
    s->crc16_xmodem = crc16_1021(data, size, 0);
    s->crc16_ccitt = crc16_1021(data, size, 0xffff);
    s->crc16_arc = crc16_arc(data, size);
    unsigned int x = 0, a = 0, c = 0;
    unsigned long sum = 0;
    for (long i = 0; i < size; i++) {
        x ^= data[i];
        a += data[i] + c;
        c = a >> 8;
        a &= 0xff;
        sum += data[i];
    }
    s->xor8 = (unsigned char)x;
    s->cbm = (unsigned char)((a + c) & 0xff);
    s->sum32 = sum & 0xffffffffUL;
    s->sum16 = (unsigned int)(sum & 0xffff);
    s->sum8 = (unsigned char)(sum & 0xff);
    md5_of(data, size, s->md5);
    sha1_of(data, size, s->sha1);
}

static void
print_hex(const unsigned char *b, int n)
{
    for (int i = 0; i < n; i++) {
        printf("%02x", b[i]);
    }
}

/* CBM ROM sum of a part */
static unsigned int
cbm_sum(const unsigned char *data, long size)
{
    unsigned int a = 0, c = 0;
    for (long i = 0; i < size; i++) {
        a += data[i] + c;
        c = a >> 8;
        a &= 0xff;
    }
    return (a + c) & 0xff;
}

/* a CBM ROM chip of this size sums up to the high byte of its start
   address: prints " (ROM at $D000)" when the sum fits such an address */
static void
print_rom_hint(unsigned int sum, long size)
{
    long start = (long)sum << 8;
    if ((size == 2048 || size == 4096 || size == 8192) && start % size == 0 && start + size <= 0x10000) {
        printf(" (ROM at $%04lX)", start);
    }
}

/* the checksums, indented; for a dump of several ROM chips also the CBM
   sum of every 2K, 4K and 8K part */
static void
print_sums(const char *indent, const file_sums *s, const unsigned char *data, long size)
{
    printf("%scrc32 %08lx  crc16/xmodem %04x  crc16/ccitt %04x  crc16/arc %04x\n",
           indent, s->crc32, s->crc16_xmodem, s->crc16_ccitt, s->crc16_arc);
    printf("%ssum32 %08lx  sum16 %04x  sum $%02x  xor $%02x  cbm $%02x",
           indent, s->sum32, s->sum16, s->sum8, s->xor8, s->cbm);
    print_rom_hint(s->cbm, size);
    printf("\n");
    for (long part = 2048; part <= 8192; part *= 2) {
        if (size > part && size % part == 0 && size <= 0x10000) {
            printf("%scbm per %ldK:", indent, part / 1024);
            for (long i = 0; i < size; i += part) {
                unsigned int c = cbm_sum(data + i, part);
                printf(" $%02x", c);
                print_rom_hint(c, part);
            }
            printf("\n");
        }
    }
    printf("%smd5   ", indent);
    print_hex(s->md5, 16);
    printf("  sha1 ");
    print_hex(s->sha1, 20);
    printf("\n");
}

static const char *
type_name(int filetype)
{
    static const char *names[] = { "del", "seq", "prg", "usr", "rel", "???", "???", "???" };
    return names[filetype & 7];
}

/* name as ASCII in quotes, padded for a column */
static void
print_name(const unsigned char *name)
{
    char a[3 * FILENAMEMAXSIZE + 1];
    petscii2ascii((unsigned char *)name, a, FILENAMEMAXSIZE, false);
    char q[3 * FILENAMEMAXSIZE + 3];
    snprintf(q, sizeof q, "\"%s\"", a);
    printf("%-18s", q);
}

/* --sums on an image: number, name, type, blocks shown, bytes and the
   checksums of the data (REL: the data blocks, not the index); entries
   without blocks show "-", entries that share the blocks of another one
   name it */
void
tool_sums(image_type type, const unsigned char *image)
{
    source_file *f;
    int n = read_source_files(type, image, &f, false);
    printf("  #  name               type blocks    bytes\n");
    for (int i = 0; i < n; i++) {
        printf("%3d  ", i + 1);
        print_name(f[i].name);
        printf(" %c%s%c %6d", (f[i].filetype & 0x80) ? ' ' : '*', type_name(f[i].filetype),
               (f[i].filetype & 0x40) ? '<' : ' ', f[i].shown_blocks);
        const source_file *d = (f[i].kind == ENTRY_LINK) ? &f[f[i].link] : &f[i];
        if (f[i].kind == ENTRY_DUMMY) {
            printf(" %8s  no blocks\n", "-");
        } else if (d->broken) {
            printf(" %8s  broken block chain\n", "-");
        } else {
            printf(" %8d", d->size);
            if (f[i].kind == ENTRY_LINK) {
                printf("  same blocks as %d", f[i].link + 1);
            }
            if ((f[i].filetype & 7) == FILETYPEREL) {
                printf("  record length %d", f[i].record_length);
            } else if ((f[i].filetype & 7) == FILETYPEPRG && d->size >= 2) {
                printf("  load $%04x", d->data[0] | (d->data[1] << 8));
            }
            printf("\n");
            file_sums s;
            sums_of(d->data, d->size, &s);
            print_sums("     ", &s, d->data, d->size);
        }
    }
    for (int i = 0; i < n; i++) {
        free(f[i].data);
    }
    free(f);
}

/* true if the path ends in .d followed by two characters (d64, d81, ...) */
static bool
image_extension(const char *path)
{
    size_t l = strlen(path);
    return l >= 4 && path[l - 4] == '.' && tolower((unsigned char)path[l - 3]) == 'd';
}

/* cit --sums file...: the checksums of every file; an image (extension .dxx
   and a known size) also lists its files. Returns 0, or -1 if a file could
   not be read */
int
tool_sums_files(int count, char **paths)
{
    int retval = 0;
    for (int i = 0; i < count; i++) {
        unsigned char *data;
        long size;
        if (read_whole_file(paths[i], &data, &size) != 0) {
            fprintf(stderr, "ERROR: Could not read %s\n", paths[i]);
            retval = -1;
            continue;
        }
        if (i > 0) {
            printf("\n");
        }
        printf("%s  %ld bytes", paths[i], size);
        size_t l = strlen(paths[i]);
        if (size >= 2 && l >= 4 && strcasecmp(paths[i] + l - 4, ".prg") == 0) {
            printf("  load $%04x", data[0] | (data[1] << 8));
        }
        bool error_table;
        int t = image_extension(paths[i]) ? type_from_size(size, &error_table) : -1;
        if (t >= 0) {
            printf("  %s image%s", fmt((image_type)t)->name, error_table ? " with error table" : "");
        }
        printf("\n");
        file_sums s;
        sums_of(data, size, &s);
        print_sums("  ", &s, data, size);
        if (t >= 0) {
            printf("\n");
            tool_sums((image_type)t, data);
        }
        free(data);
    }
    return retval;
}

/* prints a list of blocks, 12 per line */
static void
print_blocks(image_type type, const char *label, const ts_block *b, int n)
{
    printf("  %-6s", label);
    for (int i = 0; i < n; i++) {
        if (i > 0 && i % 12 == 0) {
            printf("\n  %-6s", "");
        }
        char ts[16];
        snprintf(ts, sizeof ts, "%s", ts_name(type, b[i].track, b[i].sector));
        char *slash = strchr(ts, '/');
        *slash = 0;
        printf(" %3s/%-3s", ts, slash + 1);
    }
    printf("  (%d)\n", n);
}

/* --layout pattern: the blocks of every matching file in chain order; REL
   files also with their index (super side sector, side sectors) */
void
tool_layout(image_type type, const unsigned char *image, const char *pattern)
{
    unsigned char ppattern[FILENAMEMAXSIZE];
    evalhexescape((unsigned char *)pattern, ppattern, FILENAMEMAXSIZE, FILENAMEEMPTYCHAR);
    char *blockmap = calloc(image_num_blocks(type), 1);
    ts_block *chain = malloc(sizeof(ts_block) * image_num_blocks(type));
    char *seen = calloc(image_num_blocks(type), 1);
    if (blockmap == NULL || chain == NULL || seen == NULL) {
        fprintf(stderr, "ERROR: Memory allocation error\n");
        exit(-1);
    }
    int dt = dirtrack(type);
    int ds = first_dir_sector(type);
    int offset = 0;
    int number = 0;
    do {
        const unsigned char *e = image + linear_sector(type, dt, ds) * BLOCKSIZE + offset;
        if (e[FILETYPEOFFSET] == 0) {
            continue;
        }
        number++;
        if (!match_filename(ppattern, (unsigned char *)e + FILENAMEOFFSET)) {
            continue;
        }
        printf("%3d ", number);
        print_name(e + FILENAMEOFFSET);
        printf(" %s, %d blocks shown, entry in %s\n", type_name(e[FILETYPEOFFSET]),
               e[FILEBLOCKSLOOFFSET] | (e[FILEBLOCKSHIOFFSET] << 8), ts_name(type, dt, ds));
        if (is_transwarp_file(image, linear_sector(type, dt, ds) * BLOCKSIZE + offset)) {
            printf("  Transwarp file: the entry points to the loader, data from track %d on\n",
                   e[TRANSWARPTRACKOFFSET]);
        }
        int t, s;
        ts_get(type, e + FILETRACKOFFSET, &t, &s);
        if (t == no_track(type)) {
            printf("  no blocks\n");
            continue;
        }
        /* data chain, stops at an invalid block or a loop */
        int n = 0;
        const char *problem = NULL;
        memset(seen, 0, image_num_blocks(type));
        while (t != no_track(type)) {
            int b = linear_sector(type, t, s);
            if (b < 0) {
                problem = "invalid track/sector";
                break;
            }
            if (seen[b]) {
                problem = "loop";
                break;
            }
            seen[b] = 1;
            chain[n].track = t;
            chain[n].sector = s;
            n++;
            link_get(type, image + b * BLOCKSIZE, &t, &s);
        }
        print_blocks(type, "data", chain, n);
        if (problem != NULL) {
            printf("  chain broken after %d blocks: %s (%s)\n", n, problem, ts_name(type, t, s));
        } else if (n > 0) {
            const unsigned char *last = image + linear_sector(type, chain[n - 1].track, chain[n - 1].sector) * BLOCKSIZE;
            printf("  last block holds %d bytes\n", link_last(type, last) - 1);
        }
        if ((e[FILETYPEOFFSET] & 7) == FILETYPEREL) {
            ts_block index[REL_MAX_INDEX_BLOCKS];
            int ni = rel_index_blocks(type, image, e, index, REL_MAX_INDEX_BLOCKS);
            if (ni < 0) {
                printf("  index broken\n");
            } else {
                int first = 0;
                if (ni > 0 && image[linear_sector(type, index[0].track, index[0].sector) * BLOCKSIZE + 2] == 0xfe) {
                    printf("  super side sector %s\n", ts_name(type, index[0].track, index[0].sector));
                    first = 1;
                }
                print_blocks(type, "side", index + first, ni - first);
                const char *r = rel_check_index(type, image, e);
                printf("  record length %d, index %s\n", e[0x17], r ? r : "matches the data blocks");
            }
        }
    } while (next_dir_entry(type, image, &dt, &ds, &offset, blockmap));
    free(seen);
    free(chain);
    free(blockmap);
}

/* a number: decimal, or hex with $ or 0x in front; returns the rest of the
   string, NULL on error */
static const char *
parse_number(const char *s, int *value)
{
    int base = 10;
    if (*s == '$') {
        base = 16;
        s++;
    } else if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) {
        base = 16;
        s += 2;
    }
    char *end;
    long v = strtol(s, &end, base);
    if (end == s) {
        return NULL;
    }
    *value = (int)v;
    return end;
}

/* "track/sector" of an image block; returns the rest, NULL on error */
static const char *
parse_block(image_type type, const char *s, int *track, int *sector)
{
    s = parse_number(s, track);
    if (s == NULL || *s != '/') {
        return NULL;
    }
    s = parse_number(s + 1, sector);
    if (s == NULL || user_block(type, *track, *sector) < 0) {
        return NULL;
    }
    *sector = sector_index(type, *track, *sector);
    return s;
}

/* --block t/s: hex dump of one block */
bool
tool_block(image_type type, const unsigned char *image, const char *arg)
{
    int t, s;
    const char *rest = parse_block(type, arg, &t, &s);
    if (rest == NULL || *rest != 0) {
        fprintf(stderr, "ERROR: --block: no block %s in this image (track/sector)\n", arg);
        return false;
    }
    const unsigned char *b = image + linear_sector(type, t, s) * BLOCKSIZE;
    printf("block %s (offset $%06x in the image)\n", ts_name(type, t, s), linear_sector(type, t, s) * BLOCKSIZE);
    for (int row = 0; row < BLOCKSIZE; row += 16) {
        printf("%02x:", row);
        for (int k = 0; k < 16; k++) {
            printf("%s%02x", (k == 8) ? "  " : " ", b[row + k]);
        }
        printf("  ");
        for (int k = 0; k < 16; k++) {
            unsigned char c = b[row + k] & 0x7f;
            putchar((c >= 0x20 && c < 0x7f) ? c : '.');
        }
        printf("\n");
    }
    return true;
}

/* --poke t/s:offset=value[,value...]: sets bytes of a block (for test cases
   and patches); the offset may not leave the block */
bool
tool_poke(image_type type, unsigned char *image, const char *arg)
{
    int t, s, offset;
    const char *p = parse_block(type, arg, &t, &s);
    if (p == NULL || *p != ':' || (p = parse_number(p + 1, &offset)) == NULL || *p != '=') {
        fprintf(stderr, "ERROR: --poke: expected track/sector:offset=value[,value...], got %s\n", arg);
        return false;
    }
    unsigned char *b = image + linear_sector(type, t, s) * BLOCKSIZE;
    do {
        int v;
        p = parse_number(p + 1, &v);
        if (p == NULL || v < 0 || v > 255 || offset < 0 || offset >= BLOCKSIZE) {
            fprintf(stderr, "ERROR: --poke: value or offset out of range in %s\n", arg);
            return false;
        }
        b[offset++] = (unsigned char)v;
    } while (*p == ',');
    if (*p != 0) {
        fprintf(stderr, "ERROR: --poke: unexpected \"%s\" in %s\n", p, arg);
        return false;
    }
    return true;
}

/* block chain from t/s, -1 if it is broken (invalid block or loop) */
static int
get_chain(image_type type, const unsigned char *image, int t, int s, ts_block *chain, int max, char *seen)
{
    int n = 0;
    memset(seen, 0, image_num_blocks(type));
    while (t != no_track(type)) {
        int b = linear_sector(type, t, s);
        if (b < 0 || seen[b] || n >= max) {
            return -1;
        }
        seen[b] = 1;
        chain[n].track = t;
        chain[n].sector = s;
        n++;
        link_get(type, image + b * BLOCKSIZE, &t, &s);
    }
    return n;
}

/* for every block: how many bytes count (0 = free/unused, 256 = all);
   the last block of a file counts up to its end marker */
static void
used_bytes(image_type type, const unsigned char *image, int *count, char *seen, ts_block *chain)
{
    int nb = image_num_blocks(type);
    for (int i = 0; i < nb; i++) {
        count[i] = 0;
    }
    for (int t = first_track(type); t <= (int)image_num_tracks(type); t++) {
        for (int s = 0; s < num_sectors(type, t); s++) {
            if ((t == 0 && fmt(type)->track0) || !is_sector_free(type, image, t, s, 0, 0) || is_system_block(type, t, s)) {
                count[linear_sector(type, t, s)] = BLOCKSIZE;
            }
        }
    }
    char *blockmap = calloc(nb, 1);
    if (blockmap == NULL) {
        fprintf(stderr, "ERROR: Memory allocation error\n");
        exit(-1);
    }
    int dt = dirtrack(type);
    int ds = first_dir_sector(type);
    int offset = 0;
    do {
        const unsigned char *e = image + linear_sector(type, dt, ds) * BLOCKSIZE + offset;
        int et, es;
        ts_get(type, e + FILETRACKOFFSET, &et, &es);
        if (e[FILETYPEOFFSET] == 0 || et == no_track(type)) {
            continue;
        }
        int n = get_chain(type, image, et, es, chain, nb, seen);
        if (n > 0) {
            int last = linear_sector(type, chain[n - 1].track, chain[n - 1].sector);
            count[last] = link_last(type, image + last * BLOCKSIZE) + 1; /* bytes 0 .. end marker */
        }
    } while (next_dir_entry(type, image, &dt, &ds, &offset, blockmap));
    free(blockmap);
}

/* --diff other: compares the image with another one, part by part. Returns
   the number of differences (0 = the same, apart from buffer rests behind
   file ends and the contents of free blocks). */
int
tool_diff(image_type type, const unsigned char *image, const char *other_path)
{
    image_type otype;
    unsigned char *other;
    if (load_source_image(other_path, &otype, &other) < 0) {
        return -1;
    }
    int diffs = 0;
    bool same_format = (otype == type);
    if (!same_format) {
        printf("format: %s here, %s in %s - only directory and contents are compared\n",
               fmt(type)->name, fmt(otype)->name, other_path);
    }

    /* header */
    const unsigned char *h1 = image + linear_sector(type, dirtrack(type), header_sector(type)) * BLOCKSIZE;
    const unsigned char *h2 = other + linear_sector(otype, dirtrack(otype), header_sector(otype)) * BLOCKSIZE;
    if (memcmp(h1 + fmt(type)->header_offset, h2 + fmt(otype)->header_offset, FILENAMEMAXSIZE) != 0) {
        printf("header: disk names differ\n");
        diffs++;
    }
    if (memcmp(h1 + fmt(type)->id_offset, h2 + fmt(otype)->id_offset, 5) != 0) {
        printf("header: disk ids differ\n");
        diffs++;
    }

    /* directory and files, entry by entry */
    source_file *f1;
    source_file *f2;
    int n1 = read_source_files(type, image, &f1, false);
    int n2 = read_source_files(otype, other, &f2, false);
    if (n1 != n2) {
        printf("directory: %d entries here, %d in the other image\n", n1, n2);
        diffs++;
    }
    int nb = image_num_blocks(type) > image_num_blocks(otype) ? image_num_blocks(type) : image_num_blocks(otype);
    ts_block *c1 = malloc(sizeof(ts_block) * nb);
    ts_block *c2 = malloc(sizeof(ts_block) * nb);
    char *seen = calloc(nb, 1);
    if (c1 == NULL || c2 == NULL || seen == NULL) {
        fprintf(stderr, "ERROR: Memory allocation error\n");
        exit(-1);
    }
    for (int i = 0; i < n1 && i < n2; i++) {
        const source_file *a = &f1[i];
        const source_file *b = &f2[i];
        char name[3 * FILENAMEMAXSIZE + 1];
        petscii2ascii((unsigned char *)a->name, name, FILENAMEMAXSIZE, false);
        bool head = false;
#define ENTRY_HEAD() do { if (!head) { printf("entry %d \"%s\":\n", i + 1, name); head = true; } diffs++; } while (0)
        if (memcmp(a->name, b->name, FILENAMEMAXSIZE) != 0) {
            char other_name[3 * FILENAMEMAXSIZE + 1];
            petscii2ascii((unsigned char *)b->name, other_name, FILENAMEMAXSIZE, false);
            ENTRY_HEAD();
            printf("  name \"%s\" in the other image\n", other_name);
        }
        if (a->filetype != b->filetype) {
            ENTRY_HEAD();
            printf("  type $%02x here, $%02x in the other image\n", a->filetype, b->filetype);
        }
        if (a->shown_blocks != b->shown_blocks) {
            ENTRY_HEAD();
            printf("  %d blocks shown here, %d in the other image\n", a->shown_blocks, b->shown_blocks);
        }
        const source_file *da = (a->kind == ENTRY_LINK) ? &f1[a->link] : a;
        const source_file *db = (b->kind == ENTRY_LINK) ? &f2[b->link] : b;
        if (a->kind != b->kind) {
            ENTRY_HEAD();
            printf("  kind of entry differs (file, no blocks, same blocks as another)\n");
        } else if (da->broken != db->broken) {
            ENTRY_HEAD();
            printf("  block chain broken %s\n", da->broken ? "here" : "in the other image");
        } else if (a->kind != ENTRY_DUMMY) {
            if (da->size != db->size || (da->size > 0 && memcmp(da->data, db->data, da->size) != 0)) {
                ENTRY_HEAD();
                printf("  contents differ: %d bytes crc32 %08lx here, %d bytes crc32 %08lx there\n",
                       da->size, crc32_of(da->data, da->size), db->size, crc32_of(db->data, db->size));
            }
            if ((a->filetype & 7) == FILETYPEREL && a->record_length != b->record_length) {
                ENTRY_HEAD();
                printf("  record length %d here, %d there\n", a->record_length, b->record_length);
            }
            if (same_format) {
                int l1 = get_chain(type, image, a->start_track, a->start_sector, c1, nb, seen);
                int l2 = get_chain(otype, other, b->start_track, b->start_sector, c2, nb, seen);
                int k = 0;
                while (k < l1 && k < l2 && c1[k].track == c2[k].track && c1[k].sector == c2[k].sector) {
                    k++;
                }
                if (k < l1 || k < l2) {
                    ENTRY_HEAD();
                    if (k < l1 && k < l2) {
                        printf("  layout differs from block %d on: %s here, %s there\n",
                               k + 1, ts_name(type, c1[k].track, c1[k].sector), ts_name(otype, c2[k].track, c2[k].sector));
                    } else {
                        printf("  chains of %d and %d blocks\n", l1, l2);
                    }
                }
            }
        }
#undef ENTRY_HEAD
    }
    for (int i = 0; i < n1; i++) {
        free(f1[i].data);
    }
    for (int i = 0; i < n2; i++) {
        free(f2[i].data);
    }
    free(f1);
    free(f2);

    if (same_format) {
        /* BAM, track by track */
        int bam_tracks = 0;
        for (int t = first_data_track(type); t <= (int)image_num_tracks(type); t++) {
            int first = -1;
            int count = 0;
            for (int s = 0; s < num_sectors(type, t); s++) {
                if (is_sector_free(type, image, t, s, 0, 0) != is_sector_free(type, other, t, s, 0, 0)) {
                    if (first < 0) {
                        first = s;
                    }
                    count++;
                }
            }
            if (count > 0) {
                if (bam_tracks++ < 10) {
                    printf("BAM track %u: %d sector%s differ, first %u/%d (%s here)\n", t, count, count == 1 ? "" : "s",
                           t, first, is_sector_free(type, image, t, first, 0, 0) ? "free" : "used");
                }
                diffs++;
            }
        }
        if (bam_tracks > 10) {
            printf("BAM: %d more tracks differ\n", bam_tracks - 10);
        }

        /* used blocks with other contents (free blocks and buffer rests ignored) */
        int *u1 = malloc(sizeof(int) * nb);
        int *u2 = malloc(sizeof(int) * nb);
        if (u1 == NULL || u2 == NULL) {
            fprintf(stderr, "ERROR: Memory allocation error\n");
            exit(-1);
        }
        used_bytes(type, image, u1, seen, c1);
        used_bytes(type, other, u2, seen, c1);
        int blocks = 0;
        for (int t = first_track(type); t <= (int)image_num_tracks(type); t++) {
            for (int s = 0; s < num_sectors(type, t); s++) {
                int b = linear_sector(type, t, s);
                int len = u1[b] > u2[b] ? u1[b] : u2[b];
                if (len > 0 && memcmp(image + b * BLOCKSIZE, other + b * BLOCKSIZE, len) != 0) {
                    if (blocks++ < 10) {
                        int k = 0;
                        while (image[b * BLOCKSIZE + k] == other[b * BLOCKSIZE + k]) {
                            k++;
                        }
                        printf("block %u/%d differs from byte %d on\n", t, s, k);
                    }
                }
            }
        }
        if (blocks > 10) {
            printf("%d more blocks differ\n", blocks - 10);
        }
        if (blocks > 0) {
            printf("used blocks with other contents: %d\n", blocks);
            diffs++;
        }
        free(u1);
        free(u2);
    }
    free(c1);
    free(c2);
    free(seen);
    free(other);
    printf("%s\n", diffs ? "images differ" : "images are the same (free blocks and buffer rests ignored)");
    return diffs;
}

/* --check: everything that is wrong with an image, sorted into problems
   (data at risk or lost), repairable things and notes. Returns 0 if the
   image is clean, 1 if there is only something repairable, 2 if there are
   problems. */
#define MAXFINDINGS 200
typedef struct {
    char text[160];
} finding;

static int
add_finding(finding *list, int n, const char *fmtstr, ...)
{
    if (n < MAXFINDINGS) {
        va_list ap;
        va_start(ap, fmtstr);
        vsnprintf(list[n].text, sizeof list[n].text, fmtstr, ap);
        va_end(ap);
    }
    return n + 1;
}

static void
print_findings(const char *title, const finding *list, int n)
{
    if (n == 0) {
        return;
    }
    printf("%s:\n", title);
    for (int i = 0; i < n && i < MAXFINDINGS; i++) {
        printf("  %s\n", list[i].text);
    }
    if (n > MAXFINDINGS) {
        printf("  ... %d more\n", n - MAXFINDINGS);
    }
}

/* DOS 2.7 (8050, 8250, SFD-1001): VALIDATE stops at a block marked twice */
static bool
dos27(image_type type)
{
    return type == IMAGE_D80 || type == IMAGE_D82;
}

static bool check_quiet;          /* findings are only counted (--repair) */
static bool check_transwarp;      /* the last check found Transwarp files */

static int check_core(image_type type, const unsigned char *image, int *owner_out);

/* --check: reports problems, repairable things and notes */
int
tool_check(image_type type, const unsigned char *image)
{
    check_quiet = false;
    return check_core(type, image, NULL);
}

/* --repair: chains, unclosed files and REL files brought in order
   (repair.c), then the BAM made anew from the blocks in use, as a VALIDATE
   of the drive. Returns 0 if the image is
   clean afterwards, 1 if there was nothing to do, 2 if it was refused. */
int
tool_repair(image_type type, unsigned char *image)
{
    int nb = image_num_blocks(type);
    int *owner = malloc(sizeof(int) * nb);
    if (owner == NULL) {
        fprintf(stderr, "ERROR: Memory allocation error\n");
        exit(-1);
    }
    check_quiet = true;
    int c = check_core(type, image, owner);
    check_quiet = false;
    if (c == 0 && !repair_forensic) {
        printf("Nothing to repair.\n");
        free(owner);
        return 1;
    }
    if (!check_transwarp) {
        /* chains, unclosed files, REL index first (repair.c), then the BAM */
        int structural = repair_structure(type, image);
        check_quiet = true;
        c = check_core(type, image, owner);
        check_quiet = false;
        if (c == 0 && structural == 0) {
            printf("Nothing to repair.\n");
            free(owner);
            return 1;
        }
    }
    if (c == 2 || check_transwarp) {
        printf("Not repaired: %s\n", check_transwarp
               ? "the image has Transwarp files, their data is in no chain the BAM could be made from."
               : "there are problems beyond the BAM, see --check.");
        tool_check(type, image);
        free(owner);
        return 2;
    }
    int freed = 0;
    int allocated = 0;
    /* the bitmap */
    for (int t = first_data_track(type); t <= (int)image_num_tracks(type); t++) {
        for (int s = 0; s < num_sectors(type, t); s++) {
            int count, bitmap, bit;
            bam_entry(type, t, s, &count, &bitmap, &bit);
            bool used = owner[linear_sector(type, t, s)] != 0;
            bool was_free = (image[bitmap + (bit >> 3)] >> (bit & 7)) & 1;
            if (used && was_free) {
                image[bitmap + (bit >> 3)] &= ~(1 << (bit & 7));
                allocated++;
            } else if (!used && !was_free) {
                image[bitmap + (bit >> 3)] |= 1 << (bit & 7);
                freed++;
            }
        }
    }
    /* the counters, from the bitmap */
    int counters = 0;
    for (int t = first_data_track(type); t <= (int)image_num_tracks(type); t++) {
        int before = bam_track_free(type, image, t);
        for (int s = 0; s < num_sectors(type, t); s++) {
            int count, bitmap, bit;
            bam_entry(type, t, s, &count, &bitmap, &bit);
            image[count] = 0;
        }
        for (int s = 0; s < num_sectors(type, t); s++) {
            int count, bitmap, bit;
            bam_entry(type, t, s, &count, &bitmap, &bit);
            if ((image[bitmap + (bit >> 3)] >> (bit & 7)) & 1) {
                image[count]++;
            }
        }
        counters += bam_track_free(type, image, t) != before;
    }
    free(owner);
    /* the header: format specifier and double sided flag */
    int header_fixes = 0;
    unsigned char *hdr = image + linear_sector(type, dirtrack(type), header_sector(type)) * BLOCKSIZE;
    if (fmt(type)->dos_type && hdr[2] != fmt(type)->dos_type) {
        hdr[2] = (unsigned char)fmt(type)->dos_type;
        header_fixes++;
    }
    if ((type == IMAGE_D64 && hdr[3] != 0) || (type == IMAGE_D71 && hdr[3] != 0x80)) {
        hdr[3] = (type == IMAGE_D71) ? 0x80 : 0;
        header_fixes++;
    }
    /* closed entries without blocks that point to 0/0: to the header; on
       DOS 2.7 these and the ones pointing into the header chain get a block
       of their own (VALIDATE there stops at a block marked twice) */
    int pointers = 0;
    int own_blocks = 0;
    int no_room = 0;
    char *blockmap = calloc(image_num_blocks(type), 1);
    if (blockmap == NULL) {
        fprintf(stderr, "ERROR: Memory allocation error\n");
        exit(-1);
    }
    int dt = dirtrack(type);
    int ds = first_dir_sector(type);
    int offset = 0;
    do {
        unsigned char *e = image + linear_sector(type, dt, ds) * BLOCKSIZE + offset;
        int et, es;
        ts_get(type, e + FILETRACKOFFSET, &et, &es);
        bool closed = e[FILETYPEOFFSET] & 0x80;
        bool into_system = et != no_track(type) && (et == dirtrack(type) || is_system_block(type, et, es));
        if (closed && dos27(type) && (et == no_track(type) || ((e[FILETYPEOFFSET] & 7) == FILETYPEDEL && into_system))) {
            /* the free block nearest to the directory track, as the DOS
               takes the first block of a file */
            int nt = 0;
            int ns = 0;
            for (int d = 1; d < (int)image_num_tracks(type) && !nt; d++) {
                for (int side = 0; side < 2 && !nt; side++) {
                    int tt = dirtrack(type) + (side ? d : -d);
                    if (tt < 1 || tt > (int)image_num_tracks(type)) {
                        continue;
                    }
                    for (int ss = 0; ss < num_sectors(type, tt); ss++) {
                        if (is_sector_free(type, image, tt, ss, 0, 0) && !is_system_block(type, tt, ss)) {
                            nt = tt;
                            ns = ss;
                            break;
                        }
                    }
                }
            }
            if (!nt) {
                no_room++;
            } else {
                unsigned char *blk = image + linear_sector(type, nt, ns) * BLOCKSIZE;
                memset(blk, 0, BLOCKSIZE);
                link_set_end(type, blk, 2);     /* one data byte, as -L writes it */
                mark_sector(type, image, nt, ns, 0);
                ts_set(type, e + FILETRACKOFFSET, nt, ns);
                if ((e[FILEBLOCKSLOOFFSET] | (e[FILEBLOCKSHIOFFSET] << 8)) == 0) {
                    e[FILEBLOCKSLOOFFSET] = 1;
                }
                own_blocks++;
            }
        } else if (closed && et == no_track(type)) {
            ts_set(type, e + FILETRACKOFFSET, dirtrack(type), header_sector(type));
            pointers++;
        }
    } while (next_dir_entry(type, image, &dt, &ds, &offset, blockmap));
    free(blockmap);
    printf("Repaired: %d block%s freed, %d block%s marked as used, %d track counter%s corrected",
           freed, freed == 1 ? "" : "s", allocated, allocated == 1 ? "" : "s", counters, counters == 1 ? "" : "s");
    if (pointers) {
        printf(", %d entr%s from 0/0 to the header", pointers, pointers == 1 ? "y" : "ies");
    }
    if (own_blocks) {
        printf(", %d entr%s with a block of its own", own_blocks, own_blocks == 1 ? "y" : "ies");
    }
    if (header_fixes) {
        printf(", %d header byte%s", header_fixes, header_fixes == 1 ? "" : "s");
    }
    printf(".\n");
    if (no_room) {
        printf("No free block for %d entr%s; they stay as they are.\n", no_room, no_room == 1 ? "y" : "ies");
    }
    check_quiet = true;
    c = check_core(type, image, NULL);
    check_quiet = false;
    return c;
}

/* --rename n name: the name of entry n (numbered as --json); the name as
   with -f, #xx for any PETSCII byte, padded with $A0. A name that another
   entry has already is refused, unless both are DEL entries (separator
   lines of directory art). */
bool
tool_rename(image_type type, unsigned char *image, int number, const char *newname)
{
    char *blockmap = calloc(image_num_blocks(type), 1);
    if (blockmap == NULL) {
        fprintf(stderr, "ERROR: Memory allocation error\n");
        exit(-1);
    }
    unsigned char name[FILENAMEMAXSIZE];
    evalhexescape((unsigned char *)newname, name, FILENAMEMAXSIZE, FILENAMEEMPTYCHAR);
    /* the type of entry number, then: an equal name is only allowed when
       both are DEL entries (separator lines), as the DOS refuses it with
       63 FILE EXISTS */
    int own_type = -1;
    int other = 0;
    int dt = dirtrack(type);
    int ds = first_dir_sector(type);
    int offset = 0;
    int n = 0;
    do {
        unsigned char *e = image + linear_sector(type, dt, ds) * BLOCKSIZE + offset;
        if (e[FILETYPEOFFSET] != 0 && ++n == number) {
            own_type = e[FILETYPEOFFSET] & 7;
        }
    } while (next_dir_entry(type, image, &dt, &ds, &offset, blockmap));
    memset(blockmap, 0, image_num_blocks(type));
    dt = dirtrack(type);
    ds = first_dir_sector(type);
    offset = 0;
    n = 0;
    do {
        unsigned char *e = image + linear_sector(type, dt, ds) * BLOCKSIZE + offset;
        if (e[FILETYPEOFFSET] != 0 && ++n != number && own_type >= 0
            && memcmp(e + FILENAMEOFFSET, name, FILENAMEMAXSIZE) == 0
            && !((e[FILETYPEOFFSET] & 7) == FILETYPEDEL && own_type == FILETYPEDEL)) {
            other = n;
        }
    } while (next_dir_entry(type, image, &dt, &ds, &offset, blockmap) && !other);
    if (other) {
        fprintf(stderr, "ERROR: --rename: entry %d has this name already (equal names only for DEL entries)\n", other);
        free(blockmap);
        return false;
    }
    memset(blockmap, 0, image_num_blocks(type));
    dt = dirtrack(type);
    ds = first_dir_sector(type);
    offset = 0;
    n = 0;
    do {
        unsigned char *e = image + linear_sector(type, dt, ds) * BLOCKSIZE + offset;
        if (e[FILETYPEOFFSET] != 0 && ++n == number) {
            char before[3 * FILENAMEMAXSIZE + 1];
            char after[3 * FILENAMEMAXSIZE + 1];
            petscii2ascii(e + FILENAMEOFFSET, before, FILENAMEMAXSIZE, false);
            memcpy(e + FILENAMEOFFSET, name, FILENAMEMAXSIZE);
            petscii2ascii(e + FILENAMEOFFSET, after, FILENAMEMAXSIZE, false);
            printf("Renamed \"%s\" to \"%s\"\n", before, after);
            free(blockmap);
            return true;
        }
    } while (next_dir_entry(type, image, &dt, &ds, &offset, blockmap));
    free(blockmap);
    fprintf(stderr, "ERROR: --rename: there is no entry %d\n", number);
    return false;
}

/* --delete: scratches the matching entries as the drive does: file type 0,
   their blocks free in the BAM, the data stays (-R can bring it back).
   Only blocks that belong to the entry alone are freed: an entry sharing
   blocks with another one or pointing into the directory frees nothing.
   Returns the number of deleted entries, -1 on an error. */
int
tool_delete(image_type type, unsigned char *image, char **patterns, int num_patterns, const int *numbers, int num_numbers)
{
    int nb = image_num_blocks(type);
    int *owner = malloc(sizeof(int) * nb);
    char *blockmap = calloc(nb, 1);
    if (owner == NULL || blockmap == NULL) {
        fprintf(stderr, "ERROR: Memory allocation error\n");
        exit(-1);
    }
    check_quiet = true;
    check_core(type, image, owner);
    check_quiet = false;
    int deleted = 0;
    int dt = dirtrack(type);
    int ds = first_dir_sector(type);
    int offset = 0;
    int number = 0;
    do {
        unsigned char *e = image + linear_sector(type, dt, ds) * BLOCKSIZE + offset;
        if (e[FILETYPEOFFSET] == 0) {
            continue;
        }
        number++;
        bool match = false;
        for (int k = 0; k < num_numbers && !match; k++) {
            match = numbers[k] == number;
        }
        for (int p = 0; p < num_patterns && !match; p++) {
            unsigned char pp[FILENAMEMAXSIZE];
            evalhexescape((unsigned char *)patterns[p], pp, FILENAMEMAXSIZE, FILENAMEEMPTYCHAR);
            match = match_filename(pp, e + FILENAMEOFFSET);
        }
        if (!match) {
            continue;
        }
        char name[3 * FILENAMEMAXSIZE + 1];
        petscii2ascii(e + FILENAMEOFFSET, name, FILENAMEMAXSIZE, false);
        if (is_transwarp_file(image, (int)(e - image))) {
            fprintf(stderr, "ERROR: \"%s\" is a Transwarp file, it cannot be deleted on its own\n", name);
            free(owner);
            free(blockmap);
            return -1;
        }
        int freed = 0;
        for (int t = first_data_track(type); t <= (int)image_num_tracks(type); t++) {
            for (int sct = 0; sct < num_sectors(type, t); sct++) {
                if (owner[linear_sector(type, t, sct)] == number) {
                    mark_sector(type, image, t, sct, 1 /* free */);
                    freed++;
                }
            }
        }
        e[FILETYPEOFFSET] = 0;
        printf("Deleted \"%s\" (%d block%s freed)\n", name, freed, freed == 1 ? "" : "s");
        deleted++;
    } while (next_dir_entry(type, image, &dt, &ds, &offset, blockmap));
    free(owner);
    free(blockmap);
    for (int k = 0; k < num_numbers; k++) {
        if (numbers[k] < 1 || numbers[k] > number) {
            fprintf(stderr, "ERROR: --delete-entry: there is no entry %d\n", numbers[k]);
            return -1;
        }
    }
    return deleted;
}

static int
check_core(image_type type, const unsigned char *image, int *owner_out)
{
    static finding problems[MAXFINDINGS];
    static finding repairable[MAXFINDINGS];
    static finding notes[MAXFINDINGS];
    int np = 0;
    int nr = 0;
    int nn = 0;
    int nb = image_num_blocks(type);
    int *owner = malloc(sizeof(int) * nb);        /* entry number (1..), 0 = none, -1 = system */
    ts_block *chain = malloc(sizeof(ts_block) * nb);
    char *seen = calloc(nb, 1);
    if (owner == NULL || chain == NULL || seen == NULL) {
        fprintf(stderr, "ERROR: Memory allocation error\n");
        exit(-1);
    }
    for (int i = 0; i < nb; i++) {
        owner[i] = 0;
    }
    for (int t = first_track(type); t <= (int)image_num_tracks(type); t++) {
        for (int s = 0; s < num_sectors(type, t); s++) {
            if (is_system_block(type, t, s)) {
                owner[linear_sector(type, t, s)] = -1;
            }
        }
    }
    if (fmt(type)->second_bam_track) {
        for (int s = 0; s < num_sectors(type, fmt(type)->second_bam_track); s++) {
            owner[linear_sector(type, fmt(type)->second_bam_track, s)] = -1;
        }
    }

    /* the header: format specifier and double sided flag, as the DOS
       writes them */
    const unsigned char *hdr = image + linear_sector(type, dirtrack(type), header_sector(type)) * BLOCKSIZE;
    if (fmt(type)->dos_type && hdr[2] != fmt(type)->dos_type) {
        nr = add_finding(repairable, nr, "header: format specifier $%02x, %s has $%02x", hdr[2], fmt(type)->name, fmt(type)->dos_type);
    }
    if ((type == IMAGE_D64 && hdr[3] != 0) || (type == IMAGE_D71 && hdr[3] != 0x80)) {
        nr = add_finding(repairable, nr, "header: double sided flag $%02x, %s has $%02x", hdr[3], fmt(type)->name, type == IMAGE_D71 ? 0x80 : 0);
    }

    /* directory chain */
    int dt = dirtrack(type);
    int ds = first_dir_sector(type);
    memset(seen, 0, nb);
    while (dt != no_track(type)) {
        int b = linear_sector(type, dt, ds);
        if (b < 0) {
            np = add_finding(problems, np, "directory chain points to the invalid block %s", ts_name(type, dt, ds));
            break;
        }
        if (seen[b]) {
            np = add_finding(problems, np, "directory chain runs in a loop at %s", ts_name(type, dt, ds));
            break;
        }
        seen[b] = 1;
        owner[b] = -1;
        link_get(type, image + b * BLOCKSIZE, &dt, &ds);
    }

    /* the entries */
    bool transwarp = false;
    char *blockmap = calloc(nb, 1);
    if (blockmap == NULL) {
        fprintf(stderr, "ERROR: Memory allocation error\n");
        exit(-1);
    }
    dt = dirtrack(type);
    ds = first_dir_sector(type);
    int offset = 0;
    int number = 0;
    do {
        int eoff = linear_sector(type, dt, ds) * BLOCKSIZE + offset;
        const unsigned char *e = image + eoff;
        if (e[FILETYPEOFFSET] == 0) {
            continue;
        }
        number++;
        char name[3 * FILENAMEMAXSIZE + 1];
        petscii2ascii((unsigned char *)e + FILENAMEOFFSET, name, FILENAMEMAXSIZE, false);
        int ft = e[FILETYPEOFFSET];
        int t, s;
        ts_get(type, e + FILETRACKOFFSET, &t, &s);
        if ((ft & 7) == FILETYPECBM && type == IMAGE_D81 && (ft & 0x80)) {
            /* a 1581 partition: a range of blocks without a chain, as
               allocpart of the 1581 DOS takes it; its contents are not
               looked into */
            int count = e[FILEBLOCKSLOOFFSET] | (e[FILEBLOCKSHIOFFSET] << 8);
            int ct = t;
            int cs = s;
            bool bad = false;
            for (int k = 0; k < count && !bad; k++) {
                int b = (ct == dirtrack(type)) ? -1 : linear_sector(type, ct, cs);
                if (ct == 0 || b < 0) {
                    np = add_finding(problems, np, "entry %d \"%s\": 1581 partition runs into %d/%d (invalid or the system track)", number, name, ct, cs);
                    bad = true;
                } else if (owner[b] != 0) {
                    np = add_finding(problems, np, "entry %d \"%s\": 1581 partition and %s share block %d/%d", number, name,
                                     owner[b] < 0 ? "the directory" : "another entry", ct, cs);
                    bad = true;
                } else {
                    owner[b] = number;
                    if (++cs == num_sectors(type, ct)) {
                        cs = 0;
                        ct++;
                    }
                }
            }
            nn = add_finding(notes, nn, "entry %d \"%s\": 1581 partition of %d blocks from %d/%d (reserved, its contents are not checked)", number, name, count, t, s);
            continue;
        }
        if ((ft & 7) > FILETYPEREL) {
            np = add_finding(problems, np, "entry %d \"%s\": illegal file type $%02x", number, name, ft);
            continue;
        }
        if (is_transwarp_file(image, eoff)) {
            transwarp = true;
            nn = add_finding(notes, nn, "entry %d \"%s\": Transwarp file (points to the loader)", number, name);
            continue;
        }
        if (t == no_track(type)) {
            /* no blocks: directory art. A closed entry must not point to
               0/0: the VALIDATE of the drive follows the chain of every
               closed entry, whatever its type, and stops at track 0 with
               66 ILLEGAL TRACK OR SECTOR (DOS 2.1 even bends the BAM link
               in memory first); pointing to the header is safe */
            if (!(ft & 0x80)) {
                nr = add_finding(repairable, nr, "entry %d \"%s\": unclosed file (a VALIDATE deletes it)", number, name);
            } else {
                nr = add_finding(repairable, nr, "entry %d \"%s\" points to 0/0: a VALIDATE of the drive stops there with 66 ILLEGAL TRACK OR SECTOR (--repair %s)", number, name,
                                 dos27(type) ? "gives it a block of its own" : "points it to the header");
            }
            continue;
        }
        if (!(ft & 0x80)) {
            nr = add_finding(repairable, nr, "entry %d \"%s\": unclosed file (a VALIDATE deletes it and frees its blocks)", number, name);
        }
        int first = linear_sector(type, t, s);
        if (first >= 0 && owner[first] > 0) {
            nn = add_finding(notes, nn, dos27(type)
                             ? "entry %d \"%s\" shares the blocks of entry %d (directory art; the VALIDATE of the 8050/8250 stops there with 65 NO BLOCK)"
                             : "entry %d \"%s\" shares the blocks of entry %d (directory art)", number, name, owner[first]);
            continue;
        }
        int n = get_chain(type, image, t, s, chain, nb, seen);
        if (n > 0 && owner[first] < 0) {
            /* a chain only through header, BAM and directory: a separator
               line or other directory art, nothing of it can be lost */
            bool system_only = true;
            for (int k = 0; k < n && system_only; k++) {
                system_only = owner[linear_sector(type, chain[k].track, chain[k].sector)] < 0;
            }
            if (system_only) {
                if (dos27(type) && (ft & 0x80)) {
                    /* DOS 2.7 marks the header chain itself at the end of
                       its VALIDATE and stops at a block marked twice */
                    nr = add_finding(repairable, nr, "entry %d \"%s\" points into the directory: the VALIDATE of the 8050/8250 stops with 65 NO BLOCK (--repair gives it a block of its own)", number, name);
                } else {
                    nn = add_finding(notes, nn, "entry %d \"%s\" points into the directory (directory art)", number, name);
                }
                continue;
            }
        }
        if (n < 0) {
            /* find where: walk again until the bad block */
            int k = 0;
            int ct = t;
            int cs = s;
            memset(seen, 0, nb);
            while (ct != no_track(type)) {
                int b = linear_sector(type, ct, cs);
                if (b < 0) {
                    np = add_finding(problems, np, "entry %d \"%s\": chain broken after %d blocks, invalid block %s", number, name, k, ts_name(type, ct, cs));
                    break;
                }
                if (seen[b]) {
                    np = add_finding(problems, np, "entry %d \"%s\": chain runs in a loop after %d blocks at %s", number, name, k, ts_name(type, ct, cs));
                    break;
                }
                seen[b] = 1;
                if (owner[b] == 0) {
                    owner[b] = number;
                }
                k++;
                link_get(type, image + b * BLOCKSIZE, &ct, &cs);
            }
            continue;
        }
        for (int k = 0; k < n; k++) {
            int b = linear_sector(type, chain[k].track, chain[k].sector);
            if (owner[b] != 0) {
                if (owner[b] < 0) {
                    np = add_finding(problems, np, "entry %d \"%s\": block %d (%s) is a directory, header or BAM block", number, name, k + 1, ts_name(type, chain[k].track, chain[k].sector));
                } else {
                    np = add_finding(problems, np, "entry %d \"%s\": block %d (%s) also belongs to entry %d", number, name, k + 1, ts_name(type, chain[k].track, chain[k].sector), owner[b]);
                }
                break;
            }
            owner[b] = number;
        }
        if ((ft & 7) == FILETYPEREL) {
            const char *r = rel_check_index(type, image, e);
            if (r != NULL) {
                np = add_finding(problems, np, "entry %d \"%s\": REL index: %s", number, name, r);
            }
            ts_block index[REL_MAX_INDEX_BLOCKS];
            int ni = rel_index_blocks(type, image, e, index, REL_MAX_INDEX_BLOCKS);
            for (int k = 0; k < ni; k++) {
                int b = linear_sector(type, index[k].track, index[k].sector);
                if (owner[b] == 0) {
                    owner[b] = number;
                }
            }
        }
        int shown = e[FILEBLOCKSLOOFFSET] | (e[FILEBLOCKSHIOFFSET] << 8);
        int real = n + (((ft & 7) == FILETYPEREL) ? rel_index_count(type, n) : 0);
        if (shown != real) {
            nn = add_finding(notes, nn, "entry %d \"%s\": %d blocks shown, %d used", number, name, shown, real);
        }
    } while (next_dir_entry(type, image, &dt, &ds, &offset, blockmap));
    free(blockmap);

    /* BAM against the blocks in use */
    int lost = 0;
    char lost_first[16] = "";
    int run = 0;                          /* blocks in use but free in the BAM, as ranges */
    char run_first[16] = "";
    char run_last[16] = "";
    for (int t = first_data_track(type); t <= (int)image_num_tracks(type); t++) {
        int bits_free = 0;
        for (int s = 0; s < num_sectors(type, t); s++) {
            int b = linear_sector(type, t, s);
            bool free_bam = is_sector_free(type, image, t, s, 0, 0);
            bits_free += free_bam ? 1 : 0;
            if (free_bam && owner[b] != 0) {
                if (run++ == 0) {
                    snprintf(run_first, sizeof run_first, "%s", ts_name(type, t, s));
                }
                snprintf(run_last, sizeof run_last, "%s", ts_name(type, t, s));
            } else if (run) {
                nr = (run == 1)
                     ? add_finding(repairable, nr, "block %s is in use but free in the BAM (data could be overwritten)", run_first)
                     : add_finding(repairable, nr, "blocks %s to %s (%d) are in use but free in the BAM (data could be overwritten)", run_first, run_last, run);
                run = 0;
            }
            if (!free_bam && owner[b] == 0 && !(fmt(type)->second_bam_track && (int)t == fmt(type)->second_bam_track)) {
                if (lost++ == 0) {
                    snprintf(lost_first, sizeof lost_first, "%s", ts_name(type, t, s));
                }
            }
        }
        if (t == (int)image_num_tracks(type) && run) {
            nr = (run == 1)
                 ? add_finding(repairable, nr, "block %s is in use but free in the BAM (data could be overwritten)", run_first)
                 : add_finding(repairable, nr, "blocks %s to %s (%d) are in use but free in the BAM (data could be overwritten)", run_first, run_last, run);
            run = 0;
        }
        int counter = bam_track_free(type, image, t);
        if (counter != bits_free) {
            nr = add_finding(repairable, nr, "track %u: BAM counter says %d free, the bitmap %d", t, counter, bits_free);
        }
    }
    if (lost > 0) {
        if (transwarp) {
            nn = add_finding(notes, nn, "%d blocks used in the BAM belong to no chain (first %s): the Transwarp data; a VALIDATE would destroy them", lost, lost_first);
        } else {
            nr = add_finding(repairable, nr, "%d block%s used in the BAM but in no file (first %s): a VALIDATE frees them", lost, lost == 1 ? "" : "s", lost_first);
        }
    }

    check_transwarp = transwarp;
    if (!check_quiet) {
        print_findings("problems (data at risk or lost)", problems, np);
        print_findings("repairable", repairable, nr);
        print_findings("notes", notes, nn);
        printf("%d problem%s, %d repairable, %d note%s\n", np, np == 1 ? "" : "s", nr, nn, nn == 1 ? "" : "s");
        if (nr && !np && !transwarp) {
            printf("cit --repair repairs these.\n");
        }
    }
    if (owner_out != NULL) {
        memcpy(owner_out, owner, sizeof(int) * nb);
    }
    free(owner);
    free(chain);
    free(seen);
    return np ? 2 : nr ? 1 : 0;
}

/* JSON string of PETSCII bytes as ASCII (cit's usual mapping) */
static void
json_name(const unsigned char *p, int len)
{
    char a[3 * FILENAMEMAXSIZE + 1];
    petscii2ascii((unsigned char *)p, a, len, false);
    putchar('"');
    for (char *c = a; *c; c++) {
        if (*c == '"' || *c == '\\') {
            printf("\\%c", *c);
        } else if ((unsigned char)*c < 0x20) {
            printf("\\u%04x", (unsigned char)*c);
        } else {
            putchar(*c);
        }
    }
    putchar('"');
}

static void
json_hex(const unsigned char *p, int len)
{
    putchar('"');
    for (int i = 0; i < len; i++) {
        printf("%02x", p[i]);
    }
    putchar('"');
}

/* --json: the image for scripts and other programs */
void
tool_json(image_type type, const unsigned char *image)
{
    static const char *types[] = { "del", "seq", "prg", "usr", "rel", "cbm", "?", "?" };
    static const char *kinds[] = { "file", "no blocks", "link" };
    const unsigned char *h = image + linear_sector(type, dirtrack(type), header_sector(type)) * BLOCKSIZE;
    int nb = image_num_blocks(type);
    ts_block *chain = malloc(sizeof(ts_block) * nb);
    char *seen = calloc(nb, 1);
    if (chain == NULL || seen == NULL) {
        fprintf(stderr, "ERROR: Memory allocation error\n");
        exit(-1);
    }
    int free_blocks = 0;
    for (int t = fmt(type)->free_with_track0 ? 0 : first_data_track(type); t <= (int)image_num_tracks(type); t++) {
        if ((int)t != dirtrack(type) || fmt(type)->free_with_dirtrack) {
            free_blocks += bam_track_free(type, image, t);
        }
    }
    printf("{\n  \"format\": \"%s\",\n  \"tracks\": %u,\n", fmt(type)->name, image_num_tracks(type));
    printf("  \"name\": ");
    json_name(h + fmt(type)->header_offset, FILENAMEMAXSIZE);
    printf(",\n  \"name_hex\": ");
    json_hex(h + fmt(type)->header_offset, FILENAMEMAXSIZE);
    printf(",\n  \"id\": ");
    json_name(h + fmt(type)->id_offset, 5);
    printf(",\n  \"blocks_free\": %d,\n  \"entries\": [", free_blocks);

    source_file *f;
    int n = read_source_files(type, image, &f, false);
    for (int i = 0; i < n; i++) {
        const source_file *d = (f[i].kind == ENTRY_LINK) ? &f[f[i].link] : &f[i];
        printf("%s\n    {\"number\": %d, \"name\": ", i ? "," : "", i + 1);
        json_name(f[i].name, FILENAMEMAXSIZE);
        printf(", \"name_hex\": ");
        json_hex(f[i].name, FILENAMEMAXSIZE);
        printf(", \"type\": \"%s\", \"closed\": %s, \"locked\": %s, \"blocks_shown\": %d, \"kind\": \"%s\"",
               types[f[i].filetype & 7], (f[i].filetype & 0x80) ? "true" : "false",
               (f[i].filetype & 0x40) ? "true" : "false", f[i].shown_blocks, f[i].partition ? "partition" : kinds[f[i].kind]);
        if (f[i].partition) {
            printf(", \"start\": \"%s\"", ts_name(type, f[i].start_track, f[i].start_sector));
        }
        if (f[i].kind == ENTRY_LINK) {
            printf(", \"link\": %d", f[i].link + 1);
        }
        if (d->broken) {
            printf(", \"broken\": true");
        } else if (f[i].kind != ENTRY_DUMMY) {
            file_sums fs;
            sums_of(d->data, d->size, &fs);
            printf(", \"bytes\": %d, \"crc32\": \"%08lx\", \"crc16_xmodem\": \"%04x\", \"crc16_ccitt\": \"%04x\", \"crc16_arc\": \"%04x\""
                   ", \"sum32\": \"%08lx\", \"sum16\": \"%04x\", \"sum\": \"%02x\""
                   ", \"xor\": \"%02x\", \"cbm\": \"%02x\", \"md5\": \"",
                   d->size, fs.crc32, fs.crc16_xmodem, fs.crc16_ccitt, fs.crc16_arc, fs.sum32, fs.sum16, fs.sum8,
                   fs.xor8, fs.cbm);
            print_hex(fs.md5, 16);
            printf("\", \"sha1\": \"");
            print_hex(fs.sha1, 20);
            printf("\"");
            if ((f[i].filetype & 7) == FILETYPEREL) {
                printf(", \"record_length\": %d", f[i].record_length);
            }
            int len = get_chain(type, image, f[i].start_track, f[i].start_sector, chain, nb, seen);
            printf(", \"blocks\": [");
            for (int k = 0; k < len; k++) {
                printf("%s\"%s\"", k ? ", " : "", ts_name(type, chain[k].track, chain[k].sector));
            }
            printf("]");
        }
        printf("}");
    }
    printf("\n  ],\n  \"free_per_track\": [");
    for (int t = first_data_track(type); t <= (int)image_num_tracks(type); t++) {
        printf("%s%d", t > 1 ? ", " : "", bam_track_free(type, image, t));
    }
    printf("]\n}\n");
    for (int i = 0; i < n; i++) {
        free(f[i].data);
    }
    free(f);
    free(chain);
    free(seen);
}
