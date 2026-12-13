#!/bin/sh
# check-spark-banks.sh - tie the Spark bank pragmas in src/core to the SMS
# bank lists (Makefile SMS_BANK1_SRC/2/3), so the two cannot drift apart.
#
# Usage: check-spark-banks.sh 0 <SMS bank 1 core files...> \
#                             1 <SMS bank 2 core files...> \
#                             2 <SMS bank 3 core files...>
# (Spark bank n = SMS bank n+1; the Makefile lint target passes the lists.)
#
# Checks:
#  1. every src/core file in an SMS bank list carries, under BB_SPARK_BANKED,
#     `#pragma codeseg BANK<n>` and `#pragma constseg BANK<n>` for its group;
#  2. no other src/core/*.c carries BB_BANKED (in itself or its header)
#     without such a pragma, and no src/core/*.c carries a codeseg pragma
#     without being in an SMS bank list - a new banked core module must
#     join a list above (and gain a pragma) or land in Spark's fixed bank
#     silently. Allowlist: the fixed-bank per-frame modules that include
#     banked headers (world_setup.h via world.h) but define no banked
#     functions themselves;
#  3. src/spark/Makefile still builds the core with BB_SPARK_BANKED.
# SMS front-end files in the lists (src/sms/*) are skipped: they are not
# compiled into the Spark build.
set -u
fail=0
bank=
listed=""

for arg in "$@"; do
    case "$arg" in
    0|1|2)
        bank=$arg
        ;;
    *)
        listed="$listed $arg"
        case "$arg" in
        src/core/*) ;;
        *) continue ;;
        esac
        if [ -z "$bank" ]; then
            echo "check-spark-banks: file '$arg' before any bank number" >&2
            fail=1
            continue
        fi
        if ! grep -q "BB_SPARK_BANKED" "$arg"; then
            echo "check-spark-banks: $arg has no BB_SPARK_BANKED guard" >&2
            fail=1
        fi
        if ! grep -q "#pragma codeseg BANK$bank" "$arg"; then
            echo "check-spark-banks: $arg lacks '#pragma codeseg BANK$bank' (SMS bank $((bank + 1)))" >&2
            fail=1
        fi
        if ! grep -q "#pragma constseg BANK$bank" "$arg"; then
            echo "check-spark-banks: $arg lacks '#pragma constseg BANK$bank' (SMS bank $((bank + 1)))" >&2
            fail=1
        fi
        ;;
    esac
done

for f in src/core/*.c; do
    case " $listed " in
    *" $f "*) continue ;;
    esac
    hdr=${f%.c}.h
    if grep -q "#pragma codeseg BANK" "$f"; then
        echo "check-spark-banks: $f carries a Spark codeseg pragma but is not in SMS_BANK1/2/3_SRC" >&2
        fail=1
        continue
    fi
    case "`basename $f`" in
    world.c|field.c|rng.c|core.c) continue ;;
    esac
    if grep -q "BB_BANKED" "$f" $hdr 2>/dev/null; then
        echo "check-spark-banks: $f (or its header) uses BB_BANKED but has no Spark codeseg pragma and is not in an SMS bank list" >&2
        fail=1
    fi
done

if ! grep -q "BB_SPARK_BANKED" src/spark/Makefile; then
    echo "check-spark-banks: src/spark/Makefile does not define BB_SPARK_BANKED" >&2
    fail=1
fi
if ! grep -q "C_SOURCE_DIRS.*src/core" src/spark/Makefile; then
    echo "check-spark-banks: src/spark/Makefile C_SOURCE_DIRS does not include src/core" >&2
    fail=1
fi

if [ $fail -ne 0 ]; then
    echo "check-spark-banks: FAILED (see tools/check-spark-banks.sh)" >&2
    exit 1
fi
echo "check-spark-banks: OK"
