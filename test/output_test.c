/* Regression test for NEUOUTPUTMGMT-2: output_new() must initialize output->screen. */
#include "../libswc/output.c"

#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

struct swc swc;
static int dummy_global;
static unsigned removed_calls;

struct wl_global *
wl_global_create(struct wl_display *d, const struct wl_interface *i,
                 int v, void *data, wl_global_bind_func_t bind)
{
	(void)d; (void)i; (void)v; (void)data; (void)bind;
	return (struct wl_global *)&dummy_global;
}
void wl_global_destroy(struct wl_global *g) { (void)g; }
void global_retire(struct wl_global *g) { (void)g; }
void orphan_resources(struct wl_list *l) { (void)l; }
void remove_resource(struct wl_resource *r) { (void)r; }
void destroy_resource(struct wl_client *c, struct wl_resource *r) { (void)c; (void)r; }
void workspace_output_bound(struct output *o, struct wl_resource *r) { (void)o; (void)r; }
void workspace_output_removed(struct output *o) { (void)o; }
void foreign_toplevel_output_bound(struct output *o, struct wl_resource *r) { (void)o; (void)r; }
void foreign_toplevel_output_removed(struct output *o)
{
	/* Mirrors foreign_toplevel.c calling screen_mask(output->screen). */
	assert(o->screen == NULL);
	assert(screen_mask(o->screen) == 0);
	++removed_calls;
}
bool mode_initialize(struct mode *m, drmModeModeInfo *info)
{
	(void)info;
	memset(m, 0, sizeof(*m));
	m->preferred = true;
	return true;
}
bool mode_equal(const struct mode *a, const struct mode *b)
{
	(void)a; (void)b;
	return false;
}
void drm_connector_name(const struct _drmModeConnector *connector, char *name,
                        size_t size)
{
	(void)connector;
	snprintf(name, size, "HDMI-A-1");
}

int
main(void)
{
	drmModeModeInfo mode = { .hdisplay = 1920, .vdisplay = 1080 };
	drmModeConnector connector = {
		.connector_id = 42,
		.connector_type = 11,
		.connector_type_id = 1,
		.mmWidth = 530,
		.mmHeight = 300,
		.count_modes = 1,
		.modes = &mode,
	};

	struct output *output = output_new(&connector);
	assert(output != NULL);
	assert(output->screen == NULL);

	output_destroy(output);
	assert(removed_calls == 1);
	puts("output: output->screen initialized to NULL before screen_new()");
	return 0;
}
