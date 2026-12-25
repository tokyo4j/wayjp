#include <assert.h>
#include <string.h>
#include "engine.h"
#include "kana.h"
#include "reverse.h"

#define IDEOGRAPHIC_SPACE 0x3000

_Static_assert(COMPOSER_MAX <= READING_MAX, "a composition must fit in a reading");

void
engine_init(struct engine *e, const struct keymap *keymap, const struct dict *dict,
		const struct date_formats *date_formats, struct history *picks, struct history *commits)
{
	e->keymap = keymap;
	e->dict = dict;
	e->date_formats = date_formats;
	e->picks = picks;
	e->commits = commits;
}

void
engine_reset(struct engine *e)
{
	composer_clear(&e->composer);
	e->original[0] = '\0';
	e->num_segs = 0;
	e->num_suggestions = 0;
	e->focus = 0;
	e->view = VIEW_HIDDEN;
}

/* Whether a byte of UTF-8 is the first one of a character, or the terminator */
static bool
is_char_begin(char byte)
{
	return (byte & 0xc0) != 0x80;
}

/* Returns the beginning of the last CONTEXT_MAX characters of text[0..end) after whitespace */
static size_t
context_begin(const char *text, size_t end)
{
	size_t begin = end;
	for (int i = 0; i < CONTEXT_MAX && begin > 0; i++) {
		size_t prev = begin - 1;
		while (!is_char_begin(text[prev])) {
			prev--;
		}
		const char *p = text + prev;
		uint32_t cp = utf8_next(&p);
		if (cp <= ' ' || cp == IDEOGRAPHIC_SPACE) {
			break;
		}
		begin = prev;
	}
	return begin;
}

void
engine_set_surrounding_text(struct engine *e, const char *text, size_t cursor, size_t anchor)
{
	size_t begin = cursor < anchor ? cursor : anchor;
	size_t end = cursor < anchor ? anchor : cursor;
	/* Applications are not trusted to send valid text */
	if (end > strlen(text) || !utf8_is_valid(text)
			|| !is_char_begin(text[begin]) || !is_char_begin(text[end])) {
		text = "";
		begin = end = 0;
	}

	size_t selection_len = end - begin;
	if (selection_len >= sizeof(e->selection)) {
		selection_len = 0;
	}
	memcpy(e->selection, text + begin, selection_len);
	e->selection[selection_len] = '\0';

	char context[sizeof(e->context)] = "";
	size_t context_offset = context_begin(text, begin);
	memcpy(context, text + context_offset, begin - context_offset);
	/* Sent on every change of the preedit, which does not change the context */
	if (strcmp(context, e->context)) {
		strcpy(e->context, context);
		e->context_rid = reverse_last_rid(e->dict, context);
	}
}

static enum state
current_state(const struct engine *e)
{
	if (!e->enabled) {
		return STATE_OFF;
	} else if (e->num_segs > 0) {
		return e->view == VIEW_MULTI_COLUMN ? STATE_MULTI_COLUMN : STATE_CONVERSION;
	} else if (e->num_suggestions > 0) {
		return STATE_SUGGESTION;
	} else if (!composer_is_empty(&e->composer)) {
		return STATE_COMPOSITION;
	}
	return STATE_PRECOMPOSITION;
}

static void
transliterate(const struct engine *e, const struct segment *seg, enum command type,
		char *dst, size_t size)
{
	char kana[TEXT_MAX], raw[TEXT_MAX];
	composer_kana(&e->composer, seg->begin, seg->end, kana, sizeof(kana));
	composer_raw(&e->composer, seg->begin, seg->end, raw, sizeof(raw));
	switch (type) {
	case CMD_TO_HIRAGANA:
		strcpy(dst, kana);
		break;
	case CMD_TO_KATAKANA:
		to_katakana(dst, size, kana);
		break;
	case CMD_TO_HALFWIDTH:
		to_halfwidth(dst, size, kana);
		break;
	case CMD_TO_FULL_ALPHANUMERIC:
		to_fullwidth(dst, size, raw);
		break;
	case CMD_TO_HALF_ALPHANUMERIC:
		strcpy(dst, raw);
		break;
	default:
		assert(false);
	}
}

/* Converts the reading from segs[index] with num_fixed segments of given boundaries. */
static void
convert_from(struct engine *e, int index, int num_fixed)
{
	char reading[TEXT_MAX];
	composer_kana(&e->composer, 0, e->composer.len, reading, sizeof(reading));
	int begin = index > 0 ? e->segs[index - 1].end : 0;
	uint16_t prev_rid = index > 0 ? e->segs[index - 1].rid : e->context_rid;
	e->num_segs = index + convert(e->dict, e->date_formats, reading, begin, prev_rid,
		e->segs + index, num_fixed);

	for (int i = index; i < e->num_segs; i++) {
		for (enum command type = CMD_TO_HIRAGANA; type <= CMD_TO_HALF_ALPHANUMERIC; type++) {
			char text[TEXT_MAX];
			transliterate(e, &e->segs[i], type, text, sizeof(text));
			if (text[0] != '\0') {
				segment_add_candidate(&e->segs[i], text);
			}
		}
		char seg_reading[TEXT_MAX];
		composer_kana(&e->composer, e->segs[i].begin, e->segs[i].end,
			seg_reading, sizeof(seg_reading));
		history_promote(e->picks, seg_reading, &e->segs[i]);
	}
	e->num_suggestions = 0;
	e->view = VIEW_HIDDEN;
}

/* Converts the composition into segments, or into one segment if whole */
static void
start_conversion(struct engine *e, bool whole)
{
	composer_flush(&e->composer);
	if (whole) {
		e->segs[0].begin = 0;
		e->segs[0].end = e->composer.len;
	}
	convert_from(e, 0, whole ? 1 : 0);
	e->focus = 0;
}

/* Converts the selected text again from its reading, which replaces the selection */
static void
reconvert(struct engine *e)
{
	char reading[READING_MAX * DICT_STRING_SIZE];
	if (strpbrk(e->selection, "\t\r\n")
			|| !reverse_convert(e->dict, e->selection, reading)) {
		return;
	}
	composer_set_reading(&e->composer, reading);
	strcpy(e->original, e->selection);
	start_conversion(e, false);
	e->view = VIEW_SINGLE_COLUMN;
}

static void
select_transliteration(struct engine *e, enum command type)
{
	if (e->num_segs == 0 || e->num_suggestions > 0) {
		start_conversion(e, true);
	}
	struct segment *seg = &e->segs[e->focus];
	char text[TEXT_MAX];
	transliterate(e, seg, type, text, sizeof(text));
	for (int i = 0; i < seg->num_candidates; i++) {
		if (!strcmp(segment_candidate(seg, i), text)) {
			seg->selected = i;
		}
	}
	e->view = VIEW_HIDDEN;
}

/* Cycles the focused segment through the kana types, or starts with katakana if typing */
static void
switch_kana_type(struct engine *e)
{
	enum command type = CMD_TO_KATAKANA;
	if (e->num_segs > 0 && e->num_suggestions == 0) {
		const struct segment *seg = &e->segs[e->focus];
		const char *current = segment_candidate(seg, seg->selected);
		char hiragana[TEXT_MAX], katakana[TEXT_MAX];
		transliterate(e, seg, CMD_TO_HIRAGANA, hiragana, sizeof(hiragana));
		transliterate(e, seg, CMD_TO_KATAKANA, katakana, sizeof(katakana));
		/* Katakana first, since both are the same for e.g. "ー" */
		if (!strcmp(current, katakana)) {
			type = CMD_TO_HALFWIDTH;
		} else if (strcmp(current, hiragana)) {
			type = CMD_TO_HIRAGANA;
		}
	}
	select_transliteration(e, type);
}

/* Concatenates the selected candidates of all segments */
static void
converted_text(const struct engine *e, char *dst, size_t size)
{
	dst[0] = '\0';
	for (int i = 0; i < e->num_segs; i++) {
		str_append(dst, size, segment_candidate(&e->segs[i], e->segs[i].selected));
	}
}

/*
 * Converts the composition as CMD_CONVERT would, leaving the composition as is.
 * It must have kana.
 */
static void
convert_live(struct engine *e, struct suggestion *live)
{
	struct composer composer = e->composer;
	composer_flush_kana(&e->composer);
	composer_kana(&e->composer, 0, e->composer.len, live->reading, sizeof(live->reading));
	convert_from(e, 0, 0);
	e->composer = composer;

	live->cost = dict_connection_cost(e->dict, e->segs[e->num_segs - 1].rid, BOS_EOS_ID);
	for (int i = 0; i < e->num_segs; i++) {
		live->cost += e->segs[i].cost;
	}
	converted_text(e, live->surface, sizeof(live->surface));
	e->num_segs = 0;
}

/* Suggests words for the composition, with none of them selected */
static void
update_suggestions(struct engine *e)
{
	const struct composer *composer = &e->composer;
	e->num_suggestions = 0;
	/* Suggested words are only continuations of the composition */
	if (composer_is_empty(composer) || composer->cursor != composer->len) {
		return;
	}
	struct suggestion live;
	bool has_kana = composer_pending_begin(composer) > 0;
	if (has_kana) {
		convert_live(e, &live);
	}
	e->num_suggestions = suggest(e->dict, e->commits, composer, e->context_rid,
		has_kana ? &live : NULL, e->suggestions);
	struct segment *seg = &e->segs[0];
	seg->selected = -1;
	seg->num_candidates = 0;
	seg->pool_used = 0;
	for (int i = 0; i < e->num_suggestions; i++) {
		segment_add_candidate(seg, e->suggestions[i].surface);
	}
}

/*
 * Converts the composition into the first suggestion. The pending romaji is
 * kept, so that typing can be continued after canceling.
 */
static void
select_suggestion(struct engine *e)
{
	e->segs[0].begin = 0;
	e->segs[0].end = e->composer.len;
	e->segs[0].selected = 0;
	e->num_segs = 1;
	e->focus = 0;
	e->view = VIEW_SINGLE_COLUMN;
}

static void
commit_segment(struct engine *e, const struct segment *seg)
{
	const char *surface = segment_candidate(seg, seg->selected);
	str_append(e->commit, sizeof(e->commit), surface);
	if (e->sensitive || seg->candidates[seg->selected].is_date) {
		return;
	}
	if (e->num_suggestions > 0) {
		/* Not a pick, as it was chosen among words with different readings */
		history_add(e->commits, e->suggestions[seg->selected].reading, surface);
		return;
	}
	char reading[TEXT_MAX];
	composer_kana(&e->composer, seg->begin, seg->end, reading, sizeof(reading));
	history_add(e->commits, reading, surface);
	if (seg->selected != 0) {
		history_add(e->picks, reading, surface);
	}
}

/* Records all segments together, to suggest the whole phrase */
static void
record_phrase(struct engine *e)
{
	for (int i = 0; i < e->num_segs; i++) {
		if (e->segs[i].candidates[e->segs[i].selected].is_date) {
			return;
		}
	}
	char reading[TEXT_MAX], surface[TEXT_MAX];
	composer_kana(&e->composer, 0, e->composer.len, reading, sizeof(reading));
	converted_text(e, surface, sizeof(surface));
	history_add(e->commits, reading, surface);
}

static void
commit_all(struct engine *e)
{
	if (e->num_segs > 0) {
		/* Before the segments, so that they are suggested above the phrase */
		if (e->num_segs > 1 && !e->sensitive) {
			record_phrase(e);
		}
		for (int i = 0; i < e->num_segs; i++) {
			commit_segment(e, &e->segs[i]);
		}
	} else {
		char text[TEXT_MAX];
		composer_flush(&e->composer);
		composer_text(&e->composer, 0, e->composer.len, text, sizeof(text));
		str_append(e->commit, sizeof(e->commit), text);
	}
	engine_reset(e);
}

static void
commit_first_segment(struct engine *e)
{
	if (e->num_segs == 1) {
		commit_all(e);
		return;
	}
	int len = e->segs[0].end;
	commit_segment(e, &e->segs[0]);
	composer_remove_head(&e->composer, len);
	e->original[0] = '\0';
	e->num_segs--;
	memmove(&e->segs[0], &e->segs[1], e->num_segs * sizeof(e->segs[0]));
	for (int i = 0; i < e->num_segs; i++) {
		e->segs[i].begin -= len;
		e->segs[i].end -= len;
	}
	e->focus = 0;
	e->view = VIEW_HIDDEN;
}

static void
resize_segment(struct engine *e, int delta)
{
	if (e->num_suggestions > 0) {
		return;
	}
	struct segment *seg = &e->segs[e->focus];
	int end = seg->end + delta;
	if (end > seg->begin && end <= e->composer.len) {
		seg->end = end;
		convert_from(e, e->focus, 1);
	}
}

/* Selects a candidate of the focused segment and shows it, enlarging the view if needed */
static void
show_candidate(struct engine *e, int index)
{
	e->segs[e->focus].selected = index;
	if (index >= CANDIDATES_PER_COLUMN) {
		e->view = VIEW_MULTI_COLUMN;
	} else if (e->view == VIEW_HIDDEN) {
		e->view = VIEW_SINGLE_COLUMN;
	}
}

static void
move_candidate(struct engine *e, int delta)
{
	const struct segment *seg = &e->segs[e->focus];
	show_candidate(e, (seg->selected + delta + seg->num_candidates) % seg->num_candidates);
}

/* Selects the candidate in the same row of another column, or the last one if it is shorter */
static void
move_column(struct engine *e, int delta)
{
	const struct segment *seg = &e->segs[e->focus];
	int num_columns = (seg->num_candidates + CANDIDATES_PER_COLUMN - 1) / CANDIDATES_PER_COLUMN;
	int column = (seg->selected / CANDIDATES_PER_COLUMN + delta + num_columns) % num_columns;
	int index = column * CANDIDATES_PER_COLUMN + seg->selected % CANDIDATES_PER_COLUMN;
	show_candidate(e, index < seg->num_candidates ? index : seg->num_candidates - 1);
}

static void
move_focus(struct engine *e, int focus)
{
	e->focus = (focus + e->num_segs) % e->num_segs;
	e->view = VIEW_HIDDEN;
}

static void
set_mode(struct engine *e, enum input_mode mode)
{
	e->enabled = true;
	composer_set_mode(&e->composer, mode);
}

/* Cycles through the kana modes, starting from hiragana if in the alphanumeric mode */
static void
switch_kana_mode(struct engine *e)
{
	static const enum input_mode next[] = {
		[MODE_HIRAGANA] = MODE_KATAKANA,
		[MODE_KATAKANA] = MODE_HALF_KATAKANA,
		[MODE_HALF_KATAKANA] = MODE_HIRAGANA,
		[MODE_ALPHANUMERIC] = MODE_HIRAGANA,
	};
	set_mode(e, next[e->composer.mode]);
}

/* Whether the characters of the mode are fullwidth */
static bool
is_fullwidth_mode(enum input_mode mode)
{
	return mode == MODE_HIRAGANA || mode == MODE_KATAKANA;
}

/* Inserts a space into the composition, or commits it if not typing */
static void
insert_space(struct engine *e, bool fullwidth)
{
	if (e->num_segs > 0) {
		commit_all(e);
	}
	if (composer_is_empty(&e->composer)) {
		str_append(e->commit, sizeof(e->commit), fullwidth ? "　" : " ");
	} else {
		composer_insert_space(&e->composer, fullwidth);
	}
}

/* In the alphanumeric mode, inserts a space first, and replaces it with a conversion next */
static void
convert_or_space(struct engine *e)
{
	struct composer *c = &e->composer;
	if (c->mode == MODE_ALPHANUMERIC) {
		bool after_space = c->len > 1 && c->cursor == c->len
			&& !strcmp(c->chunks[c->len - 1].kana, " ");
		if (!after_space) {
			composer_insert_space(c, false);
			return;
		}
		composer_backspace(c);
	}
	start_conversion(e, false);
}

static void
run_command(struct engine *e, enum command command)
{
	switch (command) {
	case CMD_NONE:
		assert(false);
		break;
	case CMD_IME_ON:
		e->enabled = true;
		break;
	case CMD_IME_OFF:
		commit_all(e);
		e->enabled = false;
		break;
	case CMD_MODE_HIRAGANA:
		set_mode(e, MODE_HIRAGANA);
		break;
	case CMD_MODE_KATAKANA:
		set_mode(e, MODE_KATAKANA);
		break;
	case CMD_SWITCH_KANA_MODE:
		switch_kana_mode(e);
		break;
	case CMD_TOGGLE_ALPHANUMERIC:
		set_mode(e, e->composer.mode == MODE_ALPHANUMERIC
			? MODE_HIRAGANA : MODE_ALPHANUMERIC);
		break;
	case CMD_INSERT_SPACE:
		insert_space(e, is_fullwidth_mode(e->composer.mode));
		break;
	case CMD_INSERT_ALTERNATE_SPACE:
		insert_space(e, !is_fullwidth_mode(e->composer.mode));
		break;
	case CMD_INSERT_FULL_SPACE:
		insert_space(e, true);
		break;
	case CMD_INSERT_HALF_SPACE:
		insert_space(e, false);
		break;
	case CMD_BACKSPACE:
		composer_backspace(&e->composer);
		break;
	case CMD_DELETE:
		composer_delete(&e->composer);
		break;
	case CMD_MOVE_LEFT:
		composer_move_cursor(&e->composer, -1);
		break;
	case CMD_MOVE_RIGHT:
		composer_move_cursor(&e->composer, 1);
		break;
	case CMD_MOVE_BEGINNING:
		composer_move_cursor(&e->composer, -COMPOSER_MAX);
		break;
	case CMD_MOVE_END:
		composer_move_cursor(&e->composer, COMPOSER_MAX);
		break;
	case CMD_COMMIT:
		commit_all(e);
		break;
	case CMD_COMMIT_FIRST_SEGMENT:
		commit_first_segment(e);
		break;
	case CMD_CANCEL:
		str_append(e->commit, sizeof(e->commit), e->original);
		engine_reset(e);
		break;
	case CMD_CANCEL_CONVERSION:
		e->num_segs = 0;
		e->view = VIEW_HIDDEN;
		/* Suggestions are only for the cursor at the end */
		if (e->num_suggestions == 0) {
			composer_move_cursor(&e->composer, COMPOSER_MAX);
		}
		break;
	case CMD_CONVERT:
		start_conversion(e, false);
		break;
	case CMD_CONVERT_OR_SPACE:
		convert_or_space(e);
		break;
	case CMD_RECONVERT:
		reconvert(e);
		break;
	case CMD_CONVERT_NEXT:
		move_candidate(e, 1);
		break;
	case CMD_CONVERT_PREV:
		move_candidate(e, -1);
		break;
	case CMD_SELECT_SUGGESTION:
		select_suggestion(e);
		break;
	case CMD_COMMIT_FIRST_SUGGESTION:
		select_suggestion(e);
		commit_all(e);
		break;
	case CMD_NEXT_COLUMN:
		move_column(e, 1);
		break;
	case CMD_PREV_COLUMN:
		move_column(e, -1);
		break;
	case CMD_FOCUS_LEFT:
		move_focus(e, e->focus - 1);
		break;
	case CMD_FOCUS_RIGHT:
		move_focus(e, e->focus + 1);
		break;
	case CMD_FOCUS_FIRST:
		move_focus(e, 0);
		break;
	case CMD_FOCUS_LAST:
		move_focus(e, e->num_segs - 1);
		break;
	case CMD_SHRINK_SEGMENT:
		resize_segment(e, -1);
		break;
	case CMD_EXPAND_SEGMENT:
		resize_segment(e, 1);
		break;
	case CMD_SWITCH_KANA_TYPE:
		switch_kana_type(e);
		break;
	case CMD_TO_HIRAGANA:
	case CMD_TO_KATAKANA:
	case CMD_TO_HALFWIDTH:
	case CMD_TO_FULL_ALPHANUMERIC:
	case CMD_TO_HALF_ALPHANUMERIC:
		select_transliteration(e, command);
		break;
	}
}

/* Selects a candidate in the column of the selected one by its number */
static void
select_by_number(struct engine *e, int number)
{
	struct segment *seg = &e->segs[e->focus];
	int index = seg->selected / CANDIDATES_PER_COLUMN * CANDIDATES_PER_COLUMN + number - 1;
	if (index < seg->num_candidates) {
		seg->selected = index;
		e->view = VIEW_HIDDEN;
	}
}

static bool
handle_key(struct engine *e, xkb_keysym_t sym, uint32_t modifiers)
{
	enum state state = current_state(e);
	enum command command = keymap_find(e->keymap, state, sym, modifiers);
	if (command != CMD_NONE) {
		run_command(e, command);
		return true;
	}

	if (state == STATE_OFF) {
		return false;
	}
	bool printable = sym > XKB_KEY_space && sym <= XKB_KEY_asciitilde;
	if (!printable || (modifiers & (MOD_CTRL | MOD_ALT))) {
		/*
		 * The key goes to the application, which may move the focus,
		 * e.g. by Tab, so the composition is committed before it.
		 */
		commit_all(e);
		return false;
	}
	if (e->view != VIEW_HIDDEN && sym >= XKB_KEY_1 && sym <= XKB_KEY_9) {
		select_by_number(e, sym - XKB_KEY_0);
		return true;
	}
	if (e->num_segs > 0) {
		commit_all(e);
	}
	composer_input(&e->composer, sym);
	return true;
}

bool
engine_key(struct engine *e, xkb_keysym_t sym, uint32_t modifiers)
{
	bool handled = handle_key(e, sym, modifiers);
	if (composer_is_empty(&e->composer)) {
		/* It may have been deleted by Backspace, etc. */
		engine_reset(e);
	}
	if (e->num_segs == 0) {
		update_suggestions(e);
	}
	return handled;
}

void
engine_toggle(struct engine *e)
{
	run_command(e, e->enabled ? CMD_IME_OFF : CMD_IME_ON);
}

void
engine_preedit(const struct engine *e, struct preedit *preedit)
{
	*preedit = (struct preedit){0};
	if (e->num_segs == 0) {
		composer_preedit(&e->composer, preedit->text, sizeof(preedit->text), &preedit->cursor);
		return;
	}
	for (int i = 0; i < e->num_segs; i++) {
		const struct segment *seg = &e->segs[i];
		if (i == e->focus) {
			preedit->focus_begin = strlen(preedit->text);
		}
		str_append(preedit->text, sizeof(preedit->text), segment_candidate(seg, seg->selected));
		if (i == e->focus) {
			preedit->focus_end = strlen(preedit->text);
		}
	}
	preedit->cursor = preedit->focus_begin;
}

const struct segment *
engine_candidates(const struct engine *e)
{
	if (e->num_segs == 0) {
		return e->num_suggestions > 0 ? &e->segs[0] : NULL;
	}
	return e->view != VIEW_HIDDEN ? &e->segs[e->focus] : NULL;
}

const char *
engine_mode_label(const struct engine *e)
{
	static const char *const labels[] = {
		[MODE_HIRAGANA] = "あ",
		[MODE_KATAKANA] = "ア",
		[MODE_HALF_KATAKANA] = "_ｱ",
		[MODE_ALPHANUMERIC] = "_A",
	};
	return e->enabled ? labels[e->composer.mode] : "A";
}
