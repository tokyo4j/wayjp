#include <assert.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/timerfd.h>
#include <unistd.h>
#include <wayland-client.h>
#include <xkbcommon/xkbcommon.h>
#include "dict.h"
#include "engine.h"
#include "input-method-unstable-v1-client-protocol.h"
#include "popup.h"
#include "text-input-unstable-v1-client-protocol.h"

#define KEY_COUNT 0x300  /* KEY_CNT in linux/input-event-codes.h */
/*
 * The grabbed keyboard has the version of the context, 1, which lacks
 * repeat_info, so the repeat is usually not told.
 */
#define DEFAULT_REPEAT_RATE 25
#define DEFAULT_REPEAT_DELAY 600

struct wayjp {
	struct wl_display *display;
	struct wl_compositor *compositor;
	struct wl_shm *shm;
	struct zwp_input_method_v1 *input_method;
	struct zwp_input_panel_v1 *input_panel;

	/* Valid while activated */
	struct zwp_input_method_context_v1 *context;
	uint32_t serial;  /* from commit_state */
	struct wl_keyboard *keyboard;

	struct xkb_context *xkb_context;
	struct xkb_keymap *keymap;
	struct xkb_state *xkb_state;
	/* Pressed keys handled by the engine, whose releases are not forwarded */
	bool consumed[KEY_COUNT];

	int repeat_fd;
	int32_t repeat_rate;   /* keys per second */
	int32_t repeat_delay;  /* ms */
	uint32_t repeat_key;

	struct popup popup;
	struct engine *engine;
};

/* Sends the engine's state to the compositor */
static void
update(struct wayjp *wayjp)
{
	struct engine *engine = wayjp->engine;
	struct zwp_input_method_context_v1 *context = wayjp->context;

	if (engine->commit[0] != '\0') {
		zwp_input_method_context_v1_commit_string(context, wayjp->serial, engine->commit);
		engine->commit[0] = '\0';
	}

	struct preedit preedit;
	engine_preedit(engine, &preedit);
	int len = strlen(preedit.text);
	uint32_t ranges[][3] = {
		{0, preedit.focus_begin, ZWP_TEXT_INPUT_V1_PREEDIT_STYLE_UNDERLINE},
		{preedit.focus_begin, preedit.focus_end, ZWP_TEXT_INPUT_V1_PREEDIT_STYLE_SELECTION},
		{preedit.focus_end, len, ZWP_TEXT_INPUT_V1_PREEDIT_STYLE_UNDERLINE},
	};
	for (int i = 0; i < 3; i++) {
		if (ranges[i][1] > ranges[i][0]) {
			zwp_input_method_context_v1_preedit_styling(context,
				ranges[i][0], ranges[i][1] - ranges[i][0], ranges[i][2]);
		}
	}
	zwp_input_method_context_v1_preedit_cursor(context, preedit.cursor);
	zwp_input_method_context_v1_preedit_string(context, wayjp->serial, preedit.text, preedit.text);

	popup_update(&wayjp->popup, engine_candidates(engine));
}

static uint32_t
engine_modifiers(struct xkb_state *state)
{
	uint32_t modifiers = 0;
	if (xkb_state_mod_name_is_active(state, XKB_MOD_NAME_SHIFT, XKB_STATE_MODS_EFFECTIVE) > 0) {
		modifiers |= ENGINE_SHIFT;
	}
	if (xkb_state_mod_name_is_active(state, XKB_MOD_NAME_CTRL, XKB_STATE_MODS_EFFECTIVE) > 0) {
		modifiers |= ENGINE_CTRL;
	}
	if (xkb_state_mod_name_is_active(state, XKB_MOD_NAME_ALT, XKB_STATE_MODS_EFFECTIVE) > 0) {
		modifiers |= ENGINE_ALT;
	}
	return modifiers;
}

/* Passes the key to the engine and returns whether it was handled. */
static bool
process_key(struct wayjp *wayjp, uint32_t key)
{
	xkb_keysym_t sym = xkb_state_key_get_one_sym(wayjp->xkb_state, key + 8);
	bool handled = engine_key(wayjp->engine, sym, engine_modifiers(wayjp->xkb_state));
	/* An unhandled key may commit the composition, which precedes the key */
	if (handled || wayjp->engine->commit[0] != '\0') {
		update(wayjp);
	}
	return handled;
}

static void
set_repeat_timer(struct wayjp *wayjp, int32_t delay_ms, int32_t interval_ms)
{
	struct itimerspec spec = {
		.it_value = {delay_ms / 1000, delay_ms % 1000 * 1000000},
		.it_interval = {interval_ms / 1000, interval_ms % 1000 * 1000000},
	};
	timerfd_settime(wayjp->repeat_fd, 0, &spec, NULL);
}

static void
handle_repeat(struct wayjp *wayjp)
{
	uint64_t expirations;
	if (read(wayjp->repeat_fd, &expirations, sizeof(expirations)) == sizeof(expirations)) {
		process_key(wayjp, wayjp->repeat_key);
	}
}

static void
handle_keymap(void *data, struct wl_keyboard *keyboard, uint32_t format, int32_t fd, uint32_t size)
{
	struct wayjp *wayjp = data;
	assert(format == WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1);
	char *map = mmap(NULL, size, PROT_READ, MAP_PRIVATE, fd, 0);
	close(fd);
	assert(map != MAP_FAILED);

	xkb_state_unref(wayjp->xkb_state);
	xkb_keymap_unref(wayjp->keymap);
	wayjp->keymap = xkb_keymap_new_from_string(wayjp->xkb_context, map,
		XKB_KEYMAP_FORMAT_TEXT_V1, XKB_KEYMAP_COMPILE_NO_FLAGS);
	munmap(map, size);
	assert(wayjp->keymap);
	wayjp->xkb_state = xkb_state_new(wayjp->keymap);
}

static void
handle_enter(void *data, struct wl_keyboard *keyboard, uint32_t serial,
		struct wl_surface *surface, struct wl_array *keys)
{
}

static void
handle_leave(void *data, struct wl_keyboard *keyboard, uint32_t serial, struct wl_surface *surface)
{
}

static void
handle_key(void *data, struct wl_keyboard *keyboard, uint32_t serial, uint32_t time,
		uint32_t key, uint32_t state)
{
	struct wayjp *wayjp = data;
	assert(key < KEY_COUNT);

	if (state == WL_KEYBOARD_KEY_STATE_PRESSED) {
		set_repeat_timer(wayjp, 0, 0);
		wayjp->consumed[key] = process_key(wayjp, key);
		if (wayjp->consumed[key] && wayjp->repeat_rate > 0
				&& xkb_keymap_key_repeats(wayjp->keymap, key + 8)) {
			wayjp->repeat_key = key;
			set_repeat_timer(wayjp, wayjp->repeat_delay, 1000 / wayjp->repeat_rate);
		}
		if (wayjp->consumed[key]) {
			return;
		}
	} else {
		if (key == wayjp->repeat_key) {
			set_repeat_timer(wayjp, 0, 0);
		}
		if (wayjp->consumed[key]) {
			wayjp->consumed[key] = false;
			return;
		}
	}
	zwp_input_method_context_v1_key(wayjp->context, serial, time, key, state);
}

static void
handle_modifiers(void *data, struct wl_keyboard *keyboard, uint32_t serial,
		uint32_t depressed, uint32_t latched, uint32_t locked, uint32_t group)
{
	struct wayjp *wayjp = data;
	xkb_state_update_mask(wayjp->xkb_state, depressed, latched, locked, 0, 0, group);
	zwp_input_method_context_v1_modifiers(wayjp->context, serial,
		depressed, latched, locked, group);
}

static void
handle_repeat_info(void *data, struct wl_keyboard *keyboard, int32_t rate, int32_t delay)
{
	struct wayjp *wayjp = data;
	wayjp->repeat_rate = rate;
	wayjp->repeat_delay = delay;
}

static const struct wl_keyboard_listener keyboard_listener = {
	.keymap = handle_keymap,
	.enter = handle_enter,
	.leave = handle_leave,
	.key = handle_key,
	.modifiers = handle_modifiers,
	.repeat_info = handle_repeat_info,
};

static void
handle_surrounding_text(void *data, struct zwp_input_method_context_v1 *context,
		const char *text, uint32_t cursor, uint32_t anchor)
{
}

static void
handle_reset(void *data, struct zwp_input_method_context_v1 *context)
{
	struct wayjp *wayjp = data;
	engine_reset(wayjp->engine);
	popup_update(&wayjp->popup, NULL);
}

static void
handle_content_type(void *data, struct zwp_input_method_context_v1 *context,
		uint32_t hint, uint32_t purpose)
{
}

static void
handle_invoke_action(void *data, struct zwp_input_method_context_v1 *context,
		uint32_t button, uint32_t index)
{
}

static void
handle_commit_state(void *data, struct zwp_input_method_context_v1 *context, uint32_t serial)
{
	struct wayjp *wayjp = data;
	wayjp->serial = serial;
}

static void
handle_preferred_language(void *data, struct zwp_input_method_context_v1 *context,
		const char *language)
{
}

static const struct zwp_input_method_context_v1_listener context_listener = {
	.surrounding_text = handle_surrounding_text,
	.reset = handle_reset,
	.content_type = handle_content_type,
	.invoke_action = handle_invoke_action,
	.commit_state = handle_commit_state,
	.preferred_language = handle_preferred_language,
};

static void
deactivate(struct wayjp *wayjp)
{
	if (!wayjp->context) {
		return;
	}
	set_repeat_timer(wayjp, 0, 0);
	memset(wayjp->consumed, 0, sizeof(wayjp->consumed));
	/* The grabbed keyboard is version 1, which has no release request */
	wl_keyboard_destroy(wayjp->keyboard);
	zwp_input_method_context_v1_destroy(wayjp->context);
	wayjp->keyboard = NULL;
	wayjp->context = NULL;
	engine_reset(wayjp->engine);
	popup_update(&wayjp->popup, NULL);
}

static void
handle_activate(void *data, struct zwp_input_method_v1 *input_method,
		struct zwp_input_method_context_v1 *context)
{
	struct wayjp *wayjp = data;
	deactivate(wayjp);
	wayjp->context = context;
	wayjp->serial = 0;
	zwp_input_method_context_v1_add_listener(context, &context_listener, wayjp);
	wayjp->keyboard = zwp_input_method_context_v1_grab_keyboard(context);
	wl_keyboard_add_listener(wayjp->keyboard, &keyboard_listener, wayjp);
}

static void
handle_deactivate(void *data, struct zwp_input_method_v1 *input_method,
		struct zwp_input_method_context_v1 *context)
{
	struct wayjp *wayjp = data;
	if (context == wayjp->context) {
		deactivate(wayjp);
	}
}

static const struct zwp_input_method_v1_listener input_method_listener = {
	.activate = handle_activate,
	.deactivate = handle_deactivate,
};

static void
handle_global(void *data, struct wl_registry *registry, uint32_t name,
		const char *interface, uint32_t version)
{
	struct wayjp *wayjp = data;
	if (!strcmp(interface, wl_compositor_interface.name)) {
		wayjp->compositor = wl_registry_bind(registry, name, &wl_compositor_interface, 1);
	} else if (!strcmp(interface, wl_shm_interface.name)) {
		wayjp->shm = wl_registry_bind(registry, name, &wl_shm_interface, 1);
	} else if (!strcmp(interface, zwp_input_method_v1_interface.name)) {
		wayjp->input_method = wl_registry_bind(registry, name,
			&zwp_input_method_v1_interface, 1);
	} else if (!strcmp(interface, zwp_input_panel_v1_interface.name)) {
		wayjp->input_panel = wl_registry_bind(registry, name,
			&zwp_input_panel_v1_interface, 1);
	}
}

static void
handle_global_remove(void *data, struct wl_registry *registry, uint32_t name)
{
}

static const struct wl_registry_listener registry_listener = {
	.global = handle_global,
	.global_remove = handle_global_remove,
};

static void
run(struct wayjp *wayjp)
{
	struct pollfd fds[] = {
		{.fd = wl_display_get_fd(wayjp->display), .events = POLLIN},
		{.fd = wayjp->repeat_fd, .events = POLLIN},
	};
	while (true) {
		while (wl_display_prepare_read(wayjp->display) != 0) {
			wl_display_dispatch_pending(wayjp->display);
		}
		if (wl_display_flush(wayjp->display) < 0) {
			wl_display_cancel_read(wayjp->display);
			break;
		}
		if (poll(fds, 2, -1) < 0) {
			wl_display_cancel_read(wayjp->display);
			continue;
		}
		if (fds[0].revents & POLLIN) {
			if (wl_display_read_events(wayjp->display) < 0) {
				break;
			}
		} else {
			wl_display_cancel_read(wayjp->display);
		}
		if (fds[0].revents & (POLLERR | POLLHUP)) {
			break;
		}
		if (wl_display_dispatch_pending(wayjp->display) < 0) {
			break;
		}
		if (fds[1].revents & POLLIN) {
			handle_repeat(wayjp);
		}
	}
}

int
main(void)
{
	struct dict dict;
	dict_init(&dict);

	struct wayjp wayjp = {0};
	wayjp.display = wl_display_connect(NULL);
	if (!wayjp.display) {
		fprintf(stderr, "failed to connect to the Wayland display\n");
		return 1;
	}
	struct wl_registry *registry = wl_display_get_registry(wayjp.display);
	wl_registry_add_listener(registry, &registry_listener, &wayjp);
	wl_display_roundtrip(wayjp.display);
	if (!wayjp.compositor || !wayjp.shm || !wayjp.input_method || !wayjp.input_panel) {
		fprintf(stderr, "the compositor does not support input-method-unstable-v1\n");
		return 1;
	}

	wayjp.engine = malloc(sizeof(*wayjp.engine));
	engine_init(wayjp.engine, &dict);
	wayjp.xkb_context = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
	wayjp.repeat_fd = timerfd_create(CLOCK_MONOTONIC, TFD_CLOEXEC | TFD_NONBLOCK);
	wayjp.repeat_rate = DEFAULT_REPEAT_RATE;
	wayjp.repeat_delay = DEFAULT_REPEAT_DELAY;
	popup_init(&wayjp.popup, wayjp.compositor, wayjp.shm, wayjp.input_panel);
	zwp_input_method_v1_add_listener(wayjp.input_method, &input_method_listener, &wayjp);

	run(&wayjp);
	return 0;
}
