/* Regression tests for libswc/util.h helpers (NEU-22, NEU-23). */
#include "util.h"

#include <assert.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>

static void
test_array_remove(void)
{
	struct wl_array a;
	wl_array_init(&a);

	for (int i = 0; i < 4; ++i) {
		int *p = wl_array_add(&a, sizeof(*p));
		assert(p);
		*p = i + 10;
	}
	assert(a.size == 4 * sizeof(int));

	/* Remove middle element (12). */
	array_remove(&a, (int *)a.data + 2, sizeof(int));
	assert(a.size == 3 * sizeof(int));
	assert(((int *)a.data)[0] == 10);
	assert(((int *)a.data)[1] == 11);
	assert(((int *)a.data)[2] == 13);

	/* Remove first element (10). */
	array_remove(&a, a.data, sizeof(int));
	assert(a.size == 2 * sizeof(int));
	assert(((int *)a.data)[0] == 11);
	assert(((int *)a.data)[1] == 13);

	/* Remove last element (13). */
	array_remove(&a, (int *)a.data + 1, sizeof(int));
	assert(a.size == sizeof(int));
	assert(((int *)a.data)[0] == 11);

	/* Remove final remaining element (11). */
	array_remove(&a, a.data, sizeof(int));
	assert(a.size == 0);

	wl_array_release(&a);
}

static void
test_rectangle_overlap(void)
{
	struct swc_rectangle a = {10, 20, 30, 40};
	struct swc_rectangle b = {25, 30, 10, 10};
	assert(rectangle_overlap(&a, &b));
	assert(rectangle_overlap(&b, &a));

	/* Half-open edges touching must not overlap. */
	struct swc_rectangle right = {40, 20, 10, 40};
	struct swc_rectangle bottom = {10, 60, 30, 10};
	assert(!rectangle_overlap(&a, &right));
	assert(!rectangle_overlap(&a, &bottom));

	/* Negative origins (multi-monitor / dragged windows). */
	struct swc_rectangle neg1 = {-100, -50, 120, 60};
	struct swc_rectangle neg2 = {-30, -20, 40, 40};
	struct swc_rectangle neg_disjoint = {-200, -50, 50, 60};
	assert(rectangle_overlap(&neg1, &neg2));
	assert(!rectangle_overlap(&neg1, &neg_disjoint));

	/* Extreme signed negative origin vs positive rectangle (NEU-23). */
	struct swc_rectangle far_neg = {INT32_MIN + 10, -10, 100, 20};
	struct swc_rectangle origin = {0, -10, 100, 20};
	assert(!rectangle_overlap(&far_neg, &origin));
	assert(!rectangle_overlap(&origin, &far_neg));

	/* Large uint32_t widths near UINT32_MAX must not wrap unsigned math. */
	struct swc_rectangle wide = {0, 0, UINT32_MAX - 10, 10};
	struct swc_rectangle sample = {100, 0, 10, 10};
	assert(rectangle_overlap(&wide, &sample));
	assert(rectangle_overlap(&sample, &wide));

	/* Zero-size rectangles never overlap. */
	struct swc_rectangle empty_w = {15, 25, 0, 10};
	struct swc_rectangle empty_h = {15, 25, 10, 0};
	assert(!rectangle_overlap(&a, &empty_w));
	assert(!rectangle_overlap(&a, &empty_h));
}

int
main(void)
{
	test_array_remove();
	test_rectangle_overlap();
	puts("util: array_remove and rectangle_overlap passed");
	return 0;
}
