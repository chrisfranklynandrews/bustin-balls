/*
 * testfw.h - tiny test framework that runs on PC and on an emulated Z80.
 * No printf (too big for Z80); platforms only provide tf_putc/tf_exit.
 */
#ifndef BB_TESTFW_H
#define BB_TESTFW_H

#include "bb_types.h"

/* Provided per platform: support_pc.c / support_z80.c */
void tf_putc(char c);
void tf_exit(uint8_t failed);

void tf_puts(const char *s);
void tf_put_hex16(uint16_t v);
void tf_put_u16(uint16_t v);
void tf_check(bool ok, const char *name, const char *file, uint16_t line);
uint8_t tf_finish(void);

#define CHECK(cond) tf_check((cond), #cond, __FILE__, (uint16_t)__LINE__)
#define CHECK_EQ16(a, b) tf_check_eq16((uint16_t)(a), (uint16_t)(b), #a " == " #b, __FILE__, (uint16_t)__LINE__)
void tf_check_eq16(uint16_t a, uint16_t b, const char *name, const char *file, uint16_t line);

#define CHECK_EQ32(a, b) tf_check_eq32((uint32_t)(a), (uint32_t)(b), #a " == " #b, __FILE__, (uint16_t)__LINE__)
void tf_check_eq32(uint32_t a, uint32_t b, const char *name, const char *file, uint16_t line);

#define CHECK_STR(a, b) tf_check_str((a), (b), #a " == " #b, __FILE__, (uint16_t)__LINE__)
void tf_check_str(const char *a, const char *b, const char *name, const char *file, uint16_t line);

#endif
