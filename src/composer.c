#include <assert.h>
#include <string.h>
#include "composer.h"
#include "kana.h"
#include "romaji_table.h"

/* Length of the longest input in romaji_table */
#define ROMAJI_MAX 4

void
composer_clear(struct composer *c)
{
	c->len = 0;
	c->cursor = 0;
}

bool
composer_is_empty(const struct composer *c)
{
	return c->len == 0;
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

/* Removes chunks[begin..end) and moves the cursor there */
static void
remove_chunks(struct composer *c, int begin, int end)
{
	memmove(&c->chunks[begin], &c->chunks[end], (c->len - end) * sizeof(c->chunks[0]));
	c->len -= end - begin;
	c->cursor = begin;
}

/* Inserts kana in fullwidth, one chunk per character. raw goes to the first one. */
static void
insert(struct composer *c, const char *kana, const char *raw, enum input_mode mode)
{
	char fullwidth[64];
	to_fullwidth(fullwidth, sizeof(fullwidth), kana);
	const char *p = fullwidth;
	while (*p) {
		const char *start = p;
		utf8_next(&p);
		struct chunk chunk = {.mode = mode};
		memcpy(chunk.kana, start, p - start);
		assert(strlen(raw) < sizeof(chunk.raw));
		strcpy(chunk.raw, raw);
		raw = "";
		insert_chunk(c, chunk);
	}
}

static void
insert_romaji(struct composer *c, char ch, enum input_mode mode)
{
	struct chunk chunk = {.raw = {ch}, .mode = mode, .is_romaji = true};
	to_fullwidth(chunk.kana, sizeof(chunk.kana), chunk.raw);
	insert_chunk(c, chunk);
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

/*
 * Replaces the romaji in chunks[begin..cursor) with the output of the rule,
 * followed by the romaji that the rule leaves
 */
static void
apply_rule(struct composer *c, int begin, const struct romaji_rule *rule, enum input_mode mode)
{
	/* The romaji left has its own chunks, so exclude it from raw */
	char raw[ROMAJI_MAX + 1] = "";
	size_t raw_len = strlen(rule->input) - strlen(rule->pending);
	assert(!strcmp(rule->input + raw_len, rule->pending));
	memcpy(raw, rule->input, raw_len);

	remove_chunks(c, begin, c->cursor);
	insert(c, rule->output, raw, mode);
	for (const char *p = rule->pending; *p; p++) {
		insert_romaji(c, *p, mode);
	}
}

/*
 * Returns the beginning of the romaji before end that was typed in the mode,
 * excluding what is too far to be converted together with one more key
 */
static int
romaji_begin(const struct composer *c, int end, enum input_mode mode)
{
	int begin = end;
	while (begin > 0 && end - begin < ROMAJI_MAX - 1
			&& c->chunks[begin - 1].is_romaji && c->chunks[begin - 1].mode == mode) {
		begin--;
	}
	return begin;
}

/* Stores the pending romaji, which may be empty, and returns its beginning */
static int
find_pending(const struct composer *c, char input[ROMAJI_MAX + 1])
{
	int begin = c->len > 0 ? romaji_begin(c, c->len, c->chunks[c->len - 1].mode) : 0;
	composer_raw(c, begin, c->len, input, ROMAJI_MAX + 1);
	while (!has_longer_rule(input)) {
		composer_raw(c, ++begin, c->len, input, ROMAJI_MAX + 1);
	}
	return begin;
}

int
composer_pending_begin(const struct composer *c)
{
	char input[ROMAJI_MAX + 1];
	return find_pending(c, input);
}

void
composer_flush(struct composer *c)
{
	char input[ROMAJI_MAX + 1];
	int begin = find_pending(c, input);
	const struct romaji_rule *rule = find_rule(input);
	c->cursor = c->len;
	if (rule) {
		apply_rule(c, begin, rule, c->chunks[begin].mode);
	}
}

void
composer_flush_kana(struct composer *c)
{
	char input[ROMAJI_MAX + 1];
	int begin = find_pending(c, input);
	if (!find_rule(input)) {
		remove_chunks(c, begin, c->len);
	}
	composer_flush(c);
}

void
composer_set_mode(struct composer *c, enum input_mode mode)
{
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
	if (c->cursor == 0 || !c->chunks[c->cursor - 1].temporary_latin) {
		return false;
	}
	/* A lowercase letter after an acronym is romaji, e.g. "NHKno" is "NHKの" */
	bool after_acronym = c->cursor >= 2
		&& is_upper(c->chunks[c->cursor - 1].kana[0])
		&& is_upper(c->chunks[c->cursor - 2].kana[0]);
	return !(after_acronym && is_letter(ch));
}

void
composer_input(struct composer *c, char ch)
{
	if (is_latin_input(c, ch)) {
		insert_chunk(c, (struct chunk){
			.kana = {ch},
			.raw = {ch},
			.mode = MODE_ALPHANUMERIC,
			.temporary_latin = c->mode != MODE_ALPHANUMERIC,
		});
		return;
	}

	/* Convert as much of the romaji before the cursor as possible together with ch */
	for (int begin = romaji_begin(c, c->cursor, c->mode); begin <= c->cursor; begin++) {
		char input[ROMAJI_MAX + 1];
		composer_raw(c, begin, c->cursor, input, sizeof(input));
		const struct romaji_rule *rule_without_ch = find_rule(input);
		strncat(input, &ch, 1);

		if (has_longer_rule(input)) {
			insert_romaji(c, ch, c->mode);
			return;
		}
		const struct romaji_rule *rule = find_rule(input);
		if (rule) {
			apply_rule(c, begin, rule, c->mode);
			return;
		}
		if (rule_without_ch) {
			/* e.g. "n" before "k" */
			apply_rule(c, begin, rule_without_ch, c->mode);
			composer_input(c, ch);
			return;
		}
	}
	char raw[] = {ch, '\0'};
	insert(c, raw, raw, c->mode);
}

void
composer_insert_space(struct composer *c, bool fullwidth)
{
	struct chunk chunk = {.raw = " ", .mode = MODE_ALPHANUMERIC};
	strcpy(chunk.kana, fullwidth ? "　" : " ");
	insert_chunk(c, chunk);
}

void
composer_set_reading(struct composer *c, const char *reading)
{
	composer_clear(c);
	while (*reading) {
		const char *start = reading;
		uint32_t cp = utf8_next(&reading);
		struct chunk chunk = {.mode = MODE_ALPHANUMERIC};
		memcpy(chunk.raw, start, reading - start);
		if (is_letter(cp) || cp == ' ') {
			strcpy(chunk.kana, chunk.raw);
		} else {
			/* Same as typed digits and symbols */
			to_fullwidth(chunk.kana, sizeof(chunk.kana), chunk.raw);
		}
		insert_chunk(c, chunk);
	}
}

void
composer_backspace(struct composer *c)
{
	if (c->cursor > 0) {
		remove_chunks(c, c->cursor - 1, c->cursor);
	}
}

void
composer_delete(struct composer *c)
{
	if (c->cursor < c->len) {
		remove_chunks(c, c->cursor, c->cursor + 1);
	}
}

void
composer_move_cursor(struct composer *c, int delta)
{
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
	assert(len <= c->len);
	remove_chunks(c, 0, len);
	c->cursor = c->len;
}

static bool
is_digit(uint32_t cp)
{
	return (cp >= '0' && cp <= '9') || (cp >= 0xff10 && cp <= 0xff19);
}

/* Whether a chunk is a digit or a letter, including romaji not yet converted */
static bool
is_alphanumeric(const struct chunk *chunk)
{
	char halfwidth[sizeof(chunk->kana)];
	to_halfwidth(halfwidth, sizeof(halfwidth), chunk->kana);
	return is_digit(halfwidth[0]) || is_letter(halfwidth[0]);
}

/* Whether a chunk is a symbol that numbers are combined with */
static bool
is_operator(const struct chunk *chunk)
{
	char halfwidth[sizeof(chunk->kana)];
	to_halfwidth(halfwidth, sizeof(halfwidth), chunk->kana);
	return strchr("+*/=()<>", halfwidth[0]);
}

static bool
is_long_vowel(const struct chunk *chunk)
{
	return !strcmp(chunk->kana, "ー");
}

/*
 * Whether a punctuation mark typed in a kana mode is a part of a number or an
 * expression, following mozc: it is after a digit, a letter or an operator, or
 * is a sign at the beginning
 */
static bool
is_in_number(const struct composer *c, int index)
{
	if (index == 0) {
		const char *next = c->chunks[1].kana;
		return is_long_vowel(&c->chunks[0]) && c->len > 1 && is_digit(utf8_next(&next));
	}
	int prev = index - 1;
	while (prev > 0 && is_long_vowel(&c->chunks[index]) && is_long_vowel(&c->chunks[prev])) {
		prev--;
	}
	if (!is_operator(&c->chunks[prev])) {
		return is_alphanumeric(&c->chunks[prev]);
	}
	/* Keep symbols such as "＜ー" */
	for (int i = 0; i < c->len; i++) {
		if (is_alphanumeric(&c->chunks[i])) {
			return true;
		}
	}
	return false;
}

/* Returns the kana of a chunk, or a punctuation mark for numbers in place of a Japanese one. */
static const char *
chunk_kana(const struct composer *c, int index)
{
	static const char *const marks[][2] = {{"ー", "−"}, {"、", "，"}, {"。", "．"}};
	const struct chunk *chunk = &c->chunks[index];
	if (chunk->mode != MODE_ALPHANUMERIC) {
		for (size_t i = 0; i < sizeof(marks) / sizeof(marks[0]); i++) {
			if (!strcmp(chunk->kana, marks[i][0]) && is_in_number(c, index)) {
				return marks[i][1];
			}
		}
	}
	return chunk->kana;
}

bool
composer_may_become(const struct composer *c, const char *reading)
{
	char pending[ROMAJI_MAX + 1];
	int pending_begin = find_pending(c, pending);
	for (int i = 0; i < pending_begin; i++) {
		const char *kana = chunk_kana(c, i);
		size_t len = strlen(kana);
		if (strncmp(reading, kana, len)) {
			return false;
		}
		reading += len;
	}
	if (pending_begin == c->len) {
		return true;
	}
	for (int i = 0; i < romaji_table_len; i++) {
		const struct romaji_rule *rule = &romaji_table[i];
		if (!strncmp(rule->input, pending, strlen(pending))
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
		str_append(dst, size, chunk_kana(c, i));
	}
}

void
composer_text(const struct composer *c, int begin, int end, char *dst, size_t size)
{
	dst[0] = '\0';
	for (int i = begin; i < end; i++) {
		const char *kana = chunk_kana(c, i);
		char text[sizeof(c->chunks[i].kana)];
		switch (c->chunks[i].mode) {
		case MODE_HIRAGANA:
		case MODE_ALPHANUMERIC:
			strcpy(text, kana);
			break;
		case MODE_KATAKANA:
			to_katakana(text, sizeof(text), kana);
			break;
		case MODE_HALF_KATAKANA:
			to_halfwidth(text, sizeof(text), kana);
			break;
		}
		str_append(dst, size, text);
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
	*cursor = strlen(dst);
	composer_text(c, 0, c->len, dst, size);
}
