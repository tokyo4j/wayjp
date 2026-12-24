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

	const struct dict_reading *readings = (const struct dict_reading *)(header + 1);
	for (int t = 0; t < DICT_NUM_TABLES; t++) {
		dict->tables[t].num_readings = header->num_readings[t];
		dict->tables[t].readings = readings;
		readings += header->num_readings[t];
	}
	const struct dict_entry *entries = (const struct dict_entry *)readings;
	for (int t = 0; t < DICT_NUM_TABLES; t++) {
		dict->tables[t].entries = entries;
		entries += header->num_entries[t];
	}
	dict->connection = (const int16_t *)entries;
	dict->boundary = (const uint8_t *)(dict->connection + matrix_size);
	for (int t = 0; t < DICT_NUM_TABLES; t++) {
		dict->tables[t].strings = (const char *)(dict->boundary + (matrix_size + 7) / 8);
	}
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
