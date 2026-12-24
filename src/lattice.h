#ifndef WAYJP_LATTICE_H
#define WAYJP_LATTICE_H

#include <stdbool.h>
#include "dict.h"

/* The longest text covered by a lattice, in characters */
#define READING_MAX 64

/* Word cost of a number, which competes with words like "三重苦" */
#define NUMBER_COST 5000

enum node_type {
	NODE_WORD,
	NODE_NUMBER,   /* number read in kana, whose surface is generated */
	NODE_DIGITS,   /* these are left as they are */
	NODE_UNKNOWN,
};

struct node {
	enum node_type type;
	int begin, end;  /* character offsets */
	uint16_t lid, rid;
	int cost;
	/* Only for NODE_WORD */
	const struct dict_table *table;
	uint32_t token;
	/* Viterbi state */
	int total;          /* cost of the best path from the beginning to this node */
	int prev;           /* best previous node, or -1 if at the beginning */
	int next_same_end;  /* node added before this one with the same end, or -1 */
};

/*
 * Words that may make up a text, either a reading to convert or a converted
 * text, with the lowest-cost path to each found by the Viterbi algorithm.
 * Nodes are added from the beginning of the text, and those beginning at the
 * same position are then connected to the previous ones.
 */
struct lattice {
	const struct dict *dict;
	int begin, end;
	uint16_t prev_rid;  /* right POS id of the word before the beginning */
	struct node *nodes;  /* to be freed by the caller */
	int num_nodes, cap;
	int end_heads[READING_MAX + 1];  /* last added node by end, or -1 */
};

void lattice_init(struct lattice *lattice, const struct dict *dict, int begin, int end,
	uint16_t prev_rid);

/* Whether nodes can begin at pos, which is not inside a run of digits or Latin characters */
bool lattice_is_reachable(const struct lattice *lattice, int pos);

void lattice_add(struct lattice *lattice, struct node node);
void lattice_add_word(struct lattice *lattice, const struct dict_table *table, uint32_t token,
	int begin, int end);
/*
 * Adds a run of digits or Latin characters, or an unknown character, at the
 * beginning of text, so that the end of the lattice is always reachable.
 */
void lattice_add_unread(struct lattice *lattice, const char *text, int begin);

/* Connects nodes[first..], which all begin at the same position. */
void lattice_connect(struct lattice *lattice, int first);

/* Stores the best path over the whole lattice. Returns the number of nodes. */
int lattice_best_path(const struct lattice *lattice, struct node path[READING_MAX]);

#endif
