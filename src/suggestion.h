#ifndef WAYJP_SUGGESTION_H
#define WAYJP_SUGGESTION_H

#include "composer.h"
#include "dict.h"
#include "history.h"

#define SUGGESTIONS_MAX 5

/* Strings are owned by the dictionary, the history or the caller of suggest() */
struct suggestion {
	const char *reading;
	const char *surface;
	int cost;  /* unused for those in the history */
};

/*
 * Finds words whose readings start with the composition, with unique surfaces.
 * Those in the history come first, followed by words in the dictionary and
 * conversion, which is what the composition is converted into, or NULL.
 * Returns the number of suggestions.
 */
int suggest(const struct dict *dict, const struct history *history,
	const struct composer *composer, const struct suggestion *conversion,
	struct suggestion suggestions[SUGGESTIONS_MAX]);

#endif
