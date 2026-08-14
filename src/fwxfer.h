/* SPDX-License-Identifier: Apache-2.0
 *
 * BLE-Firmware-Transfer-Service (GATT), Protokoll siehe fwxfer.c.
 */
#ifndef CANBLEBERRY_FWXFER_H_
#define CANBLEBERRY_FWXFER_H_

/* Bei BLE-Disconnect rufen: verwirft einen laufenden Upload (der
 * Worker raeumt asynchron auf; ISR-/Callback-sicher). */
void fwxfer_conn_reset(void);

#endif /* CANBLEBERRY_FWXFER_H_ */
