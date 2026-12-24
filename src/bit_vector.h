#ifndef WAYJP_BIT_VECTOR_H
#define WAYJP_BIT_VECTOR_H

#include <stdbool.h>
#include <stdint.h>

#define BIT_VECTOR_BLOCK_WORDS 4
#define BIT_VECTOR_BLOCK_BITS (BIT_VECTOR_BLOCK_WORDS * 64)

/* Bits in which set or unset ones are counted and located quickly */
struct bit_vector {
	uint32_t num_bits;
	const uint64_t *words;  /* num_bits / 64 + 1 */
	const uint32_t *ranks;  /* set bits before each block; num_bits / BLOCK_BITS + 1 */
};

struct range {
	uint32_t begin, end;
};

/* Takes the ownership of words. */
void bit_vector_init(struct bit_vector *v, uint64_t *words, uint32_t num_bits);

/* Returns the position of the n-th (from 1) bit of the value, which must exist. */
uint32_t bit_vector_select(const struct bit_vector *v, bool value, uint32_t n);

/*
 * For bits representing the sizes of groups of consecutive items in unary,
 * e.g. 110010 for sizes 2, 0 and 1, returns the items in the group.
 */
struct range bit_vector_group(const struct bit_vector *v, uint32_t group);

static inline bool
bit_vector_get(const struct bit_vector *v, uint32_t pos)
{
	return v->words[pos / 64] >> (pos % 64) & 1;
}

/* Returns the number of set bits before pos. */
static inline uint32_t
bit_vector_rank(const struct bit_vector *v, uint32_t pos)
{
	uint32_t block = pos / BIT_VECTOR_BLOCK_BITS;
	uint32_t rank = v->ranks[block];
	for (uint32_t i = block * BIT_VECTOR_BLOCK_WORDS; i < pos / 64; i++) {
		rank += __builtin_popcountll(v->words[i]);
	}
	uint64_t mask = (UINT64_C(1) << (pos % 64)) - 1;
	return rank + __builtin_popcountll(v->words[pos / 64] & mask);
}

#endif
