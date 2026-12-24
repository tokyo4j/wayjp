#ifndef WAYJP_ENGINE_H
#define WAYJP_ENGINE_H

#include <stdbool.h>
#include <stdint.h>
#include <xkbcommon/xkbcommon.h>
#include "composer.h"
#include "converter.h"
#include "dict.h"
#include "history.h"
#include "suggestion.h"

#define TEXT_MAX 4096
#define CANDIDATES_PER_PAGE 9

enum engine_modifier {
	ENGINE_SHIFT = 1 << 0,
	ENGINE_CTRL = 1 << 1,
	ENGINE_ALT = 1 << 2,
};

/* Input method state machine independent of Wayland */
struct engine {
	const struct dict *dict;
	/* Conversion candidates picked over the top one, which are at the top the next time */
	struct history *picks;
	/* All conversions and suggestions committed, which are suggested */
	struct history *commits;
	bool enabled;
	bool sensitive;  /* set by the caller to not record the history */
	struct composer composer;
	/* Converting while num_segs > 0 */
	struct segment segs[READING_MAX];
	int num_segs;
	int focus;
	bool show_candidates;
	/*
	 * Words suggested for the composition. If any, they are also the
	 * candidates of segs[0], which is converted once one of them is selected.
	 */
	struct suggestion suggestions[SUGGESTIONS_MAX];
	int num_suggestions;
	/* The composition converted on every key to be one of the suggestions */
	char live_reading[TEXT_MAX];
	char live_surface[TEXT_MAX];
	/* Text to commit, consumed by the caller */
	char commit[TEXT_MAX];
};

struct preedit {
	char text[TEXT_MAX];
	int cursor;  /* in bytes */
	/* Range of the focused segment in bytes; empty if none */
	int focus_begin, focus_end;
};

void engine_init(struct engine *e, const struct dict *dict, struct history *picks,
	struct history *commits);
/* Discards the composition */
void engine_reset(struct engine *e);
/*
 * Handles a press of a key other than modifiers.
 * Returns false if the key should be passed to the application. Text to
 * commit may be left in either case.
 */
bool engine_key(struct engine *e, xkb_keysym_t sym, uint32_t modifiers);
void engine_preedit(const struct engine *e, struct preedit *preedit);
/* The segment whose candidates are shown, or NULL */
const struct segment *engine_candidates(const struct engine *e);

#endif
