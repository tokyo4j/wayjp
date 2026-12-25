/*
 * Kana-kanji conversion: finds the lowest-cost path over a lattice of words
 * read as the reading, and splits it into bunsetsu with mozc's segmenter rules.
 * The candidates of each bunsetsu are the lowest-cost paths over its reading,
 * found by A* search.
 */
#include <assert.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>
#include "converter.h"
#include "date.h"
#include "era.h"
#include "kana.h"
#include "number.h"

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
/* Dates, symbols, emoji and emoticons are offered after these numbers of candidates */
#define DATE_POSITION 3
#define SYMBOL_POSITION 3
#define EMOJI_POSITION 6
/* The number of them offered there, leaving the rest to the end */
#define PROMOTED_SYMBOLS 6
#define PROMOTED_EMOJI 3
#define PROMOTED_EMOTICONS 3

/* Other forms of a number read in kana are offered this many candidates after its digits */
#define NUMBER_FORMS_DISTANCE 3
/* Longer ones are not, e.g. "一千万" */
#define SPOKEN_NUMBER_MAX_DIGITS 6

/* Number of the top candidates of each segment searched for collocations */
#define COLLOCATION_CANDIDATES 12

/* Size of a buffer for any reading in halfwidth, where "が" takes two characters */
#define POSTCODE_SIZE (READING_MAX * 6 + 1)

/* The reading being converted */
struct input {
	const struct dict *dict;
	const struct date_formats *date_formats;
	const char *reading;
	int offsets[READING_MAX + 1];  /* of the characters in bytes */
};

/* A path from a node to the end of a segment */
struct partial_path {
	int node;
	int next;            /* partial path after the node, or -1 */
	int cost;            /* from the end of the node */
	int structure_cost;
	int total;           /* cost of the best whole path including this */
};

/* Forms of a number read in kana, to be offered once there are enough candidates */
struct pending_forms {
	struct texts forms;
	char rest[1024];  /* of the text after the number */
	int position;
};

struct path_search {
	struct partial_path *paths;
	int num_paths, cap;
	int *heap;  /* paths to extend, with the lowest total at the top */
	int heap_len;
};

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

/* Returns the size of the characters begin..end in bytes. */
static size_t
input_size(const struct input *input, int begin, int end)
{
	return input->offsets[end] - input->offsets[begin];
}

/* Builds the lattice over the characters begin..end of the input. */
static void
build_lattice(struct lattice *lattice, const struct input *input, int begin, int end,
		uint16_t prev_rid)
{
	const struct dict *dict = input->dict;
	lattice_init(lattice, dict, begin, end, prev_rid);
	for (int b = begin; b < end; b++) {
		if (!lattice_is_reachable(lattice, b)) {
			continue;
		}
		int first = lattice->num_nodes;
		const char *reading = input->reading + input->offsets[b];
		for (int e = b + 1; e <= end; e++) {
			size_t size = input_size(input, b, e);
			for (int t = 0; t < DICT_NUM_WORD_TABLES; t++) {
				const struct dict_table *table = &dict->tables[t];
				struct range r = dict_find(table, reading, size);
				for (uint32_t i = r.begin; i < r.end; i++) {
					lattice_add_word(lattice, table, i, b, e);
				}
			}
			struct number number;
			if (number_parse(&number, reading, size) && number.is_long) {
				lattice_add(lattice, (struct node){
					.type = NODE_NUMBER,
					.begin = b,
					.end = e,
					.lid = dict->header.kanji_number_id,
					.rid = dict->header.kanji_number_id,
					.cost = NUMBER_COST,
				});
			}
		}
		lattice_add_unread(lattice, reading, b);
		lattice_connect(lattice, first);
	}
}

/*
 * Finds the best path over the characters begin..end of the input and stores it
 * in path. Returns the number of nodes.
 */
static int
viterbi(const struct input *input, int begin, int end, uint16_t prev_rid, struct node *path)
{
	struct lattice lattice;
	build_lattice(&lattice, input, begin, end, prev_rid);
	int len = lattice_best_path(&lattice, path);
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
find_paths(struct path_search *search, const struct lattice *lattice,
		const struct node *best, int num_best, uint16_t next_lid, int found[MAX_EXTENSIONS])
{
	const struct dict *dict = lattice->dict;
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
	for (int i = lattice->end_heads[lattice->end]; i >= 0; i = lattice->nodes[i].next_same_end) {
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
		if (right->begin == lattice->begin) {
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
append_surface(char *dst, size_t size, const struct node *node, const struct input *input)
{
	const char *node_reading = input->reading + input->offsets[node->begin];
	size_t node_reading_len = input_size(input, node->begin, node->end);
	switch (node->type) {
	case NODE_WORD: {
		char surface[DICT_STRING_SIZE];
		dict_surface(node->table, dict_entry(node->table, node->token).surface, surface);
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

/* Whether only the room for candidates added by the caller is left */
static bool
is_full(const struct segment *seg)
{
	return seg->num_candidates >= CANDIDATES_MAX - CANDIDATES_RESERVED
		|| seg->pool_used >= CANDIDATE_POOL_SIZE - CANDIDATE_POOL_RESERVED;
}

/* Adds each text followed by suffix. */
static void
add_texts(struct segment *seg, const struct texts *texts, const char *suffix, bool is_date)
{
	for (int i = 0; i < texts->num && !is_full(seg); i++) {
		add_candidate(seg, texts->texts[i], suffix, is_date);
	}
}

/* Adds an arabic number in halfwidth and fullwidth, followed by suffix. */
static void
add_digits(struct segment *seg, const char *arabic, const char *suffix)
{
	char fullwidth[READING_MAX * 3 + 1];
	to_fullwidth(fullwidth, sizeof(fullwidth), arabic);
	add_candidate(seg, arabic, suffix, false);
	add_candidate(seg, fullwidth, suffix, false);
}

/*
 * Adds text, followed by its forms in digits if it starts with the number at
 * the beginning of the segment's reading, e.g. "23人" for "二十三人". A number
 * in one kanji must be the whole content word, or "一緒" would become "1緒".
 * Other forms of the first number found are left in pending.
 */
static void
add_word_candidate(struct segment *seg, const struct input *input, int content_end,
		const char *text, struct pending_forms *pending)
{
	segment_add_candidate(seg, text);
	for (int end = seg->end; end > seg->begin; end--) {
		struct number number;
		if (number_parse(&number, input->reading + input->offsets[seg->begin],
					input_size(input, seg->begin, end))
				&& (number.is_long || end == content_end)
				&& !strncmp(text, number.kanji, strlen(number.kanji))) {
			const char *rest = text + strlen(number.kanji);
			add_digits(seg, number.arabic, rest);
			if (pending->forms.num == 0
					&& strlen(number.arabic) <= SPOKEN_NUMBER_MAX_DIGITS) {
				number_forms(&pending->forms, number.arabic);
				strcpy(pending->rest, rest);
				pending->position = seg->num_candidates + NUMBER_FORMS_DISTANCE;
			}
			return;
		}
	}
}

/* Finds the symbols etc. for a NUL-terminated reading. */
static struct range
find_symbols(const struct dict_table *table, const char *reading)
{
	char key[READING_MAX * 4 + 1];
	/* The sign that "-" in a number is typed as, which has no symbols by itself */
	to_fullwidth(key, sizeof(key), strcmp(reading, "−") ? reading : "-");
	return dict_find(table, key, strlen(key));
}

/*
 * Finds the addresses for a NUL-terminated reading such as "１００−０００１",
 * and stores it as a postcode, "100-0001".
 */
static struct range
find_addresses(const struct dict_table *table, const char *reading, char postcode[POSTCODE_SIZE])
{
	to_halfwidth(postcode, POSTCODE_SIZE, reading);
	return dict_find(table, postcode, strlen(postcode));
}

/* Adds the addresses if the reading is a postcode, and the first one with the postcode. */
static void
add_addresses(struct segment *seg, const struct dict_table *table, const char *reading)
{
	char postcode[POSTCODE_SIZE];
	struct range r = find_addresses(table, reading, postcode);
	for (uint32_t i = r.begin; i < r.end && !is_full(seg); i++) {
		char address[DICT_STRING_SIZE];
		dict_surface(table, dict_entry(table, i).surface, address);
		segment_add_candidate(seg, address);
		if (i == r.begin) {
			str_append(postcode, sizeof(postcode), "　");
			add_candidate(seg, postcode, address, false);
		}
	}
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
 * Adds the forms of the number at the beginning of the best path of a segment if
 * it is typed in digits, unless there are more digits after it, as in "3.14".
 * Dates and other radixes are only offered when nothing else is converted.
 */
static void
add_typed_number(struct segment *seg, const struct input *input, const struct node *nodes,
		int num_nodes, const char *suffix)
{
	for (int i = 0; i < num_nodes; i++) {
		if ((nodes[i].type == NODE_DIGITS) != (i == 0)) {
			return;
		}
	}
	char digits[READING_MAX * 4 + 1] = "", arabic[READING_MAX * 4 + 1];
	append_surface(digits, sizeof(digits), &nodes[0], input);
	to_halfwidth(arabic, sizeof(arabic), digits);
	add_digits(seg, arabic, suffix);

	const char *rest = input->reading + input->offsets[nodes[0].end];
	bool is_year = !strncmp(rest, "ねん", strlen("ねん"))
		&& (strlen(arabic) == 3 || strlen(arabic) == 4);
	if (is_year) {
		struct texts eras = {0};
		era_from_year(&eras, atoi(arabic));
		add_texts(seg, &eras, suffix, false);
	}
	struct texts forms;
	number_forms(&forms, arabic);
	add_texts(seg, &forms, suffix, false);
	if (nodes[0].begin == 0 && *rest == '\0') {
		struct texts others = {0};
		date_from_digits(&others, arabic);
		number_radixes(&others, arabic);
		add_texts(seg, &others, suffix, false);
	}
}

/*
 * Fills the candidates of a segment whose best path is nodes[0..num_nodes).
 * Candidates are the addresses if the reading is a postcode, the best path,
 * other paths ranked by the costs in this context, the best path with its first
 * word replaced with dates or forms of a number, and symbols, emoji,
 * emoticons and single kanji for the whole segment.
 */
static void
fill_candidates(struct segment *seg, const struct input *input, const struct node *nodes,
		int num_nodes, uint16_t prev_rid, uint16_t next_lid)
{
	const struct dict *dict = input->dict;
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
	append_surface(text, sizeof(text), &nodes[0], input);
	for (int i = 1; i < num_nodes; i++) {
		append_surface(suffix, sizeof(suffix), &nodes[i], input);
	}
	str_append(text, sizeof(text), suffix);

	char seg_reading[READING_MAX * 4 + 1] = "";
	memcpy(seg_reading, input->reading + input->offsets[seg->begin],
		input_size(input, seg->begin, seg->end));
	add_addresses(seg, &dict->tables[DICT_ADDRESS], seg_reading);
	struct pending_forms pending = {0};
	add_word_candidate(seg, input, nodes[0].end, text, &pending);
	add_typed_number(seg, input, nodes, num_nodes, suffix);

	const struct dict_table *symbols = &dict->tables[DICT_SYMBOL];
	const struct dict_table *emoji = &dict->tables[DICT_EMOJI];
	const struct dict_table *emoticons = &dict->tables[DICT_EMOTICON];
	/*
	 * Like mozc, offer symbols after the single kanji and kana that follow, as
	 * symbols include rare kanji such as "齒" for "は", but not after emoji.
	 */
	struct range found_emoji = find_symbols(emoji, seg_reading);
	int max_position = found_emoji.begin < found_emoji.end ? EMOJI_POSITION : CANDIDATES_MAX;
	struct texts dates;
	date_find(&dates, input->date_formats, seg_reading,
		input_size(input, seg->begin, nodes[0].end));
	struct texts years = {0};
	era_to_year(&years, seg_reading);

	struct lattice lattice;
	build_lattice(&lattice, input, seg->begin, seg->end, prev_rid);
	struct path_search search = {0};
	int found[MAX_EXTENSIONS];
	int num_found = find_paths(&search, &lattice, nodes, num_nodes, next_lid, found);

	bool added_dates = false, added_forms = false, added_symbols = false;
	for (int i = 0; i <= num_found && !is_full(seg); i++) {
		bool is_last = i == num_found;
		text[0] = '\0';
		for (int p = is_last ? -1 : found[i]; p >= 0; p = search.paths[p].next) {
			append_surface(text, sizeof(text), &lattice.nodes[search.paths[p].node], input);
		}
		if (!added_dates && (is_last || seg->num_candidates >= DATE_POSITION)) {
			add_texts(seg, &dates, suffix, true);
			add_texts(seg, &years, "", false);
			added_dates = true;
		}
		if (!added_forms && pending.forms.num > 0
				&& (is_last || seg->num_candidates >= pending.position)) {
			add_texts(seg, &pending.forms, pending.rest, false);
			added_forms = true;
		}
		if (!added_symbols && (is_last || seg->num_candidates >= max_position
				|| (seg->num_candidates >= SYMBOL_POSITION
					&& !is_single_kanji_or_kana(text)))) {
			add_symbols(seg, symbols, seg_reading, PROMOTED_SYMBOLS);
			add_symbols(seg, emoji, seg_reading, PROMOTED_EMOJI);
			add_symbols(seg, emoticons, seg_reading, PROMOTED_EMOTICONS);
			added_symbols = true;
		}
		if (!is_last) {
			int content_end = lattice.nodes[search.paths[found[i]].node].end;
			add_word_candidate(seg, input, content_end, text, &pending);
		}
	}
	add_symbols(seg, symbols, seg_reading, CANDIDATES_MAX);
	add_symbols(seg, emoji, seg_reading, CANDIDATES_MAX);
	add_symbols(seg, emoticons, seg_reading, CANDIDATES_MAX);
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
convert(const struct dict *dict, const struct date_formats *date_formats,
		const char *reading, int begin, uint16_t prev_rid, struct segment *segs, int num_fixed)
{
	struct input input = {.dict = dict, .date_formats = date_formats, .reading = reading};
	int len = utf8_offsets(reading, input.offsets, READING_MAX);
	assert(len >= 0);

	/* Keep a reading of symbols together, e.g. "ー＞" for "→", a postcode, and a year */
	const char *rest = reading + input.offsets[begin];
	struct range symbols = find_symbols(&dict->tables[DICT_SYMBOL], rest);
	char postcode[POSTCODE_SIZE];
	struct range addresses = find_addresses(&dict->tables[DICT_ADDRESS], rest, postcode);
	struct texts years = {0};
	era_to_year(&years, rest);
	if (num_fixed == 0 && (symbols.begin < symbols.end || addresses.begin < addresses.end
				|| years.num > 0)) {
		segs[0].begin = begin;
		segs[0].end = len;
		num_fixed = 1;
	}

	struct node path[READING_MAX];
	int path_len = 0;
	uint16_t rid = prev_rid;
	for (int i = 0; i < num_fixed; i++) {
		path_len += viterbi(&input, segs[i].begin, segs[i].end, rid, path + path_len);
		rid = path[path_len - 1].rid;
	}

	int num_segs = num_fixed;
	int free_begin = num_fixed > 0 ? segs[num_fixed - 1].end : begin;
	if (free_begin < len) {
		int i = path_len;
		path_len += viterbi(&input, free_begin, len, rid, path + path_len);
		for (; i < path_len; i++) {
			if (path[i].begin == free_begin
					|| is_segment_boundary(dict, &path[i - 1], &path[i])) {
				segs[num_segs++].begin = path[i].begin;
			}
			segs[num_segs - 1].end = path[i].end;
		}
	}

	for (int i = 0, first = 0, last; i < num_segs; i++, first = last) {
		for (last = first; last < path_len && path[last].end <= segs[i].end; last++) {
		}
		fill_candidates(&segs[i], &input, path + first, last - first,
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
