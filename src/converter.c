/*
 * Kana-kanji conversion: builds a lattice of dictionary words over the
 * reading, finds the lowest-cost path with the Viterbi algorithm, and splits
 * the path into bunsetsu with mozc's segmenter rules.
 */
#include <assert.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>
#include "converter.h"
#include "kana.h"

/* Word cost of a single character not found in the dictionary */
#define UNKNOWN_COST 12000
#define BOS_EOS_ID 0

struct node {
	int begin, end;  /* character offsets */
	uint16_t lid, rid;
	int cost;
	bool unknown;
	const char *surface;
	int surface_len;
	/* Viterbi state */
	int total;          /* cost of the best path from BOS to this node */
	int prev;           /* best previous node, or -1 for BOS */
	int next_same_end;  /* next node ending at the same position, or -1 */
};

struct candidate {
	const struct dict_entry *entry;
	const char *suffix;
	int cost;
};

static void
add_node(struct node **nodes, int *num_nodes, int *cap, struct node node)
{
	if (*num_nodes == *cap) {
		*cap = *cap ? *cap * 2 : 256;
		*nodes = realloc(*nodes, *cap * sizeof(**nodes));
	}
	(*nodes)[(*num_nodes)++] = node;
}

/*
 * Finds the best path over reading[begin..end) (in characters; offsets maps
 * them to bytes) and stores it in path. Returns the number of nodes.
 */
static int
viterbi(const struct dict *dict, const char *reading, const int *offsets,
		int begin, int end, uint16_t prev_rid, struct node *path)
{
	struct node *nodes = NULL;
	int num_nodes = 0, cap = 0;
	int end_heads[READING_MAX + 1];
	for (int i = begin; i <= end; i++) {
		end_heads[i] = -1;
	}

	for (int b = begin; b < end; b++) {
		int first = num_nodes;
		for (int e = b + 1; e <= end; e++) {
			const struct dict_reading *r = dict_find(dict,
				reading + offsets[b], offsets[e] - offsets[b]);
			for (uint32_t i = 0; r && i < r->count; i++) {
				const struct dict_entry *entry = &dict->entries[r->first + i];
				const char *surface = dict->strings + entry->surface;
				add_node(&nodes, &num_nodes, &cap, (struct node){
					.begin = b,
					.end = e,
					.lid = entry->lid,
					.rid = entry->rid,
					.cost = entry->cost,
					.surface = surface,
					.surface_len = strlen(surface),
				});
			}
		}
		/* Ensures every position is reachable */
		add_node(&nodes, &num_nodes, &cap, (struct node){
			.begin = b,
			.end = b + 1,
			.lid = dict->unknown_id,
			.rid = dict->unknown_id,
			.cost = UNKNOWN_COST,
			.unknown = true,
			.surface = reading + offsets[b],
			.surface_len = offsets[b + 1] - offsets[b],
		});

		for (int i = first; i < num_nodes; i++) {
			struct node *node = &nodes[i];
			node->prev = -1;
			node->total = INT_MAX;
			if (b == begin) {
				node->total = dict_connection_cost(dict, prev_rid, node->lid);
			}
			for (int j = end_heads[b]; j >= 0; j = nodes[j].next_same_end) {
				int total = nodes[j].total
					+ dict_connection_cost(dict, nodes[j].rid, node->lid);
				if (total < node->total) {
					node->total = total;
					node->prev = j;
				}
			}
			node->total += node->cost;
			node->next_same_end = end_heads[node->end];
			end_heads[node->end] = i;
		}
	}

	int best = -1, best_total = INT_MAX;
	for (int j = end_heads[end]; j >= 0; j = nodes[j].next_same_end) {
		int total = nodes[j].total + dict_connection_cost(dict, nodes[j].rid, BOS_EOS_ID);
		if (total < best_total) {
			best_total = total;
			best = j;
		}
	}
	assert(best >= 0);

	int len = 0;
	for (int j = best; j >= 0; j = nodes[j].prev) {
		len++;
	}
	int i = len;
	for (int j = best; j >= 0; j = nodes[j].prev) {
		path[--i] = nodes[j];
	}
	free(nodes);
	return len;
}

static bool
is_segment_boundary(const struct dict *dict, const struct node *left, const struct node *right)
{
	/* Keep a run of unknown characters together */
	if (left->unknown && right->unknown) {
		return false;
	}
	return dict_is_boundary(dict, left->rid, right->lid);
}

static void
add_candidate(struct segment *seg, const char *prefix, int prefix_len, const char *suffix)
{
	for (int i = 0; i < seg->num_candidates; i++) {
		const char *c = segment_candidate(seg, i);
		if (!strncmp(c, prefix, prefix_len) && !strcmp(c + prefix_len, suffix)) {
			return;
		}
	}
	int len = prefix_len + strlen(suffix) + 1;
	if (seg->num_candidates == CANDIDATES_MAX || seg->pool_used + len > CANDIDATE_POOL_SIZE) {
		return;
	}
	char *dst = seg->pool + seg->pool_used;
	memcpy(dst, prefix, prefix_len);
	strcpy(dst + prefix_len, suffix);
	seg->candidate_offsets[seg->num_candidates++] = seg->pool_used;
	seg->pool_used += len;
}

void
segment_add_candidate(struct segment *seg, const char *text)
{
	add_candidate(seg, text, strlen(text), "");
}

const char *
segment_candidate(const struct segment *seg, int index)
{
	assert(index >= 0 && index < seg->num_candidates);
	return seg->pool + seg->candidate_offsets[index];
}

static void
add_scored(struct candidate **cands, int *num, const struct dict *dict,
		const struct dict_reading *r, const char *suffix,
		uint16_t prev_rid, uint16_t next_lid)
{
	*cands = realloc(*cands, (*num + r->count) * sizeof(**cands));
	for (uint32_t i = 0; i < r->count; i++) {
		const struct dict_entry *entry = &dict->entries[r->first + i];
		(*cands)[(*num)++] = (struct candidate){
			.entry = entry,
			.suffix = suffix,
			.cost = entry->cost
				+ dict_connection_cost(dict, prev_rid, entry->lid)
				+ dict_connection_cost(dict, entry->rid, next_lid),
		};
	}
}

static int
compare_candidates(const void *a, const void *b)
{
	const struct candidate *x = a, *y = b;
	return x->cost - y->cost;
}

/*
 * Fills the candidates of a segment whose best path is nodes[0..num_nodes).
 * The first node is the content word and the rest are its suffix (particles,
 * auxiliary verbs etc.). Candidates replace the content word or the whole
 * segment with dictionary words, ranked by the costs in this context.
 */
static void
fill_candidates(struct segment *seg, const struct dict *dict, const char *reading,
		const int *offsets, const struct node *nodes, int num_nodes,
		uint16_t prev_rid, uint16_t next_lid)
{
	seg->lid = nodes[0].lid;
	seg->rid = nodes[num_nodes - 1].rid;
	seg->selected = 0;
	seg->num_candidates = 0;
	seg->pool_used = 0;

	char suffix[1024] = "";
	for (int i = 1; i < num_nodes; i++) {
		assert(strlen(suffix) + nodes[i].surface_len < sizeof(suffix));
		strncat(suffix, nodes[i].surface, nodes[i].surface_len);
	}
	add_candidate(seg, nodes[0].surface, nodes[0].surface_len, suffix);

	struct candidate *cands = NULL;
	int num_cands = 0;
	const char *content = reading + offsets[nodes[0].begin];
	const struct dict_reading *r = dict_find(dict, content,
		offsets[nodes[0].end] - offsets[nodes[0].begin]);
	if (r) {
		uint16_t lid = num_nodes > 1 ? nodes[1].lid : next_lid;
		add_scored(&cands, &num_cands, dict, r, suffix, prev_rid, lid);
	}
	if (num_nodes > 1) {
		r = dict_find(dict, content, offsets[seg->end] - offsets[seg->begin]);
		if (r) {
			add_scored(&cands, &num_cands, dict, r, "", prev_rid, next_lid);
		}
	}
	if (num_cands > 0) {
		qsort(cands, num_cands, sizeof(*cands), compare_candidates);
	}
	for (int i = 0; i < num_cands
			&& seg->num_candidates < CANDIDATES_MAX - CANDIDATES_RESERVED
			&& seg->pool_used < CANDIDATE_POOL_SIZE - CANDIDATE_POOL_RESERVED; i++) {
		const char *surface = dict->strings + cands[i].entry->surface;
		add_candidate(seg, surface, strlen(surface), cands[i].suffix);
	}
	free(cands);
}

int
convert(const struct dict *dict, const char *reading, int begin, uint16_t prev_rid,
		struct segment *segs, int num_fixed)
{
	int offsets[READING_MAX + 1];
	int len = 0;
	for (const char *p = reading; *p; utf8_next(&p)) {
		assert(len < READING_MAX);
		offsets[len++] = p - reading;
	}
	offsets[len] = strlen(reading);

	/* The best path and the segment each node belongs to */
	struct node path[READING_MAX];
	int path_seg[READING_MAX];
	int path_len = 0;
	uint16_t rid = prev_rid;

	for (int i = 0; i < num_fixed; i++) {
		int n = viterbi(dict, reading, offsets, segs[i].begin, segs[i].end, rid, path + path_len);
		for (int k = 0; k < n; k++) {
			path_seg[path_len++] = i;
		}
		rid = path[path_len - 1].rid;
	}

	int num_segs = num_fixed;
	int free_begin = num_fixed > 0 ? segs[num_fixed - 1].end : begin;
	if (free_begin < len) {
		int n = viterbi(dict, reading, offsets, free_begin, len, rid, path + path_len);
		for (int k = 0; k < n; k++, path_len++) {
			if (k == 0 || is_segment_boundary(dict, &path[path_len - 1], &path[path_len])) {
				segs[num_segs++].begin = path[path_len].begin;
			}
			segs[num_segs - 1].end = path[path_len].end;
			path_seg[path_len] = num_segs - 1;
		}
	}

	for (int first = 0, last; first < path_len; first = last) {
		for (last = first; last < path_len && path_seg[last] == path_seg[first]; last++) {
		}
		fill_candidates(&segs[path_seg[first]], dict, reading, offsets,
			path + first, last - first,
			first > 0 ? path[first - 1].rid : prev_rid,
			last < path_len ? path[last].lid : BOS_EOS_ID);
	}
	return num_segs;
}
