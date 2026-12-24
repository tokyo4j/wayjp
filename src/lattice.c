#include <assert.h>
#include <limits.h>
#include <stdlib.h>
#include "kana.h"
#include "lattice.h"

/* Word cost of a single character not found in the dictionary */
#define UNKNOWN_COST 12000

void
lattice_init(struct lattice *lattice, const struct dict *dict, int begin, int end,
		uint16_t prev_rid)
{
	assert(end <= READING_MAX);
	*lattice = (struct lattice){
		.dict = dict,
		.begin = begin,
		.end = end,
		.prev_rid = prev_rid,
	};
	for (int i = begin; i <= end; i++) {
		lattice->end_heads[i] = -1;
	}
}

bool
lattice_is_reachable(const struct lattice *lattice, int pos)
{
	return pos == lattice->begin || lattice->end_heads[pos] >= 0;
}

void
lattice_add(struct lattice *lattice, struct node node)
{
	if (lattice->num_nodes == lattice->cap) {
		lattice->cap = lattice->cap ? lattice->cap * 2 : 256;
		lattice->nodes = realloc(lattice->nodes, lattice->cap * sizeof(*lattice->nodes));
	}
	lattice->nodes[lattice->num_nodes++] = node;
}

void
lattice_add_word(struct lattice *lattice, const struct dict_table *table, uint32_t token,
		int begin, int end)
{
	struct dict_entry entry = dict_entry(table, token);
	lattice_add(lattice, (struct node){
		.type = NODE_WORD,
		.begin = begin,
		.end = end,
		.lid = entry.lid,
		.rid = entry.rid,
		.cost = entry.cost,
		.table = table,
		.token = token,
	});
}

static bool
is_ascii(uint32_t cp)
{
	return cp < 0x80;
}

static bool
is_fullwidth_digit(uint32_t cp)
{
	return cp >= 0xff10 && cp <= 0xff19;
}

/* Returns the number of leading characters of s that satisfy pred, up to max. */
static int
span(const char *s, int max, bool (*pred)(uint32_t))
{
	int n = 0;
	while (n < max && pred(utf8_next(&s))) {
		n++;
	}
	return n;
}

void
lattice_add_unread(struct lattice *lattice, const char *text, int begin)
{
	const struct dict_header *header = &lattice->dict->header;
	int num_digits = span(text, lattice->end - begin, is_fullwidth_digit);
	int num_latin = span(text, lattice->end - begin, is_ascii);
	int run = num_digits + num_latin > 0 ? num_digits + num_latin : 1;
	uint16_t id = num_digits > 0 ? header->arabic_number_id : header->unknown_id;
	lattice_add(lattice, (struct node){
		.type = num_digits > 0 ? NODE_DIGITS : NODE_UNKNOWN,
		.begin = begin,
		.end = begin + run,
		.lid = id,
		.rid = id,
		.cost = num_digits > 0 ? NUMBER_COST : UNKNOWN_COST,
	});
}

/*
 * Finds the best path ending at pos and followed by a word with the left POS id
 * lid. Returns its last node, or -1 if pos is the beginning, and stores its cost
 * including the connection in total.
 */
static int
find_best_prev(const struct lattice *lattice, int pos, uint16_t lid, int *total)
{
	const struct node *nodes = lattice->nodes;
	int best = -1;
	*total = pos == lattice->begin
		? dict_connection_cost(lattice->dict, lattice->prev_rid, lid) : INT_MAX;
	/* From the last added node, so <= prefers the first added one on ties */
	for (int i = lattice->end_heads[pos]; i >= 0; i = nodes[i].next_same_end) {
		int cost = nodes[i].total + dict_connection_cost(lattice->dict, nodes[i].rid, lid);
		if (cost <= *total) {
			*total = cost;
			best = i;
		}
	}
	return best;
}

void
lattice_connect(struct lattice *lattice, int first)
{
	for (int i = first; i < lattice->num_nodes; i++) {
		struct node *node = &lattice->nodes[i];
		node->prev = find_best_prev(lattice, node->begin, node->lid, &node->total);
		node->total += node->cost;
		node->next_same_end = lattice->end_heads[node->end];
		lattice->end_heads[node->end] = i;
	}
}

int
lattice_best_path(const struct lattice *lattice, struct node path[READING_MAX])
{
	const struct node *nodes = lattice->nodes;
	int total;
	int best = find_best_prev(lattice, lattice->end, BOS_EOS_ID, &total);
	assert(best >= 0);

	int len = 0;
	for (int j = best; j >= 0; j = nodes[j].prev) {
		len++;
	}
	int i = len;
	for (int j = best; j >= 0; j = nodes[j].prev) {
		path[--i] = nodes[j];
	}
	return len;
}
