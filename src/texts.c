#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
#include "texts.h"

void
texts_add(struct texts *texts, const char *format, ...)
{
	assert(texts->num < TEXTS_MAX);
	va_list args;
	va_start(args, format);
	int len = vsnprintf(texts->texts[texts->num++], TEXT_SIZE, format, args);
	va_end(args);
	assert(len < TEXT_SIZE);
}
