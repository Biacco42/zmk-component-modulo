/*
 * Battery level arithmetic of the modulo battery monitor, kept free of
 * Zephyr APIs so that it can be tested on the host.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef MODULO_BATTERY_LEVEL_H_
#define MODULO_BATTERY_LEVEL_H_

#include <stdbool.h>
#include <stdint.h>

/* Below this, no battery is fitted and the board runs from USB. */
#define MODULO_BATTERY_ABSENT_MV 500

static inline bool modulo_battery_absent(int32_t mv)
{
	return mv < MODULO_BATTERY_ABSENT_MV;
}

/* 0-100 %, linear between the cutoff and the full voltage. */
static inline uint8_t modulo_battery_level(int32_t mv, int32_t cutoff_mv, int32_t full_mv)
{
	if (modulo_battery_absent(mv) || mv >= full_mv) {
		return 100;
	}
	if (mv <= cutoff_mv) {
		return 0;
	}
	return (uint8_t)(((mv - cutoff_mv) * 100) / (full_mv - cutoff_mv));
}

/* A battery is fitted, reads below its cutoff, and USB does not power the board. */
static inline bool modulo_battery_should_cut_off(int32_t mv, int32_t cutoff_mv, bool usb_powered)
{
	return !usb_powered && !modulo_battery_absent(mv) && mv < cutoff_mv;
}

/* VBAT from the voltage at the ADC input. */
static inline int32_t modulo_battery_divider_mv(int32_t adc_mv, uint32_t output_ohms,
						 uint32_t full_ohms)
{
	if (adc_mv < 0) {
		adc_mv = 0;
	}
	return (int32_t)(((int64_t)adc_mv * full_ohms) / output_ohms);
}

#endif /* MODULO_BATTERY_LEVEL_H_ */
