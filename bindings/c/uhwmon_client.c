/* SPDX-License-Identifier: GPL-2.0-only */
#include "uhwmon_client.h"
#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

_Static_assert(sizeof(struct uh_header)==16, "header ABI");
_Static_assert(sizeof(struct uh_sensor)==72, "sensor ABI");
_Static_assert(sizeof(struct uh_create)==80, "create ABI");
_Static_assert(sizeof(struct uh_update)==24, "update ABI");

static int send_message(int fd, const void *buf, size_t size)
{
    ssize_t n = write(fd, buf, size);
    if (n < 0)
        return -1;
    if ((size_t)n != size) {
        errno = EIO;
        return -1;
    }
    return 0;
}

int uhwmon_create(const char *name, const struct uh_sensor *sensors, unsigned count, unsigned expiry_ms)
{
    struct uh_create *msg;
    size_t size;
    int fd, saved;

    if (!name || !sensors || !name[0] || strlen(name) >= 64 || !count || count > UH_MAX || expiry_ms < 100 || expiry_ms > 600000) {
        errno = EINVAL;
        return -1;
    }
    size = sizeof(*msg) + count * sizeof(*sensors);
    msg = calloc(1, size);
    if (!msg)
        return -1;
    msg->h = (struct uh_header){UH_VERSION, UH_CREATE, count, expiry_ms};
    memcpy(msg->name, name, strlen(name));
    memcpy(msg->sensors, sensors, count * sizeof(*sensors));
    fd = open("/dev/uhwmon", O_WRONLY | O_CLOEXEC);
    if (fd >= 0 && send_message(fd, msg, size)) {
        saved = errno;
        close(fd);
        errno = saved;
        fd = -1;
    }
    saved = errno;
    free(msg);
    errno = saved;
    return fd;
}

int uhwmon_update(int fd, const __s64 *values, unsigned count, __u64 valid)
{
    struct uh_update *msg;
    size_t size;
    int ret, saved;

    if (!values || !count || count > UH_MAX) {
        errno = EINVAL;
        return -1;
    }
    size = sizeof(*msg) + count * sizeof(*values);
    msg = calloc(1, size);
    if (!msg)
        return -1;
    msg->h = (struct uh_header){UH_VERSION, UH_UPDATE, count, 0};
    msg->valid = valid;
    memcpy(msg->values, values, count * sizeof(*values));
    ret = send_message(fd, msg, size);
    saved = errno;
    free(msg);
    errno = saved;
    return ret;
}
