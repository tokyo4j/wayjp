#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "kana.h"
#include "number.h"

struct part {
	const char *reading;
	const char *kanji;
	uint64_t value;
	bool is_last;  /* only read this way at the end or before a counter */
};

/*
 * Parts of a number below 10000, which are combined in descending order of
 * magnitude.
 */
static const struct part small_parts[] = {
	{"いち", "一", 1, false}, {"いっ", "一", 1, true},
	{"に", "二", 2, false}, {"さん", "三", 3, false},
	{"し", "四", 4, true}, {"よん", "四", 4, false},
	{"よ", "四", 4, true}, {"ご", "五", 5, false},
	{"ろく", "六", 6, false}, {"ろっ", "六", 6, true},
	{"しち", "七", 7, false}, {"なな", "七", 7, false},
	{"はち", "八", 8, false}, {"はっ", "八", 8, true},
	{"く", "九", 9, true}, {"きゅう", "九", 9, false},

	{"じゅう", "十", 10, false}, {"じゅっ", "十", 10, true},
	{"にじゅう", "二十", 20, false}, {"にじゅっ", "二十", 20, true},
	{"さんじゅう", "三十", 30, false}, {"さんじゅっ", "三十", 30, true},
	{"よんじゅう", "四十", 40, false}, {"よんじゅっ", "四十", 40, true},
	{"ごじゅう", "五十", 50, false}, {"ごじゅっ", "五十", 50, true},
	{"ろくじゅう", "六十", 60, false}, {"ろくじゅっ", "六十", 60, true},
	{"しちじゅう", "七十", 70, false}, {"しちじゅっ", "七十", 70, true},
	{"ななじゅう", "七十", 70, false}, {"ななじゅっ", "七十", 70, true},
	{"はちじゅう", "八十", 80, false}, {"はちじゅっ", "八十", 80, true},
	{"きゅうじゅう", "九十", 90, false}, {"きゅうじゅっ", "九十", 90, true},

	{"ひゃく", "百", 100, false}, {"ひゃっ", "百", 100, true},
	{"にひゃく", "二百", 200, false}, {"さんびゃく", "三百", 300, false},
	{"よんひゃく", "四百", 400, false}, {"ごひゃく", "五百", 500, false},
	{"ろっぴゃく", "六百", 600, false}, {"ななひゃく", "七百", 700, false},
	{"はっぴゃく", "八百", 800, false}, {"きゅうひゃく", "九百", 900, false},

	{"せん", "千", 1000, false}, {"いっせん", "一千", 1000, false},
	{"にせん", "二千", 2000, false}, {"さんぜん", "三千", 3000, false},
	{"よんせん", "四千", 4000, false}, {"ごせん", "五千", 5000, false},
	{"ろくせん", "六千", 6000, false}, {"ななせん", "七千", 7000, false},
	{"はっせん", "八千", 8000, false}, {"きゅうせん", "九千", 9000, false},
};

/* Units multiplying the number below 10000 before them */
static const struct part big_units[] = {
	{"まん", "万", 10000, false},
	{"おく", "億", 100000000, false},
	{"ちょう", "兆", 1000000000000, false},
};

/* Returns the part with the longest reading that reading[0..len) starts with, or NULL. */
static const struct part *
match_part(const struct part *parts, size_t num_parts, const char *reading, size_t len)
{
	const struct part *best = NULL;
	size_t best_len = 0;
	for (size_t i = 0; i < num_parts; i++) {
		size_t part_len = strlen(parts[i].reading);
		if (part_len > best_len && part_len <= len
				&& !memcmp(parts[i].reading, reading, part_len)) {
			best = &parts[i];
			best_len = part_len;
		}
	}
	return best;
}

/* The power of ten of the leading digit, e.g. 100 for 300 */
static uint64_t
magnitude(uint64_t value)
{
	uint64_t ret = 1;
	while (value >= ret * 10) {
		ret *= 10;
	}
	return ret;
}

bool
number_parse(struct number *number, const char *reading, size_t len)
{
	const char *end = reading + len;
	uint64_t total = 0;
	uint64_t small = 0;  /* the number below 10000 being read */
	/* The next part and unit must be smaller than these */
	uint64_t small_limit = 10000;
	uint64_t unit_limit = UINT64_MAX;
	bool ended = false;

	number->kanji[0] = '\0';
	while (reading < end) {
		if (ended) {
			return false;
		}
		const struct part *part = match_part(small_parts,
			sizeof(small_parts) / sizeof(small_parts[0]), reading, end - reading);
		if (part && part->value < small_limit) {
			small += part->value;
			small_limit = magnitude(part->value);
		} else {
			part = match_part(big_units,
				sizeof(big_units) / sizeof(big_units[0]), reading, end - reading);
			if (!part || small == 0 || part->value >= unit_limit) {
				return false;
			}
			total += small * part->value;
			unit_limit = part->value;
			small = 0;
			small_limit = 10000;
		}
		str_append(number->kanji, sizeof(number->kanji), part->kanji);
		reading += strlen(part->reading);
		ended = part->is_last;
	}
	snprintf(number->arabic, sizeof(number->arabic), "%" PRIu64, total + small);
	number->is_long = strlen(number->kanji) > strlen("一");
	return number->kanji[0] != '\0';
}
