# SPDX-License-Identifier: Apache-2.0
#
# canBLEberry: BLEberrys BLE-NUS-REPL + CANboss' CANopen-Schicht in
# einer Zephyr-App, dazu Firmware-Store im Flash und SDO-Streaming.
#
#   west build -b stm32wba65i_dk1 canbleberry
#   west build -b nucleo_wba65ri canbleberry

cmake_minimum_required(VERSION 3.20.0)

# App liegt unter <west-topdir>/canbleberry. ZEPHYR_BASE aus der IDE ist
# oft relativ (ohne fuehrendes /) — CMake macht daraus
# <cwd>/<workspace>/<workspace>/zephyr, findet zephyr_default nicht und
# nimmt den Host-gcc. Deshalb vor find_package absolut setzen.
get_filename_component(_WS_TOP "${CMAKE_CURRENT_SOURCE_DIR}/.." ABSOLUTE)
if(EXISTS "${_WS_TOP}/zephyr/share/zephyr-package/cmake/ZephyrConfig.cmake")
  set(ENV{ZEPHYR_BASE} "${_WS_TOP}/zephyr")
  set(ZEPHYR_BASE "${_WS_TOP}/zephyr" CACHE PATH "Zephyr base" FORCE)
endif()
if(NOT DEFINED ENV{ZEPHYR_SDK_INSTALL_DIR})
  foreach(_sdk
      "${_WS_TOP}/.zephyr_ide/toolchains/zephyr-sdk-1.0.1"
      "${_WS_TOP}/../.zephyr_ide/toolchains/zephyr-sdk-1.0.1"
      "$ENV{HOME}/.zephyr_ide/toolchains/zephyr-sdk-1.0.1")
    get_filename_component(_sdk "${_sdk}" ABSOLUTE)
    if(EXISTS "${_sdk}/sdk_version")
      set(ENV{ZEPHYR_SDK_INSTALL_DIR} "${_sdk}")
      break()
    endif()
  endforeach()
endif()

find_package(Zephyr REQUIRED HINTS ${ZEPHYR_BASE})

# Stock WBA6-DK/Nucleo-WBA65 board.cmake kennt nur CubeProgrammer + OpenOCD.
# pyOCD hier nachziehen und runners.yaml neu schreiben (vor project(), damit
# PROJECT_BINARY_DIR noch das Zephyr-Builddir ist).
get_property(_runners GLOBAL PROPERTY ZEPHYR_RUNNERS)
if("${BOARD}" MATCHES "wba65" AND NOT "pyocd" IN_LIST _runners)
  board_runner_args(pyocd "--target=stm32wba65rivx")
  include(${ZEPHYR_BASE}/boards/common/pyocd.board.cmake)
  set_property(TARGET runners_yaml_props_target PROPERTY yaml_contents "")
  get_property(_runners GLOBAL PROPERTY ZEPHYR_RUNNERS)
  create_runners_yaml(${_runners})
endif()

project(canbleberry LANGUAGES C)

# --- west-Projekte auffinden (siehe west.yml) ---------------------------------

if(NOT DEFINED WEST_TOPDIR OR NOT EXISTS "${WEST_TOPDIR}/modules/lib/berry/src/berry.h")
  set(WEST_TOPDIR "${_WS_TOP}")
endif()
get_filename_component(WEST_TOPDIR "${WEST_TOPDIR}" ABSOLUTE)

set(BERRY_DIR "${WEST_TOPDIR}/modules/lib/berry" CACHE PATH
    "Pfad zum Berry-Quellbaum" FORCE)
# Combined workspace: CANboss/; canBLEberry-solo west.yml: canboss/
if(EXISTS "${WEST_TOPDIR}/CANboss/lib")
  set(_CANBOSS_DIR "${WEST_TOPDIR}/CANboss")
else()
  set(_CANBOSS_DIR "${WEST_TOPDIR}/canboss")
endif()
set(CANBOSS_DIR "${_CANBOSS_DIR}" CACHE PATH
    "Pfad zum CANboss-Monorepo" FORCE)
set(CANOPEN_DIR ${CANBOSS_DIR}/modules/CANopenNode)

if(NOT EXISTS ${BERRY_DIR}/src/berry.h)
  message(FATAL_ERROR
    "Berry nicht gefunden (${BERRY_DIR}). Erst 'west update' laufen "
    "lassen oder BERRY_DIR setzen.")
endif()
if(NOT EXISTS ${CANOPEN_DIR}/CANopen.h)
  message(FATAL_ERROR
    "CANopenNode nicht gefunden (${CANOPEN_DIR}). Erst 'west update' "
    "laufen lassen (holt CANboss inkl. Submodul) oder CANBOSS_DIR setzen.")
endif()

set(CBLIB ${CANBOSS_DIR}/lib)
set(BERRY_CONF_DIR ${CMAKE_CURRENT_SOURCE_DIR}/berry_conf)
set(BERRY_GENERATE_DIR ${BERRY_DIR}/generate)

file(GLOB BERRY_SOURCES ${BERRY_DIR}/src/*.c)
file(GLOB BERRY_HEADERS ${BERRY_DIR}/src/*.h)

# --- Berry-Codegenerierung (coc), Muster aus BLEberry --------------------------

add_custom_command(
  OUTPUT ${BERRY_GENERATE_DIR}/be_const_strtab.h
  COMMAND ${CMAKE_COMMAND} -E make_directory ${BERRY_GENERATE_DIR}
  COMMAND ${PYTHON_EXECUTABLE} ${BERRY_DIR}/tools/coc/coc
          -o ${BERRY_GENERATE_DIR}
          ${BERRY_DIR}/src
          ${CMAKE_CURRENT_SOURCE_DIR}/src
          -c ${BERRY_CONF_DIR}/berry_conf.h
  DEPENDS ${BERRY_SOURCES} ${BERRY_HEADERS} ${BERRY_CONF_DIR}/berry_conf.h
  COMMENT "Berry: generating precompiled objects (coc)"
)
add_custom_target(berry_coc DEPENDS ${BERRY_GENERATE_DIR}/be_const_strtab.h)

# --- Firmware-Git-Hash (bei jedem Build aktualisiert) --------------------------

set(CANBLEBERRY_GIT_H ${CMAKE_BINARY_DIR}/canbleberry_git.h)
add_custom_target(canbleberry_git_hash
  COMMAND ${CMAKE_COMMAND}
          -DSOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}
          -DOUT=${CANBLEBERRY_GIT_H}
          -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/git_hash.cmake
  BYPRODUCTS ${CANBLEBERRY_GIT_H}
  COMMENT "Updating canbleberry_git.h"
)

# --- Applikation ---------------------------------------------------------------

target_sources(app PRIVATE
  ${BERRY_SOURCES}
  # BLE-Terminal + Berry-REPL (Basis: BLEberry)
  src/main.c
  src/nus_io.c
  src/berry_repl.c
  src/berry_io.c
  src/bb_runtime.c
  src/berry_port.c
  src/be_modtab.c
  # CANopen-Anbindung + Firmware-Funktionen
  src/can_node.c
  src/fwstore.c
  src/fwxfer.c
  src/fwsend.c
  src/fw_berry.c
  # JSON-Interface ueber BLE (eigene UUIDs, getrennt von der NUS-REPL)
  src/jsonapi_ble.c
  src/fwstore_jsonapi.c
  src/repl_jsonapi.c
  ${CBLIB}/jsonapi/jsonapi.c
  ${CBLIB}/jsonapi/jsonapi_json.c
  ${CBLIB}/jsonapi/jsonapi_slcan.c
  # gemeinsame CANopen-Schicht aus CANboss (lib/canopen)
  ${CBLIB}/canopen/can_if.c
  ${CBLIB}/canopen/can_zephyr.c
  ${CBLIB}/canopen/osal_zephyr.c
  ${CBLIB}/canopen/co_node.c
  ${CBLIB}/canopen/port/CO_driver.c
  # Berry-OD-Bindings (od_read/od_write/...)
  ${CBLIB}/berry_od/canboss_berry.c
  # Master-OD (Node 127, eingecheckt generiert aus eds/canboss_master.eds)
  ${CBLIB}/od/canboss_master/canboss_master.c
  # CANopenNode-Stack (Submodul in CANboss, protronic-Fork); Konfiguration
  # via CO_DRIVER_CUSTOM -> src/CO_driver_custom.h (SDO-Block-Transfer an)
  ${CANOPEN_DIR}/CANopen.c
  ${CANOPEN_DIR}/301/CO_ODinterface.c
  ${CANOPEN_DIR}/301/CO_NMT_Heartbeat.c
  ${CANOPEN_DIR}/301/CO_HBconsumer.c
  ${CANOPEN_DIR}/301/CO_Emergency.c
  ${CANOPEN_DIR}/301/CO_SDOserver.c
  ${CANOPEN_DIR}/301/CO_SDOclient.c
  ${CANOPEN_DIR}/301/CO_PDO.c
  ${CANOPEN_DIR}/301/CO_SYNC.c
  ${CANOPEN_DIR}/301/CO_TIME.c
  ${CANOPEN_DIR}/301/CO_fifo.c
  ${CANOPEN_DIR}/301/crc16-ccitt.c
  ${CANOPEN_DIR}/309/CO_gateway_ascii.c
)

target_include_directories(app PRIVATE
  src
  ${BERRY_DIR}/src
  ${BERRY_CONF_DIR}
  ${CMAKE_BINARY_DIR}
  ${CBLIB}/canopen
  ${CBLIB}/canopen/port
  ${CBLIB}/berry_od
  ${CBLIB}/jsonapi
  ${CBLIB}/od/canboss_master
  ${CANOPEN_DIR}
)

# CO_driver_target.h zieht dann src/CO_driver_custom.h (Block-Transfer)
target_compile_definitions(app PRIVATE CO_DRIVER_CUSTOM)

add_dependencies(app berry_coc canbleberry_git_hash)
