#ifndef WAYJP_TEXTS_H
#define WAYJP_TEXTS_H

#define TEXTS_MAX 24
#define TEXT_SIZE 128

/* Representations of a number, date or time to offer as candidates */
struct texts {
	char texts[TEXTS_MAX][TEXT_SIZE];
	int num;
};

__attribute__((format(printf, 2, 3)))
void texts_add(struct texts *texts, const char *format, ...);

#endif
