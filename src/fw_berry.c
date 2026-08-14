/* SPDX-License-Identifier: Apache-2.0 */
#include <stdio.h>
#include <string.h>

#include "berry.h"

#include "fwstore.h"
#include "fwsend.h"
#include "fw_berry.h"

/* fw_list() -> Liste von [slot, size, name] (nur belegte Slots);
 * gibt die Slots zusaetzlich lesbar auf der REPL aus. */
static int m_fw_list(bvm *vm)
{
	char line[96];

	be_newobject(vm, "list");
	for (int i = 0; i < fwstore_slot_count(); i++) {
		struct fwstore_info info;

		if (fwstore_slot_info(i, &info) != 0) {
			snprintf(line, sizeof(line), "slot %d: -\n", i);
			be_writestring(line);
			continue;
		}
		snprintf(line, sizeof(line), "slot %d: %u Bytes, crc %08x, \"%s\"\n",
			 i, (unsigned int)info.size, (unsigned int)info.crc32, info.name);
		be_writestring(line);

		be_newobject(vm, "list");
		be_pushint(vm, i);
		be_data_push(vm, -2);
		be_pop(vm, 1);
		be_pushint(vm, (bint)info.size);
		be_data_push(vm, -2);
		be_pop(vm, 1);
		be_pushstring(vm, info.name);
		be_data_push(vm, -2);
		be_pop(vm, 1);
		be_pop(vm, 1); /* inneres Listenobjekt, Liste selbst bleibt */

		be_data_push(vm, -2);
		be_pop(vm, 1);
	}
	be_pop(vm, 1);
	be_return(vm);
}

static int m_fw_erase(bvm *vm)
{
	if (be_top(vm) < 1 || !be_isint(vm, 1)) {
		be_raise(vm, "type_error", "fw_erase(slot)");
	}
	if (fwstore_erase((int)be_toint(vm, 1)) != 0) {
		be_raise(vm, "io_error", "Slot loeschen fehlgeschlagen");
	}
	be_pushbool(vm, true);
	be_return(vm);
}

static void repl_progress(void *ctx, size_t sent, size_t total)
{
	size_t *last = ctx;

	/* Fortschritt gedrosselt auf ~32-KiB-Schritte ausgeben */
	if (sent - *last >= 32768u || sent == total) {
		char line[48];

		*last = sent;
		snprintf(line, sizeof(line), "fw: %u/%u\n",
			 (unsigned int)sent, (unsigned int)total);
		be_writestring(line);
	}
}

static int m_fw_send(bvm *vm)
{
	int argc = be_top(vm);

	if (argc < 2 || !be_isint(vm, 1) || !be_isint(vm, 2)) {
		be_raise(vm, "type_error", "fw_send(slot, node[, index, sub])");
	}

	int slot = (int)be_toint(vm, 1);
	int node = (int)be_toint(vm, 2);
	uint16_t index = (argc >= 3 && be_isint(vm, 3)) ? (uint16_t)be_toint(vm, 3) : 0;
	uint8_t sub = (argc >= 4 && be_isint(vm, 4)) ? (uint8_t)be_toint(vm, 4) : 0;

	if (node < 1 || node > 127) {
		be_raise(vm, "value_error", "node muss 1..127 sein");
	}

	size_t last = 0;
	char err[96];

	if (fwsend_run(slot, (uint8_t)node, index, sub, repl_progress, &last,
		       err, sizeof(err)) != 0) {
		be_raise(vm, "sdo_error", err);
	}
	be_pushbool(vm, true);
	be_return(vm);
}

void fw_berry_register(bvm *vm)
{
	be_regfunc(vm, "fw_list", m_fw_list);
	be_regfunc(vm, "fw_erase", m_fw_erase);
	be_regfunc(vm, "fw_send", m_fw_send);
}
