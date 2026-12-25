/*
 * Compiles mozc's dictionary data into the binary format described in
 * src/dict.h.
 *
 * Usage: mkdict OUTPUT ID_DEF SEGMENTER_DEF CONNECTION SYMBOL EMOJI EMOTICON
 *               SINGLE_KANJI COLLOCATION POSTCODE DICTIONARY...
 */
#include <assert.h>
#include <regex.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "dict_builder.h"
#include "kana.h"

#define UNKNOWN_POS "名詞,一般,*,*,*,*,*"
#define ARABIC_NUMBER_POS "名詞,数,アラビア数字,*,*,*,*"
#define KANJI_NUMBER_POS "名詞,数,漢数字,*,*,*,*"

/* Words of a table */
struct word_list {
	struct dict_word *words;
	uint32_t len, cap;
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
 * lies between them. Returns the matrix indexed by [rid][lid].
 */
static bool *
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

	bool *matrix = malloc(num_ids * num_ids * sizeof(*matrix));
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
			matrix[rid * num_ids + lid] = boundary;
		}
	}
	return matrix;
}

/*
 * Classifies ids by their boundaries with other ids. boundary[id * id_stride +
 * other * other_stride] is the one between id and other. Fills the class of
 * each id and the first id of each class. Returns the number of classes.
 */
static uint32_t
classify_ids(const bool *boundary, uint32_t num_ids, uint32_t id_stride, uint32_t other_stride,
		uint8_t *classes, uint32_t *first_ids)
{
	uint32_t num_classes = 0;
	for (uint32_t id = 0; id < num_ids; id++) {
		uint32_t class = 0;
		for (; class < num_classes; class++) {
			uint32_t other = 0;
			while (other < num_ids && boundary[id * id_stride + other * other_stride]
					== boundary[first_ids[class] * id_stride + other * other_stride]) {
				other++;
			}
			if (other == num_ids) {
				break;
			}
		}
		if (class == num_classes) {
			assert(num_classes <= UINT8_MAX);
			first_ids[num_classes++] = id;
		}
		classes[id] = class;
	}
	return num_classes;
}

static void
build_boundary(struct dict *dict, const bool *matrix)
{
	uint32_t num_ids = dict->header.num_ids;
	uint8_t *rid_classes = malloc(num_ids);
	uint8_t *lid_classes = malloc(num_ids);
	uint32_t rids[UINT8_MAX + 1], lids[UINT8_MAX + 1];
	uint32_t num_rids = classify_ids(matrix, num_ids, num_ids, 1, rid_classes, rids);
	uint32_t num_lids = classify_ids(matrix, num_ids, 1, num_ids, lid_classes, lids);
	uint8_t *boundary = malloc(num_rids * num_lids);
	for (uint32_t r = 0; r < num_rids; r++) {
		for (uint32_t l = 0; l < num_lids; l++) {
			boundary[r * num_lids + l] = matrix[rids[r] * num_ids + lids[l]];
		}
	}
	dict->header.num_rid_classes = num_rids;
	dict->header.num_lid_classes = num_lids;
	dict->rid_classes = rid_classes;
	dict->lid_classes = lid_classes;
	dict->boundary = boundary;
}

static int16_t
most_common_cost(const int16_t *costs, uint32_t num)
{
	uint32_t counts[INT16_MAX + 1] = {0};
	int16_t best = 0;
	for (uint32_t i = 0; i < num; i++) {
		assert(costs[i] >= 0);
		counts[costs[i]]++;
		if (counts[costs[i]] > counts[best]) {
			best = costs[i];
		}
	}
	return best;
}

static void
build_connection(struct dict *dict, const int16_t *matrix)
{
	uint32_t num_ids = dict->header.num_ids;
	int16_t *default_costs = malloc(num_ids * sizeof(*default_costs));
	uint64_t *has_cost = calloc(num_ids * num_ids / 64 + 1, sizeof(*has_cost));
	int16_t *costs = malloc(num_ids * num_ids * sizeof(*costs));
	uint32_t num_costs = 0;
	for (uint32_t rid = 0; rid < num_ids; rid++) {
		default_costs[rid] = most_common_cost(matrix + rid * num_ids, num_ids);
		for (uint32_t lid = 0; lid < num_ids; lid++) {
			uint32_t i = rid * num_ids + lid;
			if (matrix[i] != default_costs[rid]) {
				has_cost[i / 64] |= UINT64_C(1) << (i % 64);
				costs[num_costs++] = matrix[i];
			}
		}
	}
	dict->default_costs = default_costs;
	bit_vector_init(&dict->has_cost, has_cost, num_ids * num_ids);
	dict->connection_costs = costs;
}

static void
add_word(struct word_list *list, struct dict_word word)
{
	if (list->len == list->cap) {
		list->cap = list->cap ? list->cap * 2 : 1 << 16;
		list->words = realloc(list->words, list->cap * sizeof(*list->words));
	}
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
		add_word(list, (struct dict_word){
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
		add_word(list, (struct dict_word){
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

/*
 * Reads lines "<emoticon>\t<readings>[\t<categories>]" after a header. Like in
 * mozc, all of them are also read as "かおもじ" and "かお".
 */
static void
read_emoticons(const char *path, struct word_list *list)
{
	char *text = read_file(path);
	char *line = next_line(&text);
	while ((line = next_line(&text))) {
		char *fields[2];
		split_fields(line, fields, 2);
		add_character(list, fields[0], fields[1]);
		add_character(list, fields[0], (char[]){"かおもじ かお"});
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
			add_word(list, (struct dict_word){
				.reading = fields[0],
				.surface = strndup(kanji, p - kanji),
			});
		}
	}
}

/* Reads lines of phrases. */
static void
read_collocations(const char *path, struct word_list *list)
{
	char *text = read_file(path);
	char *line;
	while ((line = next_line(&text))) {
		add_word(list, (struct dict_word){.reading = line, .surface = line});
	}
}

/* Reads lines "<postcode>\t<address>". */
static void
read_postcodes(const char *path, struct word_list *list)
{
	char *text = read_file(path);
	char *line;
	while ((line = next_line(&text))) {
		char *fields[2];
		split_fields(line, fields, 2);
		add_word(list, (struct dict_word){.reading = fields[0], .surface = fields[1]});
	}
}

/* The functions below write what those in src/dict.c load. */
static void
write_array(FILE *out, const void *array, size_t size)
{
	static const char padding[8];
	fwrite(array, 1, size, out);
	fwrite(padding, 1, (8 - size % 8) % 8, out);
}

static void
write_bit_vector(FILE *out, const struct bit_vector *v)
{
	write_array(out, &v->num_bits, sizeof(v->num_bits));
	write_array(out, v->words, (v->num_bits / 64 + 1) * sizeof(*v->words));
	write_array(out, v->ranks, (v->num_bits / BIT_VECTOR_BLOCK_BITS + 1) * sizeof(*v->ranks));
}

static void
write_trie(FILE *out, const struct trie *trie)
{
	write_bit_vector(out, &trie->children);
	write_array(out, trie->labels, trie_num_nodes(trie));
}

static void
write_table(FILE *out, const struct dict_table *table, uint32_t num_tokens)
{
	write_trie(out, &table->readings);
	write_trie(out, &table->surfaces);
	write_bit_vector(out, &table->token_groups);
	write_array(out, table->tokens, num_tokens * sizeof(*table->tokens));
	write_array(out, &table->num_pos, sizeof(table->num_pos));
	write_array(out, table->pos, table->num_pos * sizeof(*table->pos));
}

int
main(int argc, char **argv)
{
	if (argc < 12) {
		fprintf(stderr, "usage: %s OUTPUT ID_DEF SEGMENTER_DEF CONNECTION "
			"SYMBOL EMOJI EMOTICON SINGLE_KANJI COLLOCATION POSTCODE DICTIONARY...\n", argv[0]);
		return 1;
	}

	char **pos_names;
	uint32_t num_ids = read_ids(argv[2], &pos_names);
	struct dict dict = {
		.header = {
			.num_ids = num_ids,
			.unknown_id = find_id(pos_names, num_ids, UNKNOWN_POS),
			.arabic_number_id = find_id(pos_names, num_ids, ARABIC_NUMBER_POS),
			.kanji_number_id = find_id(pos_names, num_ids, KANJI_NUMBER_POS),
		},
	};
	build_boundary(&dict, read_segmenter(argv[3], pos_names, num_ids));
	build_connection(&dict, read_connection(argv[4], num_ids));

	struct word_list lists[DICT_NUM_TABLES] = {0};
	read_single_kanji(argv[8], &lists[DICT_SINGLE_KANJI]);
	read_symbols(argv[5], &lists[DICT_SYMBOL], &lists[DICT_SINGLE_KANJI]);
	read_emoji(argv[6], &lists[DICT_EMOJI]);
	read_emoticons(argv[7], &lists[DICT_EMOTICON]);
	read_collocations(argv[9], &lists[DICT_COLLOCATION]);
	read_postcodes(argv[10], &lists[DICT_ADDRESS]);
	for (int i = 11; i < argc; i++) {
		read_words(argv[i], &lists[DICT_SYSTEM]);
	}

	FILE *out = fopen(argv[1], "wb");
	if (!out) {
		perror(argv[1]);
		return 1;
	}
	write_array(out, &dict.header, sizeof(dict.header));
	for (int t = 0; t < DICT_NUM_TABLES; t++) {
		dict_table_build(&dict.tables[t], lists[t].words, lists[t].len);
		write_table(out, &dict.tables[t], lists[t].len);
	}
	write_array(out, dict.default_costs, num_ids * sizeof(*dict.default_costs));
	write_bit_vector(out, &dict.has_cost);
	uint32_t num_costs = bit_vector_rank(&dict.has_cost, dict.has_cost.num_bits);
	write_array(out, dict.connection_costs, num_costs * sizeof(*dict.connection_costs));
	write_array(out, dict.rid_classes, num_ids);
	write_array(out, dict.lid_classes, num_ids);
	write_array(out, dict.boundary, dict.header.num_rid_classes * dict.header.num_lid_classes);
	if (fclose(out)) {
		perror(argv[1]);
		return 1;
	}
	return 0;
}
