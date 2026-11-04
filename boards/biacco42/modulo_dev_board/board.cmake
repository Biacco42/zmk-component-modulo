# Derived from Zephyr boards/nordic/nrf5340dk (Copyright (c) Nordic Semiconductor ASA,
# SPDX-License-Identifier: Apache-2.0).

# The UF2 runner (the default) copies zephyr.uf2 to the bootloader's drive that
# reports this Board-ID in INFO_UF2.TXT. The SWD runners are for the J2 pads on
# the back of the board, which are hidden once it is soldered to a keyboard.
if(CONFIG_BOARD_MODULO_DEV_BOARD_NRF5340_CPUAPP OR CONFIG_BOARD_MODULO_DEV_BOARD_NRF5340_CPUAPP_ZMK)
  board_runner_args(uf2 "--board-id=nRF5340-modulo-dev-board-0.3")
  board_runner_args(jlink "--device=nrf5340_xxaa_app" "--speed=4000")
elseif(CONFIG_BOARD_MODULO_DEV_BOARD_NRF5340_CPUNET)
  board_runner_args(uf2 "--board-id=nRF5340-modulo-dev-board-0.3")
  board_runner_args(jlink "--device=nrf5340_xxaa_net" "--speed=4000")
endif()

include(${ZEPHYR_BASE}/boards/common/uf2.board.cmake)
include(${ZEPHYR_BASE}/boards/common/nrfutil.board.cmake)
include(${ZEPHYR_BASE}/boards/common/jlink.board.cmake)
