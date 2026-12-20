#ifndef WAYJP_ROMAJI_TABLE_H
#define WAYJP_ROMAJI_TABLE_H

struct romaji_rule {
	const char *input;
	const char *output;
	/* Input left unresolved after emitting the output, e.g. "k" for "kk" */
	const char *pending;
};

extern const struct romaji_rule romaji_table[];
extern const int romaji_table_len;

#endif
