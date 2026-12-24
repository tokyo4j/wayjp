#ifndef WAYJP_KANA_H
#define WAYJP_KANA_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

bool utf8_is_valid(const char *s);

/*
 * Decodes one UTF-8 character and advances *s past it. The result is
 * unspecified for invalid bytes, but it never goes beyond the terminator.
 */
uint32_t utf8_next(const char **s);

/* Encodes cp into out (at least 4 bytes) and returns the number of bytes. */
int utf8_encode(uint32_t cp, char *out);

/* Returns the number of characters. */
int utf8_len(const char *s);

/*
 * Stores the byte offsets of the characters of s and of its end. Returns the
 * number of characters, or -1 if there are more than max.
 */
int utf8_offsets(const char *s, int *offsets, int max);

/* Appends src to the NUL-terminated string in dst. */
void str_append(char *dst, size_t size, const char *src);

/*
 * Conversions between character types. They convert what they can and
 * copy other characters as-is.
 */
void to_hiragana(char *dst, size_t size, const char *src);
void to_katakana(char *dst, size_t size, const char *src);
void to_halfwidth(char *dst, size_t size, const char *src);
void to_fullwidth(char *dst, size_t size, const char *src);

#endif
