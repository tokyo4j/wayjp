#ifndef WAYJP_POPUP_H
#define WAYJP_POPUP_H

#include <pango/pango.h>
#include <wayland-client.h>
#include "converter.h"
#include "engine.h"
#include "fractional-scale-v1-client-protocol.h"
#include "input-method-unstable-v1-client-protocol.h"
#include "viewporter-client-protocol.h"

enum row_style {
	ROW_NORMAL,
	ROW_SELECTED,
	ROW_DIM,
};

struct row {
	char text[TEXT_MAX];
	enum row_style style;
};

/* Window for candidates or the input mode, shown as an input panel overlay */
struct popup {
	struct wl_shm *shm;
	struct wl_surface *surface;
	struct zwp_input_panel_surface_v1 *panel_surface;
	struct wp_viewport *viewport;
	PangoFontDescription *font;
	uint32_t scale;  /* in 1/120, as told by the compositor */
	/* Candidates and their position. Empty while hidden. */
	struct row rows[CANDIDATES_PER_PAGE + 1];
	int num_rows;
};

void popup_init(struct popup *popup, struct wl_compositor *compositor, struct wl_shm *shm,
	struct zwp_input_panel_v1 *panel, struct wp_viewporter *viewporter,
	struct wp_fractional_scale_manager_v1 *scale_manager, const char *font);
void popup_hide(struct popup *popup);
/* Shows the page of candidates containing the selected one, or hides if seg is NULL. */
void popup_show_candidates(struct popup *popup, const struct segment *seg);
void popup_show_mode(struct popup *popup, const char *label);

#endif
