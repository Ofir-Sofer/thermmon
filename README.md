# thermmon

A Linux kernel module for monitoring cabinet temperature on a Raspberry Pi.
The module only takes measurements and exposes them through a character
device; acting on the readings (alerts, shutdown thresholds) is left to
user-space software.

## Status

Work in progress.

Working:
- Dynamic allocation of a character device number
- Character device (`cdev`) registration
- Clean load/unload, with error unwinding on every init step
- Automatic `/dev/thermmon` node creation (device class)
- `read` returns the temperature as plain text in millidegrees Celsius
  (for example `25000` means 25.000 C), using a fixed fake value for now

Planned:
- Replace the fake value with a real reading
- A custom DS18B20 1-Wire driver (not based on the kernel's `w1` drivers)
- Additional temperature sources (CPU, disk)

## Build

Requires the kernel headers for the running kernel.

    make

## Usage

    sudo insmod thermmon.ko
    grep thermmon /proc/devices
    cat /dev/thermmon
    sudo dmesg | tail
    sudo rmmod thermmon

The device node `/dev/thermmon` is created automatically. To make it readable
by non-root users, install the udev rule:

    sudo cp udev/99-thermmon.rules /etc/udev/rules.d/
    sudo udevadm control --reload

## Tested on

Debian 13 (VirtualBox VM) with a Linux 6.18 kernel built from source.

## License

GPL-2.0
