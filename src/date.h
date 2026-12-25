#ifndef WAYJP_DATE_H
#define WAYJP_DATE_H

#include <stddef.h>
#include "texts.h"

#define DATE_FORMATS_MAX 8

/* Formats for strftime() set by the user, offered before the default ones */
struct date_formats {
	struct texts date;      /* for "きょう" etc. */
	struct texts datetime;  /* for "にちじ" and "なう" */
};

/*
 * Finds the date or time that reading[0..len) means now, e.g. "きょう" or
 * "いま". There are no texts if it does not mean any.
 */
void date_find(struct texts *dates, const struct date_formats *formats,
	const char *reading, size_t len);

/*
 * Adds the dates and times that 2 to 4 digits may mean, e.g. "12/25" and
 * "12:25" for "1225".
 */
void date_from_digits(struct texts *dates, const char *digits);

#endif
