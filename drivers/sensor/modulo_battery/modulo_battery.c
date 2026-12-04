/*
 * Battery monitor and cutoff of the modulo dev board.
 *
 * The board has no over-discharge protection in hardware, so this driver
 * powers the board off (System OFF) when the battery reads below its cutoff
 * voltage, unless USB is connected. It also reports the voltage and a level
 * as a sensor, for ZMK's battery reporting.
 *
 * The voltages come from the shield (full-millivolt, cutoff-millivolt),
 * since only the keyboard knows how many cells its battery holder takes. A
 * keyboard without a battery sets neither: VBAT then reads about 0 V. If a
 * battery is fitted anyway, the missing voltages are a configuration error,
 * and the board does not run from the battery (it reports 0 % and cuts off
 * unless USB is connected).
 *
 * Measurements never block the caller: the divider is switched on by a
 * delayed work item, which reads the ADC after the settling time and
 * switches the divider off again. sample_fetch() takes the last reading.
 * The first measurement is made during initialization, so that an empty
 * battery is cut off before the application starts (also after waking up
 * from a cutoff).
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#define DT_DRV_COMPAT biacco42_modulo_battery

#include <zephyr/device.h>
#include <zephyr/drivers/adc.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/drivers/sensor.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/atomic.h>
#include <zephyr/sys/poweroff.h>

#include <nrfx.h>
#include <hal/nrf_usbreg.h>

#include "modulo_battery_level.h"
#include "modulo_indicator.h"

LOG_MODULE_REGISTER(modulo_battery, CONFIG_SENSOR_LOG_LEVEL);

#if IS_ENABLED(CONFIG_ZMK_PM_SOFT_OFF)
/* From ZMK's <zmk/pm.h>, which is not on the include path of modules. */
int zmk_pm_soft_off(void);
#endif

/* Readings taken back to back at boot; the divider is already settled then. */
#define BOOT_SAMPLE_INTERVAL_MS 10

struct modulo_battery_config {
	struct adc_dt_spec adc;
	struct gpio_dt_spec power;
	uint32_t output_ohms;
	uint32_t full_ohms;
	uint32_t power_on_delay_ms;
	/* INT32_MAX when the shield does not set them: any battery reads as empty. */
	int32_t full_mv;
	int32_t cutoff_mv;
	bool configured;
};

struct modulo_battery_data {
	const struct device *dev;
	struct k_work_delayable work;
	atomic_t last_mv;
	int32_t fetched_mv;
	bool settling;
	bool calibrated;
	uint8_t low_count;
};

/* One reading of VBAT; the divider must be on and settled. */
static int read_mv(const struct device *dev, int32_t *mv)
{
	const struct modulo_battery_config *cfg = dev->config;
	struct modulo_battery_data *data = dev->data;
	int16_t sample = 0;
	struct adc_sequence sequence = {
		.buffer = &sample,
		.buffer_size = sizeof(sample),
		.calibrate = !data->calibrated,
	};
	int rc;

	rc = adc_sequence_init_dt(&cfg->adc, &sequence);
	if (rc < 0) {
		return rc;
	}
	rc = adc_read_dt(&cfg->adc, &sequence);
	if (rc < 0) {
		return rc;
	}
	data->calibrated = true;

	int32_t adc_mv = sample;

	rc = adc_raw_to_millivolts_dt(&cfg->adc, &adc_mv);
	if (rc < 0) {
		return rc;
	}
	*mv = modulo_battery_divider_mv(adc_mv, cfg->output_ohms, cfg->full_ohms);
	return 0;
}

#if IS_ENABLED(CONFIG_MODULO_BATTERY_CUTOFF)

static bool usb_powered(void)
{
	return nrf_usbreg_status_get(NRF_USBREGULATOR) & NRF_USBREG_STATUS_VBUSDETECT_MASK;
}

static void cut_off(const struct device *dev, int32_t mv, bool at_boot)
{
	const struct modulo_battery_config *cfg = dev->config;

	gpio_pin_set_dt(&cfg->power, 0);
	if (cfg->configured) {
		LOG_WRN("Battery at %d mV, below the cutoff of %d mV: powering off", mv,
			cfg->cutoff_mv);
	} else {
		LOG_ERR("A battery is fitted (%d mV), but the shield sets no cutoff-millivolt: "
			"powering off", mv);
	}

#if IS_ENABLED(CONFIG_MODULO_INDICATOR)
	/* At boot, the bootloader has left the LED off. */
	if (!at_boot) {
		modulo_indicator_off();
	}
#endif

	/*
	 * At run time, ZMK's soft off suspends the devices and arms its wakeup
	 * sources first. At boot nothing has started yet, and nothing but a
	 * reset, USB or new cells should wake the board again.
	 */
#if IS_ENABLED(CONFIG_ZMK_PM_SOFT_OFF)
	if (!at_boot) {
		(void)zmk_pm_soft_off();
	}
#endif
	sys_poweroff();
}

/*
 * Counts the readings below the cutoff and powers off once there are enough
 * of them in a row. Returns whether this reading was below the cutoff.
 */
static bool check_cutoff(const struct device *dev, int32_t mv, bool at_boot)
{
	const struct modulo_battery_config *cfg = dev->config;
	struct modulo_battery_data *data = dev->data;

	if (!modulo_battery_should_cut_off(mv, cfg->cutoff_mv, usb_powered())) {
		data->low_count = 0;
		return false;
	}

	data->low_count++;
	LOG_DBG("Battery low (%d mV), %u of %u", mv, data->low_count,
		CONFIG_MODULO_BATTERY_CUTOFF_CONFIRMATIONS);
	if (data->low_count >= CONFIG_MODULO_BATTERY_CUTOFF_CONFIRMATIONS) {
		cut_off(dev, mv, at_boot);
	}
	return true;
}

#define BOOT_READINGS CONFIG_MODULO_BATTERY_CUTOFF_CONFIRMATIONS
#define LOW_RECHECK   K_SECONDS(CONFIG_MODULO_BATTERY_CUTOFF_RECHECK_SEC)

#else /* !CONFIG_MODULO_BATTERY_CUTOFF */

static bool check_cutoff(const struct device *dev, int32_t mv, bool at_boot)
{
	ARG_UNUSED(dev);
	ARG_UNUSED(mv);
	ARG_UNUSED(at_boot);
	return false;
}

#define BOOT_READINGS 1
#define LOW_RECHECK   K_SECONDS(CONFIG_MODULO_BATTERY_INTERVAL_SEC)

#endif /* CONFIG_MODULO_BATTERY_CUTOFF */

static void work_handler(struct k_work *work)
{
	struct k_work_delayable *dwork = k_work_delayable_from_work(work);
	struct modulo_battery_data *data = CONTAINER_OF(dwork, struct modulo_battery_data, work);
	const struct device *dev = data->dev;
	const struct modulo_battery_config *cfg = dev->config;

	if (!data->settling) {
		/* Switch the divider on and come back once it has settled. */
		gpio_pin_set_dt(&cfg->power, 1);
		data->settling = true;
		k_work_schedule(&data->work, K_MSEC(cfg->power_on_delay_ms));
		return;
	}

	int32_t mv;
	int rc = read_mv(dev, &mv);

	gpio_pin_set_dt(&cfg->power, 0);
	data->settling = false;

	k_timeout_t next = K_SECONDS(CONFIG_MODULO_BATTERY_INTERVAL_SEC);

	if (rc < 0) {
		LOG_ERR("Failed to read the battery: %d", rc);
	} else {
		atomic_set(&data->last_mv, mv);
		LOG_DBG("Battery %d mV", mv);

		/* While the battery reads low, confirm it sooner. */
		if (check_cutoff(dev, mv, false)) {
			next = LOW_RECHECK;
		}
	}

	k_work_schedule(&data->work, next);
}

static int modulo_battery_sample_fetch(const struct device *dev, enum sensor_channel chan)
{
	struct modulo_battery_data *data = dev->data;

	switch (chan) {
	case SENSOR_CHAN_ALL:
	case SENSOR_CHAN_VOLTAGE:
	case SENSOR_CHAN_GAUGE_VOLTAGE:
	case SENSOR_CHAN_GAUGE_STATE_OF_CHARGE:
		data->fetched_mv = (int32_t)atomic_get(&data->last_mv);
		return 0;
	default:
		return -ENOTSUP;
	}
}

static int modulo_battery_channel_get(const struct device *dev, enum sensor_channel chan,
				      struct sensor_value *val)
{
	const struct modulo_battery_config *cfg = dev->config;
	struct modulo_battery_data *data = dev->data;
	int32_t const mv = data->fetched_mv;

	switch (chan) {
	case SENSOR_CHAN_VOLTAGE:
	case SENSOR_CHAN_GAUGE_VOLTAGE:
		val->val1 = mv / 1000;
		val->val2 = (mv % 1000) * 1000;
		return 0;
	case SENSOR_CHAN_GAUGE_STATE_OF_CHARGE:
		val->val1 = modulo_battery_level(mv, cfg->cutoff_mv, cfg->full_mv);
		val->val2 = 0;
		return 0;
	default:
		return -ENOTSUP;
	}
}

static DEVICE_API(sensor, modulo_battery_api) = {
	.sample_fetch = modulo_battery_sample_fetch,
	.channel_get = modulo_battery_channel_get,
};

static int modulo_battery_init(const struct device *dev)
{
	const struct modulo_battery_config *cfg = dev->config;
	struct modulo_battery_data *data = dev->data;
	int rc;

	data->dev = dev;
	k_work_init_delayable(&data->work, work_handler);

	if (!adc_is_ready_dt(&cfg->adc) || !gpio_is_ready_dt(&cfg->power)) {
		LOG_ERR("ADC or GPIO not ready");
		return -ENODEV;
	}

	rc = gpio_pin_configure_dt(&cfg->power, GPIO_OUTPUT_INACTIVE);
	if (rc < 0) {
		return rc;
	}
	rc = adc_channel_setup_dt(&cfg->adc);
	if (rc < 0) {
		return rc;
	}

	/*
	 * First measurement right away: the level is known from the start, and
	 * an empty battery is cut off before the application starts. The
	 * readings are confirmed as at run time, but back to back.
	 */
	int32_t mv = 0;

	gpio_pin_set_dt(&cfg->power, 1);
	k_msleep(cfg->power_on_delay_ms);
	for (int i = 0; i < BOOT_READINGS; i++) {
		if (i > 0) {
			k_msleep(BOOT_SAMPLE_INTERVAL_MS);
		}
		rc = read_mv(dev, &mv);
		if (rc < 0) {
			break;
		}
		(void)check_cutoff(dev, mv, true);
	}
	gpio_pin_set_dt(&cfg->power, 0);

	if (rc < 0) {
		LOG_ERR("Failed to read the battery: %d", rc);
	} else {
		atomic_set(&data->last_mv, mv);
		LOG_INF("Battery %d mV", mv);
		if (!cfg->configured && !modulo_battery_absent(mv)) {
			LOG_ERR("A battery is fitted, but the shield sets no full-millivolt and "
				"cutoff-millivolt");
		}
	}
	data->low_count = 0;

	k_work_schedule(&data->work, K_SECONDS(CONFIG_MODULO_BATTERY_INTERVAL_SEC));
	return 0;
}

#define HAS_VOLTAGES(inst)                                                                         \
	(DT_INST_NODE_HAS_PROP(inst, full_millivolt) && DT_INST_NODE_HAS_PROP(inst, cutoff_millivolt))

#define MODULO_BATTERY_DEFINE(inst)                                                                \
	BUILD_ASSERT(DT_INST_NODE_HAS_PROP(inst, full_millivolt) ==                                \
			     DT_INST_NODE_HAS_PROP(inst, cutoff_millivolt),                        \
		     "Set both full-millivolt and cutoff-millivolt, or neither");                  \
	BUILD_ASSERT(DT_INST_PROP_OR(inst, full_millivolt, 1) >                                    \
			     DT_INST_PROP_OR(inst, cutoff_millivolt, 0),                           \
		     "full-millivolt must be above cutoff-millivolt");                              \
	BUILD_ASSERT(DT_INST_PROP_OR(inst, cutoff_millivolt, MODULO_BATTERY_ABSENT_MV) >=          \
			     MODULO_BATTERY_ABSENT_MV,                                             \
		     "cutoff-millivolt must be at least 500 mV (lower reads as no battery)");     \
                                                                                                   \
	static struct modulo_battery_data modulo_battery_data_##inst;                              \
                                                                                                   \
	static const struct modulo_battery_config modulo_battery_config_##inst = {                 \
		.adc = ADC_DT_SPEC_INST_GET(inst),                                                 \
		.power = GPIO_DT_SPEC_INST_GET(inst, power_gpios),                                 \
		.output_ohms = DT_INST_PROP(inst, output_ohms),                                    \
		.full_ohms = DT_INST_PROP(inst, full_ohms),                                        \
		.power_on_delay_ms = DT_INST_PROP(inst, power_on_delay_ms),                        \
		.full_mv = DT_INST_PROP_OR(inst, full_millivolt, INT32_MAX),                       \
		.cutoff_mv = DT_INST_PROP_OR(inst, cutoff_millivolt, INT32_MAX),                   \
		.configured = HAS_VOLTAGES(inst),                                                  \
	};                                                                                         \
                                                                                                   \
	SENSOR_DEVICE_DT_INST_DEFINE(inst, modulo_battery_init, NULL, &modulo_battery_data_##inst, \
				     &modulo_battery_config_##inst, POST_KERNEL,                    \
				     CONFIG_SENSOR_INIT_PRIORITY, &modulo_battery_api);

DT_INST_FOREACH_STATUS_OKAY(MODULO_BATTERY_DEFINE)
