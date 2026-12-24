#ifndef WAYJP_KEYMAP_H
#define WAYJP_KEYMAP_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <xkbcommon/xkbcommon.h>

/* States of the engine, as bits so that a binding can be for several of them */
enum state {
	STATE_OFF = 1 << 0,
	STATE_PRECOMPOSITION = 1 << 1,  /* enabled with empty composition */
	STATE_COMPOSITION = 1 << 2,
	/* Composition with suggestions, which inherits its bindings */
	STATE_SUGGESTION = 1 << 3,
	STATE_CONVERSION = 1 << 4,
	/* Conversion with multiple columns of candidates, which inherits its bindings */
	STATE_MULTI_COLUMN = 1 << 5,
};

enum modifier {
	MOD_SHIFT = 1 << 0,
	MOD_CTRL = 1 << 1,
	MOD_ALT = 1 << 2,
};

enum command {
	CMD_NONE,
	CMD_IME_ON,
	CMD_IME_OFF,
	/* These also turn on the IME */
	CMD_MODE_HIRAGANA,
	CMD_MODE_KATAKANA,
	CMD_SWITCH_KANA_MODE,
	CMD_TOGGLE_ALPHANUMERIC,
	CMD_INSERT_SPACE,
	CMD_INSERT_ALTERNATE_SPACE,
	CMD_INSERT_FULL_SPACE,
	CMD_INSERT_HALF_SPACE,
	CMD_BACKSPACE,
	CMD_DELETE,
	CMD_MOVE_LEFT,
	CMD_MOVE_RIGHT,
	CMD_MOVE_BEGINNING,
	CMD_MOVE_END,
	CMD_COMMIT,
	CMD_COMMIT_FIRST_SEGMENT,
	CMD_CANCEL,
	CMD_CANCEL_CONVERSION,
	CMD_CONVERT,
	CMD_CONVERT_OR_SPACE,
	CMD_RECONVERT,
	CMD_CONVERT_NEXT,
	CMD_CONVERT_PREV,
	CMD_SELECT_SUGGESTION,
	CMD_COMMIT_FIRST_SUGGESTION,
	CMD_NEXT_COLUMN,
	CMD_PREV_COLUMN,
	CMD_FOCUS_LEFT,
	CMD_FOCUS_RIGHT,
	CMD_FOCUS_FIRST,
	CMD_FOCUS_LAST,
	CMD_SHRINK_SEGMENT,
	CMD_EXPAND_SEGMENT,
	CMD_SWITCH_KANA_TYPE,
	/* Transliterations, in the order of F6-F10 */
	CMD_TO_HIRAGANA,
	CMD_TO_KATAKANA,
	CMD_TO_HALFWIDTH,
	CMD_TO_FULL_ALPHANUMERIC,
	CMD_TO_HALF_ALPHANUMERIC,
};

struct binding {
	uint32_t states;
	uint32_t modifiers;
	xkb_keysym_t sym;  /* a lowercase letter or Tab even with Shift */
	enum command command;
};

struct keymap {
	/* Later ones take precedence */
	struct binding *bindings;
	size_t num_bindings;
};

/* Initializes the keymap with the default bindings */
void keymap_init(struct keymap *keymap);
/*
 * Binds a key such as "Ctrl+Shift+space" to the command of the name in the
 * comma-separated states. The strings are parsed in place. Returns false if
 * any of them is invalid, or the command is not available in all the states.
 */
bool keymap_bind(struct keymap *keymap, char *state_names, char *key,
	const char *command_name);
enum command keymap_find(const struct keymap *keymap, enum state state,
	xkb_keysym_t sym, uint32_t mods);

#endif
