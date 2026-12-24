#ifndef WAYJP_HISTORY_H
#define WAYJP_HISTORY_H

#include <stdbool.h>
#include <stdio.h>
#include "converter.h"

/* Older entries are dropped when loading */
#define HISTORY_MAX 10000

struct history_entry {
	char *reading;
	char *surface;
};

/*
 * Unique conversions made by the user, the least recent first. The file is a
 * log of lines of "reading<TAB>surface", to which new ones are appended.
 */
struct history {
	FILE *file;
	struct history_entry *entries;
	int num_entries;
	int cap;
};

/*
 * Loads $XDG_STATE_HOME/wayjp/<name>, creating it if missing. Returns false
 * with errno set if it cannot be opened.
 */
bool history_init(struct history *history, const char *name);
/* Adds a conversion, or makes it the latest one if it is already there. */
void history_add(struct history *history, const char *reading, const char *surface);
/* Moves previous conversions of the reading to the top of candidates, latest first. */
void history_promote(const struct history *history, const char *reading, struct segment *seg);

#endif
