#ifndef WAYJP_DICT_BUILDER_H
#define WAYJP_DICT_BUILDER_H

#include "dict.h"

/* Strings are not empty and shorter than DICT_STRING_SIZE */
struct dict_word {
	const char *reading;
	const char *surface;
	uint16_t lid, rid;
	int16_t cost;
};

/* Builds a table of words. Those with the same reading and cost are kept in order. */
void dict_table_build(struct dict_table *table, const struct dict_word *words, uint32_t num_words);

#endif
