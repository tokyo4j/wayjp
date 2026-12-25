#ifndef WAYJP_DATE_H
#define WAYJP_DATE_H

#include <stddef.h>
#include "texts.h"

/*
 * Finds the date or time that reading[0..len) means now, e.g. "きょう" or
 * "いま". There are no texts if it does not mean any.
 */
void date_find(struct texts *dates, const char *reading, size_t len);

#endif
