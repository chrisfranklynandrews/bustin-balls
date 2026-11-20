#include "testfw.h"
#include "core.h"

static uint16_t tf_run;
static uint16_t tf_failed;

void tf_puts(const char *s)
{
    while (*s) tf_putc(*s++);
}

void tf_put_hex16(uint16_t v)
{
    char buf[5];
    core_fmt_hex16(buf, v);
    tf_puts(buf);
}

void tf_put_u16(uint16_t v)
{
    char buf[6];
    uint8_t i = 5;
    buf[5] = '\0';
    do {
        buf[--i] = (char)('0' + (uint8_t)(v % 10u));
        v = (uint16_t)(v / 10u);
    } while (v);
    tf_puts(&buf[i]);
}

void tf_check(bool ok, const char *name, const char *file, uint16_t line)
{
    tf_run++;
    if (!ok) {
        tf_failed++;
        tf_puts("FAIL ");
        tf_puts(file);
        tf_puts(":");
        tf_put_u16(line);
        tf_puts(" ");
        tf_puts(name);
        tf_puts("\n");
    }
}

void tf_check_eq16(uint16_t a, uint16_t b, const char *name, const char *file, uint16_t line)
{
    tf_check(a == b, name, file, line);
    if (a != b) {
        tf_puts("     got 0x");
        tf_put_hex16(a);
        tf_puts(", expected 0x");
        tf_put_hex16(b);
        tf_puts("\n");
    }
}

void tf_check_eq32(uint32_t a, uint32_t b, const char *name, const char *file, uint16_t line)
{
    tf_check(a == b, name, file, line);
    if (a != b) {
        tf_puts("     got 0x");
        tf_put_hex16((uint16_t)(a >> 16));
        tf_put_hex16((uint16_t)a);
        tf_puts(", expected 0x");
        tf_put_hex16((uint16_t)(b >> 16));
        tf_put_hex16((uint16_t)b);
        tf_puts("\n");
    }
}

void tf_check_str(const char *a, const char *b, const char *name, const char *file, uint16_t line)
{
    const char *p = a, *q = b;
    while (*p && *p == *q) { p++; q++; }
    tf_check(*p == *q, name, file, line);
    if (*p != *q) {
        tf_puts("     got \"");
        tf_puts(a);
        tf_puts("\", expected \"");
        tf_puts(b);
        tf_puts("\"\n");
    }
}

uint8_t tf_finish(void)
{
    tf_puts(tf_failed ? "RESULT: FAILED " : "RESULT: OK ");
    tf_put_u16((uint16_t)(tf_run - tf_failed));
    tf_puts("/");
    tf_put_u16(tf_run);
    tf_puts(" passed\n");
    return tf_failed ? 1u : 0u;
}
