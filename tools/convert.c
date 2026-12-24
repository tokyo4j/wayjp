/*
 * Types each line of stdin as romaji into the engine, prints the suggestions,
 * converts it, and prints the segments with their candidates. For testing the engine. The user
 * dictionary is loaded, so set XDG_CONFIG_HOME for reproducible results.
 *
 * Usage: convert < input
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "engine.h"
#include "user_dict.h"

#define PRINTED_CANDIDATES 12

int
main(void)
{
	struct dict dict;
	dict_init(&dict);
	if (!user_dict_init(&dict)) {
		perror("failed to read the user dictionary");
		return 1;
	}
	/* Left empty, since nothing is committed */
	struct history history = {0};
	struct engine *engine = malloc(sizeof(*engine));
	engine_init(engine, &dict, &history, &history);
	engine->enabled = true;

	char line[1024];
	while (fgets(line, sizeof(line), stdin)) {
		line[strcspn(line, "\n")] = '\0';
		if (line[0] == '\0') {
			continue;
		}
		for (const char *p = line; *p; p++) {
			engine_key(engine, *p, 0);
		}
		printf("%s\n  suggestions:", line);
		for (int i = 0; i < engine->num_suggestions; i++) {
			printf(" %s", engine->suggestions[i].surface);
		}
		engine_key(engine, XKB_KEY_space, 0);

		struct preedit preedit;
		engine_preedit(engine, &preedit);
		printf("\n  conversion: %s\n", preedit.text);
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
