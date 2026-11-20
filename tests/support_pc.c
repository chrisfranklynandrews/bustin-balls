#include <stdio.h>
#include <stdlib.h>
#include "testfw.h"

void tf_putc(char c)
{
    putchar(c);
}

void tf_exit(uint8_t failed)
{
    fflush(stdout);
    exit(failed ? EXIT_FAILURE : EXIT_SUCCESS);
}
