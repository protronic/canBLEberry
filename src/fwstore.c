/* SPDX-License-Identifier: Apache-2.0 */
#include <zephyr/kernel.h>
#include <zephyr/drivers/flash.h>
#include <zephyr/storage/flash_map.h>
#include <zephyr/sys/crc.h>
#include <zephyr/logging/log.h>

#include <string.h>

#include "fwstore.h"

LOG_MODULE_REGISTER(fwstore, CONFIG_LOG_DEFAULT_LEVEL);

#define FWSTORE_MAGIC    0x57464243u /* "CBFW" little-endian */
#define FWSTORE_DATA_OFF 64u         /* Header-Groesse, Vielfaches der Schreibgranularitaet */

/* 64 Byte, Layout stabil halten (liegt im Flash) */
struct fwstore_hdr {
	uint32_t magic;
	uint32_t size;
	uint32_t crc32;
	uint32_t reserved;
	char name[FWSTORE_NAME_MAX + 1];
	uint32_t hdr_crc; /* CRC32 ueber die 60 Bytes davor */
};
BUILD_ASSERT(sizeof(struct fwstore_hdr) == FWSTORE_DATA_OFF, "Headergroesse");

static const struct flash_area *fa;
static size_t slot_size;    /* Gesamtgroesse je Slot (erase-aligned) */
static size_t write_align;  /* Schreibgranularitaet (STM32WBA: 16) */

static K_MUTEX_DEFINE(fw_lock);

/* Upload-Zustand (ein Schreiber zur Zeit, vom Aufrufer serialisiert) */
static int wr_slot = -1;
static size_t wr_len;                  /* akzeptierte Nutzdatenbytes */
static uint8_t wr_buf[256];            /* Sammelpuffer, Vielfaches von write_align */
static size_t wr_buf_len;

static off_t slot_off(int slot)
{
	return (off_t)slot * (off_t)slot_size;
}

int fwstore_init(void)
{
	int rc = flash_area_open(FIXED_PARTITION_ID(fwstore_partition), &fa);

	if (rc != 0) {
		LOG_ERR("fwstore-Partition fehlt (%d)", rc);
		return rc;
	}

	write_align = flash_area_align(fa);
	if (write_align == 0 || write_align > sizeof(wr_buf) ||
	    (sizeof(wr_buf) % write_align) != 0 ||
	    (FWSTORE_DATA_OFF % write_align) != 0) {
		LOG_ERR("unerwartete Schreibgranularitaet %zu", write_align);
		return -ENOTSUP;
	}

	/* Slotgroesse auf Erase-Bloecke ausrichten */
	struct flash_pages_info pi;

	rc = flash_get_page_info_by_offs(flash_area_get_device(fa), fa->fa_off, &pi);
	if (rc != 0) {
		LOG_ERR("Page-Info fehlgeschlagen (%d)", rc);
		return rc;
	}

	slot_size = (fa->fa_size / CONFIG_CANBLEBERRY_FWSTORE_SLOTS) & ~(pi.size - 1);
	if (slot_size <= FWSTORE_DATA_OFF) {
		LOG_ERR("Partition zu klein fuer %d Slots", CONFIG_CANBLEBERRY_FWSTORE_SLOTS);
		return -ENOSPC;
	}

	LOG_INF("fwstore: %d Slots x %zu KiB (Partition %u KiB)",
		CONFIG_CANBLEBERRY_FWSTORE_SLOTS, slot_size / 1024u,
		(unsigned int)(fa->fa_size / 1024u));
	return 0;
}

int fwstore_slot_count(void)
{
	return CONFIG_CANBLEBERRY_FWSTORE_SLOTS;
}

size_t fwstore_slot_capacity(void)
{
	return (slot_size > FWSTORE_DATA_OFF) ? slot_size - FWSTORE_DATA_OFF : 0;
}

static bool slot_valid_arg(int slot)
{
	return fa != NULL && slot >= 0 && slot < CONFIG_CANBLEBERRY_FWSTORE_SLOTS;
}

static int read_hdr(int slot, struct fwstore_hdr *hdr)
{
	int rc = flash_area_read(fa, slot_off(slot), hdr, sizeof(*hdr));

	if (rc != 0) {
		return rc;
	}
	if (hdr->magic != FWSTORE_MAGIC ||
	    hdr->hdr_crc != crc32_ieee((const uint8_t *)hdr, offsetof(struct fwstore_hdr, hdr_crc)) ||
	    hdr->size > fwstore_slot_capacity()) {
		return -ENOENT;
	}
	return 0;
}

int fwstore_slot_info(int slot, struct fwstore_info *info)
{
	struct fwstore_hdr hdr;
	int rc;

	if (!slot_valid_arg(slot)) {
		return -EINVAL;
	}

	k_mutex_lock(&fw_lock, K_FOREVER);
	rc = read_hdr(slot, &hdr);
	k_mutex_unlock(&fw_lock);

	if (rc != 0) {
		return rc;
	}

	info->size = hdr.size;
	info->crc32 = hdr.crc32;
	memcpy(info->name, hdr.name, sizeof(info->name));
	info->name[FWSTORE_NAME_MAX] = '\0';
	return 0;
}

static int erase_slot_locked(int slot)
{
	return flash_area_erase(fa, slot_off(slot), slot_size);
}

int fwstore_erase(int slot)
{
	int rc;

	if (!slot_valid_arg(slot)) {
		return -EINVAL;
	}

	k_mutex_lock(&fw_lock, K_FOREVER);
	if (wr_slot == slot) {
		wr_slot = -1; /* laufenden Upload auf diesen Slot verwerfen */
	}
	rc = erase_slot_locked(slot);
	k_mutex_unlock(&fw_lock);
	return rc;
}

int fwstore_write_begin(int slot)
{
	int rc;

	if (!slot_valid_arg(slot)) {
		return -EINVAL;
	}

	k_mutex_lock(&fw_lock, K_FOREVER);
	rc = erase_slot_locked(slot);
	if (rc == 0) {
		wr_slot = slot;
		wr_len = 0;
		wr_buf_len = 0;
	}
	k_mutex_unlock(&fw_lock);
	return rc;
}

/* Sammelpuffer (Vielfaches von write_align) in den Flash schreiben */
static int flush_locked(bool pad)
{
	size_t n = wr_buf_len;

	if (n == 0) {
		return 0;
	}
	if (pad && (n % write_align) != 0) {
		size_t padded = ROUND_UP(n, write_align);

		memset(wr_buf + n, 0xFF, padded - n);
		n = padded;
	}
	if ((n % write_align) != 0) {
		return 0; /* ohne pad nur ganze Bloecke schreiben */
	}

	int rc = flash_area_write(fa, slot_off(wr_slot) + FWSTORE_DATA_OFF + (wr_len - wr_buf_len), wr_buf, n);

	if (rc == 0) {
		wr_buf_len = 0;
	}
	return rc;
}

int fwstore_write(const void *data, size_t len)
{
	const uint8_t *p = data;
	int rc = 0;

	k_mutex_lock(&fw_lock, K_FOREVER);
	if (wr_slot < 0) {
		k_mutex_unlock(&fw_lock);
		return -EBADF;
	}
	if (wr_len + len > fwstore_slot_capacity()) {
		k_mutex_unlock(&fw_lock);
		return -ENOSPC;
	}

	while (len > 0 && rc == 0) {
		size_t n = MIN(len, sizeof(wr_buf) - wr_buf_len);

		memcpy(wr_buf + wr_buf_len, p, n);
		wr_buf_len += n;
		wr_len += n;
		p += n;
		len -= n;

		if (wr_buf_len == sizeof(wr_buf)) {
			rc = flush_locked(false);
		}
	}
	k_mutex_unlock(&fw_lock);
	return rc;
}

int fwstore_write_end(const char *name, uint32_t crc_expected, uint32_t *crc_actual)
{
	int rc;

	k_mutex_lock(&fw_lock, K_FOREVER);
	if (wr_slot < 0) {
		k_mutex_unlock(&fw_lock);
		return -EBADF;
	}

	rc = flush_locked(true);
	if (rc != 0) {
		goto out;
	}

	/* CRC ueber die tatsaechlich im Flash liegenden Daten */
	uint32_t crc = 0;
	size_t off = 0;

	while (off < wr_len) {
		uint8_t tmp[256];
		size_t n = MIN(wr_len - off, sizeof(tmp));

		rc = flash_area_read(fa, slot_off(wr_slot) + FWSTORE_DATA_OFF + off, tmp, n);
		if (rc != 0) {
			goto out;
		}
		crc = crc32_ieee_update(crc, tmp, n);
		off += n;
	}
	if (crc_actual != NULL) {
		*crc_actual = crc;
	}
	if (crc != crc_expected) {
		rc = -EILSEQ;
		goto out;
	}

	struct fwstore_hdr hdr;

	memset(&hdr, 0xFF, sizeof(hdr));
	hdr.magic = FWSTORE_MAGIC;
	hdr.size = wr_len;
	hdr.crc32 = crc;
	hdr.reserved = 0xFFFFFFFFu;
	memset(hdr.name, 0, sizeof(hdr.name));
	strncpy(hdr.name, (name != NULL) ? name : "", FWSTORE_NAME_MAX);
	hdr.hdr_crc = crc32_ieee((const uint8_t *)&hdr, offsetof(struct fwstore_hdr, hdr_crc));

	rc = flash_area_write(fa, slot_off(wr_slot), &hdr, sizeof(hdr));

out:
	wr_slot = -1;
	k_mutex_unlock(&fw_lock);
	return rc;
}

void fwstore_write_abort(void)
{
	k_mutex_lock(&fw_lock, K_FOREVER);
	wr_slot = -1;
	k_mutex_unlock(&fw_lock);
}

int fwstore_read(int slot, size_t off, void *buf, size_t len)
{
	struct fwstore_hdr hdr;
	int rc;

	if (!slot_valid_arg(slot)) {
		return -EINVAL;
	}

	k_mutex_lock(&fw_lock, K_FOREVER);
	rc = read_hdr(slot, &hdr);
	if (rc == 0 && (off > hdr.size || len > hdr.size - off)) {
		rc = -EINVAL;
	}
	if (rc == 0) {
		rc = flash_area_read(fa, slot_off(slot) + FWSTORE_DATA_OFF + off, buf, len);
	}
	k_mutex_unlock(&fw_lock);
	return rc;
}
