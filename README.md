# thermmon

A Linux kernel module for monitoring cabinet temperature on a Raspberry Pi.
The module only takes measurements and exposes them through a character
device; acting on the readings (alerts, shutdown thresholds) is left to
user-space software.

## Status

Work in progress. The full DS18B20 read sequence works against a simulated
sensor; the real GPIO bus layer has not been written yet.

Working:
- Dynamic allocation of a character device number
- Character device (`cdev`) registration
- Clean load/unload, with error unwinding on every init step
- Automatic `/dev/thermmon` node creation (device class)
- `read` returns the temperature as plain text in millidegrees Celsius
  (for example `25062` means 25.062 C)
- DS18B20 read sequence: reset, Skip ROM, Convert T, wait, reset, Skip ROM,
  Read Scratchpad, 9-byte read, CRC check, conversion to millidegrees
- CRC-8 (Dallas/Maxim), written by hand
- Bit-level bus abstraction (`struct thermmon_comm_ops`) so the sensor logic
  does not depend on the hardware
- A simulated DS18B20 implementing that abstraction, used for testing in a VM
- Reads are serialised with a mutex, since the bus allows one transaction at
  a time

Planned:
- Real GPIO implementation of the bus operations (reset, write bit, read bit)
  for the Raspberry Pi
- Additional temperature sources (CPU, disk)

## Design

    read() on /dev/thermmon
      -> thermmon_read_temp_mc()       sensor sequence, CRC check, conversion
        -> thermmon_read_byte / thermmon_write_byte
          -> thermmon_comm_ops         reset / write_bit / read_bit

Only the bottom layer talks to hardware. It is selected in `thermmon_init()`:
the simulated sensor on a VM, and a GPIO implementation on the Pi.

The CRC-8 is implemented in the module on purpose. The kernel's
`<linux/crc8.h>` library needs `CONFIG_CRC8`, which is not enabled in every
kernel configuration, and the algorithm is about ten lines.

## Build

Requires the kernel headers for the running kernel.

    make

## Usage

    sudo insmod thermmon.ko
    grep thermmon /proc/devices
    cat /dev/thermmon
    sudo dmesg | tail
    sudo rmmod thermmon

A read takes about 0.75 s, the DS18B20 conversion time at 12-bit resolution.

The device node `/dev/thermmon` is created automatically. To make it readable
by non-root users, install the udev rule:

    sudo cp udev/99-thermmon.rules /etc/udev/rules.d/
    sudo udevadm control --reload

## Tested on

Debian 13 (VirtualBox VM) with a Linux 6.18 kernel built from source, using
the simulated sensor. Not yet tested on real hardware.

## License

GPL-2.0