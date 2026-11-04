/*
 * Host test of the battery level arithmetic (drivers/sensor/modulo_battery).
 * Run from the repository root:
 *   cc -Wall -Wextra -I drivers/sensor/modulo_battery tests/battery_level/main.c -o /tmp/battery_level && /tmp/battery_level
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <stdint.h>
#include <stdio.h>

#include "modulo_battery_level.h"

static int failures;

#define EXPECT(cond)                                                                               \
	do {                                                                                       \
		if (!(cond)) {                                                                     \
			printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);                     \
			failures++;                                                                \
		}                                                                                  \
	} while (0)

int main(void)
{
	/* Two cells: 2000 mV cutoff, 3000 mV full. */
	EXPECT(modulo_battery_level(3200, 2000, 3000) == 100);
	EXPECT(modulo_battery_level(3000, 2000, 3000) == 100);
	EXPECT(modulo_battery_level(2500, 2000, 3000) == 50);
	EXPECT(modulo_battery_level(2010, 2000, 3000) == 1);
	EXPECT(modulo_battery_level(2000, 2000, 3000) == 0);
	EXPECT(modulo_battery_level(1200, 2000, 3000) == 0);
	EXPECT(modulo_battery_level(0, 2000, 3000) == 100);   /* no battery: USB */
	EXPECT(modulo_battery_level(499, 2000, 3000) == 100);
	EXPECT(modulo_battery_level(500, 2000, 3000) == 0);

	/* Cutoff: only with a battery, below the cutoff, and without USB. */
	EXPECT(modulo_battery_should_cut_off(1999, 2000, false));
	EXPECT(!modulo_battery_should_cut_off(2000, 2000, false));
	EXPECT(!modulo_battery_should_cut_off(1999, 2000, true));
	EXPECT(!modulo_battery_should_cut_off(0, 2000, false));
	EXPECT(!modulo_battery_should_cut_off(499, 2000, false));
	EXPECT(modulo_battery_should_cut_off(500, 2000, false));

	/* Voltages not set by the shield: any battery is empty, no battery is fine. */
	EXPECT(modulo_battery_level(3000, INT32_MAX, INT32_MAX) == 0);
	EXPECT(modulo_battery_level(0, INT32_MAX, INT32_MAX) == 100);
	EXPECT(modulo_battery_should_cut_off(1300, INT32_MAX, false));
	EXPECT(!modulo_battery_should_cut_off(1300, INT32_MAX, true));
	EXPECT(!modulo_battery_should_cut_off(0, INT32_MAX, false));

	/* Divider: 2.2 MOhm / 4.4 MOhm doubles the ADC voltage; negative readings clamp to 0. */
	EXPECT(modulo_battery_divider_mv(1300, 2200000, 4400000) == 2600);
	EXPECT(modulo_battery_divider_mv(-3, 2200000, 4400000) == 0);

	printf("%s (%d failures)\n", failures ? "FAILED" : "OK", failures);
	return failures != 0;
}
