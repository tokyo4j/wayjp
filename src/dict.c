#include <string.h>
#include "dict.h"

/* Defined in dict_data.S */
extern const struct dict_header dict_data;

void
dict_init(struct dict *dict)
{
	const struct dict_header *header = &dict_data;
	uint32_t matrix_size = header->num_ids * header->num_ids;
	*dict = (struct dict){
		.num_ids = header->num_ids,
		.unknown_id = header->unknown_id,
		.arabic_number_id = header->arabic_number_id,
		.kanji_number_id = header->kanji_number_id,
	};
	struct dict_table *table = &dict->tables[DICT_SYSTEM];
	table->num_readings = header->num_readings;
	table->readings = (const struct dict_reading *)(header + 1);
	table->entries = (const struct dict_entry *)(table->readings + header->num_readings);
	dict->connection = (const int16_t *)(table->entries + header->num_entries);
	dict->boundary = (const uint8_t *)(dict->connection + matrix_size);
	table->strings = (const char *)(dict->boundary + (matrix_size + 7) / 8);
}

static int
compare_key(const char *reading, const char *key, size_t len)
{
	int ret = strncmp(reading, key, len);
	if (ret == 0 && reading[len] != '\0') {
		return 1;
	}
	return ret;
}

const struct dict_reading *
dict_find(const struct dict_table *table, const char *key, size_t len)
{
	uint32_t lo = 0, hi = table->num_readings;
	while (lo < hi) {
		uint32_t mid = lo + (hi - lo) / 2;
		const struct dict_reading *r = &table->readings[mid];
		int ret = compare_key(table->strings + r->key, key, len);
		if (ret == 0) {
			return r;
		} else if (ret < 0) {
			lo = mid + 1;
		} else {
			hi = mid;
		}
	}
	return NULL;
}
