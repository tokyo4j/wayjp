/*
 * Analysis of converted text: finds the lowest-cost path over a lattice of
 * words written as the text, which is the reverse of what converter.c does.
 */
#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include "kana.h"
#include "reverse.h"

/* Words of a table whose surfaces are parts of the text */
struct matches {
	/* Surfaces by the beginning and end of the part, or TRIE_ROOT if none */
	uint32_t surfaces[READING_MAX][READING_MAX + 1];
	uint32_t *tokens;
	int num_tokens, cap;
};

/*
 * Tokens are only indexed by reading, so all of them are scanned, which only
 * takes a few milliseconds.
 */
static void
find_words(struct matches *matches, const struct dict_table *table,
		const char *text, const int *offsets, int len)
{
	*matches = (struct matches){0};
	uint64_t *found = calloc(trie_num_nodes(&table->surfaces) / 64 + 1, sizeof(*found));
	for (int b = 0; b < len; b++) {
		for (int e = b + 1; e <= len; e++) {
			uint32_t surface = trie_find(&table->surfaces,
				text + offsets[b], offsets[e] - offsets[b]);
			if (surface == TRIE_ROOT) {
				break;
			}
			matches->surfaces[b][e] = surface;
			found[surface / 64] |= UINT64_C(1) << (surface % 64);
		}
	}

	uint32_t num_tokens = bit_vector_rank(&table->token_groups, table->token_groups.num_bits);
	for (uint32_t i = 0; i < num_tokens; i++) {
		uint32_t surface = table->tokens[i].surface;
		if (!(found[surface / 64] >> (surface % 64) & 1)) {
			continue;
		}
		if (matches->num_tokens == matches->cap) {
			matches->cap = matches->cap ? matches->cap * 2 : 256;
			matches->tokens = realloc(matches->tokens,
				matches->cap * sizeof(*matches->tokens));
		}
		matches->tokens[matches->num_tokens++] = i;
	}
	free(found);
}

/* Finds the words that make up the text. Returns the number of them. */
static int
analyze(const struct dict *dict, const char *text, const int *offsets, int len,
		struct node path[READING_MAX])
{
	struct matches matches[DICT_NUM_WORD_TABLES];
	for (int t = 0; t < DICT_NUM_WORD_TABLES; t++) {
		find_words(&matches[t], &dict->tables[t], text, offsets, len);
	}

	struct lattice lattice;
	lattice_init(&lattice, dict, 0, len, BOS_EOS_ID);
	for (int b = 0; b < len; b++) {
		if (!lattice_is_reachable(&lattice, b)) {
			continue;
		}
		int first = lattice.num_nodes;
		for (int t = 0; t < DICT_NUM_WORD_TABLES; t++) {
			const struct dict_table *table = &dict->tables[t];
			for (int e = b + 1; e <= len && matches[t].surfaces[b][e] != TRIE_ROOT; e++) {
				for (int i = 0; i < matches[t].num_tokens; i++) {
					uint32_t token = matches[t].tokens[i];
					if (table->tokens[token].surface == matches[t].surfaces[b][e]) {
						lattice_add_word(&lattice, table, token, b, e);
					}
				}
			}
		}
		lattice_add_unread(&lattice, text + offsets[b], b);
		lattice_connect(&lattice, first);
	}
	int path_len = lattice_best_path(&lattice, path);

	free(lattice.nodes);
	for (int t = 0; t < DICT_NUM_WORD_TABLES; t++) {
		free(matches[t].tokens);
	}
	return path_len;
}

bool
reverse_convert(const struct dict *dict, const char *text,
		char reading[READING_MAX * DICT_STRING_SIZE])
{
	int offsets[READING_MAX + 1];
	int len = utf8_offsets(text, offsets, READING_MAX);
	if (len <= 0) {
		return false;
	}
	struct node path[READING_MAX];
	int path_len = analyze(dict, text, offsets, len, path);

	reading[0] = '\0';
	for (int i = 0; i < path_len; i++) {
		const struct node *node = &path[i];
		char node_reading[DICT_STRING_SIZE];
		if (node->type == NODE_WORD) {
			dict_reading(node->table, node->token, node_reading);
		} else {
			char surface[READING_MAX * 4 + 1] = "";
			memcpy(surface, text + offsets[node->begin],
				offsets[node->end] - offsets[node->begin]);
			to_hiragana(node_reading, sizeof(node_reading), surface);
		}
		str_append(reading, READING_MAX * DICT_STRING_SIZE, node_reading);
	}
	return utf8_offsets(reading, offsets, READING_MAX) >= 0;
}

uint16_t
reverse_last_rid(const struct dict *dict, const char *text)
{
	int offsets[READING_MAX + 1];
	int len = utf8_offsets(text, offsets, READING_MAX);
	assert(len >= 0);
	if (len == 0) {
		return BOS_EOS_ID;
	}
	struct node path[READING_MAX];
	int path_len = analyze(dict, text, offsets, len, path);
	return path[path_len - 1].rid;
}
