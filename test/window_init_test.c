/* Regression test for NEUROLESA-1: window_initialize() must initialize workspace. */
#include "../libswc/window.c"

#include <assert.h>
#include <stdio.h>
#include <string.h>

struct swc swc;
static struct compositor_view test_view;

struct compositor_view *compositor_view(struct view *v)
{
	(void)v;
	return &test_view;
}
struct compositor_view *compositor_create_view(struct surface *s)
{
	(void)s;
	return &test_view;
}
struct button *pointer_get_button(struct pointer *p, uint32_t serial)
{
	(void)p; (void)serial;
	return NULL;
}
bool view_move(struct view *v, int32_t x, int32_t y)
{
	(void)v; (void)x; (void)y;
	return false;
}
void foreign_toplevel_window_screens(struct window *w, uint32_t entered, uint32_t left)
{
	(void)w; (void)entered; (void)left;
}

int
main(void)
{
	struct surface surface;
	struct window window;
	struct window_impl impl = {0};

	memset(&surface, 0, sizeof(surface));
	memset(&test_view, 0, sizeof(test_view));
	wl_list_init(&test_view.base.handlers);

	/* Fill window with non-zero garbage so any uninitialized field fails. */
	memset(&window, 0xaa, sizeof(window));
	assert(window_initialize(&window, &impl, &surface));
	assert(window.workspace == 0);
	assert(!window.managed);
	assert(!window.minimized);
	assert(!window.pinned);
	assert(window.foreign_toplevel == NULL);
	assert(window.mode == WINDOW_MODE_STACKED);

	puts("window_init: workspace and defaults initialized cleanly");
	return 0;
}
