/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef UHWMON_CLIENT_H
#define UHWMON_CLIENT_H
#include "../../include/uhwmon.h"
/* Returns owned fd or -1 with errno. Close fd to remove device. */
int uhwmon_create(const char *name, const struct uh_sensor *sensors, unsigned count, unsigned expiry_ms);
int uhwmon_update(int fd, const __s64 *values, unsigned count, __u64 valid);
#endif
