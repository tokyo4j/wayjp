#ifndef WAYJP_REVERSE_H
#define WAYJP_REVERSE_H

#include <stdbool.h>
#include "dict.h"
#include "lattice.h"

/*
 * Finds how a converted text is read. Returns false if the text is empty, or
 * if the text or the reading is longer than READING_MAX characters. Text
 * without a known reading is left as is, except that fullwidth katakana is
 * turned into hiragana.
 */
bool reverse_convert(const struct dict *dict, const char *text,
	char reading[READING_MAX * DICT_STRING_SIZE]);

/*
 * Returns the right POS id of the last word of a converted text of up to
 * READING_MAX characters, or BOS_EOS_ID if it is empty.
 */
uint16_t reverse_last_rid(const struct dict *dict, const char *text);

#endif
