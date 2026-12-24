#ifndef WAYJP_POPUP_H
#define WAYJP_POPUP_H

#include <pango/pango.h>
#include <wayland-client.h>
#include "converter.h"
#include "input-method-unstable-v1-client-protocol.h"

/* Window for candidates or the input mode, shown as an input panel overlay */
struct popup {
	struct wl_shm *shm;
	struct wl_surface *surface;
	struct zwp_input_panel_surface_v1 *panel_surface;
	PangoFontDescription *font;
};

void popup_init(struct popup *popup, struct wl_compositor *compositor, struct wl_shm *shm,
	struct zwp_input_panel_v1 *panel);
void popup_hide(struct popup *popup);
/* Shows the page of candidates containing the selected one, or hides if seg is NULL. */
void popup_show_candidates(struct popup *popup, const struct segment *seg);
void popup_show_mode(struct popup *popup, const char *label);

#endif
