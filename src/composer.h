#ifndef WAYJP_COMPOSER_H
#define WAYJP_COMPOSER_H

#include <stdbool.h>
#include <stddef.h>

#define COMPOSER_MAX 64  /* in characters */
/* Size of buffers for text typed or converted */
#define TEXT_MAX 4096

/* A character of the composition and the keys typed to produce it */
struct chunk {
	char kana[8];  /* or a halfwidth character if typed as Latin */
	char raw[8];  /* may be empty, e.g. for "ゃ" in "きゃ" (raw "kya" is on "き") */
};

/*
 * Composition of romaji input into kana. An uppercase letter starts Latin
 * input, which continues while the cursor is after a Latin character.
 */
struct composer {
	struct chunk chunks[COMPOSER_MAX];
	int len;
	int cursor;       /* chunk index */
	char pending[8];  /* romaji not yet converted, logically at the cursor */
};

void composer_clear(struct composer *c);
bool composer_is_empty(const struct composer *c);
void composer_input(struct composer *c, char ch);
/* Resolves the pending romaji, e.g. "n" into "ん" */
void composer_flush(struct composer *c);
/* Same, but discards romaji that is not a kana yet, e.g. "k" */
void composer_flush_kana(struct composer *c);
void composer_backspace(struct composer *c);
void composer_delete(struct composer *c);
/* Moves the cursor by delta chunks, clamped to the composition */
void composer_move_cursor(struct composer *c, int delta);
/* Removes chunks[0..len) */
void composer_remove_head(struct composer *c, int len);

/* Whether typing more at the end of the composition may turn it into the reading */
bool composer_may_become(const struct composer *c, const char *reading);

/* Concatenations of kana or raw input of chunks[begin..end) */
void composer_kana(const struct composer *c, int begin, int end, char *dst, size_t size);
void composer_raw(const struct composer *c, int begin, int end, char *dst, size_t size);

/* Text to display with the cursor position in bytes */
void composer_preedit(const struct composer *c, char *dst, size_t size, int *cursor);

#endif
