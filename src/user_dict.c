#include <assert.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kana.h"
#include "user_dict.h"

/* In bytes. Keeps converted text within the buffers of the converter and engine. */
#define SURFACE_MAX 255

/*
 * Costs from mozc's user dictionary. Readings shorter than 4 characters are
 * penalized so that they do not break up other words.
 */
#define WORD_COST 2500
#define SHORT_READING_LEN 4
#define SHORT_READING_PENALTY 2000  /* per missing character */

struct word {
	const char *reading;
	const char *surface;
};

static FILE *
open_file(void)
{
	char path[PATH_MAX] = "";
	const char *config_home = getenv("XDG_CONFIG_HOME");
	if (config_home && config_home[0] != '\0') {
		str_append(path, sizeof(path), config_home);
	} else {
		const char *home = getenv("HOME");
		assert(home);
		str_append(path, sizeof(path), home);
		str_append(path, sizeof(path), "/.config");
	}
	str_append(path, sizeof(path), "/wayjp/dictionary.tsv");
	return fopen(path, "re");
}

/* Splits text in place into words, which point into it. Returns the number of words. */
static uint32_t
parse_words(char *text, struct word **words)
{
	uint32_t num_words = 0, cap = 0;
	char *line;
	for (int line_num = 1; (line = strsep(&text, "\n")); line_num++) {
		if (line[0] == '\0' || line[0] == '#') {
			continue;
		}
		const char *reading = strsep(&line, "\t");
		const char *surface = line;
		if (reading[0] == '\0' || !surface || surface[0] == '\0'
				|| strchr(surface, '\t') || strlen(surface) > SURFACE_MAX) {
			fprintf(stderr, "dictionary.tsv:%d: ignored an invalid line\n", line_num);
			continue;
		}
		if (num_words == cap) {
			cap = cap ? cap * 2 : 256;
			*words = realloc(*words, cap * sizeof(**words));
		}
		(*words)[num_words++] = (struct word){.reading = reading, .surface = surface};
	}
	return num_words;
}

/* Sorts by reading, and then by the order in the file */
static int
compare_words(const void *a, const void *b)
{
	const struct word *x = a, *y = b;
	int ret = strcmp(x->reading, y->reading);
	if (ret) {
		return ret;
	}
	return x->surface < y->surface ? -1 : 1;
}

static int
word_cost(const char *reading)
{
	int len = 0;
	while (*reading && len < SHORT_READING_LEN) {
		utf8_next(&reading);
		len++;
	}
	return WORD_COST + (SHORT_READING_LEN - len) * SHORT_READING_PENALTY;
}

bool
user_dict_init(struct dict *dict)
{
	FILE *file = open_file();
	if (!file) {
		return errno == ENOENT;
	}
	/* Kept as the string pool of the table */
	char *text = NULL;
	size_t size = 0;
	ssize_t len = getdelim(&text, &size, '\0', file);
	bool ok = !ferror(file);
	fclose(file);
	if (len < 0) {
		free(text);
		return ok;
	}

	struct word *words = NULL;
	uint32_t num_words = parse_words(text, &words);
	if (num_words > 0) {
		qsort(words, num_words, sizeof(*words), compare_words);
	}

	struct dict_reading *readings = calloc(num_words, sizeof(*readings));
	struct dict_entry *entries = calloc(num_words, sizeof(*entries));
	uint32_t num_readings = 0;
	for (uint32_t i = 0; i < num_words; i++) {
		if (i == 0 || strcmp(words[i - 1].reading, words[i].reading)) {
			readings[num_readings++] = (struct dict_reading){
				.key = words[i].reading - text,
				.first = i,
			};
		}
		readings[num_readings - 1].count++;
		entries[i] = (struct dict_entry){
			.surface = words[i].surface - text,
			.lid = dict->unknown_id,
			.rid = dict->unknown_id,
			.cost = word_cost(words[i].reading),
		};
	}
	free(words);

	dict->tables[DICT_USER] = (struct dict_table){
		.num_readings = num_readings,
		.readings = readings,
		.entries = entries,
		.strings = text,
	};
	return true;
}
