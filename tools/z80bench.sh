#!/bin/sh
# Z80 micro-benchmarks under ucsim. Usage (from repo root):
#   sh tools/z80bench.sh          all operations
#   sh tools/z80bench.sh 16 17    only these operation numbers (0 = loop overhead, always run)
# Prints average ucsim ticks (~Z80 T-states) per operation and the share of
# one NTSC frame (3.579545 MHz / 60 Hz = 59659 T-states).
set -e
ONLY=" $* "

SDCC=${SDCC:-sdcc}
UCSIM=${UCSIM:-ucsim_z80}
OUT=build/z80bench
N=${N:-100}
FRAME=59659
mkdir -p "$OUT"

names="empty-loop rng_next u16-sub u32-add u32-mul u16xu16->u32 bn_add(same-e) bn_add(diff-e) bn_sub bn_cmp bn_mul bn_mul_u16 bn_shl(norm) bn_pow10(250) bn_format(big) bn_format(small) world_step(full-pool) world_step(pool+hidden) world_seek(aim) world_seek(retarget) save_unpack(late) new_run(stage96) save_pack(late) meta_mods(lv100) pp_slow(stage300) meta_reapply(late) next_stage(s90) level_load_stage hp_units_per_hit field_clear level_pick level_data_build level_procedural hud(1.4e23) hud(1e75) bn_pow10(17) bn_div_u32 hud(12345678) sci(12345678) sci(1.4e23)"

CORE_RELS=""
for f in src/core/*.c; do
    CORE_RELS="$CORE_RELS $OUT/$(basename "$f" .c).rel"
    "$SDCC" -mz80 --std-c11 -Isrc/core -c "$f" -o "$OUT/$(basename "$f" .c).rel"
done

ticks() {
    # $1 = ihx file; prints simulated tick count
    # (with -G ucsim exits without printing the tick summary, so drive the console)
    (cd "$OUT" && printf 'run\nquit\n' | "$UCSIM" -I 'if=outputs[0xff]' "$(basename "$1")" 2>&1) \
        | tr -d '\r' | sed -n 's/^Simulated \([0-9]*\) ticks.*/\1/p'
}

printf '%-18s %10s %8s\n' "operation" "T-states" "% frame"
op=0
base=0
for name in $names; do
    if [ "$ONLY" != "  " ] && [ $op -ne 0 ] && [ "${ONLY#* $op }" = "$ONLY" ]; then
        op=$((op + 1))
        continue
    fi
    for n in 0 $N; do
        "$SDCC" -mz80 --std-c11 -Isrc/core -DOP=$op -DN=$n -c tests/bench_z80.c -o "$OUT/bench.rel"
        "$SDCC" -mz80 "$OUT/bench.rel" $CORE_RELS -o "$OUT/bench_${op}_${n}.ihx"
    done
    t0=$(ticks "$OUT/bench_${op}_0.ihx")
    t1=$(ticks "$OUT/bench_${op}_${N}.ihx")
    per=$(( (t1 - t0) / N ))
    if [ $op -eq 0 ]; then
        base=$per
        printf '%-18s %10s %8s\n' "$name" "$per" "(loop overhead, subtracted below)"
    else
        net=$(( per - base ))
        pct=$(( net * 10000 / FRAME ))
        printf '%-18s %10d %5d.%02d%%\n' "$name" "$net" $((pct / 100)) $((pct % 100))
    fi
    op=$((op + 1))
done
