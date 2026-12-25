#include <assert.h>
#include <string.h>
#include "kana.h"

#define HIRAGANA_FIRST 0x3041
#define HIRAGANA_LAST 0x3096
#define KATAKANA_OFFSET (0x30a1 - 0x3041)
#define FULLWIDTH_OFFSET (0xff01 - 0x21)
#define IDEOGRAPHIC_SPACE 0x3000
#define MINUS_SIGN 0x2212

/*
 * From mozc's src/data/preedit/fullwidthkatakana-halfwidthkatakana.tsv
 * (license: data/mozc/LICENSE)
 */
static const char *const halfwidth_table[][2] = {
	{"。", "｡"}, {"「", "｢"}, {"」", "｣"}, {"、", "､"}, {"・", "･"},
	{"ヲ", "ｦ"}, {"ァ", "ｧ"}, {"ィ", "ｨ"}, {"ゥ", "ｩ"}, {"ェ", "ｪ"},
	{"ォ", "ｫ"}, {"ャ", "ｬ"}, {"ュ", "ｭ"}, {"ョ", "ｮ"}, {"ッ", "ｯ"},
	{"ー", "ｰ"}, {"ア", "ｱ"}, {"イ", "ｲ"}, {"ウ", "ｳ"}, {"ヴ", "ｳﾞ"},
	{"エ", "ｴ"}, {"オ", "ｵ"}, {"カ", "ｶ"}, {"キ", "ｷ"}, {"ク", "ｸ"},
	{"ケ", "ｹ"}, {"コ", "ｺ"}, {"ガ", "ｶﾞ"}, {"ギ", "ｷﾞ"}, {"グ", "ｸﾞ"},
	{"ゲ", "ｹﾞ"}, {"ゴ", "ｺﾞ"}, {"サ", "ｻ"}, {"シ", "ｼ"}, {"ス", "ｽ"},
	{"セ", "ｾ"}, {"ソ", "ｿ"}, {"ザ", "ｻﾞ"}, {"ジ", "ｼﾞ"}, {"ズ", "ｽﾞ"},
	{"ゼ", "ｾﾞ"}, {"ゾ", "ｿﾞ"}, {"タ", "ﾀ"}, {"チ", "ﾁ"}, {"ツ", "ﾂ"},
	{"テ", "ﾃ"}, {"ト", "ﾄ"}, {"ダ", "ﾀﾞ"}, {"ヂ", "ﾁﾞ"}, {"ヅ", "ﾂﾞ"},
	{"デ", "ﾃﾞ"}, {"ド", "ﾄﾞ"}, {"ナ", "ﾅ"}, {"ニ", "ﾆ"}, {"ヌ", "ﾇ"},
	{"ネ", "ﾈ"}, {"ノ", "ﾉ"}, {"ハ", "ﾊ"}, {"ヒ", "ﾋ"}, {"フ", "ﾌ"},
	{"ヘ", "ﾍ"}, {"ホ", "ﾎ"}, {"バ", "ﾊﾞ"}, {"ビ", "ﾋﾞ"}, {"ブ", "ﾌﾞ"},
	{"ベ", "ﾍﾞ"}, {"ボ", "ﾎﾞ"}, {"パ", "ﾊﾟ"}, {"ピ", "ﾋﾟ"}, {"プ", "ﾌﾟ"},
	{"ペ", "ﾍﾟ"}, {"ポ", "ﾎﾟ"}, {"マ", "ﾏ"}, {"ミ", "ﾐ"}, {"ム", "ﾑ"},
	{"メ", "ﾒ"}, {"モ", "ﾓ"}, {"ヤ", "ﾔ"}, {"ユ", "ﾕ"}, {"ヨ", "ﾖ"},
	{"ラ", "ﾗ"}, {"リ", "ﾘ"}, {"ル", "ﾙ"}, {"レ", "ﾚ"}, {"ロ", "ﾛ"},
	{"ワ", "ﾜ"}, {"ン", "ﾝ"}, {"゛", "ﾞ"}, {"゜", "ﾟ"},
};

uint32_t
utf8_next(const char **s)
{
	const unsigned char *p = (const unsigned char *)*s;
	uint32_t cp;
	int len;
	if (p[0] < 0x80) {
		cp = p[0];
		len = 1;
	} else if (p[0] < 0xe0) {
		cp = p[0] & 0x1f;
		len = 2;
	} else if (p[0] < 0xf0) {
		cp = p[0] & 0x0f;
		len = 3;
	} else {
		cp = p[0] & 0x07;
		len = 4;
	}
	int i = 1;
	for (; i < len && (p[i] & 0xc0) == 0x80; i++) {
		cp = (cp << 6) | (p[i] & 0x3f);
	}
	*s += i;
	return cp;
}

int
utf8_encode(uint32_t cp, char *out)
{
	if (cp < 0x80) {
		out[0] = cp;
		return 1;
	} else if (cp < 0x800) {
		out[0] = 0xc0 | (cp >> 6);
		out[1] = 0x80 | (cp & 0x3f);
		return 2;
	} else if (cp < 0x10000) {
		out[0] = 0xe0 | (cp >> 12);
		out[1] = 0x80 | ((cp >> 6) & 0x3f);
		out[2] = 0x80 | (cp & 0x3f);
		return 3;
	}
	out[0] = 0xf0 | (cp >> 18);
	out[1] = 0x80 | ((cp >> 12) & 0x3f);
	out[2] = 0x80 | ((cp >> 6) & 0x3f);
	out[3] = 0x80 | (cp & 0x3f);
	return 4;
}

bool
utf8_is_valid(const char *s)
{
	while (*s) {
		const char *c = s;
		char utf8[4];
		int len = utf8_encode(utf8_next(&s), utf8);
		if (s - c != len || memcmp(c, utf8, len)) {
			return false;
		}
	}
	return true;
}

int
utf8_offsets(const char *s, int *offsets, int max)
{
	int len = 0;
	const char *p = s;
	for (; *p; utf8_next(&p)) {
		if (len == max) {
			return -1;
		}
		offsets[len++] = p - s;
	}
	offsets[len] = p - s;
	return len;
}

int
utf8_len(const char *s)
{
	int len = 0;
	while (*s) {
		utf8_next(&s);
		len++;
	}
	return len;
}

void
str_append(char *dst, size_t size, const char *src)
{
	size_t len = strlen(dst);
	size_t src_len = strlen(src);
	assert(len + src_len < size);
	memcpy(dst + len, src, src_len + 1);
}

static void
append_cp(char *dst, size_t size, uint32_t cp)
{
	char buf[5];
	buf[utf8_encode(cp, buf)] = '\0';
	str_append(dst, size, buf);
}

void
to_hiragana(char *dst, size_t size, const char *src)
{
	dst[0] = '\0';
	while (*src) {
		uint32_t cp = utf8_next(&src);
		if (cp >= HIRAGANA_FIRST + KATAKANA_OFFSET && cp <= HIRAGANA_LAST + KATAKANA_OFFSET) {
			cp -= KATAKANA_OFFSET;
		}
		append_cp(dst, size, cp);
	}
}

void
to_katakana(char *dst, size_t size, const char *src)
{
	dst[0] = '\0';
	while (*src) {
		uint32_t cp = utf8_next(&src);
		if (cp >= HIRAGANA_FIRST && cp <= HIRAGANA_LAST) {
			cp += KATAKANA_OFFSET;
		}
		append_cp(dst, size, cp);
	}
}

static const char *
halfwidth_katakana(const char *c, size_t len)
{
	for (size_t i = 0; i < sizeof(halfwidth_table) / sizeof(halfwidth_table[0]); i++) {
		const char *full = halfwidth_table[i][0];
		if (strlen(full) == len && !memcmp(c, full, len)) {
			return halfwidth_table[i][1];
		}
	}
	return NULL;
}

void
to_halfwidth(char *dst, size_t size, const char *src)
{
	char katakana[size];
	to_katakana(katakana, size, src);

	dst[0] = '\0';
	const char *p = katakana;
	while (*p) {
		const char *c = p;
		uint32_t cp = utf8_next(&p);
		const char *half = halfwidth_katakana(c, p - c);
		if (half) {
			str_append(dst, size, half);
			continue;
		}
		if (cp == IDEOGRAPHIC_SPACE) {
			cp = ' ';
		} else if (cp == MINUS_SIGN) {
			cp = '-';
		} else if (cp >= 0x21 + FULLWIDTH_OFFSET && cp <= 0x7e + FULLWIDTH_OFFSET) {
			cp -= FULLWIDTH_OFFSET;
		}
		append_cp(dst, size, cp);
	}
}

void
to_fullwidth(char *dst, size_t size, const char *src)
{
	dst[0] = '\0';
	while (*src) {
		uint32_t cp = utf8_next(&src);
		if (cp == ' ') {
			cp = IDEOGRAPHIC_SPACE;
		} else if (cp >= 0x21 && cp <= 0x7e) {
			cp += FULLWIDTH_OFFSET;
		}
		append_cp(dst, size, cp);
	}
}
