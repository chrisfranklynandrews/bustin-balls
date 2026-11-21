#!/bin/sh
# Fails if an SDCC link put code past the start of the data area.
# SDCC's linker silently lets _CODE overlap _DATA; the result just hangs.
# Usage: sh tools/check-map.sh build/.../file.map [limit]
#   limit (hex, e.g. 8000): code must also end at or below this address.
#   The SMS ROM uses 8000 - without ROM banking only 0x0000-0x7FFF is ROM.
map="$1"
limit="$2"
code=$(sed -n 's/^_CODE  *\([0-9A-Fa-f]*\)  *\([0-9A-Fa-f]*\) =.*/\1 \2/p' "$map" | head -1)
data=$(sed -n 's/^_DATA  *\([0-9A-Fa-f]*\)  *[0-9A-Fa-f]* =.*/\1/p' "$map" | head -1)
if [ -z "$code" ] || [ -z "$data" ]; then
    echo "check-map: can't read _CODE/_DATA from $map" >&2
    exit 1
fi
set -- $code
end=$(( 0x$1 + 0x$2 ))
start=$(( 0x$data ))
if [ "$end" -gt "$start" ]; then
    printf 'check-map: code ends at 0x%04X, past data start 0x%04X (%s)\n' "$end" "$start" "$map" >&2
    exit 1
fi
if [ -n "$limit" ] && [ "$end" -gt $(( 0x$limit )) ]; then
    printf 'check-map: code ends at 0x%04X, past the 0x%s limit (%s) - time for ROM banking\n' "$end" "$limit" "$map" >&2
    exit 1
fi
printf 'check-map: code 0x%04X bytes, ends 0x%04X, data at 0x%04X: OK\n' "0x$2" "$end" "$start"
