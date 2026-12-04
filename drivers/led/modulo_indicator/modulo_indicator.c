/*
 * Status indicator of the modulo dev board (the on-board WS2812B).
 *
 *   Startup                    white, for a few seconds
 *   Waiting for Bluetooth      light blue, blinking until connected
 *   Bluetooth connected        light blue, for a few seconds
 *   Battery low (without USB)  orange, once every 30 seconds
 *
 * The LED is off otherwise. Every pattern fades in and out, and a pattern
 * that has started is always finished before the next one.
 *
 * Everything here runs on the system workqueue, except for the event
 * listener, which only passes the event on to it.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#define DT_DRV_COMPAT biacco42_modulo_indicator

#include <zephyr/device.h>
#include <zephyr/drivers/led_strip.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/pm/device.h>

#include <zmk/event_manager.h>
#include <zmk/events/battery_state_changed.h>
#include <zmk/events/ble_active_profile_changed.h>
#include <zmk/events/endpoint_changed.h>
#include <zmk/events/position_state_changed.h>
#include <zmk/events/split_peripheral_status_changed.h>
#include <zmk/events/usb_conn_state_changed.h>

#include "modulo_indicator.h"

/* The half of a split keyboard that connects to the other half, not to a host. */
#define IS_PERIPHERAL (IS_ENABLED(CONFIG_ZMK_SPLIT) && !IS_ENABLED(CONFIG_ZMK_SPLIT_ROLE_CENTRAL))

#if IS_PERIPHERAL
#if IS_ENABLED(CONFIG_ZMK_SPLIT_BLE)
#include <zmk/split/bluetooth/peripheral.h>
#endif
#elif IS_ENABLED(CONFIG_ZMK_BLE)
#include <zmk/ble.h>
#include <zmk/endpoints.h>
#endif

#if IS_ENABLED(CONFIG_USB_DEVICE_STACK)
#include <zmk/usb.h>
#endif

LOG_MODULE_REGISTER(modulo_indicator, CONFIG_LED_STRIP_LOG_LEVEL);

BUILD_ASSERT(DT_NUM_INST_STATUS_OKAY(DT_DRV_COMPAT) == 1, "There is one on-board LED");

#define LED_NODE DT_INST_PHANDLE(0, led_strip)

#if DT_HAS_CHOSEN(zmk_underglow)
BUILD_ASSERT(!DT_SAME_NODE(DT_CHOSEN(zmk_underglow), LED_NODE),
	     "The on-board LED is the status indicator and cannot be the zmk,underglow");
#endif

#define FRAME_MS                20
#define BATTERY_LOW_INTERVAL_MS (30 * MSEC_PER_SEC)

/*
 * One fade from off to full, a frame per entry. The perceived brightness
 * (CIE lightness) follows half a cosine wave, so that the fade looks smooth.
 */
static const uint8_t fade[] = {
	0,  0,  0,  0,   1,   1,   2,   2,   3,   4,   5,   7,   9,   11,
	14, 18, 23, 29,  35,  43,  51,  61,  72,  83,  96,  109, 123, 137,
	152, 167, 181, 194, 207, 219, 230, 238, 246, 251, 254, 255,
};

#define FADE_STEPS ARRAY_SIZE(fade)

struct pattern {
	struct led_rgb color;
	uint16_t hold_ms; /* at full brightness */
	uint16_t gap_ms;  /* off, before the next pattern */
};

static const struct pattern startup = {
	.color = {.r = 0xff, .g = 0xff, .b = 0xff}, .hold_ms = 1500, .gap_ms = 400};
static const struct pattern ble_waiting = {
	.color = {.r = 0x00, .g = 0xb0, .b = 0xff}, .hold_ms = 0, .gap_ms = 400};
static const struct pattern ble_connected = {
	.color = {.r = 0x00, .g = 0xb0, .b = 0xff}, .hold_ms = 1500, .gap_ms = 400};
static const struct pattern battery_low = {
	.color = {.r = 0xff, .g = 0x80, .b = 0x00}, .hold_ms = 200, .gap_ms = 400};

static const struct device *const led = DEVICE_DT_GET(LED_NODE);

static void animate(struct k_work *work);
static void handle_event(struct k_work *work);

static K_WORK_DELAYABLE_DEFINE(animation, animate);
static K_WORK_DEFINE(event_work, handle_event);

static bool running;
static const struct pattern *current; /* NULL while the LED rests */
static size_t step;

static bool startup_pending = true;
static bool connected;
static bool connected_pending;
static int64_t battery_low_due;
static atomic_t battery_is_low;

static void write_led(const struct pattern *pattern, uint8_t level)
{
	uint32_t const scale = level * CONFIG_MODULO_INDICATOR_BRIGHTNESS;
	struct led_rgb pixel = {
		.r = pattern->color.r * scale / (255 * 100),
		.g = pattern->color.g * scale / (255 * 100),
		.b = pattern->color.b * scale / (255 * 100),
	};
	int rc = led_strip_update_rgb(led, &pixel, 1);

	if (rc < 0) {
		LOG_ERR("Failed to update the LED: %d", rc);
	}
}

static bool is_connected(void)
{
#if IS_PERIPHERAL && IS_ENABLED(CONFIG_ZMK_SPLIT_BLE)
	return zmk_split_bt_peripheral_is_connected();
#elif !IS_PERIPHERAL && IS_ENABLED(CONFIG_ZMK_BLE)
	return zmk_ble_active_profile_is_connected();
#else
	return false;
#endif
}

static bool is_waiting(void)
{
#if IS_PERIPHERAL && IS_ENABLED(CONFIG_ZMK_SPLIT_BLE)
	return !is_connected();
#elif !IS_PERIPHERAL && IS_ENABLED(CONFIG_ZMK_BLE)
	if (is_connected()) {
		return false;
	}
	/*
	 * ZMK also advertises while it is used over USB. That only counts as
	 * waiting if Bluetooth is the selected output.
	 */
	switch (zmk_endpoint_get_preferred_transport()) {
	case ZMK_TRANSPORT_BLE:
		return true;
	case ZMK_TRANSPORT_USB:
		return !zmk_endpoint_is_connected();
	default:
		return false;
	}
#else
	return false;
#endif
}

static bool should_warn_battery(void)
{
#if IS_ENABLED(CONFIG_USB_DEVICE_STACK)
	if (zmk_usb_is_powered()) {
		return false;
	}
#endif
	return atomic_get(&battery_is_low);
}

static const struct pattern *next_pattern(void)
{
	if (startup_pending) {
		startup_pending = false;
		return &startup;
	}
	if (should_warn_battery() && k_uptime_get() >= battery_low_due) {
		battery_low_due = k_uptime_get() + BATTERY_LOW_INTERVAL_MS;
		return &battery_low;
	}
	if (connected_pending) {
		connected_pending = false;
		return &ble_connected;
	}
	return is_waiting() ? &ble_waiting : NULL;
}

static void animate(struct k_work *work)
{
	uint32_t delay_ms = FRAME_MS;

	if (current == NULL || step == 2 * FADE_STEPS) {
		current = next_pattern();
		step = 0;
	}
	if (current == NULL) {
		if (should_warn_battery()) {
			k_work_schedule(&animation,
					K_MSEC(MAX(battery_low_due - k_uptime_get(), 0)));
		}
		return;
	}

	/* Up the table, then down again; the last step is off. */
	write_led(current, fade[step < FADE_STEPS ? step : 2 * FADE_STEPS - 1 - step]);
	step++;
	if (step == FADE_STEPS) {
		delay_ms += current->hold_ms;
	} else if (step == 2 * FADE_STEPS) {
		delay_ms += current->gap_ms;
	}
	k_work_schedule(&animation, K_MSEC(delay_ms));
}

static void handle_event(struct k_work *work)
{
	bool const was_connected = connected;

	connected = is_connected();
	if (connected != was_connected) {
		connected_pending = connected;
	}

	/* A pattern in progress looks at the new state when it ends. */
	if (running && current == NULL) {
		k_work_reschedule(&animation, K_NO_WAIT);
	}
}

static int event_listener(const zmk_event_t *eh)
{
#if IS_ENABLED(CONFIG_ZMK_BATTERY_REPORTING)
	const struct zmk_battery_state_changed *battery = as_zmk_battery_state_changed(eh);

	if (battery != NULL) {
		atomic_set(&battery_is_low,
			   battery->state_of_charge < CONFIG_MODULO_INDICATOR_BATTERY_LOW);
	}
#endif
	k_work_submit(&event_work);
	return ZMK_EV_EVENT_BUBBLE;
}

ZMK_LISTENER(modulo_indicator, event_listener);
#if IS_ENABLED(CONFIG_ZMK_BATTERY_REPORTING)
ZMK_SUBSCRIPTION(modulo_indicator, zmk_battery_state_changed);
#endif
#if IS_ENABLED(CONFIG_USB_DEVICE_STACK)
ZMK_SUBSCRIPTION(modulo_indicator, zmk_usb_conn_state_changed);
#endif
#if IS_PERIPHERAL
ZMK_SUBSCRIPTION(modulo_indicator, zmk_split_peripheral_status_changed);
#elif IS_ENABLED(CONFIG_ZMK_BLE)
ZMK_SUBSCRIPTION(modulo_indicator, zmk_ble_active_profile_changed);
ZMK_SUBSCRIPTION(modulo_indicator, zmk_endpoint_changed);
/* Selecting another output by key raises no event while USB stays in use. */
ZMK_SUBSCRIPTION(modulo_indicator, zmk_position_state_changed);
#endif

void modulo_indicator_off(void)
{
	running = false;
	current = NULL;
	(void)k_work_cancel_delayable(&animation);
	write_led(&startup, 0);
}

static void start(void)
{
	running = true;
	k_work_schedule(&animation, K_NO_WAIT);
}

#if IS_ENABLED(CONFIG_PM_DEVICE)
static int modulo_indicator_pm_action(const struct device *dev, enum pm_device_action action)
{
	const struct device *const bus = DEVICE_DT_GET(DT_BUS(LED_NODE));

	switch (action) {
	case PM_DEVICE_ACTION_SUSPEND: {
		/* ZMK's soft off has already suspended the LED's bus at this point. */
		bool const bus_was_suspended =
			pm_device_action_run(bus, PM_DEVICE_ACTION_RESUME) == 0;

		modulo_indicator_off();
		if (bus_was_suspended) {
			(void)pm_device_action_run(bus, PM_DEVICE_ACTION_SUSPEND);
		}
		return 0;
	}
	case PM_DEVICE_ACTION_RESUME:
		start();
		return 0;
	default:
		return -ENOTSUP;
	}
}
#endif /* CONFIG_PM_DEVICE */

static int modulo_indicator_init(const struct device *dev)
{
	if (!device_is_ready(led)) {
		LOG_ERR("The LED is not ready");
		return -ENODEV;
	}
	start();
	return 0;
}

PM_DEVICE_DT_INST_DEFINE(0, modulo_indicator_pm_action);

DEVICE_DT_INST_DEFINE(0, modulo_indicator_init, PM_DEVICE_DT_INST_GET(0), NULL, NULL, POST_KERNEL,
		      CONFIG_MODULO_INDICATOR_INIT_PRIORITY, NULL);
