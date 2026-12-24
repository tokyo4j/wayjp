#ifndef WAYJP_CONFIG_H
#define WAYJP_CONFIG_H

#include <stdbool.h>
#include "dict.h"
#include "keymap.h"

struct config {
	char font[256];  /* of the popup, as a Pango font description */
	struct keymap keymap;
};

/*
 * Loads $XDG_CONFIG_HOME/wayjp/config, if it exists. Its lines are as follows,
 * and those starting with '#' are comments:
 *
 *   font Sans 12
 *   word <reading in hiragana> <surface>
 *   bind <states> <key> <command>
 *
 * Bindings are added to the default ones, as described in keymap_bind(). Words
 * are loaded into the user table of dict, and treated as nouns. Returns false
 * with errno set if the file cannot be read.
 */
bool config_init(struct config *config, struct dict *dict);

#endif
