#!/bin/sh
# formats.sh - quick round trip test per image format (part of "make check")
#
#   tests/formats.sh [cit]
#
# For every format: write files into a new image, validate it (-V), extract
# all files again (-X) and compare them byte by byte. A counter check flips
# one BAM bit (sector 0 of a track); -V must then fail.
# The same test was done once with the real drive DOS in VICE (8050/8250:
# validate ok, image unchanged, checksums ok), so cit's -V and -X stand in
# for the drive here.
# Also checks the disk id rule: D41 keeps up to 5 characters, all other
# formats take 2 characters plus A0 and the DOS version of the format.

CIT=${1:-./cit}
case "$CIT" in /*) ;; *) CIT="$(pwd)/$CIT" ;; esac
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT
cd "$TMP" || exit 2

pass=0; fail=0
ok()  { pass=$((pass + 1)); }
bad() { echo "FAIL: $*"; fail=$((fail + 1)); }

head -c 254 /dev/urandom > s1
head -c $((30 * 254)) /dev/urandom > s30
head -c $((200 * 254)) /dev/urandom > s200

# offset of a block: blocks of all tracks before + sector, times 256
offset() { # track sector sectors-per-track-of-zones...  (zone list: last:sectors ...)
    t=$1; s=$2; shift 2; n=0; tr=1
    for z in "$@"; do
        last=${z%:*}; spt=${z#*:}
        while [ $tr -le "$last" ] && [ $tr -lt "$t" ]; do n=$((n + spt)); tr=$((tr + 1)); done
    done
    echo $(( (n + s) * 256 ))
}

# name image big-blocks id-offset id-expected bam-bitmap-offset
check_format() {
    name="$1${ALLOC:+ $ALLOC}"; img=$2; big=$3; idoff=$4; idexp=$5; bamoff=$6
    head -c $((big * 254)) /dev/urandom > big
    rm -f "$img"
    # shellcheck disable=SC2086
    if ! "$CIT" $ALLOC -n test -i "$ID" -f eins -w s1 -f zwei -w s30 -f drei -w s200 -f gross -w big "$img" > log 2>&1; then
        bad "$name: writing failed"; cat log; return
    fi
    if "$CIT" -V "$img" > log 2>&1; then ok; else bad "$name: -V failed"; cat log; fi
    mkdir x && cd x || exit 2
    "$CIT" -X '*' "../$img" > /dev/null 2>&1
    for p in "eins s1" "zwei s30" "drei s200" "gross big"; do
        set -- $p
        if cmp -s "$1"* "../$2"; then ok; else bad "$name: extracted $1 differs"; fi
    done
    cd .. && rm -rf x
    got=$(od -An -tx1 -j "$idoff" -N5 "$img" | tr -d ' \n')
    if [ "$got" = "$idexp" ]; then ok; else bad "$name: disk id $got, expected $idexp"; fi
    cp "$img" broken
    v=$(od -An -tu1 -j "$bamoff" -N1 broken | tr -d ' ')
    printf "\\$(printf %o $((v ^ 1)))" | dd of=broken bs=1 seek="$bamoff" conv=notrunc 2>/dev/null
    if "$CIT" -V broken > /dev/null 2>&1; then bad "$name: -V did not detect a wrong BAM"; else ok; fi
}

D64Z="17:21 24:19 30:18 35:17"
D80Z="39:29 53:27 64:25 77:23"
D82Z="$D80Z 116:29 130:27 141:25 154:23"

# all checks once per allocation strategy
for ALLOC in "" "--alloc cc1541" "--alloc dos" "--alloc auto"; do
# ids are given in ASCII, cit stores PETSCII ("ab" = 41 42)
# D41: 5 character id kept; BAM 18/0, track 35 bitmap
ID=abcde check_format d41 t.d64 400 $(( $(offset 18 0 $D64Z) + 0xa2 )) 4142434445 \
    $(( $(offset 18 0 $D64Z) + 35 * 4 + 1 ))
# D71: id shortened to 2 characters; track 70 bitmap in 53/0
ID=abcde check_format d71 t.d71 1000 $(( $(offset 18 0 $D64Z) + 0xa2 )) 4142a03241 \
    $(( $(offset 53 0 $D64Z 52:21 59:19 65:18 70:17) + 34 * 3 ))
# D81: "3D"; track 80 bitmap in 40/2
ID=ab check_format d81 t.d81 2500 $(( $(offset 40 0 80:40) + 0x16 )) 4142a03344 \
    $(( $(offset 40 2 80:40) + 0x10 + 39 * 6 + 1 ))
# D80: track 77 bitmap in 38/3
ID=ab check_format d80 t.d80 1700 $(( $(offset 39 0 $D80Z) + 0x18 )) 4142a03243 \
    $(( $(offset 38 3 $D80Z) + 6 + 26 * 5 + 1 ))
# D82: big file reaches side 2; track 154 bitmap in 38/9
ID=ab check_format d82 t.d82 2200 $(( $(offset 39 0 $D82Z) + 0x18 )) 4142a03243 \
    $(( $(offset 38 9 $D82Z) + 6 + 3 * 5 + 1 ))
done

# --alloc dos must place every block like the drive. References: images that
# the real DOS wrote in VICE (4040, 1541, 1571, 1581, 8050, 8250) were byte
# identical to these cit images (unused tail of the last block ignored).
# Files f01..f13 of 1, 2, 3, 5, ... 233 and <big> blocks, each filled with
# one byte value (65 + n); <minus> bytes less than full blocks.
dos_ref() { # image big minus expected-cksum [strategy]
    rm -rf dosref && mkdir dosref && cd dosref || exit 2
    i=0; args=""
    for b in 1 2 3 5 8 13 21 34 55 89 144 233 "$2"; do
        i=$((i + 1)); n=$(printf "f%02d" $i)
        c=$(printf '\\%o' $((64 + i)))
        head -c $((254 * b - $3)) /dev/zero | tr '\000' "$(printf "$c")" > $n
        args="$args -f $n -w $n"
    done
    # shellcheck disable=SC2086
    "$CIT" --alloc "${5:-dos}" -n test -i ab $args "$1" > /dev/null 2>&1
    got=$(cksum < "$1" | cut -d' ' -f1)
    if [ "$got" = "$4" ]; then ok; else bad "--alloc ${5:-dos} $1: cksum $got, expected $4"; fi
    cd .. && rm -rf dosref
}
dos_ref t.d64 40 1 3056002060
dos_ref t.d71 600 1 648183459
dos_ref t.d81 2500 1 448102000
dos_ref t.d80 1300 0 1417827109
dos_ref t.d82 3000 0 3895675243

# --alloc auto has no drive to compare with; these sums only make sure that
# the planned layout does not change unnoticed (checked with -V and -X above)
dos_ref t.d64 40 1 4104602902 auto
dos_ref t.d71 600 1 756665532 auto
dos_ref t.d81 2500 1 3887907604 auto
dos_ref t.d80 1300 0 1680565862 auto
dos_ref t.d82 3000 0 1074286723 auto

# --convert: image -> folder (x00) -> image of another format, contents, names,
# types and directory order must survive; source and target the same is refused
from_test() {
    rm -rf ft && mkdir ft && cd ft || exit 2
    head -c 500 /dev/urandom > a; head -c 9000 /dev/urandom > b; head -c 30000 /dev/urandom > c
    "$CIT" -n quelle -i qx -f boot -w a -f daten -T SEQ -w b -f prog -w c src.d82 > /dev/null 2>&1
    "$CIT" --convert src.d82 out > /dev/null 2>&1
    if [ -f out/001_boot.p00 ] && [ -f out/002_daten.s00 ] && [ -f out/003_prog.p00 ]; then ok; else bad "--convert image -> folder: x00 files missing"; fi
    "$CIT" --convert out back.d64 > /dev/null 2>&1
    if "$CIT" -V back.d64 > /dev/null 2>&1; then ok; else bad "--convert folder -> image: -V failed"; fi
    mkdir x && cd x && "$CIT" -X '*' ../back.d64 > /dev/null 2>&1
    if cmp -s boot.prg ../a && cmp -s daten.seq ../b && cmp -s prog.prg ../c; then ok; else bad "--convert round trip: contents differ"; fi
    cd ..
    order=$("$CIT" back.d64 | grep -o '"[a-z]*"' | tr -d '"\n')
    if [ "$order" = "bootdatenprog" ]; then ok; else bad "--convert round trip: directory order $order"; fi
    "$CIT" --convert src.d82 conv.d80 > /dev/null 2>&1
    if "$CIT" conv.d80 | grep -q '"quelle *" qx 2c'; then ok; else bad "--convert image -> image: name/id not taken over"; fi
    if "$CIT" --convert src.d82 src.d82 > /dev/null 2>&1; then bad "--convert with source = target must fail"; else ok; fi
    cd .. && rm -rf ft
}
from_test

# REL files: data and a new index (side sectors, super side sector on D81/D82)
# for every format and strategy; -V checks that the index lists exactly the
# data blocks. The dos layout was compared with the real drives in VICE
# (1541, 1571, 1581, 8050, 8250): byte identical.
r00() { # file name record-length bytes byte-value
    { printf 'C64File\000'; printf '%-16s' "$2" | tr ' ' '\000'; printf '\000'
      printf "\\$(printf %o "$3")"
      head -c "$4" /dev/zero | tr '\000' "$(printf "\\$(printf %o "$5")")"; } > "$1"
}
rel_test() {
    rm -rf rt && mkdir -p rt/in && cd rt || exit 2
    r00 in/001_kunden.r00 KUNDEN 64 3200 65   # x00 names are PETSCII: "KUNDEN" lists as kunden
    for ext in d64 d71 d81 d80 d82; do
        for a in auto dos; do
            rm -f "t.$ext" && rm -rf x && mkdir x
            "$CIT" --alloc $a --convert in "t.$ext" > /dev/null 2>&1
            if "$CIT" -V "t.$ext" > /dev/null 2>&1; then ok; else bad "REL $ext $a: -V failed"; fi
            (cd x && "$CIT" -X '*' "../t.$ext" > /dev/null 2>&1)
            if [ -f "x/kunden[rs64].rel" ] && [ "$(wc -c < "x/kunden[rs64].rel")" -eq 3200 ]; then ok; else bad "REL $ext $a: -X result wrong"; fi
        done
    done
    # large REL with a super side sector (more than 720 data blocks)
    r00 in/002_gross.r00 GROSS 200 200000 66
    for ext in d81 d82; do
        rm -f "t.$ext"
        "$CIT" --convert in "t.$ext" > /dev/null 2>&1
        if "$CIT" -V "t.$ext" > /dev/null 2>&1 && "$CIT" "t.$ext" | grep -q '^796 *"gross" *rel'; then ok; else bad "large REL $ext: wrong"; fi
    done
    # too large for the 8050 (no super side sector, 720 data blocks at most)
    rm -f t.d80
    if "$CIT" --convert in t.d80 > /dev/null 2>&1; then bad "large REL on D80 must fail"; else ok; fi
    cd .. && rm -rf rt
}
rel_test

# directory art: --convert keeps every entry as it is (type byte, raw name,
# block count shown, entries without blocks, several entries for the same
# blocks, equal names); -V accepts entries that share blocks
art_test() {
    rm -rf at && mkdir at && cd at || exit 2
    head -c 3000 /dev/urandom > prog
    "$CIT" -n "#12demo#92" -i ab -T DEL -f "----------------" -L -f spiel -w prog \
        -T DEL -N -f "----------------" -L -B 99 -T DEL -f "#12 menue #92" -L -T 194 -f gesperrt -w prog \
        -f kopie -l spiel -T DEL -N -f "----------------" -L src.d64 > /dev/null 2>&1
    "$CIT" --convert src.d64 dst.d82 > /dev/null 2>&1
    if "$CIT" -V dst.d82 > /dev/null 2>&1; then ok; else bad "directory art: -V failed"; fi
    "$CIT" --convert src.d64 dst.d81 > /dev/null 2>&1
    if [ "$("$CIT" src.d64 2>/dev/null | sed -n '4,10p')" = "$("$CIT" dst.d81 2>/dev/null | sed -n '4,10p')" ]; then ok; else bad "directory art: listing differs after --convert"; fi
    # DOS 2.7 (D82): separator lines get a block of their own, shown as 1
    # (the VALIDATE of the 8050/8250 stops at the header chain)
    if [ "$("$CIT" dst.d82 2>/dev/null | grep -c '^1 *"----------------" del')" -eq 3 ] && "$CIT" --check dst.d82 > /dev/null; then ok; else bad "directory art: separator lines on D82"; fi
    # unpacking: entries without blocks as x00 files without data, directory.pet
    # with the listing in PETSCII
    "$CIT" --convert src.d64 out > /dev/null 2>&1
    # (an x00 file without data is just its 26 byte header; LC_ALL=C: the BSD
    # grep of macOS gives up on PETSCII bytes in a UTF-8 locale)
    if [ "$(wc -c < "out/001_----------------.d00")" -eq 26 ] && LC_ALL=C grep -q "99   " out/directory.pet; then ok; else bad "directory art: unpacking"; fi
    "$CIT" -m --convert out back.d64 > /dev/null 2>&1
    if [ "$("$CIT" back.d64 2>/dev/null | grep -c '"----------------" del')" -eq 3 ] && ! "$CIT" back.d64 2>/dev/null | grep -q directory; then ok; else bad "directory art: packing"; fi
    # --dirpos swaps two entries, the blocks stay
    cp src.d64 dp.d64
    "$CIT" -m --dirpos gesperrt 1 dp.d64 > /dev/null 2>&1
    if "$CIT" dp.d64 2>/dev/null | sed -n 4p | grep -q '"gesperrt"' && "$CIT" -V -m dp.d64 > /dev/null 2>&1; then ok; else bad "--dirpos"; fi
    if "$CIT" --dirpos nichtda 1 dp.d64 > /dev/null 2>&1; then bad "--dirpos with an unknown name must fail"; else ok; fi
    cd .. && rm -rf at
}
art_test

# hard disks D9060/D9090 (DOS 3.0): empty images byte identical to VICE,
# round trip with every strategy, --check clean
hd_test() {
    rm -rf hd && mkdir hd && cd hd || exit 2
    "$CIT" -n test -i ab e90.d90 > /dev/null 2>&1
    "$CIT" -D d60 -n test -i ab e60.d60 > /dev/null 2>&1
    if [ "$(cksum < e90.d90 | cut -d' ' -f1)" = 2958664800 ]; then ok; else bad "D9090: empty image differs from VICE"; fi
    if [ "$(cksum < e60.d60 | cut -d' ' -f1)" = 801741380 ]; then ok; else bad "D9060: empty image differs from VICE"; fi
    if "$CIT" e90.d90 | grep -q "^29162 blocks free"; then ok; else bad "D9090: blocks free"; fi
    head -c 3000 /dev/urandom > a; head -c 200000 /dev/urandom > b; head -c 40 /dev/urandom > c
    for img in t90.d90 t60.d60; do
        for alloc in cc1541 dos auto; do
            rm -f "$img" && rm -rf x && mkdir x
            "$CIT" --alloc $alloc -n hd -f a -w a -f b -w b -f c -w c "$img" > /dev/null 2>&1
            if "$CIT" -V "$img" > /dev/null 2>&1 && "$CIT" --check "$img" > /dev/null 2>&1; then ok; else bad "$img $alloc: -V or --check failed"; fi
            (cd x && "$CIT" -X '*' "../$img" > /dev/null 2>&1)
            if cmp -s x/a.prg a && cmp -s x/b.prg b && cmp -s x/c.prg c; then ok; else bad "$img $alloc: contents differ"; fi
        done
    done
    cd .. && rm -rf hd
}
hd_test

# 8280 (DOS 3.0, sectors 1-26 per side): the empty image byte identical to
# VICE (c1541 d83, formerly d8280), blocks free as the DOS counts them (track 0 included,
# directory track left out), files with --alloc dos in the same blocks as
# VICE writes them (checked block by block; only buffer rests differ), REL
# with a super side sector, round trip with every strategy
d8280_test() {
    rm -rf d82 && mkdir d82 && cd d82 || exit 2
    "$CIT" --image-type 8280 -n test -i ab e > /dev/null 2>&1
    if [ -f e.d83 ] && [ "$(cksum < e.d83 | cut -d' ' -f1)" = 3835323607 ]; then ok; else bad "8280: empty image differs from VICE"; fi
    if "$CIT" e.d83 | grep -q "^3946 blocks free"; then ok; else bad "8280: blocks free"; fi
    # older images: an 8280 in a .d82 is still recognised by its size
    cp e.d83 old.d82
    if "$CIT" old.d82 2>/dev/null | grep -q "^3946 blocks free"; then ok; else bad "8280 in .d82 not recognised"; fi
    args=""
    for i in 1 2 3 4 5 6 7 8 9 10; do
        head -c $((i * 1700)) /dev/zero | tr '\000' "$(printf "\\$(printf %o $((64 + i)))")" > f$i
        args="$args -f f$i -w f$i"
    done
    head -c 200000 /dev/zero | tr '\000' 'Z' > big
    # shellcheck disable=SC2086
    "$CIT" -q --image-type 8280 -n test -i ab --alloc dos $args -f big -w big d.d82 > /dev/null 2>&1
    if [ "$(cksum < d.d82 | cut -d' ' -f1)" = 57886680 ]; then ok; else bad "8280: --alloc dos differs from the DOS"; fi
    head -c 3000 /dev/urandom > a; head -c 100000 /dev/urandom > b; printf 'x,1\r\ny,2\r\n' > 'c[rs20].rel'
    for alloc in cc1541 dos auto; do
        rm -f t.d82 && rm -rf x && mkdir x
        "$CIT" --image-type 8280 --alloc $alloc -n t -f a -w a -f b -w b -w 'c[rs20].rel' t.d82 > /dev/null 2>&1
        if "$CIT" -V t.d82 > /dev/null 2>&1 && "$CIT" --check t.d82 > /dev/null 2>&1; then ok; else bad "8280 $alloc: -V or --check failed"; fi
        (cd x && "$CIT" -X '*' ../t.d82 > /dev/null 2>&1)
        if cmp -s x/a.prg a && cmp -s x/b.prg b && [ -f 'x/c[rs20].rel' ]; then ok; else bad "8280 $alloc: contents differ"; fi
        if "$CIT" --layout c t.d82 | grep -q "super side sector"; then ok; else bad "8280 $alloc: no super side sector"; fi
    done
    cd .. && rm -rf d82
}
d8280_test

# 2040/3040 (DOS 1, D67): empty image byte identical to VICE (c1541 d67),
# 670 blocks free, --alloc dos in the same blocks as the real DOS 1 (an
# image written by the 2040 in VICE gave the same layout), no REL files
d67_test() {
    rm -rf d67 && mkdir d67 && cd d67 || exit 2
    "$CIT" --image-type 2040 -n test -i ab e > /dev/null 2>&1
    if [ -f e.d67 ] && [ "$(cksum < e.d67 | cut -d' ' -f1)" = 797299535 ]; then ok; else bad "D67: empty image differs from VICE"; fi
    if "$CIT" e.d67 | grep -q "^670 blocks free"; then ok; else bad "D67: blocks free"; fi
    for i in 1 2 3; do head -c $((i * 15000)) /dev/zero | tr '\000' "$(printf "\\$(printf %o $((64 + i)))")" > g$i; done
    "$CIT" -q --image-type 2040 -n test -i ab --alloc dos -f g1 -w g1 -f g2 -w g2 -f g3 -w g3 d.d67 > /dev/null 2>&1
    if [ "$(cksum < d.d67 | cut -d' ' -f1)" = 2871209204 ]; then ok; else bad "D67: --alloc dos differs"; fi
    printf 'x\r' > 'r[rs10].rel'
    if "$CIT" -q -w 'r[rs10].rel' e.d67 > /dev/null 2>&1; then bad "D67: a REL file must be refused"; else ok; fi
    for alloc in cc1541 dos auto; do
        rm -f t.d67 && rm -rf x && mkdir x
        "$CIT" --alloc $alloc -n t -f a -w g1 -f b -w g3 t.d67 > /dev/null 2>&1
        if "$CIT" -V t.d67 > /dev/null 2>&1 && "$CIT" --check t.d67 > /dev/null 2>&1; then ok; else bad "D67 $alloc: -V or --check failed"; fi
        (cd x && "$CIT" -X '*' ../t.d67 > /dev/null 2>&1)
        if cmp -s x/a.prg g1 && cmp -s x/b.prg g3; then ok; else bad "D67 $alloc: contents differ"; fi
    done
    cd .. && rm -rf d67
}
d67_test

# HD-DOS (8061/8062 floppy, 8070 hard disk): empty images byte identical to
# VICE (c1541 d61/d62/d70), blocks free, files with --alloc dos in the same
# blocks as VICE writes them (checked block by block, the second directory
# block included; only buffer rests differ), REL files, round trips.  A new
# D70 has the system files ASTERISK and COPY (as VICE writes them since
# 8zoll 72156a96b); the empty D70 differs from VICE only in the buffer rest
# of the last block of COPY
hddos_test() {
    rm -rf hdd && mkdir hdd && cd hdd || exit 2
    args=""
    for i in 1 2 3 4 5 6 7 8 9 10; do
        head -c $((i * 1700)) /dev/zero | tr '\000' "$(printf "\\$(printf %o $((64 + i)))")" > f$i
        args="$args -f f$i -w f$i"
    done
    head -c 200000 /dev/zero | tr '\000' 'Z' > big
    head -c 3000 /dev/urandom > a; head -c 100000 /dev/urandom > b; printf 'x,1\r\ny,2\r\n' > 'c[rs20].rel'
    for m in "8061 d61 4007377244 3106 2760911374" "8062 d62 3554311673 6215 3660822590" "8070 d70 2287058782 32743 1352341919"; do
        set -- $m
        "$CIT" --image-type "$1" -n test -i ab e > /dev/null 2>&1
        if [ -f "e.$2" ] && [ "$(cksum < "e.$2" | cut -d' ' -f1)" = "$3" ]; then ok; else bad "$1: empty image differs from VICE"; fi
        if "$CIT" "e.$2" | grep -q "^$4 blocks free"; then ok; else bad "$1: blocks free"; fi
        # shellcheck disable=SC2086
        "$CIT" -q --image-type "$1" -n test -i ab --alloc dos $args -f big -w big "d.$2" > /dev/null 2>&1
        if [ "$(cksum < "d.$2" | cut -d' ' -f1)" = "$5" ]; then ok; else bad "$1: --alloc dos differs from the DOS"; fi
        for alloc in cc1541 dos auto; do
            rm -f "t.$2" && rm -rf x && mkdir x
            "$CIT" --image-type "$1" --alloc $alloc -n t -f a -w a -f b -w b -w 'c[rs20].rel' "t.$2" > /dev/null 2>&1
            if "$CIT" -V "t.$2" > /dev/null 2>&1 && "$CIT" --check "t.$2" > /dev/null 2>&1; then ok; else bad "$1 $alloc: -V or --check failed"; fi
            (cd x && "$CIT" -X '*' "../t.$2" > /dev/null 2>&1)
            if cmp -s x/a.prg a && cmp -s x/b.prg b && [ -f 'x/c[rs20].rel' ]; then ok; else bad "$1 $alloc: contents differ"; fi
        done
        rm -f "e.$2" "d.$2" "t.$2"
    done
    cd .. && rm -rf hdd
}
hddos_test

# 8070 system files: a new D70 has ASTERISK and COPY in the first two
# slots; --8070-system writes them back (deleted, other files in their
# slots) without duplicates; a folder round trip keeps one of each; not for
# other images
hd8070_sys_test() {
    rm -rf hds && mkdir hds && cd hds || exit 2
    head -c 3000 /dev/urandom > a; head -c 900 /dev/urandom > b
    "$CIT" --image-type 8070 -n t -i ab -f a -w a n.d70 > /dev/null 2>&1
    first2() { "$CIT" "$1" | sed -n '4,5p' | tr -s ' ' | cut -d' ' -f2 | tr '\n' ' '; }
    if [ "$(first2 n.d70)" = '"asterisk" "copy" ' ]; then ok; else bad "8070: new D70 without system files"; fi
    "$CIT" --delete asterisk --delete copy n.d70 > /dev/null 2>&1
    "$CIT" -f b -w b -f c -w b n.d70 > /dev/null 2>&1
    "$CIT" --8070-system n.d70 > /dev/null 2>&1
    if [ "$(first2 n.d70)" = '"asterisk" "copy" ' ] && [ "$("$CIT" n.d70 | grep -c 'prg')" = 5 ]; then ok; else bad "8070: --8070-system"; fi
    if "$CIT" -V n.d70 > /dev/null 2>&1; then ok; else bad "8070: --8070-system leaves an unclean image"; fi
    "$CIT" --8070-system n.d70 > /dev/null 2>&1
    if [ "$("$CIT" n.d70 | grep -c 'prg')" = 5 ]; then ok; else bad "8070: --8070-system twice"; fi
    "$CIT" --convert n.d70 fo > /dev/null 2>&1 && "$CIT" -D 8070 --convert fo r.d70 > /dev/null 2>&1
    if [ "$(first2 r.d70)" = '"asterisk" "copy" ' ] && [ "$("$CIT" r.d70 | grep -c 'prg')" = 5 ]; then ok; else bad "8070: folder round trip"; fi
    "$CIT" --image-type 8062 -n t -i ab e.d62 > /dev/null 2>&1
    if ! "$CIT" --8070-system e.d62 > /dev/null 2>&1 && ! "$CIT" e.d62 | grep -q asterisk; then ok; else bad "8070: --8070-system on a D62"; fi
    cd .. && rm -rf hds
}
hd8070_sys_test

# the tools: --sums, --layout, --block/--poke, --diff, --check, --json
tools_test() {
    rm -rf tt && mkdir tt && cd tt || exit 2
    head -c 3000 /dev/zero | tr '\000' 'A' > a
    "$CIT" -q -n t -f a -w a -f b -w a k.d64 > /dev/null 2>&1
    if "$CIT" --sums k.d64 | grep -A1 '"a" .* 3000' | grep -q 'crc32 93aaf669'; then ok; else bad "--sums"; fi
    # standard check values of "123456789" and the CBM ROM sum with carry
    printf '123456789' > check.bin
    S=$("$CIT" --sums check.bin)
    for v in "crc32 cbf43926" "crc16/xmodem 31c3" "crc16/arc bb3d" "crc16/ccitt 29b1" "sum32 000001dd" "sum16 01dd" "xor \$31" "cbm \$de" "sum \$dd" \
             "md5   25f9e794323b453885f5181f1b624d0b" "sha1 f7c3bc1d808e04732adf679965ccc34ca7ae3441"; do
        if echo "$S" | grep -q "$v"; then ok; else bad "--sums $v"; fi
    done
    # a 4K part summing up to $d0 fits a ROM at $D000
    head -c 4095 /dev/zero > rom.bin; printf '\320' >> rom.bin; cat rom.bin rom.bin > rom2.bin
    if "$CIT" --sums rom.bin | grep -q 'cbm \$d0 (ROM at \$D000)'; then ok; else bad "--sums ROM hint"; fi
    if "$CIT" --sums rom2.bin | grep -q 'cbm per 4K: \$d0 (ROM at \$D000) \$d0'; then ok; else bad "--sums per 4K"; fi
    printf '\001\010\000\000' > t.prg
    if "$CIT" --sums t.prg | grep -q 'load \$0801'; then ok; else bad "--sums load address"; fi
    if "$CIT" --layout a k.d64 | grep -q '(12)'; then ok; else bad "--layout"; fi
    if "$CIT" --diff k.d64 k.d64 > /dev/null; then ok; else bad "--diff of an image with itself"; fi
    if "$CIT" --check k.d64 > /dev/null; then ok; else bad "--check of a clean image"; fi
    cp k.d64 bad.d64
    "$CIT" -q --poke 1/10:0=99,1 bad.d64
    if "$CIT" --block 1/10 bad.d64 | grep -q "^00: 63 01"; then ok; else bad "--poke/--block"; fi
    "$CIT" --check bad.d64 > out 2>&1
    if [ $? -eq 2 ] && grep -q "invalid block 99/1" out; then ok; else bad "--check of a broken chain"; fi
    if "$CIT" --diff k.d64 bad.d64 > out 2>&1; then bad "--diff must report the change"; else grep -q "block chain broken" out && ok || bad "--diff output"; fi
    if "$CIT" --json k.d64 | grep -q '"crc32": "93aaf669"'; then ok; else bad "--json"; fi
    # -X names: {$xx} for characters without a FAT counterpart, shifted
    # letters as A-Z; --convert reads them back to the same PETSCII names
    rm -rf xn && mkdir xn && printf 'hi\r' > xn/d1
    (cd xn && "$CIT" -q -f 'a/b' -T SEQ -w d1 -f 'sp #5e#5c' -T USR -w d1 -f '#c1b' -T SEQ -w d1 t.d64 && "$CIT" -q -X '*' t.d64 >/dev/null 2>&1)
    if [ -f 'xn/a{$2F}b.seq' ] && [ -f 'xn/sp {$5E}{$5C}.usr' ] && [ -f xn/Ab.seq ]; then ok; else bad "-X {\$xx} names"; fi
    mkdir -p xn/back && cp xn/*.seq xn/*.usr xn/back/ && "$CIT" -q --convert xn/back xn/b.d64 >/dev/null 2>&1
    if [ "$("$CIT" --json xn/t.d64 | grep -o '"name_hex": "[0-9a-f]*"' | sort)" = "$("$CIT" --json xn/b.d64 | grep -o '"name_hex": "[0-9a-f]*"' | sort)" ]; then ok; else bad "{\$xx} names back"; fi
    # --repair: a lost block (track 30 sector 0 used in the BAM) is freed again,
    # the image is the same as before; a broken chain is cut (as V of
    # NODISKEMU-pico does), the image is clean afterwards
    cp k.d64 lost.d64 && "$CIT" -q --poke 18/0:120=17,0xfe lost.d64
    "$CIT" --check lost.d64 > /dev/null; c=$?
    "$CIT" -q --repair lost.d64 > out 2>&1
    if [ $c -eq 1 ] && grep -q "1 block freed" out && cmp -s k.d64 lost.d64; then ok; else bad "--repair of a lost block"; fi
    cp bad.d64 bad0.d64; "$CIT" -q --repair bad.d64 > out 2>&1; c=$?
    if [ $c -eq 0 ] && grep -q "chain cut after" out && "$CIT" --check bad.d64 > /dev/null; then ok; else bad "--repair cuts a broken chain"; fi
    # an unclosed but complete file is closed, a deleted entry whose blocks
    # are still allocated becomes LOST.1 with --forensic
    cp k.d64 open.d64 && "$CIT" -q --poke 18/1:2=0x02 open.d64
    "$CIT" -q --repair open.d64 > out 2>&1
    if grep -q "unclosed but complete" out && "$CIT" --check open.d64 > /dev/null; then ok; else bad "--repair closes a complete unclosed file"; fi
    cp k.d64 gone.d64 && "$CIT" -q --poke 18/1:2=0 gone.d64
    "$CIT" -q --forensic gone.d64 > out 2>&1
    if grep -q 'kept as DEL "lost.1"' out && "$CIT" --check gone.d64 > /dev/null; then ok; else bad "--forensic keeps lost chains"; fi
    # --delete: blocks freed, image clean, -R 1 brings the file back; a
    # separator line pointing into the directory frees nothing
    cp k.d64 del.d64; free0=$("$CIT" --json del.d64 | grep -o '"blocks_free": [0-9]*')
    "$CIT" -q --delete a del.d64 > out 2>&1
    if grep -q 'Deleted "a"' out && "$CIT" --check del.d64 > /dev/null && [ "$("$CIT" --json del.d64 | grep -o '"blocks_free": [0-9]*')" != "$free0" ]; then ok; else bad "--delete"; fi
    "$CIT" -q -R 1 del.d64 > /dev/null 2>&1
    if [ "$("$CIT" --json del.d64 | grep -o '"crc32": "[0-9a-f]*"')" = "$("$CIT" --json k.d64 | grep -o '"crc32": "[0-9a-f]*"')" ]; then ok; else bad "-R after --delete"; fi
    if "$CIT" -q --delete-entry 99 del.d64 > /dev/null 2>&1; then bad "--delete-entry of a missing entry"; else ok; fi
    # --dirmove: the third entry first, then back: the same image again
    printf 'x' > m1.prg; printf 'y' > m2.prg; printf 'z' > m3.prg
    "$CIT" -q -w m1.prg -w m2.prg -w m3.prg mv.d64 && cp mv.d64 mv0.d64
    "$CIT" -q --dirmove 3 1 mv.d64
    if [ "$("$CIT" --json mv.d64 | grep -o '"name": "m[0-9].prg"' | tr -d '\n')" = '"name": "m3.prg""name": "m1.prg""name": "m2.prg"' ]; then ok; else bad "--dirmove order"; fi
    "$CIT" -q --dirmove 1 3 mv.d64
    if cmp -s mv.d64 mv0.d64; then ok; else bad "--dirmove there and back"; fi
    # -L: a closed entry points to the header (VALIDATE of the drive stops
    # at 0/0); --check reports 0/0, --repair bends it, -V goes on
    printf 'a' > ra.prg
    "$CIT" -q -f "#c0#c0" -T DEL -L lh.d64 && "$CIT" -q -f "#c0#c0" -T DEL -N -L lh.d64
    if [ "$("$CIT" --block 18/1 lh.d64 | sed -n 2p | cut -c14-18)" = "12 00" ] && "$CIT" --check lh.d64 > /dev/null; then ok; else bad "-L points to the header"; fi
    "$CIT" -q --poke 18/1:3=0,0 lh.d64; "$CIT" --check lh.d64 > out; c=$?
    "$CIT" -V lh.d64 > vout 2>&1; v=$?
    "$CIT" -V -w ra.prg lh.d64 > /dev/null 2> err; w=$?
    if [ $c -eq 1 ] && grep -q "points to 0/0" out && [ $v -eq 1 ] && cmp -s out vout && [ $w -eq 1 ] && grep -q "nothing is written" err; then ok; else bad "--check/-V of an entry at 0/0"; fi
    "$CIT" -q --repair lh.d64 > /dev/null
    if "$CIT" --check lh.d64 > /dev/null && [ "$("$CIT" --block 18/1 lh.d64 | sed -n 2p | cut -c14-18)" = "12 00" ]; then ok; else bad "--repair of an entry at 0/0"; fi
    # --rename: equal names only for DEL entries; the hash check leaves DEL out
    printf 'b' > rb.prg; "$CIT" -q -w ra.prg -w rb.prg lh.d64
    if "$CIT" -q --rename 4 ra.prg lh.d64 > /dev/null 2>&1; then bad "--rename to a name in use"; else ok; fi
    if "$CIT" -q --rename 2 "#c0#c0" lh.d64 > /dev/null 2>&1 && "$CIT" -q --rename 4 "neu#a0name" lh.d64 > /dev/null 2>&1 \
       && "$CIT" --json lh.d64 | grep -q '"name_hex": "4e4555a04e414d45'; then ok; else bad "--rename"; fi
    # DOS 2.7 (D80/D82): a separator line gets a block of its own, shown as 1;
    # one pointing into the header chain is repairable, --repair gives it a
    # block (the VALIDATE of the 8050/8250 stops with 65 NO BLOCK otherwise)
    "$CIT" -q -f "#c0#c0" -T DEL -L s27.d80
    if "$CIT" s27.d80 2>/dev/null | grep -q '^1 *"' && "$CIT" --check s27.d80 > /dev/null && "$CIT" -V s27.d80 > /dev/null 2>&1; then ok; else bad "-L on D80: a block of its own"; fi
    "$CIT" -q --poke 39/1:3=39,0 s27.d80; "$CIT" --check s27.d80 > out; c=$?
    "$CIT" -q --repair s27.d80 > /dev/null
    if [ $c -eq 1 ] && grep -q "65 NO BLOCK" out && "$CIT" --check s27.d80 > /dev/null && [ "$("$CIT" --block 39/1 s27.d80 | sed -n 2p | cut -c14-15)" != "27" ]; then ok; else bad "--repair of a separator line on D80"; fi
    # a 1581 partition (3 tracks from 1/0): a reserved range of blocks
    "$CIT" -q -f part -T 133 -L p.d81 && "$CIT" -q --poke 40/3:3=1,0 --poke 40/3:30=120,0 p.d81
    "$CIT" --check p.d81 > out; c=$?
    "$CIT" -q --repair p.d81 > /dev/null
    if [ $c -eq 1 ] && grep -q "1/0 to 3/39 (120)" out && "$CIT" -V p.d81 > /dev/null 2>&1 \
       && "$CIT" --json p.d81 | grep -q '"kind": "partition"' && [ "$("$CIT" --json p.d81 | grep -o '"blocks_free": [0-9]*')" = '"blocks_free": 3040' ]; then ok; else bad "1581 partition"; fi
    # a separator line pointing into the directory is a note, not a problem
    "$CIT" -q -f "#c0#c0#c0" -T DEL -L sep.d64 && "$CIT" -q --poke 18/1:3=18,0 sep.d64
    "$CIT" --check sep.d64 > out 2>&1
    if [ $? -eq 0 ] && grep -q "points into the directory" out; then ok; else bad "--check of directory art pointing into the directory"; fi
    "$CIT" -q --delete-entry 1 sep.d64 > out 2>&1
    if grep -q "0 blocks freed" out && "$CIT" --check sep.d64 > /dev/null; then ok; else bad "--delete-entry of a separator line"; fi
    cd .. && rm -rf tt
}
tools_test

# images of SD cards: format, copy in and out, folders, delete; fsck.fat
# checks the file system when it is installed
sd_test() {
    rm -rf sdt && mkdir sdt && cd sdt || return
    for size in 1M 32M 64M 2G; do
        "$CIT" --sd-new n$size.img $size "CIT TEST" > /dev/null || { bad "--sd-new $size"; continue; }
        if command -v fsck.fat > /dev/null; then
            fsck.fat -n n$size.img > /dev/null 2>&1 && ok || bad "fsck.fat after --sd-new $size"
        fi
    done
    "$CIT" --sd-info n2G.img | grep -q "FAT32" && ok || bad "--sd-new 2G must be FAT32"
    "$CIT" --sd-info n2G.img | grep -q "no partition table" && ok || bad "--sd-new without partition table"
    if "$CIT" --sd-new big.img 33G 2> /dev/null; then bad "--sd-new over 32 GB"; else ok; fi
    mkdir -p src/games/pet; head -c 174848 /dev/urandom > src/games/a.d64
    head -c 3000000 /dev/urandom > "src/games/pet/b c.prg"; : > src/games/empty.seq
    "$CIT" --sd-put n64M.img src/games > /dev/null && ok || bad "--sd-put"
    "$CIT" --sd-mkdir n64M.img /x /x/y > /dev/null && ok || bad "--sd-mkdir"
    "$CIT" --sd-put n64M.img --to /x/y src/games/a.d64 > /dev/null && ok || bad "--sd-put --to"
    "$CIT" --sd-dir n64M.img /games/pet | grep -q "3000000  b c.prg" && ok || bad "--sd-dir"
    mkdir out
    "$CIT" --sd-get n64M.img --to out /games /x/y/a.d64 > /dev/null && ok || bad "--sd-get"
    diff -r src/games out/games > /dev/null && cmp -s src/games/a.d64 out/a.d64 && ok || bad "--sd-put/--sd-get round trip"
    if "$CIT" --sd-del n64M.img /x 2> /dev/null; then bad "--sd-del of a folder that is not empty"; else ok; fi
    "$CIT" --sd-del n64M.img /x/y/a.d64 /x/y /x > /dev/null && ok || bad "--sd-del"
    if "$CIT" --sd-get n64M.img --to out /x 2> /dev/null; then bad "--sd-get of a deleted folder"; else ok; fi
    if command -v fsck.fat > /dev/null; then
        fsck.fat -n n64M.img > /dev/null 2>&1 && ok || bad "fsck.fat after copying and deleting"
    fi
    # a link back to the folder itself must not make --sd-put run forever
    if ln -s .. src/loop 2> /dev/null; then
        "$CIT" --sd-put n64M.img --to /x2 src > /dev/null 2>&1
        "$CIT" --sd-mkdir n64M.img /l > /dev/null 2>&1
        "$CIT" --sd-put n64M.img --to /l src 2> err > /dev/null
        grep -q "is a link, skipped" err && ok || bad "--sd-put must skip links"
    fi
    # cards: a file stands in for the removable drive
    truncate -s 64M card.bin 2> /dev/null || dd if=/dev/zero of=card.bin bs=1048576 count=64 2> /dev/null
    if echo no | CIT_TEST_DEVICE=card.bin "$CIT" --sd-write n32M.img test > /dev/null 2>&1; then bad "--sd-write must ask"; else ok; fi
    CIT_TEST_DEVICE=card.bin "$CIT" --sd-write n64M.img test --yes > wr.log 2>&1 && grep -q "checked" wr.log && ok || { bad "--sd-write"; tail -3 wr.log; }
    cmp -s n64M.img card.bin && ok || bad "--sd-write: card differs"
    CIT_TEST_DEVICE=card.bin "$CIT" --sd-read test back.img > /dev/null 2>&1 && cmp -s back.img card.bin && ok || bad "--sd-read"
    if CIT_TEST_DEVICE=card.bin "$CIT" --sd-write n2G.img test --yes > /dev/null 2>&1; then bad "an image larger than the card must be refused"; else ok; fi
    if "$CIT" --sd-write n64M.img /dev/vda --yes > /dev/null 2>&1; then bad "a fixed disk must be refused"; else ok; fi
    # --sd-get --clean: only on removable drives (here a folder stands in)
    mkdir -p fix stick/old/deep; echo x > fix/keep; echo y > stick/old/deep/z
    if "$CIT" --sd-get n64M.img --to fix --clean --yes /games > /dev/null 2>&1; then bad "--clean outside a removable drive"; else ok; fi
    [ -f fix/keep ] && ok || bad "--clean must not touch a fixed folder"
    CIT_TEST_REMOVABLE=stick "$CIT" --sd-get n64M.img --to stick --clean --yes /games > /dev/null 2>&1 && ok || bad "--clean --yes"
    [ ! -e stick/old ] && [ -f stick/games/a.d64 ] && ok || bad "--clean must empty the stick, then copy"
    if HOME="$(pwd)/fix" "$CIT" --sd-get n64M.img --to fix --clean --force --yes /games > /dev/null 2>&1; then bad "--clean on the home folder"; else ok; fi
    cd .. && rm -rf sdt
}
sd_test

# -XA and the way back: SEQ as text, REL as CSV, BASIC through petcat (if
# installed); every way back must give the same bytes
xa_test() {
    rm -rf xat && mkdir xat && cd xat || return
    printf 'Hallo\rWelt\r' | tr 'a-z' 'A-Z' > brief.seq
    head -c 100 /dev/urandom > bin.seq
    printf 'AB\000CD\000\rE' > z.seq
    # REL with 3 records of 16 bytes: text, unused, binary
    { printf 'MEIER\r 1250 \r'; head -c 3 /dev/zero; printf '\377'; head -c 15 /dev/zero; printf 'X\001\002\r\377'; head -c 11 /dev/zero; } > "k[rs16].rel"
    "$CIT" -n xa -T SEQ -w brief.seq -T SEQ -w bin.seq -T SEQ -w z.seq -w "k[rs16].rel" a.d64 > /dev/null
    mkdir out && cd out || return
    "$CIT" --lf -XA "*" ../a.d64 > /dev/null 2>&1
    [ -f brief.seq.txt ] && ok || bad "-XA: text SEQ must become .txt"
    [ -f bin.seq.seq ] && ok || bad "-XA: binary SEQ must stay .seq"
    [ -f z.seq.txt ] && ok || bad "-XA: SEQ with \$00 separators is text"
    [ -f "k[rs16].csv" ] && ok || bad "-XA: REL must become name[rsNN].csv"
    grep -q '^meier; 1250 ;$' "k[rs16].csv" && ok || bad "-XA: CSV fields"
    [ "$(sed -n 2p "k[rs16].csv")" = "" ] && ok || bad "-XA: unused record must be an empty line"
    cd .. || return
    "$CIT" --convert out b.d64 > /dev/null 2>&1
    for f in brief.seq bin.seq z.seq k; do
        a=$("$CIT" --sums a.d64 | grep -A1 "\"$f\"" | grep -o 'crc32 [0-9a-f]*')
        b=$("$CIT" --sums b.d64 | grep -A1 "\"$f\"" | grep -o 'crc32 [0-9a-f]*')
        [ -n "$a" ] && [ "$a" = "$b" ] && ok || bad "-XA/--convert round trip of $f"
    done
    "$CIT" --sums b.d64 | grep -q "record length 16" && ok || bad "REL record length from [rs16]"
    for o in '|' '{EOR}' eol; do
        rm -f z.seq.txt
        "$CIT" --lf --seq-00 "$o" -XA z.seq a.d64 > /dev/null 2>&1
        "$CIT" -n z --seq-00 "$o" -w z.seq.txt z.d64 > /dev/null 2>&1
        a=$("$CIT" --sums a.d64 | grep -A1 '"z.seq"' | grep -o 'crc32 [0-9a-f]*')
        b=$("$CIT" --sums z.d64 | grep -A1 '"z.seq"' | grep -o 'crc32 [0-9a-f]*')
        [ -n "$a" ] && [ "$a" = "$b" ] && ok || bad "--seq-00 $o round trip"
        rm -f z.d64
    done
    if "$CIT" --seq-00 a -XA z.seq a.d64 > /dev/null 2>&1; then bad "--seq-00 a must be refused"; else ok; fi
    printf 'Name;Ort\r\n"a;b";"x ""y"""\r\n;\r\n' > excel.csv
    "$CIT" -n e -w excel.csv e.d64 > /dev/null 2>&1 && ok || bad "-w excel.csv"
    "$CIT" --sums e.d64 | grep -q "record length 9" && ok || bad "CSV record length from the longest line"
    if "$CIT" -n e -w "k[rs3].csv" -w out/../excel.csv f.d64 > /dev/null 2>&1; then bad "a record longer than [rsNN] must be refused"; else ok; fi
    # text that ends inside an escape must give an error, not read on
    printf 'abc{0x4' > cut.txt
    if "$CIT" -n c -w cut.txt c.d64 > /dev/null 2>&1; then bad "an escape cut off at the end must be refused"; else ok; fi
    printf 'M\303\274ller\n' > u.csv
    if "$CIT" -n u -w u.csv u.d64 > /dev/null 2>&1; then bad "a character without PETSCII must be refused"; else ok; fi
    # BASIC: own tokenizer (token.c), no petcat needed
    printf '10 print"{clr}hallo"\n20 goto 10\n' > h.txt
    "$CIT" --basic crunch h.txt h.prg 0801 > /dev/null
    printf '10 sys2061\n' > s.txt
    "$CIT" --basic crunch s.txt s0.prg 0801 > /dev/null
    cat s0.prg > s.prg; printf '\251\001\140' >> s.prg
    # PET 2001 LRE: graphics BASIC tokens on BASIC 4
    printf '10 init:map(0,319,0,199):plot(10,20,1):dopen#1,"x"\n' > g.txt
    "$CIT" --basic crunch g.txt g.prg 0401 lre4 > /dev/null
    # machine code in a REM line, every byte 1-255, spaces at the end
    python3 -c "import sys; b=bytes(range(1,256))+b'  '; l=bytes([0x10,0x08,0x0a,0x00,0x8f])+b+b'\0'; n=0x0801+len(l); l=bytes([n&255,n>>8])+l[2:]; sys.stdout.buffer.write(bytes([1,8])+l+b'\0\0')" > r.prg 2> /dev/null || cp h.prg r.prg
    "$CIT" -n p -w h.prg -w s.prg -w g.prg -w r.prg p.d64 > /dev/null
    mkdir pout && cd pout || return
    "$CIT" -XA "*" ../p.d64 > /dev/null 2>err
    [ -f "h.prg[la0801].bas" ] && ok || bad "-XA: BASIC must become name[la0801].bas"
    [ -f s.prg.prg ] && grep -q "SYS line" err && ok || bad "-XA: SYS with machine code must stay PRG"
    [ -f "g.prg[la0401][blre4].bas" ] && grep -q "map(0,319,0,199):plot" "g.prg[la0401][blre4].bas" && ok || bad "-XA: LRE 4 listing"
    [ -f "r.prg[la0801].bas" ] && ok || bad "-XA: REM with machine code"
    cd .. || return
    "$CIT" --convert pout p2.d64 > /dev/null 2>&1
    for f in h.prg g.prg r.prg; do
        a=$("$CIT" --sums p.d64 | grep -A1 "\"$f\"" | grep -o 'crc32 [0-9a-f]*')
        b=$("$CIT" --sums p2.d64 | grep -A1 "\"$f\"" | grep -o 'crc32 [0-9a-f]*')
        [ -n "$a" ] && [ "$a" = "$b" ] && ok || bad "BASIC round trip of $f"
    done
    # a wrong line link (the ROM links anew on LOAD): listed, but -XA keeps PRG
    python3 -c "import sys; d=bytearray(open('h.prg','rb').read()); d[2]^=0x08; sys.stdout.buffer.write(d)" > w.prg 2> /dev/null || cp h.prg w.prg
    if "$CIT" --basic list w.prg 2>/dev/null | grep -q 'goto 10'; then ok; else bad "--basic list with a wrong line link"; fi
    if command -v petcat > /dev/null; then
        petcat -w2 -o hp.prg -- h.txt
        cmp -s h.prg hp.prg && ok || bad "the tokenizer must give the same bytes as petcat"
    fi
    cd .. && rm -rf xat
}
xa_test

echo "formats: $pass ok, $fail failed"
[ $fail -eq 0 ]
