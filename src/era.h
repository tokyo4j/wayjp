#ifndef WAYJP_ERA_H
#define WAYJP_ERA_H

#include "texts.h"

/* Adds a year in Japanese eras, e.g. "平成元" and "昭和64" for 1989. */
void era_from_year(struct texts *texts, int year);

/*
 * Adds the western years that the whole of a reading such as "しょうわ５０ねん"
 * means, which may be multiple as some eras are read the same.
 */
void era_to_year(struct texts *texts, const char *reading);

#endif
