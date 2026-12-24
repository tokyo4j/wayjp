#include <assert.h>
#include <string.h>
#include "composer.h"
#include "kana.h"
#include "romaji_table.h"

void
composer_clear(struct composer *c)
{
	c->len = 0;
	c->cursor = 0;
	c->pending[0] = '\0';
}

bool
composer_is_empty(const struct composer *c)
{
	return c->len == 0 && c->pending[0] == '\0';
}

static void
insert_chunk(struct composer *c, struct chunk chunk)
{
	if (c->len == COMPOSER_MAX) {
		return;
	}
	memmove(&c->chunks[c->cursor + 1], &c->chunks[c->cursor],
		(c->len - c->cursor) * sizeof(c->chunks[0]));
	c->chunks[c->cursor++] = chunk;
	c->len++;
}

/* Converts the kana of the chunk into its displayed text */
static void
set_chunk_text(struct chunk *chunk, enum input_mode mode)
{
	switch (mode) {
	case MODE_HIRAGANA:
		strcpy(chunk->text, chunk->kana);
		break;
	case MODE_KATAKANA:
		to_katakana(chunk->text, sizeof(chunk->text), chunk->kana);
		break;
	case MODE_HALF_KATAKANA:
		to_halfwidth(chunk->text, sizeof(chunk->text), chunk->kana);
		break;
	case MODE_ALPHANUMERIC:
		assert(false);
		break;
	}
}

/* Inserts kana in fullwidth, one chunk per character. raw goes to the first one. */
static void
insert(struct composer *c, const char *kana, const char *raw)
{
	char fullwidth[64];
	to_fullwidth(fullwidth, sizeof(fullwidth), kana);
	const char *p = fullwidth;
	while (*p) {
		const char *start = p;
		utf8_next(&p);
		struct chunk chunk = {0};
		memcpy(chunk.kana, start, p - start);
		set_chunk_text(&chunk, c->mode);
		assert(strlen(raw) < sizeof(chunk.raw));
		strcpy(chunk.raw, raw);
		raw = "";
		insert_chunk(c, chunk);
	}
}

static const struct romaji_rule *
find_rule(const char *input)
{
	for (int i = 0; i < romaji_table_len; i++) {
		if (!strcmp(romaji_table[i].input, input)) {
			return &romaji_table[i];
		}
	}
	return NULL;
}

/* Whether some rule's input is longer than and starts with input */
static bool
has_longer_rule(const char *input)
{
	size_t len = strlen(input);
	for (int i = 0; i < romaji_table_len; i++) {
		const char *s = romaji_table[i].input;
		if (strlen(s) > len && !strncmp(s, input, len)) {
			return true;
		}
	}
	return false;
}

/* Inserts the output of the rule, which leaves its pending input */
static void
apply_rule(struct composer *c, const struct romaji_rule *rule, const char *input)
{
	/* The pending input is typed again later, so exclude it from raw */
	char raw[sizeof(c->pending)];
	size_t raw_len = strlen(input) - strlen(rule->pending);
	assert(!strcmp(input + raw_len, rule->pending));
	memcpy(raw, input, raw_len);
	raw[raw_len] = '\0';
	insert(c, rule->output, raw);
	strcpy(c->pending, rule->pending);
}

void
composer_flush(struct composer *c)
{
	while (c->pending[0] != '\0') {
		const struct romaji_rule *rule = find_rule(c->pending);
		if (rule) {
			char input[sizeof(c->pending)];
			strcpy(input, c->pending);
			apply_rule(c, rule, input);
		} else {
			insert(c, c->pending, c->pending);
			c->pending[0] = '\0';
		}
	}
}

void
composer_flush_kana(struct composer *c)
{
	if (!find_rule(c->pending)) {
		c->pending[0] = '\0';
	}
	composer_flush(c);
}

void
composer_set_mode(struct composer *c, enum input_mode mode)
{
	composer_flush(c);
	for (int i = 0; i < c->len; i++) {
		c->chunks[i].temporary_latin = false;
	}
	c->mode = mode;
}

static bool
is_upper(char ch)
{
	return ch >= 'A' && ch <= 'Z';
}

static bool
is_letter(uint32_t cp)
{
	return (cp >= 'A' && cp <= 'Z') || (cp >= 'a' && cp <= 'z');
}

/* Whether ch is typed as is, rather than as romaji */
static bool
is_latin_input(const struct composer *c, char ch)
{
	if (c->mode == MODE_ALPHANUMERIC || is_upper(ch)) {
		return true;
	}
	if (c->pending[0] != '\0' || c->cursor == 0
			|| !c->chunks[c->cursor - 1].temporary_latin) {
		return false;
	}
	/* A lowercase letter after an acronym is romaji, e.g. "NHKno" is "NHKの" */
	bool after_acronym = c->cursor >= 2
		&& is_upper(c->chunks[c->cursor - 1].kana[0])
		&& is_upper(c->chunks[c->cursor - 2].kana[0]);
	return !(after_acronym && ch >= 'a' && ch <= 'z');
}

void
composer_input(struct composer *c, char ch)
{
	if (is_latin_input(c, ch)) {
		composer_flush(c);
		insert_chunk(c, (struct chunk){
			.kana = {ch},
			.text = {ch},
			.raw = {ch},
			.temporary_latin = c->mode != MODE_ALPHANUMERIC,
		});
		return;
	}

	char input[sizeof(c->pending)];
	assert(strlen(c->pending) + 1 < sizeof(input));
	strcpy(input, c->pending);
	strncat(input, &ch, 1);

	if (has_longer_rule(input)) {
		strcpy(c->pending, input);
		return;
	}
	const struct romaji_rule *rule = find_rule(input);
	if (rule) {
		apply_rule(c, rule, input);
		return;
	}
	if (c->pending[0] != '\0') {
		composer_flush(c);
		composer_input(c, ch);
		return;
	}
	insert(c, input, input);
}

void
composer_insert_space(struct composer *c, bool fullwidth)
{
	composer_flush(c);
	struct chunk chunk = {.raw = " "};
	strcpy(chunk.kana, fullwidth ? "　" : " ");
	strcpy(chunk.text, chunk.kana);
	insert_chunk(c, chunk);
}

void
composer_set_reading(struct composer *c, const char *reading)
{
	composer_clear(c);
	while (*reading) {
		const char *start = reading;
		uint32_t cp = utf8_next(&reading);
		struct chunk chunk = {0};
		memcpy(chunk.raw, start, reading - start);
		if (is_letter(cp) || cp == ' ') {
			strcpy(chunk.kana, chunk.raw);
		} else {
			/* Same as typed digits and symbols */
			to_fullwidth(chunk.kana, sizeof(chunk.kana), chunk.raw);
		}
		strcpy(chunk.text, chunk.kana);
		insert_chunk(c, chunk);
	}
}

void
composer_backspace(struct composer *c)
{
	size_t pending_len = strlen(c->pending);
	if (pending_len > 0) {
		c->pending[pending_len - 1] = '\0';
	} else if (c->cursor > 0) {
		c->cursor--;
		composer_delete(c);
	}
}

void
composer_delete(struct composer *c)
{
	composer_flush(c);
	if (c->cursor < c->len) {
		memmove(&c->chunks[c->cursor], &c->chunks[c->cursor + 1],
			(c->len - c->cursor - 1) * sizeof(c->chunks[0]));
		c->len--;
	}
}

void
composer_move_cursor(struct composer *c, int delta)
{
	composer_flush(c);
	c->cursor += delta;
	if (c->cursor < 0) {
		c->cursor = 0;
	} else if (c->cursor > c->len) {
		c->cursor = c->len;
	}
}

void
composer_remove_head(struct composer *c, int len)
{
	assert(c->pending[0] == '\0' && len <= c->len);
	memmove(&c->chunks[0], &c->chunks[len], (c->len - len) * sizeof(c->chunks[0]));
	c->len -= len;
	c->cursor = c->len;
}

bool
composer_may_become(const struct composer *c, const char *reading)
{
	for (int i = 0; i < c->len; i++) {
		size_t len = strlen(c->chunks[i].kana);
		if (strncmp(reading, c->chunks[i].kana, len)) {
			return false;
		}
		reading += len;
	}
	size_t pending_len = strlen(c->pending);
	if (pending_len == 0) {
		return true;
	}
	for (int i = 0; i < romaji_table_len; i++) {
		const struct romaji_rule *rule = &romaji_table[i];
		if (!strncmp(rule->input, c->pending, pending_len)
				&& !strncmp(reading, rule->output, strlen(rule->output))) {
			return true;
		}
	}
	return false;
}

void
composer_kana(const struct composer *c, int begin, int end, char *dst, size_t size)
{
	dst[0] = '\0';
	for (int i = begin; i < end; i++) {
		str_append(dst, size, c->chunks[i].kana);
	}
}

void
composer_text(const struct composer *c, int begin, int end, char *dst, size_t size)
{
	dst[0] = '\0';
	for (int i = begin; i < end; i++) {
		str_append(dst, size, c->chunks[i].text);
	}
}

void
composer_raw(const struct composer *c, int begin, int end, char *dst, size_t size)
{
	dst[0] = '\0';
	for (int i = begin; i < end; i++) {
		str_append(dst, size, c->chunks[i].raw);
	}
}

void
composer_preedit(const struct composer *c, char *dst, size_t size, int *cursor)
{
	composer_text(c, 0, c->cursor, dst, size);
	str_append(dst, size, c->pending);
	*cursor = strlen(dst);
	for (int i = c->cursor; i < c->len; i++) {
		str_append(dst, size, c->chunks[i].text);
	}
}
