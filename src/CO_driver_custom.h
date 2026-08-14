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

#define CO_CONFIG_FIFO (CO_CONFIG_FIFO_ENABLE | CO_CONFIG_FIFO_ALT_READ | CO_CONFIG_FIFO_CRC16_CCITT)

#endif /* CO_DRIVER_CUSTOM_H_ */
