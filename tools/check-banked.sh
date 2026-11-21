#!/bin/sh
# Fails if a function prototype in one of the given headers lacks BB_BANKED.
# These headers belong to modules the SMS ROM puts in switchable code banks;
# calling an unmarked function there jumps into whatever bank is mapped.
# Usage: CC=gcc sh tools/check-banked.sh header.h...
fail=0
for h in "$@"; do
    # strip comments, drop preprocessor lines, then one statement per line
    bad=$(${CC:-gcc} -fpreprocessed -dD -E -P "$h" 2>/dev/null \
        | grep -v '^#' | tr '\n' ' ' | tr ';' '\n' \
        | grep -E '\)[[:space:]]*$' | grep -v typedef | sed 's/^[[:space:]]*//')
    if [ -n "$bad" ]; then
        echo "check-banked: $h: prototypes without BB_BANKED:"
        echo "$bad" | sed 's/^/    /'
        fail=1
    fi
done
[ $fail -eq 0 ] && echo "check-banked: OK"
exit $fail
