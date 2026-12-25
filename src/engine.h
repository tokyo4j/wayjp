#ifndef WAYJP_ENGINE_H
#define WAYJP_ENGINE_H

#include <stdbool.h>
#include <stdint.h>
#include <xkbcommon/xkbcommon.h>
#include "composer.h"
#include "converter.h"
#include "date.h"
#include "dict.h"
#include "history.h"
#include "keymap.h"
#include "suggestion.h"

/* Those in the column of the selected one are picked by 1-9 */
#define CANDIDATES_PER_COLUMN 9
/* Length of the text before the cursor used as context, in characters */
#define CONTEXT_MAX 16

/* How the candidates of the focused segment are shown */
enum candidate_view {
	VIEW_HIDDEN,
	VIEW_SINGLE_COLUMN,
	/* Once a candidate beyond the first column is selected, until hidden */
	VIEW_MULTI_COLUMN,
};

/* Input method state machine independent of Wayland */
struct engine {
	const struct keymap *keymap;
	const struct dict *dict;
	const struct date_formats *date_formats;
	/* Conversion candidates picked over the top one, which are at the top the next time */
	struct history *picks;
	/* All conversions and suggestions committed, which are suggested */
	struct history *commits;
	bool enabled;
	bool sensitive;  /* set by the caller to not record the history */
	/* The end of the text before the cursor, and the right POS id of its last word */
	char context[CONTEXT_MAX * 4 + 1];
	uint16_t context_rid;
	/* Text selected in the application, or empty if none or too long to reconvert */
	char selection[READING_MAX * 4 + 1];
	/* Text that the composition is reconverted from, or empty if it is typed */
	char original[READING_MAX * 4 + 1];
	struct composer composer;
	/* Converting while num_segs > 0 */
	struct segment segs[READING_MAX];
	int num_segs;
	int focus;
	enum candidate_view view;
	/*
	 * Words suggested for the composition. If any, they are also the
	 * candidates of segs[0], which is converted once one of them is selected.
	 */
	struct suggestion suggestions[SUGGESTIONS_MAX];
	int num_suggestions;
	/* Text to commit, consumed by the caller */
	char commit[TEXT_MAX];
};

struct preedit {
	char text[TEXT_MAX];
	int cursor;  /* in bytes */
	/* Range of the focused segment in bytes; empty if none */
	int focus_begin, focus_end;
};

/*
 * The engine must be zeroed by calloc(), which leaves the memory of unused
 * segments unallocated.
 */
void engine_init(struct engine *e, const struct keymap *keymap, const struct dict *dict,
	const struct date_formats *date_formats, struct history *picks, struct history *commits);
/* Discards the composition */
void engine_reset(struct engine *e);
/*
 * Sets the text in the application without the preedit. The text between the
 * cursor and the anchor (in bytes) is selected.
 */
void engine_set_surrounding_text(struct engine *e, const char *text,
	size_t cursor, size_t anchor);
/*
 * Handles a press of a key other than modifiers.
 * Returns false if the key should be passed to the application. Text to
 * commit may be left in either case.
 */
bool engine_key(struct engine *e, xkb_keysym_t sym, uint32_t modifiers);
/* Turns the IME on or off, leaving text to commit if composing */
void engine_toggle(struct engine *e);
void engine_preedit(const struct engine *e, struct preedit *preedit);
/* The segment whose candidates are shown, or NULL */
const struct segment *engine_candidates(const struct engine *e);
/* Unique label of the input mode, or of the IME being off */
const char *engine_mode_label(const struct engine *e);

#endif
