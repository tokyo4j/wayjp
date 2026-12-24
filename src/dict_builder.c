#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include "dict_builder.h"

/* A word being turned into a token */
struct item {
	uint32_t reading, surface;  /* nodes */
	struct dict_pos pos;
	int16_t cost;
	uint32_t index;  /* in the order of input */
};

static int
compare_items(const void *a, const void *b)
{
	const struct item *x = a, *y = b;
	if (x->reading != y->reading) {
		return x->reading < y->reading ? -1 : 1;
	}
	if (x->cost != y->cost) {
		return x->cost - y->cost;
	}
	return x->index < y->index ? -1 : 1;
}

static int
compare_pos(const void *a, const void *b)
{
	const struct dict_pos *x = a, *y = b;
	return x->lid != y->lid ? x->lid - y->lid : x->rid - y->rid;
}

/* Sorts pos and removes duplicates. Returns the number of the rest. */
static uint32_t
unique_pos(struct dict_pos *pos, uint32_t num)
{
	qsort(pos, num, sizeof(*pos), compare_pos);
	uint32_t num_unique = 0;
	for (uint32_t i = 0; i < num; i++) {
		if (i == 0 || compare_pos(&pos[i - 1], &pos[i])) {
			pos[num_unique++] = pos[i];
		}
	}
	return num_unique;
}

void
dict_table_build(struct dict_table *table, const struct dict_word *words, uint32_t num_words)
{
	/* One more is allocated for each array, as there may be no words */
	const char **readings = calloc(num_words + 1, sizeof(*readings));
	const char **surfaces = calloc(num_words + 1, sizeof(*surfaces));
	for (uint32_t i = 0; i < num_words; i++) {
		assert(strlen(words[i].reading) < DICT_STRING_SIZE);
		assert(strlen(words[i].surface) < DICT_STRING_SIZE);
		readings[i] = words[i].reading;
		surfaces[i] = words[i].surface;
	}
	uint32_t *reading_nodes = calloc(num_words + 1, sizeof(*reading_nodes));
	uint32_t *surface_nodes = calloc(num_words + 1, sizeof(*surface_nodes));
	trie_build(&table->readings, readings, num_words, reading_nodes);
	trie_build(&table->surfaces, surfaces, num_words, surface_nodes);
	assert(trie_num_nodes(&table->surfaces) <= 1 << 24);

	struct item *items = calloc(num_words + 1, sizeof(*items));
	struct dict_pos *pos = calloc(num_words + 1, sizeof(*pos));
	for (uint32_t i = 0; i < num_words; i++) {
		pos[i] = (struct dict_pos){words[i].lid, words[i].rid};
		items[i] = (struct item){
			.reading = reading_nodes[i],
			.surface = surface_nodes[i],
			.pos = pos[i],
			.cost = words[i].cost,
			.index = i,
		};
	}
	qsort(items, num_words, sizeof(*items), compare_items);
	uint32_t num_pos = unique_pos(pos, num_words);
	assert(num_pos <= UINT16_MAX + 1);

	uint32_t num_nodes = trie_num_nodes(&table->readings);
	uint32_t num_bits = num_words + num_nodes;
	uint64_t *groups = calloc(num_bits / 64 + 1, sizeof(*groups));
	struct dict_token *tokens = calloc(num_words + 1, sizeof(*tokens));
	for (uint32_t i = 0; i < num_words; i++) {
		const struct dict_pos *p = bsearch(&items[i].pos, pos, num_pos, sizeof(*pos), compare_pos);
		tokens[i] = (struct dict_token){
			.cost = items[i].cost,
			.pos = p - pos,
			.surface = items[i].surface,
		};
		/* After the terminators of the previous nodes */
		uint32_t bit = i + items[i].reading;
		groups[bit / 64] |= UINT64_C(1) << (bit % 64);
	}
	bit_vector_init(&table->token_groups, groups, num_bits);
	table->tokens = tokens;
	table->num_pos = num_pos;
	table->pos = pos;

	free(items);
	free(reading_nodes);
	free(surface_nodes);
	free(readings);
	free(surfaces);
}
