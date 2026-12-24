#ifndef WAYJP_HISTORY_H
#define WAYJP_HISTORY_H

#include <stdbool.h>
#include <stdio.h>
#include "converter.h"

struct history_entry {
	char *reading;
	char *surface;
};

/*
 * Candidates picked by the user, oldest first. The file is a log of lines of
 * "reading<TAB>surface", to which new picks are appended.
 */
struct history {
	FILE *file;
	struct history_entry *entries;
	int num_entries;
	int cap;
};

/*
 * Loads $XDG_STATE_HOME/wayjp/history.tsv, creating it if missing. Returns
 * false with errno set if it cannot be opened.
 */
bool history_init(struct history *history);
void history_add(struct history *history, const char *reading, const char *surface);
/* Moves previous picks for the reading to the top of candidates, latest first. */
void history_promote(const struct history *history, const char *reading, struct segment *seg);

#endif
