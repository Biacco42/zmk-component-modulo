# SPDX-License-Identifier: Apache-2.0

zephyr_library()
zephyr_library_sources(modulo_indicator.c)
# ZMK's own headers (events, BLE and endpoint state)
zephyr_library_include_directories(${APPLICATION_SOURCE_DIR}/include)
