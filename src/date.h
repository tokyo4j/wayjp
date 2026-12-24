#ifndef WAYJP_DATE_H
#define WAYJP_DATE_H

#include <stddef.h>

#define DATE_TEXTS_MAX 5

/* Representations of a date or time, e.g. "2026/12/24" and "2026年12月24日" */
struct date_texts {
	char texts[DATE_TEXTS_MAX][64];
	int num;
};

/*
 * Finds the date or time that reading[0..len) means now, e.g. "きょう" or
 * "いま". There are no texts if it does not mean any.
 */
void date_find(struct date_texts *dates, const char *reading, size_t len);

#endif
