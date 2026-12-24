/*
 * Kana-kanji conversion: builds a lattice of dictionary words over the
 * reading, finds the lowest-cost path with the Viterbi algorithm, and splits
 * the path into bunsetsu with mozc's segmenter rules. The candidates of each
 * bunsetsu are the lowest-cost paths over its reading, found by A* search.
 */
#include <assert.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>
#include "converter.h"
#include "date.h"
#include "kana.h"
#include "number.h"

/* Word cost of a single character not found in the dictionary */
#define UNKNOWN_COST 12000
/* Word cost of a generated number, which competes with words like "三重苦" */
#define NUMBER_COST 5000
/*
 * Limits on paths for candidates from mozc, relative to the best path. The
 * structure cost is the sum of the connection costs inside a segment, which is
 * high for unnatural sequences of words. Single words are never dropped.
 */
#define MAX_COST_DIFF 6907
#define MAX_STRUCTURE_COST_DIFF 3453
#define MIN_STRUCTURE_COST 1151
/* Limit on the partial paths extended for a segment, to bound the time */
#define MAX_EXTENSIONS 5000
/* Dates, symbols and emoji are offered after these numbers of candidates */
#define DATE_POSITION 3
#define SYMBOL_POSITION 3
#define EMOJI_POSITION 6
/* The number of them offered there, leaving the rest to the end */
#define PROMOTED_SYMBOLS 6
#define PROMOTED_EMOJI 3

/* Number of the top candidates of each segment searched for collocations */
#define COLLOCATION_CANDIDATES 12

enum node_type {
	NODE_WORD,
	NODE_NUMBER,   /* number read in kana, whose surface is generated */
	NODE_DIGITS,   /* these are left as they are read */
	NODE_UNKNOWN,
};

struct node {
	enum node_type type;
	int begin, end;  /* character offsets */
	uint16_t lid, rid;
	int cost;
	/* Only for NODE_WORD */
	const struct dict_table *table;
	uint32_t surface;
	/* Viterbi state */
	int total;          /* cost of the best path from BOS to this node */
	int prev;           /* best previous node, or -1 for BOS */
	int next_same_end;  /* node added before this one with the same end, or -1 */
};

/* Words over a part of the reading */
struct lattice {
	struct node *nodes;
	int num_nodes, cap;
	int end_heads[READING_MAX + 1];  /* last added node by end, or -1 */
};

/* A path from a node to the end of a segment */
struct partial_path {
	int node;
	int next;            /* partial path after the node, or -1 */
	int cost;            /* from the end of the node */
	int structure_cost;
	int total;           /* cost of the best whole path including this */
};

struct path_search {
	struct partial_path *paths;
	int num_paths, cap;
	int *heap;  /* paths to extend, with the lowest total at the top */
	int heap_len;
};

static void
add_node(struct lattice *lattice, struct node node)
{
	if (lattice->num_nodes == lattice->cap) {
		lattice->cap = lattice->cap ? lattice->cap * 2 : 256;
		lattice->nodes = realloc(lattice->nodes, lattice->cap * sizeof(*lattice->nodes));
	}
	lattice->nodes[lattice->num_nodes++] = node;
}

static bool
is_ascii(uint32_t cp)
{
	return cp < 0x80;
}

static bool
is_fullwidth_digit(uint32_t cp)
{
	return cp >= 0xff10 && cp <= 0xff19;
}

static bool
is_kanji(uint32_t cp)
{
	return (cp >= 0x3400 && cp <= 0x9fff) || (cp >= 0xf900 && cp <= 0xfaff)
		|| (cp >= 0x20000 && cp <= 0x3ffff);
}

static bool
is_kana(uint32_t cp)
{
	return cp >= 0x3041 && cp <= 0x30ff;
}

static bool
is_single_kanji_or_kana(const char *text)
{
	const char *p = text;
	if (is_kanji(utf8_next(&p)) && *p == '\0') {
		return true;
	}
	while (*text) {
		if (!is_kana(utf8_next(&text))) {
			return false;
		}
	}
	return true;
}

/* Returns the number of leading characters of s that satisfy pred, up to max. */
static int
span(const char *s, int max, bool (*pred)(uint32_t))
{
	int n = 0;
	while (n < max && pred(utf8_next(&s))) {
		n++;
	}
	return n;
}

/*
 * Builds the lattice over reading[begin..end) (in characters; offsets maps
 * them to bytes) and finds the best path to each node.
 */
static void
build_lattice(struct lattice *lattice, const struct dict *dict, const char *reading,
		const int *offsets, int begin, int end, uint16_t prev_rid)
{
	*lattice = (struct lattice){0};
	int *end_heads = lattice->end_heads;
	for (int i = begin; i <= end; i++) {
		end_heads[i] = -1;
	}

	for (int b = begin; b < end; b++) {
		if (b > begin && end_heads[b] < 0) {
			/* Inside a run of digits or Latin characters */
			continue;
		}
		int first = lattice->num_nodes;
		int num_digits = span(reading + offsets[b], end - b, is_fullwidth_digit);
		int num_latin = span(reading + offsets[b], end - b, is_ascii);
		for (int e = b + 1; e <= end; e++) {
			for (int t = 0; t < DICT_NUM_WORD_TABLES; t++) {
				const struct dict_table *table = &dict->tables[t];
				struct range r = dict_find(table,
					reading + offsets[b], offsets[e] - offsets[b]);
				for (uint32_t i = r.begin; i < r.end; i++) {
					struct dict_entry entry = dict_entry(table, i);
					add_node(lattice, (struct node){
						.type = NODE_WORD,
						.begin = b,
						.end = e,
						.lid = entry.lid,
						.rid = entry.rid,
						.cost = entry.cost,
						.table = table,
						.surface = entry.surface,
					});
				}
			}
			struct number number;
			if (number_parse(&number, reading + offsets[b], offsets[e] - offsets[b])
					&& number.is_long) {
				add_node(lattice, (struct node){
					.type = NODE_NUMBER,
					.begin = b,
					.end = e,
					.lid = dict->header.kanji_number_id,
					.rid = dict->header.kanji_number_id,
					.cost = NUMBER_COST,
				});
			}
		}
		/* Ensures the end is reachable */
		int run = num_digits + num_latin > 0 ? num_digits + num_latin : 1;
		uint16_t id = num_digits > 0 ? dict->header.arabic_number_id : dict->header.unknown_id;
		add_node(lattice, (struct node){
			.type = num_digits > 0 ? NODE_DIGITS : NODE_UNKNOWN,
			.begin = b,
			.end = b + run,
			.lid = id,
			.rid = id,
			.cost = num_digits > 0 ? NUMBER_COST : UNKNOWN_COST,
		});

		struct node *nodes = lattice->nodes;
		for (int i = first; i < lattice->num_nodes; i++) {
			struct node *node = &nodes[i];
			node->prev = -1;
			node->total = INT_MAX;
			if (b == begin) {
				node->total = dict_connection_cost(dict, prev_rid, node->lid);
			}
			/* From the last added node, so <= prefers the first added one on ties */
			for (int j = end_heads[b]; j >= 0; j = nodes[j].next_same_end) {
				int total = nodes[j].total
					+ dict_connection_cost(dict, nodes[j].rid, node->lid);
				if (total <= node->total) {
					node->total = total;
					node->prev = j;
				}
			}
			node->total += node->cost;
			node->next_same_end = end_heads[node->end];
			end_heads[node->end] = i;
		}
	}
}

/*
 * Finds the best path over reading[begin..end) and stores it in path. Returns
 * the number of nodes.
 */
static int
viterbi(const struct dict *dict, const char *reading, const int *offsets,
		int begin, int end, uint16_t prev_rid, struct node *path)
{
	struct lattice lattice;
	build_lattice(&lattice, dict, reading, offsets, begin, end, prev_rid);
	const struct node *nodes = lattice.nodes;

	int best = -1, best_total = INT_MAX;
	for (int j = lattice.end_heads[end]; j >= 0; j = nodes[j].next_same_end) {
		int total = nodes[j].total + dict_connection_cost(dict, nodes[j].rid, BOS_EOS_ID);
		if (total <= best_total) {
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
	free(lattice.nodes);
	return len;
}

static bool
is_segment_boundary(const struct dict *dict, const struct node *left, const struct node *right)
{
	/* Keep a run of unknown characters together */
	if (left->type == NODE_UNKNOWN && right->type == NODE_UNKNOWN) {
		return false;
	}
	return dict_is_boundary(dict, left->rid, right->lid);
}

static void
add_candidate(struct segment *seg, const char *prefix, const char *suffix, bool is_date)
{
	size_t prefix_len = strlen(prefix);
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
	seg->candidates[seg->num_candidates++] = (struct candidate_text){
		.offset = seg->pool_used,
		.is_date = is_date,
	};
	seg->pool_used += len;
}

void
segment_add_candidate(struct segment *seg, const char *text)
{
	add_candidate(seg, text, "", false);
}

void
segment_promote_candidate(struct segment *seg, const char *text)
{
	for (int i = 0; i < seg->num_candidates; i++) {
		if (!strcmp(segment_candidate(seg, i), text)) {
			struct candidate_text candidate = seg->candidates[i];
			memmove(&seg->candidates[1], &seg->candidates[0], i * sizeof(candidate));
			seg->candidates[0] = candidate;
			return;
		}
	}
}

const char *
segment_candidate(const struct segment *seg, int index)
{
	assert(index >= 0 && index < seg->num_candidates);
	return seg->pool + seg->candidates[index].offset;
}

static bool
is_better(const struct path_search *search, int a, int b)
{
	int x = search->paths[a].total, y = search->paths[b].total;
	return x != y ? x < y : a < b;
}

static void
push_path(struct path_search *search, struct partial_path path)
{
	if (search->num_paths == search->cap) {
		search->cap = search->cap ? search->cap * 2 : 1024;
		search->paths = realloc(search->paths, search->cap * sizeof(*search->paths));
		search->heap = realloc(search->heap, search->cap * sizeof(*search->heap));
	}
	int added = search->num_paths++;
	search->paths[added] = path;

	int i = search->heap_len++;
	for (; i > 0 && is_better(search, added, search->heap[(i - 1) / 2]); i = (i - 1) / 2) {
		search->heap[i] = search->heap[(i - 1) / 2];
	}
	search->heap[i] = added;
}

static int
pop_path(struct path_search *search)
{
	int *heap = search->heap;
	int top = heap[0];
	int last = heap[--search->heap_len];
	int i = 0;
	for (int child; (child = i * 2 + 1) < search->heap_len; i = child) {
		if (child + 1 < search->heap_len && is_better(search, heap[child + 1], heap[child])) {
			child++;
		}
		if (!is_better(search, heap[child], last)) {
			break;
		}
		heap[i] = heap[child];
	}
	heap[i] = last;
	return top;
}

/*
 * Finds paths over the lattice of a segment, from the lowest cost, and stores
 * them in found as indices of search->paths. Paths are extended from the end of
 * the segment, so the best cost of the rest is known from the lattice. best is
 * the best path of the segment. Returns the number of paths.
 */
static int
find_paths(struct path_search *search, const struct lattice *lattice, const struct dict *dict,
		const struct node *best, int num_best, uint16_t next_lid, int found[MAX_EXTENSIONS])
{
	int begin = best[0].begin, end = best[num_best - 1].end;
	int best_structure_cost = 0;
	/* Only if the boundaries of the segment are given by the user */
	bool has_inner_boundary = false;
	for (int i = 1; i < num_best; i++) {
		best_structure_cost += dict_connection_cost(dict, best[i - 1].rid, best[i].lid);
		has_inner_boundary |= is_segment_boundary(dict, &best[i - 1], &best[i]);
	}
	int max_structure_cost = MAX_STRUCTURE_COST_DIFF
		+ (best_structure_cost > MIN_STRUCTURE_COST ? best_structure_cost : MIN_STRUCTURE_COST);

	int best_total = INT_MAX;
	for (int i = lattice->end_heads[end]; i >= 0; i = lattice->nodes[i].next_same_end) {
		const struct node *node = &lattice->nodes[i];
		int cost = dict_connection_cost(dict, node->rid, next_lid);
		int total = node->total + cost;
		best_total = total < best_total ? total : best_total;
		push_path(search, (struct partial_path){
			.node = i, .next = -1, .cost = cost, .total = total,
		});
	}

	int num_found = 0;
	for (int n = 0; n < MAX_EXTENSIONS && search->heap_len > 0; n++) {
		int next = pop_path(search);
		struct partial_path path = search->paths[next];
		const struct node *right = &lattice->nodes[path.node];
		if (right->begin == begin) {
			found[num_found++] = next;
			continue;
		}
		for (int i = lattice->end_heads[right->begin]; i >= 0;
				i = lattice->nodes[i].next_same_end) {
			const struct node *left = &lattice->nodes[i];
			int connection_cost = dict_connection_cost(dict, left->rid, right->lid);
			int cost = connection_cost + right->cost + path.cost;
			int structure_cost = connection_cost + path.structure_cost;
			int total = left->total + cost;
			if (structure_cost > max_structure_cost
					|| (total > best_total + MAX_COST_DIFF
						&& structure_cost > best_structure_cost + MIN_STRUCTURE_COST)
					|| (!has_inner_boundary && is_segment_boundary(dict, left, right))) {
				continue;
			}
			push_path(search, (struct partial_path){
				.node = i,
				.next = next,
				.cost = cost,
				.structure_cost = structure_cost,
				.total = total,
			});
		}
	}
	return num_found;
}

static void
append_surface(char *dst, size_t size, const struct node *node,
		const char *reading, const int *offsets)
{
	const char *node_reading = reading + offsets[node->begin];
	size_t node_reading_len = offsets[node->end] - offsets[node->begin];
	switch (node->type) {
	case NODE_WORD: {
		char surface[DICT_STRING_SIZE];
		dict_surface(node->table, node->surface, surface);
		str_append(dst, size, surface);
		break;
	}
	case NODE_NUMBER: {
		struct number number;
		bool ok = number_parse(&number, node_reading, node_reading_len);
		assert(ok);
		str_append(dst, size, number.kanji);
		break;
	}
	case NODE_DIGITS:
	case NODE_UNKNOWN: {
		size_t len = strlen(dst);
		assert(len + node_reading_len < size);
		memcpy(dst + len, node_reading, node_reading_len);
		dst[len + node_reading_len] = '\0';
		break;
	}
	}
}

/*
 * Adds text, followed by its forms in digits if it starts with the number at
 * the beginning of the segment's reading, e.g. "23人" for "二十三人". A number
 * in one kanji must be the whole content word, or "一緒" would become "1緒".
 */
static void
add_word_candidate(struct segment *seg, const char *reading, const int *offsets,
		int content_end, const char *text)
{
	segment_add_candidate(seg, text);
	for (int end = seg->end; end > seg->begin; end--) {
		struct number number;
		size_t len = offsets[end] - offsets[seg->begin];
		if (number_parse(&number, reading + offsets[seg->begin], len)
				&& (number.is_long || end == content_end)
				&& !strncmp(text, number.kanji, strlen(number.kanji))) {
			const char *rest = text + strlen(number.kanji);
			char fullwidth[sizeof(number.arabic) * 3];
			to_fullwidth(fullwidth, sizeof(fullwidth), number.arabic);
			add_candidate(seg, number.arabic, rest, false);
			add_candidate(seg, fullwidth, rest, false);
			return;
		}
	}
}

/* Whether only the room for candidates added by the caller is left */
static bool
is_full(const struct segment *seg)
{
	return seg->num_candidates >= CANDIDATES_MAX - CANDIDATES_RESERVED
		|| seg->pool_used >= CANDIDATE_POOL_SIZE - CANDIDATE_POOL_RESERVED;
}

/* Finds the symbols etc. for a NUL-terminated reading. */
static struct range
find_symbols(const struct dict_table *table, const char *reading)
{
	char key[READING_MAX * 4 + 1];
	to_fullwidth(key, sizeof(key), reading);
	return dict_find(table, key, strlen(key));
}

/* Adds up to max symbols etc. that are not in the candidates yet. */
static void
add_symbols(struct segment *seg, const struct dict_table *table, const char *reading, int max)
{
	struct range r = find_symbols(table, reading);
	int limit = seg->num_candidates + max;
	for (uint32_t i = r.begin; i < r.end && seg->num_candidates < limit && !is_full(seg); i++) {
		char surface[DICT_STRING_SIZE];
		dict_surface(table, dict_entry(table, i).surface, surface);
		segment_add_candidate(seg, surface);
	}
}

/*
 * Fills the candidates of a segment whose best path is nodes[0..num_nodes).
 * Candidates are the best path, other paths ranked by the costs in this
 * context, the best path with its first word replaced with dates, and symbols,
 * emoji and single kanji for the whole segment.
 */
static void
fill_candidates(struct segment *seg, const struct dict *dict, const char *reading,
		const int *offsets, const struct node *nodes, int num_nodes,
		uint16_t prev_rid, uint16_t next_lid)
{
	seg->lid = nodes[0].lid;
	seg->rid = nodes[num_nodes - 1].rid;
	seg->cost = 0;
	for (int i = 0; i < num_nodes; i++) {
		uint16_t rid = i > 0 ? nodes[i - 1].rid : prev_rid;
		seg->cost += dict_connection_cost(dict, rid, nodes[i].lid) + nodes[i].cost;
	}
	seg->selected = 0;
	seg->num_candidates = 0;
	seg->pool_used = 0;

	char text[1024] = "", suffix[1024] = "";
	append_surface(text, sizeof(text), &nodes[0], reading, offsets);
	for (int i = 1; i < num_nodes; i++) {
		append_surface(suffix, sizeof(suffix), &nodes[i], reading, offsets);
	}
	str_append(text, sizeof(text), suffix);
	add_word_candidate(seg, reading, offsets, nodes[0].end, text);

	char seg_reading[READING_MAX * 4 + 1] = "";
	memcpy(seg_reading, reading + offsets[seg->begin], offsets[seg->end] - offsets[seg->begin]);
	const struct dict_table *symbols = &dict->tables[DICT_SYMBOL];
	const struct dict_table *emoji = &dict->tables[DICT_EMOJI];
	/*
	 * Like mozc, offer symbols after the single kanji and kana that follow, as
	 * symbols include rare kanji such as "齒" for "は", but not after emoji.
	 */
	struct range found_emoji = find_symbols(emoji, seg_reading);
	int max_position = found_emoji.begin < found_emoji.end ? EMOJI_POSITION : CANDIDATES_MAX;
	struct date_texts dates;
	date_find(&dates, reading + offsets[seg->begin], offsets[nodes[0].end] - offsets[seg->begin]);

	struct lattice lattice;
	build_lattice(&lattice, dict, reading, offsets, seg->begin, seg->end, prev_rid);
	struct path_search search = {0};
	int found[MAX_EXTENSIONS];
	int num_found = find_paths(&search, &lattice, dict, nodes, num_nodes, next_lid, found);

	bool added_dates = false, added_symbols = false;
	for (int i = 0; i <= num_found && !is_full(seg); i++) {
		bool is_last = i == num_found;
		text[0] = '\0';
		for (int p = is_last ? -1 : found[i]; p >= 0; p = search.paths[p].next) {
			append_surface(text, sizeof(text), &lattice.nodes[search.paths[p].node],
				reading, offsets);
		}
		if (!added_dates && (is_last || seg->num_candidates >= DATE_POSITION)) {
			for (int k = 0; k < dates.num; k++) {
				add_candidate(seg, dates.texts[k], suffix, true);
			}
			added_dates = true;
		}
		if (!added_symbols && (is_last || seg->num_candidates >= max_position
				|| (seg->num_candidates >= SYMBOL_POSITION
					&& !is_single_kanji_or_kana(text)))) {
			add_symbols(seg, symbols, seg_reading, PROMOTED_SYMBOLS);
			add_symbols(seg, emoji, seg_reading, PROMOTED_EMOJI);
			added_symbols = true;
		}
		if (!is_last) {
			int content_end = lattice.nodes[search.paths[found[i]].node].end;
			add_word_candidate(seg, reading, offsets, content_end, text);
		}
	}
	add_symbols(seg, symbols, seg_reading, CANDIDATES_MAX);
	add_symbols(seg, emoji, seg_reading, CANDIDATES_MAX);
	add_symbols(seg, &dict->tables[DICT_SINGLE_KANJI], seg_reading, CANDIDATES_MAX);
	free(search.paths);
	free(search.heap);
	free(lattice.nodes);
}

/* Whether left followed by right starts with a collocation that ends inside right */
static bool
is_collocation(const struct dict_table *collocations, const char *left, const char *right)
{
	char text[2048] = "";
	str_append(text, sizeof(text), left);
	str_append(text, sizeof(text), right);
	const char *end = text + strlen(left);
	while (*end) {
		utf8_next(&end);
		struct range r = dict_find(collocations, text, end - text);
		if (r.begin < r.end) {
			return true;
		}
	}
	return false;
}

/* Moves the candidates of adjacent segments that make up a collocation to the top. */
static bool
promote_collocation(const struct dict *dict, struct segment *left, struct segment *right)
{
	for (int i = 0; i < left->num_candidates && i < COLLOCATION_CANDIDATES; i++) {
		for (int j = 0; j < right->num_candidates && j < COLLOCATION_CANDIDATES; j++) {
			const char *left_text = segment_candidate(left, i);
			const char *right_text = segment_candidate(right, j);
			if (is_collocation(&dict->tables[DICT_COLLOCATION], left_text, right_text)) {
				segment_promote_candidate(left, left_text);
				segment_promote_candidate(right, right_text);
				return true;
			}
		}
	}
	return false;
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

	/* Keep a reading of symbols together, e.g. "ー＞" for "→" */
	struct range symbols = find_symbols(&dict->tables[DICT_SYMBOL], reading + offsets[begin]);
	if (num_fixed == 0 && symbols.begin < symbols.end) {
		segs[0].begin = begin;
		segs[0].end = len;
		num_fixed = 1;
	}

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
	for (int i = 0; i + 1 < num_segs; i++) {
		if (promote_collocation(dict, &segs[i], &segs[i + 1])) {
			/* Keep the promoted candidates of the right one */
			i++;
		}
	}
	return num_segs;
}
