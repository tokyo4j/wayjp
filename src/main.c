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
#include "config.h"
#include "dict.h"
#include "engine.h"
#include "fractional-scale-v1-client-protocol.h"
#include "history.h"
#include "input-method-unstable-v1-client-protocol.h"
#include "popup.h"
#include "text-input-unstable-v1-client-protocol.h"
#include "tray.h"
#include "viewporter-client-protocol.h"

#define KEY_COUNT 0x300  /* KEY_CNT in linux/input-event-codes.h */
/*
 * The grabbed keyboard has the version of the context, 1, which lacks
 * repeat_info, so the repeat is usually not told.
 */
#define DEFAULT_REPEAT_RATE 25
#define DEFAULT_REPEAT_DELAY 600
#define MODE_DURATION 1000  /* ms */

struct wayjp {
	struct wl_display *display;
	struct wl_compositor *compositor;
	struct wl_shm *shm;
	struct zwp_input_method_v1 *input_method;
	struct zwp_input_panel_v1 *input_panel;
	struct wp_viewporter *viewporter;
	struct wp_fractional_scale_manager_v1 *scale_manager;

	/* Valid while activated */
	struct zwp_input_method_context_v1 *context;
	uint32_t serial;  /* from commit_state */
	bool password;  /* in a password field, where the engine is bypassed */
	struct wl_keyboard *keyboard;

	struct xkb_context *xkb_context;
	struct xkb_keymap *keymap;
	struct xkb_state *xkb_state;
	/* Pressed keys handled by the engine, whose releases are not forwarded */
	bool consumed[KEY_COUNT];

	int repeat_fd;
	int32_t repeat_rate;   /* keys per second */
	int32_t repeat_delay;  /* ms */
	/* Arguments of the wl_keyboard.key event being repeated */
	uint32_t repeat_serial;
	uint32_t repeat_time;
	uint32_t repeat_key;

	int mode_fd;  /* timer to hide the mode from the popup */

	struct popup popup;
	struct tray tray;
	struct engine *engine;
};

/* Sends the text to commit and the preedit to the compositor */
static void
send_text(struct wayjp *wayjp)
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
}

static uint32_t
engine_modifiers(struct xkb_state *state)
{
	uint32_t modifiers = 0;
	if (xkb_state_mod_name_is_active(state, XKB_MOD_NAME_SHIFT, XKB_STATE_MODS_EFFECTIVE) > 0) {
		modifiers |= MOD_SHIFT;
	}
	if (xkb_state_mod_name_is_active(state, XKB_MOD_NAME_CTRL, XKB_STATE_MODS_EFFECTIVE) > 0) {
		modifiers |= MOD_CTRL;
	}
	if (xkb_state_mod_name_is_active(state, XKB_MOD_NAME_ALT, XKB_STATE_MODS_EFFECTIVE) > 0) {
		modifiers |= MOD_ALT;
	}
	return modifiers;
}

static void
set_timer(int fd, int32_t delay_ms, int32_t interval_ms)
{
	struct itimerspec spec = {
		.it_value = {delay_ms / 1000, delay_ms % 1000 * 1000000},
		.it_interval = {interval_ms / 1000, interval_ms % 1000 * 1000000},
	};
	timerfd_settime(fd, 0, &spec, NULL);
}

static bool
is_modifier(xkb_keysym_t sym)
{
	return (sym >= XKB_KEY_Shift_L && sym <= XKB_KEY_Hyper_R)
		|| (sym >= XKB_KEY_ISO_Lock && sym <= XKB_KEY_ISO_Last_Group_Lock)
		|| sym == XKB_KEY_Mode_switch || sym == XKB_KEY_Num_Lock
		|| sym == XKB_KEY_NoSymbol;
}

static void
show_candidates(struct wayjp *wayjp)
{
	popup_show_candidates(&wayjp->popup, engine_candidates(wayjp->engine),
		wayjp->engine->view == VIEW_MULTI_COLUMN);
}

static void
show_mode(struct wayjp *wayjp)
{
	popup_show_mode(&wayjp->popup, engine_mode_label(wayjp->engine));
	set_timer(wayjp->mode_fd, MODE_DURATION, 0);
}

static void
handle_tray_click(void *data)
{
	struct wayjp *wayjp = data;
	engine_toggle(wayjp->engine);
	tray_set_label(&wayjp->tray, engine_mode_label(wayjp->engine));
	if (wayjp->context) {
		send_text(wayjp);
		show_mode(wayjp);
	}
}

/* Passes the key to the engine and returns whether it was handled. */
static bool
process_key(struct wayjp *wayjp, uint32_t key)
{
	struct engine *engine = wayjp->engine;
	xkb_keysym_t sym = xkb_state_key_get_one_sym(wayjp->xkb_state, key + 8);
	if (wayjp->password || is_modifier(sym)) {
		return false;
	}

	const char *old_mode = engine_mode_label(engine);
	bool handled = engine_key(engine, sym, engine_modifiers(wayjp->xkb_state));
	/* An unhandled key may commit the composition, which precedes the key */
	if (handled || engine->commit[0] != '\0') {
		send_text(wayjp);
	}

	const char *mode = engine_mode_label(engine);
	if (strcmp(mode, old_mode)) {
		tray_set_label(&wayjp->tray, mode);
		show_mode(wayjp);
	} else {
		show_candidates(wayjp);
	}
	return handled;
}

static void
handle_repeat(struct wayjp *wayjp)
{
	uint64_t expirations;
	if (read(wayjp->repeat_fd, &expirations, sizeof(expirations)) != sizeof(expirations)) {
		return;
	}
	/*
	 * The engine may stop handling the key while it is held, e.g. Backspace
	 * after deleting the whole composition. The application then gets each
	 * repeat as a new press, since not all of them repeat keys themselves.
	 */
	uint32_t key = wayjp->repeat_key;
	if (!wayjp->consumed[key]) {
		zwp_input_method_context_v1_key(wayjp->context, wayjp->repeat_serial,
			wayjp->repeat_time, key, WL_KEYBOARD_KEY_STATE_RELEASED);
	}
	wayjp->consumed[key] = process_key(wayjp, key);
	if (!wayjp->consumed[key]) {
		zwp_input_method_context_v1_key(wayjp->context, wayjp->repeat_serial,
			wayjp->repeat_time, key, WL_KEYBOARD_KEY_STATE_PRESSED);
	}
}

static void
handle_mode_timeout(struct wayjp *wayjp)
{
	uint64_t expirations;
	if (read(wayjp->mode_fd, &expirations, sizeof(expirations)) == sizeof(expirations)) {
		/* Candidates may have replaced the mode */
		show_candidates(wayjp);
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
		set_timer(wayjp->repeat_fd, 0, 0);
		wayjp->consumed[key] = process_key(wayjp, key);
		if (wayjp->consumed[key] && wayjp->repeat_rate > 0
				&& xkb_keymap_key_repeats(wayjp->keymap, key + 8)) {
			wayjp->repeat_serial = serial;
			wayjp->repeat_time = time;
			wayjp->repeat_key = key;
			set_timer(wayjp->repeat_fd, wayjp->repeat_delay, 1000 / wayjp->repeat_rate);
		}
		if (wayjp->consumed[key]) {
			return;
		}
	} else {
		if (key == wayjp->repeat_key) {
			set_timer(wayjp->repeat_fd, 0, 0);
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
	struct wayjp *wayjp = data;
	engine_set_surrounding_text(wayjp->engine, text, cursor, anchor);
}

static void
handle_reset(void *data, struct zwp_input_method_context_v1 *context)
{
	struct wayjp *wayjp = data;
	engine_reset(wayjp->engine);
	popup_hide(&wayjp->popup);
}

static void
handle_content_type(void *data, struct zwp_input_method_context_v1 *context,
		uint32_t hint, uint32_t purpose)
{
	struct wayjp *wayjp = data;
	wayjp->password = (hint & ZWP_TEXT_INPUT_V1_CONTENT_HINT_HIDDEN_TEXT)
		|| purpose == ZWP_TEXT_INPUT_V1_CONTENT_PURPOSE_PASSWORD;
	wayjp->engine->sensitive = hint & ZWP_TEXT_INPUT_V1_CONTENT_HINT_SENSITIVE_DATA;
	if (wayjp->password) {
		engine_reset(wayjp->engine);
		popup_hide(&wayjp->popup);
	}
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
	set_timer(wayjp->repeat_fd, 0, 0);
	memset(wayjp->consumed, 0, sizeof(wayjp->consumed));
	/* The grabbed keyboard is version 1, which has no release request */
	wl_keyboard_destroy(wayjp->keyboard);
	zwp_input_method_context_v1_destroy(wayjp->context);
	wayjp->keyboard = NULL;
	wayjp->context = NULL;
	engine_reset(wayjp->engine);
	/* Not all applications send it, so do not leave that of the last one */
	engine_set_surrounding_text(wayjp->engine, "", 0, 0);
	popup_hide(&wayjp->popup);
}

static void
handle_activate(void *data, struct zwp_input_method_v1 *input_method,
		struct zwp_input_method_context_v1 *context)
{
	struct wayjp *wayjp = data;
	deactivate(wayjp);
	wayjp->context = context;
	wayjp->serial = 0;
	wayjp->password = false;
	wayjp->engine->sensitive = false;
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
	} else if (!strcmp(interface, wp_viewporter_interface.name)) {
		wayjp->viewporter = wl_registry_bind(registry, name, &wp_viewporter_interface, 1);
	} else if (!strcmp(interface, wp_fractional_scale_manager_v1_interface.name)) {
		wayjp->scale_manager = wl_registry_bind(registry, name,
			&wp_fractional_scale_manager_v1_interface, 1);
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
	while (true) {
		tray_dispatch(&wayjp->tray);
		struct pollfd fds[] = {
			{.fd = wl_display_get_fd(wayjp->display), .events = POLLIN},
			{.fd = wayjp->repeat_fd, .events = POLLIN},
			{.fd = wayjp->mode_fd, .events = POLLIN},
			{.fd = tray_get_fd(&wayjp->tray), .events = POLLIN},
		};
		while (wl_display_prepare_read(wayjp->display) != 0) {
			wl_display_dispatch_pending(wayjp->display);
		}
		if (wl_display_flush(wayjp->display) < 0) {
			wl_display_cancel_read(wayjp->display);
			break;
		}
		if (poll(fds, sizeof(fds) / sizeof(fds[0]), -1) < 0) {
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
		if (fds[2].revents & POLLIN) {
			handle_mode_timeout(wayjp);
		}
	}
}

int
main(void)
{
	struct dict dict;
	dict_init(&dict);
	struct config config;
	if (!config_init(&config, &dict)) {
		perror("failed to read the configuration");
		return 1;
	}
	struct history picks, commits;
	if (!history_init(&picks, "history.tsv") || !history_init(&commits, "commits.tsv")) {
		perror("failed to open the history");
		return 1;
	}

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
	if (!wayjp.viewporter || !wayjp.scale_manager) {
		fprintf(stderr, "the compositor does not support viewporter or fractional-scale-v1\n");
		return 1;
	}

	wayjp.engine = calloc(1, sizeof(*wayjp.engine));
	engine_init(wayjp.engine, &config.keymap, &dict, &config.date_formats,
		&picks, &commits);
	wayjp.xkb_context = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
	wayjp.repeat_fd = timerfd_create(CLOCK_MONOTONIC, TFD_CLOEXEC | TFD_NONBLOCK);
	wayjp.mode_fd = timerfd_create(CLOCK_MONOTONIC, TFD_CLOEXEC | TFD_NONBLOCK);
	wayjp.repeat_rate = DEFAULT_REPEAT_RATE;
	wayjp.repeat_delay = DEFAULT_REPEAT_DELAY;
	popup_init(&wayjp.popup, wayjp.compositor, wayjp.shm, wayjp.input_panel,
		wayjp.viewporter, wayjp.scale_manager, config.font);
	tray_init(&wayjp.tray, engine_mode_label(wayjp.engine), handle_tray_click, &wayjp);
	zwp_input_method_v1_add_listener(wayjp.input_method, &input_method_listener, &wayjp);

	run(&wayjp);
	return 0;
}
