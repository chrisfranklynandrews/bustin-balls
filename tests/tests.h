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

#endif
