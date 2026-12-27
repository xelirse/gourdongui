#include "logger.h"

#include <stdarg.h>
#include <stdio.h>

void logger_emit(const char *prefix, const char *fmt, ...)
{
    va_list ap;

    fputs(prefix, stderr);

    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);

    fputc('\n', stderr);
}
