/* SPDX-License-Identifier: Apache-2.0
 *
 * Adapter: canBLEberrys Flash-fwstore als jsonapi_fw_ops-Backend
 * (persistente Slots fuer die "fw"-Kommandos des JSON-Interfaces).
 *
 * Achtung: fwstore hat genau einen Schreibzustand - Uploads nicht
 * gleichzeitig ueber fwxfer (Binaer-GATT) und jsonapi ("fw data")
 * fahren; der jeweils spaetere BEGIN verwirft den laufenden Upload.
 */
#include <zephyr/kernel.h>

#include <string.h>

#include "fwstore.h"
#include "jsonapi_fw.h"

BUILD_ASSERT(JSONAPI_FW_NAME_MAX == FWSTORE_NAME_MAX, "Namenslaengen angleichen");

static int
ad_slot_count(void)
{
	return fwstore_slot_count();
}

static size_t
ad_slot_capacity(void)
{
	return fwstore_slot_capacity();
}

static int
ad_slot_info(int slot, size_t *size, uint32_t *crc32, char *name, size_t name_size)
{
	struct fwstore_info info;
	int rc = fwstore_slot_info(slot, &info);

	if (rc != 0) {
		return rc;
	}
	*size = info.size;
	*crc32 = info.crc32;
	strncpy(name, info.name, name_size - 1);
	name[name_size - 1] = '\0';
	return 0;
}

static int
ad_write_end(const char *name, uint32_t crc_expected, uint32_t *crc_actual)
{
	return fwstore_write_end(name, crc_expected, crc_actual);
}

const jsonapi_fw_ops_t fwstore_jsonapi_ops = {
	.slot_count = ad_slot_count,
	.slot_capacity = ad_slot_capacity,
	.slot_info = ad_slot_info,
	.erase = fwstore_erase,
	.write_begin = fwstore_write_begin,
	.write = fwstore_write,
	.write_end = ad_write_end,
	.write_abort = fwstore_write_abort,
	.read = fwstore_read,
};
