/* swc: libswc/util.c
 *
 * Copyright (c) 2013, 2014 Michael Forney
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
 * SOFTWARE.
 */

#ifndef SWC_UTIL_H
#define SWC_UTIL_H

#include "swc.h"

#include <pixman.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <wayland-util.h>

#define EXPORT __attribute__((visibility("default")))

#if ENABLE_DEBUG
#define MESSAGE_SOURCE fprintf(stderr, "[swc:%s:%d] ", __FILE__, __LINE__);
#else
#define MESSAGE_SOURCE
#endif

#define MESSAGE(type, format, ...)                                             \
	do {                                                                       \
		MESSAGE_SOURCE                                                         \
		fprintf(stderr, type ": " format, ##__VA_ARGS__);                      \
	} while (false)

#define WARNING(format, ...) MESSAGE("WARNING", format, ##__VA_ARGS__)
/* Rare events worth finding in a release build's log, such as a monitor
 * being plugged in. Not for anything that happens per frame. */
#define NOTICE(format, ...) MESSAGE("INFO", format, ##__VA_ARGS__)
#define ERROR(format, ...) MESSAGE("ERROR", format, ##__VA_ARGS__)

#if ENABLE_DEBUG
#define DEBUG(format, ...) MESSAGE("DEBUG", format, ##__VA_ARGS__)
#else
#define DEBUG(format, ...)
#endif

#define ARRAY_LENGTH(array) (sizeof(array) / sizeof(array)[0])

#define MIN(a, b) ((a) < (b) ? (a) : (b))
#define MAX(a, b) ((a) > (b) ? (a) : (b))

struct wl_resource;
struct wl_client;

void
remove_resource(struct wl_resource *resource);
void
destroy_resource(struct wl_client *client, struct wl_resource *resource);

/*
 * Unlink every resource in a list and clear its user data, for when the object
 * they refer to goes away while the clients still hold them. Destroying them
 * instead would leave each client holding an id the server no longer knows,
 * and its next request on it -- a release, say -- is a fatal protocol error.
 */
void
orphan_resources(struct wl_list *resources);

struct wl_global;

/*
 * Withdraw a global whose object is going away at runtime. Clients are told at
 * once; the global itself is destroyed a few seconds later, and until then it
 * binds with NULL user data. retired_globals_finish destroys any still waiting.
 */
void
global_retire(struct wl_global *global);
void
retired_globals_finish(void);

/*
 * Descriptor accounting. Running out of descriptors does not fail in one
 * place: client buffers stop arriving, dmabuf feedback stops being sent and
 * explicit-synchronization fences stop being exported, each reported as its
 * own unrelated-looking error. These report where the descriptors went.
 */

/* Live descriptors, and the soft limit. Zero when the platform cannot say. */
unsigned
fd_count(void);
unsigned
fd_limit(void);

/*
 * Log a breakdown of the process's descriptors by kind. Rate limited, so it is
 * safe to call from an error path that can repeat every frame.
 */
void
fd_report(const char *reason);

/*
 * Cheap enough for the frame loop: samples the descriptor count every few
 * seconds and reports a breakdown when it crosses half the limit, and again
 * whenever it has grown by half since the last report.
 */
void
fd_pressure_check(void);

static inline uint32_t
get_time(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (uint32_t)((uint64_t)ts.tv_sec * 1000 +
	                  (uint64_t)ts.tv_nsec / 1000000);
}

extern pixman_box32_t infinite_extents;

/*
 * Half-open containment, so adjoining rectangles tile the plane exactly once
 * and no pixel belongs to none of them. Testing both edges exclusively left
 * the top row and left column of every rectangle unowned: the pointer at the
 * desktop origin was on no screen at all, and the column where two monitors
 * meet belonged to neither of them.
 */
static inline bool
rectangle_contains_point(const struct swc_rectangle *rectangle,
                         int32_t x,
                         int32_t y)
{
	return x >= rectangle->x && x < rectangle->x + (int32_t)rectangle->width &&
	       y >= rectangle->y && y < rectangle->y + (int32_t)rectangle->height;
}

static inline bool
rectangle_overlap(const struct swc_rectangle *r1,
                  const struct swc_rectangle *r2)
{
	int64_t left = MAX((int64_t)r1->x, (int64_t)r2->x);
	int64_t right = MIN((int64_t)r1->x + r1->width, (int64_t)r2->x + r2->width);
	int64_t top = MAX((int64_t)r1->y, (int64_t)r2->y);
	int64_t bottom =
	    MIN((int64_t)r1->y + r1->height, (int64_t)r2->y + r2->height);

	return left < right && top < bottom;
}

static inline void
array_remove(struct wl_array *array, void *item, size_t size)
{
	char *base = array->data;
	char *at = item;

	if (!base || at < base) {
		return;
	}
	size_t offset = (size_t)(at - base);
	if (size > array->size || offset > array->size - size) {
		return;
	}
	size_t tail = array->size - offset - size;
	if (tail != 0) {
		memmove(at, at + size, tail);
	}
	array->size -= size;
}

#endif
