#ifndef WAYJP_TRAY_H
#define WAYJP_TRAY_H

#include <systemd/sd-bus.h>

/*
 * Tray icon showing the input mode, provided as a StatusNotifierItem:
 * https://www.freedesktop.org/wiki/Specifications/StatusNotifierItem/
 */
struct tray {
	sd_bus *bus;  /* NULL if unavailable, where there is no tray icon */
	const char *label;
	void (*handle_click)(void *data);
	void *data;
};

/* The label must be a string literal, like that of tray_set_label() */
void tray_init(struct tray *tray, const char *label, void (*handle_click)(void *data), void *data);
void tray_set_label(struct tray *tray, const char *label);
/* Processes all pending messages. To be called before polling the fd for input. */
void tray_dispatch(struct tray *tray);
/* Negative if the bus is unavailable, which poll() ignores */
int tray_get_fd(const struct tray *tray);

#endif
