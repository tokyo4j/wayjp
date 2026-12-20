/*
 * Types each line of stdin as romaji into the engine, converts it, and
 * prints the segments with their candidates. For testing the engine.
 *
 * Usage: convert DICT < input
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "engine.h"

#define PRINTED_CANDIDATES 8

int
main(int argc, char **argv)
{
	if (argc != 2) {
		fprintf(stderr, "usage: %s DICT\n", argv[0]);
		return 1;
	}
	struct dict dict;
	if (!dict_open(&dict, argv[1])) {
		return 1;
	}
	struct engine *engine = malloc(sizeof(*engine));
	engine_init(engine, &dict);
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
		engine_key(engine, XKB_KEY_space, 0);

		struct preedit preedit;
		engine_preedit(engine, &preedit);
		printf("%s -> %s\n", line, preedit.text);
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
