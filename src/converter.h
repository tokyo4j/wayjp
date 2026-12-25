#ifndef WAYJP_CONVERTER_H
#define WAYJP_CONVERTER_H

#include "date.h"
#include "dict.h"
#include "lattice.h"

#define CANDIDATES_MAX 1024
#define CANDIDATE_POOL_SIZE 32768
/* Room convert() leaves for candidates added by the caller */
#define CANDIDATES_RESERVED 8
#define CANDIDATE_POOL_RESERVED 3072

struct candidate_text {
	int offset;    /* into the pool */
	bool is_date;  /* only valid now, so not to be recorded in the history */
};

/* A bunsetsu and its conversion candidates */
struct segment {
	int begin, end;  /* character offsets into the reading */
	/* POS ids at both ends of the best path, used as context by neighbors */
	uint16_t lid, rid;
	/* Cost of the best path, including the connection from the previous segment */
	int cost;
	int selected;  /* or -1 if none, for suggestions not selected yet */
	int num_candidates;
	struct candidate_text candidates[CANDIDATES_MAX];
	int pool_used;
	char pool[CANDIDATE_POOL_SIZE];
};

/*
 * Converts the reading from the character offset begin to the end into
 * segments and returns the number of segments. The boundaries of the first
 * num_fixed segments are given by the caller, and the rest are found
 * automatically. prev_rid is the right POS id of the word before begin.
 */
int convert(const struct dict *dict, const struct date_formats *date_formats,
	const char *reading, int begin, uint16_t prev_rid, struct segment *segs, int num_fixed);

/* Adds a candidate unless it is a duplicate or the segment is full. */
void segment_add_candidate(struct segment *seg, const char *text);

/* Moves the candidate to the top if the segment has it. */
void segment_promote_candidate(struct segment *seg, const char *text);

const char *segment_candidate(const struct segment *seg, int index);

#endif
