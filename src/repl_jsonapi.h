/* SPDX-License-Identifier: Apache-2.0
 *
 * {"repl": ...} im jsonapi-BLE-Interface: eigene Berry-VM (CANboss'
 * canboss_berry-Schicht) mit od_*-, fw_*- und Board-I/O-Natives -
 * getrennt von der interaktiven NUS-REPL-VM, Ausgabe-Routing per
 * Thread in berry_port.c.
 */
#ifndef CANBLEBERRY_REPL_JSONAPI_H_
#define CANBLEBERRY_REPL_JSONAPI_H_

/* Einmalig aus main() rufen (nach can_node_start()). */
void repl_jsonapi_init(void);

#endif /* CANBLEBERRY_REPL_JSONAPI_H_ */
