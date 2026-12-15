# Bustin' Balls - Spark build (step 1: core only, headless front-end)
#
#   make            build dist/bustin-balls-spark.spk
#   make clean
#
# Uses the Spark SDK's template in the franklyn-spark repo (sibling checkout).
# The core in ../../src/core carries over unchanged; banked modules carry
# guarded `#pragma codeseg BANKk` lines that only this build activates
# (BB_SPARK_BANKED, src/core/bb_types.h): SMS banks 1/2/3 are Spark banks
# 0/1/2, Spark bank 3 holds the loading-screen title, and the last bank
# (4) is the fixed code bank, like SMS bank 0.
# Per-frame code (world_step, field, ...) stays in the fixed bank.

PROJECT := bustin-balls-spark
# The Spark SDK root (spark-sdk/ inside the franklyn-spark sibling checkout).
# Override with `make ROOT=/path/to/spark-sdk` or an environment ROOT.
ROOT ?= ../../../franklyn-spark/spark-sdk

BANK_COUNT := 5
C_SOURCE_DIRS := src/c ../../src/core
C_STANDARD := --std-c11
# Real-ball pool: 32 on Spark (12 on SMS), chosen by measurement with
# tools/pool-bench (step 6): at 32 real balls the CPU averages ~53% of a
# frame with no missed frames in clean runs; 48 averaged 68-72% and
# missed frames, so 32 is the largest size with comfortable headroom.
PROJECT_CFLAGS := -DBB_SPARK_BANKED -DMAX_BALLS=32u

include $(ROOT)/templates/spark-sdcc.mk

# Stamp buildDate in the packaging metadata with today's date at packaging
# time (rewrites packaging/spk-metadata.json only when the date changes).
.PHONY: gen-metadata
package: gen-metadata
gen-metadata:
	@$(NODE) -e 'const fs=require("fs");const p="packaging/spk-metadata.json";const m=JSON.parse(fs.readFileSync(p,"utf8"));const d=new Date();const t=d.getFullYear()*10000+(d.getMonth()+1)*100+d.getDate();if(m.buildDate!==t){m.buildDate=t;fs.writeFileSync(p,JSON.stringify(m,null,2)+"\n");}'
