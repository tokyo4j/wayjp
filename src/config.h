#ifndef WAYJP_CONFIG_H
#define WAYJP_CONFIG_H

#include <stdbool.h>
#include "date.h"
#include "dict.h"
#include "keymap.h"

struct config {
	char font[256];  /* of the popup, as a Pango font description */
	struct date_formats date_formats;
	struct keymap keymap;
};

/*
 * Loads $XDG_CONFIG_HOME/wayjp/config, if it exists. Its lines are as follows,
 * and those starting with '#' are comments:
 *
 *   font Sans 12
 *   word <reading in hiragana> <surface>
 *   date-format %Y.%m.%d
 *   datetime-format %Y-%m-%dT%H:%M:%S
 *   bind <states> <key> <command>
 *
 * Bindings are added to the default ones, as described in keymap_bind(). Words
 * are loaded into the user table of dict, and treated as nouns. Date
 * formats are those of strftime(), and up to DATE_FORMATS_MAX of each are used.
 * Returns false with errno set if the file cannot be read.
 */
bool config_init(struct config *config, struct dict *dict);

#endif
