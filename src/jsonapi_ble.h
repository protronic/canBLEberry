/* SPDX-License-Identifier: Apache-2.0
 *
 * BLE-Transport fuer CANboss' lib/jsonapi: eigener GATT-Service mit
 * eigenen UUIDs, bewusst getrennt von der NUS-REPL (Nordic-UUIDs)
 * und vom fwxfer-Service:
 *
 *   Service  6f572b01-4f9e-4d8c-a9d1-c9f0be6ac000
 *   RX       6f572b02-...  Write / Write Without Response:
 *                          NDJSON-Requests (Bytestrom, '\n'-getrennt)
 *   TX       6f572b03-...  Notify: NDJSON-Antworten/-Events
 *
 * Protokoll: canboss/lib/jsonapi/jsonapi.h ({"gtwa":...}, {"mon":...},
 * {"fw":...}, {"ping"}/{"info"}).
 */
#ifndef CANBLEBERRY_JSONAPI_BLE_H_
#define CANBLEBERRY_JSONAPI_BLE_H_

/* jsonapi initialisieren (fwstore als fw-Backend) und den
 * Poll-Worker starten. Einmalig aus main(), nach fwstore_init(). */
int jsonapi_ble_init(void);

#endif /* CANBLEBERRY_JSONAPI_BLE_H_ */
