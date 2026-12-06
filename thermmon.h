/* SPDX-License-Identifier: GPL-2.0 */

#ifndef _THERMMON_H
#define _THERMMON_H

#include <linux/types.h>

#define THERMMON_SKIP_ROM 0xCC
#define THERMMON_CONVERT_T 0x44
#define THERMMON_READ_SCRATCHPAD 0xBE
#define THERMMON_SCRATCHPAD_SIZE 9

/**
 * struct thermmon_comm_ops - bit-level access to the 1-Wire bus
 * @reset: Send a reset pulse and wait for the presence pulse. Returns 0 if
 *   a device answered, or a negative errno (for example -ENODEV) if not.
 * @write_bit: Write a single bit (0 or 1) to the bus. Returns 0 on success,
 *   or a negative errno.
 * @read_bit: Read a single bit from the bus. Returns the bit (0 or 1), or a
 *   negative errno on failure.
 *
 * Every callback receives the opaque @context pointer that belongs to the
 * implementation, for example the GPIO handle of the real bus, or the state of
 * a simulated sensor. Callers pass it back unchanged and never look inside it.
 *
 * All timing is handled inside the implementation, so callers only deal in
 * bits.
 */
struct thermmon_comm_ops {
	int (*reset)(void *context);
	int (*write_bit)(void *context, int bit);
	int (*read_bit)(void *context);
};

u8 thermmon_crc8(const u8 *crc_data, size_t data_length);

extern const struct thermmon_comm_ops thermmon_fake_ops;
void *thermmon_fake_init(void);

#endif /* _THERMMON_H */
