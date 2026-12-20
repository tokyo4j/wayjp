#ifndef WAYJP_KANA_H
#define WAYJP_KANA_H

#include <stddef.h>
#include <stdint.h>

/* Decodes one UTF-8 character and advances *s past it. */
uint32_t utf8_next(const char **s);

/* Encodes cp into out (at least 4 bytes) and returns the number of bytes. */
int utf8_encode(uint32_t cp, char *out);

/* Appends src to the NUL-terminated string in dst. */
void str_append(char *dst, size_t size, const char *src);

/*
 * Conversions between character types. They convert what they can and
 * copy other characters as-is.
 */
void to_katakana(char *dst, size_t size, const char *src);
void to_halfwidth(char *dst, size_t size, const char *src);
void to_fullwidth(char *dst, size_t size, const char *src);

#endif
