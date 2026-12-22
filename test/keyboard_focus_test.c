/* Observe protocol events from focus entry/leave, modifier ordering,
 * client_keys bookkeeping, keyboard_reset, and input_focus_set listener pairing. */
#include "../libswc/keyboard.c"
#include "../libswc/input.c"
#include <linux/input-event-codes.h>
#include <stdarg.h>

struct swc swc;
struct resource {
	struct wl_list link;
	struct wl_client *client;
	unsigned events;
	unsigned enters;
	unsigned leaves;
	unsigned keys;
	unsigned mods;
	struct wl_resource *last_surface;
	uint32_t last_key;
	uint32_t last_state;
	uint32_t last_depressed, last_latched, last_locked, last_group;
};
static struct surface surface1, surface2;
static struct keyboard keyboard;
static uint32_t serial;
static bool check_enter_mod_sequence;

uint32_t wl_display_next_serial(struct wl_display *display) { return ++serial; }
struct wl_list *wl_resource_get_link(struct wl_resource *r)
{ return &((struct resource *)r)->link; }
struct wl_resource *wl_resource_from_link(struct wl_list *link)
{
	struct resource *r = wl_container_of(link, r, link);
	return (struct wl_resource *)r;
}
struct wl_client *wl_resource_get_client(struct wl_resource *r)
{ return ((struct resource *)r)->client; }
void wl_resource_post_event(struct wl_resource *resource, uint32_t opcode, ...)
{
	struct resource *r = (struct resource *)resource;
	va_list args; va_start(args, opcode);
	assert(va_arg(args, uint32_t) == serial);
	++r->events;
	switch (opcode) {
	case WL_KEYBOARD_ENTER:
		++r->enters;
		r->last_surface = va_arg(args, struct wl_resource *);
		assert(va_arg(args, struct wl_array *) == &keyboard.client_keys);
		if (check_enter_mod_sequence)
			assert(r->events == 1);
		break;
	case WL_KEYBOARD_LEAVE:
		++r->leaves;
		r->last_surface = va_arg(args, struct wl_resource *);
		break;
	case WL_KEYBOARD_KEY:
		++r->keys;
		(void)va_arg(args, uint32_t); /* time */
		r->last_key = va_arg(args, uint32_t);
		r->last_state = va_arg(args, uint32_t);
		break;
	case WL_KEYBOARD_MODIFIERS:
		++r->mods;
		r->last_depressed = va_arg(args, uint32_t);
		r->last_latched = va_arg(args, uint32_t);
		r->last_locked = va_arg(args, uint32_t);
		r->last_group = va_arg(args, uint32_t);
		if (check_enter_mod_sequence) {
			assert(r->events == 2);
			assert(r->last_depressed == keyboard.modifier_state.depressed);
			assert(r->last_latched == keyboard.modifier_state.latched);
			assert(r->last_locked == keyboard.modifier_state.locked);
			assert(r->last_group == keyboard.modifier_state.group);
		}
		break;
	default:
		assert(0 && "unexpected wl_keyboard event");
	}
	va_end(args);
}

int main(void)
{
	int tag;
	struct wl_client *client = (struct wl_client *)&tag;
	struct resource surf1_res = { .client=client }, surf2_res = { .client=client };
	struct compositor_view view1 = { .surface=&surface1 };
	struct compositor_view view2 = { .surface=&surface2 };
	wl_signal_init(&view1.destroy_signal);
	wl_signal_init(&view2.destroy_signal);
	surface1.resource = (struct wl_resource *)&surf1_res;
	surface2.resource = (struct wl_resource *)&surf2_res;

	keyboard.focus_handler.enter = enter;
	keyboard.focus_handler.leave = leave;
	assert(input_focus_initialize(&keyboard.focus, &keyboard.focus_handler));
	keyboard.focus.client = client; keyboard.focus.view = &view1;
	wl_list_init(&keyboard.handlers);
	wl_array_init(&keyboard.keys);
	wl_array_init(&keyboard.client_keys);
	keyboard.client_handler.key = client_handle_key;
	keyboard.client_handler.modifiers = client_handle_modifiers;
	wl_list_insert(&keyboard.handlers, &keyboard.client_handler.link);
	keyboard.xkb.context = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
	keyboard.xkb.keymap.map = xkb_keymap_new_from_names(
	    keyboard.xkb.context, NULL, XKB_KEYMAP_COMPILE_NO_FLAGS);
	keyboard.xkb.state = xkb_state_new(keyboard.xkb.keymap.map);
	assert(keyboard.xkb.context && keyboard.xkb.keymap.map && keyboard.xkb.state);
	keyboard.xkb.indices.ctrl =
	    xkb_keymap_mod_get_index(keyboard.xkb.keymap.map, XKB_MOD_NAME_CTRL);
	keyboard.xkb.indices.alt =
	    xkb_keymap_mod_get_index(keyboard.xkb.keymap.map, XKB_MOD_NAME_ALT);
	keyboard.xkb.indices.super =
	    xkb_keymap_mod_get_index(keyboard.xkb.keymap.map, XKB_MOD_NAME_LOGO);
	keyboard.xkb.indices.shift =
	    xkb_keymap_mod_get_index(keyboard.xkb.keymap.map, XKB_MOD_NAME_SHIFT);

	struct resource first = { .client=client }, second = { .client=client };
	wl_list_insert(&keyboard.focus.active, &first.link);
	/* Distinct masks catch swapped latched/locked arguments. */
	struct keyboard_modifier_state cases[] = {
		{ .depressed=1 }, { .latched=2 }, { .locked=4 },
		{ .depressed=1, .latched=2, .locked=4, .group=3 },
	};
	check_enter_mod_sequence = true;
	for (unsigned i = 0; i < sizeof(cases)/sizeof(cases[0]); ++i) {
		keyboard.modifier_state = cases[i]; first.events = 0;
		enter(&keyboard.focus_handler, &keyboard.focus.active, &view1);
		assert(first.events == 2 && first.last_surface == surface1.resource);
	}
	input_focus_add_resource(&keyboard.focus, (struct wl_resource *)&second);
	assert(second.events == 2);
	assert(first.events == 2); /* Late binding does not re-enter older resources. */
	check_enter_mod_sequence = false;

	/* NEUTEXTINPUT-7: client_handle_modifiers must send (depressed, latched, locked, group). */
	struct keyboard_modifier_state mod_test = {
		.depressed=1, .latched=2, .locked=4, .group=3
	};
	first.mods = 0;
	assert(client_handle_modifiers(&keyboard, &mod_test));
	assert(first.mods == 1);
	assert(first.last_depressed == 1 && first.last_latched == 2 &&
	       first.last_locked == 4 && first.last_group == 3);

	/* NEUTESTSAPI-18: exercise client_keys bookkeeping, keyboard_reset, leave,
	 * and input_focus_set destroy-listener pairing. */
	keyboard.focus.view = NULL;
	keyboard.focus.client = NULL;
	wl_list_remove(&first.link);
	wl_list_insert(&keyboard.focus.inactive, &first.link);
	wl_list_remove(&second.link);
	first.enters = first.leaves = first.keys = 0;
	input_focus_set(&keyboard.focus, &view1);
	assert(first.enters == 1 && first.last_surface == surface1.resource);
	assert(!wl_list_empty(&view1.destroy_signal.listener_list));

	keyboard_handle_key(&keyboard, 10, KEY_A, WL_KEYBOARD_KEY_STATE_PRESSED);
	assert(keyboard.client_keys.size == sizeof(uint32_t));
	assert(*(uint32_t *)keyboard.client_keys.data == KEY_A);
	assert(first.keys == 1 && first.last_key == KEY_A &&
	       first.last_state == WL_KEYBOARD_KEY_STATE_PRESSED);
	keyboard_handle_key(&keyboard, 20, KEY_A, WL_KEYBOARD_KEY_STATE_RELEASED);
	assert(keyboard.client_keys.size == 0 && keyboard.keys.size == 0);
	assert(first.keys == 2 && first.last_key == KEY_A &&
	       first.last_state == WL_KEYBOARD_KEY_STATE_RELEASED);

	keyboard_handle_key(&keyboard, 30, KEY_A, WL_KEYBOARD_KEY_STATE_PRESSED);
	assert(keyboard.client_keys.size == sizeof(uint32_t));
	assert(keyboard_reset(&keyboard));
	assert(keyboard.client_keys.size == 0 && keyboard.keys.size == 0);
	assert(first.keys == 4 && first.last_state == WL_KEYBOARD_KEY_STATE_RELEASED);

	input_focus_set(&keyboard.focus, &view2);
	assert(first.leaves == 1 && first.enters == 2 &&
	       first.last_surface == surface2.resource);
	assert(wl_list_empty(&view1.destroy_signal.listener_list));
	assert(!wl_list_empty(&view2.destroy_signal.listener_list));

	wl_signal_emit(&view2.destroy_signal, NULL);
	assert(first.leaves == 2 && first.last_surface == surface2.resource);
	assert(keyboard.focus.view == NULL && keyboard.focus.client == NULL);

	xkb_state_unref(keyboard.xkb.state);
	xkb_keymap_unref(keyboard.xkb.keymap.map);
	xkb_context_unref(keyboard.xkb.context);
	wl_array_release(&keyboard.keys);
	wl_array_release(&keyboard.client_keys);
	puts("Keyboard focus: enter/leave, modifiers order, client_keys, reset, and listener pairing passed");
	return 0;
}
