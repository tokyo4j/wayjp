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

/* A word in the dictionary that the composition may become, or the conversion */
struct candidate {
	const struct dict_table *table;  /* NULL for the conversion */
	uint32_t reading, surface;  /* nodes in the table */
	int cost;
};

/* Words found for the composition, and what they are searched with */
struct search {
	const struct dict *dict;
	const struct composer *composer;
	uint16_t prev_rid;
	size_t typed_len;  /* of the composition without the pending romaji, in bytes */
	struct candidate *candidates;
	int num, cap;
};

static int
compare_costs(const void *a, const void *b)
{
	const struct candidate *x = a, *y = b;
	return x->cost - y->cost;
}

/* Adds a suggestion unless it is a duplicate or there is no room. */
static void
add_suggestion(struct suggestion *suggestions, int *num, const char *reading, const char *surface)
{
	if (*num == SUGGESTIONS_MAX) {
		return;
	}
	for (int i = 0; i < *num; i++) {
		if (!strcmp(suggestions[i].surface, surface)) {
			return;
		}
	}
	struct suggestion *suggestion = &suggestions[(*num)++];
	suggestion->reading[0] = '\0';
	suggestion->surface[0] = '\0';
	str_append(suggestion->reading, sizeof(suggestion->reading), reading);
	str_append(suggestion->surface, sizeof(suggestion->surface), surface);
}

static void
add_candidate(struct search *search, struct candidate candidate)
{
	if (search->num == search->cap) {
		search->cap = search->cap ? search->cap * 2 : 256;
		search->candidates = realloc(search->candidates,
			search->cap * sizeof(*search->candidates));
	}
	search->candidates[search->num++] = candidate;
}

/* Adds the words with the reading of a node if the composition may become it. */
static void
add_words(struct search *search, const struct dict_table *table, uint32_t reading_node)
{
	struct range tokens = bit_vector_group(&table->token_groups, reading_node);
	if (tokens.begin == tokens.end) {
		return;
	}
	char reading[DICT_STRING_SIZE];
	trie_string(&table->readings, reading_node, reading, sizeof(reading));
	if (!composer_may_become(search->composer, reading)) {
		return;
	}
	/* Like mozc, favor words that save more typing */
	int bonus = COST_FACTOR * log(1 + utf8_len(reading + search->typed_len));
	for (uint32_t i = tokens.begin; i < tokens.end; i++) {
		struct dict_entry entry = dict_entry(table, i);
		add_candidate(search, (struct candidate){
			.table = table,
			.reading = reading_node,
			.surface = entry.surface,
			.cost = entry.cost - bonus
				+ dict_connection_cost(search->dict, search->prev_rid, entry.lid)
				+ dict_connection_cost(search->dict, entry.rid, BOS_EOS_ID),
		});
	}
}

/* Same, but for all readings starting with that of the node */
static void
add_words_by_prefix(struct search *search, const struct dict_table *table, uint32_t reading_node)
{
	add_words(search, table, reading_node);
	struct range children = trie_children(&table->readings, reading_node);
	for (uint32_t child = children.begin; child < children.end; child++) {
		add_words_by_prefix(search, table, child);
	}
}

int
suggest(const struct dict *dict, const struct history *history,
		const struct composer *composer, uint16_t prev_rid,
		const struct suggestion *conversion,
		struct suggestion suggestions[SUGGESTIONS_MAX])
{
	char typed[sizeof(composer->chunks)];
	int pending_begin = composer_pending_begin(composer);
	composer_kana(composer, 0, pending_begin, typed, sizeof(typed));
	/* Not suggested, as it can be committed as is */
	char displayed[sizeof(composer->chunks)];
	composer_text(composer, 0, composer->len, displayed, sizeof(displayed));

	int num = 0;
	for (int i = history->num_entries - 1; i >= 0 && num < SUGGESTIONS_MAX; i--) {
		const struct history_entry *entry = &history->entries[i];
		if (composer_may_become(composer, entry->reading)
				&& strcmp(entry->surface, displayed)) {
			add_suggestion(suggestions, &num, entry->reading, entry->surface);
		}
	}

	struct search search = {
		.dict = dict,
		.composer = composer,
		.prev_rid = prev_rid,
		.typed_len = strlen(typed),
	};
	if (conversion) {
		add_candidate(&search, (struct candidate){.cost = conversion->cost});
	}
	if (pending_begin + (pending_begin < composer->len) >= DICT_MIN_LEN) {
		for (int t = 0; t < DICT_NUM_WORD_TABLES; t++) {
			const struct dict_table *table = &dict->tables[t];
			uint32_t node = trie_find(&table->readings, typed, search.typed_len);
			if (node != TRIE_ROOT) {
				add_words_by_prefix(&search, table, node);
			}
		}
	}
	if (search.num > 0) {
		qsort(search.candidates, search.num, sizeof(*search.candidates), compare_costs);
	}
	for (int i = 0; i < search.num && num < SUGGESTIONS_MAX; i++) {
		const struct candidate *cand = &search.candidates[i];
		if (!cand->table) {
			add_suggestion(suggestions, &num, conversion->reading, conversion->surface);
			continue;
		}
		char reading[DICT_STRING_SIZE], surface[DICT_STRING_SIZE];
		trie_string(&cand->table->readings, cand->reading, reading, sizeof(reading));
		dict_surface(cand->table, cand->surface, surface);
		if (strcmp(surface, displayed)) {
			add_suggestion(suggestions, &num, reading, surface);
		}
	}
	free(search.candidates);
	return num;
}
