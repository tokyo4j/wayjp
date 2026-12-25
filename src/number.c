#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kana.h"
#include "number.h"

/* The longest number with forms other than digits, which fits in uint64_t */
#define FORMS_MAX_DIGITS 19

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

/* Characters to write a number in kanji with */
struct kanji_style {
	const char *digits[10];
	const char *ranks[4];      /* from 1 to 1000 */
	const char *big_ranks[5];  /* powers of 10000 */
	bool has_leading_one;      /* "壱拾" rather than "十" */
};

static const struct kanji_style plain_style = {
	.digits = {"", "一", "二", "三", "四", "五", "六", "七", "八", "九"},
	.ranks = {"", "十", "百", "千"},
	.big_ranks = {"", "万", "億", "兆", "京"},
};

/* For legal documents */
static const struct kanji_style formal_style = {
	.digits = {"", "壱", "弐", "参", "四", "五", "六", "七", "八", "九"},
	.ranks = {"", "拾", "百", "阡"},
	.big_ranks = {"", "萬", "億", "兆", "京"},
	.has_leading_one = true,
};

static void
add_kanji(struct texts *forms, uint64_t value, const struct kanji_style *style)
{
	char text[TEXT_SIZE] = "";
	uint64_t unit = 1000000000000000000;  /* of the digit */
	for (int exponent = 18; exponent >= 0; exponent--, unit /= 10) {
		int digit = value / unit % 10;
		int rank = exponent % 4;
		if (digit > 1 || (digit == 1 && (rank == 0 || style->has_leading_one))) {
			str_append(text, sizeof(text), style->digits[digit]);
		}
		if (digit > 0) {
			str_append(text, sizeof(text), style->ranks[rank]);
		}
		if (rank == 0 && value / unit % 10000 > 0) {
			str_append(text, sizeof(text), style->big_ranks[exponent / 4]);
		}
	}
	texts_add(forms, "%s", text);
}

/* Adds e.g. "12億3456万" and its fullwidth form. */
static void
add_digits_with_units(struct texts *forms, uint64_t value)
{
	char text[TEXT_SIZE] = "", fullwidth[TEXT_SIZE];
	uint64_t unit = 10000000000000000;
	for (int i = 4; i >= 0; i--, unit /= 10000) {
		int group = value / unit % 10000;
		if (group > 0) {
			size_t len = strlen(text);
			snprintf(text + len, sizeof(text) - len, "%d%s",
				group, plain_style.big_ranks[i]);
		}
	}
	to_fullwidth(fullwidth, sizeof(fullwidth), text);
	texts_add(forms, "%s", text);
	texts_add(forms, "%s", fullwidth);
}

/* Adds e.g. "1,234" and its fullwidth form. */
static void
add_separated(struct texts *forms, const char *arabic)
{
	char text[TEXT_SIZE] = "", fullwidth[TEXT_SIZE];
	int len = strlen(arabic);
	for (int i = 0; i < len; i++) {
		if (i > 0 && (len - i) % 3 == 0) {
			str_append(text, sizeof(text), ",");
		}
		str_append(text, sizeof(text), (char[]){arabic[i], '\0'});
	}
	to_fullwidth(fullwidth, sizeof(fullwidth), text);
	texts_add(forms, "%s", text);
	texts_add(forms, "%s", fullwidth);
}

/* Adds single characters for small numbers, e.g. "Ⅲ" and "③". */
static void
add_characters(struct texts *forms, uint64_t value)
{
	static const char *const superscripts[] = {
		"⁰", "¹", "²", "³", "⁴", "⁵", "⁶", "⁷", "⁸", "⁹",
	};
	static const char *const subscripts[] = {
		"₀", "₁", "₂", "₃", "₄", "₅", "₆", "₇", "₈", "₉",
	};
	static const char *const romans[][2] = {
		{"Ⅰ", "ⅰ"}, {"Ⅱ", "ⅱ"}, {"Ⅲ", "ⅲ"}, {"Ⅳ", "ⅳ"}, {"Ⅴ", "ⅴ"}, {"Ⅵ", "ⅵ"},
		{"Ⅶ", "ⅶ"}, {"Ⅷ", "ⅷ"}, {"Ⅸ", "ⅸ"}, {"Ⅹ", "ⅹ"}, {"Ⅺ", "ⅺ"}, {"Ⅻ", "ⅻ"},
	};
	static const char *const circled[] = {
		"⓪", "①", "②", "③", "④", "⑤", "⑥", "⑦", "⑧", "⑨", "⑩", "⑪", "⑫",
		"⑬", "⑭", "⑮", "⑯", "⑰", "⑱", "⑲", "⑳", "㉑", "㉒", "㉓", "㉔", "㉕",
		"㉖", "㉗", "㉘", "㉙", "㉚", "㉛", "㉜", "㉝", "㉞", "㉟", "㊱", "㊲", "㊳",
		"㊴", "㊵", "㊶", "㊷", "㊸", "㊹", "㊺", "㊻", "㊼", "㊽", "㊾", "㊿",
	};
	if (value >= 1 && value <= sizeof(romans) / sizeof(romans[0])) {
		texts_add(forms, "%s", romans[value - 1][0]);
		texts_add(forms, "%s", romans[value - 1][1]);
	}
	if (value < sizeof(circled) / sizeof(circled[0])) {
		texts_add(forms, "%s", circled[value]);
	}
	if (value < 10) {
		texts_add(forms, "%s", superscripts[value]);
		texts_add(forms, "%s", subscripts[value]);
	}
}

/* Adds each digit in kanji, e.g. "二〇二六". */
static void
add_kanji_digits(struct texts *forms, const char *arabic)
{
	char text[TEXT_SIZE] = "";
	for (const char *p = arabic; *p; p++) {
		str_append(text, sizeof(text), *p == '0' ? "〇" : plain_style.digits[*p - '0']);
	}
	texts_add(forms, "%s", text);
}

void
number_forms(struct texts *forms, const char *arabic)
{
	forms->num = 0;
	size_t len = strlen(arabic);
	if (len > FORMS_MAX_DIGITS) {
		return;
	}
	add_kanji_digits(forms, arabic);
	if (arabic[0] == '0' && len > 1) {
		/* More like a code than a number */
		return;
	}

	uint64_t value = strtoull(arabic, NULL, 10);
	if (value >= 1000) {
		add_separated(forms, arabic);
	}
	if (value >= 10000) {
		add_digits_with_units(forms, value);
	}
	if (value == 0) {
		texts_add(forms, "零");
	} else {
		add_kanji(forms, value, &plain_style);
		add_kanji(forms, value, &formal_style);
	}
	add_characters(forms, value);
}

void
number_radixes(struct texts *forms, const char *arabic)
{
	if (strlen(arabic) > FORMS_MAX_DIGITS || arabic[0] == '0') {
		return;
	}
	uint64_t value = strtoull(arabic, NULL, 10);
	if (value > 9) {
		texts_add(forms, "0x%" PRIx64, value);
	}
	if (value > 7) {
		texts_add(forms, "0%" PRIo64, value);
	}
	if (value > 1) {
		char binary[65];
		char *p = binary + sizeof(binary) - 1;
		*p = '\0';
		for (uint64_t rest = value; rest > 0; rest /= 2) {
			*--p = '0' + rest % 2;
		}
		texts_add(forms, "0b%s", p);
	}
}
