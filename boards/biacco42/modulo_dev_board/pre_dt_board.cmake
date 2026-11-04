# Derived from Zephyr boards/nordic/nrf5340dk (Copyright (c) Nordic Semiconductor ASA,
# SPDX-License-Identifier: Apache-2.0).

# Suppress "unique_unit_address_if_enabled" to handle some SoC peripherals
# that share an address (e.g. power/clock, flash controller/ACL).
list(APPEND EXTRA_DTC_FLAGS "-Wno-unique_unit_address_if_enabled")
