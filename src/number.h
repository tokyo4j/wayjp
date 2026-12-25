#ifndef WAYJP_NUMBER_H
#define WAYJP_NUMBER_H

#include <stdbool.h>
#include <stddef.h>
#include "texts.h"

/* A number read in kana, e.g. "にじゅうさん" */
struct number {
	char kanji[128];   /* "二十三" */
	char arabic[32];   /* "23" */
	bool is_long;      /* written in two or more kanji, unlike e.g. "三" */
};

/* Parses the whole of reading[0..len). Returns false if it is not a number. */
bool number_parse(struct number *number, const char *reading, size_t len);

/*
 * Lists the forms of a number other than plain digits, e.g. "三" and "③" for
 * "3". There are none if it is too long.
 */
void number_forms(struct texts *forms, const char *arabic);

/* Adds a number in other radixes, e.g. "0xc" for "12". */
void number_radixes(struct texts *forms, const char *arabic);

#endif
