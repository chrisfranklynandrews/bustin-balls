#!/bin/sh
# Checks an SDCC link map for silent overlaps (SDCC's linker doesn't warn;
# the result just hangs or crashes).
#
# Usage: sh tools/check-map.sh build/.../file.map [limit | banked]
#   (none)  code must end before the data area, and the data by 0xF000
#           (the stack lives above).
#   limit   (hex, e.g. 8000): code must also end at or below this address.
#   banked  SMS ROM with banked code (devkitSMS layout):
#           - fixed code (_CODE, _HOME, _GSINIT, _GSFINAL, _INITIALIZER) must
#             end at or below 0x4000: slot 1 (0x4000-0x7FFF) is switched to
#             the code banks, so only bank 0 is always mapped;
#           - code bank n (area _BANKn, linked at n*0x10000 + 0x4000) must
#             end at or below n*0x10000 + 0x8000. Bank 1 shares ROM bank 1
#             with the SEGA/SDSC headers just below 0x8000, so it must end
#             at or below 0x17F00.
map="$1"
mode="$2"

# "start size" of an area, empty if the map doesn't have it
area() {
    sed -n "s/^$1  *\([0-9A-Fa-f]*\)  *\([0-9A-Fa-f]*\) =.*/\1 \2/p" "$map" | head -1
}

code=$(area _CODE)
data=$(sed -n 's/^_DATA  *\([0-9A-Fa-f]*\)  *[0-9A-Fa-f]* =.*/\1/p' "$map" | head -1)
if [ -z "$code" ] || [ -z "$data" ]; then
    echo "check-map: can't read _CODE/_DATA from $map" >&2
    exit 1
fi

if [ "$mode" = banked ]; then
    fixed_end=0
    for a in _CODE _HOME _GSINIT _GSFINAL _INITIALIZER; do
        v=$(area $a)
        [ -z "$v" ] && continue
        set -- $v
        e=$(( 0x$1 + 0x$2 ))
        [ $e -gt $fixed_end ] && fixed_end=$e
    done
    if [ $fixed_end -gt $(( 0x4000 )) ]; then
        printf 'check-map: fixed code ends at 0x%04X, past 0x4000 (bank 0) - move a module to a code bank (%s)\n' "$fixed_end" "$map" >&2
        exit 1
    fi
    printf 'check-map: fixed code ends 0x%04X (bank 0, %d bytes free)\n' "$fixed_end" $(( 0x4000 - fixed_end ))
    for n in 1 2 3 4 5 6 7; do
        v=$(area _BANK$n)
        [ -z "$v" ] && continue
        set -- $v
        e=$(( 0x$1 + 0x$2 ))
        limit=$(( n * 0x10000 + 0x8000 ))
        [ $n -eq 1 ] && limit=$(( 0x17F00 ))
        if [ $e -gt $limit ]; then
            printf 'check-map: BANK%d ends at 0x%05X, past 0x%05X (%s)\n' $n $e $limit "$map" >&2
            exit 1
        fi
        printf 'check-map: BANK%d ends 0x%05X (%d bytes free)\n' $n $e $(( limit - e ))
    done
    exit 0
fi

set -- $code
end=$(( 0x$1 + 0x$2 ))
start=$(( 0x$data ))
if [ "$end" -gt "$start" ]; then
    printf 'check-map: code ends at 0x%04X, past data start 0x%04X (%s)\n' "$end" "$start" "$map" >&2
    exit 1
fi
if [ -n "$mode" ] && [ "$end" -gt $(( 0x$mode )) ]; then
    printf 'check-map: code ends at 0x%04X, past the 0x%s limit (%s)\n' "$end" "$mode" "$map" >&2
    exit 1
fi
# the data must end with room left for the stack at the top of the 64KB:
# _DATA, and _INITIALIZED (initialised globals), which the linker puts after it
dsize=$(sed -n 's/^_DATA  *[0-9A-Fa-f]*  *\([0-9A-Fa-f]*\) =.*/\1/p' "$map" | head -1)
if [ -z "$dsize" ]; then
    echo "check-map: can't read the _DATA size from $map" >&2
    exit 1
fi
dend=$(( start + 0x$dsize ))
ibase=$(sed -n 's/^ *\([0-9A-Fa-f]*\)  *s__INITIALIZED .*/\1/p' "$map" | head -1)
ilen=$(sed -n 's/^ *\([0-9A-Fa-f]*\)  *l__INITIALIZED .*/\1/p' "$map" | head -1)
if [ -n "$ibase" ] && [ -n "$ilen" ] && [ $(( 0x$ibase + 0x$ilen )) -gt "$dend" ]; then
    dend=$(( 0x$ibase + 0x$ilen ))
fi
if [ "$dend" -gt $(( 0xF000 )) ]; then
    printf 'check-map: data ends at 0x%X, past 0xF000 (4KB kept for the stack) (%s)\n' "$dend" "$map" >&2
    exit 1
fi
printf 'check-map: code ends 0x%04X (%d bytes free), data 0x%04X-0x%04X: OK\n' "$end" $(( start - end )) "$start" "$dend"
