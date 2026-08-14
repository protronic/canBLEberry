/* SPDX-License-Identifier: Apache-2.0
 *
 * Berry-Natives fuer den Firmware-Store:
 *
 *   fw_list()                    Slots auflisten -> Liste [slot, size, name]
 *   fw_erase(slot)               Slot loeschen
 *   fw_send(slot, node[, idx, sub])  Image per SDO-Streaming zum Knoten
 */
#ifndef CANBLEBERRY_FW_BERRY_H_
#define CANBLEBERRY_FW_BERRY_H_

#include "berry.h"

void fw_berry_register(bvm *vm);

#endif /* CANBLEBERRY_FW_BERRY_H_ */
