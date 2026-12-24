#ifndef WAYJP_USER_DICT_H
#define WAYJP_USER_DICT_H

#include <stdbool.h>
#include "dict.h"

/*
 * Loads $XDG_CONFIG_HOME/wayjp/dictionary.tsv, if it exists, into the user
 * table of dict. Its lines are "reading<TAB>surface" with the reading in
 * hiragana, and those starting with '#' are comments. All words are treated
 * as nouns. Returns false with errno set if the file cannot be read.
 */
bool user_dict_init(struct dict *dict);

#endif
