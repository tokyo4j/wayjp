#include <assert.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "config.h"
#include "dict_builder.h"
#include "kana.h"

#define DEFAULT_FONT "Sans 12"
#define BLANKS " \t"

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
	str_append(path, sizeof(path), "/wayjp/config");
	return fopen(path, "re");
}

static int
word_cost(const char *reading)
{
	int missing = SHORT_READING_LEN - utf8_len(reading);
	return WORD_COST + (missing > 0 ? missing : 0) * SHORT_READING_PENALTY;
}

static bool
is_valid_string(const char *s)
{
	size_t len = strlen(s);
	return len > 0 && len < DICT_STRING_SIZE && !strchr(s, '\t') && utf8_is_valid(s);
}

/* Splits off the first word of *s in place, and advances *s to the next one or NULL. */
static char *
next_word(char **s)
{
	char *word = strsep(s, BLANKS);
	if (*s) {
		*s += strspn(*s, BLANKS);
	}
	return word;
}

/* Returns false if the format is invalid or there are too many. */
static bool
add_date_format(struct texts *formats, const char *format)
{
	if (formats->num == DATE_FORMATS_MAX || strlen(format) >= TEXT_SIZE
			|| !is_valid_string(format)) {
		return false;
	}
	texts_add(formats, "%s", format);
	return true;
}

/*
 * Parses text in place into config and words, whose strings point into text.
 * Returns the number of words.
 */
static uint32_t
parse(char *text, uint16_t pos_id, struct config *config, struct dict_word **words)
{
	uint32_t num_words = 0;
	char *line;
	for (int line_num = 1; (line = strsep(&text, "\n")); line_num++) {
		if (line[0] == '\0' || line[0] == '#') {
			continue;
		}
		char *value = line;
		const char *key = next_word(&value);
		if (value && !strcmp(key, "font") && strlen(value) < sizeof(config->font)) {
			strcpy(config->font, value);
			continue;
		}
		if (value && !strcmp(key, "date-format")
				&& add_date_format(&config->date_formats.date, value)) {
			continue;
		}
		if (value && !strcmp(key, "datetime-format")
				&& add_date_format(&config->date_formats.datetime, value)) {
			continue;
		}
		if (value && !strcmp(key, "word")) {
			const char *reading = next_word(&value);
			const char *surface = value;
			if (surface && is_valid_string(reading) && is_valid_string(surface)) {
				*words = realloc(*words, (num_words + 1) * sizeof(**words));
				(*words)[num_words++] = (struct dict_word){
					.reading = reading,
					.surface = surface,
					.lid = pos_id,
					.rid = pos_id,
					.cost = word_cost(reading),
				};
				continue;
			}
		}
		if (value && !strcmp(key, "bind")) {
			char *states = next_word(&value);
			char *shortcut = next_word(&value);
			const char *command = value;
			if (command && keymap_bind(&config->keymap, states, shortcut, command)) {
				continue;
			}
		}
		fprintf(stderr, "config:%d: ignored an invalid line\n", line_num);
	}
	return num_words;
}

bool
config_init(struct config *config, struct dict *dict)
{
	*config = (struct config){.font = DEFAULT_FONT};
	keymap_init(&config->keymap);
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
	uint32_t num_words = parse(text, dict->header.unknown_id, config, &words);
	dict_table_build(&dict->tables[DICT_USER], words, num_words);
	free(words);
	free(text);
	return true;
}
