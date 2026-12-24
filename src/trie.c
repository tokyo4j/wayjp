#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include "kana.h"
#include "trie.h"

/*
 * Encoding of characters, based on mozc's. The first byte is one of:
 *
 *   KANJI..     upper byte of common kanji, followed by the lower byte
 *   HIRAGANA..  hiragana
 *   KATAKANA..  katakana
 *   LATIN       followed by a code point below 0x100
 *   OTHER       followed by a code point in 3 bytes
 */
#define KANJI_FIRST 0x4e00
#define KANJI_LAST 0x97ff
#define HIRAGANA_FIRST 0x3041
#define HIRAGANA_LAST 0x3096
#define KATAKANA_FIRST 0x30a1
#define KATAKANA_LAST 0x30fe

#define KANJI 0
#define HIRAGANA (KANJI + ((KANJI_LAST - KANJI_FIRST) >> 8) + 1)
#define KATAKANA (HIRAGANA + HIRAGANA_LAST - HIRAGANA_FIRST + 1)
#define LATIN (KATAKANA + KATAKANA_LAST - KATAKANA_FIRST + 1)
#define OTHER (LATIN + 1)
_Static_assert(OTHER == 0xff, "the first byte must cover all kinds of characters");

#define ENCODED_CHAR_MAX 4

struct encoded_string {
	const uint8_t *data;
	uint32_t len;
	uint32_t index;  /* in the order of input */
};

/* Strings starting with the first depth bytes of a node */
struct subtree {
	uint32_t begin, end;
	uint32_t depth;
};

/* Returns the number of bytes. */
static int
encode_char(uint32_t cp, uint8_t *dst)
{
	if (cp >= HIRAGANA_FIRST && cp <= HIRAGANA_LAST) {
		dst[0] = HIRAGANA + cp - HIRAGANA_FIRST;
		return 1;
	} else if (cp >= KATAKANA_FIRST && cp <= KATAKANA_LAST) {
		dst[0] = KATAKANA + cp - KATAKANA_FIRST;
		return 1;
	} else if (cp >= KANJI_FIRST && cp <= KANJI_LAST) {
		dst[0] = KANJI + ((cp - KANJI_FIRST) >> 8);
		dst[1] = cp & 0xff;
		return 2;
	} else if (cp < 0x100) {
		dst[0] = LATIN;
		dst[1] = cp;
		return 2;
	}
	dst[0] = OTHER;
	dst[1] = cp >> 16;
	dst[2] = cp >> 8 & 0xff;
	dst[3] = cp & 0xff;
	return 4;
}

/* Decodes one character and advances *s past it. */
static uint32_t
decode_char(const uint8_t **s)
{
	const uint8_t *p = *s;
	if (p[0] < HIRAGANA) {
		*s += 2;
		return KANJI_FIRST + ((p[0] - KANJI) << 8 | p[1]);
	} else if (p[0] < KATAKANA) {
		*s += 1;
		return HIRAGANA_FIRST + p[0] - HIRAGANA;
	} else if (p[0] < LATIN) {
		*s += 1;
		return KATAKANA_FIRST + p[0] - KATAKANA;
	} else if (p[0] == LATIN) {
		*s += 2;
		return p[1];
	}
	*s += 4;
	return p[1] << 16 | p[2] << 8 | p[3];
}

static int
compare_encoded(const void *a, const void *b)
{
	const struct encoded_string *x = a, *y = b;
	int ret = memcmp(x->data, y->data, x->len < y->len ? x->len : y->len);
	return ret ? ret : (int)x->len - (int)y->len;
}

void
trie_build(struct trie *trie, const char *const *strings, uint32_t num_strings, uint32_t *nodes)
{
	size_t max_size = 0;
	for (uint32_t i = 0; i < num_strings; i++) {
		max_size += strlen(strings[i]) * ENCODED_CHAR_MAX;
	}
	uint8_t *encoded_data = malloc(max_size + 1);
	struct encoded_string *encoded = calloc(num_strings + 1, sizeof(*encoded));
	uint32_t max_nodes = 1;
	uint8_t *dst = encoded_data;
	for (uint32_t i = 0; i < num_strings; i++) {
		encoded[i] = (struct encoded_string){.data = dst, .index = i};
		for (const char *p = strings[i]; *p;) {
			dst += encode_char(utf8_next(&p), dst);
		}
		encoded[i].len = dst - encoded[i].data;
		max_nodes += encoded[i].len;
	}
	qsort(encoded, num_strings, sizeof(*encoded), compare_encoded);

	uint64_t *children = calloc(max_nodes * 2 / 64 + 1, sizeof(*children));
	uint8_t *labels = malloc(max_nodes);
	struct subtree *subtrees = malloc(max_nodes * sizeof(*subtrees));
	subtrees[TRIE_ROOT] = (struct subtree){.begin = 0, .end = num_strings, .depth = 0};
	labels[TRIE_ROOT] = 0;
	uint32_t num_nodes = 1, num_bits = 0;
	for (uint32_t node = 0; node < num_nodes; node++) {
		struct subtree subtree = subtrees[node];
		uint32_t i = subtree.begin;
		for (; i < subtree.end && encoded[i].len == subtree.depth; i++) {
			nodes[encoded[i].index] = node;
		}
		while (i < subtree.end) {
			uint8_t label = encoded[i].data[subtree.depth];
			uint32_t begin = i;
			while (i < subtree.end && encoded[i].data[subtree.depth] == label) {
				i++;
			}
			labels[num_nodes] = label;
			subtrees[num_nodes++] = (struct subtree){begin, i, subtree.depth + 1};
			children[num_bits / 64] |= UINT64_C(1) << (num_bits % 64);
			num_bits++;
		}
		num_bits++;
	}
	free(subtrees);
	free(encoded);
	free(encoded_data);

	bit_vector_init(&trie->children, children, num_bits);
	trie->labels = labels;
}

struct range
trie_children(const struct trie *trie, uint32_t node)
{
	struct range children = bit_vector_group(&trie->children, node);
	return (struct range){children.begin + 1, children.end + 1};
}

static uint32_t
parent(const struct trie *trie, uint32_t node)
{
	return bit_vector_select(&trie->children, true, node) - (node - 1);
}

static uint32_t
find_child(const struct trie *trie, uint32_t node, uint8_t label)
{
	struct range children = trie_children(trie, node);
	for (uint32_t child = children.begin; child < children.end; child++) {
		if (trie->labels[child] == label) {
			return child;
		}
	}
	return TRIE_ROOT;
}

uint32_t
trie_find(const struct trie *trie, const char *str, size_t len)
{
	uint32_t node = TRIE_ROOT;
	for (const char *p = str; p < str + len;) {
		uint8_t encoded[ENCODED_CHAR_MAX];
		int encoded_len = encode_char(utf8_next(&p), encoded);
		for (int i = 0; i < encoded_len; i++) {
			node = find_child(trie, node, encoded[i]);
			if (node == TRIE_ROOT) {
				return TRIE_ROOT;
			}
		}
	}
	return node;
}

void
trie_string(const struct trie *trie, uint32_t node, char *dst, size_t size)
{
	/* No character is longer than twice its length in UTF-8 */
	uint8_t encoded[size * 2];
	const uint8_t *end = encoded + sizeof(encoded);
	uint8_t *begin = encoded + sizeof(encoded);
	for (; node != TRIE_ROOT; node = parent(trie, node)) {
		assert(begin > encoded);
		*--begin = trie->labels[node];
	}
	size_t len = 0;
	for (const uint8_t *p = begin; p < end;) {
		char utf8[4];
		int utf8_len = utf8_encode(decode_char(&p), utf8);
		assert(len + utf8_len < size);
		memcpy(dst + len, utf8, utf8_len);
		len += utf8_len;
	}
	dst[len] = '\0';
}
