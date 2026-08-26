/* SPDX-License-Identifier: Apache-2.0
 *
 * canBLEberry-Overrides fuer die CANopenNode-Konfiguration
 * (eingebunden von canboss/lib/canopen/port/CO_driver_target.h,
 * aktiviert per Compile-Definition CO_DRIVER_CUSTOM).
 *
 * SDO-Client mit Block-Transfer: Firmware-Images (bis 256 KiB je Slot)
 * gehen als ein SDO-Block-Download an 0x1F50:1 des Zielknotens -
 * segmentiert waere um etwa eine Groessenordnung langsamer. Block
 * verlangt laut 301/CO_config.h zusaetzlich SEGMENTED, FIFO_ALT_READ,
 * FIFO_CRC16_CCITT und CRC16; der SDO-Client-Puffer waechst damit
 * automatisch auf 1000 Byte (301/CO_SDOclient.h).
 */

#ifndef CO_DRIVER_CUSTOM_H_
#define CO_DRIVER_CUSTOM_H_

#define CO_CONFIG_CRC16 (CO_CONFIG_CRC16_ENABLE)

#define CO_CONFIG_SDO_CLI (CO_CONFIG_SDO_CLI_ENABLE | CO_CONFIG_SDO_CLI_SEGMENTED | CO_CONFIG_SDO_CLI_BLOCK)

/* Gateway-ASCII (CiA 309-3) fuer das jsonapi-BLE-Interface
 * ({"gtwa": ...}); braucht NMT-Master fuer "0 preop"/"0 start" und
 * die ASCII-Funktionen der FIFO. */
#define CO_CONFIG_NMT (CO_CONFIG_NMT_MASTER | CO_CONFIG_GLOBAL_FLAG_CALLBACK_PRE | CO_CONFIG_GLOBAL_FLAG_TIMERNEXT)

#define CO_CONFIG_GTW                                                                                                  \
    (CO_CONFIG_GTW_ASCII | CO_CONFIG_GTW_ASCII_SDO | CO_CONFIG_GTW_ASCII_NMT | CO_CONFIG_GTW_ASCII_ERROR_DESC          \
     | CO_CONFIG_GTW_ASCII_PRINT_HELP)
#define CO_CONFIG_GTWA_COMM_BUF_SIZE 1000

/* CO_gateway_ascii.c nutzt das Makro ohne eigenen Default (nur unter
 * CO_DOXYGEN definiert) - ohne diese Zeile bricht der Build ab, sobald
 * GTW_ASCII_SDO und SDO_CLI_BLOCK zusammen an sind. */
#define CO_CONFIG_GTW_BLOCK_DL_LOOP 3

#define CO_CONFIG_FIFO                                                                                                 \
    (CO_CONFIG_FIFO_ENABLE | CO_CONFIG_FIFO_ALT_READ | CO_CONFIG_FIFO_CRC16_CCITT | CO_CONFIG_FIFO_ASCII_COMMANDS      \
     | CO_CONFIG_FIFO_ASCII_DATATYPES)

#endif /* CO_DRIVER_CUSTOM_H_ */
