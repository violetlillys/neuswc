/* Regression tests for libswc/surface.c (NEU-07, NEUTEXTINPUT-2). */
#include "../libswc/surface.c"

#include <assert.h>
#include <limits.h>
#include <stdio.h>
#include <wld/wld.h>

struct swc swc;
pixman_box32_t infinite_extents = {INT32_MIN, INT32_MIN, INT32_MAX, INT32_MAX};

struct mock_role {
	const char *name;
	struct wl_signal destroyed;
};

static bool syncobj_check_result = true;
static bool shm_read_result = true;
static unsigned error_posts;

const char *wl_resource_get_class(const struct wl_resource *r)
{
	return ((const struct mock_role *)r)->name;
}
void wl_resource_add_destroy_listener(struct wl_resource *r, struct wl_listener *l)
{
	wl_signal_add(&((struct mock_role *)r)->destroyed, l);
}
void wl_resource_post_error(struct wl_resource *r, uint32_t code, const char *msg, ...)
{
	(void)r; (void)code; (void)msg;
	++error_posts;
}
void wl_resource_post_no_memory(struct wl_resource *r) { (void)r; ++error_posts; }
void wl_resource_post_event(struct wl_resource *r, uint32_t op, ...) { (void)r; (void)op; }
struct wl_client *wl_resource_get_client(struct wl_resource *r) { (void)r; return NULL; }
struct wl_list *wl_resource_get_link(struct wl_resource *r) { (void)r; return NULL; }
struct wl_resource *wl_resource_find_for_client(struct wl_list *l, struct wl_client *c)
{ (void)l; (void)c; return NULL; }

#ifdef ENABLE_DRM
bool drm_syncobj_surface_check_commit(struct surface *s)
{ (void)s; return syncobj_check_result; }
void drm_syncobj_surface_cache_commit(struct surface *s) { (void)s; }
bool drm_syncobj_surface_apply_commit(struct surface *s, bool a, struct wl_resource **r)
{ (void)s; (void)a; (void)r; return true; }
bool drm_syncobj_surface_buffer_ready(struct surface *s) { (void)s; return true; }
void drm_syncobj_surface_settle(struct surface *s) { (void)s; }
void drm_syncobj_surface_finish(struct surface *s) { (void)s; }
#endif

bool shm_buffer_read(struct wl_resource *r) { (void)r; return shm_read_result; }
bool subsurface_is_synchronized(const struct subsurface *s) { (void)s; return false; }
void subsurface_update_visibility(struct subsurface *s) { (void)s; }
void subsurface_set_parent_view(struct subsurface *s, struct view *v) { (void)s; (void)v; }
void subsurface_cache_parent_commit(struct surface *p) { (void)p; }
void subsurface_parent_commit(struct surface *p) { (void)p; }
int view_attach(struct view *v, struct wld_buffer *b) { (void)v; (void)b; return 0; }
bool view_update(struct view *v) { (void)v; return false; }
struct wld_buffer *wayland_buffer_get(struct wl_resource *r) { (void)r; return NULL; }

static void
init_test_surface(struct surface *s)
{
	memset(s, 0, sizeof(*s));
	state_initialize(&s->state);
	state_initialize(&s->pending.state);
	state_initialize(&s->cached.state);
	wl_list_init(&s->subsurfaces);
	wl_signal_init(&s->signal.commit);
	s->role_destroy_listener.notify = &handle_role_destroy;
	wl_list_init(&s->role_destroy_listener.link);
}

static void
fini_test_surface(struct surface *s)
{
	pixman_region32_fini(&s->state.damage);
	pixman_region32_fini(&s->state.opaque);
	pixman_region32_fini(&s->state.input);
	pixman_region32_fini(&s->pending.state.damage);
	pixman_region32_fini(&s->pending.state.opaque);
	pixman_region32_fini(&s->pending.state.input);
	pixman_region32_fini(&s->cached.state.damage);
	pixman_region32_fini(&s->cached.state.opaque);
	pixman_region32_fini(&s->cached.state.input);
}

static void
test_applying_cached_restored(void)
{
	struct surface s;
	init_test_surface(&s);

#ifdef ENABLE_DRM
	/* Early return #1: drm_syncobj_surface_check_commit() fails. */
	syncobj_check_result = false;
	surface_apply_pending(&s, false, true);
	assert(!s.applying_cached);
	syncobj_check_result = true;
#endif

	/* Early return #2: shm_buffer_read() fails. */
	shm_read_result = false;
	s.applying_cached = true;
	surface_apply_pending(&s, false, false);
	assert(s.applying_cached); /* Restores previous value. */
	s.applying_cached = false;
	surface_apply_pending(&s, false, false);
	assert(!s.applying_cached);
	shm_read_result = true;

	/* Early return #3: logical_buffer() fails (odd width at scale 2). */
	struct wld_buffer bad_buf = { .width = 3, .height = 2 };
	s.state.buffer = &bad_buf;
	s.state.buffer_scale = 2;
	s.cached.commit = SURFACE_COMMIT_DAMAGE_BUFFER;
	surface_apply_pending(&s, false, true);
	assert(!s.applying_cached);
	assert(error_posts > 0);
	s.state.buffer = NULL;

	fini_test_surface(&s);
}

static void
test_role_destroy_unlinks_listener(void)
{
	struct surface s;
	struct mock_role role1 = { .name = "zwp_test_role" };
	struct mock_role role2 = { .name = "zwp_test_role" };
	init_test_surface(&s);
	wl_signal_init(&role1.destroyed);
	wl_signal_init(&role2.destroyed);

	assert(surface_set_role(&s, (struct wl_resource *)&role1));
	assert(s.role == (struct wl_resource *)&role1);
	assert(!wl_list_empty(&s.role_destroy_listener.link));

	/* Destroying role1 must clear s.role AND unlink role_destroy_listener. */
	wl_signal_emit(&role1.destroyed, NULL);
	assert(s.role == NULL);
	assert(wl_list_empty(&s.role_destroy_listener.link));

	/* Poison role1's list head to emulate freed memory. Re-roling must not
	 * write through role1's dead list. */
	role1.destroyed.listener_list.prev = NULL;
	role1.destroyed.listener_list.next = NULL;

	assert(surface_set_role(&s, (struct wl_resource *)&role2));
	assert(s.role == (struct wl_resource *)&role2);
	wl_signal_emit(&role2.destroyed, NULL);
	assert(s.role == NULL);
	assert(wl_list_empty(&s.role_destroy_listener.link));

	fini_test_surface(&s);
}

int
main(void)
{
	test_applying_cached_restored();
	test_role_destroy_unlinks_listener();
	puts("surface: applying_cached restoration and role_destroy_listener unlink passed");
	return 0;
}
