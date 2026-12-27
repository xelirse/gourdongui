#ifndef LOGGER_H
#define LOGGER_H

#include <stdarg.h>
#include <stdio.h>

#ifdef __cplusplus
extern "C" {
#endif

#if defined(__GNUC__) || defined(__clang__)
#  define LOGGER_PRINTF_FMT(fmt_idx, first_arg) \
          __attribute__((format(printf, fmt_idx, first_arg)))
#else
#  define LOGGER_PRINTF_FMT(fmt_idx, first_arg)
#endif

/* Funcion helper. No usar directamente; usar las macros LOG_*. */
void logger_emit(const char *prefix, const char *fmt, ...)
    LOGGER_PRINTF_FMT(2, 3);

/* Macros variadicas puras: aceptan desde 1 argumento (solo el format)
 * hasta N. Sin ##__VA_ARGS__, sin extension GNU, sin -Wpedantic. */
#define LOG_INFO(...)  logger_emit("[INFO]  ", __VA_ARGS__)
#define LOG_WARN(...)  logger_emit("[WARN]  ", __VA_ARGS__)
#define LOG_ERROR(...) logger_emit("[ERROR] ", __VA_ARGS__)

#ifdef __cplusplus
}
#endif

#endif /* LOGGER_H */
