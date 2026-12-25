#ifndef WAYJP_COMPOSER_H
#define WAYJP_COMPOSER_H

#include <stdbool.h>
#include <stddef.h>

#define COMPOSER_MAX 64  /* in characters */
/* Size of buffers for text typed or converted */
#define TEXT_MAX 4096

/* Characters that typed keys are composed into */
enum input_mode {
	MODE_HIRAGANA,
	MODE_KATAKANA,
	MODE_HALF_KATAKANA,
	MODE_ALPHANUMERIC,  /* halfwidth */
};

/*
 * A character of the composition and the keys typed to produce it, or the
 * character itself if it is not typed
 */
struct chunk {
	char kana[8];  /* hiragana in any kana mode, or a halfwidth character if typed as Latin */
	char raw[8];  /* may be empty, e.g. for "ゃ" in "きゃ" (raw "kya" is on "き") */
	enum input_mode mode;  /* to display kana in, which is as is for MODE_ALPHANUMERIC */
	bool is_romaji;  /* a letter not yet converted into kana, e.g. "ｋ" (raw "k") */
	bool temporary_latin;
};

/*
 * Composition of romaji input into kana. In the kana modes, an uppercase letter
 * starts temporary Latin input, which continues while the cursor is after a
 * character typed so. Romaji not yet converted is converted together with what is
 * typed right after it, even if they were once apart, e.g. "k" and "a" after
 * deleting "s" between them. Punctuation in numbers is not that of Japanese, e.g.
 * "3.14" is "３．１４" rather than "３。１４", which depends on the characters around
 * it, so chunks keep the Japanese one.
 */
struct composer {
	enum input_mode mode;
	struct chunk chunks[COMPOSER_MAX];
	int len;
	int cursor;       /* chunk index */
};

/* Discards the composition, but keeps the mode */
void composer_clear(struct composer *c);
bool composer_is_empty(const struct composer *c);
/* Changes the mode for characters typed from now on, ending temporary Latin input */
void composer_set_mode(struct composer *c, enum input_mode mode);
void composer_input(struct composer *c, char ch);
/* Inserts a space of the given width in any mode */
void composer_insert_space(struct composer *c, bool fullwidth);
/* Replaces the composition with a reading that is not typed, displayed as is in any mode */
void composer_set_reading(struct composer *c, const char *reading);
/*
 * Returns the beginning of the pending romaji, which is what may become a kana
 * by typing more at the end of the composition. It is the end if there is none.
 */
int composer_pending_begin(const struct composer *c);
/* Resolves the pending romaji, e.g. "n" into "ん", and moves the cursor to the end */
void composer_flush(struct composer *c);
/* Same, but discards pending romaji that is not a kana yet, e.g. "k" */
void composer_flush_kana(struct composer *c);
void composer_backspace(struct composer *c);
void composer_delete(struct composer *c);
/* Moves the cursor by delta chunks, clamped to the composition */
void composer_move_cursor(struct composer *c, int delta);
/* Removes chunks[0..len) */
void composer_remove_head(struct composer *c, int len);

/* Whether typing more at the end of the composition may turn it into the reading */
bool composer_may_become(const struct composer *c, const char *reading);

/* Concatenations of kana, displayed text or raw input of chunks[begin..end) */
void composer_kana(const struct composer *c, int begin, int end, char *dst, size_t size);
void composer_text(const struct composer *c, int begin, int end, char *dst, size_t size);
void composer_raw(const struct composer *c, int begin, int end, char *dst, size_t size);

/* Text to display with the cursor position in bytes */
void composer_preedit(const struct composer *c, char *dst, size_t size, int *cursor);

#endif
