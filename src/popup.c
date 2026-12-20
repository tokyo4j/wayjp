#define _GNU_SOURCE
#include <assert.h>
#include <pango/pangocairo.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <unistd.h>
#include "engine.h"
#include "popup.h"

#define FONT "Sans 12"
#define PADDING 4
#define BORDER 1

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

void
popup_init(struct popup *popup, struct wl_compositor *compositor, struct wl_shm *shm,
		struct zwp_input_panel_v1 *panel)
{
	popup->shm = shm;
	popup->surface = wl_compositor_create_surface(compositor);
	popup->panel_surface = zwp_input_panel_v1_get_input_panel_surface(panel, popup->surface);
	zwp_input_panel_surface_v1_set_overlay_panel(popup->panel_surface);
	popup->font = pango_font_description_from_string(FONT);
}

static PangoLayout *
create_layout(cairo_t *cr, const struct popup *popup, const char *text)
{
	PangoLayout *layout = pango_cairo_create_layout(cr);
	pango_layout_set_font_description(layout, popup->font);
	pango_layout_set_text(layout, text, -1);
	return layout;
}

void
popup_update(struct popup *popup, const struct segment *seg)
{
	if (!seg) {
		wl_surface_attach(popup->surface, NULL, 0, 0);
		wl_surface_commit(popup->surface);
		return;
	}

	int first = seg->selected / CANDIDATES_PER_PAGE * CANDIDATES_PER_PAGE;
	int count = seg->num_candidates - first;
	if (count > CANDIDATES_PER_PAGE) {
		count = CANDIDATES_PER_PAGE;
	}

	/* Rows of candidates with their numbers, followed by the position */
	char rows[CANDIDATES_PER_PAGE + 1][CANDIDATE_POOL_SIZE];
	int num_rows = count + 1;
	for (int i = 0; i < count; i++) {
		snprintf(rows[i], sizeof(rows[i]), "%d  %s", i + 1, segment_candidate(seg, first + i));
	}
	snprintf(rows[count], sizeof(rows[count]), "%d/%d", seg->selected + 1, seg->num_candidates);

	/* Measure the rows */
	cairo_surface_t *dummy = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 1, 1);
	cairo_t *cr = cairo_create(dummy);
	int row_width = 0, row_height = 0;
	for (int i = 0; i < num_rows; i++) {
		PangoLayout *layout = create_layout(cr, popup, rows[i]);
		int w, h;
		pango_layout_get_pixel_size(layout, &w, &h);
		row_width = w > row_width ? w : row_width;
		row_height = h > row_height ? h : row_height;
		g_object_unref(layout);
	}
	cairo_destroy(cr);
	cairo_surface_destroy(dummy);

	int width = row_width + 2 * (PADDING + BORDER);
	int height = num_rows * row_height + 2 * (PADDING + BORDER);
	struct buffer *buffer = create_buffer(popup->shm, width, height);
	cairo_surface_t *surface = cairo_image_surface_create_for_data(buffer->data,
		CAIRO_FORMAT_ARGB32, width, height, width * 4);
	cr = cairo_create(surface);

	cairo_set_source_rgb(cr, 0.6, 0.6, 0.6);
	cairo_paint(cr);
	cairo_set_source_rgb(cr, 1, 1, 1);
	cairo_rectangle(cr, BORDER, BORDER, width - 2 * BORDER, height - 2 * BORDER);
	cairo_fill(cr);

	for (int i = 0; i < num_rows; i++) {
		int y = BORDER + PADDING + i * row_height;
		bool selected = first + i == seg->selected && i < count;
		if (selected) {
			cairo_set_source_rgb(cr, 0.22, 0.45, 0.85);
			cairo_rectangle(cr, BORDER, y, width - 2 * BORDER, row_height);
			cairo_fill(cr);
		}
		if (selected) {
			cairo_set_source_rgb(cr, 1, 1, 1);
		} else if (i == count) {
			cairo_set_source_rgb(cr, 0.4, 0.4, 0.4);
		} else {
			cairo_set_source_rgb(cr, 0, 0, 0);
		}
		cairo_move_to(cr, BORDER + PADDING, y);
		PangoLayout *layout = create_layout(cr, popup, rows[i]);
		pango_cairo_show_layout(cr, layout);
		g_object_unref(layout);
	}
	cairo_destroy(cr);
	cairo_surface_flush(surface);
	cairo_surface_destroy(surface);

	wl_surface_attach(popup->surface, buffer->wl_buffer, 0, 0);
	wl_surface_damage(popup->surface, 0, 0, width, height);
	wl_surface_commit(popup->surface);
}
