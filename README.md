# thermmon

A Linux kernel module for monitoring cabinet temperature on a Raspberry Pi.
It talks to a DS18B20 1-Wire sensor with a hand-written driver (it does not
use the kernel's `w1` drivers) and exposes the temperature through a
character device. The module only takes measurements; acting on them
(alerts, shutdown thresholds) is left to user-space software.

## Status

Work in progress. The driver reads a real DS18B20 on a Raspberry Pi 5.

Working:
- Platform driver bound to a device tree overlay, which supplies the GPIO pin
- Character device `/dev/thermmon`, created automatically (device class)
- Clean probe/remove, with error unwinding on every step
- `read` returns the temperature as plain text in millidegrees Celsius
  (for example `25937` means 25.937 C)
- DS18B20 read sequence: reset, Skip ROM, Convert T, wait, reset, Skip ROM,
  Read Scratchpad, 9-byte read, CRC check, conversion to millidegrees
- CRC-8 (Dallas/Maxim), written by hand
- Bit-level bus abstraction (`struct thermmon_comm_ops`) so the sensor logic
  does not depend on the hardware
- Real bit-banged 1-Wire implementation on an open-drain GPIO line
  (`udelay` timings, interrupts disabled during each time slot)
- A simulated DS18B20 implementing the same abstraction (kept in the source
  for testing; not currently selected)
- Reads are serialised with a mutex, since the bus allows one transaction at
  a time

Planned:
- Move the simulated sensor to its own file and make it selectable
- Additional temperature sources (CPU, disk)

## Design

    read() on /dev/thermmon
      -> thermmon_read_temp_mc()       sensor sequence, CRC check, conversion
        -> thermmon_read_byte / thermmon_write_byte
          -> thermmon_comm_ops         reset / write_bit / read_bit

Only the bottom layer talks to hardware. `thermmon_probe()` selects it: the
GPIO implementation on the Pi. The GPIO line comes from the device tree
(`data-gpios`), so the pin is configuration rather than code.

The CRC-8 is implemented in the module on purpose. The kernel's
`<linux/crc8.h>` library needs `CONFIG_CRC8`, which is not enabled in every
kernel configuration, and the algorithm is about ten lines.

## Hardware

DS18B20 with its DATA wire on GPIO4 (physical pin 7), VDD on 3.3 V, GND to
ground, and a 4.7 kOhm pull-up resistor between DATA and 3.3 V.

## Build

Requires the kernel headers for the running kernel.

    make

Build the device tree overlay and install it:

    dtc -@ -I dts -O dtb -o thermmon.dtbo dts/thermmon-overlay.dts
    sudo cp thermmon.dtbo /boot/firmware/overlays/

## Usage

The kernel's own 1-Wire driver must not use the same pin. Remove
`dtoverlay=w1-gpio` from `/boot/firmware/config.txt` and add
`dtoverlay=thermmon` (or, for a quick test without rebooting, unload
`w1_therm` and `w1_gpio` and run `sudo dtoverlay thermmon`).

    sudo insmod thermmon.ko
    cat /dev/thermmon
    sudo dmesg | tail
    sudo rmmod thermmon

A read takes about 0.75 s, the DS18B20 conversion time at 12-bit resolution.

The device node `/dev/thermmon` is created automatically. To make it readable
by non-root users, install the udev rule:

    sudo cp udev/99-thermmon.rules /etc/udev/rules.d/
    sudo udevadm control --reload

## Tested on

Raspberry Pi 5 with Raspberry Pi OS (kernel 6.18.33+rpt-rpi-2712) and a real
DS18B20. The sensor logic was first developed against the simulated sensor on
a Debian 13 VM (Linux 6.18).

## License

GPL-2.0