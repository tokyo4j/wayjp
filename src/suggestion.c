#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "kana.h"
#include "suggestion.h"

/*
 * Shorter compositions match too many words in the dictionary. In characters,
 * where the pending romaji counts as one.
 */
#define DICT_MIN_LEN 3
/* Costs are -500 * log(probability) */
#define COST_FACTOR 500

static int
utf8_len(const char *s)
{
	int len = 0;
	while (*s) {
		utf8_next(&s);
		len++;
	}
	return len;
}

static int
compare_costs(const void *a, const void *b)
{
	const struct suggestion *x = a, *y = b;
	return x->cost - y->cost;
}

/* Adds a suggestion unless it is a duplicate or there is no room. */
static void
add_suggestion(struct suggestion *suggestions, int *num, struct suggestion suggestion)
{
	if (*num == SUGGESTIONS_MAX) {
		return;
	}
	for (int i = 0; i < *num; i++) {
		if (!strcmp(suggestions[i].surface, suggestion.surface)) {
			return;
		}
	}
	suggestions[(*num)++] = suggestion;
}

static void
append_word(struct suggestion **words, int *num, int *cap, struct suggestion word)
{
	if (*num == *cap) {
		*cap = *cap ? *cap * 2 : 256;
		*words = realloc(*words, *cap * sizeof(**words));
	}
	(*words)[(*num)++] = word;
}

/* Collects the words in the table that the composition may become, except for what is typed. */
static void
collect_words(struct suggestion **words, int *num, int *cap, const struct dict *dict,
		const struct dict_table *table, const struct composer *composer, const char *typed)
{
	size_t typed_size = strlen(typed);
	const struct dict_reading *end = table->readings + table->num_readings;
	for (const struct dict_reading *r = dict_lower_bound(table, typed, typed_size);
			r < end && !strncmp(table->strings + r->key, typed, typed_size); r++) {
		const char *reading = table->strings + r->key;
		if (!composer_may_become(composer, reading)) {
			continue;
		}
		/* Like mozc, favor words that save more typing */
		int bonus = COST_FACTOR * log(1 + utf8_len(reading + typed_size));
		for (uint32_t i = 0; i < r->count; i++) {
			const struct dict_entry *entry = &table->entries[r->first + i];
			const char *surface = table->strings + entry->surface;
			if (!strcmp(surface, typed)) {
				continue;
			}
			append_word(words, num, cap, (struct suggestion){
				.reading = reading,
				.surface = surface,
				.cost = entry->cost - bonus
					+ dict_connection_cost(dict, BOS_EOS_ID, entry->lid)
					+ dict_connection_cost(dict, entry->rid, BOS_EOS_ID),
			});
		}
	}
}

int
suggest(const struct dict *dict, const struct history *history,
		const struct composer *composer, const struct suggestion *conversion,
		struct suggestion suggestions[SUGGESTIONS_MAX])
{
	char typed[sizeof(composer->chunks)];
	composer_kana(composer, 0, composer->len, typed, sizeof(typed));

	int num = 0;
	for (int i = history->num_entries - 1; i >= 0 && num < SUGGESTIONS_MAX; i--) {
		const struct history_entry *entry = &history->entries[i];
		if (composer_may_become(composer, entry->reading) && strcmp(entry->surface, typed)) {
			add_suggestion(suggestions, &num, (struct suggestion){
				.reading = entry->reading,
				.surface = entry->surface,
			});
		}
	}

	struct suggestion *words = NULL;
	int num_words = 0, cap = 0;
	if (conversion) {
		append_word(&words, &num_words, &cap, *conversion);
	}
	if (composer->len + (composer->pending[0] != '\0') >= DICT_MIN_LEN) {
		for (int t = 0; t < DICT_NUM_WORD_TABLES; t++) {
			collect_words(&words, &num_words, &cap, dict, &dict->tables[t], composer, typed);
		}
	}
	if (num_words > 0) {
		qsort(words, num_words, sizeof(*words), compare_costs);
	}
	for (int i = 0; i < num_words && num < SUGGESTIONS_MAX; i++) {
		add_suggestion(suggestions, &num, words[i]);
	}
	free(words);
	return num;
}
