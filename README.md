# thermmon

A Linux kernel module for monitoring cabinet temperature on a Raspberry Pi.
The module only takes measurements and exposes them through a character
device; acting on the readings (alerts, shutdown thresholds) is left to
user-space software.

## Status

Work in progress.

Working:
- Dynamic allocation of a character device number
- Character device (`cdev`) registration with a stub `read`
- Clean load/unload

Planned:
- Automatic `/dev/thermmon` node creation (device class)
- A real `read` that returns a temperature
- A custom DS18B20 1-Wire driver (not based on the kernel's `w1` drivers)
- Additional temperature sources (CPU, disk)

## Build

Requires the kernel headers for the running kernel.

    make

## Usage

    sudo insmod thermmon.ko
    grep thermmon /proc/devices
    sudo dmesg | tail
    sudo rmmod thermmon

Until the device class is added, create the device node by hand using the
major number shown in `/proc/devices`:

    sudo mknod /dev/thermmon c <major> 0

## Tested on

Debian 13 (VirtualBox VM) with a Linux 6.18 kernel built from source.

## License

GPL-2.0
