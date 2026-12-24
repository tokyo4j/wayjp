#include <assert.h>
#include <fcntl.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include "history.h"
#include "kana.h"

static void
add_entry(struct history *history, const char *reading, const char *surface)
{
	if (history->num_entries == history->cap) {
		history->cap = history->cap ? history->cap * 2 : 256;
		history->entries = realloc(history->entries, history->cap * sizeof(*history->entries));
	}
	history->entries[history->num_entries++] = (struct history_entry){
		.reading = strdup(reading),
		.surface = strdup(surface),
	};
}

/* Opens the history file for reading and appending, readable only by the user */
static FILE *
open_file(void)
{
	char path[PATH_MAX] = "";
	const char *state_home = getenv("XDG_STATE_HOME");
	if (state_home && state_home[0] != '\0') {
		str_append(path, sizeof(path), state_home);
	} else {
		const char *home = getenv("HOME");
		assert(home);
		str_append(path, sizeof(path), home);
		str_append(path, sizeof(path), "/.local");
		mkdir(path, 0700);
		str_append(path, sizeof(path), "/state");
	}
	mkdir(path, 0700);
	str_append(path, sizeof(path), "/wayjp");
	mkdir(path, 0700);
	str_append(path, sizeof(path), "/history.tsv");

	int fd = open(path, O_RDWR | O_APPEND | O_CREAT | O_CLOEXEC, 0600);
	return fd >= 0 ? fdopen(fd, "a+") : NULL;
}

bool
history_init(struct history *history)
{
	*history = (struct history){.file = open_file()};
	if (!history->file) {
		return false;
	}

	char *line = NULL;
	size_t size = 0;
	while (getline(&line, &size, history->file) >= 0) {
		line[strcspn(line, "\n")] = '\0';
		char *tab = strchr(line, '\t');
		if (tab) {
			*tab = '\0';
			add_entry(history, line, tab + 1);
		}
	}
	free(line);
	return true;
}

void
history_add(struct history *history, const char *reading, const char *surface)
{
	add_entry(history, reading, surface);
	fprintf(history->file, "%s\t%s\n", reading, surface);
	fflush(history->file);
}

void
history_promote(const struct history *history, const char *reading, struct segment *seg)
{
	for (int i = 0; i < history->num_entries; i++) {
		const struct history_entry *entry = &history->entries[i];
		if (!strcmp(entry->reading, reading)) {
			segment_promote_candidate(seg, entry->surface);
		}
	}
}
