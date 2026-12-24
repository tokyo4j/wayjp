/*
 * Compiles mozc's dictionary data into the binary format described in
 * src/dict.h.
 *
 * Usage: mkdict OUTPUT ID_DEF SEGMENTER_DEF CONNECTION SYMBOL EMOJI SINGLE_KANJI DICTIONARY...
 */
#include <assert.h>
#include <regex.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "dict.h"
#include "kana.h"

#define UNKNOWN_POS "名詞,一般,*,*,*,*,*"
#define ARABIC_NUMBER_POS "名詞,数,アラビア数字,*,*,*,*"
#define KANJI_NUMBER_POS "名詞,数,漢数字,*,*,*,*"

struct word {
	const char *reading;
	const char *surface;
	uint16_t lid, rid;
	int16_t cost;
	uint32_t index;  /* in the order of input */
};

/* Words of a table */
struct word_list {
	struct word *words;
	uint32_t len, cap;
};

struct string_pool {
	char *data;
	uint32_t size, cap;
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

static void
add_word(struct word_list *list, struct word word)
{
	if (list->len == list->cap) {
		list->cap = list->cap ? list->cap * 2 : 1 << 16;
		list->words = realloc(list->words, list->cap * sizeof(*list->words));
	}
	word.index = list->len;
	list->words[list->len++] = word;
}

/*
 * Splits the first num_fields tab-separated fields of line in place. Returns
 * the rest of the line, or NULL if there are no more fields.
 */
static char *
split_fields(char *line, char **fields, int num_fields)
{
	for (int i = 0; i < num_fields; i++) {
		fields[i] = strsep(&line, "\t");
		assert(fields[i]);
	}
	return line;
}

/* Reads dictionary lines "<reading>\t<lid>\t<rid>\t<cost>\t<surface>". */
static void
read_words(const char *path, struct word_list *list)
{
	char *text = read_file(path);
	char *line;
	while ((line = next_line(&text))) {
		char *fields[5];
		split_fields(line, fields, 5);
		add_word(list, (struct word){
			.reading = fields[0],
			.lid = atoi(fields[1]),
			.rid = atoi(fields[2]),
			.cost = atoi(fields[3]),
			.surface = fields[4],
		});
	}
}

/* Adds surface for each of the space-separated readings. */
static void
add_character(struct word_list *list, const char *surface, char *readings)
{
	char *reading;
	while ((reading = strsep(&readings, " "))) {
		if (reading[0] == '\0') {
			continue;
		}
		char fullwidth[256];
		to_fullwidth(fullwidth, sizeof(fullwidth), reading);
		add_word(list, (struct word){
			.reading = strdup(fullwidth),
			.surface = surface,
		});
	}
}

/* Whether a symbol is of a kind that mozc shows after other candidates */
static bool
is_rare_symbol(const char *description)
{
	static const char *const kinds[] = {
		"ヒエログリフ", "変体仮名", "濁点付き仮名", "鼻濁音", "アイヌ語カナ",
	};
	for (size_t i = 0; i < sizeof(kinds) / sizeof(kinds[0]); i++) {
		if (strstr(description, kinds[i])) {
			return true;
		}
	}
	return false;
}

/* Reads lines "<pos>\t<symbol>\t<readings>[\t<description>...]" after a header. */
static void
read_symbols(const char *path, struct word_list *symbols, struct word_list *rare_symbols)
{
	char *text = read_file(path);
	char *line = next_line(&text);
	while ((line = next_line(&text))) {
		char *fields[3];
		const char *description = split_fields(line, fields, 3);
		bool rare = description && is_rare_symbol(description);
		add_character(rare ? rare_symbols : symbols, fields[1], fields[2]);
	}
}

/* Reads lines "<code points>\t<emoji>\t<readings>...". */
static void
read_emoji(const char *path, struct word_list *list)
{
	char *text = read_file(path);
	char *line;
	while ((line = next_line(&text))) {
		char *fields[3];
		split_fields(line, fields, 3);
		add_character(list, fields[1], fields[2]);
	}
}

/* Reads lines "<reading>\t<kanji>...", where kanji are not separated. */
static void
read_single_kanji(const char *path, struct word_list *list)
{
	char *text = read_file(path);
	char *line;
	while ((line = next_line(&text))) {
		char *fields[2];
		split_fields(line, fields, 2);
		const char *p = fields[1];
		while (*p) {
			const char *kanji = p;
			utf8_next(&p);
			add_word(list, (struct word){
				.reading = fields[0],
				.surface = strndup(kanji, p - kanji),
			});
		}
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
	if (x->cost != y->cost) {
		return x->cost - y->cost;
	}
	return x->index < y->index ? -1 : 1;
}

/* Appends s to the string pool and returns its offset. */
static uint32_t
add_string(struct string_pool *pool, const char *s)
{
	size_t len = strlen(s) + 1;
	while (pool->size + len > pool->cap) {
		pool->cap = pool->cap ? pool->cap * 2 : 1 << 20;
		pool->data = realloc(pool->data, pool->cap);
	}
	uint32_t offset = pool->size;
	memcpy(pool->data + offset, s, len);
	pool->size += len;
	return offset;
}

/* Fills readings and entries, and returns the number of readings. */
static uint32_t
build_table(struct word_list *list, struct dict_reading *readings,
		struct dict_entry *entries, struct string_pool *strings)
{
	if (list->len == 0) {
		return 0;
	}
	const struct word *words = list->words;
	qsort(list->words, list->len, sizeof(*list->words), compare_words);
	uint32_t num_readings = 0;
	for (uint32_t i = 0; i < list->len; i++) {
		if (i == 0 || strcmp(words[i - 1].reading, words[i].reading)) {
			readings[num_readings++] = (struct dict_reading){
				.key = add_string(strings, words[i].reading),
				.first = i,
			};
		}
		readings[num_readings - 1].count++;
		entries[i] = (struct dict_entry){
			.surface = add_string(strings, words[i].surface),
			.lid = words[i].lid,
			.rid = words[i].rid,
			.cost = words[i].cost,
		};
	}
	return num_readings;
}

int
main(int argc, char **argv)
{
	if (argc < 9) {
		fprintf(stderr, "usage: %s OUTPUT ID_DEF SEGMENTER_DEF CONNECTION "
			"SYMBOL EMOJI SINGLE_KANJI DICTIONARY...\n", argv[0]);
		return 1;
	}

	char **pos_names;
	uint32_t num_ids = read_ids(argv[2], &pos_names);
	uint8_t *boundary = read_segmenter(argv[3], pos_names, num_ids);
	int16_t *connection = read_connection(argv[4], num_ids);

	struct word_list lists[DICT_NUM_TABLES] = {0};
	read_single_kanji(argv[7], &lists[DICT_SINGLE_KANJI]);
	read_symbols(argv[5], &lists[DICT_SYMBOL], &lists[DICT_SINGLE_KANJI]);
	read_emoji(argv[6], &lists[DICT_EMOJI]);
	for (int i = 8; i < argc; i++) {
		read_words(argv[i], &lists[DICT_SYSTEM]);
	}

	struct dict_header header = {
		.num_ids = num_ids,
		.unknown_id = find_id(pos_names, num_ids, UNKNOWN_POS),
		.arabic_number_id = find_id(pos_names, num_ids, ARABIC_NUMBER_POS),
		.kanji_number_id = find_id(pos_names, num_ids, KANJI_NUMBER_POS),
	};
	uint32_t num_words = 0;
	for (int t = 0; t < DICT_NUM_TABLES; t++) {
		num_words += lists[t].len;
	}
	struct dict_reading *readings = calloc(num_words, sizeof(*readings));
	struct dict_entry *entries = calloc(num_words, sizeof(*entries));
	uint32_t num_readings = 0, num_entries = 0;
	struct string_pool strings = {0};
	for (int t = 0; t < DICT_NUM_TABLES; t++) {
		header.num_readings[t] = build_table(&lists[t], readings + num_readings,
			entries + num_entries, &strings);
		header.num_entries[t] = lists[t].len;
		num_readings += header.num_readings[t];
		num_entries += header.num_entries[t];
	}
	header.strings_size = strings.size;

	FILE *out = fopen(argv[1], "wb");
	if (!out) {
		perror(argv[1]);
		return 1;
	}
	fwrite(&header, sizeof(header), 1, out);
	fwrite(readings, sizeof(*readings), num_readings, out);
	fwrite(entries, sizeof(*entries), num_entries, out);
	fwrite(connection, sizeof(*connection), num_ids * num_ids, out);
	fwrite(boundary, 1, (num_ids * num_ids + 7) / 8, out);
	fwrite(strings.data, 1, strings.size, out);
	if (fclose(out)) {
		perror(argv[1]);
		return 1;
	}
	return 0;
}
