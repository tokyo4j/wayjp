#include <assert.h>
#include <endian.h>
#include <pango/pangocairo.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include "tray.h"

#define ITEM_PATH "/StatusNotifierItem"
#define ITEM_INTERFACE "org.kde.StatusNotifierItem"
#define WATCHER_NAME "org.kde.StatusNotifierWatcher"
#define WATCHER_PATH "/StatusNotifierWatcher"

/* Same weight as the popup by default, since each weight of a CJK font takes tens of MBs */
#define FONT "Sans"
#define ICON_SIZE_MAX 64
#define MARGIN_RATIO 8  /* of the icon to the transparent margin on each side */
#define LABEL_RATIO 0.8  /* of the label to the square inside the margin */

/* Draws the label in a square on the transparent pixels, which are in ARGB32 */
static void
draw_icon(uint32_t *pixels, int size, const char *label)
{
	cairo_surface_t *surface = cairo_image_surface_create_for_data((unsigned char *)pixels,
		CAIRO_FORMAT_ARGB32, size, size, size * 4);
	cairo_t *cr = cairo_create(surface);
	int margin = size / MARGIN_RATIO;
	int square_size = size - 2 * margin;
	cairo_set_source_rgb(cr, 1, 1, 1);
	cairo_rectangle(cr, margin, margin, square_size, square_size);
	cairo_fill(cr);

	PangoLayout *layout = pango_cairo_create_layout(cr);
	PangoFontDescription *font = pango_font_description_from_string(FONT);
	pango_font_description_set_absolute_size(font, size * PANGO_SCALE);
	pango_layout_set_font_description(layout, font);
	pango_layout_set_text(layout, label, -1);
	PangoRectangle ink;
	pango_layout_get_pixel_extents(layout, &ink, NULL);

	double scale = LABEL_RATIO * square_size / (ink.width > ink.height ? ink.width : ink.height);
	cairo_translate(cr, size / 2.0, size / 2.0);
	cairo_scale(cr, scale, scale);
	cairo_move_to(cr, -ink.x - ink.width / 2.0, -ink.y - ink.height / 2.0);
	cairo_set_source_rgb(cr, 0, 0, 0);
	pango_cairo_show_layout(cr, layout);

	pango_font_description_free(font);
	g_object_unref(layout);
	cairo_destroy(cr);
	cairo_surface_flush(surface);
	cairo_surface_destroy(surface);
}

static int
get_icon_pixmap(sd_bus *bus, const char *path, const char *interface, const char *property,
		sd_bus_message *reply, void *data, sd_bus_error *error)
{
	static const int sizes[] = {16, 22, 24, 32, 48, ICON_SIZE_MAX};
	const struct tray *tray = data;
	sd_bus_message_open_container(reply, 'a', "(iiay)");
	for (size_t i = 0; i < sizeof(sizes) / sizeof(sizes[0]); i++) {
		int size = sizes[i];
		uint32_t pixels[ICON_SIZE_MAX * ICON_SIZE_MAX] = {0};
		draw_icon(pixels, size, tray->label);
		for (int j = 0; j < size * size; j++) {
			pixels[j] = htobe32(pixels[j]);
		}
		sd_bus_message_open_container(reply, 'r', "iiay");
		sd_bus_message_append(reply, "ii", size, size);
		sd_bus_message_append_array(reply, 'y', pixels, size * size * sizeof(pixels[0]));
		sd_bus_message_close_container(reply);
	}
	return sd_bus_message_close_container(reply);
}

static int
get_string(sd_bus *bus, const char *path, const char *interface, const char *property,
		sd_bus_message *reply, void *string, sd_bus_error *error)
{
	return sd_bus_message_append(reply, "s", string);
}

static int
get_item_is_menu(sd_bus *bus, const char *path, const char *interface, const char *property,
		sd_bus_message *reply, void *data, sd_bus_error *error)
{
	return sd_bus_message_append(reply, "b", false);
}

static int
handle_activate(sd_bus_message *message, void *data, sd_bus_error *error)
{
	struct tray *tray = data;
	tray->handle_click(tray->data);
	return sd_bus_reply_method_return(message, "");
}

/* The string is passed to get_string() */
#define STRING_PROPERTY(name, string) \
	SD_BUS_PROPERTY(name, "s", get_string, (size_t)(string), \
		SD_BUS_VTABLE_PROPERTY_CONST | SD_BUS_VTABLE_ABSOLUTE_OFFSET)

static const sd_bus_vtable item_vtable[] = {
	SD_BUS_VTABLE_START(0),
	STRING_PROPERTY("Category", "SystemServices"),
	STRING_PROPERTY("Id", "wayjp"),
	STRING_PROPERTY("Title", "wayjp"),
	STRING_PROPERTY("Status", "Active"),
	SD_BUS_PROPERTY("IconPixmap", "a(iiay)", get_icon_pixmap, 0, 0),
	SD_BUS_PROPERTY("ItemIsMenu", "b", get_item_is_menu, 0, SD_BUS_VTABLE_PROPERTY_CONST),
	SD_BUS_METHOD("Activate", "ii", "", handle_activate, SD_BUS_VTABLE_UNPRIVILEGED),
	SD_BUS_SIGNAL("NewIcon", "", 0),
	SD_BUS_VTABLE_END,
};

static void
register_item(struct tray *tray)
{
	const char *name;
	if (sd_bus_get_unique_name(tray->bus, &name) >= 0) {
		sd_bus_call_method_async(tray->bus, NULL, WATCHER_NAME, WATCHER_PATH, WATCHER_NAME,
			"RegisterStatusNotifierItem", NULL, NULL, "s", name);
	}
}

static int
handle_watcher_owner_changed(sd_bus_message *message, void *data, sd_bus_error *error)
{
	const char *name, *old_owner, *new_owner;
	int ret = sd_bus_message_read(message, "sss", &name, &old_owner, &new_owner);
	if (ret >= 0 && new_owner[0] != '\0') {
		register_item(data);
	}
	return ret;
}

void
tray_init(struct tray *tray, const char *label, void (*handle_click)(void *data), void *data)
{
	*tray = (struct tray){.label = label, .handle_click = handle_click, .data = data};
	int ret = sd_bus_open_user(&tray->bus);
	if (ret < 0) {
		fprintf(stderr, "no tray icon without the session bus: %s\n", strerror(-ret));
		return;
	}
	ret = sd_bus_add_object_vtable(tray->bus, NULL, ITEM_PATH, ITEM_INTERFACE, item_vtable, tray);
	assert(ret >= 0);
	/* The watcher is a part of the panel, which may start later or restart */
	sd_bus_add_match(tray->bus, NULL,
		"type='signal',sender='org.freedesktop.DBus',interface='org.freedesktop.DBus',"
		"member='NameOwnerChanged',arg0='" WATCHER_NAME "'",
		handle_watcher_owner_changed, tray);
	register_item(tray);
}

void
tray_set_label(struct tray *tray, const char *label)
{
	tray->label = label;
	sd_bus_emit_signal(tray->bus, ITEM_PATH, ITEM_INTERFACE, "NewIcon", "");
}

void
tray_dispatch(struct tray *tray)
{
	int ret;
	do {
		ret = sd_bus_process(tray->bus, NULL);
	} while (ret > 0);
	if (ret < 0 || sd_bus_flush(tray->bus) < 0) {
		tray->bus = sd_bus_close_unref(tray->bus);
	}
}

int
tray_get_fd(const struct tray *tray)
{
	return sd_bus_get_fd(tray->bus);
}
