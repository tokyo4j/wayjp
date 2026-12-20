#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#include "dict.h"

bool
dict_open(struct dict *dict, const char *path)
{
	int fd = open(path, O_RDONLY | O_CLOEXEC);
	if (fd < 0) {
		perror(path);
		return false;
	}
	struct stat st;
	fstat(fd, &st);
	void *map = mmap(NULL, st.st_size, PROT_READ, MAP_PRIVATE, fd, 0);
	close(fd);
	if (map == MAP_FAILED) {
		perror(path);
		return false;
	}

	const struct dict_header *header = map;
	if ((size_t)st.st_size < sizeof(*header)
			|| memcmp(header->magic, DICT_MAGIC, sizeof(header->magic))) {
		fprintf(stderr, "%s: not a wayjp dictionary\n", path);
		munmap(map, st.st_size);
		return false;
	}

	uint32_t matrix_size = header->num_ids * header->num_ids;
	*dict = (struct dict){
		.map = map,
		.map_size = st.st_size,
		.num_ids = header->num_ids,
		.num_readings = header->num_readings,
		.unknown_id = header->unknown_id,
	};
	dict->readings = (const struct dict_reading *)(header + 1);
	dict->entries = (const struct dict_entry *)(dict->readings + header->num_readings);
	dict->connection = (const int16_t *)(dict->entries + header->num_entries);
	dict->boundary = (const uint8_t *)(dict->connection + matrix_size);
	dict->strings = (const char *)(dict->boundary + (matrix_size + 7) / 8);
	return true;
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
dict_find(const struct dict *dict, const char *key, size_t len)
{
	uint32_t lo = 0, hi = dict->num_readings;
	while (lo < hi) {
		uint32_t mid = lo + (hi - lo) / 2;
		const struct dict_reading *r = &dict->readings[mid];
		int ret = compare_key(dict->strings + r->key, key, len);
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
