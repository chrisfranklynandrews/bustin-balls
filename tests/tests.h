/* Test groups. Shared groups run on PC and Z80; *_pc groups need 64/128-bit maths. */
#ifndef BB_TESTS_H
#define BB_TESTS_H

void test_core(void);
void test_bignum(void);
void test_sim(void);
void test_economy(void);
void test_prestige(void);
void test_save(void);

#ifdef BB_PC_TESTS
void test_bignum_fuzz_pc(void);
#endif

/*
 * Scratch game state shared by all test files (test_main.c). Worlds and Runs
 * are kilobytes each, and one set per file no longer fitted the Z80 test
 * program's 64KB with the code. Groups run one after another and every
 * test sets up what it uses, so sharing is safe. Files alias these with
 * their usual short names (w, r, m...).
 */
#include "world.h"
#include "economy.h"
#include "prestige.h"
extern World test_world[2];
extern Run   test_run[3];
extern Meta  test_meta[2];

#endif
