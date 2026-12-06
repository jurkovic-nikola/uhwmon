# UHWMON ABI

UHWMON accepts native-endian, fixed-width binary messages through `/dev/uhwmon`. Each write must contain exactly one complete message. Messages do not contain pointers.

## Message header

All operations use the same 16-byte header.

| Offset | Field       | Type  | Description              |
|-------:|-------------|-------|--------------------------|
|      0 | `version`   | `u32` | ABI version (2)          |
|      4 | `operation` | `u32` | Operation ID             |
|      8 | `count`     | `u32` | Number of channels       |
|     12 | `reserved`  | `u32` | Operation-specific value |

## Operations

| ID | Operation    | Message size          |
|---:|--------------|-----------------------|
|  1 | `UH_CREATE`  | 80 + 72 × count bytes |
|  2 | `UH_UPDATE`  | 24 + 8 × count bytes  |
|  3 | `UH_DESTROY` | 16 bytes              |

### CREATE

Registers a device and its sensor channels. The header's `reserved` field specifies the measurement expiry time in milliseconds (100–600000).

| Offset | Field               |          Size |
|-------:|---------------------|--------------:|
|      0 | Header              |      16 bytes |
|     16 | Device name         |      64 bytes |
|     80 | Channel descriptors | 72 bytes each |

Each channel descriptor contains:

| Offset | Field           | Type       |
|-------:|-----------------|------------|
|      0 | Sensor type     | `u32`      |
|      4 | Reserved (zero) | `u32`      |
|      8 | Sensor label    | `char[64]` |

- Device names must contain 1–63 ASCII alphanumeric characters or underscores.
- Sensor labels must contain 1–63 bytes without ASCII control characters.
- Names and labels must be NUL-terminated.
- Duplicate active device names are rejected with `EEXIST`.
- Stable device identity is the caller's responsibility. Use a sanitized, persistent hardware identifier.

### UPDATE

Updates the measurement snapshot of a registered device. The header's `reserved` field must be zero and `count` must match the registered channel count.

| Offset | Field           | Type         |
|-------:|-----------------|--------------|
|      0 | Header          | 16 bytes     |
|     16 | Validity bitmap | `u64`        |
|     24 | Sensor values   | `s64[count]` |

All registered channels must be included in the message, in their original registration order. Bit `i` of the validity bitmap corresponds to value `i` (zero-based). Clear the bit for an unavailable measurement. Bits beyond the registered channel count must be zero.

Values must fit within the kernel's signed `long` range. Humidity values must be between 0 and 100000. Negative values are allowed only for temperature, voltage and current. Value range checks apply to channels marked valid.

The entire update is validated before committing the snapshot. A rejected update does not modify existing measurements.

### DESTROY

Unregisters the device associated with the open file. The message contains only the header, with `count` and `reserved` set to zero.

A new device can be registered using the same file descriptor after a successful DESTROY.

## Sensor types

| ID | Type        | Unit                 | Raw value | Measurement |
|---:|-------------|----------------------|----------:|-------------|
|  1 | Temperature | Millidegrees Celsius |     32500 | 32.5 °C     |
|  2 | Fan         | RPM                  |      2400 | 2400 RPM    |
|  3 | Voltage     | Millivolts           |     12080 | 12.08 V     |
|  4 | Current     | Milliamperes         |     40100 | 40.1 A      |
|  5 | Power       | Microwatts           | 482000000 | 482 W       |
|  6 | Energy      | Microjoules          |   1000000 | 1 J         |
|  7 | Humidity    | Milli-percent RH     |     47500 | 47.5% RH    |
|  8 | Frequency   | Hz                   |  24000000 | 24 MHz      |

## Device lifecycle

Each open file description can own one registered device. Closing its final reference automatically unregisters the device, including when the publishing process is terminated with `SIGKILL`. Duplicated or inherited file descriptors can keep a device registered until the final reference is closed.

## Measurement validity

Measurements expire according to the timeout specified during CREATE. Expiration uses the kernel boottime clock, which includes time spent in suspend.

Reading a sensor value returns `ENODATA` in the following cases:

- No measurement has been published yet.
- The measurement snapshot has expired.
- The corresponding channel is marked invalid.

Updates are atomic at snapshot level. Reading multiple sysfs attributes separately does not guarantee that all values belong to the same snapshot.

## Limits

| Resource                             |          Limit |
|--------------------------------------|---------------:|
| Channels per device                  |             64 |
| Open file descriptions (system-wide) |            128 |
| Registered devices (system-wide)     |            128 |
| Registered devices per opening UID   |             32 |
| Device name                          | 63 bytes + NUL |
| Sensor label                         | 63 bytes + NUL |
| Measurement expiry                   |  100–600000 ms |

## Access

Published sysfs attributes are publicly readable and read-only. UHWMON exposes measurements supplied by userspace publishers; it does not verify their hardware origin or accuracy.

The ABI definitions are available in [`include/uhwmon.h`](../include/uhwmon.h).
