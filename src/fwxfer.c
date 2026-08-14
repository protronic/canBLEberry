/* SPDX-License-Identifier: Apache-2.0
 *
 * BLE-Firmware-Transfer-Service (Web-Bluetooth-tauglich).
 *
 * Ein eigener GATT-Service neben dem NUS-Terminal:
 *
 *   Service  6f572a01-4f9e-4d8c-a9d1-c9f0be6ac000
 *   Control  6f572a02-...  Write + Notify, ASCII-Kommandos/-Antworten
 *   Data     6f572a03-...  Write Without Response, rohe Datei-Chunks
 *
 * Kommandos (eine Zeile je Write, Antworten als Notifications):
 *
 *   INFO                          -> INFO <slots> <slotcap> <ackwin>
 *   LIST                          -> je Slot: SLOT <i> <size> <crc32> <name>
 *                                    bzw. SLOT <i> -   ; danach: OK LIST
 *   BEGIN <slot> <size> [name]    -> OK BEGIN <slot> <size>
 *     ... Chunks auf die Data-Characteristic; das Geraet meldet
 *     "ACK <total>" nach je CANBLEBERRY_FWXFER_ACK_BYTES ...
 *   END <crc32hex>                -> OK END <crc32> | ERR ...
 *   ABORT                         -> OK ABORT
 *   ERASE <slot>                  -> OK ERASE <slot>
 *   SEND <slot> <node> [idx] [sub]-> PROG <sent> <total> ... OK SEND
 *
 * Flash-Schreiben und SDO-Streaming laufen im Worker-Thread, nie im
 * BT-RX-Kontext; die Data-Chunks gehen ueber einen Ringpuffer.
 */
#include <zephyr/kernel.h>
#include <zephyr/sys/ring_buffer.h>
#include <zephyr/bluetooth/bluetooth.h>
#include <zephyr/bluetooth/gatt.h>
#include <zephyr/bluetooth/uuid.h>
#include <zephyr/logging/log.h>

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "fwstore.h"
#include "fwsend.h"
#include "fwxfer.h"

LOG_MODULE_REGISTER(fwxfer, CONFIG_LOG_DEFAULT_LEVEL);

#define FWX_CMD_MAX   96
#define FWX_NOTIF_MAX 120

static const struct bt_uuid_128 fwx_svc_uuid = BT_UUID_INIT_128(
	BT_UUID_128_ENCODE(0x6f572a01, 0x4f9e, 0x4d8c, 0xa9d1, 0xc9f0be6ac000));
static const struct bt_uuid_128 fwx_ctrl_uuid = BT_UUID_INIT_128(
	BT_UUID_128_ENCODE(0x6f572a02, 0x4f9e, 0x4d8c, 0xa9d1, 0xc9f0be6ac000));
static const struct bt_uuid_128 fwx_data_uuid = BT_UUID_INIT_128(
	BT_UUID_128_ENCODE(0x6f572a03, 0x4f9e, 0x4d8c, 0xa9d1, 0xc9f0be6ac000));

RING_BUF_DECLARE(fwx_rb, CONFIG_CANBLEBERRY_FWXFER_RINGBUF_SIZE);
K_MSGQ_DEFINE(fwx_cmdq, FWX_CMD_MAX, 4, 4);
static K_SEM_DEFINE(fwx_wake, 0, 1);
static atomic_t conn_reset_req;

/* Upload-Zustand, nur der Worker schreibt ihn */
static bool receiving;
static bool notify_enabled;
static size_t expect_size;
static size_t rx_total;
static size_t acked;
static bool rx_overflow;
static char rx_name[FWSTORE_NAME_MAX + 1];
static int rx_slot;

/* --- GATT ---------------------------------------------------------------- */

static void ccc_changed(const struct bt_gatt_attr *attr, uint16_t value)
{
	ARG_UNUSED(attr);
	notify_enabled = (value == BT_GATT_CCC_NOTIFY);
}

static ssize_t ctrl_write(struct bt_conn *conn, const struct bt_gatt_attr *attr,
			  const void *buf, uint16_t len, uint16_t offset, uint8_t flags)
{
	ARG_UNUSED(conn);
	ARG_UNUSED(attr);
	ARG_UNUSED(offset);
	ARG_UNUSED(flags);

	char cmd[FWX_CMD_MAX];
	size_t n = MIN(len, sizeof(cmd) - 1);

	memcpy(cmd, buf, n);
	cmd[n] = '\0';
	/* CR/LF am Ende weg */
	while (n > 0 && (cmd[n - 1] == '\n' || cmd[n - 1] == '\r')) {
		cmd[--n] = '\0';
	}

	if (k_msgq_put(&fwx_cmdq, cmd, K_NO_WAIT) != 0) {
		LOG_WRN("Kommandoqueue voll, '%s' verworfen", cmd);
	}
	k_sem_give(&fwx_wake);
	return len;
}

static ssize_t data_write(struct bt_conn *conn, const struct bt_gatt_attr *attr,
			  const void *buf, uint16_t len, uint16_t offset, uint8_t flags)
{
	ARG_UNUSED(conn);
	ARG_UNUSED(attr);
	ARG_UNUSED(offset);
	ARG_UNUSED(flags);

	if (receiving) {
		if (ring_buf_put(&fwx_rb, buf, len) < len) {
			rx_overflow = true;
		}
		k_sem_give(&fwx_wake);
	}
	return len;
}

BT_GATT_SERVICE_DEFINE(fwx_svc,
	BT_GATT_PRIMARY_SERVICE((void *)&fwx_svc_uuid),
	BT_GATT_CHARACTERISTIC(&fwx_ctrl_uuid.uuid,
			       BT_GATT_CHRC_WRITE | BT_GATT_CHRC_NOTIFY,
			       BT_GATT_PERM_WRITE, NULL, ctrl_write, NULL),
	BT_GATT_CCC(ccc_changed, BT_GATT_PERM_READ | BT_GATT_PERM_WRITE),
	BT_GATT_CHARACTERISTIC(&fwx_data_uuid.uuid,
			       BT_GATT_CHRC_WRITE_WITHOUT_RESP,
			       BT_GATT_PERM_WRITE, NULL, data_write, NULL),
);

static void notifyf(const char *fmt, ...)
{
	char msg[FWX_NOTIF_MAX];
	va_list ap;
	int n;

	if (!notify_enabled) {
		return;
	}

	va_start(ap, fmt);
	n = vsnprintf(msg, sizeof(msg), fmt, ap);
	va_end(ap);
	if (n < 0) {
		return;
	}
	n = MIN(n, (int)sizeof(msg) - 1);

	/* attrs[1] = Control-Characteristic (Declaration) */
	if (bt_gatt_notify(NULL, &fwx_svc.attrs[1], msg, n) == -EMSGSIZE) {
		/* MTU noch 23 (Peer hat nicht erhoeht): gekuerzt melden */
		(void)bt_gatt_notify(NULL, &fwx_svc.attrs[1], msg, 20);
	}
}

/* --- Upload-Datenpfad (Worker) -------------------------------------------- */

static void drain_data(void)
{
	uint8_t tmp[256];
	uint32_t n;

	while (receiving && (n = ring_buf_get(&fwx_rb, tmp, sizeof(tmp))) > 0) {
		int rc = fwstore_write(tmp, n);

		if (rc != 0) {
			notifyf("ERR write %d", rc);
			fwstore_write_abort();
			receiving = false;
			ring_buf_reset(&fwx_rb);
			return;
		}
		rx_total += n;
		if (rx_total - acked >= CONFIG_CANBLEBERRY_FWXFER_ACK_BYTES ||
		    rx_total >= expect_size) {
			acked = rx_total;
			notifyf("ACK %u", (unsigned int)rx_total);
		}
	}
}

/* --- Kommandos (Worker) ---------------------------------------------------- */

static void send_progress(void *ctx, size_t sent, size_t total)
{
	ARG_UNUSED(ctx);
	notifyf("PROG %u %u", (unsigned int)sent, (unsigned int)total);
}

static void cmd_list(void)
{
	for (int i = 0; i < fwstore_slot_count(); i++) {
		struct fwstore_info info;

		if (fwstore_slot_info(i, &info) == 0) {
			notifyf("SLOT %d %u %08x %s", i, (unsigned int)info.size,
				(unsigned int)info.crc32, info.name);
		} else {
			notifyf("SLOT %d -", i);
		}
	}
	notifyf("OK LIST");
}

static void cmd_begin(char *args)
{
	char *save = NULL;
	char *slot_s = strtok_r(args, " ", &save);
	char *size_s = strtok_r(NULL, " ", &save);
	char *name = strtok_r(NULL, "", &save);

	if (receiving) {
		notifyf("ERR busy");
		return;
	}
	if (slot_s == NULL || size_s == NULL) {
		notifyf("ERR usage: BEGIN <slot> <size> [name]");
		return;
	}

	int slot = (int)strtol(slot_s, NULL, 10);
	size_t size = (size_t)strtoul(size_s, NULL, 10);

	if (size == 0 || size > fwstore_slot_capacity()) {
		notifyf("ERR size (max %u)", (unsigned int)fwstore_slot_capacity());
		return;
	}

	int rc = fwstore_write_begin(slot);

	if (rc != 0) {
		notifyf("ERR begin %d", rc);
		return;
	}

	memset(rx_name, 0, sizeof(rx_name));
	if (name != NULL) {
		strncpy(rx_name, name, FWSTORE_NAME_MAX);
	}
	rx_slot = slot;
	expect_size = size;
	rx_total = 0;
	acked = 0;
	rx_overflow = false;
	ring_buf_reset(&fwx_rb);
	receiving = true;

	notifyf("OK BEGIN %d %u", slot, (unsigned int)size);
}

static void cmd_end(char *args)
{
	char *save = NULL;
	char *crc_s = strtok_r(args, " ", &save);

	if (!receiving) {
		notifyf("ERR no upload");
		return;
	}

	drain_data();
	if (!receiving) {
		return; /* drain_data hat schon abgebrochen */
	}
	receiving = false;

	if (rx_overflow) {
		fwstore_write_abort();
		notifyf("ERR overflow (Ringpuffer), Upload wiederholen");
		return;
	}
	if (crc_s == NULL) {
		fwstore_write_abort();
		notifyf("ERR usage: END <crc32hex>");
		return;
	}
	if (rx_total != expect_size) {
		fwstore_write_abort();
		notifyf("ERR size: %u von %u empfangen",
			(unsigned int)rx_total, (unsigned int)expect_size);
		return;
	}

	uint32_t crc_expected = (uint32_t)strtoul(crc_s, NULL, 16);
	uint32_t crc_actual = 0;
	int rc = fwstore_write_end(rx_name, crc_expected, &crc_actual);

	if (rc == -EILSEQ) {
		notifyf("ERR crc: erwartet %08x, gelesen %08x",
			(unsigned int)crc_expected, (unsigned int)crc_actual);
	} else if (rc != 0) {
		notifyf("ERR end %d", rc);
	} else {
		notifyf("OK END %08x", (unsigned int)crc_actual);
	}
}

static void cmd_send(char *args)
{
	char *save = NULL;
	char *slot_s = strtok_r(args, " ", &save);
	char *node_s = strtok_r(NULL, " ", &save);
	char *idx_s = strtok_r(NULL, " ", &save);
	char *sub_s = strtok_r(NULL, " ", &save);

	if (receiving) {
		notifyf("ERR busy");
		return;
	}
	if (slot_s == NULL || node_s == NULL) {
		notifyf("ERR usage: SEND <slot> <node> [index] [sub]");
		return;
	}

	int slot = (int)strtol(slot_s, NULL, 10);
	long node = strtol(node_s, NULL, 0);
	uint16_t index = (idx_s != NULL) ? (uint16_t)strtoul(idx_s, NULL, 0) : 0;
	uint8_t sub = (sub_s != NULL) ? (uint8_t)strtoul(sub_s, NULL, 0) : 0;

	if (node < 1 || node > 127) {
		notifyf("ERR node 1..127");
		return;
	}

	char err[96];
	int rc = fwsend_run(slot, (uint8_t)node, index, sub, send_progress, NULL,
			    err, sizeof(err));

	if (rc != 0) {
		notifyf("ERR send: %s", err);
	} else {
		notifyf("OK SEND %d %ld", slot, node);
	}
}

static void handle_cmd(char *cmd)
{
	LOG_INF("cmd: %s", cmd);

	if (strcmp(cmd, "INFO") == 0) {
		notifyf("INFO %d %u %u", fwstore_slot_count(),
			(unsigned int)fwstore_slot_capacity(),
			(unsigned int)CONFIG_CANBLEBERRY_FWXFER_ACK_BYTES);
	} else if (strcmp(cmd, "LIST") == 0) {
		cmd_list();
	} else if (strncmp(cmd, "BEGIN ", 6) == 0) {
		cmd_begin(cmd + 6);
	} else if (strncmp(cmd, "END", 3) == 0) {
		cmd_end(cmd + 3 + (cmd[3] == ' ' ? 1 : 0));
	} else if (strcmp(cmd, "ABORT") == 0) {
		receiving = false;
		fwstore_write_abort();
		ring_buf_reset(&fwx_rb);
		notifyf("OK ABORT");
	} else if (strncmp(cmd, "ERASE ", 6) == 0) {
		int slot = (int)strtol(cmd + 6, NULL, 10);
		int rc = fwstore_erase(slot);

		if (rc != 0) {
			notifyf("ERR erase %d", rc);
		} else {
			notifyf("OK ERASE %d", slot);
		}
	} else if (strncmp(cmd, "SEND ", 5) == 0) {
		cmd_send(cmd + 5);
	} else if (cmd[0] != '\0') {
		notifyf("ERR unknown cmd");
	}
}

static void fwx_worker(void *p1, void *p2, void *p3)
{
	ARG_UNUSED(p1);
	ARG_UNUSED(p2);
	ARG_UNUSED(p3);

	char cmd[FWX_CMD_MAX];

	for (;;) {
		(void)k_sem_take(&fwx_wake, K_MSEC(20));

		if (atomic_cas(&conn_reset_req, 1, 0) && receiving) {
			receiving = false;
			fwstore_write_abort();
			ring_buf_reset(&fwx_rb);
			LOG_INF("Upload nach Disconnect verworfen");
		}

		drain_data();

		while (k_msgq_get(&fwx_cmdq, cmd, K_NO_WAIT) == 0) {
			drain_data(); /* Datenstand vor dem Kommando einholen */
			handle_cmd(cmd);
		}
	}
}

K_THREAD_DEFINE(fwxfer_worker, 4096, fwx_worker, NULL, NULL, NULL,
		K_PRIO_PREEMPT(9), 0, 0);

void fwxfer_conn_reset(void)
{
	notify_enabled = false;
	atomic_set(&conn_reset_req, 1);
	k_sem_give(&fwx_wake);
}
