/* SPDX-License-Identifier: Apache-2.0
 *
 * Firmware-Streaming ins CANopen-Netz: Slot-Inhalt aus dem fwstore per
 * streamendem SDO-(Block-)Download an den Zielknoten schicken
 * (CiA-302-Programm-Download, Default 0x1F50:1).
 */
#ifndef CANBLEBERRY_FWSEND_H_
#define CANBLEBERRY_FWSEND_H_

#include <stddef.h>
#include <stdint.h>

/* Blockierend (Sekunden bis Minuten, je nach Groesse/Bitrate); ein
 * Transfer zur Zeit (-EBUSY sonst). progress darf NULL sein und wird
 * ca. alle 4 KiB sowie am Ende gerufen. Bei Fehler steht eine
 * Klartext-Beschreibung in errbuf. index==0 waehlt den Kconfig-Default
 * (CANBLEBERRY_FW_INDEX/SUBINDEX). */
int fwsend_run(int slot, uint8_t node_id, uint16_t index, uint8_t sub,
	       void (*progress)(void *ctx, size_t sent, size_t total), void *ctx,
	       char *errbuf, size_t errbuf_size);

#endif /* CANBLEBERRY_FWSEND_H_ */
