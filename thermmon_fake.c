// SPDX-License-Identifier: GPL-2.0

#include <linux/bits.h>
#include <linux/errno.h>
#include <linux/string.h>

#include "thermmon.h"

/**
 * enum thermmon_fake_stage - what the simulated sensor expects next
 * @THERMMON_FAKE_ROM_CMD: waiting for a ROM command (after a reset)
 * @THERMMON_FAKE_FUNC_CMD: waiting for a function command
 * @THERMMON_FAKE_SENDING: sending the scratchpad to the reader
 */
enum thermmon_fake_stage {
	THERMMON_FAKE_ROM_CMD,
	THERMMON_FAKE_FUNC_CMD,
	THERMMON_FAKE_SENDING,
};

/**
 * struct thermmon_fake - state of a simulated DS18B20
 * @scratchpad: the 9 bytes the sensor returns, the last one being the CRC
 * @stage: what the sensor expects next
 * @rx_byte: command byte being assembled from written bits (LSB first)
 * @rx_bits: number of bits of @rx_byte received so far
 * @tx_bit: index of the next scratchpad bit to send (0 to 71)
 */
struct thermmon_fake {
	u8 scratchpad[THERMMON_SCRATCHPAD_SIZE];
	enum thermmon_fake_stage stage;
	u8 rx_byte;
	int rx_bits;
	int tx_bit;
};

static struct thermmon_fake thermmon_fake_dev;

static const u8 thermmon_fake_data[THERMMON_SCRATCHPAD_SIZE - 1] = {
	0x91, 0x01, 0x4B, 0x46, 0x7F, 0xFF, 0x0C, 0x10,
};

void *thermmon_fake_init(void)
{
	struct thermmon_fake *fake = &thermmon_fake_dev;

	memcpy(fake->scratchpad, thermmon_fake_data, sizeof(thermmon_fake_data));
	fake->scratchpad[THERMMON_SCRATCHPAD_SIZE - 1] =
		thermmon_crc8(fake->scratchpad, THERMMON_SCRATCHPAD_SIZE - 1);
	fake->stage = THERMMON_FAKE_ROM_CMD;
	fake->rx_byte = 0;
	fake->rx_bits = 0;
	fake->tx_bit = 0;
	return fake;
}

static int thermmon_fake_reset(void *context)
{
	struct thermmon_fake *fake = context;

	fake->stage = THERMMON_FAKE_ROM_CMD;
	fake->rx_byte = 0;
	fake->rx_bits = 0;
	fake->tx_bit = 0;
	return 0;
}

static int thermmon_fake_write_bit(void *context, int bit)
{
	struct thermmon_fake *fake = context;
	u8 cmd;

	fake->rx_byte |= (bit & 1) << fake->rx_bits;
	fake->rx_bits++;
	if (fake->rx_bits < BITS_PER_BYTE)
		return 0;

	cmd = fake->rx_byte;
	fake->rx_byte = 0;
	fake->rx_bits = 0;

	switch (fake->stage) {
	case THERMMON_FAKE_ROM_CMD:
		if (cmd != THERMMON_SKIP_ROM)
			return -EINVAL;
		fake->stage = THERMMON_FAKE_FUNC_CMD;
		return 0;
	case THERMMON_FAKE_FUNC_CMD:
		if (cmd == THERMMON_CONVERT_T)
			return 0;
		if (cmd != THERMMON_READ_SCRATCHPAD)
			return -EINVAL;
		fake->stage = THERMMON_FAKE_SENDING;
		fake->tx_bit = 0;
		return 0;
	case THERMMON_FAKE_SENDING:
		break;
	}
	return -EINVAL;
}

static int thermmon_fake_read_bit(void *context)
{
	struct thermmon_fake *fake = context;
	u8 byte;
	int bit;

	if (fake->stage != THERMMON_FAKE_SENDING)
		return -EIO;
	if (fake->tx_bit >= THERMMON_SCRATCHPAD_SIZE * BITS_PER_BYTE)
		return -EIO;

	byte = fake->scratchpad[fake->tx_bit / BITS_PER_BYTE];
	bit = (byte >> (fake->tx_bit % BITS_PER_BYTE)) & 1;
	fake->tx_bit++;
	return bit;
}

const struct thermmon_comm_ops thermmon_fake_ops = {
	.reset = thermmon_fake_reset,
	.write_bit = thermmon_fake_write_bit,
	.read_bit = thermmon_fake_read_bit,
};
