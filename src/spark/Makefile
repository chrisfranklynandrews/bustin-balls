# Bustin' Balls - Spark build (step 1: core only, headless front-end)
#
#   make            build dist/bustin-balls-spark.spk
#   make clean
#
# Uses the Spark SDK's template in the franklyn-spark repo (sibling checkout).
# The core in ../../src/core carries over unchanged; banked modules carry
# guarded `#pragma codeseg BANKk` lines that only this build activates
# (BB_SPARK_BANKED, src/core/bb_types.h): SMS banks 1/2/3 are Spark banks
# 0/1/2, and the last bank (3) is the fixed code bank, like SMS bank 0.
# Per-frame code (world_step, field, ...) stays in the fixed bank.

PROJECT := bustin-balls-spark
ROOT := ../../../franklyn-spark/spark-sdk

BANK_COUNT := 4
C_SOURCE_DIRS := src/c ../../src/core
C_STANDARD := --std-c11
PROJECT_CFLAGS := -DBB_SPARK_BANKED

include $(ROOT)/templates/spark-sdcc.mk
