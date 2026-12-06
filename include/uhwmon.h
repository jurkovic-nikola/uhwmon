/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * UHWMON userspace ABI
 * Copyright (C) 2026 Nikola Jurkovic
 */

#ifndef UHWMON_H
#define UHWMON_H

#include <linux/types.h>

#define UH_VERSION 2
#define UH_MAX 64

#define UH_CREATE 1
#define UH_UPDATE 2
#define UH_DESTROY 3

#define UH_TEMPERATURE 1
#define UH_FAN 2
#define UH_VOLTAGE 3
#define UH_CURRENT 4
#define UH_POWER 5
#define UH_ENERGY 6
#define UH_HUMIDITY 7
#define UH_FREQUENCY 8

/* Native endian. One complete message per write. */
struct uh_header {
	__u32 version;
	__u32 operation;
	__u32 count;
	__u32 reserved;
};

struct uh_sensor {
	__u32 type;
	__u32 reserved;
	char label[64];
};

/* CREATE: reserved is expiry in milliseconds (100..600000). */
struct uh_create {
	struct uh_header h;
	char name[64];
	struct uh_sensor sensors[];
};

/* UPDATE: reserved is zero; valid bit i corresponds to values[i]. */
struct uh_update {
	struct uh_header h;
	__u64 valid;
	__s64 values[];
};

#endif /* UHWMON_H */
