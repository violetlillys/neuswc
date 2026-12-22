/* swc: launch/devmajor-openbsd.c
 *
 * Copyright (c) 2020 Nia Alarie
 * Copyright (c) 2026 uint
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
#include "devmajor.h"
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

static const char *
lookup_devname(dev_t rdev)
{
	const char *name = devname(rdev, S_IFCHR);

	if (!name || name[0] == '?' || (name[0] != '\0' && name[1] == '?') ||
	    name[0] == '#') {
		return NULL;
	}
	return name;
}

static bool
has_prefix(const char *name, const char *prefix)
{
	return strncmp(name, prefix, strlen(prefix)) == 0;
}

bool
device_is_input(dev_t rdev)
{
	const char *name = lookup_devname(rdev);

	if (!name) {
		return false;
	}
	return has_prefix(name, "wskbd") || has_prefix(name, "wsmouse") ||
	       has_prefix(name, "wsmux");
}

bool
device_is_tty(dev_t rdev)
{
	const char *name = lookup_devname(rdev);

	return name && has_prefix(name, "ttyC");
}

bool
device_is_drm(dev_t rdev)
{
	const char *name = lookup_devname(rdev);

	if (!name) {
		return false;
	}
	return has_prefix(name, "drm") || has_prefix(name, "dri/card") ||
	       has_prefix(name, "dri/renderD");
}
