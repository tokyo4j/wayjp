#define _GNU_SOURCE
#include <assert.h>
#include <pango/pangocairo.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <unistd.h>
#include "popup.h"

#define PADDING 4
#define BORDER 1
#define SCALE_UNIT 120  /* of fractional-scale-v1 */

struct buffer {
	struct wl_buffer *wl_buffer;
	void *data;
	size_t size;
};

static void
handle_buffer_release(void *data, struct wl_buffer *wl_buffer)
{
	struct buffer *buffer = data;
	wl_buffer_destroy(buffer->wl_buffer);
	munmap(buffer->data, buffer->size);
	free(buffer);
}

static const struct wl_buffer_listener buffer_listener = {
	.release = handle_buffer_release,
};

static struct buffer *
create_buffer(struct wl_shm *shm, int width, int height)
{
	int stride = width * 4;
	size_t size = stride * height;
	int fd = memfd_create("wayjp-popup", MFD_CLOEXEC);
	assert(fd >= 0);
	int ret = ftruncate(fd, size);
	assert(ret == 0);

	struct buffer *buffer = calloc(1, sizeof(*buffer));
	buffer->size = size;
	buffer->data = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
	assert(buffer->data != MAP_FAILED);
	struct wl_shm_pool *pool = wl_shm_create_pool(shm, fd, size);
	buffer->wl_buffer = wl_shm_pool_create_buffer(pool, 0, width, height, stride,
		WL_SHM_FORMAT_ARGB8888);
	wl_buffer_add_listener(buffer->wl_buffer, &buffer_listener, buffer);
	wl_shm_pool_destroy(pool);
	close(fd);
	return buffer;
}

/* Lets everything be drawn in logical pixels */
static cairo_t *
create_scaled_cairo(cairo_surface_t *surface, const struct popup *popup)
{
	double scale = (double)popup->scale / SCALE_UNIT;
	cairo_t *cr = cairo_create(surface);
	cairo_scale(cr, scale, scale);
	return cr;
}

/* Converts a logical size to that of the buffer, rounding as fractional-scale-v1 requires. */
static int
scale_size(const struct popup *popup, int size)
{
	return (size * popup->scale + SCALE_UNIT / 2) / SCALE_UNIT;
}

static PangoLayout *
create_layout(cairo_t *cr, const struct popup *popup, const char *text)
{
	PangoLayout *layout = pango_cairo_create_layout(cr);
	pango_layout_set_font_description(layout, popup->font);
	pango_layout_set_text(layout, text, -1);
	return layout;
}

/* Size of a line of text in logical pixels */
struct extents {
	int width;
	int ascent, descent;  /* from the baseline */
};

/* Enlarges the extents to fit the text */
static void
fit_text(cairo_t *cr, const struct popup *popup, const char *text, struct extents *extents)
{
	PangoLayout *layout = create_layout(cr, popup, text);
	int width, height;
	pango_layout_get_pixel_size(layout, &width, &height);
	int ascent = PANGO_PIXELS_CEIL(pango_layout_get_baseline(layout));
	int descent = height - ascent;
	extents->width = width > extents->width ? width : extents->width;
	extents->ascent = ascent > extents->ascent ? ascent : extents->ascent;
	extents->descent = descent > extents->descent ? descent : extents->descent;
	g_object_unref(layout);
}

static void
draw_text(cairo_t *cr, const struct popup *popup, const char *text, int x, int baseline)
{
	PangoLayout *layout = create_layout(cr, popup, text);
	cairo_move_to(cr, x, baseline);
	pango_cairo_show_layout_line(cr, pango_layout_get_line_readonly(layout, 0));
	g_object_unref(layout);
}

static void
draw(struct popup *popup)
{
	int num_columns = (popup->num_cells + CANDIDATES_PER_COLUMN - 1) / CANDIDATES_PER_COLUMN;
	int num_rows = num_columns > 1 ? CANDIDATES_PER_COLUMN : popup->num_cells;
	/* The numbers and the footer are only for selecting a candidate */
	bool selecting = popup->selected_cell >= 0;

	/* Measure the texts. All rows have the same height. */
	cairo_surface_t *dummy = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 1, 1);
	cairo_t *cr = create_scaled_cairo(dummy, popup);
	struct extents row = {0};
	int number_width = 0, footer_width = 0;
	if (selecting) {
		fit_text(cr, popup, "0  ", &row);
		number_width = row.width;
		row.width = 0;
		fit_text(cr, popup, popup->footer, &row);
		footer_width = row.width;
	}
	/* Each column has padding on both sides, which is highlighted with the text */
	int column_x[COLUMNS_MAX + 1] = {BORDER};
	for (int i = 0; i < num_columns; i++) {
		row.width = 0;
		for (int j = i * CANDIDATES_PER_COLUMN;
				j < popup->num_cells && j < (i + 1) * CANDIDATES_PER_COLUMN; j++) {
			fit_text(cr, popup, popup->cells[j], &row);
		}
		column_x[i + 1] = column_x[i] + number_width + row.width + 2 * PADDING;
	}
	cairo_destroy(cr);
	cairo_surface_destroy(dummy);

	/* The last column fills the space left by a wider footer */
	int footer_end = BORDER + footer_width + 2 * PADDING;
	if (column_x[num_columns] < footer_end) {
		column_x[num_columns] = footer_end;
	}
	int row_height = row.ascent + row.descent;

	int width = column_x[num_columns] + BORDER;
	int height = (num_rows + selecting) * row_height + 2 * (PADDING + BORDER);
	int buffer_width = scale_size(popup, width);
	int buffer_height = scale_size(popup, height);
	struct buffer *buffer = create_buffer(popup->shm, buffer_width, buffer_height);
	cairo_surface_t *surface = cairo_image_surface_create_for_data(buffer->data,
		CAIRO_FORMAT_ARGB32, buffer_width, buffer_height, buffer_width * 4);
	cr = create_scaled_cairo(surface, popup);

	cairo_set_source_rgb(cr, 0.6, 0.6, 0.6);
	cairo_paint(cr);
	cairo_set_source_rgb(cr, 1, 1, 1);
	cairo_rectangle(cr, BORDER, BORDER, width - 2 * BORDER, height - 2 * BORDER);
	cairo_fill(cr);

	for (int i = 0; i < popup->num_cells; i++) {
		int column = i / CANDIDATES_PER_COLUMN;
		int x = column_x[column];
		int y = BORDER + PADDING + i % CANDIDATES_PER_COLUMN * row_height;
		if (i == popup->selected_cell) {
			cairo_set_source_rgb(cr, 0.22, 0.45, 0.85);
			cairo_rectangle(cr, x, y, column_x[column + 1] - x, row_height);
			cairo_fill(cr);
			cairo_set_source_rgb(cr, 1, 1, 1);
		} else {
			cairo_set_source_rgb(cr, 0, 0, 0);
		}
		int text_x = x + PADDING;
		/* Only those in the column of the selected one can be picked by numbers */
		if (selecting && column == popup->selected_cell / CANDIDATES_PER_COLUMN) {
			char number[] = {'1' + i % CANDIDATES_PER_COLUMN, '\0'};
			draw_text(cr, popup, number, text_x, y + row.ascent);
		}
		draw_text(cr, popup, popup->cells[i], text_x + number_width, y + row.ascent);
	}
	if (selecting) {
		cairo_set_source_rgb(cr, 0.4, 0.4, 0.4);
		draw_text(cr, popup, popup->footer, BORDER + PADDING,
			BORDER + PADDING + num_rows * row_height + row.ascent);
	}
	cairo_destroy(cr);
	cairo_surface_flush(surface);
	cairo_surface_destroy(surface);

	wl_surface_attach(popup->surface, buffer->wl_buffer, 0, 0);
	wp_viewport_set_destination(popup->viewport, width, height);
	wl_surface_damage(popup->surface, 0, 0, width, height);
	wl_surface_commit(popup->surface);
}

static void
handle_preferred_scale(void *data, struct wp_fractional_scale_v1 *fractional_scale, uint32_t scale)
{
	struct popup *popup = data;
	popup->scale = scale;
	if (popup->num_cells > 0) {
		draw(popup);
	}
}

static const struct wp_fractional_scale_v1_listener fractional_scale_listener = {
	.preferred_scale = handle_preferred_scale,
};

void
popup_init(struct popup *popup, struct wl_compositor *compositor, struct wl_shm *shm,
		struct zwp_input_panel_v1 *panel, struct wp_viewporter *viewporter,
		struct wp_fractional_scale_manager_v1 *scale_manager, const char *font)
{
	popup->shm = shm;
	popup->surface = wl_compositor_create_surface(compositor);
	popup->panel_surface = zwp_input_panel_v1_get_input_panel_surface(panel, popup->surface);
	zwp_input_panel_surface_v1_set_overlay_panel(popup->panel_surface);
	popup->viewport = wp_viewporter_get_viewport(viewporter, popup->surface);
	popup->font = pango_font_description_from_string(font);
	popup->scale = SCALE_UNIT;
	struct wp_fractional_scale_v1 *fractional_scale =
		wp_fractional_scale_manager_v1_get_fractional_scale(scale_manager, popup->surface);
	wp_fractional_scale_v1_add_listener(fractional_scale, &fractional_scale_listener, popup);
}

void
popup_hide(struct popup *popup)
{
	popup->num_cells = 0;
	wl_surface_attach(popup->surface, NULL, 0, 0);
	wl_surface_commit(popup->surface);
}

void
popup_show_candidates(struct popup *popup, const struct segment *seg, bool multi_column)
{
	if (!seg) {
		popup_hide(popup);
		return;
	}

	int max_cells = multi_column ? CELLS_MAX : CANDIDATES_PER_COLUMN;
	int first = seg->selected / max_cells * max_cells;
	int count = seg->num_candidates - first;
	popup->num_cells = count < max_cells ? count : max_cells;
	popup->selected_cell = seg->selected - first;
	for (int i = 0; i < popup->num_cells; i++) {
		snprintf(popup->cells[i], TEXT_MAX, "%s", segment_candidate(seg, first + i));
	}
	snprintf(popup->footer, sizeof(popup->footer), "%d/%d",
		seg->selected + 1, seg->num_candidates);
	draw(popup);
}

void
popup_show_mode(struct popup *popup, const char *label)
{
	snprintf(popup->cells[0], TEXT_MAX, "%s", label);
	popup->num_cells = 1;
	popup->selected_cell = -1;
	draw(popup);
}
