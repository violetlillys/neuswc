#include "../libswc/input_mode.c"
#include "../libswc/pointer.c"
#include <assert.h>
#include <stdio.h>
#include <linux/input-event-codes.h>
struct swc swc;
static bool locked;
static uint32_t next_serial;
static unsigned key_calls, button_calls, motion_calls, cancels, focus_clears;
static unsigned fallback_buttons, fallback_axes;
bool session_lock_active(void) { return locked; }
void swc_window_focus(struct swc_window *w) { assert(!w); ++focus_clears; }
uint32_t wl_display_next_serial(struct wl_display *d) { return ++next_serial; }
void input_focus_set(struct input_focus *f, struct compositor_view *v) { assert(!v); }
void pointer_constraints_update_focus(struct pointer *p) { (void)p; }
bool pointer_constraints_pointer_locked(void) { return false; }
void surface_set_view(struct surface *s, struct view *v) { (void)s; (void)v; }
int view_attach(struct view *v, struct wld_buffer *b) { (void)v; (void)b; return 0; }
bool view_move(struct view *v, int32_t x, int32_t y) { (void)v; (void)x; (void)y; return false; }
static void on_key(void *d, uint32_t sym, uint32_t mods) { ++key_calls; swc_input_mode_end(); }
static void on_button(void *d, uint32_t b) { ++button_calls; swc_input_mode_end(); }
static void on_motion(void *d, int32_t x, int32_t y) { ++motion_calls; }
static void on_cancel(void *d) { ++cancels; }
static bool fallback_button(struct pointer_handler *h, uint32_t t, struct button *b, uint32_t s)
{ ++fallback_buttons; return true; }
static bool fallback_axis(struct pointer_handler *h, uint32_t t, enum wl_pointer_axis a,
                          enum wl_pointer_axis_source s, wl_fixed_t v, int v120)
{ ++fallback_axes; return true; }
int main(void)
{
	struct swc_screen screen = {.geometry={0,0,1920,1080}};
	struct keyboard kb = {0};
	struct pointer p = {0};
	struct pointer_handler fallback = { .button=fallback_button, .axis=fallback_axis };
	struct swc_seat seat = { .keyboard=&kb, .pointer=&p };
	swc.seat=&seat; swc.active=true;
	wl_list_init(&kb.handlers); wl_list_init(&p.handlers);
	wl_array_init(&p.buttons);
	wl_list_insert(&p.handlers, &fallback.link);
	kb.xkb.context=xkb_context_new(XKB_CONTEXT_NO_FLAGS);
	kb.xkb.keymap.map=xkb_keymap_new_from_names(kb.xkb.context, NULL, XKB_KEYMAP_COMPILE_NO_FLAGS);
	kb.xkb.state=xkb_state_new(kb.xkb.keymap.map);
	struct swc_input_mode_handler h = {on_key,on_motion,on_button,on_cancel};
	assert(swc_input_mode_begin(&screen,&h,NULL));
	assert(!swc_input_mode_begin(&screen,&h,NULL));
	assert(pointer.motion(&pointer,0,256,512) && motion_calls==1);
	pointer_handle_axis(&p, 0, WL_POINTER_AXIS_VERTICAL_SCROLL,
	                    WL_POINTER_AXIS_SOURCE_WHEEL, 256, 120);
	assert(pointer.pending && fallback_axes == 0);
	pointer_handle_frame(&p);
	assert(!pointer.pending);
	struct key outside_key = { .press.value=KEY_A };
	p.x = wl_fixed_from_int(2000); p.y = wl_fixed_from_int(100);
	assert(!pointer.motion(&pointer,0,p.x,p.y));
	assert(!input_mode_active() && mode);
	/* Outside the active monitor, dispatch falls through to lower handlers. */
	pointer_handle_button(&p, 0, BTN_RIGHT, WL_POINTER_BUTTON_STATE_PRESSED);
	assert(button_calls == 0 && fallback_buttons == 1);
	pointer_handle_button(&p, 0, BTN_RIGHT, WL_POINTER_BUTTON_STATE_RELEASED);
	assert(button_calls == 0 && fallback_buttons == 2 && p.buttons.size == 0);
	pointer_handle_axis(&p, 0, WL_POINTER_AXIS_VERTICAL_SCROLL,
	                    WL_POINTER_AXIS_SOURCE_WHEEL, 256, 120);
	assert(fallback_axes == 1);
	assert(!keys.key(&kb,0,&outside_key,1) && key_calls == 0);
	assert(focus_clears == 1); /* leaving does not clear the other monitor */
	p.x = wl_fixed_from_int(100);
	assert(pointer.motion(&pointer,0,p.x,p.y));
	assert(input_mode_active() && focus_clears == 2);
	pointer_handle_axis(&p, 0, WL_POINTER_AXIS_VERTICAL_SCROLL,
	                    WL_POINTER_AXIS_SOURCE_WHEEL, 256, 120);
	assert(pointer.pending && fallback_axes == 1);
	pointer_handle_frame(&p);
	assert(!pointer.pending);
	/* Drive the exit click and matching release through pointer_handle_button
	 * so button->handler routing is exercised after the mode unlinks itself. */
	pointer_handle_button(&p, 0, BTN_LEFT, WL_POINTER_BUTTON_STATE_PRESSED);
	assert(!input_mode_active() && button_calls == 1 && fallback_buttons == 2);
	assert(p.buttons.size == sizeof(struct button));
	assert(((struct button *)p.buttons.data)->handler == &pointer);
	pointer_handle_button(&p, 0, BTN_LEFT, WL_POINTER_BUTTON_STATE_RELEASED);
	assert(button_calls == 1 && fallback_buttons == 2 && p.buttons.size == 0);
	assert(wl_list_empty(&kb.handlers));
	assert(p.handlers.next == &fallback.link && fallback.link.next == &p.handlers);
	assert(swc_input_mode_begin(&screen,&h,NULL));
	struct key k = { .press.value=KEY_ESC };
	assert(keys.key(&kb,0,&k,1));
	assert(!input_mode_active() && key_calls==1);
	assert(keys.key(&kb,0,&k,0) && key_calls==1);
	assert(swc_input_mode_begin(&screen,&h,NULL)); input_mode_cancel();
	assert(cancels==1 && !input_mode_active());
	input_mode_cancel(); assert(cancels==1);
	locked=true; assert(!swc_input_mode_begin(&screen,&h,NULL)); locked=false;
	swc.active=false; assert(!swc_input_mode_begin(&screen,&h,NULL)); swc.active=true;
	p.buttons.size=sizeof(struct button); assert(!swc_input_mode_begin(&screen,&h,NULL)); p.buttons.size=0;
	wl_array_release(&p.buttons);
	xkb_state_unref(kb.xkb.state); xkb_keymap_unref(kb.xkb.keymap.map); xkb_context_unref(kb.xkb.context);
	puts("input mode: monitor crossings, normal outside input, dispatched button releases, frame pending drain, cancellation, lock and drag guards passed");
	return 0;
}
