/*
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef MODULO_INDICATOR_H_
#define MODULO_INDICATOR_H_

/*
 * Turns the status LED off and stops it. The LED keeps its last color in
 * System OFF, so this must run before powering off. Call it from the system
 * workqueue, where the LED is updated.
 */
void modulo_indicator_off(void);

#endif /* MODULO_INDICATOR_H_ */
