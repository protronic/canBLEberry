/* SPDX-License-Identifier: Apache-2.0 */
#include <zephyr/kernel.h>

#include <stdio.h>
#include <string.h>

#include "co_node.h"

#include "fwstore.h"
#include "fwsend.h"

static K_MUTEX_DEFINE(send_lock);

struct fwsend_src {
	int slot;
	size_t off;
	size_t size;
};

static int read_cb(void *ctx, uint8_t *buf, size_t max)
{
	struct fwsend_src *src = ctx;
	size_t n = MIN(max, src->size - src->off);

	if (n == 0) {
		return 0;
	}
	if (fwstore_read(src->slot, src->off, buf, n) != 0) {
		return -1;
	}
	src->off += n;
	return (int)n;
}

int fwsend_run(int slot, uint8_t node_id, uint16_t index, uint8_t sub,
	       void (*progress)(void *ctx, size_t sent, size_t total), void *ctx,
	       char *errbuf, size_t errbuf_size)
{
	struct fwstore_info info;
	struct fwsend_src src;
	uint32_t abort_code = 0;
	int rc;

	if (errbuf_size > 0) {
		errbuf[0] = '\0';
	}

	rc = fwstore_slot_info(slot, &info);
	if (rc != 0) {
		snprintf(errbuf, errbuf_size, "Slot %d leer/ungueltig", slot);
		return rc;
	}

	if (!cb_co_connected()) {
		snprintf(errbuf, errbuf_size, "CANopen offline");
		return -ENOTCONN;
	}

	if (index == 0) {
		index = CONFIG_CANBLEBERRY_FW_INDEX;
		sub = CONFIG_CANBLEBERRY_FW_SUBINDEX;
	}

	if (k_mutex_lock(&send_lock, K_NO_WAIT) != 0) {
		snprintf(errbuf, errbuf_size, "Transfer laeuft bereits");
		return -EBUSY;
	}

	src.slot = slot;
	src.off = 0;
	src.size = info.size;

	rc = cb_co_sdo_write_stream(node_id, index, sub, info.size,
				    CONFIG_CANBLEBERRY_FW_SDO_TIMEOUT_MS,
				    read_cb, &src, progress, ctx, &abort_code);
	k_mutex_unlock(&send_lock);

	if (rc != 0) {
		snprintf(errbuf, errbuf_size, "SDO-Abbruch 0x%08X: %s",
			 abort_code, cb_co_abort_str(abort_code));
		return -EIO;
	}
	return 0;
}
