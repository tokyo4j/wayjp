/*
 * Compiles mozc's dictionary data into the binary format described in
 * src/dict.h.
 *
 * Usage: mkdict OUTPUT ID_DEF SEGMENTER_DEF CONNECTION DICTIONARY...
 */
#include <assert.h>
#include <regex.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "dict.h"

#define UNKNOWN_POS "名詞,一般,*,*,*,*,*"
#define ARABIC_NUMBER_POS "名詞,数,アラビア数字,*,*,*,*"
#define KANJI_NUMBER_POS "名詞,数,漢数字,*,*,*,*"

struct word {
	const char *reading;
	const char *surface;
	uint16_t lid, rid;
	int16_t cost;
};

static char *
read_file(const char *path)
{
	FILE *f = fopen(path, "rb");
	if (!f) {
		perror(path);
		exit(1);
	}
	fseek(f, 0, SEEK_END);
	long size = ftell(f);
	fseek(f, 0, SEEK_SET);
	char *buf = malloc(size + 1);
	assert(buf);
	size_t n = fread(buf, 1, size, f);
	assert(n == (size_t)size);
	buf[size] = '\0';
	fclose(f);
	return buf;
}

/* Splits text into lines in place, skipping empty lines and comments. */
static char *
next_line(char **text)
{
	while (**text) {
		char *line = *text;
		char *end = strchr(line, '\n');
		if (end) {
			*end = '\0';
			*text = end + 1;
		} else {
			*text = line + strlen(line);
		}
		if (line[0] != '\0' && line[0] != '#') {
			return line;
		}
	}
	return NULL;
}

/* Reads id.def, whose lines are "<id> <pos>". Returns the number of ids. */
static uint32_t
read_ids(const char *path, char ***pos_names)
{
	char *text = read_file(path);
	uint32_t num_ids = 0;
	char **names = NULL;
	char *line;
	while ((line = next_line(&text))) {
		char *pos = strchr(line, ' ');
		assert(pos);
		*pos++ = '\0';
		assert((uint32_t)atoi(line) == num_ids);
		names = realloc(names, (num_ids + 1) * sizeof(*names));
		names[num_ids++] = pos;
	}
	*pos_names = names;
	return num_ids;
}

static uint32_t
find_id(char **pos_names, uint32_t num_ids, const char *pos)
{
	uint32_t id = 0;
	while (id < num_ids && strcmp(pos_names[id], pos)) {
		id++;
	}
	assert(id < num_ids);
	return id;
}

static int16_t *
read_connection(const char *path, uint32_t num_ids)
{
	char *text = read_file(path);
	char *line = next_line(&text);
	assert((uint32_t)atoi(line) == num_ids);
	int16_t *matrix = malloc(num_ids * num_ids * sizeof(*matrix));
	for (uint32_t i = 0; i < num_ids * num_ids; i++) {
		line = next_line(&text);
		assert(line);
		matrix[i] = atoi(line);
	}
	/* BOS to EOS, as mozc does */
	matrix[0] = 0;
	return matrix;
}

/*
 * Marks ids whose POS matches a pattern of segmenter.def. Patterns are
 * Python regexps matched at the beginning, where '*' stands for a field.
 */
static void
match_pos(bool *matched, const char *pattern, char **pos_names, uint32_t num_ids)
{
	if (!strcmp(pattern, "*")) {
		for (uint32_t id = 0; id < num_ids; id++) {
			matched[id] = true;
		}
		return;
	}

	char regexp[1024] = "^";
	for (const char *p = pattern; *p; p++) {
		assert(strlen(regexp) + 8 < sizeof(regexp));
		strcat(regexp, *p == '*' ? "[^,]+" : (char[]){*p, '\0'});
	}
	regex_t re;
	int ret = regcomp(&re, regexp, REG_EXTENDED | REG_NOSUB);
	assert(ret == 0);
	bool found = false;
	for (uint32_t id = 0; id < num_ids; id++) {
		matched[id] = regexec(&re, pos_names[id], 0, NULL, 0) == 0;
		found |= matched[id];
	}
	assert(found);
	regfree(&re);
}

/*
 * Reads segmenter.def, whose lines are "<left pos> <right pos> <bool>".
 * The first rule matching (rid, lid) decides whether a bunsetsu boundary
 * lies between them.
 */
static uint8_t *
read_segmenter(const char *path, char **pos_names, uint32_t num_ids)
{
	char *text = read_file(path);
	int num_rules = 0;
	bool *left = NULL, *right = NULL, *result = NULL;
	char *line;
	while ((line = next_line(&text))) {
		char *l = strtok(line, " \t");
		char *r = strtok(NULL, " \t");
		char *b = strtok(NULL, " \t");
		assert(l && r && b);
		left = realloc(left, (num_rules + 1) * num_ids * sizeof(bool));
		right = realloc(right, (num_rules + 1) * num_ids * sizeof(bool));
		result = realloc(result, (num_rules + 1) * sizeof(bool));
		match_pos(left + num_rules * num_ids, l, pos_names, num_ids);
		match_pos(right + num_rules * num_ids, r, pos_names, num_ids);
		result[num_rules] = !strcmp(b, "true");
		num_rules++;
	}

	uint8_t *bitmap = calloc((num_ids * num_ids + 7) / 8, 1);
	for (uint32_t rid = 0; rid < num_ids; rid++) {
		for (uint32_t lid = 0; lid < num_ids; lid++) {
			/* BOS/EOS and pairs no rule matches are boundaries */
			bool boundary = true;
			for (int i = 0; rid != 0 && lid != 0 && i < num_rules; i++) {
				if (left[i * num_ids + rid] && right[i * num_ids + lid]) {
					boundary = result[i];
					break;
				}
			}
			uint32_t bit = rid * num_ids + lid;
			if (boundary) {
				bitmap[bit / 8] |= 1 << (bit % 8);
			}
		}
	}
	return bitmap;
}

/* Reads dictionary lines "<reading>\t<lid>\t<rid>\t<cost>\t<surface>". */
static void
read_words(const char *path, struct word **words, uint32_t *num_words, uint32_t *cap)
{
	char *text = read_file(path);
	char *line;
	while ((line = next_line(&text))) {
		char *fields[5];
		for (int i = 0; i < 5; i++) {
			fields[i] = strsep(&line, "\t");
			assert(fields[i]);
		}
		if (*num_words == *cap) {
			*cap = *cap ? *cap * 2 : 1 << 16;
			*words = realloc(*words, *cap * sizeof(**words));
		}
		(*words)[(*num_words)++] = (struct word){
			.reading = fields[0],
			.lid = atoi(fields[1]),
			.rid = atoi(fields[2]),
			.cost = atoi(fields[3]),
			.surface = fields[4],
		};
	}
}

static int
compare_words(const void *a, const void *b)
{
	const struct word *x = a, *y = b;
	int ret = strcmp(x->reading, y->reading);
	if (ret) {
		return ret;
	}
	return x->cost - y->cost;
}

/* Appends s to the string pool and returns its offset. */
static uint32_t
add_string(char **pool, uint32_t *size, uint32_t *cap, const char *s)
{
	size_t len = strlen(s) + 1;
	while (*size + len > *cap) {
		*cap = *cap ? *cap * 2 : 1 << 20;
		*pool = realloc(*pool, *cap);
	}
	uint32_t offset = *size;
	memcpy(*pool + offset, s, len);
	*size += len;
	return offset;
}

int
main(int argc, char **argv)
{
	if (argc < 6) {
		fprintf(stderr, "usage: %s OUTPUT ID_DEF SEGMENTER_DEF CONNECTION DICTIONARY...\n", argv[0]);
		return 1;
	}

	char **pos_names;
	uint32_t num_ids = read_ids(argv[2], &pos_names);
	uint8_t *boundary = read_segmenter(argv[3], pos_names, num_ids);
	int16_t *connection = read_connection(argv[4], num_ids);

	struct word *words = NULL;
	uint32_t num_words = 0, words_cap = 0;
	for (int i = 5; i < argc; i++) {
		read_words(argv[i], &words, &num_words, &words_cap);
	}
	qsort(words, num_words, sizeof(*words), compare_words);

	struct dict_reading *readings = calloc(num_words, sizeof(*readings));
	struct dict_entry *entries = calloc(num_words, sizeof(*entries));
	uint32_t num_readings = 0;
	char *strings = NULL;
	uint32_t strings_size = 0, strings_cap = 0;
	for (uint32_t i = 0; i < num_words; i++) {
		if (i == 0 || strcmp(words[i - 1].reading, words[i].reading)) {
			readings[num_readings++] = (struct dict_reading){
				.key = add_string(&strings, &strings_size, &strings_cap, words[i].reading),
				.first = i,
			};
		}
		readings[num_readings - 1].count++;
		entries[i] = (struct dict_entry){
			.surface = add_string(&strings, &strings_size, &strings_cap, words[i].surface),
			.lid = words[i].lid,
			.rid = words[i].rid,
			.cost = words[i].cost,
		};
	}

	struct dict_header header = {
		.num_ids = num_ids,
		.num_readings = num_readings,
		.num_entries = num_words,
		.strings_size = strings_size,
		.unknown_id = find_id(pos_names, num_ids, UNKNOWN_POS),
		.arabic_number_id = find_id(pos_names, num_ids, ARABIC_NUMBER_POS),
		.kanji_number_id = find_id(pos_names, num_ids, KANJI_NUMBER_POS),
	};
	FILE *out = fopen(argv[1], "wb");
	if (!out) {
		perror(argv[1]);
		return 1;
	}
	fwrite(&header, sizeof(header), 1, out);
	fwrite(readings, sizeof(*readings), num_readings, out);
	fwrite(entries, sizeof(*entries), num_words, out);
	fwrite(connection, sizeof(*connection), num_ids * num_ids, out);
	fwrite(boundary, 1, (num_ids * num_ids + 7) / 8, out);
	fwrite(strings, 1, strings_size, out);
	if (fclose(out)) {
		perror(argv[1]);
		return 1;
	}
	return 0;
}
