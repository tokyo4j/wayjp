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

/* A word in the dictionary that the composition may become, or the conversion */
struct candidate {
	const struct dict_table *table;  /* NULL for the conversion */
	uint32_t reading, surface;  /* nodes in the table */
	int cost;
};

struct candidate_list {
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
add_candidate(struct candidate_list *list, struct candidate candidate)
{
	if (list->num == list->cap) {
		list->cap = list->cap ? list->cap * 2 : 256;
		list->candidates = realloc(list->candidates, list->cap * sizeof(*list->candidates));
	}
	list->candidates[list->num++] = candidate;
}

/* Adds the words with the reading of a node if the composition may become it. */
static void
add_words(struct candidate_list *list, const struct dict *dict, const struct dict_table *table,
		const struct composer *composer, const char *typed, uint16_t prev_rid,
		uint32_t reading_node)
{
	struct range tokens = bit_vector_group(&table->token_groups, reading_node);
	if (tokens.begin == tokens.end) {
		return;
	}
	char reading[DICT_STRING_SIZE];
	trie_string(&table->readings, reading_node, reading, sizeof(reading));
	if (!composer_may_become(composer, reading)) {
		return;
	}
	/* Like mozc, favor words that save more typing */
	int bonus = COST_FACTOR * log(1 + utf8_len(reading + strlen(typed)));
	for (uint32_t i = tokens.begin; i < tokens.end; i++) {
		struct dict_entry entry = dict_entry(table, i);
		add_candidate(list, (struct candidate){
			.table = table,
			.reading = reading_node,
			.surface = entry.surface,
			.cost = entry.cost - bonus
				+ dict_connection_cost(dict, prev_rid, entry.lid)
				+ dict_connection_cost(dict, entry.rid, BOS_EOS_ID),
		});
	}
}

/* Same, but for all readings starting with that of the node */
static void
add_words_by_prefix(struct candidate_list *list, const struct dict *dict,
		const struct dict_table *table, const struct composer *composer,
		const char *typed, uint16_t prev_rid,
		uint32_t reading_node)
{
	add_words(list, dict, table, composer, typed, prev_rid, reading_node);
	struct range children = trie_children(&table->readings, reading_node);
	for (uint32_t child = children.begin; child < children.end; child++) {
		add_words_by_prefix(list, dict, table, composer, typed, prev_rid, child);
	}
}

int
suggest(const struct dict *dict, const struct history *history,
		const struct composer *composer, uint16_t prev_rid,
		const struct suggestion *conversion,
		struct suggestion suggestions[SUGGESTIONS_MAX])
{
	char typed[sizeof(composer->chunks)];
	composer_kana(composer, 0, composer->len, typed, sizeof(typed));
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

	struct candidate_list list = {0};
	if (conversion) {
		add_candidate(&list, (struct candidate){.cost = conversion->cost});
	}
	if (composer->len + (composer->pending[0] != '\0') >= DICT_MIN_LEN) {
		for (int t = 0; t < DICT_NUM_WORD_TABLES; t++) {
			const struct dict_table *table = &dict->tables[t];
			uint32_t node = trie_find(&table->readings, typed, strlen(typed));
			if (node != TRIE_ROOT) {
				add_words_by_prefix(&list, dict, table, composer, typed, prev_rid, node);
			}
		}
	}
	if (list.num > 0) {
		qsort(list.candidates, list.num, sizeof(*list.candidates), compare_costs);
	}
	for (int i = 0; i < list.num && num < SUGGESTIONS_MAX; i++) {
		const struct candidate *cand = &list.candidates[i];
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
	free(list.candidates);
	return num;
}
