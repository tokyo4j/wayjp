#include "dict.h"

/* Defined in dict_data.S */
extern const char dict_data[];

/* Returns the array at *p and advances *p to the next one. */
static const void *
load_array(const char **p, size_t size)
{
	const void *array = *p;
	*p += (size + 7) / 8 * 8;
	return array;
}

static void
load_bit_vector(struct bit_vector *v, const char **p)
{
	v->num_bits = *(const uint32_t *)load_array(p, sizeof(v->num_bits));
	v->words = load_array(p, (v->num_bits / 64 + 1) * sizeof(*v->words));
	v->ranks = load_array(p, (v->num_bits / BIT_VECTOR_BLOCK_BITS + 1) * sizeof(*v->ranks));
}

static void
load_trie(struct trie *trie, const char **p)
{
	load_bit_vector(&trie->children, p);
	trie->labels = load_array(p, trie_num_nodes(trie));
}

static void
load_table(struct dict_table *table, const char **p)
{
	load_trie(&table->readings, p);
	load_trie(&table->surfaces, p);
	load_bit_vector(&table->token_groups, p);
	uint32_t num_tokens = bit_vector_rank(&table->token_groups, table->token_groups.num_bits);
	table->tokens = load_array(p, num_tokens * sizeof(*table->tokens));
	table->num_pos = *(const uint32_t *)load_array(p, sizeof(table->num_pos));
	table->pos = load_array(p, table->num_pos * sizeof(*table->pos));
}

void
dict_init(struct dict *dict)
{
	const char *p = dict_data;
	dict->header = *(const struct dict_header *)load_array(&p, sizeof(dict->header));
	const struct dict_header *header = &dict->header;
	for (int t = 0; t < DICT_NUM_TABLES; t++) {
		load_table(&dict->tables[t], &p);
	}
	dict->default_costs = load_array(&p, header->num_ids * sizeof(*dict->default_costs));
	load_bit_vector(&dict->has_cost, &p);
	uint32_t num_costs = bit_vector_rank(&dict->has_cost, dict->has_cost.num_bits);
	dict->connection_costs = load_array(&p, num_costs * sizeof(*dict->connection_costs));
	dict->rid_classes = load_array(&p, header->num_ids);
	dict->lid_classes = load_array(&p, header->num_ids);
	dict->boundary = load_array(&p, header->num_rid_classes * header->num_lid_classes);
}

struct range
dict_find(const struct dict_table *table, const char *key, size_t len)
{
	return bit_vector_group(&table->token_groups, trie_find(&table->readings, key, len));
}

void
dict_surface(const struct dict_table *table, uint32_t surface, char dst[DICT_STRING_SIZE])
{
	trie_string(&table->surfaces, surface, dst, DICT_STRING_SIZE);
}

void
dict_reading(const struct dict_table *table, uint32_t token, char dst[DICT_STRING_SIZE])
{
	/* The number of terminators of groups before the token */
	uint32_t node = bit_vector_select(&table->token_groups, true, token + 1) - token;
	trie_string(&table->readings, node, dst, DICT_STRING_SIZE);
}
