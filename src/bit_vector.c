#include <stdlib.h>
#include "bit_vector.h"

void
bit_vector_init(struct bit_vector *v, uint64_t *words, uint32_t num_bits)
{
	uint32_t *ranks = malloc((num_bits / BIT_VECTOR_BLOCK_BITS + 1) * sizeof(*ranks));
	uint32_t rank = 0;
	for (uint32_t i = 0; i <= num_bits / 64; i++) {
		if (i % BIT_VECTOR_BLOCK_WORDS == 0) {
			ranks[i / BIT_VECTOR_BLOCK_WORDS] = rank;
		}
		rank += __builtin_popcountll(words[i]);
	}
	*v = (struct bit_vector){.num_bits = num_bits, .words = words, .ranks = ranks};
}

uint32_t
bit_vector_select(const struct bit_vector *v, bool value, uint32_t n)
{
	/* Find the last block with less than n such bits before it */
	uint32_t lo = 0, hi = v->num_bits / BIT_VECTOR_BLOCK_BITS + 1;
	while (hi - lo > 1) {
		uint32_t mid = lo + (hi - lo) / 2;
		uint32_t rank = value ? v->ranks[mid] : mid * BIT_VECTOR_BLOCK_BITS - v->ranks[mid];
		if (rank < n) {
			lo = mid;
		} else {
			hi = mid;
		}
	}
	n -= value ? v->ranks[lo] : lo * BIT_VECTOR_BLOCK_BITS - v->ranks[lo];

	for (uint32_t i = lo * BIT_VECTOR_BLOCK_WORDS;; i++) {
		uint64_t word = value ? v->words[i] : ~v->words[i];
		uint32_t count = __builtin_popcountll(word);
		if (n <= count) {
			while (--n > 0) {
				word &= word - 1;  /* clears the lowest set bit */
			}
			return i * 64 + __builtin_ctzll(word);
		}
		n -= count;
	}
}

struct range
bit_vector_group(const struct bit_vector *v, uint32_t group)
{
	uint32_t begin = group > 0 ? bit_vector_select(v, false, group) + 1 : 0;
	uint32_t end = begin;
	while (bit_vector_get(v, end)) {
		end++;
	}
	/* Each of the previous groups is terminated by an unset bit */
	return (struct range){begin - group, end - group};
}
