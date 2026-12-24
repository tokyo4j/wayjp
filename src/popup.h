#ifndef WAYJP_POPUP_H
#define WAYJP_POPUP_H

#include <pango/pango.h>
#include <wayland-client.h>
#include "converter.h"
#include "engine.h"
#include "fractional-scale-v1-client-protocol.h"
#include "input-method-unstable-v1-client-protocol.h"
#include "viewporter-client-protocol.h"

#define COLUMNS_MAX 4
#define CELLS_MAX (COLUMNS_MAX * CANDIDATES_PER_COLUMN)

/* Window for candidates or the input mode, shown as an input panel overlay */
struct popup {
	struct wl_shm *shm;
	struct wl_surface *surface;
	struct zwp_input_panel_surface_v1 *panel_surface;
	struct wp_viewport *viewport;
	PangoFontDescription *font;
	uint32_t scale;  /* in 1/120, as told by the compositor */
	/* Candidates or the mode, filling each column from the top. Empty while hidden. */
	char cells[CELLS_MAX][TEXT_MAX];
	int num_cells;
	int selected_cell;  /* or -1 if none */
	char footer[32];  /* position of the selected cell among all candidates */
};

void popup_init(struct popup *popup, struct wl_compositor *compositor, struct wl_shm *shm,
	struct zwp_input_panel_v1 *panel, struct wp_viewporter *viewporter,
	struct wp_fractional_scale_manager_v1 *scale_manager, const char *font);
void popup_hide(struct popup *popup);
/*
 * Shows the column of candidates containing the selected one, along with the
 * columns around it if multi_column. Hides the popup if seg is NULL.
 */
void popup_show_candidates(struct popup *popup, const struct segment *seg, bool multi_column);
void popup_show_mode(struct popup *popup, const char *label);

#endif
