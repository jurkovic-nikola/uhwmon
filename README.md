# UHWMON - Userspace Hardware Monitoring
A Linux kernel module for exposing hardware sensors from userspace applications via the native Linux HWMON subsystem.

Sensors are accessible via `lm-sensors`, KDE System Monitor and other applications that use hwmon.

## Features
- Temperature, fan / pump RPM, voltage, current, power, energy, humidity and frequency sensors.
- Custom device names and sensor labels.
- Up to 64 sensors per device.
- Automatic device removal when the last reference to the open file is closed.
- Configurable sensor data expiration.
- C and Go bindings.
- No additional daemon is required.

## Info
- UHWMON does not communicate with physical hardware. Sensor data is provided by the application via `/dev/uhwmon`.
- All registered hwmon sensors are read-only.
- Use this at your own risk.

## Requirements
- GCC
- make
- Linux kernel development headers for your running kernel
- lm-sensors (optional)
- Go 1.22 or later (optional, for Go examples and bindings)
- DKMS (optional)

```bash
# RPM based distros (Fedora)
sudo dnf install gcc make kernel-devel-$(uname -r) lm_sensors

# DEB based distros
sudo apt install build-essential linux-headers-$(uname -r) lm-sensors
```

## Installation (manual)
Run the following commands from the UHWMON source directory.

```bash
make
sudo groupadd -f uhwmon
sudo usermod -aG uhwmon "$USER"
sudo install -m 0644 99-uhwmon.rules /etc/udev/rules.d/
sudo udevadm control --reload-rules
sudo insmod ./uhwmon.ko
sudo udevadm trigger --subsystem-match=misc --sysname-match=uhwmon
sudo udevadm settle
```
Log out and log back in after adding your user to the `uhwmon` group. If you are using a system service, add the service user to this group and restart the service.

## Installation (DKMS)
Install `dkms` and the required kernel development headers. If you have loaded UHWMON manually, stop any applications using it and unload the module first.

```bash
sudo mkdir -p /usr/src/uhwmon-0.1.0/include
sudo install -m 0644 uhwmon.c Makefile dkms.conf go.mod /usr/src/uhwmon-0.1.0/
sudo install -m 0644 include/uhwmon.h /usr/src/uhwmon-0.1.0/include/
sudo dkms add -m uhwmon -v 0.1.0
sudo dkms build -m uhwmon -v 0.1.0
sudo dkms install -m uhwmon -v 0.1.0
sudo modprobe uhwmon
```
Configure permissions for non-root applications:

```bash
sudo groupadd -f uhwmon
sudo usermod -aG uhwmon "$USER"
sudo install -m 0644 99-uhwmon.rules /etc/udev/rules.d/
sudo udevadm control --reload-rules
sudo udevadm trigger --subsystem-match=misc --sysname-match=uhwmon
sudo udevadm settle
```
Log out and log back in after adding your user to the `uhwmon` group. If you are using a system service, add the service user to this group and restart the service.

To load the module on system startup:

```bash
echo uhwmon | sudo tee /etc/modules-load.d/uhwmon.conf
```
- If Secure Boot is enabled, the module needs to be signed with a trusted key.

## Usage
### Go example
```bash
go run ./examples/go -name uhwmon_test
```

### C example
```bash
gcc -Wall -Wextra -o sensor-test-c examples/c/main.c bindings/c/uhwmon_client.c
./sensor-test-c
```

Use `sensors` in another terminal to view registered sensors. Stop the example with Ctrl+C to remove its sensors.

## API
- C: `bindings/c/uhwmon_client.h`
- Go: `bindings/go/uhwmon.go`
- [UHWMON ABI and sensor units](docs/abi.md)
- See `examples/` for usage.

## Uninstall
Stop all applications using UHWMON before removing the module.

```bash
sudo rmmod uhwmon
# If installed via DKMS
sudo dkms remove -m uhwmon -v 0.1.0 --all
sudo rm -f /etc/modules-load.d/uhwmon.conf
sudo rm -f /etc/udev/rules.d/99-uhwmon.rules
sudo udevadm control --reload-rules
```

## License
GPL-2.0-only. See [LICENSE](LICENSE).
