#ifndef WAYJP_TRIE_H
#define WAYJP_TRIE_H

#include <stddef.h>
#include "bit_vector.h"

/* Also stands for no node, as it is only for the empty string */
#define TRIE_ROOT 0

/*
 * Set of strings sharing their prefixes, stored as LOUDS (level-order unary
 * degree sequence) like mozc: nodes are numbered in breadth-first order, so
 * that the tree is represented only by the number of children of each node.
 * Strings are in UTF-8, but nodes are for bytes of a more compact encoding.
 */
struct trie {
	struct bit_vector children;  /* groups of nodes except the root, by parent */
	const uint8_t *labels;       /* the last byte of each node */
};

/* Builds a trie of non-empty strings, and stores the node of each in nodes. */
void trie_build(struct trie *trie, const char *const *strings, uint32_t num_strings,
	uint32_t *nodes);

static inline uint32_t
trie_num_nodes(const struct trie *trie)
{
	/* A bit for each node except the root, and a terminator for each node */
	return (trie->children.num_bits + 1) / 2;
}

/* Returns the node of str[0..len), or TRIE_ROOT if no string starts with it. */
uint32_t trie_find(const struct trie *trie, const char *str, size_t len);

struct range trie_children(const struct trie *trie, uint32_t node);

/* Restores the string of a node. */
void trie_string(const struct trie *trie, uint32_t node, char *dst, size_t size);

#endif
