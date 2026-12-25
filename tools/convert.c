/*
 * Types each line of stdin as romaji into the engine, prints the suggestions,
 * converts it, and prints the segments with their candidates. For testing the
 * engine. The configuration is loaded, so set XDG_CONFIG_HOME for
 * reproducible results.
 *
 * A line may be "text<TAB>romaji" to type after the text, or "text<TAB>" to
 * reconvert the text.
 *
 * Usage: convert < input
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "config.h"
#include "engine.h"

#define PRINTED_CANDIDATES 12

int
main(void)
{
	struct dict dict;
	dict_init(&dict);
	struct config config;
	if (!config_init(&config, &dict)) {
		perror("failed to read the configuration");
		return 1;
	}
	/* Left empty, since nothing is committed */
	struct history history = {0};
	struct engine *engine = calloc(1, sizeof(*engine));
	engine_init(engine, &config.keymap, &dict, &config.date_formats,
		&history, &history);
	engine->enabled = true;

	char line[1024];
	while (fgets(line, sizeof(line), stdin)) {
		line[strcspn(line, "\n")] = '\0';
		if (line[0] == '\0') {
			continue;
		}
		printf("%s\n", line);
		char *tab = strchr(line, '\t');
		const char *romaji = tab ? tab + 1 : line;
		const char *text = tab ? line : "";
		if (tab) {
			*tab = '\0';
		}
		size_t len = strlen(text);
		if (romaji[0] == '\0') {
			engine_set_surrounding_text(engine, text, len, 0);
			engine_key(engine, XKB_KEY_Henkan, 0);
		} else {
			engine_set_surrounding_text(engine, text, len, len);
			for (const char *p = romaji; *p; p++) {
				engine_key(engine, *p, 0);
			}
			printf("  suggestions:");
			for (int i = 0; i < engine->num_suggestions; i++) {
				printf(" %s", engine->suggestions[i].surface);
			}
			printf("\n");
			engine_key(engine, XKB_KEY_space, 0);
		}

		struct preedit preedit;
		engine_preedit(engine, &preedit);
		printf("  conversion: %s\n", preedit.text);
		for (int i = 0; i < engine->num_segs; i++) {
			const struct segment *seg = &engine->segs[i];
			printf("  [%d]", i);
			for (int j = 0; j < seg->num_candidates && j < PRINTED_CANDIDATES; j++) {
				printf(" %s", segment_candidate(seg, j));
			}
			printf(" (%d)\n", seg->num_candidates);
		}
		engine_reset(engine);
	}
	return 0;
}
