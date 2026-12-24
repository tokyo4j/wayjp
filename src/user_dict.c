#include <assert.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "dict_builder.h"
#include "kana.h"
#include "user_dict.h"

/*
 * Costs from mozc's user dictionary. Readings shorter than 4 characters are
 * penalized so that they do not break up other words.
 */
#define WORD_COST 2500
#define SHORT_READING_LEN 4
#define SHORT_READING_PENALTY 2000  /* per missing character */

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

static bool
is_valid_string(const char *s)
{
	size_t len = strlen(s);
	if (len == 0 || len >= DICT_STRING_SIZE || strchr(s, '\t')) {
		return false;
	}
	while (*s) {
		const char *c = s;
		char utf8[4];
		int utf8_len = utf8_encode(utf8_next(&s), utf8);
		if (s - c != utf8_len || memcmp(c, utf8, utf8_len)) {
			return false;
		}
	}
	return true;
}

/* Splits text in place into words, which point into it. Returns the number of words. */
static uint32_t
parse_words(char *text, uint16_t pos_id, struct dict_word **words)
{
	uint32_t num_words = 0, cap = 0;
	char *line;
	for (int line_num = 1; (line = strsep(&text, "\n")); line_num++) {
		if (line[0] == '\0' || line[0] == '#') {
			continue;
		}
		const char *reading = strsep(&line, "\t");
		const char *surface = line;
		if (!surface || !is_valid_string(reading) || !is_valid_string(surface)) {
			fprintf(stderr, "dictionary.tsv:%d: ignored an invalid line\n", line_num);
			continue;
		}
		if (num_words == cap) {
			cap = cap ? cap * 2 : 256;
			*words = realloc(*words, cap * sizeof(**words));
		}
		(*words)[num_words++] = (struct dict_word){
			.reading = reading,
			.surface = surface,
			.lid = pos_id,
			.rid = pos_id,
			.cost = word_cost(reading),
		};
	}
	return num_words;
}

bool
user_dict_init(struct dict *dict)
{
	FILE *file = open_file();
	if (!file) {
		return errno == ENOENT;
	}
	char *text = NULL;
	size_t size = 0;
	ssize_t len = getdelim(&text, &size, '\0', file);
	bool ok = !ferror(file);
	fclose(file);
	if (len < 0) {
		free(text);
		return ok;
	}

	struct dict_word *words = NULL;
	uint32_t num_words = parse_words(text, dict->header.unknown_id, &words);
	dict_table_build(&dict->tables[DICT_USER], words, num_words);
	free(words);
	free(text);
	return true;
}
