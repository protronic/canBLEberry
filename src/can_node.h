/* SPDX-License-Identifier: Apache-2.0
 *
 * CANopen-Anbindung von canBLEberry: startet CANboss' co_node-Schicht
 * mit dem canboss_master-OD (Node 127) auf dem chosen zephyr,canbus
 * (Overlay: MCP2518FD an SPI) und registriert die od_*-Berry-Bindings.
 */
#ifndef CANBLEBERRY_CAN_NODE_H_
#define CANBLEBERRY_CAN_NODE_H_

#include <stdbool.h>

/* Stack starten (einmalig aus main). Rueckgabe 0 bei Erfolg, sonst -1;
 * das Geraet laeuft dann im Offline-Modus weiter (BLE-Upload geht,
 * SEND/od_* melden Fehler). */
int can_node_start(void);

/* Fehlertext des letzten can_node_start()-Fehlschlags. */
const char *can_node_error(void);

bool can_node_online(void);

/* od_read/od_write/... in eine Berry-VM registrieren (REPL-Thread). */
void can_node_berry_register(void *vm);

#endif /* CANBLEBERRY_CAN_NODE_H_ */
