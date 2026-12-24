#ifndef WAYJP_SUGGESTION_H
#define WAYJP_SUGGESTION_H

#include "composer.h"
#include "dict.h"
#include "history.h"

#define SUGGESTIONS_MAX 5

struct suggestion {
	char reading[TEXT_MAX];
	char surface[TEXT_MAX];
	int cost;  /* unused for those in the history */
};

/*
 * Finds words whose readings start with the composition, with unique surfaces.
 * Those in the history come first, followed by words in the dictionary and
 * conversion, which is what the composition is converted into, or NULL.
 * prev_rid is the right POS id of the word before the composition. Returns the
 * number of suggestions.
 */
int suggest(const struct dict *dict, const struct history *history,
	const struct composer *composer, uint16_t prev_rid,
	const struct suggestion *conversion,
	struct suggestion suggestions[SUGGESTIONS_MAX]);

#endif
