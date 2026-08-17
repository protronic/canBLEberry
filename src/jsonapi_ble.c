/* SPDX-License-Identifier: Apache-2.0
 *
 * BLE-Transport fuer lib/jsonapi (siehe jsonapi_ble.h): NDJSON ueber
 * einen eigenen GATT-Service - RX-Characteristic nimmt Request-Bytes
 * (jsonapi_input), die TX-Notifications tragen Antworten und Events.
 *
 * Die Verarbeitung (inkl. blockierender "fw send"-Transfers) laeuft im
 * eigenen Worker-Thread ueber jsonapi_poll(); die Ausgabe wird in
 * MTU-Happen notifiziert, mit Backoff wenn die Controller-Puffer voll
 * sind (gleiche Strategie wie nus_io.c).
 */
#include <zephyr/kernel.h>
#include <zephyr/bluetooth/bluetooth.h>
#include <zephyr/bluetooth/conn.h>
#include <zephyr/bluetooth/gatt.h>
#include <zephyr/bluetooth/uuid.h>
#include <zephyr/logging/log.h>

#include "jsonapi.h"

#include "fwstore.h"
#include "jsonapi_ble.h"

LOG_MODULE_REGISTER(jsonapi_ble, CONFIG_LOG_DEFAULT_LEVEL);

extern const jsonapi_fw_ops_t fwstore_jsonapi_ops; /* fwstore_jsonapi.c */

static const struct bt_uuid_128 japi_svc_uuid = BT_UUID_INIT_128(
	BT_UUID_128_ENCODE(0x6f572b01, 0x4f9e, 0x4d8c, 0xa9d1, 0xc9f0be6ac000));
static const struct bt_uuid_128 japi_rx_uuid = BT_UUID_INIT_128(
	BT_UUID_128_ENCODE(0x6f572b02, 0x4f9e, 0x4d8c, 0xa9d1, 0xc9f0be6ac000));
static const struct bt_uuid_128 japi_tx_uuid = BT_UUID_INIT_128(
	BT_UUID_128_ENCODE(0x6f572b03, 0x4f9e, 0x4d8c, 0xa9d1, 0xc9f0be6ac000));

static bool notif_on;
static struct bt_conn *japi_conn; /* fuer MTU-gerechtes Chunking */

static void
ccc_changed(const struct bt_gatt_attr *attr, uint16_t value)
{
	ARG_UNUSED(attr);
	notif_on = (value == BT_GATT_CCC_NOTIFY);
}

static ssize_t
rx_write(struct bt_conn *conn, const struct bt_gatt_attr *attr,
	 const void *buf, uint16_t len, uint16_t offset, uint8_t flags)
{
	ARG_UNUSED(conn);
	ARG_UNUSED(attr);
	ARG_UNUSED(offset);
	ARG_UNUSED(flags);

	jsonapi_input(buf, len);
	return len;
}

BT_GATT_SERVICE_DEFINE(japi_svc,
	BT_GATT_PRIMARY_SERVICE((void *)&japi_svc_uuid),
	BT_GATT_CHARACTERISTIC(&japi_tx_uuid.uuid, BT_GATT_CHRC_NOTIFY,
			       BT_GATT_PERM_NONE, NULL, NULL, NULL),
	BT_GATT_CCC(ccc_changed, BT_GATT_PERM_READ | BT_GATT_PERM_WRITE),
	BT_GATT_CHARACTERISTIC(&japi_rx_uuid.uuid,
			       BT_GATT_CHRC_WRITE | BT_GATT_CHRC_WRITE_WITHOUT_RESP,
			       BT_GATT_PERM_WRITE, NULL, rx_write, NULL),
);

/* --- Verbindung (nur fuer die MTU; Advertising macht main.c) -------------- */

static void
japi_connected(struct bt_conn *conn, uint8_t err)
{
	if (err == 0) {
		japi_conn = conn;
	}
}

static void
japi_disconnected(struct bt_conn *conn, uint8_t reason)
{
	ARG_UNUSED(conn);
	ARG_UNUSED(reason);
	japi_conn = NULL;
	notif_on = false;
}

BT_CONN_CB_DEFINE(japi_conn_callbacks) = {
	.connected = japi_connected,
	.disconnected = japi_disconnected,
};

/* --- NDJSON-Senke: chunked Notifications ---------------------------------- */

static uint16_t
tx_chunk_size(void)
{
	struct bt_conn *conn = japi_conn;

	if (conn != NULL) {
		uint16_t mtu = bt_gatt_get_mtu(conn);

		if (mtu > 3) {
			return MIN(mtu - 3, 244);
		}
	}
	return 20;
}

static void
ble_sink_write(void *user, const void *buf, size_t len)
{
	const uint8_t *p = buf;

	ARG_UNUSED(user);
	if (!notif_on) {
		return; /* niemand hoert zu: Ausgabe verwerfen */
	}

	while (len > 0) {
		uint16_t chunk = (uint16_t)MIN(len, tx_chunk_size());
		/* attrs[1] = TX-Characteristic (Declaration) */
		int err = bt_gatt_notify(NULL, &japi_svc.attrs[1], p, chunk);

		if (err == -ENOMEM || err == -EAGAIN) {
			k_sleep(K_MSEC(3)); /* Controller-Puffer voll */
			continue;
		}
		if (err != 0) {
			return; /* getrennt/abbestellt: Rest verwerfen */
		}
		p += chunk;
		len -= chunk;
	}
}

/* --- Worker ---------------------------------------------------------------- */

static void
japi_worker(void *p1, void *p2, void *p3)
{
	ARG_UNUSED(p1);
	ARG_UNUSED(p2);
	ARG_UNUSED(p3);

	for (;;) {
		jsonapi_poll();
		k_sleep(K_MSEC(10));
	}
}

/* 12 KiB Stack: {"repl": ...} laesst den rekursiven Berry-Compiler in
 * diesem Thread laufen (wie CANBLEBERRY_REPL_STACK_SIZE der NUS-REPL) */
K_THREAD_DEFINE(jsonapi_worker, 12288, japi_worker, NULL, NULL, NULL,
		K_PRIO_PREEMPT(9), 0, 0);

int
jsonapi_ble_init(void)
{
	jsonapi_sink_t sink = {.write = ble_sink_write, .user = NULL};
	int rc = jsonapi_init(&sink, &fwstore_jsonapi_ops);

	if (rc == 0) {
		LOG_INF("jsonapi ueber BLE bereit (Service 6f572b01-...)");
	}
	return rc;
}
