#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include "date.h"

/* The year before the first year of Reiwa, which covers all dates near now */
#define REIWA_OFFSET 2018

enum date_type {
	DATE_YEAR,
	DATE_MONTH,
	DATE_DAY,
	DATE_WEEKDAY,
	DATE_TIME,
	DATE_DAY_AND_TIME,
};

struct date_word {
	const char *reading;
	enum date_type type;
	int value;  /* difference from now, or days since Sunday for DATE_WEEKDAY */
};

/* From mozc's src/rewriter/date_rewriter.cc (license: data/mozc/LICENSE) */
static const struct date_word date_words[] = {
	{"きょう", DATE_DAY, 0},
	{"あした", DATE_DAY, 1}, {"あす", DATE_DAY, 1},
	{"さくじつ", DATE_DAY, -1}, {"きのう", DATE_DAY, -1},
	{"おととい", DATE_DAY, -2}, {"おとつい", DATE_DAY, -2},
	{"いっさくじつ", DATE_DAY, -2}, {"さきおととい", DATE_DAY, -3},
	{"あさって", DATE_DAY, 2}, {"みょうごにち", DATE_DAY, 2},
	{"しあさって", DATE_DAY, 3},

	{"にちようび", DATE_WEEKDAY, 0}, {"にちよう", DATE_WEEKDAY, 0},
	{"げつようび", DATE_WEEKDAY, 1}, {"げつよう", DATE_WEEKDAY, 1},
	{"かようび", DATE_WEEKDAY, 2}, {"かよう", DATE_WEEKDAY, 2},
	{"すいようび", DATE_WEEKDAY, 3}, {"すいよう", DATE_WEEKDAY, 3},
	{"もくようび", DATE_WEEKDAY, 4}, {"もくよう", DATE_WEEKDAY, 4},
	{"きんようび", DATE_WEEKDAY, 5}, {"きんよう", DATE_WEEKDAY, 5},
	{"どようび", DATE_WEEKDAY, 6}, {"どよう", DATE_WEEKDAY, 6},

	{"ことし", DATE_YEAR, 0},
	{"らいねん", DATE_YEAR, 1}, {"さらいねん", DATE_YEAR, 2},
	{"さくねん", DATE_YEAR, -1}, {"きょねん", DATE_YEAR, -1},
	{"おととし", DATE_YEAR, -2},

	{"こんげつ", DATE_MONTH, 0},
	{"らいげつ", DATE_MONTH, 1}, {"さらいげつ", DATE_MONTH, 2},
	{"せんげつ", DATE_MONTH, -1}, {"せんせんげつ", DATE_MONTH, -2},

	{"いま", DATE_TIME, 0}, {"じこく", DATE_TIME, 0},
	{"にちじ", DATE_DAY_AND_TIME, 0}, {"なう", DATE_DAY_AND_TIME, 0},
};

__attribute__((format(printf, 2, 3)))
static void
add_text(struct date_texts *dates, const char *format, ...)
{
	assert(dates->num < DATE_TEXTS_MAX);
	va_list args;
	va_start(args, format);
	vsnprintf(dates->texts[dates->num++], sizeof(dates->texts[0]), format, args);
	va_end(args);
}

static void
add_day(struct date_texts *dates, const struct tm *tm)
{
	static const char *const weekdays[] = {"日", "月", "火", "水", "木", "金", "土"};
	int year = tm->tm_year + 1900, month = tm->tm_mon + 1, day = tm->tm_mday;
	add_text(dates, "%d/%02d/%02d", year, month, day);
	add_text(dates, "%d-%02d-%02d", year, month, day);
	add_text(dates, "%d年%d月%d日", year, month, day);
	add_text(dates, "令和%d年%d月%d日", year - REIWA_OFFSET, month, day);
	add_text(dates, "%s曜日", weekdays[tm->tm_wday]);
}

static void
add_time(struct date_texts *dates, const struct tm *tm)
{
	int hour = tm->tm_hour, minute = tm->tm_min;
	const char *half_day = hour < 12 ? "午前" : "午後";
	add_text(dates, "%d:%02d", hour, minute);
	add_text(dates, "%d時%02d分", hour, minute);
	if (minute == 30) {
		add_text(dates, "%d時半", hour);
	}
	add_text(dates, "%s%d時%d分", half_day, hour % 12, minute);
	if (minute == 30) {
		add_text(dates, "%s%d時半", half_day, hour % 12);
	}
}

static void
move_day(struct tm *tm, int days)
{
	tm->tm_mday += days;
	/* Noon exists in any day, unlike midnight when daylight saving time starts */
	tm->tm_hour = 12;
	tm->tm_isdst = -1;
	mktime(tm);
}

void
date_find(struct date_texts *dates, const char *reading, size_t len)
{
	dates->num = 0;
	const struct date_word *word = NULL;
	for (size_t i = 0; i < sizeof(date_words) / sizeof(date_words[0]); i++) {
		if (strlen(date_words[i].reading) == len
				&& !memcmp(date_words[i].reading, reading, len)) {
			word = &date_words[i];
		}
	}
	if (!word) {
		return;
	}

	time_t now = time(NULL);
	struct tm tm;
	localtime_r(&now, &tm);
	switch (word->type) {
	case DATE_YEAR: {
		int year = tm.tm_year + 1900 + word->value;
		add_text(dates, "%d", year);
		add_text(dates, "%d年", year);
		add_text(dates, "令和%d年", year - REIWA_OFFSET);
		break;
	}
	case DATE_MONTH: {
		int month = (tm.tm_mon + word->value + 12) % 12 + 1;
		add_text(dates, "%d", month);
		add_text(dates, "%d月", month);
		break;
	}
	case DATE_DAY:
		move_day(&tm, word->value);
		add_day(dates, &tm);
		break;
	case DATE_WEEKDAY:
		/* The next one, or today */
		move_day(&tm, (word->value - tm.tm_wday + 7) % 7);
		add_day(dates, &tm);
		break;
	case DATE_TIME:
		add_time(dates, &tm);
		break;
	case DATE_DAY_AND_TIME:
		add_text(dates, "%d/%02d/%02d %d:%02d", tm.tm_year + 1900, tm.tm_mon + 1,
			tm.tm_mday, tm.tm_hour, tm.tm_min);
		break;
	}
}
