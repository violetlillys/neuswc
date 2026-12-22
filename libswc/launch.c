/* swc: libswc/launch.c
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

#include "launch.h"
#include "event.h"
#include "internal.h"
#include "launch/protocol.h"
#include "util.h"

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <sys/socket.h>
#include <sys/uio.h>
#if defined(__FreeBSD__) || defined(__NetBSD__)
#include <sys/un.h>
#endif
#ifdef __FreeBSD__
#include <sys/ucred.h>
#endif
#include <unistd.h>
#include <wayland-server.h>

static struct {
	int socket;
	struct wl_event_source *source;
	uint32_t next_serial;
} launch = {.socket = -1};

static void
disconnect_launcher(void)
{
	if (launch.source) {
		wl_event_source_remove(launch.source);
		launch.source = NULL;
	}
	if (launch.socket >= 0) {
		close(launch.socket);
		launch.socket = -1;
	}
	/* Device access and VT ownership cannot survive the helper. Stop the
	 * session rather than dispatching EOF as an event or spinning on it. */
	swc_deactivate();
	wl_display_terminate(swc.display);
}

static bool
handle_event(struct swc_launch_event *event)
{
	switch (event->type) {
	case SWC_LAUNCH_EVENT_ACTIVATE:
		swc_activate();
		break;
	case SWC_LAUNCH_EVENT_DEACTIVATE:
		swc_deactivate();
		break;
	default:
		return false;
	}

	return true;
}

static int
handle_data(int fd, uint32_t mask, void *data)
{
	struct swc_launch_event event;
	struct iovec iov[1] = {
	    {.iov_base = &event, .iov_len = sizeof(event)},
	};

	if (mask & (WL_EVENT_HANGUP | WL_EVENT_ERROR)) {
		disconnect_launcher();
		return 0;
	}
	ssize_t size = receive_fd(fd, NULL, iov, 1);
	if (size == (ssize_t)sizeof(event)) {
		if (!handle_event(&event))
			disconnect_launcher();
	} else if (size >= 0 || (errno != EAGAIN && errno != EWOULDBLOCK)) {
		disconnect_launcher();
	}
	return 0;
}

bool
launch_initialize(void)
{
	char *socket_string, *end;
	int fd, type;
	socklen_t len = sizeof(type);
	struct sockaddr_storage addr;
	socklen_t addr_len = sizeof(addr);

	if (!(socket_string = getenv(SWC_LAUNCH_SOCKET_ENV))) {
		return false;
	}

	errno = 0;
	long socket_number = strtol(socket_string, &end, 10);
	if (errno || end == socket_string || *end || socket_number < 0 ||
	    socket_number > INT_MAX) {
		return false;
	}
	fd = (int)socket_number;

	unsetenv(SWC_LAUNCH_SOCKET_ENV);

	/* Validate that the descriptor is actually a stream/seqpacket Unix socket
	 * owned by the privileged launcher before mutating flags or registering
	 * it on the event loop. Do not close an unvalidated descriptor. */
	if (getsockopt(fd, SOL_SOCKET, SO_TYPE, &type, &len) < 0 ||
	    (type != SOCK_SEQPACKET && type != SOCK_STREAM)) {
		return false;
	}
	if (getsockname(fd, (struct sockaddr *)&addr, &addr_len) < 0 ||
	    addr.ss_family != AF_UNIX) {
		return false;
	}
#if defined(SO_PEERCRED) && defined(__linux__)
	{
		struct ucred cred;
		socklen_t cred_len = sizeof(cred);

		if (getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &cred, &cred_len) < 0 ||
		    cred_len != sizeof(cred) || cred.uid != 0) {
			return false;
		}
	}
#elif defined(SO_PEERCRED) && defined(__OpenBSD__)
	{
		struct sockpeercred cred;
		socklen_t cred_len = sizeof(cred);

		if (getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &cred, &cred_len) < 0 ||
		    cred_len != sizeof(cred) || cred.uid != 0) {
			return false;
		}
	}
#elif defined(LOCAL_PEERCRED) && defined(__FreeBSD__)
	{
		struct xucred cred;
		socklen_t cred_len = sizeof(cred);

		if (getsockopt(fd, SOL_LOCAL, LOCAL_PEERCRED, &cred, &cred_len) < 0 ||
		    cred_len != sizeof(cred) || cred.cr_version != XUCRED_VERSION ||
		    cred.cr_uid != 0) {
			return false;
		}
	}
#elif defined(LOCAL_PEEREID) && defined(__NetBSD__)
	{
		struct unpcbid cred;
		socklen_t cred_len = sizeof(cred);

		if (getsockopt(fd, 0, LOCAL_PEEREID, &cred, &cred_len) < 0 ||
		    cred_len != sizeof(cred) || cred.unp_euid != 0) {
			return false;
		}
	}
#endif

	launch.socket = fd;
	if (fcntl(launch.socket, F_SETFD, FD_CLOEXEC) < 0) {
		close(launch.socket);
		launch.socket = -1;
		return false;
	}

	launch.source = wl_event_loop_add_fd(swc.event_loop, launch.socket,
	                                     WL_EVENT_READABLE, &handle_data, NULL);
	if (!launch.source) {
		close(launch.socket);
		launch.socket = -1;
		return false;
	}

	return true;
}

void
launch_finalize(void)
{
	if (launch.source) {
		wl_event_source_remove(launch.source);
		launch.source = NULL;
	}
	if (launch.socket >= 0) {
		close(launch.socket);
		launch.socket = -1;
	}
}

static bool
send_request(struct swc_launch_request *request, const void *data, size_t size,
             struct swc_launch_event *event, int out_fd, int *in_fd)
{
	struct iovec request_iov[2] = {
	    {.iov_base = request, .iov_len = sizeof(*request)},
	    {.iov_base = (void *)data, .iov_len = size},
	};
	struct iovec response_iov[1] = {
	    {.iov_base = event, .iov_len = sizeof(*event)},
	};

	request->serial = ++launch.next_serial;

	if (in_fd)
		*in_fd = -1;
	if (launch.socket < 0)
		return false;
	if (send_fd(launch.socket, out_fd, request_iov, 1 + (size > 0)) !=
	    (ssize_t)(sizeof(*request) + size)) {
		disconnect_launcher();
		return false;
	}

	for (;;) {
		int received = -1;
		ssize_t count = receive_fd(launch.socket, &received, response_iov, 1);
		if (count != (ssize_t)sizeof(*event)) {
			if (received >= 0)
				close(received);
			disconnect_launcher();
			return false;
		}
		if (event->type == SWC_LAUNCH_EVENT_RESPONSE &&
		    event->serial == request->serial) {
			if (event->success && in_fd)
				*in_fd = received;
			else if (received >= 0)
				close(received);
			return true;
		}
		if (received >= 0)
			close(received);
		if (!handle_event(event)) {
			disconnect_launcher();
			return false;
		}
	}
}

int
launch_open_device(const char *path, int flags)
{
	struct swc_launch_request request;
	struct swc_launch_event response;
	int fd;

	request.type = SWC_LAUNCH_REQUEST_OPEN_DEVICE;
	request.flags = flags;

	if (!send_request(&request, path, strlen(path) + 1, &response, -1, &fd)) {
		return -1;
	}

	return fd;
}

bool
launch_activate_vt(unsigned vt)
{
	struct swc_launch_request request;
	struct swc_launch_event response;

	request.type = SWC_LAUNCH_REQUEST_ACTIVATE_VT;
	request.vt = vt;

	if (!send_request(&request, NULL, 0, &response, -1, NULL)) {
		return false;
	}

	return response.success;
}
