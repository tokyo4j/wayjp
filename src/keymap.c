#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "keymap.h"

#define ARRAY_SIZE(array) (sizeof(array) / sizeof((array)[0]))

static const struct {
	const char *name;
	enum state state;
} states[] = {
	{"off", STATE_OFF},
	{"precomposition", STATE_PRECOMPOSITION},
	{"composition", STATE_COMPOSITION},
	{"suggestion", STATE_SUGGESTION},
	{"conversion", STATE_CONVERSION},
	{"multi-column", STATE_MULTI_COLUMN},
};

static const struct {
	const char *name;
	enum modifier modifier;
} modifiers[] = {
	{"Shift", MOD_SHIFT},
	{"Ctrl", MOD_CTRL},
	{"Alt", MOD_ALT},
};

#define TYPING (STATE_COMPOSITION | STATE_SUGGESTION)
#define CONVERTING (STATE_CONVERSION | STATE_MULTI_COLUMN)
#define ANY (STATE_OFF | STATE_PRECOMPOSITION | TYPING | CONVERTING)

static const struct {
	const char *name;
	uint32_t states;  /* where the engine can run it */
} commands[] = {
	[CMD_NONE] = {"none", ANY},
	[CMD_IME_ON] = {"ime-on", ANY},
	[CMD_IME_OFF] = {"ime-off", ANY},
	[CMD_MODE_HIRAGANA] = {"mode-hiragana", ANY},
	[CMD_MODE_KATAKANA] = {"mode-katakana", ANY},
	[CMD_SWITCH_KANA_MODE] = {"switch-kana-mode", ANY},
	[CMD_TOGGLE_ALPHANUMERIC] = {"toggle-alphanumeric", ANY},
	[CMD_INSERT_SPACE] = {"insert-space", STATE_PRECOMPOSITION},
	[CMD_INSERT_HALF_SPACE] = {"insert-half-space", STATE_PRECOMPOSITION},
	[CMD_BACKSPACE] = {"backspace", TYPING},
	[CMD_DELETE] = {"delete", TYPING},
	[CMD_MOVE_LEFT] = {"move-left", TYPING},
	[CMD_MOVE_RIGHT] = {"move-right", TYPING},
	[CMD_MOVE_BEGINNING] = {"move-beginning", TYPING},
	[CMD_MOVE_END] = {"move-end", TYPING},
	[CMD_COMMIT] = {"commit", TYPING | CONVERTING},
	[CMD_COMMIT_FIRST_SEGMENT] = {"commit-first-segment", CONVERTING},
	[CMD_CANCEL] = {"cancel", TYPING | CONVERTING},
	[CMD_CANCEL_CONVERSION] = {"cancel-conversion", CONVERTING},
	[CMD_CONVERT] = {"convert", TYPING},
	[CMD_CONVERT_OR_SPACE] = {"convert-or-space", TYPING},
	[CMD_RECONVERT] = {"reconvert", STATE_PRECOMPOSITION},
	[CMD_CONVERT_NEXT] = {"convert-next", CONVERTING},
	[CMD_CONVERT_PREV] = {"convert-prev", CONVERTING},
	[CMD_SELECT_SUGGESTION] = {"select-suggestion", STATE_SUGGESTION},
	[CMD_COMMIT_FIRST_SUGGESTION] = {"commit-first-suggestion", STATE_SUGGESTION},
	[CMD_NEXT_COLUMN] = {"next-column", CONVERTING},
	[CMD_PREV_COLUMN] = {"prev-column", CONVERTING},
	[CMD_FOCUS_LEFT] = {"focus-left", CONVERTING},
	[CMD_FOCUS_RIGHT] = {"focus-right", CONVERTING},
	[CMD_FOCUS_FIRST] = {"focus-first", CONVERTING},
	[CMD_FOCUS_LAST] = {"focus-last", CONVERTING},
	[CMD_SHRINK_SEGMENT] = {"shrink-segment", CONVERTING},
	[CMD_EXPAND_SEGMENT] = {"expand-segment", CONVERTING},
	[CMD_TO_HIRAGANA] = {"to-hiragana", TYPING | CONVERTING},
	[CMD_TO_KATAKANA] = {"to-katakana", TYPING | CONVERTING},
	[CMD_TO_HALFWIDTH] = {"to-halfwidth", TYPING | CONVERTING},
	[CMD_TO_FULL_ALPHANUMERIC] = {"to-full-alphanumeric", TYPING | CONVERTING},
	[CMD_TO_HALF_ALPHANUMERIC] = {"to-half-alphanumeric", TYPING | CONVERTING},
};

#undef TYPING
#undef CONVERTING
#undef ANY

#define S MOD_SHIFT
#define C MOD_CTRL
#define A MOD_ALT

/* A subset of mozc's src/data/keymap/ms-ime.tsv (license: data/mozc/LICENSE) */
static const struct binding default_bindings[] = {
	{STATE_OFF, 0, XKB_KEY_Zenkaku_Hankaku, CMD_IME_ON},
	{STATE_OFF, 0, XKB_KEY_Kanji, CMD_IME_ON},
	{STATE_OFF, 0, XKB_KEY_Hiragana_Katakana, CMD_MODE_HIRAGANA},
	{STATE_OFF, 0, XKB_KEY_Hiragana, CMD_MODE_HIRAGANA},
	{STATE_OFF, S, XKB_KEY_Hiragana_Katakana, CMD_MODE_KATAKANA},
	{STATE_OFF, 0, XKB_KEY_Katakana, CMD_MODE_KATAKANA},
	{STATE_OFF, 0, XKB_KEY_Eisu_toggle, CMD_IME_ON},
	{STATE_OFF, A, XKB_KEY_grave, CMD_IME_ON},

	{STATE_PRECOMPOSITION, 0, XKB_KEY_Zenkaku_Hankaku, CMD_IME_OFF},
	{STATE_PRECOMPOSITION, 0, XKB_KEY_Kanji, CMD_IME_OFF},
	{STATE_PRECOMPOSITION, A, XKB_KEY_grave, CMD_IME_OFF},
	{STATE_PRECOMPOSITION, 0, XKB_KEY_Hiragana_Katakana, CMD_MODE_HIRAGANA},
	{STATE_PRECOMPOSITION, 0, XKB_KEY_Hiragana, CMD_MODE_HIRAGANA},
	{STATE_PRECOMPOSITION, S, XKB_KEY_Hiragana_Katakana, CMD_MODE_KATAKANA},
	{STATE_PRECOMPOSITION, 0, XKB_KEY_Katakana, CMD_MODE_KATAKANA},
	{STATE_PRECOMPOSITION, 0, XKB_KEY_Eisu_toggle, CMD_TOGGLE_ALPHANUMERIC},
	{STATE_PRECOMPOSITION, 0, XKB_KEY_Muhenkan, CMD_SWITCH_KANA_MODE},
	{STATE_PRECOMPOSITION, S, XKB_KEY_Muhenkan, CMD_TOGGLE_ALPHANUMERIC},
	{STATE_PRECOMPOSITION, 0, XKB_KEY_Henkan, CMD_RECONVERT},
	{STATE_PRECOMPOSITION, 0, XKB_KEY_space, CMD_INSERT_SPACE},
	{STATE_PRECOMPOSITION, C | S, XKB_KEY_space, CMD_INSERT_SPACE},
	{STATE_PRECOMPOSITION, S, XKB_KEY_space, CMD_INSERT_HALF_SPACE},

	{STATE_COMPOSITION, 0, XKB_KEY_Zenkaku_Hankaku, CMD_IME_OFF},
	{STATE_COMPOSITION, 0, XKB_KEY_Kanji, CMD_IME_OFF},
	{STATE_COMPOSITION, A, XKB_KEY_grave, CMD_IME_OFF},
	{STATE_COMPOSITION, 0, XKB_KEY_Hiragana_Katakana, CMD_MODE_HIRAGANA},
	{STATE_COMPOSITION, 0, XKB_KEY_Hiragana, CMD_MODE_HIRAGANA},
	{STATE_COMPOSITION, S, XKB_KEY_Hiragana_Katakana, CMD_MODE_KATAKANA},
	{STATE_COMPOSITION, 0, XKB_KEY_Katakana, CMD_MODE_KATAKANA},
	{STATE_COMPOSITION, 0, XKB_KEY_Eisu_toggle, CMD_TOGGLE_ALPHANUMERIC},
	{STATE_COMPOSITION, 0, XKB_KEY_BackSpace, CMD_BACKSPACE},
	{STATE_COMPOSITION, S, XKB_KEY_BackSpace, CMD_BACKSPACE},
	{STATE_COMPOSITION, C, XKB_KEY_BackSpace, CMD_BACKSPACE},
	{STATE_COMPOSITION, C, XKB_KEY_h, CMD_BACKSPACE},
	{STATE_COMPOSITION, 0, XKB_KEY_Delete, CMD_DELETE},
	{STATE_COMPOSITION, C, XKB_KEY_g, CMD_DELETE},
	{STATE_COMPOSITION, 0, XKB_KEY_Left, CMD_MOVE_LEFT},
	{STATE_COMPOSITION, S, XKB_KEY_Left, CMD_MOVE_LEFT},
	{STATE_COMPOSITION, C, XKB_KEY_k, CMD_MOVE_LEFT},
	{STATE_COMPOSITION, C, XKB_KEY_s, CMD_MOVE_LEFT},
	{STATE_COMPOSITION, 0, XKB_KEY_Right, CMD_MOVE_RIGHT},
	{STATE_COMPOSITION, S, XKB_KEY_Right, CMD_MOVE_RIGHT},
	{STATE_COMPOSITION, C, XKB_KEY_l, CMD_MOVE_RIGHT},
	{STATE_COMPOSITION, C, XKB_KEY_d, CMD_MOVE_RIGHT},
	{STATE_COMPOSITION, 0, XKB_KEY_Home, CMD_MOVE_BEGINNING},
	{STATE_COMPOSITION, C, XKB_KEY_a, CMD_MOVE_BEGINNING},
	{STATE_COMPOSITION, C, XKB_KEY_e, CMD_MOVE_BEGINNING},
	{STATE_COMPOSITION, C, XKB_KEY_Left, CMD_MOVE_BEGINNING},
	{STATE_COMPOSITION, C, XKB_KEY_Up, CMD_MOVE_BEGINNING},
	{STATE_COMPOSITION, 0, XKB_KEY_End, CMD_MOVE_END},
	{STATE_COMPOSITION, 0, XKB_KEY_Down, CMD_MOVE_END},
	{STATE_COMPOSITION, C, XKB_KEY_f, CMD_MOVE_END},
	{STATE_COMPOSITION, C, XKB_KEY_n, CMD_MOVE_END},
	{STATE_COMPOSITION, C, XKB_KEY_x, CMD_MOVE_END},
	{STATE_COMPOSITION, C, XKB_KEY_Right, CMD_MOVE_END},
	{STATE_COMPOSITION, C, XKB_KEY_Down, CMD_MOVE_END},
	{STATE_COMPOSITION, 0, XKB_KEY_Return, CMD_COMMIT},
	{STATE_COMPOSITION, 0, XKB_KEY_KP_Enter, CMD_COMMIT},
	{STATE_COMPOSITION, C, XKB_KEY_Return, CMD_COMMIT},
	{STATE_COMPOSITION, C, XKB_KEY_m, CMD_COMMIT},
	{STATE_COMPOSITION, 0, XKB_KEY_Escape, CMD_CANCEL},
	{STATE_COMPOSITION, S, XKB_KEY_Escape, CMD_CANCEL},
	{STATE_COMPOSITION, C, XKB_KEY_z, CMD_CANCEL},
	{STATE_COMPOSITION, 0, XKB_KEY_space, CMD_CONVERT_OR_SPACE},
	{STATE_COMPOSITION, S, XKB_KEY_space, CMD_CONVERT_OR_SPACE},
	{STATE_COMPOSITION, 0, XKB_KEY_Henkan, CMD_CONVERT},
	{STATE_COMPOSITION, 0, XKB_KEY_F6, CMD_TO_HIRAGANA},
	{STATE_COMPOSITION, C, XKB_KEY_u, CMD_TO_HIRAGANA},
	{STATE_COMPOSITION, 0, XKB_KEY_F7, CMD_TO_KATAKANA},
	{STATE_COMPOSITION, C, XKB_KEY_i, CMD_TO_KATAKANA},
	{STATE_COMPOSITION, 0, XKB_KEY_F8, CMD_TO_HALFWIDTH},
	{STATE_COMPOSITION, C, XKB_KEY_o, CMD_TO_HALFWIDTH},
	{STATE_COMPOSITION, 0, XKB_KEY_F9, CMD_TO_FULL_ALPHANUMERIC},
	{STATE_COMPOSITION, C, XKB_KEY_p, CMD_TO_FULL_ALPHANUMERIC},
	{STATE_COMPOSITION, S, XKB_KEY_Muhenkan, CMD_TO_FULL_ALPHANUMERIC},
	{STATE_COMPOSITION, 0, XKB_KEY_F10, CMD_TO_HALF_ALPHANUMERIC},
	{STATE_COMPOSITION, C, XKB_KEY_t, CMD_TO_HALF_ALPHANUMERIC},

	{STATE_SUGGESTION, 0, XKB_KEY_Tab, CMD_SELECT_SUGGESTION},
	{STATE_SUGGESTION, 0, XKB_KEY_Down, CMD_SELECT_SUGGESTION},
	{STATE_SUGGESTION, S, XKB_KEY_Return, CMD_COMMIT_FIRST_SUGGESTION},

	{STATE_CONVERSION, 0, XKB_KEY_Zenkaku_Hankaku, CMD_IME_OFF},
	{STATE_CONVERSION, 0, XKB_KEY_Kanji, CMD_IME_OFF},
	{STATE_CONVERSION, A, XKB_KEY_grave, CMD_IME_OFF},
	{STATE_CONVERSION, 0, XKB_KEY_Hiragana_Katakana, CMD_MODE_HIRAGANA},
	{STATE_CONVERSION, 0, XKB_KEY_Hiragana, CMD_MODE_HIRAGANA},
	{STATE_CONVERSION, S, XKB_KEY_Hiragana_Katakana, CMD_MODE_KATAKANA},
	{STATE_CONVERSION, 0, XKB_KEY_Katakana, CMD_MODE_KATAKANA},
	{STATE_CONVERSION, 0, XKB_KEY_Eisu_toggle, CMD_TOGGLE_ALPHANUMERIC},
	{STATE_CONVERSION, 0, XKB_KEY_BackSpace, CMD_CANCEL_CONVERSION},
	{STATE_CONVERSION, S, XKB_KEY_BackSpace, CMD_CANCEL_CONVERSION},
	{STATE_CONVERSION, C, XKB_KEY_BackSpace, CMD_CANCEL_CONVERSION},
	{STATE_CONVERSION, C, XKB_KEY_h, CMD_CANCEL_CONVERSION},
	{STATE_CONVERSION, 0, XKB_KEY_Delete, CMD_CANCEL_CONVERSION},
	{STATE_CONVERSION, C, XKB_KEY_g, CMD_CANCEL_CONVERSION},
	{STATE_CONVERSION, 0, XKB_KEY_Escape, CMD_CANCEL_CONVERSION},
	{STATE_CONVERSION, S, XKB_KEY_Escape, CMD_CANCEL_CONVERSION},
	{STATE_CONVERSION, C, XKB_KEY_z, CMD_CANCEL_CONVERSION},
	{STATE_CONVERSION, 0, XKB_KEY_Return, CMD_COMMIT},
	{STATE_CONVERSION, 0, XKB_KEY_KP_Enter, CMD_COMMIT},
	{STATE_CONVERSION, C, XKB_KEY_Return, CMD_COMMIT},
	{STATE_CONVERSION, C, XKB_KEY_m, CMD_COMMIT},
	{STATE_CONVERSION, C, XKB_KEY_Down, CMD_COMMIT_FIRST_SEGMENT},
	{STATE_CONVERSION, C, XKB_KEY_n, CMD_COMMIT_FIRST_SEGMENT},
	{STATE_CONVERSION, 0, XKB_KEY_space, CMD_CONVERT_NEXT},
	{STATE_CONVERSION, 0, XKB_KEY_Henkan, CMD_CONVERT_NEXT},
	{STATE_CONVERSION, 0, XKB_KEY_Tab, CMD_CONVERT_NEXT},
	{STATE_CONVERSION, 0, XKB_KEY_Down, CMD_CONVERT_NEXT},
	{STATE_CONVERSION, C, XKB_KEY_x, CMD_CONVERT_NEXT},
	{STATE_CONVERSION, S, XKB_KEY_space, CMD_CONVERT_PREV},
	{STATE_CONVERSION, S, XKB_KEY_Henkan, CMD_CONVERT_PREV},
	{STATE_CONVERSION, S, XKB_KEY_Tab, CMD_CONVERT_PREV},
	{STATE_CONVERSION, 0, XKB_KEY_Up, CMD_CONVERT_PREV},
	{STATE_CONVERSION, C, XKB_KEY_e, CMD_CONVERT_PREV},
	{STATE_CONVERSION, C, XKB_KEY_Up, CMD_CONVERT_PREV},
	{STATE_CONVERSION, 0, XKB_KEY_Page_Down, CMD_NEXT_COLUMN},
	{STATE_CONVERSION, S, XKB_KEY_Down, CMD_NEXT_COLUMN},
	{STATE_CONVERSION, 0, XKB_KEY_Page_Up, CMD_PREV_COLUMN},
	{STATE_CONVERSION, S, XKB_KEY_Up, CMD_PREV_COLUMN},
	{STATE_CONVERSION, 0, XKB_KEY_Left, CMD_FOCUS_LEFT},
	{STATE_CONVERSION, C, XKB_KEY_Left, CMD_FOCUS_LEFT},
	{STATE_CONVERSION, C, XKB_KEY_s, CMD_FOCUS_LEFT},
	{STATE_CONVERSION, 0, XKB_KEY_Right, CMD_FOCUS_RIGHT},
	{STATE_CONVERSION, C, XKB_KEY_Right, CMD_FOCUS_RIGHT},
	{STATE_CONVERSION, C, XKB_KEY_d, CMD_FOCUS_RIGHT},
	{STATE_CONVERSION, 0, XKB_KEY_Home, CMD_FOCUS_FIRST},
	{STATE_CONVERSION, C, XKB_KEY_a, CMD_FOCUS_FIRST},
	{STATE_CONVERSION, 0, XKB_KEY_End, CMD_FOCUS_LAST},
	{STATE_CONVERSION, C, XKB_KEY_f, CMD_FOCUS_LAST},
	{STATE_CONVERSION, S, XKB_KEY_Left, CMD_SHRINK_SEGMENT},
	{STATE_CONVERSION, C, XKB_KEY_k, CMD_SHRINK_SEGMENT},
	{STATE_CONVERSION, S, XKB_KEY_Right, CMD_EXPAND_SEGMENT},
	{STATE_CONVERSION, C, XKB_KEY_l, CMD_EXPAND_SEGMENT},
	{STATE_CONVERSION, 0, XKB_KEY_F6, CMD_TO_HIRAGANA},
	{STATE_CONVERSION, C, XKB_KEY_u, CMD_TO_HIRAGANA},
	{STATE_CONVERSION, 0, XKB_KEY_F7, CMD_TO_KATAKANA},
	{STATE_CONVERSION, C, XKB_KEY_i, CMD_TO_KATAKANA},
	{STATE_CONVERSION, 0, XKB_KEY_F8, CMD_TO_HALFWIDTH},
	{STATE_CONVERSION, C, XKB_KEY_o, CMD_TO_HALFWIDTH},
	{STATE_CONVERSION, 0, XKB_KEY_F9, CMD_TO_FULL_ALPHANUMERIC},
	{STATE_CONVERSION, C, XKB_KEY_p, CMD_TO_FULL_ALPHANUMERIC},
	{STATE_CONVERSION, S, XKB_KEY_Muhenkan, CMD_TO_FULL_ALPHANUMERIC},
	{STATE_CONVERSION, 0, XKB_KEY_F10, CMD_TO_HALF_ALPHANUMERIC},
	{STATE_CONVERSION, C, XKB_KEY_t, CMD_TO_HALF_ALPHANUMERIC},

	{STATE_MULTI_COLUMN, 0, XKB_KEY_Left, CMD_PREV_COLUMN},
	{STATE_MULTI_COLUMN, 0, XKB_KEY_Right, CMD_NEXT_COLUMN},
};

#undef S
#undef C
#undef A

/*
 * Undoes the effect of Shift and Caps Lock on letters and Tab, so that they
 * are bound as e.g. Ctrl+Shift+a and Shift+Tab.
 */
static xkb_keysym_t
normalize_sym(xkb_keysym_t sym)
{
	return sym == XKB_KEY_ISO_Left_Tab ? XKB_KEY_Tab : xkb_keysym_to_lower(sym);
}

void
keymap_init(struct keymap *keymap)
{
	keymap->num_bindings = ARRAY_SIZE(default_bindings);
	keymap->bindings = malloc(sizeof(default_bindings));
	memcpy(keymap->bindings, default_bindings, sizeof(default_bindings));
}

/* Returns 0 if the name is invalid */
static uint32_t
parse_state(const char *name)
{
	for (size_t i = 0; i < ARRAY_SIZE(states); i++) {
		if (!strcmp(states[i].name, name)) {
			return states[i].state;
		}
	}
	return 0;
}

/* Returns 0 if the name is invalid */
static uint32_t
parse_modifier(const char *name)
{
	for (size_t i = 0; i < ARRAY_SIZE(modifiers); i++) {
		if (!strcasecmp(modifiers[i].name, name)) {
			return modifiers[i].modifier;
		}
	}
	return 0;
}

static bool
parse_command(const char *name, enum command *command)
{
	for (size_t i = 0; i < ARRAY_SIZE(commands); i++) {
		if (!strcmp(commands[i].name, name)) {
			*command = i;
			return true;
		}
	}
	return false;
}

bool
keymap_bind(struct keymap *keymap, char *state_names, char *key, const char *command_name)
{
	struct binding binding = {0};
	if (!parse_command(command_name, &binding.command)) {
		return false;
	}

	char *name;
	while ((name = strsep(&state_names, ","))) {
		uint32_t state = parse_state(name);
		if (!(commands[binding.command].states & state)) {
			return false;
		}
		binding.states |= state;
	}

	/* The last name is of the key, and the others are of modifiers */
	while ((name = strsep(&key, "+")) && key) {
		uint32_t modifier = parse_modifier(name);
		if (!modifier) {
			return false;
		}
		binding.modifiers |= modifier;
	}
	xkb_keysym_t sym = xkb_keysym_from_name(name, XKB_KEYSYM_CASE_INSENSITIVE);
	if (sym == XKB_KEY_NoSymbol) {
		return false;
	}
	binding.sym = normalize_sym(sym);

	keymap->bindings = realloc(keymap->bindings,
		(keymap->num_bindings + 1) * sizeof(*keymap->bindings));
	keymap->bindings[keymap->num_bindings++] = binding;
	return true;
}

static enum command
find_in_state(const struct keymap *keymap, enum state state, xkb_keysym_t sym, uint32_t mods)
{
	for (size_t i = keymap->num_bindings; i-- > 0;) {
		const struct binding *b = &keymap->bindings[i];
		if ((b->states & state) && b->modifiers == mods && b->sym == sym) {
			return b->command;
		}
	}
	return CMD_NONE;
}

enum command
keymap_find(const struct keymap *keymap, enum state state, xkb_keysym_t sym, uint32_t mods)
{
	sym = normalize_sym(sym);
	enum command command = find_in_state(keymap, state, sym, mods);
	if (command == CMD_NONE && state == STATE_SUGGESTION) {
		return find_in_state(keymap, STATE_COMPOSITION, sym, mods);
	}
	if (command == CMD_NONE && state == STATE_MULTI_COLUMN) {
		return find_in_state(keymap, STATE_CONVERSION, sym, mods);
	}
	return command;
}
