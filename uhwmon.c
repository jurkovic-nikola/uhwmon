// SPDX-License-Identifier: GPL-2.0-only
/*
 * UHWMON - Userspace Hardware Monitoring
 *
 * Copyright (C) 2026 Nikola Jurkovic
 *
 * Generic userspace interface for publishing hardware measurements
 * through the native Linux hardware monitoring subsystem.
 */

#include <linux/module.h>
#include <linux/miscdevice.h>
#include <linux/fs.h>
#include <linux/hwmon.h>
#include <linux/slab.h>
#include <linux/uaccess.h>
#include <linux/mutex.h>
#include <linux/timekeeping.h>
#include <linux/ctype.h>
#include <linux/hwmon-sysfs.h>
#include <linux/list.h>
#include <linux/cred.h>

#include "include/uhwmon.h"

#define UH_TYPES 7
#define UH_LIMIT 128
#define UH_UID_LIMIT 32

struct uh_frequency {
	struct sensor_device_attribute input;
	struct sensor_device_attribute label;
	char input_name[24];
	char label_name[24];
};

struct uh_device {
	/* Protects cached values, validity flags and expiration state. */
	struct mutex lock;
	struct device *dev;
	char name[64];
	struct uh_sensor sensors[UH_MAX];
	long values[UH_MAX];
	unsigned int count;
	u64 updated;
	u64 valid;
	u64 expiry;
	struct list_head entry;
	kuid_t owner;
	struct uh_frequency frequencies[UH_MAX];
	struct attribute *extra_attrs[2 * UH_MAX + 1];
	struct attribute_group extra_group;
	const struct attribute_group *extra_groups[2];
	u32 config[UH_TYPES][UH_MAX + 1];
	unsigned int map[UH_TYPES][UH_MAX];
	struct hwmon_channel_info channels[UH_TYPES];
	const struct hwmon_channel_info *info[UH_TYPES + 1];
	struct hwmon_chip_info chip;
};

/* Public types are independent of kernel enum numbering. */
static const enum hwmon_sensor_types types[] = {
	hwmon_temp, hwmon_fan, hwmon_in, hwmon_curr,
	hwmon_power, hwmon_energy, hwmon_humidity,
};

static const u32 masks[] = {
	HWMON_T_INPUT | HWMON_T_LABEL, HWMON_F_INPUT | HWMON_F_LABEL,
	HWMON_I_INPUT | HWMON_I_LABEL, HWMON_C_INPUT | HWMON_C_LABEL,
	HWMON_P_INPUT | HWMON_P_LABEL, HWMON_E_INPUT | HWMON_E_LABEL,
	HWMON_H_INPUT | HWMON_H_LABEL,
};

static int type_index(enum hwmon_sensor_types type)
{
	int i;

	for (i = 0; i < UH_TYPES; i++) {
		if (types[i] == type)
			return i;
	}
	return -EINVAL;
}

static umode_t uh_visible(const void *data, enum hwmon_sensor_types type,
			  u32 attr, int channel)
{
	int i = type_index(type);

	return i >= 0 && channel >= 0 && channel < UH_MAX &&
	       attr < 32 && (masks[i] & BIT(attr)) ? 0444 : 0;
}

static int uh_read(struct device *dev, enum hwmon_sensor_types type,
		   u32 attr, int channel, long *value)
{
	struct uh_device *d = dev_get_drvdata(dev);
	int i = type_index(type);
	int ret = 0;

	if (i < 0 || channel < 0 || channel >= UH_MAX ||
	    !d->config[i][channel])
		return -EINVAL;
	mutex_lock(&d->lock);
	if (!(d->valid & BIT_ULL(d->map[i][channel])) ||
	    ktime_get_boottime_ns() - d->updated >= d->expiry)
		ret = -ENODATA;
	else
		*value = d->values[d->map[i][channel]];
	mutex_unlock(&d->lock);
	return ret;
}

static int uh_read_string(struct device *dev, enum hwmon_sensor_types type,
			  u32 attr, int channel, const char **value)
{
	struct uh_device *d = dev_get_drvdata(dev);
	int i = type_index(type);

	if (i < 0 || channel < 0 || channel >= UH_MAX ||
	    !d->config[i][channel])
		return -EINVAL;
	*value = d->sensors[d->map[i][channel]].label;
	return 0;
}

static const struct hwmon_ops uh_ops = {
	.is_visible = uh_visible,
	.read = uh_read,
	.read_string = uh_read_string,
};

static LIST_HEAD(uh_devices);
static DEFINE_MUTEX(uh_devices_lock);
static atomic_t uh_open_count = ATOMIC_INIT(0);

/*
 * Frequency is a standard libsensors attribute, but older hwmon APIs
 * lack a frequency channel enum. Use read-only extra sysfs attributes.
 */
static ssize_t uh_freq_input(struct device *dev,
			     struct device_attribute *attr, char *buf)
{
	struct uh_device *d = dev_get_drvdata(dev);
	unsigned int i = to_sensor_dev_attr(attr)->index;
	ssize_t ret;

	mutex_lock(&d->lock);
	if (!(d->valid & BIT_ULL(i)) ||
	    ktime_get_boottime_ns() - d->updated >= d->expiry)
		ret = -ENODATA;
	else
		ret = sysfs_emit(buf, "%ld\n", d->values[i]);
	mutex_unlock(&d->lock);
	return ret;
}

static ssize_t uh_freq_label(struct device *dev,
			     struct device_attribute *attr, char *buf)
{
	struct uh_device *d = dev_get_drvdata(dev);
	unsigned int i = to_sensor_dev_attr(attr)->index;

	return sysfs_emit(buf, "%s\n", d->sensors[i].label);
}

static void uh_add_frequency(struct uh_device *d, unsigned int n,
			     unsigned int index)
{
	struct uh_frequency *f = &d->frequencies[n];

	snprintf(f->input_name, sizeof(f->input_name), "freq%u_input", n + 1);
	snprintf(f->label_name, sizeof(f->label_name), "freq%u_label", n + 1);
	sysfs_attr_init(&f->input.dev_attr.attr);
	sysfs_attr_init(&f->label.dev_attr.attr);
	f->input.dev_attr.attr.name = f->input_name;
	f->label.dev_attr.attr.name = f->label_name;
	f->input.dev_attr.attr.mode = 0444;
	f->label.dev_attr.attr.mode = 0444;
	f->input.dev_attr.show = uh_freq_input;
	f->label.dev_attr.show = uh_freq_label;
	f->input.index = index;
	f->label.index = index;
	d->extra_attrs[n * 2] = &f->input.dev_attr.attr;
	d->extra_attrs[n * 2 + 1] = &f->label.dev_attr.attr;
}

/* Reserve names and bound total registered devices and per-UID usage. */
static int uh_reserve(struct uh_device *d)
{
	struct uh_device *other;
	unsigned int total = 0;
	unsigned int owned = 0;
	int ret = 0;

	mutex_lock(&uh_devices_lock);
	list_for_each_entry(other, &uh_devices, entry) {
		if (!strcmp(other->name, d->name)) {
			ret = -EEXIST;
			goto out;
		}
		total++;
		if (uid_eq(other->owner, d->owner))
			owned++;
	}
	if (total >= UH_LIMIT || owned >= UH_UID_LIMIT)
		ret = -ENOSPC;
	else
		list_add(&d->entry, &uh_devices);
out:
	mutex_unlock(&uh_devices_lock);
	return ret;
}

static void uh_unreserve(struct uh_device *d)
{
	mutex_lock(&uh_devices_lock);
	list_del(&d->entry);
	mutex_unlock(&uh_devices_lock);
}

static void uh_destroy(struct uh_device *d)
{
	if (d->dev) {
		hwmon_device_unregister(d->dev);
		d->dev = NULL;
		uh_unreserve(d);
	}
}

/* Serialize lifecycle separately from sensor callbacks. */
struct uh_file {
	/* Serializes device creation, updates and destruction. */
	struct mutex lifecycle;
	struct uh_device *d;
	kuid_t owner;
};

static int uh_open(struct inode *inode, struct file *file)
{
	struct uh_file *f;

	if (atomic_inc_return(&uh_open_count) > UH_LIMIT) {
		atomic_dec(&uh_open_count);
		return -ENOSPC;
	}
	f = kzalloc(sizeof(*f), GFP_KERNEL);
	if (!f) {
		atomic_dec(&uh_open_count);
		return -ENOMEM;
	}
	f->owner = current_uid();
	mutex_init(&f->lifecycle);
	file->private_data = f;
	return 0;
}

static int uh_release(struct inode *inode, struct file *file)
{
	struct uh_file *f = file->private_data;

	if (f->d) {
		uh_destroy(f->d);
		kfree(f->d);
	}
	kfree(f);
	atomic_dec(&uh_open_count);
	return 0;
}

static struct miscdevice uh_misc;

static int uh_register(struct uh_file *f, const struct uh_create *c)
{
	struct uh_device *d;
	unsigned int counts[UH_TYPES] = {};
	unsigned int i, t, j;
	unsigned int n = 0;
	unsigned int frequency_count = 0;
	int ret;

	if (f->d)
		return -EBUSY;
	if (!memchr(c->name, '\0', sizeof(c->name)) || !c->name[0])
		return -EINVAL;
	for (i = 0; c->name[i]; i++) {
		if (!isalnum(c->name[i]) && c->name[i] != '_')
			return -EINVAL;
	}
	d = kzalloc(sizeof(*d), GFP_KERNEL);
	if (!d)
		return -ENOMEM;
	mutex_init(&d->lock);
	strscpy(d->name, c->name, sizeof(d->name));
	d->count = c->h.count;
	d->owner = f->owner;
	d->expiry = (u64)c->h.reserved * NSEC_PER_MSEC;
	for (i = 0; i < d->count; i++) {
		const struct uh_sensor *s = &c->sensors[i];

		if (!s->type || s->type > UH_FREQUENCY || s->reserved ||
		    !memchr(s->label, '\0', sizeof(s->label)) ||
		    !s->label[0]) {
			ret = -EINVAL;
			goto fail;
		}
		for (j = 0; s->label[j]; j++) {
			if ((unsigned char)s->label[j] < 32 ||
			    s->label[j] == 127) {
				ret = -EINVAL;
				goto fail;
			}
		}
		t = s->type - 1;
		d->sensors[i] = *s;
		if (s->type == UH_FREQUENCY) {
			uh_add_frequency(d, frequency_count++, i);
			continue;
		}
		d->map[t][counts[t]] = i;
		d->config[t][counts[t]++] = masks[t];
	}
	for (i = 0; i < UH_TYPES; i++) {
		if (!counts[i])
			continue;
		d->channels[i].type = types[i];
		d->channels[i].config = d->config[i];
		d->info[n++] = &d->channels[i];
	}
	d->chip.ops = &uh_ops;
	d->chip.info = d->info;
	d->extra_group.attrs = d->extra_attrs;
	d->extra_groups[0] = &d->extra_group;
	ret = uh_reserve(d);
	if (ret)
		goto fail;
	if (n) {
		d->dev = hwmon_device_register_with_info(uh_misc.this_device,
							 d->name, d, &d->chip,
							 d->extra_groups);
	} else {
		/* Frequency-only devices have no standard channel info. */
		d->dev = hwmon_device_register_with_groups(uh_misc.this_device,
							   d->name, d,
							   d->extra_groups);
	}
	if (IS_ERR(d->dev)) {
		ret = PTR_ERR(d->dev);
		uh_unreserve(d);
		goto fail;
	}
	f->d = d;
	return 0;
fail:
	kfree(d);
	return ret;
}

/* Keep public sensor IDs separate from the internal hwmon enums. */
static bool uh_value_valid(u32 type, s64 value)
{
	if (value > LONG_MAX || value < LONG_MIN)
		return false;

	switch (type) {
	case UH_TEMPERATURE:
	case UH_VOLTAGE:
	case UH_CURRENT:
		return true;
	case UH_HUMIDITY:
		return value >= 0 && value <= 100000;
	default:
		return value >= 0;
	}
}

static int uh_handle_create(struct uh_file *f, const struct uh_header *h,
			    size_t len)
{
	if (!h->count || h->reserved < 100 || h->reserved > 600000 ||
	    len != sizeof(struct uh_create) +
	    h->count * sizeof(struct uh_sensor))
		return -EINVAL;

	return uh_register(f, (const struct uh_create *)h);
}

static int uh_handle_update(struct uh_file *f, const struct uh_header *h,
			    size_t len)
{
	const struct uh_update *u = (const struct uh_update *)h;
	struct uh_device *d = f->d;
	unsigned int i;

	if (!d || h->count != d->count ||
	    len != sizeof(*u) + h->count * sizeof(__s64))
		return -EINVAL;

	if (h->count < 64 && (u->valid >> h->count))
		return -EINVAL;

	for (i = 0; i < h->count; i++) {
		if (!(u->valid & BIT_ULL(i)))
			continue;
		if (!uh_value_valid(d->sensors[i].type, u->values[i]))
			return -EINVAL;
	}

	mutex_lock(&d->lock);
	for (i = 0; i < h->count; i++)
		d->values[i] = (u->valid & BIT_ULL(i)) ? u->values[i] : 0;
	d->updated = ktime_get_boottime_ns();
	d->valid = u->valid;
	mutex_unlock(&d->lock);

	return 0;
}

static int uh_handle_destroy(struct uh_file *f, const struct uh_header *h,
			     size_t len)
{
	if (len != sizeof(*h) || h->count || !f->d)
		return -EINVAL;

	uh_destroy(f->d);
	kfree(f->d);
	f->d = NULL;

	return 0;
}

static ssize_t uh_write(struct file *file, const char __user *buf,
			size_t len, loff_t *pos)
{
	struct uh_file *f = file->private_data;
	struct uh_header *h;
	int ret = -EINVAL;

	if (len < sizeof(*h) ||
	    len > sizeof(struct uh_create) +
	    UH_MAX * sizeof(struct uh_sensor))
		return -EINVAL;

	h = memdup_user(buf, len);
	if (IS_ERR(h))
		return PTR_ERR(h);

	if (h->version != UH_VERSION || h->count > UH_MAX ||
	    (h->operation != UH_CREATE && h->reserved))
		goto out;

	mutex_lock(&f->lifecycle);
	switch (h->operation) {
	case UH_CREATE:
		ret = uh_handle_create(f, h, len);
		break;
	case UH_UPDATE:
		ret = uh_handle_update(f, h, len);
		break;
	case UH_DESTROY:
		ret = uh_handle_destroy(f, h, len);
		break;
	}
	mutex_unlock(&f->lifecycle);
out:
	kfree(h);
	if (ret)
		return ret;

	return len;
}

static const struct file_operations uh_fops = {
	.owner = THIS_MODULE,
	.open = uh_open,
	.release = uh_release,
	.write = uh_write,
};

static struct miscdevice uh_misc = {
	.minor = MISC_DYNAMIC_MINOR,
	.name = "uhwmon",
	.fops = &uh_fops,
	.mode = 0600,
};
module_misc_device(uh_misc);
MODULE_AUTHOR("Nikola Jurkovic");
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("Native Linux hardware monitoring for userspace drivers");
MODULE_VERSION("0.1.0");
